// The goggles' library (app/goggles.h) driven as its mod drives it, on a PC:
// a made-up air unit links, flies and binds, the buttons walk the menu, and
// what the library asks for is checked. Pictures of each step to OUTDIR.
//
//   goggles-ui-sim ASSETS OUTDIR [PICTURE_SIZE]
#include "app/goggles.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

namespace {
struct Program {
    int w = 0, h = 0;
    std::vector<uint32_t> screen;
    std::vector<std::pair<int, int>> asked, air;
    std::string mode;
    int tones[6]{}, presents = 0;
    long long pixels = 0;
    bool outside = false;
};
int failures = 0;
void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    failures += !ok;
}
uint64_t now_us() {
    return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

struct Sim {
    Program p;
    kg_goggles* g = nullptr;
    kg_goggles_link link{};
    kg_goggles_air air{};
    kg_goggles_held held{};
    kg_goggles_self self{67, 48, 23ll << 30};
    std::string out;
    uint64_t told = 0, msp = 0;

    void send(uint16_t f, const std::vector<uint8_t>& d) { kg_goggles_msp(g, f, d.data(), d.size()); }
    void text(int row, int col, const char* s) {
        std::vector<uint8_t> d{3, uint8_t(row), uint8_t(col), 0};
        d.insert(d.end(), s, s + std::strlen(s));
        send(182, d);
    }
    void run(int ms) {
        const uint64_t end = now_us() + uint64_t(ms) * 1000;
        while (now_us() < end) {
            const uint64_t now = now_us();
            if (link.up) {
                link.video_us = now;
                kg_goggles_shown s{now, now - 31000, 12.5f, 6.1f, 5.2f, 7.4f, 8.3f, 9.6f, 1, 0, 0};
                kg_goggles_shown_picture(g, &s);
                if (now - msp > 100000) {
                    msp = now;
                    send(182, {2}); text(2, 3, "15.9"); text(9, 24, "ACRO"); text(15, 40, "0:42"); send(182, {4});
                }
            }
            if (now - told > 100000) {
                told = now;
                kg_goggles_set_link(g, &link); kg_goggles_set_air(g, &air); kg_goggles_set_held(g, &held); kg_goggles_set_self(g, &self);
            }
            const int wait = kg_goggles_step(g);
            if (wait < 0) { check(false, "a step"); return; }
            std::this_thread::sleep_for(std::chrono::microseconds(std::min(wait, 20000)));
        }
    }
    void key(int k) { kg_goggles_key(g, k, 0); run(60); }
    // Every tab of both sides, a picture each, from the open menu's first page and back to it.
    void tabs(const std::string& name) {
        for (int side = 0; side < 2; side++) {
            key(side ? KG_KEY_RIGHT : KG_KEY_LEFT); key(KG_KEY_ENTER); run(300);
            for (int i = 0; i < 6; i++) key(KG_KEY_LEFT);
            for (int i = 0; i < 5; i++) {
                run(300);
                shot((name + (side ? "-air" : "-ground") + std::to_string(i)).c_str());
                key(KG_KEY_RIGHT);
            }
            key(KG_KEY_BACK);
        }
    }
    int asked(int what) const { int n = 0; for (auto& a : p.asked) n += a.first == what; return n; }
    void shot(const char* name) {
        std::ofstream f(out + "/" + name + ".pam", std::ios::binary);
        f << "P7\nWIDTH " << p.w << "\nHEIGHT " << p.h << "\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n";
        std::vector<char> row(size_t(p.w) * 4);
        for (int y = 0; y < p.h; y++) {
            for (int x = 0; x < p.w; x++) {
                const uint32_t v = p.screen[size_t(y) * p.w + x];
                row[x * 4] = char(v >> 16); row[x * 4 + 1] = char(v >> 8); row[x * 4 + 2] = char(v); row[x * 4 + 3] = char(v >> 24);
            }
            f.write(row.data(), std::streamsize(row.size()));
        }
    }
};
}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) { std::fprintf(stderr, "usage: %s ASSETS OUTDIR [PICTURE_SIZE]\n", argv[0]); return 2; }
    Sim s;
    s.out = argv[2];
    std::filesystem::create_directories(s.out);
    const std::string settings = s.out + "/settings.json";
    std::filesystem::remove(settings);
    const int size = argc > 3 ? std::atoi(argv[3]) : 100;
    s.p.w = 1920 * size / 100 & ~15; s.p.h = 1080 * size / 100 & ~1;
    s.p.screen.assign(size_t(s.p.w) * s.p.h, 0);
    check(kg_goggles_picture_size(settings.c_str()) == 100, "no settings yet: Picture Size 100%");
    const int channels[] = {5740, 5770, 5805, 5839};
    kg_goggles_config c{};
    c.assets = argv[1]; c.settings = settings.c_str(); c.width = s.p.w; c.height = s.p.h; c.picture_size = size;
    c.recordings = "/sdcard/fpvOS"; c.ctx = &s.p; c.channels = channels; c.channel_count = 4; c.screen_hz = 100;
    const int mcs[] = {-1, 8, 6, 5, 3, 0};
    c.mcs = mcs; c.mcs_count = 6;
    const std::string meets = s.out + "/companion";   // the Companion's side of it is played below
    std::filesystem::remove_all(meets);
    c.configurator = meets.c_str();
    c.present = [](void* x, const uint32_t* argb, const kg_rect* r, int n) {
        auto& p = *static_cast<Program*>(x);
        p.presents++;
        for (int i = 0; i < n; i++) {
            if (r[i].x < 0 || r[i].y < 0 || r[i].x + r[i].width > p.w || r[i].y + r[i].height > p.h) { p.outside = true; continue; }
            for (int y = r[i].y; y < r[i].y + r[i].height; y++)
                std::memcpy(&p.screen[size_t(y) * p.w + r[i].x], argb + size_t(y) * p.w + r[i].x, size_t(r[i].width) * 4);
            p.pixels += (long long)r[i].width * r[i].height;
        }
    };
    c.air = [](void* x, uint8_t cmd, int32_t v) { static_cast<Program*>(x)->air.push_back({cmd, v}); };
    c.video_mode = [](void* x, int w, int h, int f) {
        static_cast<Program*>(x)->mode = std::to_string(w) + "x" + std::to_string(h) + "@" + std::to_string(f);
    };
    c.ask = [](void* x, int what, int v) { static_cast<Program*>(x)->asked.push_back({what, v}); };
    c.tone = [](void* x, int t) { static_cast<Program*>(x)->tones[t]++; };
    char why[200] = "";
    kg_goggles_config bad = c;
    bad.assets = "/nowhere";
    check(!kg_goggles_open(&bad, why, sizeof why) && *why, "no assets: it says so");
    s.g = kg_goggles_open(&c, why, sizeof why);
    if (!s.g) { std::fprintf(stderr, "open: %s\n", why); return 1; }
    std::printf("version %s\n", kg_goggles_version());
    s.held.max_mcs = -1; s.held.link_profile = KG_PROFILE_BALANCED; s.held.bandwidth_mhz = 20; s.held.refresh_sync = 1; s.held.power_mw = 26;
    s.air.temperature_c = -100;

    s.run(2500); s.shot("01-idle");
    check(s.p.tones[KG_TONE_STARTUP] == 1, "one start-up tone");
    check(!kg_goggles_get_state(s.g).takes_keys, "idle: the buttons are the goggles'");
    s.key(KG_KEY_DOWN);
    check(!kg_goggles_get_state(s.g).menu_open, "Down opens nothing");
    s.key(KG_KEY_ENTER); s.run(700);
    check(kg_goggles_get_state(s.g).takes_keys, "OK opens the menu");
    s.shot("02-menu");
    s.tabs("03-idle");
    // Ground unit's last tab, SYSTEM, opens on Exit to DJI.
    s.key(KG_KEY_LEFT); s.key(KG_KEY_ENTER);
    for (int i = 0; i < 6; i++) s.key(KG_KEY_RIGHT);
    s.key(KG_KEY_ENTER); s.run(200);
    check(s.asked(KG_ASK_EXIT) == 1, "SYSTEM > Exit to DJI asks to end");
    // RADIO, with no air unit, opens on Bind.
    s.key(KG_KEY_BACK); s.key(KG_KEY_RIGHT); s.key(KG_KEY_ENTER);
    for (int i = 0; i < 6; i++) s.key(KG_KEY_LEFT);
    s.key(KG_KEY_ENTER);
    check(s.asked(KG_ASK_BIND) == 1, "RADIO > Bind asks for the pairing window");
    // Pairing.
    s.link.bind = 1; s.link.bind_seconds = 118;
    kg_goggles_share(s.g, 1); s.run(200); kg_goggles_share(s.g, 0);
    check(!kg_goggles_get_state(s.g).takes_keys, "sharing the screen closes the menu");
    s.run(1200); s.shot("04-pairing");
    check(s.p.tones[KG_TONE_PAIRING] >= 2, "the pairing beep");
    s.key(KG_KEY_BACK);
    check(s.asked(KG_ASK_BIND_CANCEL) == 1, "Back shuts the pairing window");
    check(!kg_goggles_get_state(s.g).takes_keys, "and opens nothing");
    s.link.bind = 0; s.link.bind_seconds = 0; s.run(200);
    s.key(KG_KEY_BACK); s.run(300); s.shot("13-gallery-idle");
    check(kg_goggles_get_state(s.g).takes_keys && !kg_goggles_get_state(s.g).wants_still, "Back opens the gallery, with no video for its tile");
    s.key(KG_KEY_BACK);
    check(!kg_goggles_get_state(s.g).takes_keys, "Back closes it");
    s.link.restarting = 1; s.run(400); s.shot("11-restarting");
    s.link.restarting = 0; s.run(400); s.shot("12-ready-again");
    // One that is paired to another receiver: no link, and Bind is where it is without one.
    s.link.foreign = 1; s.link.peer = 0x01020304; s.run(400); s.shot("16-another-receivers");
    s.key(KG_KEY_ENTER); s.run(300); s.key(KG_KEY_RIGHT); s.key(KG_KEY_ENTER); s.run(300); s.shot("17-its-menu");
    for (int i = 0; i < 6; i++) s.key(KG_KEY_LEFT);
    s.run(300); s.shot("18-its-bind");
    s.key(KG_KEY_ENTER);
    check(s.asked(KG_ASK_BIND) == 2, "RADIO > Bind is there for an air unit of another receiver");
    for (int i = 0; i < 4 && kg_goggles_get_state(s.g).takes_keys; i++) s.key(KG_KEY_BACK);
    s.link.foreign = 0; s.link.peer = 0; s.run(400);

    // An air unit.
    s.link.up = 1; s.link.channel_mhz = 5805; s.link.channel_auto = 1; s.link.width_mhz = 20; s.link.mcs = 8; s.link.snr_db = 24;
    s.link.video_kbps = 28000; s.link.link_kbps = 41000; s.link.latency_ms = 31; s.link.video_width = 1920; s.link.video_height = 1080;
    s.link.video_fps = 60; s.link.camera_fps = 59.98f; s.link.screen_hz = 60; s.link.sync_holds = 1; s.link.peer = 0x01020304;
    s.air.version = s.air.kestrel = 1; s.air.stock[0] = 18; s.air.stock[1] = 21; s.air.stock[2] = 17; s.air.hardware = 1; s.air.rf_hardware = -1;
    s.air.project = 3; s.air.chip = 0x01020304;
    s.air.features = 0x80 | 0x1000 | 0x2000 | 0x8000 | 0x10;
    s.air.camera_listed = 0; s.air.info = "model=Ascent Lite\nver=test\nos=test\nradiofw=open8030\n"; s.air.modes = "1280x720@60,1280x720@120,1920x1080@60,1920x1080@120";
    s.air.fov = "1920x1080@60:100"; s.air.settings = 1; s.air.width = 1920; s.air.height = 1080; s.air.fps = 60; s.air.contrast = 8;
    s.air.saturation = 8; s.air.sharpness = 8; s.air.power_mw = 26; s.air.power_dbm = 14; s.air.temperature_c = 61; s.air.camera_lead = 1;
    s.run(6000); s.shot("05-live");
    // The gallery on the live picture, and the stats page.
    s.key(KG_KEY_BACK);
    check(kg_goggles_get_state(s.g).wants_still, "the gallery's live tile asks for a picture");
    {
        // Bars: white, yellow, cyan, green, red, blue (BT.709, limited range), dark below.
        const int w = 586, h = 330, stride = 640;
        const uint8_t bars[6][3] = {{235, 128, 128}, {219, 16, 138}, {188, 154, 16}, {173, 42, 26}, {63, 102, 240}, {32, 240, 118}};
        std::vector<uint8_t> nv12(size_t(stride) * h * 3 / 2, 0);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                const uint8_t* b = bars[x * 6 / w];
                nv12[size_t(y) * stride + x] = y > h * 3 / 4 ? uint8_t(16 + b[0] / 4) : b[0];
                nv12[size_t(h + y / 2) * stride + (x & ~1)] = b[1]; nv12[size_t(h + y / 2) * stride + (x | 1)] = b[2];
            }
        kg_goggles_still(s.g, nv12.data(), w, h, stride);
    }
    s.run(400); s.shot("14-gallery-live");
    check(!kg_goggles_get_state(s.g).wants_still && !kg_goggles_get_state(s.g).picture.width, "one is enough, and the video stays in its place");
    s.key(KG_KEY_RIGHT); s.run(400); s.shot("15-gallery-stats");
    s.key(KG_KEY_ENTER); s.run(1500); s.shot("16-stats");
    {
        const kg_rect r = kg_goggles_get_state(s.g).picture;
        std::printf("     the live picture at %d,%d %dx%d\n", r.x, r.y, r.width, r.height);
        check(r.width == (587 * size + 50) / 100 || std::abs(r.width - 587 * s.p.w / 1920) <= 1, "the stats page says where the live picture goes");
        const uint32_t in = s.p.screen[size_t(r.y + r.height / 2) * s.p.w + r.x + r.width / 2], by = s.p.screen[size_t(r.y + r.height / 2) * s.p.w + r.x - 20];
        check(!(in >> 24) && by >> 24 == 255, "there is a hole there, and only there");
    }
    s.key(KG_KEY_BACK);
    check(kg_goggles_get_state(s.g).takes_keys && kg_goggles_get_state(s.g).wants_still, "Back from it is the gallery, with a new picture");
    s.key(KG_KEY_BACK);
    check(!kg_goggles_get_state(s.g).takes_keys, "and Back again the live picture");
    s.key(KG_KEY_ENTER); s.run(700); s.shot("06-live-menu");
    s.tabs("07-live");
    // DISPLAY > Refresh Sync at a rate the 100 Hz screen cannot be in step with, and at one it can.
    s.link.screen_hz = 100; s.link.sync_holds = 0; s.run(1200);
    s.key(KG_KEY_LEFT); s.key(KG_KEY_ENTER);
    for (int i = 0; i < 6; i++) s.key(KG_KEY_LEFT);
    s.key(KG_KEY_RIGHT);
    for (int i = 0; i < 8; i++) s.key(KG_KEY_DOWN);
    s.run(300); s.shot("19-sync-60");
    s.link.camera_fps = 100.0f; s.link.video_fps = 100; s.link.sync_holds = 1; s.air.fps = 120;   // (stock's number for 100)
    s.run(1200); s.shot("20-sync-100");
    s.key(KG_KEY_BACK);
    s.key(KG_KEY_RIGHT); s.key(KG_KEY_ENTER);
    for (int i = 0; i < 4; i++) s.key(KG_KEY_LEFT);
    s.run(300); s.shot("21-video-100");
    s.key(KG_KEY_BACK);
    s.link.camera_fps = 59.98f; s.link.video_fps = 60; s.air.fps = 60; s.run(1200);
    // VIDEO > Video Mode's card, and a setting of the air unit's.
    s.key(KG_KEY_RIGHT); s.key(KG_KEY_ENTER);
    for (int i = 0; i < 4; i++) s.key(KG_KEY_LEFT);
    s.key(KG_KEY_ENTER); s.run(900); s.shot("09-video-mode");
    check(kg_goggles_get_state(s.g).takes_keys, "Video Mode's card has the buttons");
    s.key(KG_KEY_BACK); s.run(900);
    s.key(KG_KEY_DOWN); s.key(KG_KEY_ENTER); s.key(KG_KEY_DOWN); s.key(KG_KEY_ENTER);
    s.key(KG_KEY_DOWN); s.key(KG_KEY_ENTER); s.key(KG_KEY_DOWN); s.key(KG_KEY_ENTER); s.run(200);
    s.shot("10-setting");
    check(!s.p.air.empty(), "a setting goes to the air unit");
    for (auto& a : s.p.air) std::printf("     sky command %02x = %d\n", unsigned(a.first), a.second);
    for (int i = 0; i < 3; i++) s.key(KG_KEY_BACK);
    if (!kg_goggles_get_state(s.g).menu_open) s.key(KG_KEY_ENTER);
    const kg_goggles_state now = kg_goggles_get_state(s.g);
    check(now.menu_open && now.armed != 1, "the menu is open, disarmed");
    kg_goggles_share(s.g, 1); kg_goggles_share(s.g, 0); s.run(300);
    // RADIO > VRX Radio Firmware, and Max Bandwidth's help with it.
    for (int i = 0; i < 6 && kg_goggles_get_state(s.g).takes_keys; i++) s.key(KG_KEY_BACK);
    s.key(KG_KEY_ENTER); s.run(400); s.key(KG_KEY_RIGHT); s.key(KG_KEY_ENTER);
    for (int i = 0; i < 6; i++) s.key(KG_KEY_LEFT);
    s.key(KG_KEY_RIGHT);
    for (int i = 0; i < 4; i++) s.key(KG_KEY_DOWN);
    s.run(300); s.shot("25-max-mcs");
    s.key(KG_KEY_DOWN); s.run(300); s.shot("26-max-bw");
    s.key(KG_KEY_DOWN); s.run(300); s.shot("27-firmware");
    // SYSTEM > Debug: its figures at the top left.
    for (int i = 0; i < 6 && kg_goggles_get_state(s.g).takes_keys; i++) s.key(KG_KEY_BACK);
    s.key(KG_KEY_ENTER); s.run(400); s.key(KG_KEY_LEFT); s.key(KG_KEY_ENTER);
    for (int i = 0; i < 6; i++) s.key(KG_KEY_RIGHT);
    s.run(300); s.shot("22-debug-row");
    s.key(KG_KEY_DOWN); s.key(KG_KEY_DOWN); s.key(KG_KEY_ENTER); s.key(KG_KEY_DOWN); s.key(KG_KEY_ENTER);
    // The HUD's mode is that of the pictures: not a settings report's, the measured rate's or the screen's.
    for (int i = 0; i < 6 && kg_goggles_get_state(s.g).takes_keys; i++) s.key(KG_KEY_BACK);
    s.link.screen_hz = 100; s.link.camera_fps = 59.98f; s.link.video_width = 1280; s.link.video_height = 720; s.link.video_fps = 100;
    s.run(2500); s.shot("23-hud-720p100");
    s.link.video_width = 1856; s.link.video_height = 1044; s.link.video_fps = 120; s.run(1500); s.shot("24-hud-1080p120");
    // The Companion changes the HUD: on the screen at once, kept, and told; what it may not change is refused whole.
    const auto read = [&](const char* name) { std::ifstream in(meets + "/" + name); return std::string(std::istreambuf_iterator<char>(in), {}); };
    const auto ask = [&](const std::string& text) {
        std::filesystem::remove(meets + "/result");
        { std::ofstream(meets + "/set.new") << text; }
        std::filesystem::rename(meets + "/set.new", meets + "/set");
        for (int i = 0; i < 30 && read("result").empty(); i++) s.run(50);
        return read("result");
    };
    check(read("current").rfind("format: 1\ncanopy_left_big: voltage\n", 0) == 0, "the HUD's layout is told");
    const auto hud = s.p.screen;
    check(ask("format: 1\ncanopy_left_big: none\nhud_inset: 10\n") == "ok\n", "the Companion's change is taken");
    check(read("current").find("canopy_left_big: none\n") != std::string::npos && read("current").find("hud_inset: 10\n") != std::string::npos, "and told back");
    s.run(800); s.shot("28-companion");
    check(s.p.screen != hud, "and drawn");
    { std::ifstream in(settings); check(std::string(std::istreambuf_iterator<char>(in), {}).find("none") != std::string::npos, "and kept"); }
    check(ask("canopy_right_big: none\nradio_power: 30\n").rfind("error: ", 0) == 0 && read("current").find("canopy_right_big: none") == std::string::npos, "what it may not change: refused whole");
    check(ask("canopy_left_big: default\nhud_inset: default\n") == "ok\n", "the defaults are back");
    s.link.up = 0; s.run(1500); s.shot("08-lost");
    check(!s.p.outside, "nothing drawn off the screen");
    std::printf("%d presents, %.1f Mpixel\n", s.p.presents, double(s.p.pixels) / 1e6);
    kg_goggles_close(s.g);
    std::printf(failures ? "%d FAILED\n" : "all ok\n", failures);
    return failures != 0;
}
