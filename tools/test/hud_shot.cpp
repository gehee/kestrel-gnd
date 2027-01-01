// The HUD's screens drawn off the goggle: an OSD on a PC's GPU (a render
// node, no display), given parts of its own (a link, an air unit) and a
// picture, keys
// pressed as the buttons would, and each screen it draws written to OUTDIR as
// a PNG, with a digest of its pixels:
//
//   hud_shot OUTDIR [canopy | arena | arena_full | off | scenes | analog |
//            analog_canopy | analog_wings | ar | sim | idle | float] [render node]
//
// canopy (the default) takes the idle screen, the HUD, every tab of the
// menu and the channel page, and with HUD_SHOT_DVR the gallery; the other
// HUD styles the idle screen and the HUD. Every style ends with the freestyle
// tricks: a trick landed, a combo, the flight's card. analog takes the
// analog receiver's channel page (a search finished, a picture locked) in
// its SPECTRUM view (the default), the cursor on VIEW, then GRID; analog_canopy
// and analog_wings its HUD in that HUD Style, on the readings kestrel-ui-shot
// draws the AR9311s' with. The render node is
// /dev/dri/renderD128 unless given.
//
// ar draws what is flown over the picture beside the gates (ar/games, the ghost, the ceiling, the
// mini-map) as a made-up quad flies it (tools/test/ar_pilot.hpp), a .png over black and a .pam each.
//
// sim opens the gallery's newest recording (HUD_SHOT_DVR, with its thumbnail; the flight in its ar/ folder) and
// flies AR's games over it HUD_SHOT_SIM seconds in. Nothing decodes a video here: its preview stands for it.
//
// idle draws the idle screen as its wordmark comes in and floats, a picture
// each half second for eight seconds, then the zoom out of it
// (HUD_SHOT_ZOOM_MS in: 150).
//
// float checks the floating logo drawn a part at a time, as between two frames
// where nothing else has changed, against the same moments drawn whole: exit 1
// if a pixel differs. The menu's blades shut, then one open.
//
// canopy then draws, and scenes draws alone, the UI simulator's scenes
// (ui/sim_scenes.hpp: the same states kestrel-ui-shot draws on the AR9311s'
// LVGL engine), each as sim_<name>.png and sim_<name>.pam - the frame as the
// HUD hands it to the display, premultiplied RGBA with its alpha, which the
// sheet (tools/ui_sim_sheet.cpp, tools/ui_sim.sh) needs: the VRX Pro's live
// screen drops pixels of alpha 0 over the video, its screen recording keeps
// them.
//
// With no render node (a container, a Mac's VM) - or HUD_SHOT_SURFACELESS set
// - it draws on Mesa's software rasteriser instead (llvmpipe, EGL's
// surfaceless platform, the frames in a pbuffer): the same GLES code, close
// to the goggle's pictures but not the same pixels (the rasteriser's own
// rounding and blending). HUD_SHOT_HEIGHT=720 draws a 1280x720 screen in
// place of 1920x1080.
//
// Not a ctest: it needs a GPU, and its pictures are this machine's (its
// fonts, its driver). What it is for is a change to how the HUD is drawn
// that should change nothing: the same digests before and after, on the
// same machine. The animations run on the clock, so each screen is taken
// once they have settled.
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <thread>
#include <vector>

#include <cairo.h>
#include <GLES2/gl2.h>

#include "best_scene.hpp"
#include "cal_scene.hpp"
#include "base/settings.hpp"
#include "display/drm.hpp"
#include "display/settings.hpp"
#include "dvr/dvr.hpp"
#include "dvr/dvr_library.hpp"
#include "kestrel_gnd_config.h"
#include "platform/platform.hpp"
#include "radio/ar8030_sky.hpp"
#include "base/time_util.h"
#include "hud/osd.hpp"
#include "hud/parts.hpp"
#include "tools/test/fake_parts.hpp"
#include "tools/test/ar_pilot.hpp"
#include "ar/air_race.hpp"
#include "ar/bando.hpp"
#include "ar/playground.hpp"
#include "ar/lockdown.hpp"
#include "ar/sky_rock.hpp"
#include "ar/snake.hpp"
#include "motion/tricks.hpp"
#include "hud/settings.hpp"
#include "region/settings.hpp"
#include "region/zones.hpp"
#include "system/gnd/analog_channels.hpp"
#include "render/gl_context.hpp"
#include "hal/wifi_ap.hpp"
#include "ui/sim_scenes.hpp"
#include "ui/clock.hpp"

// The version SYSTEM shows, the same in every build: the stamp's own would
// put a new build time on that tab each build (the library's is not linked
// in with these defined).
const char kestrel_gnd_version[]    = "test";
const char kestrel_gnd_build_time[] = "2026-01-01 00:00 UTC";
const char kestrel_gnd_git_hash[]   = "0000000";

namespace {

std::vector<uint8_t> g_pixels;   // the last frame, RGBA, top row first
int g_w = 0, g_h = 0;
bool g_want = false;

uint64_t fnv(const std::vector<uint8_t>& v) {
    uint64_t h = 1469598103934665603ull;
    for (uint8_t b : v) { h ^= b; h *= 1099511628211ull; }
    return h;
}

// The frame as it is, premultiplied RGBA with its alpha (PAM, as
// kestrel-ui-shot's Display::dump writes, though that one's is straight).
void write_pam(const std::string& path) {
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) { perror(path.c_str()); return; }
    fprintf(f, "P7\nWIDTH %d\nHEIGHT %d\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n", g_w, g_h);
    fwrite(g_pixels.data(), 1, g_pixels.size(), f);
    fclose(f);
}

// The HUD's layer with no display: a pbuffer the size of the screen, on the
// surfaceless EGL display (GlContext::init_surfaceless). Its frames are read
// by the frame hook before present(), and go nowhere.
class PbufferLayer final : public display::HudLayer {
public:
    PbufferLayer(int w, int h) : w_(w), h_(h) {}
    ~PbufferLayer() override {
        if (surface_ != EGL_NO_SURFACE) eglDestroySurface(GlContext::instance().display(), surface_);
    }
    bool init() override {
        const EGLint a[] = { EGL_WIDTH, w_, EGL_HEIGHT, h_, EGL_NONE };
        surface_ = eglCreatePbufferSurface(GlContext::instance().display(), GlContext::instance().config(), a);
        if (surface_ == EGL_NO_SURFACE) { fprintf(stderr, "no pbuffer (0x%x)\n", eglGetError()); return false; }
        return true;
    }
    void begin() override {
        eglMakeCurrent(GlContext::instance().display(), surface_, surface_, GlContext::instance().context());
    }
    int buffer_age() override { return frames_ ? 1 : 0; }   // one buffer, kept from frame to frame
    void present(const display::Tile&) override { glFinish(); frames_++; }
private:
    int w_, h_, frames_ = 0;
    EGLSurface surface_ = EGL_NO_SURFACE;
};

void write_png(const std::string& path) {
    // Over black, as the screen shows it with no picture behind: the frame is
    // premultiplied RGBA, so its colour is what it adds. cairo's RGB24 is
    // BGRx in memory on a little-endian machine.
    const int stride = cairo_format_stride_for_width(CAIRO_FORMAT_RGB24, g_w);
    std::vector<uint8_t> argb((size_t)stride * g_h);
    for (int y = 0; y < g_h; y++)
        for (int x = 0; x < g_w; x++) {
            const uint8_t* p = &g_pixels[((size_t)y * g_w + x) * 4];
            uint8_t* q = &argb[(size_t)y * stride + x * 4];
            q[0] = p[2]; q[1] = p[1]; q[2] = p[0]; q[3] = 255;
        }
    cairo_surface_t* s = cairo_image_surface_create_for_data(argb.data(), CAIRO_FORMAT_RGB24, g_w, g_h, stride);
    cairo_surface_write_to_png(s, path.c_str());
    cairo_surface_destroy(s);
}

using namespace fake_parts;
struct FakeAnalog : Fake<gnd::Analog> {
    void set_analog(bool on) override { s.mode = on ? gnd::ANALOG_ON : gnd::ANALOG_OFF; publish(); }
    void tune(int mhz) override { s.freq_mhz = mhz; publish(); }
    void set_antenna(int mode) override { s.ant_mode = mode; publish(); }
    void set_standard(int mode) override { s.standard = mode; publish(); }
    void set_sharpness(int level) override { s.sharpness = level; publish(); }
    void set_noise_reduction(bool on) override { s.noise_reduction = on; publish(); }
    void set_colour(bool on) override { s.colour = on; publish(); }
    void set_no_signal(int) override {}
    void search() override {}
    void search_cancel() override {}
    void set_option(int id, int value) override { s.opt[id] = value; publish(); }
};

struct Rig {
    FakeCamera camera;
    FakeEncoder encoder;
    FakeAirRadio air_radio;
    FakeUnit unit;
    FakeFc fc;
    FakeRadio radio;
    FakeTiming timing;
    FakeAnalog analog;
    hud::Parts parts{camera, encoder, air_radio, unit, fc, radio, timing};
    gnd::RadioState& st = radio.s;
    air::UnitState& air = unit.s;
    OSD* osd = nullptr;
    std::string out;
    int shots = 0;
    // Each picture's latency (video()): its stages scaled to lat_ms, and
    // strips > 1 timed strip by strip.
    float lat_ms = 26.0f;
    int strips = 0;
    float strip_ms[kLatSlices] = {0, 0, 0, 0};
    bool video_on = true;   // pictures arriving (a scene's link lost: none)

