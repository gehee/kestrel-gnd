// AR in the goggles' library (app/goggles_ar) driven as their mod drives it, on a PC: a made-up flight (ar_synth.hpp) whose
// gyro and flight controller come in the video as the air unit sends them, the buttons, and the screen's three buffers.
// Every game is played for some seconds. Pictures of it to OUTDIR.
//
//   goggles-ar-sim ASSETS OUTDIR [SECONDS a game] [menus | a game]: both, and every game, without
#include "app/goggles.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "ar/calib.hpp"
#include "ar_synth.hpp"

namespace {
constexpr int W = 1920, H = 1080;
constexpr double kLat = 1, kLon = -30;             // in the middle of the ocean
constexpr int64_t kAirAhead = 7'000'000'000;       // the air unit's clock against ours
constexpr uint64_t kPeriod = 16683;
int failures = 0;
void check(bool ok, const std::string& what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    failures += !ok;
}
uint64_t now_us() { return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()); }

struct Screen {
    std::vector<uint32_t> buf[3];
    int next = 0, on = 0;
    std::atomic<int> inside{0}, clash{0}, flips{0}, presents{0}, wholes{0};
    bool layer_last = false;
    int partial_after = 0;          // the HUD's own after an AR's picture, and not the whole
    std::mutex mu;
    std::vector<std::pair<int, int>> air;
    Screen() { for (auto& b : buf) b.assign(size_t(W) * H, 0); }
};
struct In {
    Screen& s;
    explicit In(Screen& x) : s(x) { if (s.inside++) s.clash++; }
    ~In() { s.inside--; }
};

using Bytes = std::vector<uint8_t>;
void p16(Bytes& v, int x) { v.push_back(uint8_t(x)); v.push_back(uint8_t(x >> 8)); }
void p32(Bytes& v, uint32_t x) { p16(v, int(x & 0xffff)); p16(v, int(x >> 16)); }
void p64(Bytes& v, uint64_t x) { p32(v, uint32_t(x)); p32(v, uint32_t(x >> 32)); }
void sei(Bytes* out, const Bytes& pl) {
    Bytes raw{5};
    size_t left = pl.size();
    for (; left >= 255; left -= 255) raw.push_back(0xff);
    raw.push_back(uint8_t(left));
    raw.insert(raw.end(), pl.begin(), pl.end());
    raw.push_back(0x80);
    out->insert(out->end(), {0, 0, 0, 1, 39 << 1, 1});
    int zeros = 0;
    for (uint8_t c : raw) {
        if (zeros >= 2 && c <= 3) { out->push_back(3); zeros = 0; }
        out->push_back(c);
        zeros = c ? 0 : zeros + 1;
    }
}

