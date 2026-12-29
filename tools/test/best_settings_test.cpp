// Host test of screen/best_settings.hpp and best_flow.hpp: what each goal
// picks on the air units, receivers and screens there are, the figures, and
// the flow - applied, kept, undone, armed, lost, started again half way.
#include <cstdio>
#include <string>
#include <vector>

#include "screen/best_flow.hpp"
#include "screen/best_store.hpp"

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

using namespace screen::best;

// The Video Mode list's indices do not matter here, only that they differ.
static std::vector<CameraMode> lite_plus() {
    return {{0, 720, 50}, {1, 720, 60}, {3, 720, 100}, {4, 864, 120}, {5, 864, 144}, {6, 1080, 50},
            {7, 1080, 60}, {8, 1080, 100, 100}, {9, 1080, 120, 97}, {15, 1080, 60, 98, false}, {17, 1080, 120, 98, false}};
}
static std::vector<CameraMode> p1_air() { return {{1, 720, 60}, {3, 720, 100, 67}, {7, 1080, 60, 100}}; }
static ScreenMode scr(int h, int hz, const char* suffix = "", bool native = true) {
    const int w = h * 16 / 9;
    return {std::to_string(w) + "x" + std::to_string(h) + "@" + std::to_string(hz) + suffix, w, h, hz, native};
}
static Facts vrx(std::vector<CameraMode> c, std::vector<ScreenMode> s) {
    Facts f;
    f.cameras = c; f.screens = s; f.can_sync = true;
    f.link_now = kLinkBalanced; f.frame_now = kWhole; f.kbps_now = 0;
    f.camera_now = 7; f.screen_now = s[0].key;
    return f;
}
static bool is(const Pick& p, int lines, int fps, int h, int hz) {
    if (p.valid && p.camera.lines == lines && p.camera.fps == fps && p.screen.h == h && p.screen.hz == hz) return true;
    std::printf("  picked %s on %s\n", p.camera.label().c_str(), p.screen.label().c_str());
    return false;
}

static void picks() {
    // Glasses with 60 and 120 Hz, a Lite+ with 1080p120.
    Facts f = vrx(lite_plus(), {scr(1080, 60), scr(1080, 120)});
    CHECK(is(pick(f, kSmooth), 1080, 120, 1080, 120));
    // Low latency: as fast, and the smaller picture.
    CHECK(is(pick(f, kLowLatency), 864, 120, 1080, 120));
    CHECK(pick(f, kLowLatency).latency_ms < pick(f, kSmooth).latency_ms - 1);
    CHECK(pick(f, kLowLatency).frame == kWhole && pick(f, kLowLatency).link == kLinkLowLatency);
    CHECK(pick(f, kSmooth).frame == kWhole && pick(f, kSmooth).link == kLinkBalanced);
    // SPLIT is no goal's, even where it runs.
    f.frame_now = kSplit;
    for (int g = 0; g < kGoals; g++) CHECK(pick(f, g).frame == kWhole);
    f.frame_now = kWhole;
    // EARLY FRAME where the receiver has it: LOW LATENCY's, and CUSTOM's at its link.
    f.early = true;
    for (int g : {int(kSmooth), int(kLowLatency), int(kQuality)}) CHECK(pick(f, g).frame == (g == kLowLatency ? kEarly : kWhole));
    CHECK(pick(f, kLowLatency).latency_ms < pick(f, kSmooth).latency_ms - 3.5f);
    f.preset = Preset{864, 120, true, kLinkLowLatency, 0, "1920x1080@120"};
    CHECK(preset_pick(f).frame == kEarly && same(preset_pick(f), pick(f, kLowLatency)));
    f.preset->link = kLinkBalanced;
    CHECK(preset_pick(f).frame == kWhole);
    f.preset.reset();
    f.frame_now = kLeave;
    CHECK(pick(f, kLowLatency).frame == kLeave);
    f.frame_now = kWhole;
    f.early = false;
    // Quality: 60 fps, on the faster screen mode it is in step with.
    CHECK(is(pick(f, kQuality), 1080, 60, 1080, 120) && pick(f, kQuality).link == kLinkQuality);
    // Calibration found 100 Hz: 60 still, for the exposure.
    f.screens.push_back(scr(1080, 100, "!"));
    CHECK(is(pick(f, kQuality), 1080, 60, 1080, 120));
    {   // 60 and 100 Hz.
        Facts g = vrx(lite_plus(), {scr(1080, 60), scr(1080, 100)});
        CHECK(is(pick(g, kLowLatency), 720, 100, 1080, 100) && is(pick(g, kSmooth), 1080, 100, 1080, 100));
    }
    {   // A screen of 100 Hz alone: in step, at the rate nearest 60.
        Facts g = f;
        g.screens = {scr(1080, 100)};
        g.screen_now = g.screens[0].key;
        CHECK(is(pick(g, kQuality), 1080, 50, 1080, 100));
    }
    // ... but the screen converts it: not in step.
    f.screens.back().native = false;
    CHECK(is(pick(f, kQuality), 1080, 60, 1080, 120));
    // A 144 Hz screen.
    f = vrx(lite_plus(), {scr(1080, 60), scr(1080, 144)});
    CHECK(is(pick(f, kSmooth), 864, 144, 1080, 144));
    // A 60 Hz screen: 60, not a rate it cannot show, whatever the goal.
    f = vrx(lite_plus(), {scr(1080, 60)});
    for (int g = 0; g < kGoals; g++) CHECK(is(pick(f, g), g == kLowLatency ? 720 : 1080, 60, 1080, 60) && pick(f, g).in_step);
    // A P1 Air on 60 and 120: nothing at 100, so 60 on 120.
    f = vrx(p1_air(), {scr(1080, 60), scr(1080, 120)});
    CHECK(is(pick(f, kSmooth), 1080, 60, 1080, 120));
    CHECK(is(pick(f, kLowLatency), 720, 60, 1080, 120));
    // ... and an HDZero goggle, 720p100 or 1080p60.
    f = vrx(p1_air(), {scr(1080, 60), scr(720, 100)});
    CHECK(is(pick(f, kSmooth), 720, 100, 720, 100));
    CHECK(is(pick(f, kLowLatency), 720, 100, 720, 100));
    {   // A 720p screen: the larger picture all the same, shrunk to it.
        Facts g = vrx(lite_plus(), {scr(720, 60), scr(720, 120)});
        CHECK(is(pick(g, kLowLatency), 864, 120, 720, 120) && is(pick(g, kSmooth), 1080, 120, 720, 120) && is(pick(g, kQuality), 1080, 60, 720, 120));
    }
    CHECK(is(pick(f, kQuality), 1080, 60, 1080, 60));
    // An AR9311 receiver: no Frame Mode to change.
    f.frame_now = kLeave;
    CHECK(pick(f, kLowLatency).frame == kLeave);
    // Stock radio firmware: no profile, no rate known.
    f.link_now = kLeave;
    CHECK(pick(f, kQuality).link == kLeave && pick(f, kQuality).mbps == 0);
    // 4:3 stays 4:3.
    f = vrx(lite_plus(), {scr(1080, 60), scr(1080, 120)});
    f.camera_now = 15;
    for (int g = 0; g < kGoals; g++) CHECK(!pick(f, g).camera.wide);
    CHECK(is(pick(f, kSmooth), 1080, 120, 1080, 120));
    // Nothing to pick from.
    CHECK(!pick(Facts(), kSmooth).valid && !current(Facts()).valid);
    // A P1 with one mode, on a screen with nothing in step: still a pick, said not in step.
    f = vrx({{3, 720, 100}}, {scr(1080, 60)});
    f.camera_now = 3;
    CHECK(pick(f, kSmooth).valid && !pick(f, kSmooth).in_step);
    CHECK(!out_of_step(f));   // nothing better: no sign
    f = vrx(lite_plus(), {scr(1080, 60)});
    f.camera_now = 8;
    CHECK(out_of_step(f));
    f.camera_now = 1;
    CHECK(!out_of_step(f));   // in step, only not the first choice
}

