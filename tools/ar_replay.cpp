// Plays an AR gates recording (ar/session.hpp's .kar) on a PC: the race as it went, and
// pictures of what the goggles drew.
//
//   ar_replay flight.kar                      the laps and passes, and a status line a second
//   ar_replay flight.kar --shot 30,61.5       also the pictures at 30 s and 61.5 s (PPM, over grey)
//   ar_replay --synth flight.kar              writes a made-up flight (tools/test/ar_synth.hpp) to play
//
//   --hfov 150      the lens's horizontal field of view (fisheye), degrees
//   --tilt 25       the camera's uptilt, degrees
//   --course        north from the GPS course instead of the flight controller's heading
//   --signal        the signal map's dots, from a made-up link where the recording has none:
//                   free space, and a clump of trees 45 m from the first fix
//   --home          the home point, and what it was at each arming and landing
//   --ghost         the best lap as a quad with the gap to it; --rabbit 3: and one 3 % faster
//   --game popup    a game: popup, coins, tower, airrace, bando, snake, skyrock, lockdown or canyon (the recording does not fly to what
//                   it puts up; tools/test/ar_games_test.cpp's quad does)
//   --level hard    Air Race's: easy (as by itself), medium or hard
//   --ceiling 120   the ceiling at 120 m (0: none known)
//   --map           the mini-map; with --lost, the pictures are as after the video went
//   --area N,E;N,E;...  a play area: its corners, metres north and east of the first fix
//   --do t,command  a command at t, as the menu or the pilot's button gives it: 60,area new;
//                   70,user1 press (again for each)
//   --gyro fc       the view turned by the flight controller's gyro, or by the camera's (camera),
//                   whichever it was flown with (tools/ar_gyro.hpp); tools/ar_ahead says how far off each is
//   --no-seat       the ground as high as the take-off, whatever the recording has of it
//   --no-gates      without the gates and their race
//   --bench         every picture's scene is built and timed (no pictures written): what the
//                   features asked for cost on this machine
//   --out dir       where the pictures go (default .)
//
// The plates and the race's text are listed, not drawn; the picture is a stand-in sky
// and grass.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <vector>

#include "ar/session.hpp"
#include "tools/ar_gyro.hpp"
#include "tools/test/ar_synth.hpp"

using namespace ar;

// What is allocated while a scene is built (--bench).
static size_t g_news = 0;
void* operator new(std::size_t n) {
    g_news++;
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

namespace {

struct Image {
    int w, h;
    std::vector<float> rgb;   // 0..1
    Image(int w_, int h_) : w(w_), h(h_), rgb((size_t)w_ * h_ * 3) {
        // a stand-in for the picture: sky over grass
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                float* p = &rgb[((size_t)y * w + x) * 3];
                const bool sky = y < h * 0.45;
                p[0] = sky ? 0.62f : 0.22f; p[1] = sky ? 0.74f : 0.36f; p[2] = sky ? 0.88f : 0.14f;
            }
    }
    // One triangle of the AR mesh: colours premultiplied, over what is there (alpha 0 adds),
    // as the HUD's canvas blends them.
    void tri(const float* a, const float* b, const float* c) {
        const int x0 = std::max(0, (int)std::floor(std::min({ a[0], b[0], c[0] })));
        const int x1 = std::min(w - 1, (int)std::ceil(std::max({ a[0], b[0], c[0] })));
        const int y0 = std::max(0, (int)std::floor(std::min({ a[1], b[1], c[1] })));
        const int y1 = std::min(h - 1, (int)std::ceil(std::max({ a[1], b[1], c[1] })));
        const float d = (b[1] - c[1]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[1] - c[1]);
        if (std::fabs(d) < 1e-9f) return;
        for (int y = y0; y <= y1; y++)
            for (int x = x0; x <= x1; x++) {
                const float px = x + 0.5f, py = y + 0.5f;
                const float l0 = ((b[1] - c[1]) * (px - c[0]) + (c[0] - b[0]) * (py - c[1])) / d;
                const float l1 = ((c[1] - a[1]) * (px - c[0]) + (a[0] - c[0]) * (py - c[1])) / d;
                const float l2 = 1 - l0 - l1;
                if (l0 < 0 || l1 < 0 || l2 < 0) continue;
                float* p = &rgb[((size_t)y * w + x) * 3];
                const float al = l0 * a[5] + l1 * b[5] + l2 * c[5];
                for (int i = 0; i < 3; i++) p[i] = std::min(1.0f, l0 * a[2 + i] + l1 * b[2 + i] + l2 * c[2 + i] + p[i] * (1 - al));
            }
    }
    void mesh(const Mesh2D& m) {
        for (size_t i = 0; i + 18 <= m.v.size(); i += 18) tri(&m.v[i], &m.v[i + 6], &m.v[i + 12]);
    }
    bool save(const std::string& path) const {
        FILE* f = std::fopen(path.c_str(), "wb");
        if (!f) return false;
        std::fprintf(f, "P6\n%d %d\n255\n", w, h);
        for (float v : rgb) std::fputc((int)std::lround(std::min(1.0f, std::max(0.0f, v)) * 255), f);
        return std::fclose(f) == 0;
    }
};

// Writes the synthetic flight as a recording, through a Session that records it.
struct Writer {
    Session& s;
    void gates(const std::vector<GateNed>& g) { s.set_gates(g, 0); }
    void gyro(double t, const Quat& q) { s.gyro(t, q); }
    void fc(double t, double r, double p, double h) { s.fc_attitude(t, r, p, h); }
    void fix(double t, const Vec3& ne, double sp, double c) { s.gps_ned(t, ne, 2, 12, sp, c); }
    void height(double t, double a, double v) { s.height(t, a, v); }
    void frame(double t) { s.frame(t, nullptr); }
};

int usage() {
    std::fprintf(stderr, "usage: ar_replay <flight.kar> [--shot t,t...] [--out dir] [--hfov deg] [--tilt deg] [--course] [--signal] [--home]\n"
                         "       [--ghost] [--rabbit percent] [--lines flights] [--game popup|coins|tower|airrace|bando|snake|skyrock|lockdown|canyon] [--level easy|medium|hard] [--ceiling m] [--map] [--lost] [--no-gates] [--no-seat] [--gyro camera|fc] [--bench]\n"
                         "       [--area N,E;N,E;...] [--do t,command]...\n"
                         "       ar_replay --synth <flight.kar>\n");
    return 2;
}

}  // namespace