struct Flyer {
    ar_synth::Flight f;
    uint64_t began = now_us();
    bool armed = true;
    double at(uint64_t us) const { return double(int64_t(us - began)) * 1e-6; }
    Bytes gps(double t) const {
        const ar::Pose p = f.truth(t);
        const double sp = std::hypot(p.v.x, p.v.y), co = std::fmod(std::atan2(p.v.y, p.v.x) / ar::kDeg + 360, 360);
        Bytes b{2, 14};
        p32(b, uint32_t(int32_t(std::lround((kLat + p.p.x / 111320) * 1e7)))), p32(b, uint32_t(int32_t(std::lround((kLon + p.p.y / (111320 * std::cos(kLat * ar::kDeg))) * 1e7))));
        p16(b, int(f.alt)), p16(b, int(sp * 100)), p16(b, int(co * 10));
        return b;
    }
    Bytes attitude(double t) const {
        double r, p, h;
        f.attitude(t, &r, &p, &h);
        Bytes b;
        p16(b, int(std::lround(r * 10))), p16(b, int(std::lround(-p * 10))), p16(b, int(std::lround(h)) % 360);
        return b;
    }
    Bytes height() const { Bytes b; p32(b, uint32_t(int32_t(f.alt * 100))), p16(b, 0); return b; }
    // A picture captured at `cap` by our clock: its slices do not matter, its messages do.
    Bytes picture(uint64_t cap, unsigned n) const {
        Bytes out{0, 0, 0, 1, 2, 1, 0xaa, 0xaa};
        const uint64_t air = cap + kAirAhead;
        Bytes pl;
        for (char c : std::string("kestrel-air-IMU1")) pl.push_back(uint8_t(c));
        pl.push_back(1), pl.push_back(0), p16(pl, int(n));
        const int count = 16;
        const uint64_t step = kPeriod / count;
        p64(pl, air), p64(pl, air - kPeriod), p16(pl, count), p16(pl, 164), p16(pl, 2048);
        for (int k = 0; k < count; k++) {
            const double t = at(cap - kPeriod + uint64_t(k) * step), d = 0.0005;
            const auto a = f.truth(t - d), b = f.truth(t + d);
            double w[3];
            motion::qlog(motion::qmul(motion::qconj(a.q), b.q), w);
            p16(pl, int(uint64_t(k) * step));
            for (double x : w) p16(pl, int(std::lround(x / (2 * d) / ar::kDeg * 16.4)));
            const auto v0 = f.truth(t - 0.01), v1 = f.truth(t + 0.01);
            const ar::Vec3 push{ (v1.v.x - v0.v.x) / 0.02 / 9.81, (v1.v.y - v0.v.y) / 0.02 / 9.81, -1 };
            const ar::Vec3 c = ar::rotate(motion::qconj(f.truth(t).q), push);
            p16(pl, int(c.x * 2048)), p16(pl, int(c.y * 2048)), p16(pl, int(c.z * 2048));
        }
        sei(&out, pl);
        // The flight controller's answers.
        Bytes q;
        int answers = 0;
        for (char c : std::string("kestrel-air-MSP1")) q.push_back(uint8_t(c));
        q.push_back(1), q.push_back(0), p16(q, int(n)), p64(q, air);
        const size_t count_at = q.size();
        q.push_back(0);
        const auto put = [&](int cmd, const Bytes& b) { p32(q, uint32_t(-5000)), p16(q, cmd), q.push_back(uint8_t(b.size())), q.insert(q.end(), b.begin(), b.end()), answers++; };
        const double t = at(cap - 5000);
        put(108, attitude(t));
        if (n % 2 == 0) put(109, height());
        if (n % 6 == 0) put(106, gps(t - 0.08));
        q[count_at] = uint8_t(answers);
        sei(&out, q);
        return out;
    }
};

struct Sim {
    Screen scr;
    Flyer fly;
    kg_goggles* g = nullptr;
    kg_goggles_link link{};
    kg_goggles_air air{};
    kg_goggles_held held{};
    std::string out;
    uint64_t told = 0, msp = 0, pics = 0;
    std::atomic<bool> video{false}, stop{false};
    std::mutex shown_mu;
    std::vector<kg_goggles_shown> shown;
    std::thread radio;