    uint64_t scanned_ms_ = 0;
    void frames(int ms) {
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
        while (std::chrono::steady_clock::now() < end) {
            osd->test_frame();
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
        }
    }
    // Pictures arriving for ms (the renderer's calls), with the HUD drawing.
    void video(int ms) {
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
        int n = 0;
        // The rate the renderer would measure: 60 while pictures arrive.
        osd->test_set_framerate(video_on ? 60 : 0);
        while (std::chrono::steady_clock::now() < end) {
            // The radio's report, fresh each frame (ReceiverControls counts a
            // link 6 s old as gone).
            if (st.link.active) { st.link.last_update_ms = kestrel_ui::monotonic_us() / 1000; radio.publish(); }
            // The radio's channel scan while linked, as the AR9311 sim's
            // (RADIO > Channel opens on one).
            const uint64_t now_ms = kestrel_ui::monotonic_us() / 1000;
            if (st.link.state == gnd::kLinkUp && now_ms - scanned_ms_ >= 500) {
                scanned_ms_ = now_ms;
                radio.scan(sim_scan(now_ms, st.link.tx_freq));
            }
            if (!video_on) { osd->test_frame(); std::this_thread::sleep_for(std::chrono::milliseconds(16)); continue; }
            if (n % 60 == 0) {
                radio.rate(st.video_mbps);   // the radio's, each second
                // The renderer's latency statistics, each second, from the
                // same stages as the pictures' below; and the air's part of
                // it (gnd::Timing), so ARENA shows capture to scan-out, as
                // the AR9311 sim's does.
                const float k = lat_ms / 26.0f;
                latency_stats ls{};
                ls.proc_latency.avg = 4.0f * k; ls.tx_latency.avg = 9.0f * k;
                ls.decoding_latency.avg = 5.0f * k; ls.display_latency.avg = 8.0f * k;
                ls.total_latency.avg = ls.total_latency.max = lat_ms;
                osd->update_stats(60, ls);
                timing.s.air_delay_ms = 13.0f * k; timing.s.air_delay_valid = true;
                timing.publish();
            }
            osd->notify_video_frame(n++ % 30 == 0);
            LatencyFrame lf{};
            const float k = lat_ms / 26.0f;
            lf.processing_ms = 4.0f * k; lf.net_ms = 9.0f * k; lf.dec_ms = 5.0f * k; lf.disp_ms = 8.0f * k;
            lf.pace_ms = 16.7f; lf.video_mbps = 18.0f; lf.rf_mbps = 24.0f;
            if (strips > 1) {
                lf.nslices = (uint8_t)strips;
                for (int i = 0; i < strips && i < kLatSlices; i++) lf.slice_ms[i] = strip_ms[i];
            }
            osd->add_latency_frame(lf);
            osd->test_frame();
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
        }
    }
    void key(int k, int settle_ms = 400) {
        osd->handle_key(k);
        video(settle_ms);
    }
    void shot(const char* name) {
        video(1200);   // settled
        g_want = true;
        osd->test_frame();
        g_want = false;
        char path[512];
        snprintf(path, sizeof(path), "%s/%02d_%s.png", out.c_str(), shots++, name);
        write_png(path);
        printf("%016llx %s\n", (unsigned long long)fnv(g_pixels), name);
        fflush(stdout);
    }
    // A scene of the simulator's (ui/sim_scenes.hpp): sim_<name>.png and .pam.
    void scene_shot(const char* name, int settle_ms) {
        if (settle_ms > 0) video(settle_ms);
        g_want = true;
        osd->test_frame();
        g_want = false;
        const std::string base = out + "/sim_" + name;
        write_png(base + ".png");
        write_pam(base + ".pam");
        printf("%016llx sim_%s\n", (unsigned long long)fnv(g_pixels), name);
        fflush(stdout);
    }
    void publish() {
        radio.publish();
        unit.publish();
    }
    // One MSP v1 answer of the flight controller's.
    void fc_answer(uint8_t cmd, const std::vector<uint8_t>& payload) {
        std::vector<uint8_t> b = {'$', 'M', '>', (uint8_t)payload.size(), cmd};
        uint8_t ck = (uint8_t)payload.size() ^ cmd;
        for (uint8_t v : payload) { b.push_back(v); ck ^= v; }
        b.push_back(ck);
        air::FcChunk c;
        c.n = (uint16_t)b.size();
        memcpy(c.b, b.data(), b.size());
        fc.push(c);
    }
    // The flight controller's screen, as MSP DisplayPort frames (MSP v1,
    // function 182) on the FC channel: strings at rows and columns, then
    // the draw that shows them.
    void fc_screen(const std::vector<std::pair<std::pair<int, int>, std::string>>& lines) {
        std::vector<uint8_t> bytes;
        auto frame = [&](const std::vector<uint8_t>& payload) {
            const uint8_t size = (uint8_t)payload.size(), cmd = 182;
            uint8_t ck = size ^ cmd;
            bytes.insert(bytes.end(), {'$', 'M', '>', size, cmd});
            for (uint8_t b : payload) { bytes.push_back(b); ck ^= b; }
            bytes.push_back(ck);
        };
        frame({2});                                  // clear
        for (const auto& l : lines) {
            std::vector<uint8_t> p = {3, (uint8_t)l.first.first, (uint8_t)l.first.second, 0};
            p.insert(p.end(), l.second.begin(), l.second.end());
            frame(p);
        }
        frame({4});                                  // draw
        for (size_t i = 0; i < bytes.size(); i += air::FcChunk::kMax) {
            air::FcChunk c;
            c.n = (uint16_t)std::min<size_t>(air::FcChunk::kMax, bytes.size() - i);
            memcpy(c.b, &bytes[i], c.n);
            fc.push(c);
        }
    }
};

