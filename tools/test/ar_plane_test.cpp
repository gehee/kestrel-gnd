// Host test of the ground as one plane (ar/vio, VioConfig::plane) and of what stands on it (Session::seat_all):
// found over flat, sloped and stepped ground, not without a GPS nor indoors, through a take-off heading that was
// wrong; and gates put where the ground is while nobody looks.
#include <cstdio>
#include <cstring>
#include <future>
#include <string>
#include <unistd.h>

#include "tools/test/ar_quad.hpp"

using namespace ar;
using namespace ar_quad;

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

namespace {

const Lens kSmall = Lens::fisheye_hfov(kW, kH, 127);

// The ground: a slope, and past an edge (east) a bank that much higher.
struct Shape {
    double a = 0, b = 0, bank = 0, edge = 1e9;
    double z(double x, double y) const { return a * x + b * y - (y > edge ? bank : 0); }
};

void shoot(const ar_field::World& w, const Shape& s, double t, int seed, std::vector<uint8_t>* g) {
    g->resize((size_t)kW * kH);
    for (int y = 0; y < kH; y++) {
        const Pose p = truth(t + ((double)y / kH - 0.5) * VioConfig().readout_s);
        for (int x = 0; x < kW; x++) {
            const Vec3 d = rotate(p.q, kSmall.ray(x, y));
            double best = 1e9, v = 200 + 30 * d.z;
            auto grass = [&](double t, double up) {
                const double far = std::min(1.0, 15.0 / t), n = p.p.x + d.x * t, e = p.p.y + d.y * t;
                return 130 + far * (w.at(n * 25, (e + up) * 25) - 130) + 0.5 * (w.at(n * 1.5 + 300, (e + up) * 1.5) - 130);
            };
            for (int k = 0; k < 2; k++) {   // before the edge, and past it
                const double down = d.z - s.a * d.x - s.b * d.y, h = s.a * p.p.x + s.b * p.p.y - (k ? s.bank : 0) - p.p.z;
                if (std::fabs(down) < 1e-4 || h / down <= 0 || h / down >= best) continue;
                const double t = h / down;
                if ((p.p.y + d.y * t > s.edge) != (k == 1)) continue;
                best = t;
                v = grass(t, 0);
            }
            if (s.bank > 0 && std::fabs(d.y) > 1e-6) {   // its face
                const double t = (s.edge - p.p.y) / d.y, foot = s.a * (p.p.x + d.x * t) + s.b * s.edge, z = p.p.z + d.z * t;
                if (t > 0 && t < best && z < foot && z > foot - s.bank) { best = t; v = grass(t, z); }
            }
            for (int i = 0; i < 16; i++) {   // boards round the field, to steer by
                const double an = i * kPi / 8, nx = std::cos(an), ny = std::sin(an), dn = d.x * nx + d.y * ny;
                if (dn < 0.3) continue;
                const double t = (75 - p.p.x * nx - p.p.y * ny) / dn, u = -(p.p.x + d.x * t) * ny + (p.p.y + d.y * t) * nx, h = -(p.p.z + d.z * t);
                if (t <= 0 || t >= best || std::fabs(u) > 6 || h < -8 || h > 10) continue;
                best = t;
                v = w.at(u * 10 + 97 * i, h * 10 + 200);
            }
            (*g)[(size_t)y * kW + x] = (uint8_t)std::min(255.0, std::max(0.0, v + ((int)(ar_field::hash(x, y, seed) & 7) - 3.5)));
        }
    }
}

struct How {
    int plane = 1;
    Shape shape;
    double until = 30, wrong = 0;           // how far off its compass is, degrees
    double lost0 = 1e9, lost1 = 1e9;        // no fix between the two
};
struct Went {
    double height = 0, level = 0;           // how far off once it flies: its height, m; its level, degrees (the middle of it)
    double ground = 0;                      // the ground 15 m ahead against where it is, from the quad's height, where it is trusted (the middle, and
    double ground_most = 0;                 // the worst tenth), m
    double trusted = 0, first = -1;         // how much of the time (from 8 s); since when
    double off_then = 0;                    // the most its heading was off while the ground was trusted, degrees
    double turned = 0;                      // the most it was off at all
    int lost_ok = 0;                        // trusted without a fix, 3 s on
};

double part(std::vector<double> v, double f) {
    if (v.empty()) return 1e9;
    std::sort(v.begin(), v.end());
    return v[std::min(v.size() - 1, (size_t)(v.size() * f))];
}

Went fly(const How& h) {
    static const ar_field::World world;
    Session s;
    SessionConfig c;
    c.lens = kSmall;
    c.pose.tilt_deg = kTilt;
    s.configure(c);
    s.set_compass(0, true);
    s.set_together(0, true);
    Quad q{ &s };
    q.nose = h.wrong;
    VioFlight eye;
    VioConfig vc;
    vc.plane = h.plane;
    eye.configure(vc);
    std::vector<uint8_t> grey;
    std::vector<double> high, level, ground;
    const PoseConfig late;
    Went o;
    int air = 0;
    for (int i = 0; i / 60.0 < h.until; i++) {
        const double t = i / 60.0;
        q.until(t);
        s.set_armed(t, t >= 3);
        s.gyro(t, truth(t).q);
        if (i % 6 == 0) {
            const double m = t - late.gps_delay_s;
            const Vec3 v = rate(m), p = place(m);
            if (!(t >= h.lost0 && t < h.lost1))
                s.gps_ned(t, { p.x + 0.5 * std::sin(t), p.y + 0.5 * std::cos(t / 1.3), 0 }, 2, 14, std::hypot(v.x, v.y), std::fmod(std::atan2(v.y, v.x) / kDeg + 360, 360), 1);
            // The barometer: two metres off and back.
            s.height(t, -place(t - late.fc_delay_s).z + 2 * std::sin(std::max(0.0, t - 4) / 5), -rate(t - late.fc_delay_s).z);
        }
        if (i % 4 == 0) {
            shoot(world, h.shape, t, i, &grey);
            VioFeed f;
            s.take_feed(t, &f);
            f.lens_known = f.mount_known = true;
            const VioFlight::Out r = eye.step(f, grey.data(), nullptr, kW, kH, kSmall, t);
            s.vio(r.s, r.flight);
        }
        s.frame(t, nullptr);
        const Pose p = s.pose(t), r = truth(t);
        if (t < 6 || !p.pos || !s.placed(t)) continue;
        const double off = std::fabs(angle_diff(heading_of(p.q), heading_of(r.q)));
        o.turned = std::max(o.turned, off);
        const GroundPlane g = s.ground(t);
        if (g.ok && t > h.lost0 + 3.5 && t < h.lost1) o.lost_ok++;
        if (g.ok) {
            if (o.first < 0) o.first = t;
            o.off_then = std::max(o.off_then, off);
            const Vec3 fw = r.forward();
            const Vec3 at{ r.p.x + 15 * fw.x, r.p.y + 15 * fw.y, 0 }, there{ p.p.x + 15 * p.forward().x, p.p.y + 15 * p.forward().y, 0 };
            ground.push_back(std::fabs((g.at(there) - p.p.z) - (h.shape.z(at.x, at.y) - r.p.z)));
        }
        if (t < 8) continue;
        air++;
        o.trusted += g.ok;
        high.push_back(std::fabs(p.p.z - r.p.z));
        const Vec3 up = rotate(motion::qmul(p.q, motion::qconj(r.q)), { 0, 0, 1 });
        level.push_back(std::hypot(up.x, up.y) / kDeg);
    }
    o.trusted /= std::max(1, air);
    o.height = part(high, 0.5);
    o.level = part(level, 0.5);
    o.ground = part(ground, 0.5);
    o.ground_most = part(ground, 0.9);
    return o;
}

void say(const char* what, const Went& o) {
    std::printf("  %s: height off by %.2f m, level by %.2f degrees; the ground trusted %.0f %% of it, from %.1f s, off by %.2f m (%.2f)\n", what, o.height, o.level,
                100 * o.trusted, o.first, o.ground, o.ground_most);
}
void say_without(const Went& o) { std::printf("  without: height off by %.2f m, level by %.2f degrees\n", o.height, o.level); }

void shapes() {
    const struct { const char* name; Shape s; double ground, most; } all[] = {
        { "flat", {}, 0.5, 1.0 },
        { "a slope of 4 degrees", { 0.07, 0.0, 0, 1e9 }, 0.6, 1.2 },
        { "a bank of 2 m", { 0, 0, 2.0, 32 }, 1.2, 2.5 },
    };
    std::future<Went> went[3][2];
    for (int i = 0; i < 6; i++) {
        How h;
        h.shape = all[i / 2].s;
        h.plane = i % 2;
        went[i / 2][i % 2] = std::async(std::launch::async, fly, h);
    }
    for (const auto& k : all) {
        const Went off = went[&k - all][0].get(), on = went[&k - all][1].get();
        std::printf(" %s\n", k.name);
        say_without(off);
        say("with it", on);
        CHECK(off.trusted == 0);
        CHECK(on.trusted > 0.5 && on.first < 12);
        CHECK(on.ground < k.ground && on.ground_most < k.most);
        CHECK(on.height < off.height * (k.s.bank > 0 ? 1.1 : 0.9));
    }
}

void no_fix() {
    How h;
    h.lost0 = 14;
    h.lost1 = 24;
    const Went o = fly(h);
    say("no fix for 10 s", o);
    CHECK(o.lost_ok == 0 && o.first > 0 && o.first < 14);
}

// The compass 120 degrees off at take-off: nothing is said to be anywhere by it.
void wrong_heading() {
    How h;
    h.shape = { 0.07, 0, 0, 1e9 };
    h.wrong = 120;
    h.until = 40;
    const Went o = fly(h);
    say("heading 120 degrees off", o);
    std::printf("    off by %.0f degrees at the most, by %.1f while the ground was trusted\n", o.turned, o.off_then);
    CHECK(o.turned < 6);
    CHECK(o.first > 0 && o.off_then < 15 && o.ground < 0.8 && o.ground_most < 1.6);
}

// By the picture alone, and in a room: to the last digit as with no plane.
void not_there() {
    static const ar_field::World world;
    for (const bool room : { false, true }) {
        VioState at[2];
        bool ok = false;
        for (int plane = 0; plane < 2; plane++) {
            Session s;
            SessionConfig c;
            c.lens = kSmall;
            c.pose.tilt_deg = kTilt;
            s.configure(c);
            s.set_by_picture(0, true);
            Quad q{ &s };
            VioFlight eye;
            VioConfig vc;
            vc.plane = plane;
            eye.configure(vc);
            std::vector<uint8_t> grey;
            for (int i = 0; i / 15.0 < 14; i++) {
                const double t = i / 15.0;
                q.until(t);
                s.set_armed(t, t >= 3);
                ar_quad::shoot(world, t, i, &grey);
                VioFeed f;
                s.take_feed(t, &f);
                f.lens_known = f.mount_known = true;
                f.indoors = room;
                const VioFlight::Out r = eye.step(f, grey.data(), nullptr, kW, kH, kSmall, t);
                s.vio(r.s, r.flight);
                at[plane] = r.s;
                ok |= r.s.ground.ok || s.ground(t).ok;
            }
        }
        CHECK(!ok && at[0].ok && at[1].ok);
        CHECK(at[0].p.x == at[1].p.x && at[0].p.y == at[1].p.y && at[0].p.z == at[1].p.z && at[0].q.w == at[1].q.w);
    }
}

// ---- what stands on it: a session told where it is

struct Told {
    Session s;
    GroundPlane g;
    double t = 0;
    Scene scene;
    int moved_in_sight = 0;
    Told(const std::string& dir = "", bool seat = true) {
        SessionConfig c;
        c.lens = Lens::fisheye_hfov(1920, 1080, 127);
        c.pose.tilt_deg = 0;
        c.library_dir = dir;
        c.seat = seat;
        s.configure(c);
        s.set_together(0, true);
        s.gps(0.01, 45.0, 7.0, 2, 14, 0, 0, 1);    // (nowhere in particular)
        s.set_armed(0.02, true);
    }
    static bool sees(const Pose& p, const GateNed& g) {
        const Lens l = Lens::fisheye_hfov(1920, 1080, 127);
        const Hoop h = hoop_of(g);
        for (int i = 0; i < 16; i++) {
            double u, v;
            if (l.project(rotate(motion::qconj(p.q), h.at(std::cos(i * kPi / 8), std::sin(i * kPi / 8)) - p.p), &u, &v) && l.inside(u, v)) return true;
        }
        return false;
    }
    // At p, looking at heading, for so long; flying at v.
    void be(Vec3 p, double heading, double secs, Vec3 v = {}) {
        for (const double end = t + secs; t < end;) {
            t += 1 / 60.0;
            p = p + v * (1 / 60.0);
            s.gps_ned(t, { p.x, p.y, 0 }, 2, 14, norm(v), 0, 1);
            VioState x;
            x.t = t;
            x.q = from_euler(0, 0, heading);
            x.cam = camera_mount(0);
            x.p = p;
            x.v = v;
            x.placed = x.ok = true;
            x.sd_v = 0.1;
            x.ground = g;
            if (g.x < 400) { x.ground.x = p.x; x.ground.y = p.y; }   // (as it is told: from under the quad)
            const std::vector<GateNed> before = s.gates();
            s.vio(x, 1);
            s.frame(t, &scene);
            const Pose at = s.pose(t);
            for (size_t i = 0; i < before.size() && i < s.gates().size(); i++)
                if (before[i].c.z != s.gates()[i].c.z && (sees(at, before[i]) || sees(at, s.gates()[i]))) moved_in_sight++;
        }
    }
    std::string heights() const {
        std::string o;
        for (const GateNed& x : s.gates()) o += std::to_string(x.c.z) + " ";
        return o;
    }
};

GateNed gate(double n, double e, double up, double over) {
    GateNed g;
    g.c = { n, e, -up };
    g.heading = 0;
    g.size = 6;
    g.over = over;
    return g;
}
bool near(double a, double b, double by = 0.12) { return std::fabs(a - b) <= by; }

const GroundPlane kLow{ true, 2.5, 0, 0, 0, 0 };    // the ground 2.5 m under the take-off

// A course of three gates flown past: nothing that is seen moves, and out of sight each goes where it belongs.
void gates_seated() {
    Told k;
    // the first kept with its height over the ground; the second from before that was; the third too, and in the ground now
    k.s.set_gates({ gate(60, 0, 5, 5), gate(-60, 0, 10, 0), gate(0, 80, 4, 0) }, 0.03);
    k.be({ 0, 0, -5 }, 0, 2);                       // the ground not known: as ever
    CHECK(k.s.gates()[0].c.z == -5 && k.s.gates()[1].c.z == -10 && k.s.gates()[2].c.z == -4);
    k.g = kLow;
    k.be({ 0, 0, -5 }, 0, 5.4, { 10, 0, 0 });       // at the first, in sight all the way: it stays, though it is known by now
    CHECK(k.s.gates()[0].c.z == -5 && k.moved_in_sight == 0);
    CHECK(k.s.gates()[1].c.z == -10);               // (old, and well over the ground)
    k.be({ 90, 0, -5 }, 0, 3);                      // behind now
    CHECK(near(k.s.gates()[0].c.z, 2.5 - 5) && k.moved_in_sight == 0);
    // Seen again it stays put, whatever the plane says next.
    const double z = k.s.gates()[0].c.z;
    k.g.z = 1.0;
    k.be({ 0, 0, -5 }, 0, 4, { 8, 0, 0 });
    CHECK(k.s.gates()[0].c.z == z && k.moved_in_sight == 0);
    // Not trusted for a while: left where it is.
    k.g.ok = false;
    k.be({ 0, 0, -5 }, 180, 3);
    CHECK(k.s.gates()[0].c.z == z);
    // Higher ground: an old gate out of it, no more than that.
    k.g = { true, -2, 0, 0, 0, 0 };
    k.be({ 0, 0, -8 }, 180, 0.5);
    k.be({ 0, 40, -8 }, 270, 4);
    CHECK(near(k.s.gates()[2].c.z, -2 - min_gate_centre(6)));
    // Too far off for the plane to say.
    k.g = { true, -3, 0, 0, 500, 500 };
    const double was = k.s.gates()[2].c.z;
    k.be({ 0, 40, -8 }, 270, 3);
    CHECK(k.s.gates()[2].c.z == was);
    // Another flight: as the take-off has it, till the ground is known again.
    k.s.set_armed(k.t, false);
    k.s.set_armed(k.t, true);
    CHECK(k.s.gates()[0].c.z == -5 && k.s.gates()[1].c.z == -10 && k.s.gates()[2].c.z == -4);
    CHECK(k.moved_in_sight == 0);
    // Turned off: never.
    Told off("", false);
    off.s.set_gates({ gate(60, 0, 5, 5) }, 0.03);
    off.g = kLow;
    off.be({ 90, 0, -5 }, 0, 3);
    CHECK(off.s.gates()[0].c.z == -5 && !off.s.ground(off.t).ok);
    // Nonsense for a plane is none.
    Told bad;
    bad.s.set_gates({ gate(60, 0, 5, 5) }, 0.03);
    bad.g = { true, NAN, 0, 0, 0, 0 };
    bad.be({ 90, 0, -5 }, 0, 2);
    CHECK(bad.s.gates()[0].c.z == -5);
    // (a roof taken for the ground: farther off than any field is)
    bad.g = { true, 60, 0, 0, 0, 0 };
    bad.be({ 90, 0, -5 }, 0, 2);
    CHECK(bad.s.gates()[0].c.z == -5);
}

// Gates jumping about the plane's own unrest, lap after lap of it: never seen.
void unrest() {
    Told k;
    k.s.set_gates({ gate(40, 0, 5, 5), gate(40, 60, 5, 5), gate(-20, 60, 5, 5), gate(-20, 0, 5, 5) }, 0.03);
    int moves = 0;
    std::string was = k.heights();
    for (int lap = 0; lap < 6; lap++) {
        const struct { Vec3 from; double hd; Vec3 v; } side[] = { { { -20, 0, -5 }, 0, { 12, 0, 0 } }, { { 40, 0, -5 }, 90, { 0, 12, 0 } },
                                                                  { { 40, 60, -5 }, 180, { -12, 0, 0 } }, { { -20, 60, -5 }, 270, { 0, -12, 0 } } };
        for (const auto& l : side) {
            k.g = { true, 1.0 + 0.6 * std::sin(1.7 * k.t), 0.02 * std::sin(k.t), 0.02 * std::cos(1.3 * k.t), l.from.x, l.from.y };
            k.be(l.from, l.hd, 5, l.v);
            moves += k.heights() != was;
            was = k.heights();
        }
    }
    CHECK(moves > 6 && k.moved_in_sight == 0);
}

// Dropped, kept, taken out again elsewhere; recorded and played.
void kept() {
    char dir[] = "/tmp/ar_plane_XXXXXX";
    CHECK(mkdtemp(dir));
    const std::string kar = std::string(dir) + "/a.kar";
    std::string say, id;
    std::string heights;
    {
        Told k(dir);
        FILE* rec = std::fopen(kar.c_str(), "w");
        k.s.record(rec);
        k.g = kLow;
        k.be({ 0, 0, -6 }, 0, 0.5);
        CHECK(k.s.command(k.t, "drop", &say));      // 8.5 m over the ground
        k.be({ 30, 0, 1.5 }, 0, 0.5);               // 1 m over it, under the take-off: its bottom over the ground, not the take-off
        CHECK(k.s.command(k.t, "drop", &say));
        k.g.ok = false;
        k.be({ 30, 40, -7 }, 0, 0.5);
        CHECK(k.s.command(k.t, "drop", &say));      // the ground not known
        CHECK(k.s.gates().size() == 3 && near(k.s.gates()[0].over, 8.5, 1e-9) && near(k.s.gates()[0].c.z, -6, 1e-9));
        CHECK(near(k.s.gates()[1].over, 3.5, 1e-9) && near(k.s.gates()[1].c.z, 2.5 - 3.5, 1e-9) && k.s.gates()[2].over == 0);
        k.g = { true, 1.0, 0, 0, 0, 0 };            // (found better meanwhile: the gates by it, their file by the drop)
        k.be({ 50, 0, -6 }, 0, 4);
        CHECK(near(k.s.gates()[0].c.z, 1 - 8.5));
        CHECK(k.s.command(k.t, "finish", &say));
        id = k.s.course_id();
        k.be({ 50, 0, -6 }, 0, 4);
        heights = k.heights();
        std::fclose(rec);
        k.s.record(nullptr);
    }
    std::vector<Gate> g;
    CHECK(Library(dir).load(id, &g) && g.size() == 3 && near(g[0].over, 8.5, 0.006) && near(g[0].height, 6, 0.06) && g[2].over == 0);
    CHECK(Library(dir).set_best(id, 20) && Library(dir).load(id, &g) && near(g[1].over, 3.5, 0.006));
    // An older goggle's reader: five figures a line.
    FILE* f = std::fopen((std::string(dir) + "/" + id + ".txt").c_str(), "r");
    char line[1024];
    int five = 0;
    while (std::fgets(line, sizeof line, f)) {
        double v[5];
        five += line[0] != '#' && std::sscanf(line, "%lf %lf %lf %lf %lf", v, v + 1, v + 2, v + 3, v + 4) == 5 && v[4] == 6;
    }
    std::fclose(f);
    CHECK(five == 3);
    {   // another day, from 4 m higher up
        Told k(dir);
        CHECK(k.s.command(k.t, "select " + id, &say));
        k.g = { true, 6.5, 0, 0, 0, 0 };
        k.be({ 50, 0, -6 }, 0, 6);
        CHECK(near(k.s.gates()[0].c.z, 6.5 - 8.5) && near(k.s.gates()[1].c.z, 6.5 - 3.5));
    }
    for (const bool seat : { true, false }) {       // the recording: the same; and without any of it
        Session s;
        SessionConfig c;
        c.lens = Lens::fisheye_hfov(1920, 1080, 127);
        c.pose.tilt_deg = 0;
        c.seat = seat;
        s.configure(c);
        f = std::fopen(kar.c_str(), "r");
        int bad = 0;
        while (std::fgets(line, sizeof line, f)) {
            double ft = -1;
            if (line[0] != '#' && !s.play(line, &ft)) bad++;
            if (ft >= 0) s.frame(ft, nullptr);
        }
        std::fclose(f);
        std::string o;
        CHECK(!bad && s.gates().size() == 3);
        for (const GateNed& x : s.gates()) o += std::to_string(x.c.z) + " ";
        if (!seat) CHECK(near(s.gates()[0].c.z, -6, 0.01) && !s.ground(1).ok);
        else {
            double a[3], b[3];
            std::sscanf(o.c_str(), "%lf %lf %lf", a, a + 1, a + 2);
            std::sscanf(heights.c_str(), "%lf %lf %lf", b, b + 1, b + 2);
            CHECK(near(a[0], b[0]) && near(a[1], b[1]) && near(a[2], b[2]));   // (each within the least it is moved by)
        }
    }
    // Lines from before: no ground, no height over it.
    Session old;
    double ft;
    CHECK(old.play("O 0 2", &ft) && old.play("K 10.00 20.00 6.00 90.0 6.0", &ft));
    CHECK(old.play("OS 1.0000 1 2 1 0 0 0 1 2 -3 0 0 0 0 0 0 0 0 0 1 0 0 0 0.01 0.1 0.1 40", &ft));
    CHECK(old.gates().size() == 1 && old.gates()[0].over == 0 && old.gates()[0].c.z == -6 && !old.ground(1).ok);
    Library(dir).remove(id);
    unlink(kar.c_str());
    rmdir(dir);
}

// What the games put up keeps off ground that is higher than the take-off, and is no nearer to lower ground than ever.
void games_clear() {
    Field f;
    f.known = true;
    const Vec3 at{ 10, 0, 0 };
    CHECK(f.height(0, 3, at) == 6);
    f.ground = { true, -4, 0, 0, 0, 0 };
    CHECK(f.height(0, 3, at) == 10 && f.height(30, 3, at) == 30);
    f.ground.z = 4;
    CHECK(f.height(0, 3, at) == 6);
    f.ground = { true, -4, 0, 0, 200, 0 };          // (too far off to say)
    CHECK(f.height(0, 3, at) == 6);
}

}  // namespace

int main(int argc, char** argv) {
    const std::string only = argc > 1 ? argv[1] : "";
    if (only.empty() || only == "shapes") shapes();
    if (only.empty() || only == "no_fix") no_fix();
    if (only.empty() || only == "wrong") wrong_heading();
    if (only.empty() || only == "not_there") not_there();
    if (only.empty() || only == "seats") {
        gates_seated();
        unrest();
        kept();
        games_clear();
    }
    std::printf(fails ? "%d failed\n" : "ar_plane_test: all passed\n", fails);
    return fails != 0;
}
