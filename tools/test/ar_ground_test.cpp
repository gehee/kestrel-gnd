// Host test of the gates held to the ground by the picture (ar/ground) and set right by a
// printed marker (ar/tag, ar/marker): pictures of a made-up field, drawn through the lens from
// where the made-up flight (ar_synth.hpp) truly is, with a GPS that is a metre or two off.
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <dirent.h>
#include <unistd.h>

#include "ar/session.hpp"
#include "tools/test/ar_synth.hpp"

using namespace ar;

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

namespace {

uint32_t hash(int x, int y, int s) {
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + (uint32_t)s * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

// A field: grass and patches on flat ground, painted boards round it, sky, and a marker.
struct Field {
    static constexpr int N = 1024;
    std::vector<uint8_t> tex = std::vector<uint8_t>((size_t)N * N);
    bool has_marker = false;
    Marker m;
    Field() {
        auto noise = [](double x, double y, int per, int s) {
            const int ix = (int)std::floor(x), iy = (int)std::floor(y);
            double fx = x - ix, fy = y - iy;
            fx = fx * fx * (3 - 2 * fx);
            fy = fy * fy * (3 - 2 * fy);
            auto g = [&](int a, int b) { return (hash((ix + a) % per, (iy + b) % per, s) & 1023) / 1023.0; };
            return (g(0, 0) * (1 - fx) + g(1, 0) * fx) * (1 - fy) + (g(0, 1) * (1 - fx) + g(1, 1) * fx) * fy;
        };
        for (int y = 0; y < N; y++)
            for (int x = 0; x < N; x++)
                tex[(size_t)y * N + x] = (uint8_t)(50 + 70 * noise(x / 8.0, y / 8.0, N / 8, 1) + 60 * noise(x / 32.0, y / 32.0, N / 32, 2) +
                                                   40 * noise(x / 128.0, y / 128.0, N / 128, 3));
    }
    double at(double x, double y) const {   // tex, between its pixels
        const int ix = (int)std::floor(x), iy = (int)std::floor(y);
        const double fx = x - ix, fy = y - iy;
        auto g = [&](int a, int b) { return (double)tex[(size_t)((iy + b) & (N - 1)) * N + ((ix + a) & (N - 1))]; };
        return (g(0, 0) * (1 - fx) + g(1, 0) * fx) * (1 - fy) + (g(0, 1) * (1 - fx) + g(1, 1) * fx) * fy;
    }
    double shade(const Vec3& o, const Vec3& d) const {
        double best = 1e9, v = 200 + 30 * d.z;
        if (d.z > 1e-4) {
            const double t = -o.z / d.z, far = std::min(1.0, 15.0 / t);
            best = t;
            const double x = o.x + d.x * t, y = o.y + d.y * t;
            v = 130 + far * (at(x * 25, y * 25) - 130) + 0.5 * (at(x * 1.5 + 300, y * 1.5) - 130);
        }
        for (int i = 0; i < 16; i++) {   // boards 9 m wide, 8 m high, 60 m out
            const double a = i * kPi / 8, nx = std::cos(a), ny = std::sin(a), dn = d.x * nx + d.y * ny;
            if (dn < 0.3) continue;
            const double t = (60 - o.x * nx - o.y * ny) / dn;
            if (t <= 0 || t >= best) continue;
            const double u = -(o.x + d.x * t) * ny + (o.y + d.y * t) * nx, h = -(o.z + d.z * t);
            if (std::fabs(u) > 4.5 || h < 0 || h > 8) continue;
            best = t;
            v = at(u * 10 + 97 * i, h * 10);
        }
        if (has_marker) {
            const Vec3 n = rotate(m.q, { 0, 0, 1 }), l = rotate(motion::qconj(m.q), o - m.c), ld = rotate(motion::qconj(m.q), d);
            const double dn = dot(n, d);
            if (dn > 1e-3) {
                const double t = -l.z / ld.z, x = (l.x + ld.x * t) / m.size * 8 + 4, y = (l.y + ld.y * t) / m.size * 8 + 4;
                if (t > 0.1 && t < best && x > -1 && y > -1 && x < 9 && y < 9) {
                    const int cx = (int)std::floor(x), cy = (int)std::floor(y);
                    const bool in = cx >= 0 && cy >= 0 && cx < 8 && cy < 8, cell = cx >= 1 && cy >= 1 && cx < 7 && cy < 7;
                    v = !in || (cell && (tag_code(m.id) >> (35 - ((cy - 1) * 6 + cx - 1)) & 1)) ? 225 : 25;
                }
            }
        }
        return v;
    }
    void picture(const Lens& L, const Pose& p, int seed, std::vector<uint8_t>* g) const {
        g->resize((size_t)L.w * L.h);
        for (int y = 0; y < L.h; y++)
            for (int x = 0; x < L.w; x++) {
                const double v = shade(p.p, rotate(p.q, L.ray(x, y))) + ((int)(hash(x, y, seed) & 7) - 3.5);
                (*g)[(size_t)y * L.w + x] = (uint8_t)std::min(255.0, std::max(0.0, v));
            }
    }
};

constexpr int kW = 480, kH = 270;
const Lens kLens = Lens::fisheye_hfov(kW, kH, 127);

// Both sizes as hud/ar_vision makes them: the small one's pixels are the means of the big one's.
void both(const Field& f, const Pose& p, int seed, std::vector<uint8_t>* full, std::vector<uint8_t>* small) {
    Lens L = Lens::fisheye_hfov(kW * 2, kH * 2, 127);
    L.cx = kLens.cx * 2 + 0.5;
    L.cy = kLens.cy * 2 + 0.5;
    f.picture(L, p, seed, full);
    small->resize((size_t)kW * kH);
    for (int y = 0; y < kH; y++)
        for (int x = 0; x < kW; x++) {
            const uint8_t* a = &(*full)[(size_t)(2 * y) * kW * 2 + 2 * x];
            (*small)[(size_t)y * kW + x] = (uint8_t)((a[0] + a[1] + a[2 * kW] + a[2 * kW + 1] + 2) >> 2);
        }
}

Quat facing(double heading, double lean) {   // a marker upright, read by one looking that way
    return motion::qmul(from_euler(0, lean, heading), camera_mount(0));
}

void reading() {
    Field f;
    f.has_marker = true;
    int read = 0, asked = 0;
    double worst = 0;
    for (int i = 0; i < 12; i++) {
        f.m = Marker{ i * 9, 0.67, { 10, 0, -1.2 }, facing(-30 + 6 * i, 10) };
        Pose p;
        const double away = 3 + i * 0.75;
        p.p = { 10 - away, 1.0 - 0.15 * i, -1.5 };
        p.q = motion::qmul(from_euler(-25 + 5 * i, 5, 4), camera_mount(10));
        std::vector<uint8_t> full, small;
        both(f, p, i, &full, &small);
        MarkerEye eye;
        const TagReader::Pic a{ small.data(), kW, kH }, b{ full.data(), kW * 2, kH * 2 };
        std::vector<Sighting> seen;
        std::vector<Known> k;
        eye.look(a, &b, kLens, 1, { f.m }, &seen, &k);
        asked++;
        if (seen.size() != 1 || seen[0].id != f.m.id || k.size() != 4) { std::printf("  marker %d at %.1f m: not read (%zu)\n", f.m.id, away, seen.size()); continue; }
        read++;
        for (const Known& c : k) {
            const Vec3 d = rotate(motion::qconj(p.q), c.x - p.p);
            worst = std::max(worst, norm(d * (1 / norm(d)) - c.ray) * kLens.f);
        }
        // Placed from the one look: near enough to where it is.
        Marker m;
        CHECK(place_marker({ { p.q, p.p, seen[0] } }, 0.67, &m) && norm(m.c - f.m.c) < 0.04 * away);
    }
    std::printf("markers: %d of %d read, corners off by %.2f px at most\n", read, asked, worst);
    CHECK(read == asked && worst < 0.5);
    // None there: none read.
    f.has_marker = false;
    for (int i = 0; i < 4; i++) {
        Pose p;
        p.p = { 0, 0, -3 };
        p.q = motion::qmul(from_euler(5, 0, 90.0 * i), camera_mount(10));
        std::vector<uint8_t> full, small;
        both(f, p, i, &full, &small);
        TagReader r;
        std::vector<Tag> t;
        const TagReader::Pic a{ small.data(), kW, kH }, b{ full.data(), kW * 2, kH * 2 };
        r.read(a, &b, &t);
        CHECK(t.empty());
    }
    // A picture too small, or flat.
    TagReader r;
    std::vector<Tag> t;
    std::vector<uint8_t> flat(200 * 100, 90);
    r.read({ flat.data(), 200, 100 }, nullptr, &t);
    r.read({ flat.data(), 20, 10 }, nullptr, &t);
    CHECK(t.empty());
}

// A flight whose GPS and height are off, through a Session and an eye as hud/ar_vision's.
struct Eyed {
    Session& s;
    const ar_synth::Flight& fl;
    Field& f;
    Vec3 off;                 // the GPS's and the barometer's error
    bool eye = true;
    double from = 0;          // errors counted from here on
    Vec3 course{};            // where the course's own places are off by: errors are from there
    double sway = 1;          // seconds, a radian of the GPS's wander, times about 5
    double wander = 0.4;      // and how far, m
    double late = 0.07;       // a picture's result comes this much later
    GroundTracker g{};
    MarkerEye me{};
    Session::Epoch ep{};
    double next = 0;
    Quat raw{};
    struct Out { double t; Correction c; Session::Epoch e; std::vector<Sighting> seen; };
    std::vector<Out> out{};
    std::vector<double> err{}, err_at{}, moved{};   // m; m a second
    std::vector<Vec3> was{};
    int marked = 0;
    double last_mark = -1;    // the marker seen last

    void gates(const std::vector<GateNed>&) {}
    void gyro(double t, const Quat& q) { raw = q; s.gyro(t, q); }
    void fc(double t, double r, double p, double h) { s.fc_attitude(t, r, p, h); }
    void fix(double t, const Vec3& ne, double sp, double c) {
        // wandering besides, a few decimetres
        s.gps_ned(t, ne + Vec3{ off.x + wander * std::sin(t / 5 / sway), off.y + wander * std::cos(t / 6 / sway), 0 }, 2, 12, sp, c);
    }
    void height(double t, double a, double v) { s.height(t, a - off.z + wander * std::sin(t / 3 / sway), v); }
    void frame(double t) {
        while (!out.empty() && out.front().t + late <= t) {
            for (const Sighting& x : out.front().seen) s.sighted(x);
            s.correct(out.front().c, out.front().e);
            out.erase(out.begin());
        }
        const Pose p = s.filter_pose(t), tr = fl.truth(t);
        if (eye && t >= next && p.pos && p.att && p.north) {
            next = t + 1.0 / 15;
            std::vector<uint8_t> full, small;
            const bool near = f.has_marker && norm(f.m.c - tr.p) < 14;
            if (near) both(f, tr, (int)(t * 1000), &full, &small);
            else f.picture(kLens, tr, (int)(t * 1000), &small);
            if (s.epoch().all != ep.all) g.reset();
            else if (!(s.epoch() == ep)) g.lost(s.epoch().turn != ep.turn, s.epoch().height != ep.height);
            ep = s.epoch();
            Out o{ t, {}, ep, {} };
            std::vector<Known> k;
            const TagReader::Pic a{ small.data(), kW, kH }, b{ full.data(), kW * 2, kH * 2 };
            if (near) me.look(a, &b, kLens, t, s.markers(), &o.seen, &k);
            g.known(k, s.markers_day_m());
            g.step(small.data(), nullptr, kW, kH, kLens, t, p.q, p.p, &raw);
            if (g.marked() > marked) last_mark = t;
            marked = g.marked();
            o.c = g.correction();
            out.push_back(std::move(o));
        }
        s.frame(t, nullptr);
        if (t < from) return;
        const Vec3 x = s.pose(t).p - tr.p - course;
        const double e = norm(x);
        err.push_back(e);
        was.push_back(x);
        const size_t sec = 67;   // pictures a second
        if (was.size() > sec) moved.push_back(norm(x - was[was.size() - 1 - sec]));
        if (marked > 5 && t < last_mark + 1) err_at.push_back(e);   // by it, and a second on
    }
};

double part(std::vector<double> v, double f) {
    if (v.empty()) return 1e9;
    std::sort(v.begin(), v.end());
    return v[std::min(v.size() - 1, (size_t)(v.size() * f))];
}

ar_synth::Flight small_ring() {
    ar_synth::Flight fl;
    fl.radius = 18;
    fl.speed = 8;
    fl.alt = 3;
    fl.tilt = 15;
    fl.wait_s = 3;
    fl.fly_s = 16;
    fl.start_deg = -40;
    return fl;
}

SessionConfig session_config(const std::string& dir) {
    SessionConfig c;
    c.library_dir = dir;
    c.pose.tilt_deg = 15;
    c.pose.ekf = c.pose.ekf_accel = c.pose.ekf_fc_accel = false;   // (no flight controller's accelerometer here, as in ar_test)
    c.pose.gps_delay_s = 0.15;
    c.lens = Lens::fisheye_hfov(1920, 1080, 127);
    return c;
}

// The GPS and the barometer swaying over seconds, and the gates with them: with the picture, less.
void wandering() {
    const ar_synth::Flight fl = small_ring();
    double off[2] = {};
    for (int eye = 0; eye < 2; eye++) {
        Field f;
        Session s;
        s.configure(session_config(""));
        Eyed d{ s, fl, f, { 0, 0, 0 } };
        d.eye = eye;
        d.sway = 0.3;
        d.from = 7;
        fl.run(d);
        off[eye] = part(d.moved, 0.5);
        std::printf("a swaying GPS, %s the picture: the gates move %.2f m in a second (p90 %.2f), off by %.2f\n", eye ? "with" : "without", off[eye],
                    part(d.moved, 0.9), part(d.err, 0.5));
    }
    CHECK(off[1] < off[0] * 0.7);
}

// A course recorded beside a marker, then flown another day with the GPS off by another metre
// and a half, and the barometer by one: from the marker on, the gates are where they were.
void another_day() {
    char dir[] = "/tmp/ar_ground_test.XXXXXX";
    CHECK(mkdtemp(dir) != nullptr);
    const ar_synth::Flight fl = small_ring();
    Field f;
    f.has_marker = true;
    const double a = 25 * kDeg;   // by the ring, read flying along it
    f.m = Marker{ 7, 0.67, { 16.5 * std::cos(a), 16.5 * std::sin(a), -1.4 }, facing(100, 5) };
    std::string id, reply;
    char* text = nullptr;
    size_t text_n = 0;
    {
        Session s;
        s.configure(session_config(dir));
        FILE* rec = open_memstream(&text, &text_n);
        s.record(rec);
        s.gps(0, 47.0, 8.0, 2, 12, 0, 0);   // the first fix: the origin
        CHECK(s.command(0, "record", &reply));
        Eyed d{ s, fl, f, { 0, 0, 0 } };
        d.late = 0.05;
        d.wander = 0.15;
        fl.run(d);
        CHECK(s.markers().size() == 1);
        if (s.markers().size() == 1) {
            const Marker& m = s.markers()[0];
            std::printf("recorded: the marker placed %.2f m from where it is\n", norm(m.c - f.m.c));
            CHECK(m.id == 7 && norm(m.c - f.m.c) < 1.0);
        }
        CHECK(s.command(19, "drop", &reply));
        CHECK(s.command(19, "finish", &reply));
        id = s.course_id();
        s.record(nullptr);
        std::fclose(rec);
    }
    // Kept with the course, through a new best lap too, and read by those who know no markers.
    Library lib(dir);
    std::vector<Gate> g;
    std::vector<MarkerGeo> mk;
    CHECK(!id.empty() && lib.load(id, &g, &mk) && g.size() == 1 && mk.size() == 1);
    CHECK(lib.set_best(id, 12.5) && lib.load(id, &g, &mk) && mk.size() == 1 && mk[0].id == 7);
    CHECK(lib.load(id, &g) && g.size() == 1);
    Vec3 placed;
    double off[2] = {};
    for (int day = 0; day < 2; day++) {   // 0: the marker taken away
        Session s;
        s.configure(session_config(dir));
        CHECK(s.command(0, "select " + id, &reply));
        s.gps(0, 47.0, 8.0, 2, 12, 0, 0);
        CHECK(s.markers().size() == 1);
        if (s.markers().empty()) break;
        placed = s.markers()[0].c - f.m.c;   // as far off as the recording's GPS was then
        Field f2 = f;
        f2.has_marker = day == 1;
        Eyed d{ s, fl, f2, { 1.2, -0.9, -1.0 } };
        d.from = 4.5;
        d.wander = 0.15;
        d.course = placed;
        fl.run(d);
        off[day] = part(d.err, 0.5);
        std::printf("another day, %s the marker: off by %.2f m round the lap", day ? "with" : "without", off[day]);
        if (day) std::printf(", %.2f by the marker (p90 %.2f), seen in %d pictures", part(d.err_at, 0.5), part(d.err_at, 0.9), d.marked);
        std::printf("\n");
        if (day) CHECK(d.marked > 10 && part(d.err_at, 0.5) < 0.35 && off[1] < off[0] * 0.75);
        else CHECK(off[0] > 1.2);
    }
    // The recording, played back: the same poses, the marker where it was placed.
    if (text) {
        Session s;
        s.configure(session_config(""));
        int bad = 0, x = 0, n = 0;
        for (char* p = text; *p;) {
            char* e = std::strchr(p, '\n');
            if (!e) break;
            *e = 0;
            double ft;
            x += *p == 'X';
            n += *p == 'N';
            if (*p != '#' && !s.play(p, &ft)) bad++;
            else if (*p == 'F') s.frame(ft, nullptr);
            p = e + 1;
        }
        CHECK(bad == 0 && x > 50 && n > 5 && s.markers().size() == 1);
        std::free(text);
    }
    if (DIR* d = opendir(dir)) {
        while (dirent* e = readdir(d)) if (e->d_name[0] != '.') unlink((std::string(dir) + "/" + e->d_name).c_str());
        closedir(d);
    }
    rmdir(dir);
}

// What is not a flight: nothing breaks, nothing is made up.
void nonsense() {
    GroundTracker g;
    std::vector<uint8_t> grey((size_t)kW * kH, 128);
    for (int i = 0; i < 40; i++) g.step(grey.data(), nullptr, kW, kH, kLens, i * 0.03, Quat{ 1, 0, 0, 0 }, Vec3{ 0, 0, -3 });
    CHECK(!g.correction().ok);
    CHECK(!g.step(grey.data(), nullptr, 20, 10, kLens, 3, Quat{ 1, 0, 0, 0 }, Vec3{}));
    CHECK(!g.step(grey.data(), nullptr, kW, kH, kLens, NAN, Quat{ 1, 0, 0, 0 }, Vec3{}));
    CHECK(!g.step(grey.data(), nullptr, kW, kH, kLens, 3, Quat{ NAN, 0, 0, 0 }, Vec3{}));
    // Noise, another picture every time.
    for (int i = 0; i < 40; i++) {
        for (size_t k = 0; k < grey.size(); k++) grey[k] = (uint8_t)hash((int)k, i, 5);
        g.step(grey.data(), nullptr, kW, kH, kLens, 4 + i * 0.03, Quat{ 1, 0, 0, 0 }, Vec3{ 0, 0, -3 });
        const Correction& c = g.correction();
        CHECK(finite(c.p) && finite(c.r) && norm(c.p) < 0.5);
    }
    // A marker's word far off, once: not taken.
    std::vector<Known> k;
    for (int i = 0; i < 4; i++) k.push_back({ Vec3{ 5 + (i & 1) * 0.5, 4, -1 - (i >> 1) * 0.5 }, 0.02, Vec3{ 0, 0, 1 } });
    g.known(k, 2);
    g.step(grey.data(), nullptr, kW, kH, kLens, 6, Quat{ 1, 0, 0, 0 }, Vec3{ 0, 0, -3 });
    CHECK(g.marked() == 0);
    // A session: a correction of an epoch gone is not taken, nor one that is no number.
    Session s;
    s.configure(session_config(""));
    const Session::Epoch was = s.epoch();
    s.gyro_reset(1);
    CHECK(!(was == s.epoch()));
    Correction c;
    c.t = 1;
    c.p = { NAN, 0, 0 };
    c.ok = true;
    s.correct(c, s.epoch());
    c.p = { 3, 0, 0 };
    s.correct(c, was);
    s.frame(1.1, nullptr);
    CHECK(finite(s.pose(1.1).p));
    CHECK(!place_marker({}, 0.67, nullptr));
}

}  // namespace

int main(int argc, char** argv) {
    const std::string only = argc > 1 ? argv[1] : "";
    if (only.empty() || only == "read") reading();
    if (only.empty() || only == "odd") nonsense();
    if (only.empty() || only == "wander") wandering();
    if (only.empty() || only == "day") another_day();
    std::printf(fails ? "%d failed\n" : "all passed\n", fails);
    return fails != 0;
}