static void figures() {
    Facts f = vrx(lite_plus(), {scr(1080, 120), scr(1080, 100)});
    auto at = [&](int cam, const char* key, int frame) { return latency_model(*camera_of(f, cam), *screen_of(f, key), frame); };
    // Light to screen as a rig had it, a Lite+ and a VRX Pro (medians, 2026-12-28).
    struct Ran { int lines, fps, hz; float ms; };
    for (const Ran& r : {Ran{864, 120, 120, 26.4f}, {1080, 120, 120, 27.1f}, {720, 100, 100, 27.7f}, {1080, 100, 100, 30.6f},
                         {720, 60, 120, 32.6f}, {1080, 60, 120, 33.6f}, {720, 60, 60, 36.2f}, {1080, 60, 60, 38.3f},
                         {720, 100, 120, 27.5f}, {1080, 100, 120, 30.5f}}) {
        const CameraMode c{1, r.lines, r.fps};
        CHECK(std::fabs(light_ms(c, latency_model(c, scr(1080, r.hz), kWhole)) - r.ms) < 2.0f);
    }
    CHECK(std::fabs(at(8, "1920x1080@100", kWhole) - at(8, "1920x1080@100", kSplit) - 4.4f) < 0.1f);
    // Out of step is no later; 60 fps the HUD has as quick as 100 is not.
    CHECK(at(8, "1920x1080@120", kWhole) <= at(8, "1920x1080@100", kWhole));
    // EARLY FRAME, by the same rig: more at 120 than at 100, nothing at 60.
    const auto early = [&](int lines, int fps) {
        const CameraMode c{0, lines, fps};
        return latency_model(c, scr(1080, fps), kWhole) - latency_model(c, scr(1080, fps), kEarly);
    };
    CHECK(std::fabs(early(864, 120) - 3.3f) < 0.1f && std::fabs(early(1080, 100) - 2.1f) < 0.1f && early(1080, 60) == 0);
    CHECK(light_ms({1, 1080, 60}, 23.6f) > light_ms({1, 720, 100}, 23.3f) + 3);
    // Moved by what this receiver measures now.
    f.camera_now = 8; f.screen_now = "1920x1080@100"; f.latency_ms = 34.0f;
    CHECK(std::fabs(current(f).latency_ms - 41.5f) < 0.01f);   // and half a frame, and the screen's 2.5
    CHECK(pick(f, kSmooth).latency_ms > 37 && pick(f, kSmooth).latency_ms < 41.5f);
    CHECK(std::fabs(video_mbps(f, kLinkBalanced, 0) - 19.8f) < 0.2f);
    CHECK(std::fabs(video_mbps(f, kLinkQuality, 0) - 25.8f) < 0.2f);
    CHECK(video_mbps(f, kLinkQuality, 10000) == 10.0f);
    f.max_mcs = 4;
    CHECK(video_mbps(f, kLinkQuality, 0) == 0);
    f.max_mcs = -1; f.max_bw_mhz = 20;
    CHECK(std::fabs(video_mbps(f, kLinkQuality, 0) - 18.0f) < 0.2f);
}