// A flight for each: the quad flies until the scene is as asked, and that picture is drawn.
void ar_scenes(Rig& r) {
    using namespace ar;
    r.osd->set_video_resolution(1920, 1080);
    r.st.link.state = gnd::kLinkUp;
    r.st.link.active = true;
    r.publish();
    BfTelem telem;
    telem.arm = true;
    r.osd->test_set_telem(&telem);
    struct Case { std::string name; Extras x; bool gates; double height; std::function<bool(const Session&, const Scene&, double t)> when; bool lost = false;
                  std::vector<std::pair<double, const char*>> does = {}; bool turning = false, waiting = false; int flown = 0;
                  std::function<void(ar_pilot::Pilot&, Session&)> fly = {}; };
    std::vector<Case> cases;
    auto add = [&](const std::string& name, std::function<void(Extras&)> set, bool gates, double height, decltype(Case::when) when, bool lost = false) {
        Case c{ name, Extras(), gates, height, std::move(when), lost };
        set(c.x);
        cases.push_back(std::move(c));
    };
    auto after = [](double t0) { return [t0](const Session&, const Scene&, double t) { return t > t0; }; };
    auto limit = [](Extras& x, double m, const char* from) { x.ceiling_on = true; x.ceiling.metres = m; std::snprintf(x.ceiling.from, sizeof(x.ceiling.from), "%s", from); };
    add("popup", [](Extras& x) { x.game = GameId::kPopup; }, false, 0, [](const Session&, const Scene& s, double t) { return t > 30 && s.game.bar < 0.6 && s.game.bar > 0.4; });
    add("popup_passed", [](Extras& x) { x.game = GameId::kPopup; }, false, 0, [](const Session&, const Scene& s, double t) { return t > 30 && s.game.flash[0]; });
    add("popup_arrow", [](Extras& x) { x.game = GameId::kPopup; }, false, 0, [](const Session&, const Scene& s, double t) { return t > 30 && s.game.bar > 0.97; });
    add("coins_setting", [](Extras& x) { x.game = GameId::kCoins; }, false, 0, after(14));
    add("coins", [](Extras& x) { x.game = GameId::kCoins; }, false, 0, [](const Session&, const Scene& s, double) { return std::strncmp(s.game.sub, "6 OF 20", 7) == 0; });
    add("tower_top", [](Extras& x) { x.game = GameId::kTower; }, false, 0, [](const Session& s, const Scene&, double t) { return t > 3 && t < 9 && -s.pose(t).p.z > 14; });
    add("tower_dive", [](Extras& x) { x.game = GameId::kTower; }, false, 0, [](const Session& s, const Scene&, double) { return static_cast<const DiveTower*>(s.games().game())->next() == 1; });
    // The playground's other stations: the trick box from outside and in, the loop gate before and after the first pass.
    auto play = [&](const char* name, std::function<bool(const Playground&, double)> when, std::function<void(const Playground&, ar_pilot::Pilot&, Session&)> fly) {
        add(name, [](Extras& x) { x.game = GameId::kTower; }, false, 0, [when = std::move(when)](const Session& s, const Scene&, double t) {
            return when(*static_cast<const Playground*>(s.games().game()), t);
        });
        cases.back().fly = [fly = std::move(fly)](ar_pilot::Pilot& q, Session& s) { fly(*static_cast<const Playground*>(s.games().game()), q, s); };
    };
    {
        static double near = 1e9, trick_t = 1e9;
        auto to_box = [](const Playground& g, ar_pilot::Pilot& q, Session&) {
            if (!g.box_up()) { q.to({ 0, 0, -12 }, 6); near = 1e9; return; }
            near = norm(g.box() - q.p);
            q.to(g.box(), 9);
        };
        play("playground_box", [](const Playground& g, double) { return g.box_up() && near < 27; }, to_box);
        play("playground_trick", [](const Playground& g, double t) { return g.tricks() > 0 && t > trick_t + 0.25; },
             [to_box](const Playground& g, ar_pilot::Pilot& q, Session& s) {
                 to_box(g, q, s);
                 if (g.tricks() || near > 4) return;
                 const motion::TrickMove& m = motion::trick_moves()[(size_t)g.asked()];
                 motion::Trick tr;
                 tr.kind = m.kind; tr.dir = m.dir; tr.secs = 0.6; tr.points = motion::trick_points(m.kind, 1);
                 s.trick(q.t, tr);
                 trick_t = q.t;
             });
        static double ahead = 1e9;
        static int leg = 0;
        auto to_gate = [](const Playground& g, ar_pilot::Pilot& q, Session&) {
            if (!g.gate_up()) { q.to({ 0, 0, -12 }, 6); ahead = 1e9; leg = 0; return; }
            const Vec3 from = g.gate().c - g.gate_normal() * 45.0;
            if (leg == 0 && norm(from - q.p) < 4) leg = 1;
            ahead = leg ? dot(g.gate().c - q.p, g.gate_normal()) : 1e9;
            q.to(leg ? g.gate().c + g.gate_normal() * 30.0 + Vec3{ 0, 0, ahead < 0 ? -20.0 : 0.0 } : from, 10);
        };
        play("playground_gate", [](const Playground& g, double) { return g.gate_up() && ahead < 15; }, to_gate);
        play("playground_loop", [](const Playground& g, double) { return g.looping() && ahead < -4; }, to_gate);
    }
    // Bando: the building from the take-off's side, at its lit gap, inside it, and from over a corner.
    {
        static double lit_m = 1e9, mid_m = 1e9;
        static int leg = 0;
        auto shot = [&](const char* name, std::function<bool(const Bando&)> when, int path) {
            add(name, [](Extras& x) { x.game = GameId::kBando; }, false, 0, [when = std::move(when)](const Session& s, const Scene&, double) {
                return when(*static_cast<const Bando*>(s.games().game()));
            });
            cases.back().fly = [path](ar_pilot::Pilot& q, Session& s) {
                const Bando& g = *static_cast<const Bando*>(s.games().game());
                if (!g.up()) { q.to({ 0, 0, -12 }, 6); lit_m = mid_m = 1e9; leg = 0; return; }
                const Vec3 mid = g.world(g.length() / 2, g.depth() / 2, 10.5);
                mid_m = norm(mid - q.p);
                if (path) {   // round to over a corner (or 2: as high as the first floor), looking back at it
                    const Vec3 from = path == 2 ? g.world(-42, -36, 5) : g.world(-28, -22, g.height() + 10);
                    if (leg == 0 && norm(from - q.p) < 3) leg = 1;
                    q.to(leg ? mid : from, leg ? 4 : 12);
                    return;
                }
                const Bando::Gap lit = g.gap(g.lit());
                const Vec3 m = g.middle(lit), from = m + g.normal(lit) * 35.0;
                if (leg == 0 && norm(from - q.p) < 3) leg = 1;
                if (leg == 1 && g.lit_passed()) leg = 2;
                lit_m = leg == 1 ? norm(m - q.p) : 1e9;
                q.to(leg == 0 ? from : leg == 1 ? m - g.normal(lit) * 4.0 : g.world(g.length() / 2, g.depth() + 30, 10.5), leg == 2 ? 6 : 9);
            };
        };
        shot("bando_far", [](const Bando& g) { return g.up() && leg == 0 && mid_m < 75; }, 0);
        shot("bando_gap", [](const Bando& g) { return g.up() && lit_m < 14; }, 0);
        shot("bando_inside", [](const Bando& g) { return g.inside() && g.lit_passed() && leg == 2 && mid_m < 9; }, 0);
        shot("bando_corner", [](const Bando& g) { return g.up() && leg == 1 && mid_m < 44; }, 1);
        // On a slope the tracker has found: 8 % up to the north, 6 % down to the east.
        shot("bando_slope", [](const Bando& g) { return g.up() && leg == 1 && mid_m < 60; }, 2);
        cases.back().fly = [go = cases.back().fly](ar_pilot::Pilot& q, Session& s) {
            VioState v;
            v.t = q.t;
            v.q = q.body();
            v.p = q.p;
            v.v = q.v;
            v.cam = camera_mount(q.tilt);
            v.sd_v = v.sd_p = 0.1;
            v.points = 60;
            v.ok = v.placed = v.north = v.sure = true;
            v.ground = { true, -0.08 * q.p.x + 0.06 * q.p.y, -0.08, 0.06, q.p.x, q.p.y };
            s.set_together(q.t, true);
            s.vio(v, 1);
            go(q, s);
        };
    }
    // Air Race: a gate from afar, near, banked for it, just through it, and how it went.
    auto race = [&](const char* name, std::function<bool(const AirRace&, double ahead, double t)> when, int level = AirRace::kHard) {
        add(name, [level](Extras& x) { x.game = GameId::kAirRace; x.race_level = level; }, false, 0, [when = std::move(when)](const Session& s, const Scene&, double t) {
            const AirRace& g = *static_cast<const AirRace*>(s.games().game());
            const Pose p = s.pose(t);
            return t > 4 && when(g, g.count() ? dot(g.gate(0).c - p.p, g.gate(0).normal()) : 0, t);
        });
    };
    race("race_level", [](const AirRace& g, double d, double) { return g.count() && g.gate(0).move == AirRace::kLevel && d < 24; });
    // Once the last one's readout is gone, and as it is flown through.
    auto to = [&](const std::string& name, AirRace::Move m, int side) {
        race(name.c_str(), [=, n = -1, t0 = 0.0](const AirRace& g, double, double t) mutable { if (g.done() != n) { n = g.done(); t0 = t; } return g.count() && g.gate(0).move == m && (!side || g.gate(0).side == side) && t - t0 > 1.7; });
        race((name + "_near").c_str(), [=](const AirRace& g, double d, double) { return g.count() && g.gate(0).move == m && (!side || g.gate(0).side == side) && d < 2.5; });
    };
    to("race_45", AirRace::kBank45, 0);
    to("race_90", AirRace::kBank90, 0);
    to("race_upside_down", AirRace::kUpsideDown, 0);
    to("race_backward", AirRace::kBackward, 0);
    race("race_easy", [](const AirRace& g, double d, double) { return g.done() == 1 && g.count() > 1 && d < 40; }, AirRace::kEasy);
    race("race_medium", [](const AirRace& g, double d, double) { return g.done() == 2 && g.count() > 1 && d < 40; }, AirRace::kMedium);
    race("race_pass", [](const AirRace& g, double, double t) { static double t0; if (g.done() < 3) t0 = t; return g.done() >= 3 && t - t0 > 0.35; });
    race("race_over", [](const AirRace& g, double, double t) { static double t0; if (g.state() != AirRace::kOver) t0 = t; return g.state() == AirRace::kOver && t - t0 > 2; });
    // Snake: a long tail in the picture, the tail ahead in amber just before it is hit, and the run over.
    auto snake = [&](const char* name, int does, std::function<bool(const Snake&, const Pose&, const Scene&, double t)> when) {
        add(name, [](Extras& x) { x.game = GameId::kSnake; }, false, 0, [when = std::move(when)](const Session& s, const Scene& sc, double t) {
            return t > 4 && when(*static_cast<const Snake*>(s.games().game()), s.pose(t), sc, t);
        });
        if (does == 1) cases.back().fly = [](ar_pilot::Pilot& q, const Session& s) {   // after eight pellets, back into its own tail
            const Snake& g = *static_cast<const Snake*>(s.games().game());
            if (g.state() == Snake::kRun && g.score() >= 8 && g.points() > 40) q.to(g.point(28), 11);
            else ar_pilot::fly_game(q, s, 11);
        };
        if (does == 2) cases.back().fly = [](ar_pilot::Pilot& q, const Session& s) {   // after twelve, round and back over it
            const Snake& g = *static_cast<const Snake*>(s.games().game());
            if (g.state() == Snake::kRun && g.score() >= 12) q.to(g.point(g.points() * 2 / 3) + Vec3{ 0, 0, -9 }, 11);
            else ar_pilot::fly_game(q, s, 11);
        };
    };
    snake("snake", 2, [](const Snake& g, const Pose&, const Scene& sc, double) { return g.score() >= 12 && sc.mesh.vertices() > 5000; });
    snake("snake_first", 0, [](const Snake& g, const Pose&, const Scene&, double) { return g.score() == 1 && g.tail() > 40; });
    snake("snake_warn", 1, [](const Snake& g, const Pose& p, const Scene&, double) { return g.tail_ahead() && g.off_tail(p.p, p.p, p.p + p.v * 0.7, 2.2) < 2.2; });
    snake("snake_over", 1, [](const Snake& g, const Pose&, const Scene&, double t) { static double t0; if (g.state() != Snake::kOver) t0 = t; return g.state() == Snake::kOver && g.score() >= 8 && t - t0 > 0.3; });
    // Floating Island: from the take-off's side, before each kind of lit entrance, in a tunnel, from under it, and from over its shaft.
    {
        static double lit_m = 1e9, mid_m = 1e9, in_s = 0;
        static int leg = 0;
        auto rock = [&](const char* name, std::function<bool(const SkyRock&)> when, int path) {
            add(name, [](Extras& x) { x.game = GameId::kSkyRock; }, false, 0, [when = std::move(when)](const Session& s, const Scene&, double) {
                const SkyRock& g = *static_cast<const SkyRock*>(s.games().game());
                return g.up() && when(g);
            });
            cases.back().fly = [path](ar_pilot::Pilot& q, Session& s) {
                const SkyRock& g = *static_cast<const SkyRock*>(s.games().game());
                if (!g.up()) { lit_m = mid_m = 1e9; leg = 0; in_s = 0; q.to({ 0, 0, -12 }, 6); return; }
                mid_m = norm(g.middle() - q.p);
                lit_m = g.running() < 0 ? norm(g.tunnel(g.lit()).mouth(g.lit_end()) - q.p) : 1e9;
                in_s = g.running() < 0 ? 0 : in_s + 0.01;
                if (path) {   // to under it or over it, at a side, and then looking at it
                    const Vec3 m = g.middle(), side = m + Vec3{ -m.x, -m.y, 0 } * ((g.half() + (path == 3 ? 75 : 12)) / std::hypot(m.x, m.y));
                    const Vec3 from = { side.x, side.y, path == 1 ? -5.0 : -(g.top() + (path == 2 ? 14 : 24)) };
                    if (leg == 0 && norm(from - q.p) < 3) leg = 1;
                    if (leg == 0) { q.to(from, 9); return; }
                    q.steer((m - q.p) * (1.5 / mid_m));   // (slowly: its nose is turned to it)
                    if (path == 1) q.pitch = std::min(20.0, q.pitch + 3); else q.pitch = std::max(path == 2 ? -55.0 : -38.0, q.pitch - 3);
                    in_s = leg == 1 ? in_s + 1 : 0;
                    if (++leg > 200) leg = 1000;
                    return;
                }
                ar_pilot::fly_game(q, s, 11);
            };
        };
        rock("rock_far", [](const SkyRock&) { return leg == 1000; }, 3);
        rock("rock_near", [](const SkyRock&) { return lit_m < 34; }, 0);
        rock("rock_mouth", [](const SkyRock& g) { return g.tunnel(g.lit()).kind != SkyRock::kShaft && lit_m < 9; }, 0);
        rock("rock_inside", [](const SkyRock& g) { return g.running() >= 0 && g.tunnel(g.running()).kind == SkyRock::kCurved && in_s > 0.9; }, 0);
        rock("rock_exit", [](const SkyRock& g) { return g.running() >= 0 && g.tunnel(g.running()).kind == SkyRock::kCurved && in_s > 2.4; }, 0);
        rock("rock_shaft", [](const SkyRock& g) { return g.tunnel(g.lit()).kind == SkyRock::kShaft && lit_m < 8; }, 0);
        rock("rock_drop", [](const SkyRock& g) { return g.running() >= 0 && g.tunnel(g.running()).kind == SkyRock::kShaft && in_s > 0.6; }, 0);
        rock("rock_below", [](const SkyRock&) { return leg == 1000; }, 1);
        rock("rock_above", [](const SkyRock&) { return leg == 1000; }, 2);
    }
    // Lockdown: one taking aim, some downed, and an overseer.
    auto lock = [&](const char* name, std::function<bool(const Lockdown&, double t)> when) {
        add(name, [](Extras& x) { x.game = GameId::kLockdown; }, false, 0, [when = std::move(when)](const Session& s, const Scene&, double t) {
            return when(*static_cast<const Lockdown*>(s.games().game()), t);
        });
    };
    lock("lockdown_warden", [](const Lockdown& g, double t) { return g.aimed() >= 0 && g.machine(g.aimed()).kind == Lockdown::kWarden && t - g.machine(g.aimed()).born > 1.2; });
    lock("lockdown_down", [](const Lockdown& g, double t) { static double t0; static int n; if (g.downed() != n) { n = g.downed(); t0 = t; } return n >= 6 && t - t0 > 0.25; });
    lock("lockdown_overseer", [](const Lockdown& g, double t) { return g.aimed() >= 0 && g.machine(g.aimed()).kind == Lockdown::kOverseer && t - g.machine(g.aimed()).born > 1.6; });
    add("ceiling_near", [&](Extras& x) { limit(x, 120, "FRANCE"); }, false, 104, after(45));
    add("ceiling_over", [&](Extras& x) { limit(x, 120, "FRANCE"); }, false, 127, after(50));
    add("ceiling_unknown", [&](Extras& x) { limit(x, 0, "NO LIMIT KNOWN FOR KENYA"); }, false, 0, after(2));
    add("map", [](Extras& x) { x.map = true; }, true, 12, after(50));
    add("map_lost", [](Extras& x) { x.map = true; }, true, 12, after(45), true);
    add("ghost", [](Extras& x) { x.ghost = true; x.rabbit = 0.05; }, true, 12, after(75));
    add("all", [&](Extras& x) { x.ghost = x.map = true; x.rabbit = 0.05; limit(x, 30, "SET BY YOU"); }, true, 12, after(75));
    add("all_popup", [&](Extras& x) { x.game = GameId::kPopup; x.map = true; limit(x, 30, "SET BY YOU"); }, false, 0, [](const Session&, const Scene& s, double t) { return t > 40 && s.game.bar < 0.6; });
    add("turning", [&](Extras& x) { x.map = true; limit(x, 122, "CANADA"); }, false, 12, after(20));
    cases.back().turning = true;
    add("waiting", [&](Extras& x) { x.map = true; limit(x, 122, "CANADA"); }, false, 12, after(20));
    cases.back().waiting = true;
    add("turning_race", [&](Extras& x) { x.map = true; limit(x, 122, "CANADA"); }, true, 12, after(45));
    cases.back().turning = true;
    // The way of the last flight, and of the last three, on the next one.
    add("lines", [](Extras& x) { x.lines = 1; }, false, 10, after(12));
    cases.back().flown = 1;
    add("lines_three", [](Extras& x) { x.lines = 3; }, false, 10, after(24));
    cases.back().flown = 3;
    add("lines_race", [](Extras& x) { x.lines = 1; }, true, 12, after(20));
    cases.back().flown = 1;
    // The play area: flown round at 60 m, a corner now and then; and a game in it.
    add("area_first", [](Extras&) {}, false, 10, after(6));
    cases.back().does = { { 2.5, "area new" } };
    add("area_making", [](Extras&) {}, false, 10, after(50.6));
    cases.back().does = { { 2.5, "area new" }, { 20, "user1 press" }, { 35, "user1 press" }, { 50, "user1 press" } };
    add("area_done", [](Extras&) {}, false, 10, after(66));
    cases.back().does = { { 2.5, "area new" }, { 20, "user1 press" }, { 35, "user1 press" }, { 50, "user1 press" }, { 64, "user1 press" }, { 65, "user1 hold" } };
    add("area_small", [](Extras& x) { x.game = GameId::kTower; x.map = true; }, false, 0, after(5.5));
    cases.back().does = { { 2.5, "KA 0 20 20 8 33 20 8 33 33 8 20 33 8" } };
    add("area_coins", [](Extras& x) { x.game = GameId::kCoins; x.map = true; }, false, 0, after(16));
    cases.back().does = { { 2.5, "KA 0 -50 -40 8 60 -50 8 70 40 8 0 60 8 -45 30 8" } };
    r.osd->test_ar([](Scene* out) { out->clear(); });
    r.video(6000);   // out of the idle screen
    const char* only = getenv("UI_SIM_ONLY");
    const bool walk_only = getenv("HUD_SHOT_WALK") != nullptr;   // (none of the flights: the walk through the panel alone)
    for (const Case& c : cases) {
        if (walk_only || (only && (std::string("ar_") + c.name).rfind(only, 0) != 0)) continue;
        Session s;
        SessionConfig sc;
        sc.lens = Lens::fisheye_hfov(1920, 1080, 127);
        s.configure(sc);
        s.set_layers(c.gates, false, c.lost || c.x.map);
        s.set_extras(c.x);
        if (c.gates) {
            std::vector<GateNed> g(5);
            for (int i = 0; i < 5; i++) {
                const double a = 2 * kPi * i / 5;
                g[i].c = { 45 * std::cos(a), 45 * std::sin(a), -10 - 2 * std::sin(a) };
                g[i].size = 6;
            }
            smooth_headings(&g);
            s.set_gates(g, 0);
        }
        ar_pilot::Pilot q;
        Scene scene, shown;
        auto step = [&] { q.feed(s); s.frame(q.t, &scene); };
        for (int i = 0; i < 200; i++) { q.to({}, 1, true); step(); }
        for (int n = 0; n < c.flown; n++) {   // flights before, each a little different; then the battery is changed
            s.set_armed(q.t, true);
            for (const double t0 = q.t; q.t < t0 + 60; step()) {
                const double a = (q.t - t0) * 0.2;
                q.to({ (42 + 6 * n) * std::cos(a), (42 - 5 * n) * std::sin(a), -10 - 4 * std::sin(a * 2 + n) }, 9);
            }
            s.set_armed(q.t, false);
            q = ar_pilot::Pilot();
            for (int i = 0; i < 200; i++) { q.to({}, 1, true); step(); }
        }
        size_t did = 0;
        bool done = c.when(s, scene, q.t);
        if (!done) s.set_armed(q.t, true);
        while (!done && q.t < 300) {
            if (c.gates) {   // round the course, each lap a little differently
                const int lap = s.race().laps();
                const Vec3 to = s.gates()[s.race().next_gate()].c + Vec3{ 0, 0, lap % 2 ? 1.5 : 0 };
                q.to(to, s.race().has_best() ? 9.0 : 10.0);
            } else if (c.x.game != GameId::kNone && -q.p.z < 9 && q.t < 8) q.to({ 0, 0, -10 }, 6);
            else if (c.fly) c.fly(q, s);
            else if (c.x.game != GameId::kNone) ar_pilot::fly_game(q, s, 11);
            else q.to({ 60 * std::cos(q.t * 0.1), 60 * std::sin(q.t * 0.1), -c.height }, 7);
            for (; did < c.does.size() && q.t >= c.does[did].first; did++) {
                const auto& d = c.does[did];
                std::string reply;
                if (d.second[0] == 'K') s.play(d.second, nullptr); else s.command(q.t, d.second, &reply);
            }
            step();
            done = c.when(s, scene, q.t);
        }
        if (c.lost) s.lost_scene(&scene);
        scene.race.turning = c.turning;
        scene.race.waiting = scene.race.no_heading = c.waiting;
        r.osd->test_ar([&](Scene* out) { *out = scene; });
        r.scene_shot((std::string("ar_") + c.name).c_str(), 300);
        printf("  t %.1f  %d vertices  [%s | %s | %s] [%s] [%s %s]\n", q.t, scene.mesh.vertices(), scene.game.title, scene.game.sub, scene.game.flash,
               scene.ceiling.text, scene.map.range, scene.map.line);
    }
    r.osd->test_ar(nullptr);
    if (only) return;
    // AR as a pilot goes through it, on what this rig's receiver knows: off, Up, Up, and back down.
    const int kUp = 0x101, kDown = 0x102, kLeft = 0x104, kRight = 0x103, kOk = 13;
    telem.arm = false;
    r.osd->test_set_telem(&telem);
    r.video(600);
    r.key(kDown, 600);   // (Home Point is on in this rig's settings)
    r.scene_shot("ar_off", 0);
    r.key(kUp, 600);
    r.scene_shot("ar_strip_new", 0);
    r.key(kUp, 40);
    r.scene_shot("ar_panel", 600);
    if (getenv("HUD_SHOT_MODS")) {
        // With the pilot's mods of that folder on (made-up ones, of every kind): the panel with a game's card, then
        // its page, and from its REMOVE THIS MOD (over the last row) the list of them by kind.
        for (int i = 0; i < 9; i++) r.key(kRight, 80);   // (the first of them, after the nine games)
        r.key(kOk, 80);
        r.scene_shot("ar_panel_modkit", 600);
        r.key(kOk, 80);
        r.scene_shot("ar_page_modkit", 600);
        for (int k : { kDown, kDown, kDown, kDown, kDown, kDown, kDown, kDown, kDown, kUp, kOk }) r.key(k, 80);
        r.scene_shot("ar_mods_by_kind", 600);
        r.key(kDown, 300);
        r.scene_shot("ar_mods_by_kind_next", 0);
        return;
    }
    // No game is on: the cursor is on the first game, and Pop-up Gates is the one after it.
    for (int k : { kRight, kOk }) r.key(k, 80);   // Pop-up Gates: a game with no options, no page
    r.scene_shot("ar_panel_popup", 600);
    for (int k : { kDown, kRight, kRight, kRight, kRight, kOk, kOk, kRight, kRight }) r.key(k, 80);   // ALL SETTINGS: Room Size, the first of them, and two on
    r.scene_shot("ar_room_picking", 600);
    r.key(kOk, 80);
    r.scene_shot("ar_panel_indoor", 600);
    // AR Gates: OK turns it on, OK again opens its page; its first row opens AR Courses.
    r.key(OSD::kKeyBack, 80);
    for (int k : { kUp, kLeft, kOk }) r.key(k, 80);
    r.scene_shot("ar_panel_gates_on", 600);
    r.key(kOk, 60);
    r.scene_shot("ar_page_gates_opening", 0);   // (a few pictures in: on its way)
    r.scene_shot("ar_page_gates", 600);
    r.key(kOk, 300);
    r.scene_shot("ar_panel_courses", 600);
    r.key(OSD::kKeyBack, 300);
    for (int k : { kDown, kOk, kDown, kRight, kDown, kRight, kRight }) r.key(k, 80);   // Ghost Quad on, Ghost Lines the last one, Pace Rabbit 2 %
    r.scene_shot("ar_page_gates_set", 600);
    r.key(OSD::kKeyBack, 60);
    r.scene_shot("ar_page_gates_closing", 0);
    r.scene_shot("ar_panel_gates_back", 600);   // (the cursor on the same game)
    // Air Race: its level and its gates' distance, then back to defaults.
    for (int k : { kRight, kRight, kRight, kRight, kOk, kOk, kRight, kRight, kDown, kRight }) r.key(k, 80);
    r.scene_shot("ar_page_air_race", 600);
    for (int k : { kDown, kDown, kOk }) r.key(k, 80);
    r.scene_shot("ar_page_air_race_defaults", 600);
    r.key(OSD::kKeyBack, 300);
    for (int k : { kLeft, kLeft, kLeft, kOk }) r.key(k, 80);   // Pop-up Gates again
    for (int k : { kDown, kLeft, kOk }) r.key(k, 80);   // Signal Map on
    r.scene_shot("ar_panel_extras", 600);
    r.key(kOk, 80);
    r.key(kDown, 600);
    r.scene_shot("ar_strip_back", 0);
    r.key(kDown, 600);
    r.scene_shot("ar_off_again", 0);
    r.key(kUp, 600);   // as it was
    r.key(kUp, 600);
    // What it says of quads: a GPS and a barometer with satellites, then a whoop without.
    r.air.takes_ar = r.air.info.kestrel = true;
    r.publish();
    auto heard = [&](unsigned sensors, int sats, const char* name) {
        for (int i = 0; i < 6; i++) {
            r.fc_answer(2, { 'B', 'T', 'F', 'L' });
            std::vector<uint8_t> st(22, 0), gps(16, 0);
            st[4] = (uint8_t)sensors;
            r.fc_answer(101, st);
            gps[0] = sats >= 6; gps[1] = (uint8_t)sats;
            if (sats) r.fc_answer(106, gps);
            r.video(100);
        }
        r.scene_shot(name, 0);
    };
    heard(1 | 2 | 8, 4, "ar_panel_gps_waiting");
    heard(1 | 2 | 8, 14, "ar_panel_gps");
    heard(1, 0, "ar_panel_whoop");
    r.key(OSD::kKeyBack, 300);
    heard(1, 0, "ar_strip_whoop");
    telem.arm = true;   // the strip leaves some seconds after the arming, and is back on the ground
    r.osd->test_set_telem(&telem);
    r.scene_shot("ar_strip_arming", 450);   // its outline turning with the blades' rails
    heard(1, 0, "ar_strip_armed");
    for (int i = 0; i < 9; i++) heard(1, 0, i < 8 ? "ar_strip_flying" : "ar_strip_gone");
    telem.arm = false;
    r.osd->test_set_telem(&telem);
    heard(1, 0, "ar_strip_landed");
}

}  // namespace