int main(int argc, char** argv) {
    std::string in, out_dir = ".";
    std::vector<double> shots;
    double hfov = 150, tilt = 25;
    bool course = false, signal = false, home = false, gates = true, lost = false, bench = false, seat = true;
    Extras x;
    std::string synth;
    Area area;
    std::vector<std::pair<double, std::string>> todo;
    GyroLines::Which which = GyroLines::kRecorded;
    for (int i = 1; i < argc; i++) {
        const std::string a = argv[i];
        auto next = [&]() -> const char* { return i + 1 < argc ? argv[++i] : nullptr; };
        if (a == "--shot") {
            const char* v = next();
            if (!v) return usage();
            for (const char* p = v; *p;) {
                char* e;
                shots.push_back(std::strtod(p, &e));
                if (e == p) return usage();
                p = *e == ',' ? e + 1 : e;
            }
        } else if (a == "--out") { const char* v = next(); if (!v) return usage(); out_dir = v; }
        else if (a == "--hfov") { const char* v = next(); if (!v) return usage(); hfov = std::atof(v); }
        else if (a == "--tilt") { const char* v = next(); if (!v) return usage(); tilt = std::atof(v); }
        else if (a == "--course") course = true;
        else if (a == "--signal") signal = true;
        else if (a == "--home") home = true;
        else if (a == "--ghost") x.ghost = true;
        else if (a == "--rabbit") { const char* v = next(); if (!v) return usage(); x.rabbit = std::atof(v) / 100; }
        else if (a == "--game") {
            const std::string v = i + 1 < argc ? argv[++i] : "";
            x.game = v == "popup" ? GameId::kPopup : v == "coins" ? GameId::kCoins : v == "tower" ? GameId::kTower : v == "airrace" ? GameId::kAirRace : v == "bando" ? GameId::kBando : v == "snake" ? GameId::kSnake : v == "skyrock" ? GameId::kSkyRock : v == "lockdown" ? GameId::kLockdown : v == "canyon" ? GameId::kCanyon : GameId::kNone;
            if (x.game == GameId::kNone) return usage();
        }
        else if (a == "--level") {
            const std::string v = i + 1 < argc ? argv[++i] : "";
            x.race_level = v == "easy" ? 0 : v == "medium" ? 1 : v == "hard" ? 2 : -1;
            if (x.race_level < 0) return usage();
        }
        else if (a == "--ceiling") {
            const char* v = next();
            if (!v) return usage();
            x.ceiling_on = true;
            x.ceiling.metres = std::atof(v);
            std::snprintf(x.ceiling.from, sizeof(x.ceiling.from), x.ceiling.metres > 0 ? "SET" : "");
        }
        else if (a == "--map") x.map = true;
        else if (a == "--lines") { const char* v = next(); if (!v) return usage(); x.lines = std::atoi(v); }
        else if (a == "--lost") lost = true;
        else if (a == "--gyro") { const char* v = next(); if (!v || !GyroLines::parse(v, &which)) return usage(); }
        else if (a == "--no-gates") gates = false;
        else if (a == "--no-seat") seat = false;
        else if (a == "--area") {
            const char* v = next();
            int len = 0;
            for (; v && area.n < Area::kMax && std::sscanf(v, "%lf,%lf%n", &area.c[area.n].x, &area.c[area.n].y, &len) >= 2; v += len + (v[len] == ';')) area.c[area.n++].z = -8;
            if (!area.ok()) return usage();
        }
        else if (a == "--do") {
            const char* v = next();
            const char* c = v ? std::strchr(v, ',') : nullptr;
            if (!c) return usage();
            todo.push_back({ std::atof(v), c + 1 });
        }
        else if (a == "--bench") bench = true;
        else if (a == "--synth") { const char* v = next(); if (!v) return usage(); synth = v; }
        else if (a[0] == '-') return usage();
        else in = a;
    }

    SessionConfig sc;
    sc.lens = Lens::fisheye_hfov(1920, 1080, hfov);
    sc.pose.tilt_deg = tilt;
    sc.pose.heading_from_course = course;
    sc.seat = seat;

    if (!synth.empty()) {
        FILE* f = std::fopen(synth.c_str(), "w");
        if (!f) { std::perror(synth.c_str()); return 1; }
        ar_synth::Flight fl;
        sc.pose.tilt_deg = fl.tilt;
        Session s;
        s.configure(sc);
        s.record(f);
        Writer w{ s };
        fl.run(w);
        std::fclose(f);
        std::printf("%s: %.0f s, %zu gates, %d laps\n", synth.c_str(), fl.wait_s + fl.fly_s, s.gates().size(), s.race().laps());
        return 0;
    }
    if (in.empty()) return usage();

    FILE* f = std::fopen(in.c_str(), "r");
    if (!f) { std::perror(in.c_str()); return 1; }
    Session s;
    s.configure(sc);
    s.set_layers(gates, signal, home);
    s.set_extras(x);
    if (area.ok()) {
        std::string l = "KA 0";
        for (int i = 0; i < area.n; i++) l += " " + std::to_string(area.c[i].x) + " " + std::to_string(area.c[i].y) + " 8";
        s.play(l.c_str(), nullptr);
    }
    std::vector<double> took;
    size_t news = 0, vertices = 0, most = 0;
    Scene again;                     // one scene for all, as the goggles have it
    Vec3 home_was;
    bool home_known = false;
    double map_ms = 0;
    char line[1024];
    GyroLines lines(f, which);
    size_t shot = 0, frames = 0, bad = 0;
    double next_status = 0, ft;
    std::sort(shots.begin(), shots.end());
    while (lines.next(line, s)) {
        if (line[0] == '#' || line[0] == '\n') continue;
        ft = -1;
        if (!s.play(line, &ft)) { bad++; continue; }
        if (ft < 0) continue;
        frames++;
        for (auto& c : todo) {
            if (c.second.empty() || ft < c.first) continue;
            std::string reply;
            s.command(ft, c.second, &reply);
            std::printf("%8.2f  %s: %s\n", ft, c.second.c_str(), reply.c_str());
            c.second.clear();
        }
        const bool want = shot < shots.size() && ft >= shots[shot];
        Scene scene;
        if (signal) {
            const Pose p = s.pose(ft);
            const double d = std::max(3.0, norm(p.p));
            const Vec3 tree{ 32, 32, 0 };
            const double k = dot(p.p, tree) / (d * d);   // how far along the way to the quad the trees are
            const double off = k > 0 && k < 1 ? norm(Vec3{ p.p.x * k - tree.x, p.p.y * k - tree.y, 0 }) : 1e9;
            s.signal(ft, 53 - 20 * std::log10(d) - (off < 9 ? 14 : 0));
            const auto t0 = std::chrono::steady_clock::now();
            s.frame(ft, &scene);
            map_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        } else if (bench) {
            const size_t n0 = g_news;
            const auto t0 = std::chrono::steady_clock::now();
            s.frame(ft, &again);
            took.push_back(std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count());
            news += g_news - n0;
            vertices += again.mesh.vertices();
            most = std::max(most, (size_t)again.mesh.vertices());
        } else {
            s.frame(ft, want ? &scene : nullptr);
            if (want && lost) s.lost_scene(&scene);
        }
        if (home && s.home().known() && (!home_known || norm(s.home().at() - home_was) > 0.01)) {
            home_known = true;
            home_was = s.home().at();
            const Pose p = s.pose(ft);
            std::printf("%8.2f  home %.1f N %.1f E, %.1f m from the quad\n", ft, home_was.x, home_was.y, norm(home_was - Vec3{ p.p.x, p.p.y, 0 }));
        }
        for (const RaceEvent& e : s.events()) {
            if (e.kind == RaceEvent::kLapStart) std::printf("%8.2f  lap start\n", e.t);
            else if (e.kind == RaceEvent::kPass) std::printf("%8.2f  gate %d\n", e.t, e.gate + 1);
            else std::printf("%8.2f  lap %s%s\n", e.t, format_time(e.lap_s).c_str(), e.best ? "  best" : "");
        }
        if (ft >= next_status) {
            const Pose p = s.pose(ft);
            const Vec3 fw = p.forward();
            const double look = std::fmod(std::atan2(fw.y, fw.x) / kDeg + 360, 360);
            std::printf("%8.2f  %s%s%s  looking %3.0f  at %.1f %.1f up %.1f\n", ft, p.att ? "att" : "---",
                        p.north ? "+north" : "", p.pos ? " pos" : " ---", p.att ? look : 0.0,
                        p.p.x, p.p.y, -p.p.z);
            next_status = std::floor(ft) + 1;
        }
        if (want && !bench) {
            Image img(sc.lens.w, sc.lens.h);
            img.mesh(scene.mesh);
            char name[64];
            std::snprintf(name, sizeof(name), "/ar_%07.2f.ppm", ft);
            const std::string path = out_dir + name;
            std::printf("%8.2f  picture %s: %d vertices", ft, path.c_str(), scene.mesh.vertices());
            for (const Plate& p : scene.plates) std::printf("  [gate %d at %.0f,%.0f]", p.number, p.x, p.y);
            const RaceText& r = scene.race;
            if (r.show)
                std::printf("  [%s | best %s | gate %d/%d %.0f m%s%s]", r.in_lap ? format_time(r.lap_s).c_str() : "gate 1 to start",
                            r.best_s > 0 ? format_time(r.best_s).c_str() : "-", r.gate, r.gates, r.dist_m,
                            r.flash.empty() ? "" : " | ", r.flash.c_str());
            for (int i = 0; i < scene.labels; i++) std::printf("  [%s at %.0f,%.0f]", scene.label[i].text, scene.label[i].x, scene.label[i].y);
            if (scene.game.show) std::printf("  [%s | %s%s%s]", scene.game.title, scene.game.sub, scene.game.flash[0] ? " | " : "", scene.game.flash);
            if (scene.ceiling.text[0]) std::printf("  [%s]", scene.ceiling.text);
            if (scene.map.show) std::printf("  [map %s %s]", scene.map.range, scene.map.line);
            std::printf("\n");
            if (!img.save(path)) std::perror(path.c_str());
            while (shot < shots.size() && shots[shot] <= ft) shot++;
        }
    }
    std::fclose(f);
    if (signal && frames) std::printf("signal map: %zu cells, %.2f ms a frame\n", s.signal_map().cells(), map_ms / (double)frames);
    if (!took.empty()) {
        double sum = 0;
        for (double v : took) sum += v;
        std::sort(took.begin(), took.end());
        std::printf("a scene: %.1f us on average, %.1f the middle one, %.1f the 99th percentile, %.1f the longest; %zu vertices on average, %zu at most; %.2f allocations\n",
                    sum / took.size(), took[took.size() / 2], took[took.size() * 99 / 100], took.back(), vertices / took.size(), most, (double)news / took.size());
    }
    if (which != GyroLines::kRecorded)
        std::printf("turned by the %s gyro: %zu pictures, none of it for %zu\n", which == GyroLines::kFc ? "flight controller's" : "camera's", lines.given(), lines.without());
    std::printf("%zu pictures, %d laps, best %s%s\n", frames, s.race().laps(),
                s.race().has_best() ? format_time(s.race().best()).c_str() : "-",
                bad ? (", " + std::to_string(bad) + " lines not read").c_str() : "");
    return 0;
}