// A receiver, an air unit and a screen that do what they are asked, or not.
struct Bench {
    Facts f = vrx(lite_plus(), {scr(1080, 60), scr(1080, 120)});
    Live l;
    std::string saved_screen, written, log;
    int saved_goal = kNoGoal, saved_frame = kWhole;
    unsigned units = 0;   // how often a unit was said to be the one on
    bool deaf = false, restarts = false, screen_refuses = false;
    uint64_t now = 1000000;
    Flow flow;
    Bench() {
        f.camera_now = 8;
        l.linked = l.pictures = true;
        l.camera = 8; l.link = kLinkBalanced; l.kbps = 0; l.camera_fps = 100; l.hz = 60;
        wire(flow);
    }
    void wire(Flow& x) {
        x.port.camera = [this](int i) { log += "c" + std::to_string(i) + " "; if (!deaf && l.linked) { l.camera = f.camera_now = i; l.camera_fps = float(camera_of(f, i)->fps); } };
        x.port.link = [this](int v) { log += "l" + std::to_string(v) + " "; l.link = f.link_now = v; };
        x.port.kbps = [this](int v) { log += "b" + std::to_string(v) + " "; l.kbps = f.kbps_now = v; };
        x.port.frame = [this](int v) { f.frame_now = v; };
        x.port.frame_kept = [this](int v) { f.frame_now = saved_frame = v; };
        x.port.sync_auto = [this] { log += "s "; };
        x.port.screen = [this](const std::string& k) { log += k + " "; if (!screen_refuses) go(k); return restarts; };
        x.port.restore = [this] { log += "restore "; f.frame_now = saved_frame; go(saved_screen.empty() ? "1920x1080@60" : saved_screen); return restarts; };
        x.port.keep = [this](int g, const Pick& p, bool screen) {
            saved_goal = f.goal_saved = f.unit_goal = g;
            if (g == kMine) f.preset = preset_of(p);
            if (screen) saved_screen = p.screen.key;
            saved_frame = p.frame; f.unit_last = f.unit_id; log += "keep ";
        };
        x.port.measured = [this](const std::vector<Result>& v) { f.measured = v; };
        x.port.unit = [this] { f.unit_last = f.unit_id; units++; };
        x.port.record = [this](const std::string& r) { written = r; };
        x.port.measure = [](uint64_t) { return Measured{21.6f, 33.2f, 0, 3600}; };
    }
    void go(const std::string& k) { f.screen_now = k; l.hz = float(screen_of(f, k)->hz); }
    void run(double s) { for (int i = 0; i < int(s * 20); i++) { now += 50000; l.holding = pair_in_step(*camera_of(f, l.camera), *screen_of(f, f.screen_now)); flow.facts(f); flow.tick(l, now); } }
    // The card on the goals, on this one (CUSTOM: what it opened on, where that is no goal's).
    void at(int goal) {
        flow.open(f, now); run(1);
        for (int i = 0; i < 4 && flow.at() != kestrel_ui::Fusion::Part::Goals; i++) flow.key(Flow::Key::Up, now);
        for (int i = 0; i < 4 && flow.goal() != goal; i++) flow.key(flow.goal() > goal ? Flow::Key::Left : Flow::Key::Right, now);
    }
    void apply() { at(kSmooth); flow.key(Flow::Key::Enter, now); }
};
using P = Flow::Phase;
using K = Flow::Key;
static const kestrel_ui::Fusion shown(const Bench& b) { return b.flow.view(b.now).fusion; }
using F = kestrel_ui::Fusion::Part;
static std::string scrn(const Bench& b) { const auto f = shown(b); return f.ground[0].value + " " + f.ground[1].value; }
static std::string cam(const Bench& b) { const auto f = shown(b); return f.air[0].value + " " + f.air[1].value; }
static std::string cap(const Bench& b) { return shown(b).air[3].value; }
static std::string latency(const Bench& b) { return shown(b).latency; }
static void press(Bench& b, std::initializer_list<K> keys) { for (K k : keys) b.flow.key(k, b.now); }
// The light to this box, as a pilot goes.
static void to(Bench& b, F part) {
    const bool low = part == F::Priority || part == F::Bitrate;
    const F top = part == F::Priority ? F::CameraSize : part == F::Bitrate ? F::CameraRate : part;
    if (b.flow.at() == F::Goals) press(b, {K::Down});
    if (b.flow.at() == F::Priority || b.flow.at() == F::Bitrate) press(b, {K::Up});
    for (K k : {K::Left, K::Right}) for (int i = 0; i < 5 && b.flow.at() != top; i++) press(b, {k});
    if (low) press(b, {K::Down});
    if (b.flow.at() != part) { fails++; std::printf("  not at box %d but %d\n", int(part), int(b.flow.at())); }
}
// From the list open now, the line that starts with this.
static bool choose(Bench& b, const std::string& label) {
    for (K k : {K::Up, K::Down}) for (int i = 0; i < 14; i++) {
        const auto l = shown(b).list;
        if (l.of == F::None) return false;
        if (l.items[size_t(l.sel)].label == label) return true;
        b.flow.key(k, b.now);
    }
    return false;
}
static std::string line(const Bench& b, const std::string& label) {
    for (const auto& i : shown(b).list.items) if (i.label == label) return i.note + (i.out ? " !" : "");
    return "none";
}
static std::string list(const Bench& b) { std::string s; for (const auto& i : shown(b).list.items) s += (s.empty() ? "" : " ") + i.label; return s; }

