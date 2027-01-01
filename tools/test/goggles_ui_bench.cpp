// How long the goggles' library (app/goggles.h) takes to draw: the menu walked
// over the idle screen and over the live picture, as a pilot does. Drawings, CPU
// time and pixels of each part. On a PC the times only compare one build with
// another; the goggles' own are in the mod's log ("with the menu ... drawings").
//
// BENCH_CHECK=1 also holds the picture up against one painted anew after each
// press, from what present() said had changed: 1 when they differ.
//
//   goggles-ui-bench ASSETS SETTINGS_DIR [ROUNDS]
#include "app/goggles.h"
#include "lvgl.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <time.h>
#include <vector>

namespace {
uint64_t wall() { return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()); }
double cpu_ms() { timespec t{}; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return double(t.tv_sec) * 1e3 + double(t.tv_nsec) / 1e6; }

struct Bench {
    kg_goggles* g = nullptr;
    kg_goggles_link link{}; kg_goggles_air air{}; kg_goggles_held held{}; kg_goggles_self self{67, 48, 23ll << 30};
    bool drew = false; long long pixels = 0;
    std::vector<double> took, idle; double px = 0;
    uint64_t told = 0;
    const bool checks = std::getenv("BENCH_CHECK") != nullptr;
    std::vector<uint32_t> screen = std::vector<uint32_t>(1920 * 1080), before;
    int checked = 0, wrong = 0;

    void check(const char* what) {
        if (!checks) return;
        before = screen;
        lv_obj_invalidate(lv_screen_active());
        kg_goggles_step(g);
        int n = 0, x1 = 1920, y1 = 1080, x2 = -1, y2 = -1;
        for (int i = 0; i < 1920 * 1080; i++) if (before[size_t(i)] != screen[size_t(i)]) {
            const int x = i % 1920, y = i / 1920;
            n++; x1 = std::min(x1, x); y1 = std::min(y1, y); x2 = std::max(x2, x); y2 = std::max(y2, y);
        }
        checked++;
        if (n) { wrong++; std::printf("DIFFERS after %s: %d pixels in %d,%d %dx%d\n", what, n, x1, y1, x2 - x1 + 1, y2 - y1 + 1); }
        took.clear(); idle.clear(); px = 0;
    }