    void start() {
        stop = false;
        radio = std::thread([this] {
            uint64_t cap = now_us();
            for (unsigned n = 0; !stop; n++, cap += kPeriod) {
                std::this_thread::sleep_until(std::chrono::steady_clock::time_point(std::chrono::microseconds(cap + 18000)));
                if (!video) continue;
                const Bytes b = fly.picture(cap, n);
                kg_goggles_picture(g, b.data(), b.size());
                std::lock_guard<std::mutex> l(shown_mu);
                shown.push_back({cap + 31000, cap + uint64_t(kAirAhead), 8, 6, 5, 12, 0, 0, 1, 0, 0});
            }
        });
    }
    void send(uint16_t f, const Bytes& d) { kg_goggles_msp(g, f, d.data(), d.size()); }
    void run(int ms) {
        const uint64_t end = now_us() + uint64_t(ms) * 1000;
        while (now_us() < end) {
            const uint64_t now = now_us();
            if (link.up) link.video_us = now;
            if (now - pics > 50000) {
                pics = now;
                std::vector<kg_goggles_shown> s;
                {
                    std::lock_guard<std::mutex> l(shown_mu);
                    size_t k = 0;
                    while (k < shown.size() && shown[k].shown_us <= now) k++;
                    s.assign(shown.begin(), shown.begin() + long(k)), shown.erase(shown.begin(), shown.begin() + long(k));
                }
                for (const auto& x : s) kg_goggles_shown_picture(g, &x);
            }
            if (link.up && now - msp > 200000) {
                msp = now;
                const double t = fly.at(now);
                send(119, {0, 1}), send(108, fly.attitude(t)), send(109, fly.height()), send(106, fly.gps(t));
                Bytes st;
                p16(st, 125), p16(st, 0), p16(st, 0x2b), p32(st, fly.armed), st.push_back(0);   // (gyro, barometer, GPS)
                send(101, st);
                send(182, {2}), send(182, {3, 2, 3, 0, '1', '5', '.', '9'}), send(182, {4});
            }
            if (now - told > 100000) { told = now; kg_goggles_set_link(g, &link); kg_goggles_set_air(g, &air); kg_goggles_set_held(g, &held); }
            const int wait = kg_goggles_step(g);
            if (wait < 0) { check(false, "a step"); return; }
            std::this_thread::sleep_for(std::chrono::microseconds(std::min(wait, 20000)));
        }
    }
    void key(int k) { kg_goggles_key(g, k, 0); run(80); }
    size_t pixels() { size_t n = 0; for (uint32_t v : scr.buf[scr.on]) n += v >> 24 > 20; return n; }
    void shot(const std::string& name) {
        std::ofstream f(out + "/" + name + ".ppm", std::ios::binary);
        f << "P6\n" << W << " " << H << "\n255\n";
        const std::vector<uint32_t> px = scr.buf[scr.on];   // (at once: it goes on meanwhile)
        std::vector<char> row(size_t(W) * 3);
        for (int y = 0; y < H; y++) {   // over something like sky and grass
            for (int x = 0; x < W; x++) {
                const uint32_t v = px[size_t(y) * W + size_t(x)], a = v >> 24, under = y < H * 2 / 5 ? 0x7f9ab0 : 0x4a5a3c;
                for (int c = 0; c < 3; c++) { const int s = 16 - 8 * c; row[size_t(x) * 3 + size_t(c)] = char(((v >> s & 255) * a + (under >> s & 255) * (255 - a)) / 255); }
            }
            f.write(row.data(), std::streamsize(row.size()));
        }
    }
};
}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) { std::fprintf(stderr, "usage: %s ASSETS OUTDIR [SECONDS]\n", argv[0]); return 2; }
    setvbuf(stdout, nullptr, _IOLBF, 0);
    Sim s;
    s.out = argv[2];
    const int seconds = argc > 3 ? std::atoi(argv[3]) : 4;
    const std::string only = argc > 4 ? argv[4] : "";
    std::filesystem::remove_all(s.out + "/home");
    std::filesystem::create_directories(s.out + "/home/ar/courses");
    const std::string settings = s.out + "/home/settings.conf";
    {
        std::vector<ar::Gate> gates;
        for (const auto& n : s.fly.f.gates()) {
            ar::Gate x;
            x.lat = kLat + n.c.x / 111320, x.lon = kLon + n.c.y / (111320 * std::cos(kLat * ar::kDeg)), x.height = -n.c.z, x.heading = n.heading, x.size = n.size;
            gates.push_back(x);
        }
        check(ar::save_course(s.out + "/home/ar/courses/ring.txt", gates, "# name: Ring\n"), "a course to fly");
    }
    const int channels[] = {5740, 5805}, mcs[] = {-1, 8};
    kg_goggles_config c{};
    c.assets = argv[1]; c.settings = settings.c_str(); c.width = W; c.height = H; c.picture_size = 100; c.recordings = "/nowhere";
    c.ctx = &s.scr; c.channels = channels; c.channel_count = 2; c.screen_hz = 100; c.mcs = mcs; c.mcs_count = 2;
    c.present = [](void* x, const uint32_t* argb, const kg_rect* r, int n) {
        auto& p = *static_cast<Screen*>(x);
        In in(p);
        const bool whole = n == 1 && r[0].width == W && r[0].height == H;
        if (p.layer_last && !whole) p.partial_after++;
        p.layer_last = false;
        p.presents++, p.wholes += whole;
        for (int i = 0; i < n; i++)
            for (int y = r[i].y; y < r[i].y + r[i].height; y++)
                for (auto& b : p.buf) std::memcpy(&b[size_t(y) * W + size_t(r[i].x)], argb + size_t(y) * W + r[i].x, size_t(r[i].width) * 4);
        p.on = p.next, p.next = (p.next + 1) % 3;
    };
    c.layer_begin = [](void* x, uint32_t** argb) { auto& p = *static_cast<Screen*>(x); In in(p); *argb = p.buf[p.next].data(); return p.next; };
    c.layer_show = [](void* x, int i) {
        auto& p = *static_cast<Screen*>(x);
        In in(p);
        if (i != p.next) p.clash++;
        p.on = i, p.next = (i + 1) % 3, p.flips++, p.layer_last = true;
    };
    c.air = [](void* x, uint8_t cmd, int32_t v) { static_cast<Screen*>(x)->air.push_back({cmd, v}); };
    c.video_mode = [](void*, int, int, int) {};
    c.ask = [](void*, int, int) {};
    c.tone = [](void*, int) {};
    char why[200] = "";
    const auto open = [&] { s.g = kg_goggles_open(&c, why, sizeof why); if (!s.g) std::printf("open: %s\n", why); else s.start(); return s.g != nullptr; };
    const auto close = [&] { s.stop = true; s.radio.join(); kg_goggles_close(s.g); s.g = nullptr; };
    s.held.max_mcs = -1; s.held.link_profile = KG_PROFILE_BALANCED; s.held.bandwidth_mhz = 20;
    s.air.temperature_c = -100;
    s.link.up = 1; s.link.video_kbps = 28000; s.link.link_kbps = 41000; s.link.channel_mhz = 5805; s.link.width_mhz = 20; s.link.mcs = 8; s.link.snr_db = 24; s.link.video_width = 1920; s.link.video_height = 1080;
    s.link.video_fps = 60; s.link.camera_fps = 59.94f; s.link.screen_hz = 60; s.link.peer = 0x01020304;
    s.air.version = s.air.kestrel = 1; s.air.rf_hardware = -1; s.air.info = "model=Ascent Lite\nver=test\nsensor=test\n"; s.air.modes = "1920x1080@60"; s.air.fov = "1920x1080@60:100";
    s.air.settings = 1; s.air.width = W; s.air.height = H; s.air.fps = 60; s.air.takes_ar = 1;
    s.video = true;
    const auto put = [&](const std::string& lines) { std::ofstream(settings) << lines; };
    const auto told = [&] { return s.scr.air.empty() || s.scr.air.back().first != 0x47 ? -1 : s.scr.air.back().second; };
    size_t plain = 0;
    if (only.empty() || only == "menus") {
    s.fly.armed = false;
    if (!open()) return 1;
    s.run(4000);

    // Off, as it comes: nothing of it.
    plain = s.pixels();
    s.key(KG_KEY_UP); s.run(500);
    check(!kg_goggles_get_state(s.g).takes_keys && !s.scr.flips && s.scr.air.empty(), "AR is off at first: Up does nothing, the air unit is told nothing");
    // HUD > AR Games, found as a pilot does.
    s.key(KG_KEY_ENTER); s.run(600); s.key(KG_KEY_LEFT); s.key(KG_KEY_ENTER);
    s.shot("ar-00-menu");
    for (int i = 0; i < 6; i++) s.key(KG_KEY_LEFT);
    s.run(400); s.shot("ar-01-hud-tab");
    for (int i = 0; i < 5; i++) s.key(KG_KEY_DOWN);
    s.key(KG_KEY_ENTER); s.key(KG_KEY_DOWN); s.key(KG_KEY_ENTER); s.run(1500); s.shot("ar-01-row");
    check(told() == 1, "HUD > AR Games: ON starts it");
    for (int i = 0; i < 4 && kg_goggles_get_state(s.g).takes_keys; i++) s.key(KG_KEY_BACK);
    s.run(700);
    close();
    s.scr.air.clear();
    put("goggles_ar: 1\n");
    if (!open()) return 1;
    s.run(3500);
    s.shot("ar-02-strip");
    check(!kg_goggles_get_state(s.g).takes_keys && s.pixels() > plain, "on: the strip is up");
    check(told() == 1, "and the air unit asks the flight controller");
    s.key(KG_KEY_UP); s.run(900); s.shot("ar-03-panel");
    check(kg_goggles_get_state(s.g).takes_keys, "Up is the panel, which has the buttons");
    for (int i = 0; i < 2; i++) { s.key(KG_KEY_RIGHT); s.run(700); }
    s.shot("ar-04-panel-moved");
    s.key(KG_KEY_BACK); s.run(700);
    check(!kg_goggles_get_state(s.g).takes_keys, "Back closes it");
    s.key(KG_KEY_BACK); s.run(700);
    check(!kg_goggles_get_state(s.g).takes_keys && told() == 0, "and Back again puts AR off: no gallery");
    s.key(KG_KEY_BACK); s.run(400);
    check(kg_goggles_get_state(s.g).takes_keys, "then it is the gallery's");
    close();

    }

    // Each game, in the air, with a quad that was learned before.
    {
        ar::Learned l;
        l.acc_1g = 2048, l.mount = l.lens = l.gps = true, l.tilt_deg = s.fly.f.tilt, l.hfov_deg = 134;
        std::filesystem::create_directories(s.out + "/home/ar/quads");
        check(ar::save_quad(s.out + "/home/ar/quads/01020304.txt", l), "a quad that is known");
    }
    const struct { const char* name, *on; } games[] = {
        { "gates", "ar_gates: 1\nar_course_id: ring\n" }, { "popup-gates", "ar_popup: 1\n" }, { "snake", "ar_snake: 1\n" }, { "air-race", "ar_air_race: 1\n" },
        { "coin-run", "ar_coins: 1\n" }, { "freestyle-playground", "ar_tower: 1\n" }, { "lockdown", "ar_lockdown: 1\n" }, { "bando", "ar_bando: 1\n" }, { "worlds", "ar_sky_rock: 1\n" } };
    for (const auto& game : games) {
        if (!only.empty() && only != game.name) continue;
        put(std::string("goggles_ar: 1\nar_on: 1\n") + game.on);
        s.fly = Flyer();
        s.fly.armed = false;
        if (!open()) return 1;
        s.run(3000);
        s.fly.armed = true;
        s.run(5000);
        const int before = s.scr.flips;
        const uint64_t t0 = now_us();
        s.run(seconds * 1000);
        const double rate = (s.scr.flips - before) / (double(now_us() - t0) * 1e-6);
        s.shot("ar-10-" + std::string(game.name));
        std::printf("     %s: %.1f pictures a second, %zu pixels\n", game.name, rate, s.pixels());
        check(rate > 20, std::string(game.name) + ": drawn with the video");
        check(s.pixels() > plain + 2000, std::string(game.name) + ": something is there");
        if (&game == games) {
            s.key(KG_KEY_ENTER); s.run(900);
            const int was = s.scr.flips;
            s.run(500); s.shot("ar-11-menu-over-it");
            check(s.scr.flips == was && kg_goggles_get_state(s.g).menu_open, "the menu over it: not drawn meanwhile");
            s.key(KG_KEY_BACK); s.run(900);
            check(s.scr.flips > was, "and again after it");
            s.video = false; s.link.up = 0; s.run(2500);
            const int lost = s.scr.flips;
            s.run(400);
            check(s.scr.flips == lost, "the link lost: nothing of it stays"); s.shot("ar-12-lost");
            s.video = true; s.link.up = 1; s.run(3000);
            check(s.scr.flips > lost, "and it is back with it");
        }
        close();
    }
    check(!s.scr.clash, "never two at once in the screen's layer");
    check(!s.scr.partial_after, "after the AR's pictures the HUD gives the whole");
    std::printf(failures ? "%d FAILED\n" : "all ok\n", failures);
    return failures != 0;
}