static void flow() {
    {   // Applied, kept, measured.
        Bench b;
        b.flow.open(b.f, b.now);
        CHECK(b.flow.goal() == kMine && scrn(b) == "1080p 60 Hz" && cam(b) == "1080p 100 fps");   // what runs, as it runs
        b.flow.key(Flow::Key::Enter, b.now + 1000);   // the row's Enter, held
        CHECK(b.flow.phase() == P::Choose && shown(b).list.of == F::None);
        b.run(1);
        CHECK(!shown(b).in_step && !shown(b).locked && !shown(b).joined && !shown(b).apply && shown(b).status.find("skipped or shown twice") != std::string::npos);
        b.at(kSmooth);
        CHECK(shown(b).in_step && shown(b).locked && shown(b).apply);
        b.flow.key(Flow::Key::Enter, b.now);
        CHECK(b.flow.phase() == P::Switching && !b.written.empty() && b.l.camera == 9 && b.f.screen_now == "1920x1080@60");
        b.run(2);
        CHECK(b.flow.phase() == P::Keep && b.f.screen_now == "1920x1080@120" && b.saved_screen.empty());
        b.run(1);
        CHECK(shown(b).joined && shown(b).left < 1);
        b.flow.key(Flow::Key::Enter, b.now);
        CHECK(b.saved_goal == kSmooth && b.saved_screen == "1920x1080@120" && b.written.empty());
        b.run(1);
        CHECK(b.flow.phase() == P::Measuring && shown(b).bar == "Kept for this air unit" && b.flow.view(b.now).keys.empty());
        b.run(2);
        CHECK(!b.flow.showing());   // it goes by itself, and is measured all the same
        b.run(32);
        CHECK(b.f.measured.size() == 1);
        // Asked for on what runs: the panel stays for the figures.
        b.flow.open(b.f, b.now);
        b.at(kSmooth);
        CHECK(!shown(b).apply && shown(b).change.empty() && b.flow.view(b.now).keys[1].does == "Measure");
        b.flow.key(Flow::Key::Enter, b.now);
        b.run(34);
        CHECK(b.flow.phase() == P::Done && shown(b).bar == "28 ms, p99 40 ms, 0 skipped in 30 s");
        b.flow.key(Flow::Key::Enter, b.now);
        CHECK(!b.flow.showing());
        b.flow.facts(b.f);
        CHECK(b.flow.in_use() == kSmooth);
    }
    {   // The measure wanders: a pick's estimate does not, while the card shows.
        Bench b;
        b.f.latency_ms = 28;
        b.at(kSmooth);
        const std::string smooth = latency(b);
        CHECK(smooth[0] == '~' && shown(b).quicker && shown(b).change.find("faster") != std::string::npos);
        b.f.latency_ms = 34;
        b.run(1);
        CHECK(latency(b) == smooth);
        b.flow.close();
        b.at(kSmooth);   // opened again: as it is now
        CHECK(latency(b) != smooth);
        // Kept and measured: by that from then on.
        b.flow.key(K::Enter, b.now += 2000000);
        b.run(3);
        b.flow.key(K::Enter, b.now);
        b.run(36);
        b.flow.close();
        b.at(kQuality);
        CHECK(b.f.measured.size() == 1 && latency(b)[0] == '~');
    }
    {   // Not answered: all of it back.
        Bench b;
        b.apply();
        b.run(3);
        CHECK(b.flow.phase() == P::Keep);
        b.run(20);
        CHECK(b.flow.phase() == P::Choose && b.l.camera == 8 && b.l.link == kLinkBalanced && b.f.screen_now == "1920x1080@60");
        CHECK(b.saved_goal == kNoGoal && b.written.empty() && !b.flow.recovering());
    }
    {   // Low latency undone: the link and Frame Mode too.
        Bench b;
        b.f.frame_now = b.saved_frame = kSplit;   // the pilot's own
        b.at(kLowLatency);
        b.flow.key(Flow::Key::Enter, b.now);
        b.run(3);
        CHECK(b.l.link == kLinkLowLatency && b.f.frame_now == kWhole);
        b.flow.key(Flow::Key::Back, b.now);
        b.run(1);
        CHECK(b.l.link == kLinkBalanced && b.f.frame_now == kSplit && b.l.camera == 8);
    }
    {   // The air unit does not take the mode: the screen never moved.
        Bench b;
        b.deaf = true;
        b.apply();
        b.run(17);
        CHECK(b.flow.phase() == P::Choose && b.log.find("@120") == std::string::npos && b.written.empty());
    }
    {   // The screen does not take its mode.
        Bench b;
        b.screen_refuses = true;
        b.apply();
        b.run(7);
        CHECK(b.flow.phase() == P::Choose && b.l.camera == 8 && b.saved_goal == kNoGoal);
    }
    {   // The link gone during the undo: asked again once it is back.
        Bench b;
        b.apply();
        b.run(3);
        b.l.linked = false;
        b.flow.key(Flow::Key::Back, b.now);
        b.run(30);
        CHECK(b.flow.recovering() && !b.written.empty() && b.l.camera == 9);
        b.l.linked = true;
        b.run(5);
        CHECK(!b.flow.recovering() && b.written.empty() && b.l.camera == 8);
    }
    {   // Armed with the undo still to do: nothing changes in the air.
        Bench b;
        b.apply();
        b.run(3);
        b.l.linked = false;
        b.flow.key(Flow::Key::Back, b.now);
        b.run(1);
        b.l.linked = b.l.armed = true;
        b.log.clear();
        b.run(30);
        CHECK(b.log.empty() && b.l.camera == 9 && b.flow.recovering() && !b.written.empty());
        b.l.armed = false;
        b.run(1);
        CHECK(!b.flow.recovering() && b.l.camera == 8 && b.written.empty());
    }
    {   // Armed on trial: kept, out of the way. Armed half way: stopped there.
        Bench b;
        b.apply();
        b.run(3);
        b.l.armed = true;
        b.run(0.1);
        CHECK(!b.flow.showing() && b.saved_goal == kSmooth && b.f.screen_now == "1920x1080@120");
        Bench c;
        c.apply();
        c.l.armed = true;
        c.run(0.1);
        CHECK(!c.flow.showing() && c.written.empty() && c.f.screen_now == "1920x1080@60");
    }
    {   // The app starts again in the mode on trial: the question goes on.
        Bench b;
        b.restarts = true;
        b.apply();
        b.run(1.2);
        const std::string kept = b.written;
        CHECK(!kept.empty());
        Flow next;
        b.wire(next);
        Facts bare = b.f;
        bare.cameras.clear();   // the air unit not heard yet
        next.resume(kept, "1920x1080@120", bare, b.now);
        CHECK(next.phase() == P::Keep);
        next.facts(bare); next.tick(b.l, b.now += 50000);
        CHECK(next.view(b.now).keys.size() == 2);
        next.facts(b.f); next.tick(b.l, b.now += 1000000);
        CHECK(next.view(b.now).fusion.air[1].value == "120 fps");
        next.key(Flow::Key::Enter, b.now);
        CHECK(b.saved_goal == kSmooth && b.saved_screen == "1920x1080@120" && b.written.empty());
        // ... or without it (a crash, a power cut): put back.
        Flow after;
        b.wire(after);
        after.resume(kept, "", b.f, b.now);
        CHECK(!after.showing() && after.recovering());
        after.facts(b.f); after.tick(b.l, b.now += 50000);
        after.facts(b.f); after.tick(b.l, b.now += 50000);
        CHECK(!after.recovering() && b.l.camera == 8);
    }
    {   // Busy, or no air unit: nothing applied.
        Bench b;
        b.l.busy = "Stop recording first.";
        b.apply();
        CHECK(b.flow.phase() == P::Choose && b.log.empty());
    }
    {   // No air unit: the screen's half alone, tried and kept by itself.
        Bench c;
        c.l.linked = c.l.pictures = false;
        c.f.cameras.clear(); c.f.camera_now = -1;
        c.f.screens.push_back(scr(720, 60));
        const auto go = [&](double s) { for (int i = 0; i < int(s * 20); i++) { c.now += 50000; c.flow.facts(c.f); c.flow.tick(c.l, c.now); } };
        c.flow.open(c.f, c.now); go(1);
        CHECK(shown(c).none && c.flow.at() == F::ScreenRate && shown(c).goal == kNoGoal && scrn(c) == "1080p 60 Hz" && cam(c) == "-- --");
        press(c, {K::Up, K::Right, K::Enter});   // no goals and no lock to go to
        CHECK(c.flow.at() == F::ScreenRate && list(c) == "120 Hz 60 Hz" && line(c, "120 Hz").empty());
        CHECK(choose(c, "120 Hz"));
        press(c, {K::Enter, K::Down});
        CHECK(c.flow.at() == F::Apply && scrn(c) == "1080p 120 Hz" && c.log.empty());
        press(c, {K::Enter});
        CHECK(c.flow.phase() == P::Keep && c.log == "1920x1080@120 " && !c.written.empty());
        go(20);   // not answered
        CHECK(c.f.screen_now == "1920x1080@60" && c.written.empty() && c.flow.phase() == P::Choose);
        press(c, {K::Up, K::Left, K::Enter});
        CHECK(list(c) == "1080p 720p" && choose(c, "720p"));
        press(c, {K::Enter, K::Down, K::Enter});
        go(1);
        press(c, {K::Enter});
        CHECK(c.saved_screen == "1280x720@60" && c.saved_goal == kNoGoal && c.written.empty());
        go(5);
        CHECK(!c.flow.showing());
    }
    Record r;
    r.goal = kMine; r.camera = 9; r.to = {1080, 120, false, 1, 12000, "1920x1080@120!"}; r.kbps_was = 6000;
    Record back;
    CHECK(Record::parse(r.text(), back) && back.text() == r.text() && back.to.screen == "1920x1080@120!" && back.to.kbps == 12000);
    r.to.screen.clear();
    CHECK(Record::parse(r.text(), back) && back.to.screen.empty());
    r.goal = kNoGoal; r.to.screen = "1280x720@60";
    CHECK(Record::parse(r.text(), back) && back.goal == kNoGoal && back.to.screen == "1280x720@60");
    CHECK(!Record::parse("", r) && !Record::parse("9 1 1 1 1 1 -", r) && !Record::parse("1 2", r));
}