int main(int argc, char** argv) {
    // DISPLAY > Refresh Sync, as the VRX Pro has it (platform/pc.cpp): before
    // anything asks platform::caps().
    setenv("KESTREL_SIM_REFRESH_SYNC", "1", 1);
    if (argc < 2) {
        fprintf(stderr, "usage: %s OUTDIR [canopy|arena|arena_full|off|scenes|analog|analog_canopy|analog_wings|ar|sim|idle] [render node]\n", argv[0]);
        return 2;
    }
    const std::string style = argc > 2 ? argv[2] : "canopy";
    const char* node = argc > 3 ? argv[3] : "/dev/dri/renderD128";
    const bool scenes_only = style == "scenes";
    const int analog_hud = style == "analog_canopy" ? 1 : style == "analog_wings" ? 2 : 0;
    const bool analog = style == "analog" || analog_hud, ar_only = style == "ar", idle_only = style == "idle", float_only = style == "float";
    const int overlay = style == "off" ? 0 : (style == "canopy" || scenes_only || analog || ar_only || idle_only || float_only || style == "sim") ? 1 : style == "arena" ? 2 : style == "arena_full" ? 3 : -1;
    if (overlay < 0) { fprintf(stderr, "unknown style %s\n", style.c_str()); return 2; }
    const char* hs = getenv("HUD_SHOT_HEIGHT");
    const int screen_h = hs && atoi(hs) == 720 ? 720 : 1080, screen_w = screen_h == 720 ? 1280 : 1920;
    // The render node, or failing that (or asked) Mesa's software rasteriser.
    const int fd = getenv("HUD_SHOT_SURFACELESS") ? -1 : open(node, O_RDWR | O_CLOEXEC);
    const bool surfaceless = fd < 0;
    if (surfaceless && !getenv("HUD_SHOT_SURFACELESS"))
        fprintf(stderr, "%s: %s - drawing on the software rasteriser (surfaceless EGL)\n", node, strerror(errno));

    // The settings it starts with: what the goggle has by default, but the
    // clock (which would differ between two runs), the background clip and
    // the HUD style asked for.
    // The idle screen's background, from HUD_SHOT_ASSETS (a background.png
    // of the caller's) - none on a PC otherwise.
    if (const char* assets = getenv("HUD_SHOT_ASSETS")) osd_set_assets_dir(assets);
    // float: the background read as the goggle reads it (app/main.cpp), before
    // the OSD is made - only that way is it known to cover the whole screen,
    // and only then is the logo's part drawn alone. It needs HUD_SHOT_ASSETS.
    if (float_only) osd_prefetch_assets_async();
    Settings settings;
    settings.set(hud::setting::clock_show, 0);
    settings.set(hud::setting::bg_video_enabled, false);
    settings.set(hud::setting::hud_overlay, overlay);
    if (analog_hud) settings.set(hud::setting::hud_analog, analog_hud);
    if (ar_only) settings.set(hud::setting::ar_home, true);   // (any of them: the AR is drawn)
    if (ar_only) settings.set(Setting<bool>{ "ar_runner", false }, true);   // (kept by an older fpvOS, for a game that is gone: no game is on)
    if (const char* mods = getenv("HUD_SHOT_MODS")) settings.set(hud::setting::mods_dir, std::string(mods));   // (the pilot's mods: a folder of them)
    if (analog) settings.set(region::setting::time_zone, std::string("Europe/Paris"));   // rules to hatch
    zones::load(settings);

    // A 1080p screen with nothing behind it: the OSD's frames are drawn into
    // GBM buffers on the render node and never shown.
    auto dev = std::make_shared<DrmDevice>(settings);
    dev->drm_fd = fd;
    dev->output_list = new modeset_output();
    dev->output_list->mode.hdisplay = screen_w;
    dev->output_list->mode.vdisplay = screen_h;
    dev->output_list->mode.vrefresh = 60;
    // What a 1080p60 screen lists (display/drm.hpp's test_modes): Screen
    // Mode, Calibrate Screen and Refresh Sync read it as the VRX Pro's.
    // Refresh Sync as main.cpp starts it (platform/kms_gles.cpp): the saved
    // value, AUTO by default (display/settings.hpp).
    dev->set_sync_mode(settings.get(display::setting::display_lock("")));
    dev->test_modes = {{screen_w, screen_h, 60}, {screen_w, screen_h, 50}, {screen_w, screen_h, 30},
                       {1280, 720, 60}, {1280, 720, 50}};
    if (surfaceless ? !GlContext::instance().init_surfaceless() : !GlContext::instance().init(fd, false)) return 1;
    if (surfaceless) printf("GL renderer: %s\n", "(surfaceless)");

    Rig r;
    r.out = argv[1];
    if (analog) {
        // The analog receiver on, F4 tuned and locked, a search finished: a level
        // on every channel near a few transmitters, two pictures found.
        gnd::AnalogState& a = r.analog.s;
        a.installed = true;
        a.mode = gnd::ANALOG_ON;
        a.freq_mhz = 5800;
        a.locked = true;
        a.cn_db = 21.0f;
        a.quality = 78;
        a.search_finished = true;
        const int tx[] = {5800, 5658, 5917}, pw[] = {85, 55, 35};
        for (int i = 0; i < gnd::kAnalogBandCount * 8; i++) {
            const int f = gnd::kAnalogBands[i / 8].mhz[i % 8];
            int lv = 4 + (i * 7) % 9;
            for (int k = 0; k < 3; k++) lv = std::max(lv, pw[k] - std::abs(f - tx[k]) * 3);
            a.level[i] = (uint8_t)std::clamp(lv, 0, 100);
            a.picture[i] = (f == 5800 || f == 5658) ? 1 : 0;
        }
        r.parts.analog = &r.analog;
    }
    std::atomic<bool> stop{false};
    std::unique_ptr<display::HudLayer> layer;
    if (surfaceless) layer.reset(new PbufferLayer(screen_w, screen_h));
    else layer = platform::make_hud_layer(*dev);
    OSD osd(r.parts, settings, dev, platform::make_canvas(), std::move(layer), 1000, &stop, false);
    r.osd = &osd;
    // The VRX Pro's buzzer, as app/input.cpp says it has one: ALERTS'
    // sounds, as the AR9311 sim's (menu_caps beeper).
    osd.set_has_beeper(true);
    osd.set_frame_hook([](int w, int h) {
        if (!g_want) return;
        g_w = w; g_h = h;
        std::vector<uint8_t> raw((size_t)w * h * 4);
        glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, raw.data());
        g_pixels.resize(raw.size());
        for (int y = 0; y < h; y++)   // bottom row first in GL
            memcpy(&g_pixels[(size_t)y * w * 4], &raw[(size_t)(h - 1 - y) * w * 4], (size_t)w * 4);
    });
    // The camera's modes, as main() gives them (the VIDEO tab).
    osd.set_video_modes(sky::menu_modes());
    osd.test_init();
    // Each scene sets its readings at its shot: the 4 Hz hold would show the
    // ones before on one engine and not the other, whose clocks step apart
    // (the hold has its own tests: ui/preferences_tests.cpp, flight_replay_test).
    osd.set_figure_hold_us(0);

    if (idle_only) {
        for (int i = 0; i < 17; i++) {
            char name[32];
            snprintf(name, sizeof name, "idle_%04d", i * 500);
            r.scene_shot(name, 0);
            for (int k = 0; k < 14; k++) { osd.test_frame(); std::this_thread::sleep_for(std::chrono::milliseconds(33)); }
        }
        if (getenv("HUD_SHOT_AR")) {   // AR's strip and panel over it, no quad linked
            for (const char* name : { "idle_ar_strip", "idle_ar_panel" }) { r.key(0x101, 600); r.scene_shot(name, 600); }
            return 0;
        }
        for (int i = 0; i < 400 && !osd.test_zooming(); i++) r.video(16);
        // (one picture of it: writing one takes longer than the zoom does)
        const char* at = getenv("HUD_SHOT_ZOOM_MS");
        std::this_thread::sleep_for(std::chrono::milliseconds(at ? atoi(at) : 150));
        r.scene_shot("zoom", 0);
        return 0;
    }
    if (float_only) {
        // At a moment s: drawn as asked, and its pixels.
        auto at = [&](double s, bool part) {
            osd.test_float(s, part);
            g_want = true;
            osd.test_frame();
            g_want = false;
            return g_pixels;
        };
        int bad = 0;
        for (const bool menu : {false, true}) {
            if (menu) { r.key(OSD::kKeyBack, 1200); r.key(13, 1200); }
            at(20, false);
            double part_ms = 0, whole_ms = 0, share = 0;
            int parts = 0;
            for (int i = 1; i <= 24; i++) {
                const double s = 20 + i * 0.7;   // (0.7 s of drift between two: more than any two frames)
                const auto t0 = std::chrono::steady_clock::now();
                const auto part = at(s, true);
                const auto t1 = std::chrono::steady_clock::now();
                const hud::Box a = osd.test_area();
                if (!a.empty()) { parts++; share += (double)(a.x1 - a.x0) * (a.y1 - a.y0) / (g_w * g_h); }
                if (i % 6) continue;             // the parts drawn over one another in between
                const auto t2 = std::chrono::steady_clock::now();
                const auto whole = at(s, false);
                const auto t3 = std::chrono::steady_clock::now();
                part_ms += std::chrono::duration<double, std::milli>(t1 - t0).count();
                whole_ms += std::chrono::duration<double, std::milli>(t3 - t2).count();
                size_t off = 0;
                for (size_t k = 0; k < whole.size(); k += 4) off += memcmp(&whole[k], &part[k], 4) != 0;
                if (off) { bad++; printf("%s %.1f s: %zu pixels differ\n", menu ? "menu" : "idle", s, off); }
            }
            if (parts != 24) bad++;
            printf("%s: %d of 24 drawn in part, %.0f%% of the screen; %.1f ms, whole %.1f ms here\n", menu ? "menu" : "idle",
                   parts, 100 * share / std::max(1, parts), part_ms / 4, whole_ms / 4);
            at(20, false);
            write_pam(r.out + (menu ? "/float_menu.pam" : "/float_idle.pam"));
            write_png(r.out + (menu ? "/float_menu.png" : "/float_idle.png"));
        }
        return bad ? 1 : 0;
    }
    if (ar_only) {
        ar_scenes(r);
        return 0;
    }
    if (style == "sim") {
        const char* dvr = getenv("HUD_SHOT_DVR");
        const char* at = getenv("HUD_SHOT_SIM");
        if (!dvr || !at) { fprintf(stderr, "sim: HUD_SHOT_DVR and HUD_SHOT_SIM\n"); return 2; }
        dvr_lib::set_dir(dvr);
        const int kUp = 0x101, kDown = 0x102, kLeft = 0x104, kRight = 0x103, kOk = 13, kBack = OSD::kKeyBack;
        osd.set_video_resolution(1920, 1080);
        r.video(2500);
        r.key(kBack, 1500);
        r.key(kLeft, 1200);
        r.key(kOk, 1500);
        osd.test_clip_at(atof(at));
        r.shot("sim_playing");
        r.key(kUp, 1500);
        r.shot("sim_panel");
        // The card the cursor is on, then OK on the one that is on: the panel goes.
        auto choose = [&](const char* name) { r.key(kOk, 300); r.key(kOk, 5000); r.shot(name); };
        choose("sim_first");
        r.key(kUp, 800);
        for (int i = 0; i < 5; i++) r.key(kRight, 100);
        choose("sim_sixth");
        r.key(kUp, 800);
        r.key(kDown, 300);
        r.shot("sim_panel_on");
        r.key(kLeft, 100);
        choose("sim_eleventh");
        osd.test_clip_at(1e5);      // where the flight has nothing
        r.shot("sim_nothing");
        r.key(kBack, 1500);
        r.key(kBack, 1500);
        r.shot("sim_closed");
        return 0;
    }
    if (scenes_only) {
        // The simulator's scenes, each from the state the one before left:
        // the menu folded, then the scene's link, flight, recording, icons,
        // latency and menu tab set, and a settled frame taken.
        using kestrel_ui::sim::Link;
        const int kRight = 0x103, kLeft = 0x104, kOk = 13, kBack = OSD::kKeyBack;
        bool menu_open = false, picker_only = false, in_image = false, in_page = false, in_check = false;
        // HUD_SHOT_SCENES=ar_p: only the scenes whose name starts so (the others' state is not needed by them).
        const char* only_scenes = getenv("HUD_SHOT_SCENES");
        const int kDown = 0x102;
        osd.set_video_resolution(1920, 1080);
        for (const auto& sc : kestrel_ui::sim::scenes()) {
            if (only_scenes && std::strncmp(sc.name, only_scenes, std::strlen(only_scenes)) != 0) continue;
            // Back out of it: a tab, then the picker (the picker alone: once).
            if (in_image) { r.key(kBack); in_image = false; }   // VIDEO > Image: to the menu
            if (in_check) { r.key(kBack); in_check = false; }   // ...Quad Check: to all settings
            if (in_page) { r.key(kBack); in_page = false; }     // AR's panel, a game's page: to the panel
            if (menu_open) { r.key(kBack); if (!picker_only) r.key(kBack); menu_open = false; picker_only = false; }
            osd.test_launcher(nullptr);
            // Arm state and recording let go for a frame (ui/sim_scenes.hpp).
            {
                BfTelem t;
                // With no air unit, none heard - not the scrape of an earlier
                // scene's FC screen (betaflight_osd's DISARMED and ACRO).
                if (sc.link != Link::None) osd.test_set_telem(&t); else osd.test_silence_telem();
                DvrRecorder::instance().test_force_recording(false);
                // The flight controller's screen cleared - over the link, so
                // only with an air unit there: with none, the clear would be
                // the flight controller heard, and an idle scene would show
                // the panels of an aircraft that never was.
                // With none, the screen and what was read off it are let go
                // as when an aircraft goes away (MspOsd::reset_screen), or an
                // earlier scene's text (DISARMED, ACRO) is what it reads.
                if (sc.link != Link::None) r.fc_screen({});
                else osd.test_reset_fc_screen();
                r.frames(50);
            }
            // The scene starts on the clock's 400 ms grid (ui/sim_scenes.hpp):
            // the HUD's clock (get_time_us, CLOCK_MONOTONIC) waited for.
            {
                const uint64_t phase = kestrel_ui::monotonic_us() % kestrel_ui::sim::kPhaseUs;
                if (phase) std::this_thread::sleep_for(std::chrono::microseconds(kestrel_ui::sim::kPhaseUs - phase));
            }
            const auto t0 = std::chrono::steady_clock::now();
            auto elapsed = [&] {
                return (int)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
            };
            // The scene's state put on the parts (first: all of it; a step's
            // later: what a step changes, the latency kept unless it moved).
            auto put = [&](const kestrel_ui::sim::Scene& s, const kestrel_ui::sim::Scene* was) {
                const bool up = s.link == Link::Up;
                // A step closing the picker: BACK, as a pilot.
                if (was && was->menu_pick >= 0 && s.menu_pick < 0 && picker_only) {
                    osd.handle_key(kBack); menu_open = picker_only = false;
                }
                // The picture's size as the decoder last gave it
                // (display/renderer.cpp): none before a picture, kept through
                // a loss - as the AR9311 sim's backend.video.
                const bool pictures = up && !s.camera_hot;   // the camera off for heat: none
                if (pictures) osd.set_video_resolution(1920, 1080);
                else if (!was) osd.set_video_resolution(0, 0);
                r.st.link.state = up ? gnd::kLinkUp : 0;
                // The radio reporting (active, stamped each frame: video()),
                // as the AR9311 sim's: its menus' rows need it for an air unit.
                r.st.link.active = s.link != Link::None;
                r.st.link.last_update_ms = kestrel_ui::monotonic_us() / 1000;
                r.st.link.snr = s.snr_db;
                r.st.link.mcs = r.st.link.rx_mcs_val = s.mcs_index();
                r.st.link.rx_data_rate_kbps = (uint32_t)(s.link_mbps * 1000.0f);
                r.st.link.tx_freq = r.st.link.rx_freq = s.freq_mhz;
                r.st.link.bw_step = s.bw_step();
                r.st.link.air_pwr_mw = s.gt_pro_mw ? s.gt_pro_mw : s.air_mw;
                r.st.link.gains_cur = s.gains_cur; r.st.link.gains_max = s.gains_max;
                r.st.link.fec_error = s.fec_error;
                r.st.video_mbps = pictures ? s.video_mbps : 0.0f;
                r.st.dist_m = up ? s.dist_m : -1;
                r.st.rf_caps = gnd::RF_CAP_POWER | gnd::RF_CAP_MCS | gnd::RF_CAP_BW | gnd::RF_CAP_CHAN;
                r.st.max_bw_mhz = 40;   // a receiver's own default (bsp.hpp), as the AR9311 sim's
                const bool known = s.link != Link::None;
                r.air.info.version = r.air.info.kestrel = known;
                r.air.vtx_temp_valid = known;
                r.air.vtx_cpu_c = s.vtx_c;
                r.air.vtx_camera_hot = known && s.camera_hot;
                r.air.low_power = s.standby;
                if (!was || was->p1_fov != s.p1_fov || was->aspect_4x3 != s.aspect_4x3 ||
                    was->camera_said != s.camera_said || was->lite_1080p120 != s.lite_1080p120 || was->lite_1080p50 != s.lite_1080p50) {
                    const int lite = s.aspect_4x3 ? 17 : s.lite_1080p120 ? 9 : s.lite_1080p50 ? 6 : -1;
                    sim_lite_plus(r.camera.s, r.air, lite);
                    if (lite < 0) sim_p1_fov(r.camera.s, r.air, s.p1_fov);
                    sim_camera_said(r.camera.s, r.air, s.camera_said);
                    r.camera.publish();
                }
                if (!was || was->gt_pro_mw != s.gt_pro_mw) {
                    sim_gt_pro(r.air_radio.s, s.gt_pro_mw);
                    r.air_radio.publish();
                }
                r.video_on = pictures;
                r.lat_ms = s.latency_ms;
                r.strips = s.strips;
                for (int i = 0; i < kLatSlices; i++) r.strip_ms[i] = s.strip_ms[i];
                if (!was || was->latency_ms != s.latency_ms || was->strips != s.strips) osd.test_clear_latency();
                osd.test_set_local(s.vrx_temp_c, s.vrx_volts);
                if (s.link == Link::Lost) {
                    // The flight controller's telemetry came over the link:
                    // it stops, its last values left to age (as the AR9311
                    // sim's flight stamp does).
                    osd.test_freeze_telem();
                } else if (known) {
                    BfTelem t;
                    t.arm = s.arm;
                    t.have_timer = s.timer_s >= 0; t.timer_s = s.timer_s < 0 ? 0 : s.timer_s;
                    t.have_cell_v = s.cell_v > 0; t.cell_v = s.cell_v;
                    t.have_amps = s.amps > 0; t.amps = s.amps;
                    t.batt_alert = s.batt_alert;
                    osd.test_set_telem(&t);
                } else {
                    osd.test_silence_telem();
                }
                DvrRecorder::instance().test_force_recording(s.recording, s.rec_direct);
                if (!was || was->usb_storage != s.usb_storage)
                    osd.test_usb_storage(s.usb_storage ? "on SD card, 31.9 GB" : "off turned off");
                wifi_test_force(s.wifi);
                osd.test_prompt(s.calibrate ? cal_scene::prompt(s.calibrate) : best_scene::prompt(s.best), s.out_of_step);
                if (!was || was->theme != s.theme || was->hud != s.hud ||
                    was->bf_osd != s.bf_osd || was->debug != s.debug || was->resources != s.resources ||
                    was->hud_height != s.hud_height || was->hud_inset != s.hud_inset)
                    osd.test_take_prefs(s.prefs());
                osd.test_set_resources(s.ui_rate, s.res);
                if (!s.bf_text.empty() && (!was || was->bf_text != s.bf_text)) {
                    std::vector<std::pair<std::pair<int, int>, std::string>> lines;
                    for (const auto& l : s.bf_text) lines.push_back({l.first, l.second});
                    r.fc_screen(lines);
                }
                r.publish();
            };
            kestrel_ui::sim::Scene state = sc.at(0);
            size_t applied = sc.steps_by(0);
            put(state, nullptr);
            // Pictures until ms from the start, each step put on at its time.
            auto run_to = [&](int ms) {
                for (;;) {
                    const int now_ms = elapsed();
                    if (sc.steps_by(now_ms) != applied) {
                        applied = sc.steps_by(now_ms);
                        const auto next = sc.at(now_ms);
                        put(next, &state);
                        state = next;
                    }
                    if (now_ms >= ms) return;
                    int until = ms;
                    for (const auto& st : sc.steps) if (st.at_ms > now_ms && st.at_ms < until) until = st.at_ms;
                    r.video(std::max(1, until - now_ms));
                }
            };
            r.video(300);
            if (sc.launcher) {   // on the live picture: the strip; Up, the panel
                if (const char* v = getenv("HUD_SHOT_UI_SCALE")) osd.set_ui_scale((float)atof(v));
                auto a = kestrel_ui::ar_launcher_base();
                sc.launcher(a);
                osd.test_launcher(&a);
                r.video(600);
                if (sc.launcher_open) {
                    r.key(0x101, 150);
                    osd.test_launcher(&a, sc.launcher_at, sc.launcher_page, sc.launcher_place);
                    menu_open = picker_only = true;
                    in_page = sc.launcher_at.where == kestrel_ui::ArCursor::Page || sc.launcher_at.where == kestrel_ui::ArCursor::Settings || sc.launcher_at.where == kestrel_ui::ArCursor::Check;
                    in_check = sc.launcher_at.where == kestrel_ui::ArCursor::Check;
                    r.video(1200);   // (all the way up, on a slow machine too)
                }
            }
            if (sc.menu_tab < 0 && sc.menu_pick >= 0) {
                // The picker alone: OK, then the side.
                r.key(kOk, 150);
                r.key(sc.menu_pick == 0 ? kLeft : kRight, 300);
                menu_open = picker_only = true;
            }
            if (sc.menu_tab >= 0) {
                // From the picker, as a pilot: OK, the side, OK, to its first tab, then along.
                const std::vector<int> tabs = sc.ground_tab() ? std::vector<int>{2, 3, 4, 8, 5}
                                                              : std::vector<int>{0, 1, 7, 6};
                r.key(kOk, 150);
                r.key(sc.ground_tab() ? kLeft : kRight, 150);
                r.key(kOk, 150);
                for (int i = 0; i < 5; i++) r.key(kLeft, 60);
                for (size_t i = 0; i < tabs.size() && tabs[i] != sc.menu_tab; i++) r.key(kRight, 60);
                for (int i = 0; i < sc.menu_row; i++) r.key(kDown, 60);
                for (const kestrel_ui::Key k : sc.keys) { osd.handle_key(k); r.video(60); }
                in_image = !sc.keys.empty();
                menu_open = true;
            }
            // Taken at its shot times from the start (whatever the frames cost here).
            const auto times = sc.shot_times();
            for (size_t i = 0; i < times.size(); i++) {
                run_to(times[i]);
                r.scene_shot(sc.shot_name(i).c_str(), 0);
            }
        }
        DvrRecorder::instance().test_force_recording(false);
        stop = true;
        return 0;
    }
    if (analog_hud) {
        auto& a = r.analog.s;
        auto shot = [&](const char* name) { r.analog.publish(); r.shot((style + name).c_str()); };
        osd.test_set_local(55.0f, 12.1f);
        osd.set_video_resolution(1920, 1080);
        a.freq_mhz = 5658; a.antenna = 0; a.ant_a_pct = 52; a.steady_pct = 92; a.opt[gnd::kOptAspect] = 0;
        r.publish(); r.analog.publish();
        r.video(2500);
        shot("");
        a.opt[gnd::kOptAspect] = 1; shot("_wide");
        a.quality = 17; a.steady_pct = 33; a.cn_db = 9; a.antenna = 1; a.ant_a_pct = 7; a.freq_mhz = 5701; shot("_weak");
        a.locked = false; a.quality = a.steady_pct = 0; a.ant_a_pct = -1; shot("_lost");
        stop = true;
        return 0;
    }
    if (analog) {
        const int kUp = 0x101, kDown = 0x102, kRight = 0x103, kOk = 13;
        r.publish();
        r.analog.publish();
        r.frames(500);
        r.key(kOk);                    // the canopy
        r.key(kRight);                 // its right blade, the analog receiver's
        r.key(kOk);                    // RADIO, its first tab
        r.key(kDown);                  // Channel
        r.key(kOk, 800);
        r.shot("analog_spectrum");            // on F4, the channel tuned
        for (int i = 0; i < 8; i++) r.key(kDown, 150);
        r.shot("analog_spectrum_view");       // past band X: VIEW
        r.key(kOk, 800);
        r.shot("analog_grid_view");
        r.key(kUp);
        r.key(kUp);
        r.key(kRight);
        r.shot("analog_grid");
        for (int i = 0; i < 11; i++) r.key(kUp, 150);
        r.key(kRight);
        r.shot("analog_grid_found");          // the SCAN row, the first picture found
        r.key(OSD::kKeyBack, 200);            // closed, and at once opened again: still GRID
        r.key(kOk, 800);
        r.shot("analog_grid_reopened");
        stop = true;
        return 0;
    }

    // No air unit yet: the idle screen.
    r.publish();
    r.frames(500);
    r.shot((style + "_idle").c_str());

    // An air unit linked, and its picture: the HUD over the video.
    r.st.link.state = gnd::kLinkUp;
    r.st.link.snr = 24.5f;
    r.st.link.mcs = 8;
    r.st.link.tx_freq = r.st.link.rx_freq = 5800;
    r.st.link.bw_step = 4;
    r.st.link.air_pwr_mw = 25;
    r.st.video_mbps = 18.0f;
    r.st.dist_m = 42;
    r.air.info.version = true;
    r.air.info.kestrel = true;
    r.air.vtx_temp_valid = true;
    r.air.vtx_cpu_c = 55.0f;
    r.st.rf_caps = gnd::RF_CAP_POWER | gnd::RF_CAP_MCS | gnd::RF_CAP_BW | gnd::RF_CAP_CHAN;
    r.st.max_bw_mhz = 40;   // a receiver's own default (bsp.hpp), as the AR9311 sim's
    r.publish();
    osd.set_video_resolution(1920, 1080);
    // The FC's own screen over it (HUD > Betaflight OSD).
    r.fc_screen({{{1, 2}, "ACRO"}, {{1, 45}, "16.4V"}, {{18, 2}, "00:42"}, {{18, 44}, "12.3A"}, {{9, 24}, "DISARMED"}});
    r.video(2500);
    r.shot((style + "_live").c_str());
    auto weak_link = [&] {
        // A weaker link: MCS 5 on 10 MHz, half the range left - the amber
        // edge and the VIDEO track's colour.
        r.st.link.rx_mcs_val = 7;
        r.st.link.bw_step = 3;
        r.publish();
        r.video(1500);
        r.shot((style + "_weak").c_str());
    };
    // HUD > Trick Score, last so the shots before it are as they were: armed, a double backflip
    // landed, a roll after it (a combo of two, its time running), then disarmed - the card.
    auto tricks = [&] {
        auto& tk = motion::Tricks::get();
        auto land = [&](motion::TrickKind kind, int turns, int dir) {
            motion::Trick t;
            t.kind = kind;
            t.turns = turns;
            t.dir = dir;
            t.points = motion::trick_points(kind, turns);
            motion::trick_name(kind, turns, dir, t.name, sizeof(t.name));
            tk.test_land(t, (int64_t)get_time_ms());
        };
        tk.set_best(2400);
        tk.set_armed(1, (int64_t)get_time_ms());
        land(motion::TrickKind::kFlip, 2, 1);
        r.shot((style + "_trick").c_str());
        land(motion::TrickKind::kRoll, 1, 1);
        r.shot((style + "_trick_combo").c_str());
        tk.set_armed(0, (int64_t)get_time_ms());
        r.shot((style + "_trick_card").c_str());
    };
    if (style != "canopy") {
        weak_link();
        tricks();
        stop = true;
        return 0;
    }

    // The menu: OK wakes the canopy, OK unfolds the blade picked, Left and
    // Right go between its tabs, Down walks a tab's rows, Back folds it.
    const int kUp = 0x101, kDown = 0x102, kRight = 0x103, kLeft = 0x104, kOk = 13, kBack = OSD::kKeyBack;
    r.key(kOk);
    r.shot("menu_awake");
    r.key(kOk);                     // on RADIO, the side's first open
    r.key(kLeft);
    // A P1 Air: its info's cam_ctrl (Scene and Focus greyed), White Balance
    // held at Lock; Max Exposure taken, Strips listed.
    r.air.cam_settings = air::cam_settings_of("rotate,ev,wb,wb_lock,sat,contrast,sharpness,3dnr");
    r.air.features = 0x1000 | 0x2000;
    r.camera.s.awb = -1;
    r.camera.s.camera_n++;
    r.camera.publish();
    r.shot("menu_air_video_p1");
    r.camera.s.awb = 0;
    r.camera.s.camera_n++;
    r.camera.publish();
    r.air.cam_settings = air::kCamAll;
    r.air.features = 0;                 // tab0: no Strips or Max Exposure row
    for (int i = 0; i < 4; i++) {   // the air unit's: VIDEO, RADIO, SERIAL, INFO
        char name[32];
        snprintf(name, sizeof(name), "menu_air_tab%d", i);
        r.shot(name);
        r.key(kRight);
    }
    for (int i = 0; i < 2; i++) r.key(kLeft);   // RADIO
    for (int i = 0; i < 3; i++) r.key(kDown);
    r.shot("menu_radio_rows");
    for (int i = 0; i < 3; i++) r.key(kUp);
    // RADIO > Channel: the channel page, over a scan of the band.
    {
        gnd::ScanSample sc;
        sc.chan_num = 8;
        sc.work_chan = 3;
        for (int i = 0; i < sc.chan_num; i++) {
            sc.freq_mhz[i] = 5740 + 20 * i;
            sc.power_dbm[i] = -95 + 7 * (i % 4);
            sc.usable[i] = 1;
        }
        sc.last_update_ms = kestrel_ui::monotonic_us() / 1000;   // fresh: the page opens on one
        r.radio.scan(sc);
    }
    r.key(kOk, 800);
    r.shot("channel_page");
    r.key(kBack);
    r.key(kBack);
    r.key(kLeft);
    r.shot("menu_ground_picked");
    r.key(kOk);
    for (int i = 0; i < 4; i++) {   // the goggle's: HUD, DISPLAY, DVR, SYSTEM
        char name[32];
        snprintf(name, sizeof(name), "menu_ground_tab%d", i);
        r.shot(name);
        r.key(kRight);
    }
    r.key(kBack);                   // a tab's Back closes the canopy: a second would open the gallery
    r.shot("live_after_menu");
    weak_link();

    // The gallery, given recordings of its own (HUD_SHOT_DVR: a folder of
    // recordings with their thumbnails, made by the caller): Back on the live
    // picture opens it on the live tile, Left goes to a recording, Right past
    // the live tile to the stats tile, OK opens the stats screen. The stats
    // tile and screen chart this run's timing, so those two are not the same
    // between runs; the others are.
    if (const char* dvr = getenv("HUD_SHOT_DVR")) {
        dvr_lib::set_dir(dvr);
        r.key(kBack, 1500);
        r.shot("gallery_live");
        r.key(kLeft, 1200);
        r.shot("gallery_recording");
        // Down on a recording: the delete question, CANCEL lit, then DELETE.
        r.key(kDown, 800);
        r.shot("gallery_delete");
        r.key(kRight, 400);
        r.shot("gallery_delete_lit");
        r.key(kBack, 800);
        r.key(kRight, 1200);
        r.key(kRight, 1200);
        r.shot("gallery_stats_tile");
        r.key(kOk, 1500);
        r.shot("gallery_stats_screen");
        r.key(kBack, 1500);
        r.key(kBack, 1500);
        r.shot("gallery_closed");
    }
    tricks();

    stop = true;
    return 0;
}