    void run(int ms) {
        const uint64_t end = wall() + uint64_t(ms) * 1000;
        while (wall() < end) {
            const uint64_t now = wall();
            if (link.up) {
                link.video_us = now;
                kg_goggles_shown s{};
                s.shown_us = now; s.capture_us = now - 31000; s.air_ms = 12.5f; s.radio_ms = 6.1f; s.decode_ms = 5.2f; s.screen_ms = 7.4f;
                kg_goggles_shown_picture(g, &s);
            }
            if (now - told > 100000) {
                told = now;
                kg_goggles_set_link(g, &link); kg_goggles_set_air(g, &air); kg_goggles_set_held(g, &held); kg_goggles_set_self(g, &self);
            }
            drew = false; pixels = 0;
            const double t = cpu_ms();
            const int wait = kg_goggles_step(g);
            const double d = cpu_ms() - t;
            (drew ? took : idle).push_back(d);
            if (drew) px += double(pixels) / 1e6;
            for (const uint64_t until = wall() + uint64_t(std::clamp(wait, 0, 20000)); wall() < until;) {}   // awake, so that the CPU keeps its speed
        }
    }
    void key(int k, int ms = 90) { if (std::getenv("BENCH_RECTS")) std::printf(" key %d\n", k); kg_goggles_key(g, k, 0); run(ms); check(("key " + std::to_string(k)).c_str()); }
    // The picker, then both blades: their tabs and rows, a setting opened and left.
    void walk(int rounds, const std::string& where) {
        for (int r = 0; r < rounds; r++) {
            key(KG_KEY_ENTER, 700); keep("pick");
            for (int side = 0; side < 2; side++) {
                key(side ? KG_KEY_RIGHT : KG_KEY_LEFT, 500); keep("pick");
                key(KG_KEY_ENTER, 500); keep("unfold");
                for (int i = 0; i < 3; i++) {
                    for (int k = 0; k < 4; k++) key(KG_KEY_DOWN, 120);
                    for (int k = 0; k < 4; k++) key(KG_KEY_UP, 80);
                    keep("rows");
                    key(KG_KEY_RIGHT, 200); keep("tabs");
                }
                key(KG_KEY_BACK, 500); keep("unfold");
            }
            for (int i = 0; i < 3 && kg_goggles_get_state(g).menu_open; i++) key(KG_KEY_BACK, 500);
            keep("pick");
        }
        for (auto& [name, part] : parts) { std::swap(took, part.took); std::swap(idle, part.idle); std::swap(px, part.px); say((where + ": " + name).c_str()); }
        parts.clear();
    }
    struct Part { std::vector<double> took, idle; double px = 0; };
    std::map<std::string, Part> parts;
    void keep(const char* name) {
        auto& p = parts[name];
        p.took.insert(p.took.end(), took.begin(), took.end()); p.idle.insert(p.idle.end(), idle.begin(), idle.end()); p.px += px;
        took.clear(); idle.clear(); px = 0;
    }
    void say(const char* what) {
        auto at = [](std::vector<double>& v, double q) { if (v.empty()) return 0.0; std::sort(v.begin(), v.end()); return v[size_t(q * double(v.size() - 1))]; };
        double sum = 0, rest = 0; for (double d : took) sum += d; for (double d : idle) rest += d;
        const double n = std::max<size_t>(1, took.size());
        std::printf("%-22s %4zu drawings, ms: %.2f each, %.2f half, %.2f of 90%%, %.2f most; %.3f Mpixel each; %zu steps with none, %.3f each\n",
                    what, took.size(), sum / n, at(took, 0.5), at(took, 0.9), at(took, 1), px / n, idle.size(), rest / double(std::max<size_t>(1, idle.size())));
        took.clear(); idle.clear(); px = 0;
    }
};
}

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    const int rounds = argc > 3 ? std::atoi(argv[3]) : 2;
    static const int channels[] = {5180, 5805}, mcs[] = {-1, 8, 3};
    const std::string settings = std::string(argv[2]) + "/bench.conf";
    std::remove(settings.c_str());
    // BENCH_AR=1: HUD > AR Games is on, and its panel is walked too.
    const bool ar = std::getenv("BENCH_AR") != nullptr;
    if (ar) if (FILE* f = std::fopen(settings.c_str(), "w")) { std::fputs("goggles_ar: true\n", f); std::fclose(f); }
    static std::vector<uint32_t> layer[2] = { std::vector<uint32_t>(1920 * 1080), std::vector<uint32_t>(1920 * 1080) };
    Bench b;
    kg_goggles_config c{};
    c.assets = argv[1]; c.settings = settings.c_str(); c.width = 1920; c.height = 1080; c.picture_size = 100; c.recordings = argv[2];
    c.channels = channels; c.channel_count = 2; c.mcs = mcs; c.mcs_count = 3; c.screen_hz = 100; c.ctx = &b;
    c.present = [](void* x, const uint32_t* argb, const kg_rect* r, int n) {
        auto* q = static_cast<Bench*>(x); q->drew = true;
        if (q->checks) for (int i = 0; i < n; i++) for (int y = r[i].y; y < r[i].y + r[i].height; y++)
            std::memcpy(&q->screen[size_t(y) * 1920 + size_t(r[i].x)], argb + size_t(y) * 1920 + r[i].x, size_t(r[i].width) * 4);
        if (std::getenv("BENCH_RECTS")) { std::printf("  %llu:", (unsigned long long)(wall() / 1000 % 100000)); for (int i = 0; i < n; i++) std::printf(" %d,%d %dx%d", r[i].x, r[i].y, r[i].width, r[i].height); std::printf("\n"); }
        for (int i = 0; i < n; i++) q->pixels += (long long)r[i].width * r[i].height;
    };
    c.air = [](void*, uint8_t, int32_t) {}; c.video_mode = [](void*, int, int, int) {}; c.ask = [](void*, int, int) {}; c.tone = [](void*, int) {};
    if (ar) {
        c.layer_begin = [](void*, uint32_t** argb) { static int n = 0; n ^= 1; *argb = layer[n].data(); return n; };
        c.layer_show = [](auto...) {};
    }
    char why[200] = "";
    b.g = kg_goggles_open(&c, why, sizeof why);
    if (!b.g) { std::printf("no UI: %s\n", why); return 1; }
    b.run(1500); b.say("opening");
    b.run(3000); b.say("idle screen");
    b.walk(rounds, "idle menu");
    b.link.up = 1; b.link.channel_mhz = 5805; b.link.width_mhz = 20; b.link.mcs = 8; b.link.snr_db = 24; b.link.video_kbps = 28000; b.link.link_kbps = 41000;
    b.link.latency_ms = 31; b.link.video_width = 1920; b.link.video_height = 1080; b.link.video_fps = 60; b.link.camera_fps = 60; b.link.screen_hz = 100;
    b.air.version = b.air.kestrel = 1; b.air.project = 3; b.air.info = "model=Ascent Lite\nver=test\n"; b.air.modes = "1920x1080@60"; b.air.settings = 1;
    b.air.width = 1920; b.air.height = 1080; b.air.fps = 60; b.air.power_mw = 26; b.air.temperature_c = 61;
    b.run(5000); b.say("the video comes");
    b.run(3000); b.say("live, HUD");
    b.walk(rounds, "live menu");
    if (ar) {
        b.key(KG_KEY_UP, 1500); b.say("AR: the strip");
        b.key(KG_KEY_ENTER, 1500); b.say("AR: its panel opens");
        for (int i = 0; i < 6; i++) b.key(KG_KEY_RIGHT, 500);
        b.say("AR: along the games");
        b.run(1000); b.say("AR: nothing pressed");
        for (int i = 0; i < 6; i++) b.key(KG_KEY_LEFT, 500);
        b.say("AR: and back");
        for (int i = 0; i < 3 && kg_goggles_get_state(b.g).takes_keys; i++) b.key(KG_KEY_BACK, 800);
        b.say("AR: closes");
    }
    b.key(KG_KEY_BACK, 1500); b.say("gallery opens");
    b.key(KG_KEY_BACK, 1000); b.say("and closes");
    if (b.checks) std::printf("%d pictures held up against one painted anew, %d differ\n", b.checked, b.wrong);
    kg_goggles_close(b.g);
    return b.wrong != 0;
}