static void editing() {
    {   // SMOOTH with a cap: tried, kept, the unit's own from then on.
        Bench b;
        b.at(kSmooth);
        CHECK(shown(b).goals.size() == 4 && shown(b).focus == F::Goals && shown(b).goals[3] == "CUSTOM");
        to(b, F::Bitrate);
        press(b, {K::Enter});
        CHECK(shown(b).list.count == "1 of 13" && shown(b).list.items.size() == 6 && line(b, "AUTO") == "follows the link, up to 20 Mbps");
        CHECK(choose(b, "30 Mbps") && line(b, "30 Mbps") == "no effect, radio carries 20");
        CHECK(choose(b, "10 Mbps") && line(b, "10 Mbps").empty());
        CHECK(b.flow.goal() == kMine && cap(b) == "10 Mbps" && is(b.flow.chosen(), 1080, 120, 1080, 120) && b.log.empty());
        press(b, {K::Back});   // cancelled: the goal again
        CHECK(b.flow.goal() == kSmooth && cap(b) == "AUTO" && shown(b).list.of == F::None);
        press(b, {K::Enter});
        CHECK(choose(b, "10 Mbps"));
        press(b, {K::Enter});
        CHECK(shown(b).facts.back().value == "10 Mbps" && b.flow.goal() == kMine);
        press(b, {K::Down});
        CHECK(b.flow.at() == F::Apply);
        press(b, {K::Enter});
        b.run(3);
        CHECK(b.flow.phase() == P::Keep && b.l.kbps == 10000 && b.l.camera == 9);
        press(b, {K::Enter});
        CHECK(b.saved_goal == kMine && b.f.preset && b.f.preset->kbps == 10000 && b.f.preset->screen == "1920x1080@120");
        b.run(34);
        CHECK(!b.flow.showing() && b.flow.in_use() == kMine && b.f.measured.size() == 1);
        // A goal takes the cap off again; undone, it is back.
        b.at(kSmooth);
        press(b, {K::Right, K::Right});   // CUSTOM is still there, as kept
        CHECK(b.flow.goal() == kMine && cap(b) == "10 Mbps" && !shown(b).apply);
        press(b, {K::Left, K::Left, K::Enter});
        b.run(3);
        CHECK(b.l.kbps == 0 && b.flow.phase() == P::Keep);
        press(b, {K::Back});
        b.run(1);
        CHECK(b.l.kbps == 10000 && b.flow.in_use() == kMine);
    }
    {   // Radio Priority undone: not kept, still there to change. BACK drops it, BACK again closes.
        Bench b;
        b.f.camera_now = b.l.camera = 9; b.l.camera_fps = 120; b.go("1920x1080@120"); b.saved_screen = "1920x1080@120";
        b.flow.open(b.f, b.now, false, 1);
        b.run(1);
        CHECK(b.flow.goal() == kSmooth && b.flow.at() == F::CameraRate);   // from VIDEO: on the camera
        press(b, {K::Down, K::Left, K::Enter});
        CHECK(list(b) == "STEADY BALANCED BITRATE" && line(b, "STEADY") == "fewest late, up to 20 Mbps" && line(b, "BITRATE") == "more late, up to 26 Mbps");
        CHECK(shown(b).status == "Range is the same for all three." && choose(b, "BITRATE"));
        press(b, {K::Enter, K::Down, K::Enter});
        b.run(25);
        CHECK(b.flow.phase() == P::Choose && !b.f.preset && b.saved_goal == kNoGoal && b.l.link == kLinkBalanced && shown(b).air[2].value == "BITRATE");
        press(b, {K::Back});
        CHECK(b.flow.showing() && shown(b).air[2].value == "BALANCED" && b.flow.goal() == kSmooth);
        press(b, {K::Back});
        CHECK(!b.flow.showing());
    }
    {   // Locked: one side takes the other along, and only what has a partner is offered.
        Bench b;
        b.f.cameras.push_back({2, 1080, 90, 100});
        b.f.screens = {scr(1080, 60), scr(1080, 100), scr(1080, 120), scr(720, 50), scr(720, 60), scr(720, 120)};
        b.at(kSmooth);
        to(b, F::CameraRate);
        press(b, {K::Enter});
        CHECK( list(b) == "120 fps 100 fps 60 fps 50 fps");   // not 90
        CHECK(line(b, "120 fps") == "97% view, screen stays 120 Hz" && line(b, "100 fps") == "100% view, screen to 100 Hz" && line(b, "60 fps") == "screen stays 120 Hz");
        CHECK(choose(b, "100 fps") && scrn(b) == "1080p 100 Hz" && shown(b).led == 1 && shown(b).in_step);
        press(b, {K::Enter});
        // The screen's rate: the camera goes along, in its size.
        to(b, F::ScreenRate);
        press(b, {K::Enter});
        CHECK( line(b, "60 Hz") == "camera to 60 fps" && line(b, "100 Hz") == "camera stays 100 fps");
        CHECK(choose(b, "60 Hz") && cam(b) == "1080p 60 fps" && shown(b).led == 2);
        press(b, {K::Enter});
        // The size is free: 1080p on a 720p screen.
        to(b, F::ScreenSize);
        press(b, {K::Enter});
        CHECK(list(b) == "1080p 720p" && line(b, "720p") == "60 Hz");
        CHECK(choose(b, "720p") && cam(b) == "1080p 60 fps" && shown(b).air_note == "Shrunk to 720p to fit the screen.");
        press(b, {K::Enter});
        to(b, F::CameraSize);
        press(b, {K::Enter});
        CHECK(line(b, "1080p").find("shrunk to 720p") != std::string::npos && list(b) == "1080p 864p 720p");
        press(b, {K::Back, K::Back});
        CHECK(b.flow.showing() && !shown(b).apply && scrn(b) == "1080p 60 Hz");   // as the card opened
    }
    {   // Free: each side alone, all of it listed. Locked again: brought in step.
        Bench b;
        b.at(kSmooth);
        to(b, F::Lock);
        press(b, {K::Enter});
        CHECK(!shown(b).locked && shown(b).in_step && cam(b) == "1080p 120 fps" && b.flow.goal() == kSmooth);
        press(b, {K::Left, K::Enter});
        CHECK(line(b, "60 Hz") == "out of step !" && choose(b, "60 Hz"));
        CHECK(cam(b) == "1080p 120 fps" && !shown(b).in_step && shown(b).list.items.size() == 2);
        press(b, {K::Enter, K::Right, K::Enter});
        CHECK(shown(b).locked && shown(b).in_step && scrn(b) == "1080p 120 Hz" && shown(b).led == 1);
        // No refresh fits the camera: the camera is brought in.
        press(b, {K::Enter});
        to(b, F::CameraRate);
        press(b, {K::Enter});
        CHECK(choose(b, "100 fps") && line(b, "100 fps") == "100% view, out of step !");
        press(b, {K::Enter});
        to(b, F::Lock);
        press(b, {K::Enter});
        CHECK(shown(b).locked && shown(b).in_step && cam(b) == "1080p 120 fps" && shown(b).led == 2);
    }
    {   // Nothing changed: what runs becomes the unit's own; an out-of-step pair of its own raises no sign.
        Bench b;
        b.at(kMine);
        CHECK(b.flow.out_of_step());
        press(b, {K::Enter});
        CHECK(b.f.preset && b.f.preset->fps == 100 && b.log.find("c") == std::string::npos);
        b.run(1);
        CHECK(!b.flow.out_of_step() && b.flow.in_use() == kMine);
    }
    {   // A screen with one mode listed twice: one line, the one that is native.
        Bench b;
        b.f.screens = {scr(1080, 60), scr(1080, 120, "", false), scr(1080, 120, "!")};
        b.f.camera_now = b.l.camera = 7; b.l.camera_fps = 60;
        b.flow.open(b.f, b.now);
        b.run(1);
        press(b, {K::Enter});
        CHECK(list(b) == "120 Hz 60 Hz" && choose(b, "120 Hz") && b.flow.chosen().screen.key == "1920x1080@120!");
        CHECK(!shown(b).ground[0].can && shown(b).ground_note == "This screen has one size.");
    }
    {   // Stock radio and air unit: no priority and no cap to change. One mode each: nothing but the lock.
        Bench b;
        b.f.link_now = b.l.link = b.f.kbps_now = b.l.kbps = kLeave;
        b.at(kSmooth);
        to(b, F::CameraRate);
        press(b, {K::Down});
        CHECK(b.flow.at() == F::Apply && !shown(b).air[2].can && !shown(b).air[3].can && shown(b).air[2].value == "STOCK");
        Bench c;
        c.f = vrx({{7, 1080, 60, 100}}, {scr(1080, 60)}); c.l.camera = 7; c.l.camera_fps = 60;
        c.flow.open(c.f, c.now, false, 1);
        c.run(1);
        CHECK(c.flow.at() == F::Lock && shown(c).air_note == "1080p has one rate in step." && !shown(c).apply);
    }
    {   // The two rows that open it.
        Bench b;
        b.run(1);
        CHECK(b.flow.row_text(0) == "1080p 60 Hz" && b.flow.row_text(1) == "1080p 100 fps");
        CHECK(b.flow.row_help(1) == "CUSTOM, not in step with the screen at 60 Hz. ENTER opens both.");
        b.apply(); b.run(3); press(b, {K::Enter}); b.run(5);
        CHECK(b.flow.row_help(0) == "SMOOTH, in step with the camera at 120 fps. ENTER opens both.");
        // Calibrated: on the goals, SMOOTH to be put on.
        Bench c;
        c.flow.open(c.f, c.now, true); c.run(1);
        CHECK(c.flow.at() == F::Goals && c.flow.goal() == kSmooth && shown(c).apply);
    }
}

// The card's motion (ui/best_card.hpp): through one showing, a frame each 20 ms.
static void card() {
    using namespace kestrel_ui;
    Bench b;
    CardPrompt c;
    const auto frames = [&](int ms) {
        for (int i = 0; i < ms / 20; i++) { b.now += 20000; b.flow.facts(b.f);
            b.l.holding = pair_in_step(*camera_of(b.f, b.l.camera), *screen_of(b.f, b.f.screen_now));
            b.flow.tick(b.l, b.now); c.frame(b.flow.view(b.now), b.now); }
        return c.shown.fusion;
    };
    CHECK(c.frame({}, b.now).empty() && !c.visible());
    CardMenu m; m.rows = {{"Screen Mode", "1080p 60 Hz"}, {"Theme", "KESTREL"}, {"UI Scaling", "1.0x"}, {"Refresh Sync", "AUTO"}};
    m.tabs = {"HUD", "DISPLAY"}; m.tab = 1;
    c.motion.from_menu(m);
    b.flow.open(b.f, b.now);
    Fusion f = frames(100);
    CHECK(f.pose.from_menu && f.pose.open_ms < 200 && c.moving() && f.covers_hud() && f.menu.rows.size() == 4);
    b.now += 800000;   // a slow frame: 50 ms of it, not all
    CHECK(c.frame(b.flow.view(b.now), b.now).fusion.pose.open_ms < 200 && c.moving());
    f = frames(1200);
    CHECK(!c.moving() && f.pose.open_ms == CardPose::kOpened && f.pose.goal == float(kMine) && f.pose.fold == 0 && f.pose.gap == 40 && f.pose.drop == 18);
    press(b, {K::Up, K::Left, K::Left});
    f = frames(100);
    CHECK(c.moving() && f.pose.goal > float(kSmooth) && f.pose.goal < float(kMine) && f.pose.turn[3].was == "100 fps" && f.pose.turn[3].ms > 0 && !f.pose.follow);
    f = frames(1200);
    CHECK(!c.moving() && f.pose.goal == float(kSmooth) && f.pose.turn[3].was.empty() && f.pose.gap == 0 && f.pose.drop == 0);
    // One side taken along: a moment after the other.
    to(b, F::ScreenRate);
    press(b, {K::Enter});
    CHECK(choose(b, "60 Hz"));
    f = frames(100);
    CHECK(f.pose.follow == 2 && f.pose.turn[1].ms > 0 && f.pose.turn[3].ms < 0 && f.pose.turn[3].was == "120 fps" && f.air[1].value == "60 fps");
    CHECK(choose(b, "120 Hz"));
    press(b, {K::Back, K::Up});
    CHECK(!frames(2000).pose.follow && !c.moving() && b.flow.goal() == kSmooth);
    b.flow.key(K::Enter, b.now);
    f = frames(400);
    CHECK(f.stage == Fusion::Stage::Changing && c.moving() && f.pose.gap == 40 && f.pose.lit == 0);
    while (b.flow.phase() == P::Switching) frames(20);
    f = frames(500);   // locked: seen as a card first
    CHECK(b.flow.phase() == P::Keep && f.joined && f.pose.gap == -14 && f.pose.fold == 0 && f.pose.ring > 0.5f && f.pose.ring < 1);
    f = frames(2000);
    CHECK(f.pose.fold == 1 && !f.covers_hud() && f.left > 0.7f && f.left < 1);
    b.flow.key(K::Back, b.now);   // undone: the card again
    f = frames(600);
    CHECK(f.pose.fold == 0 && f.covers_hud());
    press(b, {K::Back, K::Back});   // what was tried dropped, then closed
    f = frames(60);
    CHECK(!b.flow.showing() && c.visible() && f.pose.alpha < 1 && !c.shown.empty());
    frames(200);
    CHECK(!c.visible() && c.shown.empty());
    // Closed on the way back to the menu: the opening in reverse.
    m.side = 1; m.rows[0] = {"Video Mode", "1080p 100 fps"};
    c.motion.from_menu(m);
    b.flow.open(b.f, b.now, false, 1);
    frames(1500);
    press(b, {K::Back});
    c.motion.to_menu();
    f = frames(100);
    CHECK(f.pose.returning && f.pose.alpha == 1 && f.pose.open_ms < 560 && f.pose.open_ms > 400 && c.moving());
    frames(600);
    CHECK(!c.visible() && c.shown.empty());
    // Opened with no menu, and laid out at every size: nothing out of the picture's height, nothing undefined.
    b.flow.open(b.f, b.now);
    f = frames(60);
    CHECK(!f.pose.from_menu && c.moving());
    const auto measure = [](const std::string& t, float size) { return float(t.size()) * size * 0.55f; };
    for (int step = 0; step < 60; step++) {
        if (step == 45) press(b, {K::Down, K::Enter});   // a list over it
        if (step == 50) press(b, {K::Down});
        frames(20);
        for (float scale : {0.7f, 1.0f, 1.5f, 2.0f}) for (float h : {720.0f, 1080.0f}) {
            const float w = h * 16 / 9;
            for (const PromptOp& o : prompt_layout(c.shown, w / 2, h / 2, h / 1080 * scale, w * 0.92f, h * 0.94f, hud_theme_at(0), measure)) {
                CHECK(std::isfinite(o.x + o.y + o.size + o.p[0] + o.p[5]) && o.alpha > 0 && o.alpha <= 1);
                CHECK(o.y + o.h <= h && (o.tri || o.y >= 0));
            }
        }
    }
}

static void measuring() {
    {   // The panel closed: measured all the same.
        Bench b;
        b.apply();
        b.run(3);
        b.flow.key(K::Enter, b.now);
        b.run(1);
        b.flow.key(K::Back, b.now);
        CHECK(!b.flow.showing());
        b.run(34);
        CHECK(!b.flow.showing() && b.f.measured.size() == 1 && b.f.measured[0].p50 == 21.6f);
    }
    {   // Changed or armed meanwhile: not.
        Bench b;
        b.apply();
        b.run(3);
        b.flow.key(K::Enter, b.now);
        b.run(10);
        b.f.camera_now = b.l.camera = 7;
        b.run(30);
        CHECK(b.f.measured.empty() && !b.flow.showing());
        Bench c;
        c.apply();
        c.run(3);
        c.flow.key(K::Enter, c.now);
        c.run(10);
        c.l.armed = true; c.run(1); c.l.armed = false;
        c.run(40);
        CHECK(c.f.measured.empty());
    }
    Measured m;
    std::vector<float> v;
    for (int i = 200; i > 0; i--) v.push_back(float(i));
    set_latency(m, v);
    CHECK(m.latency_ms == 101 && m.p99_ms == 199);
}

static void units() {
    const auto swapped = [](int goal) {   // another unit than the last, linked and showing
        Bench b;
        b.f.unit_id = 0x1A2B3C4D; b.f.unit_last = 0x5E6F7A8B;
        b.f.unit_goal = b.f.goal_saved = goal;
        return b;
    };
    {   // Its preset, on the same screen mode: put on without a word.
        Bench b = swapped(kMine);
        b.wire(b.flow);
        b.f.preset = Preset{1080, 60, true, kLinkQuality, 12000, "1920x1080@60"};
        b.run(2);
        CHECK(b.log.empty());
        b.run(2);
        CHECK(b.l.camera == 7 && b.l.link == kLinkQuality && b.l.kbps == 12000 && !b.flow.showing() && b.units == 1);
        b.run(10);
        CHECK(b.units == 1 && b.flow.in_use() == kMine);
    }
    {   // SMOOTH needs another screen mode: asked, and gone by itself.
        Bench b = swapped(kSmooth);
        b.wire(b.flow);
        b.run(4);
        CHECK(b.l.camera == 9 && b.flow.showing() && b.f.screen_now == "1920x1080@60" && b.flow.goal() == kSmooth);
        b.run(21);
        CHECK(!b.flow.showing() && b.f.screen_now == "1920x1080@60");
        Bench c = swapped(kSmooth);
        c.wire(c.flow);
        c.run(5);
        c.flow.key(K::Enter, c.now);
        c.run(3);
        CHECK(c.f.screen_now == "1920x1080@120" && c.flow.phase() == P::Keep);
    }
    {   // Armed first: left alone on this link. A menu open: waited for.
        Bench b = swapped(kSmooth);
        b.wire(b.flow);
        b.l.armed = true; b.run(1); b.l.armed = false;
        b.run(20);
        CHECK(b.log.empty() && b.units == 0);
        b.l.linked = false; b.run(1); b.l.linked = true;
        b.l.free = false; b.run(10);
        CHECK(b.log.empty());
        b.l.free = true; b.run(4);
        CHECK(b.l.camera == 9);
    }
    {   // Nothing kept for it: not the last one's cap either; the camera stays.
        Bench b = swapped(kNoGoal);
        b.wire(b.flow);
        b.f.last_chose = true;
        b.f.kbps_now = b.l.kbps = 6000; b.f.link_now = b.l.link = kLinkQuality;
        b.run(5);
        CHECK(b.l.kbps == 0 && b.l.link == kLinkBalanced && b.l.camera == 8 && !b.flow.showing());
        // ... where the last one had none kept, the pilot's own settings stay.
        Bench c = swapped(kNoGoal);
        c.wire(c.flow);
        c.f.kbps_now = c.l.kbps = 6000;
        c.run(5);
        CHECK(c.l.kbps == 6000 && c.units == 1);
    }
    {   // Frame Mode goes with the goal: EARLY FRAME left, or taken up; the pilot's SPLIT stays.
        for (int was : {int(kEarly), int(kSplit)}) {
            Bench b = swapped(kNoGoal);
            b.wire(b.flow);
            b.f.early = b.f.last_chose = true;
            b.f.frame_now = b.saved_frame = was;
            b.f.link_now = b.l.link = kLinkLowLatency;
            b.run(5);
            CHECK(b.f.frame_now == (was == kSplit ? kSplit : kWhole) && b.saved_frame == b.f.frame_now);
        }
        Bench b = swapped(kMine);
        b.wire(b.flow);
        b.f.early = true;
        b.f.preset = Preset{1080, 60, true, kLinkLowLatency, 0, "1920x1080@60"};
        b.run(5);
        CHECK(b.f.frame_now == kEarly && b.saved_frame == kEarly && b.flow.in_use() == kMine);
    }
    {   // LOW LATENCY applied: EARLY FRAME on; undone, what was before.
        Bench b;
        b.f.early = true;
        b.at(kLowLatency);
        b.flow.key(Flow::Key::Enter, b.now);
        b.run(3);
        CHECK(b.f.frame_now == kEarly);
        b.flow.key(Flow::Key::Back, b.now);
        b.run(1);
        CHECK(b.f.frame_now == kWhole);
    }
}

static void store() {
    Settings s;
    Facts f = vrx(lite_plus(), {scr(1080, 60), scr(1080, 120)});
    f.unit_id = 0x1A2B3C4D; stored_facts(f, s, "CPO1F41");
    CHECK(f.unit_goal == kNoGoal && f.goal_saved == kNoGoal && !f.preset && f.measured.empty() && f.unit_last == 0 && !f.last_chose);
    const Pick p = make_pick(f, *camera_of(f, 9), f.screens[1], kLinkLowLatency, kWhole, 12000);
    store_kept(s, 0x1A2B3C4D, "CPO1F41", kMine, p);
    std::vector<Result> v;
    for (int i = 0; i < 20; i++) add_result(v, {"k" + std::to_string(i), 20, 30});
    add_result(v, {pick_key(p), 24.5f, 58.1f});
    CHECK(v.size() == kResults);
    store_measured(s, 0x1A2B3C4D, v);
    f.unit_id = 0x1A2B3C4D; stored_facts(f, s, "CPO1F41");
    CHECK(f.unit_goal == kMine && f.unit_last == 0x1A2B3C4D && f.last_chose && f.measured.size() == kResults);
    CHECK(same(preset_pick(f), p) && measured_of(f, preset_pick(f)) && measured_of(f, p)->p99 > 58);
    // The same unit on another screen: the mode that suits the camera. Another unit: nothing of it.
    f.unit_id = 0x1A2B3C4D; stored_facts(f, s, "OTHER");
    CHECK(f.preset && f.preset->screen.empty() && is(preset_pick(f), 1080, 120, 1080, 120));
    f.unit_id = 0x5E6F7A8B; stored_facts(f, s, "CPO1F41");
    CHECK(!f.preset && f.unit_goal == kNoGoal && f.last_chose && f.measured.empty());
    // A camera mode the unit offers no more.
    f.unit_id = 0x1A2B3C4D; stored_facts(f, s, "CPO1F41");
    f.cameras = p1_air();
    CHECK(!preset_pick(f).valid);
    CHECK(!Preset::parse("") && !Preset::parse("1080 120 1 7 0") && parse_results("x 1").empty() && parse_results("junk").empty());
}

static void sign() {
    Bench b;
    StepSign s;
    CHECK(!s.update(out_of_step(b.f), b.l, false, 1000000));
    CHECK(!s.update(out_of_step(b.f), b.l, false, 5000000));
    CHECK(s.update(out_of_step(b.f), b.l, false, 6100000));
    b.l.armed = true;
    CHECK(!s.update(out_of_step(b.f), b.l, false, 6200000));
    b.l.armed = false;
    CHECK(!s.update(out_of_step(b.f), b.l, false, 6300000));
    CHECK(s.update(out_of_step(b.f), b.l, false, 11400000));
    b.f.camera_now = b.l.camera = 7;
    CHECK(!s.update(out_of_step(b.f), b.l, false, 11500000));
}

int main() {
    picks();
    figures();
    flow();
    editing();
    card();
    measuring();
    units();
    store();
    sign();
    std::printf(fails ? "best_settings_test: %d FAILED\n" : "best_settings_test: all passed\n", fails);
    return fails ? 1 : 0;
}
