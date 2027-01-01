// Host test of the AR gates (ar/): the geometry, the lens, the course file, dropping a
// gate, the race, and a whole made-up flight (tools/test/ar_synth.hpp) through a
// Session - gates drawn where the truth says, laps counted, and a recording that plays
// back to the same.
#include <cstdio>
#include <cstring>
#include <string>
#include <unistd.h>

#include "ar/calib.hpp"
#include "ar/fc_gyro.hpp"
#include "ar/flow.hpp"
#include "ar/session.hpp"
#include "ar/status.hpp"
#include "tools/ar_gyro.hpp"
#include "tools/test/ar_synth.hpp"

using namespace ar;

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
static bool near(double a, double b, double tol) { return std::fabs(a - b) <= tol; }

// The trackers, as these tests were written for: the made-up flights send no flight
// controller accelerometer (the replays of recorded flights check the Kalman filter on it).
static PoseConfig trackers() {
    PoseConfig pc;
    pc.ekf = pc.ekf_accel = pc.ekf_fc_accel = false;
    pc.fc_acc_tilt_deg = -1;
    pc.ekf_baro_m = 0.10;
    pc.ekf_q_accel = 0.3;
    pc.baro_pitch_m_per_deg = 0;
    pc.baro_pitch_tau_s = 0;
    pc.gps_delay_s = 0.15;           // the fixes below come 0.15 s late, as an older receiver's did
    return pc;
}

static void geometry() {
    // heading_of(from_euler) is the heading, whatever the roll and pitch (under 90)
    CHECK(near(heading_of(from_euler(20, -30, 123)), 123, 1e-9));
    CHECK(near(heading_of(from_euler(0, 0, 359)), 359, 1e-9));
    // Pitch nose up: the nose points up (-z).
    Vec3 nose = rotate(from_euler(0, 30, 0), { 1, 0, 0 });
    CHECK(near(nose.z, -0.5, 1e-9) && near(nose.x, std::sqrt(0.75), 1e-9));
    // Roll right: the right side goes down (+z).
    Vec3 right = rotate(from_euler(30, 0, 0), { 0, 1, 0 });
    CHECK(near(right.z, 0.5, 1e-9));
    // Heading 90: the nose points east.
    nose = rotate(from_euler(0, 0, 90), { 1, 0, 0 });
    CHECK(near(nose.y, 1, 1e-9));
    // The camera, tilted up 30: its lens along the nose and up; its x to the right; its y down and forward.
    const Quat m = camera_mount(30);
    Vec3 z = rotate(m, { 0, 0, 1 }), x = rotate(m, { 1, 0, 0 }), y = rotate(m, { 0, 1, 0 });
    CHECK(near(z.x, std::cos(30 * kDeg), 1e-9) && near(z.z, -0.5, 1e-9));
    CHECK(near(x.y, 1, 1e-9));
    CHECK(near(y.z, std::cos(30 * kDeg), 1e-9) && near(y.x, 0.5, 1e-9));
    CHECK(near(angle_diff(10, 350), 20, 1e-9) && near(angle_diff(350, 10), -20, 1e-9));
    // from_matrix(qmat(q)) == q (or -q)
    const Quat q = motion::qnorm(Quat{ 0.3, -0.7, 0.2, 0.6 });
    double mm[9];
    motion::qmat(q, mm);
    const Quat r = from_matrix(mm);
    CHECK(near(std::fabs(r.w * q.w + r.x * q.x + r.y * q.y + r.z * q.z), 1, 1e-9));
    // Latitude and longitude to metres and back; a degree of latitude is 111.2 km.
    Geo geo;
    geo.set_origin(45.5, -73.6);
    Vec3 p = geo.to_ned(45.501, -73.6, 12);
    CHECK(near(p.x, 111.19, 0.05) && near(p.y, 0, 1e-6) && p.z == -12);
    p = geo.to_ned(45.5, -73.599, 0);
    CHECK(near(p.y, 111.19 * std::cos(45.5 * kDeg), 0.05));
    double lat, lon;
    geo.to_latlon({ 123.4, -56.7, 0 }, &lat, &lon);
    p = geo.to_ned(lat, lon, 0);
    CHECK(near(p.x, 123.4, 1e-6) && near(p.y, -56.7, 1e-6));
}

static void lens() {
    Lens l = Lens::fisheye_hfov(1920, 1080, 150);
    double u, v;
    CHECK(l.project({ 0, 0, 1 }, &u, &v) && u == 960 && v == 540);
    // 75 degrees right: the picture's edge
    CHECK(l.project({ std::sin(75 * kDeg), 0, std::cos(75 * kDeg) }, &u, &v) && near(u, 1920, 1e-6) && near(v, 540, 1e-6));
    // 45 degrees down: f * pi/4 below the centre
    CHECK(l.project({ 0, 1, 1 }, &u, &v) && near(v, 540 + l.f * kPi / 4, 1e-6));
    // behind, past 100 degrees: not drawn
    CHECK(!l.project({ 0, 0, -1 }, &u, &v));
    CHECK(l.project({ 1, 0, -0.1 }, &u, &v) && !l.inside(u, v));   // 96 degrees: drawn, off the picture
    Lens p;
    p.kind = Lens::kPinhole;
    CHECK(p.project({ 0.1, 0, 1 }, &u, &v) && near(u, 960 + 81.4, 1e-6));
    CHECK(!p.project({ 0, 0, -1 }, &u, &v) && !p.project({ 1, 0, 0 }, &u, &v));
}

static void course_file() {
    char path[] = "/tmp/ar_test_course_XXXXXX";
    const int fd = mkstemp(path);
    CHECK(fd >= 0);
    close(fd);
    std::vector<Gate> g(2);
    g[0] = { 45.50000123, -73.60000456, 10, 90, 6 };
    g[1] = { 45.5001, -73.6002, 22.5, 270.5, 4 };
    CHECK(save_course(path, g));
    std::vector<Gate> back;
    CHECK(load_course(path, &back) && back.size() == 2);
    CHECK(near(back[0].lat, 45.50000123, 1e-8) && near(back[0].lon, -73.60000456, 1e-8));
    CHECK(back[1].height == 22.5 && back[1].heading == 270.5 && back[1].size == 4);
    // comments, short lines, no size, nonsense
    FILE* f = std::fopen(path, "w");
    std::fprintf(f, "# a course\n45.5 -73.6 10 0   # gate 1\n\n1 2\n95 0 1 1 1\n45.6 -73.5 5 180 -2\n");
    std::fclose(f);
    CHECK(load_course(path, &back) && back.size() == 2 && back[0].size == 6 && back[1].size == 6);
    CHECK(!load_course("/nonexistent/course.txt", &back) && back.empty());
    // Figures that are no numbers, or no gate's: not one of them is a gate (made-up places, all of them).
    f = std::fopen(path, "w");
    for (const char* l : { "nan 20 10 0 6", "10 nan 10 0 6", "10 20 nan 0 6", "10 20 10 nan 6", "10 20 10 0 nan", "inf 20 10 0 6", "10 -inf 10 0 6", "10 20 inf 0 6",
                           "10 20 10 inf 6", "10 20 10 0 inf", "1e300 20 10 0 6", "10 20 1e300 0 6", "10 20 -1e300 0 6", "10 20 10 1e300 6", "10 20 10 0 1e300",
                           "NAN 20 10 0", "10 20 INFINITY 0", "10 20 10 0 0.5", "10 20 10 0 101", "10 20 -501 0 6", "10 20 118 0 6", "10 20 10 721 6", "10 20 10 -721 6" })
        std::fprintf(f, "%s\n", l);
    std::fclose(f);
    back.assign(1, Gate{});
    CHECK(load_course(path, &back) && back.empty());
    // And the widest the Companion's way in takes: all of them gates, as they are written ("over" that is none, 0).
    f = std::fopen(path, "w");
    std::fprintf(f, "10 20 -500 -720 1\n-90 180 70 720 100\n90 -180 117 360 6 199.5\n10 20 10 0 6 nan\n10 20 10 0 6 inf\n");
    std::fclose(f);
    CHECK(load_course(path, &back) && back.size() == 5);
    if (back.size() == 5) {
        CHECK(back[0].height == -500 && back[0].heading == -720 && back[0].size == 1 && back[1].lat == -90 && back[1].lon == 180 && back[1].size == 100);
        CHECK(back[2].height == 117 && back[2].over == 199.5 && back[3].over == 0 && back[4].over == 0);
        for (const Gate& x : back) CHECK(std::isfinite(x.lat + x.lon + x.height + x.heading + x.size + x.over));
    }
    unlink(path);
    // a gate kept low (its 6 m sides into the ground) is drawn with its bottom 0.5 m up
    Geo geo;
    geo.set_origin(45.5, -73.6);
    CHECK(near(to_ned(geo, Gate{ 45.5, -73.6, 2.2, 0, 6 }).c.z, -3.5, 1e-6));
    CHECK(near(to_ned(geo, Gate{ 45.5, -73.6, 10, 0, 6 }).c.z, -10, 1e-6));
}

static Pose level_pose(double heading, double alt, double pitch = 0) {
    Pose p;
    p.att = p.pos = p.north = true;
    p.q = motion::qmul(from_euler(0, pitch, heading), camera_mount(0));
    p.p = { 5, 6, -alt };
    return p;
}

static void dropping() {
    GateNed g;
    const char* why = "";
    CHECK(drop_gate(level_pose(90, 10), 15, 5, 0, &g, &why));
    CHECK(near(g.c.x, 5, 1e-9) && near(g.c.y, 21, 1e-9) && near(g.c.z, -10, 1e-9) && near(g.heading, 90, 1e-9));
    CHECK(drop_gate(level_pose(0, 0.5, 20), 0, 5, 3, &g, &why) && g.c.z == -3.0);   // on the ground: its 5 m gate's bottom 0.5 m up
    CHECK(!drop_gate(level_pose(0, 10, -89), 15, 5, 0, &g, &why) && !std::strcmp(why, "camera straight up or down"));
    CHECK(!drop_gate(level_pose(0, 118), 15, 5, 0, &g, &why) && !std::strcmp(why, "above 120 m"));
    CHECK(!drop_gate(level_pose(0, 10), 15, 5, kMaxGates, &g, &why));
    Pose nopos = level_pose(0, 10);
    nopos.pos = false;
    CHECK(!drop_gate(nopos, 15, 5, 0, &g, &why) && !std::strcmp(why, "no GPS"));
}

static void racing() {
    // Three gates on a line north, 20 m apart, facing north; back south outside them.
    std::vector<GateNed> g(3);
    for (int i = 0; i < 3; i++) { g[i].c = { 20.0 * i, 0, -10 }; g[i].heading = 0; g[i].size = 4; }
    Race r;
    r.set_gates(g);
    std::vector<RaceEvent> ev;
    double t = 0;
    auto fly = [&](Vec3 a, Vec3 b, double secs) {
        for (int i = 1; i <= (int)(secs * 10); i++) { t += 0.1; r.step(t, lerp(a, b, i / (secs * 10)), &ev); }
    };
    const Vec3 start{ -10, 0, -10 }, end{ 50, 0, -10 }, back{ 50, 30, -10 }, home{ -10, 30, -10 };
    r.step(t, start, &ev);
    fly(start, end, 6);       // through 1, 2, 3
    CHECK(ev.size() == 3 && ev[0].kind == RaceEvent::kLapStart && ev[1].kind == RaceEvent::kPass && ev[1].gate == 1 && ev[2].gate == 2);
    CHECK(near(ev[0].t, 1.0, 1e-9) && r.in_lap() && r.next_gate() == 0);
    fly(end, back, 3); fly(back, home, 6); fly(home, start, 3);
    ev.clear();
    fly(start, end, 6);       // gate 1 ends the lap (18 s) and starts the next
    CHECK(ev.size() >= 2 && ev[0].kind == RaceEvent::kLap && near(ev[0].lap_s, 18, 1e-6) && ev[0].best);
    CHECK(r.has_best() && r.laps() == 1);
    CHECK(r.lap_number() == 2);
    double d = 99;
    CHECK(r.delta(&d) && near(d, 0, 0.11));   // gates 2 and 3 at the first lap's pace
    Vec3 gp;
    CHECK(r.ghost_at(t, &gp));   // 6 s into this lap: where the first was at 6 s
    CHECK(near(gp.x, 50, 0.6) && near(gp.y, 0, 0.6));
    // Missing the square (3.5 m + 1.5 m margin off the centre, sideways) does not count.
    r.restart();
    ev.clear();
    r.step(t += 0.1, { -10, 5.0, -10 }, &ev);
    fly({ -10, 5.0, -10 }, { 10, 5.0, -10 }, 2);
    CHECK(ev.empty() && !r.in_lap());
    fly({ 10, 3.0, -10 }, { -10, 3.0, -10 }, 2);   // inside the margin, flown backwards: counts
    CHECK(ev.size() == 1 && ev[0].kind == RaceEvent::kLapStart);
    // A GPS jump across a gate is not a pass.
    ev.clear();
    r.step(t += 0.1, { 15, 0, -10 }, &ev);
    r.step(t += 0.1, { 85, 0, -10 }, &ev);
    CHECK(ev.empty());
    // One gate: each pass is a lap.
    Race one;
    one.set_gates({ g[0] });
    ev.clear();
    // (a hundredth of a second at a time, as pictures come)
    Vec3 at{ -5, 0, -10 };
    t = 0;
    one.step(0, at, &ev);
    auto to = [&](double when, Vec3 b) {
        const Vec3 a = at;
        const double t0 = t;
        const int n = (int)std::lround((when - t0) * 100);
        for (int k = 1; k <= n; k++) { t = t0 + k * 0.01; at = lerp(a, b, (double)k / n); one.step(t, at, &ev); }
    };
    to(1, { 5, 0, -10 });
    to(5, { -5, 0, -10 });
    CHECK(ev.size() == 3 && ev[2].kind == RaceEvent::kLapStart);
    ev.clear();
    to(9, { 5, 0, -10 });
    CHECK(ev.size() == 2 && ev[0].kind == RaceEvent::kLap && near(ev[0].lap_s, 4, 1e-6) && ev[1].kind == RaceEvent::kLapStart);
    // Back into it and hovering there, the place wandering over its plane: that one lap, no more.
    // Out and through again: one.
    ev.clear();
    to(10, { 0.1, 0, -10 });
    for (int i = 0; i < 1000; i++) one.step(10.01 + i * 0.01, { 0.15 * std::sin(i * 0.35), 0, -10 }, &ev);
    CHECK(ev.size() == 2 && ev[0].kind == RaceEvent::kLap && one.in_lap() && one.laps() == 3);
    ev.clear();
    t = 20;
    at = { 0.1, 0, -10 };
    to(21, { 6, 0, -10 });
    to(22, { -6, 0, -10 });
    CHECK(ev.size() == 2 && ev[0].kind == RaceEvent::kLap && near(ev[0].lap_s, 21.5 - 10, 0.1));
    // The place unknown for a second, found again on the gate's other side: nobody saw it go through.
    ev.clear();
    t += 1;
    one.step(t, { 6, 0, -10 }, &ev);
    CHECK(ev.empty());
    // No place at all, and a place that is no number: neither is a pass, nor the end of the race.
    one.step(t + 0.01, { NAN, 0, -10 }, &ev);
    one.step(NAN, { -6, 0, -10 }, &ev);
    CHECK(ev.empty());
}

// The course selected is kilometres away (the last one raced, at another field): the racing
// line stays as short as it is at home.
static void far_course() {
    for (double km : { 0.1, 30.0, 3000.0 }) {
        std::vector<GateNed> g(4);
        for (int i = 0; i < 4; i++) g[i].c = { km * 1000 + 20 * (i % 2), 20.0 * (i / 2), -4 };
        Race r;
        r.set_gates(g);
        Pose p;
        p.att = p.pos = p.north = true;
        p.p = { 0, 0, -4 };
        p.q = motion::qmul(from_euler(0, 0, 0), camera_mount(0));   // (looking at them)
        SceneState st;
        Scene s;
        build_scene(Lens(), p, g, r, 1.0, st, &s);
        std::printf("a course %g km away: %d vertices\n", km, s.mesh.vertices());
        CHECK(s.mesh.vertices() > 1000 && s.mesh.vertices() < 30000);
    }
}

// A made-up flight with the video out for a moment: nothing comes, and the turn the camera
// made meanwhile is missing from its gyro from then on.
struct GapDriver {
    Session& s;
    const ar_synth::Flight& fl;
    Lens lens;
    double from, to;
    bool out = false, tell = true;
    Quat before, lost;
    int laps = 0, checked = 0;
    double back = -1, worst_px = 0, worst_m = 0;
    bool skip(double t) const { return t > from && t < to; }
    void gates(const std::vector<GateNed>& g) { s.set_gates(g, 0); }
    void gyro(double t, const Quat& q) {
        if (t <= from) before = q;
        if (skip(t)) { out = true; return; }
        if (out) {
            out = false;
            lost = motion::qmul(before, motion::qconj(q));
            if (tell) s.gyro_gap(t);
        }
        s.gyro(t, motion::qnorm(motion::qmul(lost, q)));
    }
    void fc(double t, double r, double p, double h) { if (!skip(t)) s.fc_attitude(t, r, p, h); }
    void fix(double t, const Vec3& ne, double sp, double c) { if (!skip(t)) s.gps_ned(t, ne, 2, 12, sp, c); }
    void height(double t, double a, double v) { if (!skip(t)) s.height(t, a, v); }
    void frame(double t) {
        if (skip(t)) return;
        s.frame(t, nullptr);
        for (const RaceEvent& e : s.events()) laps += e.kind == RaceEvent::kLap;
        if (t < to) return;
        const Pose p = s.pose(t), tr = fl.truth(t);
        if (!p.att || !p.pos || !p.north) return;
        if (back < 0) back = t - to;
        if (t < to + 1.0) return;
        worst_m = std::max(worst_m, norm(p.p - tr.p));
        for (const GateNed& g : s.gates()) {
            double u0, v0, u1, v1;
            const Vec3 ct = rotate(motion::qconj(tr.q), g.c - tr.p);
            if (!lens.project(ct, &u0, &v0) || !lens.inside(u0, v0) || norm(ct) < 5) continue;
            if (!lens.project(rotate(motion::qconj(p.q), g.c - tr.p), &u1, &v1)) { worst_px = 1e9; continue; }
            checked++;
            worst_px = std::max(worst_px, std::hypot(u1 - u0, v1 - v0));
        }
    }
};

static void video_out() {
    for (int k = 0; k < 6; k++) {
        ar_synth::Flight fl;
        SessionConfig sc;
        sc.pose = trackers();
        if (k >= 3) sc.pose.ekf = true;
        sc.pose.tilt_deg = fl.tilt;
        sc.pose.thrust_tau_s = 0;
        sc.lens = Lens::fisheye_hfov(1920, 1080, 150);
        Session s;
        s.configure(sc);
        const double at = 40 + 3.7 * (k % 3), len = k % 3 == 0 ? 0.3 : 1.2;
        GapDriver d{ s, fl, sc.lens, at, at + len };
        fl.run(d);
        std::printf("video out %.1f s (%s): back after %.2f s, then worst %.1f px, %.2f m, %d laps\n", len,
                    k >= 3 ? "filter" : "trackers", d.back, d.worst_px, d.worst_m, d.laps);
        CHECK(d.back >= 0 && d.back < 0.5 && d.checked > 1000);
        // (this flight without a hole: 20 px with the trackers; 66 with the filter, which has no
        // accelerometer here)
        CHECK(d.worst_px < (k >= 3 ? 90 : 30) && d.worst_m < 1.5);
        CHECK(d.laps == 3);   // the lap goes on over it
    }
}

// Drives a Session from the synthetic flight; checks each picture against the truth.
struct Driver {
    Session& s;
    const ar_synth::Flight& fl;
    Lens lens;
    double worst_px = 0, worst_t = 0, sum_px = 0, worst_m = 0, north_t = -1;
    int frames = 0, checked = 0, laps = 0, best_laps = 0;
    double last_lap = 0;
    std::vector<double> frame_times = {};
    void gates(const std::vector<GateNed>& g) {
        s.set_gates(g, 0);
    }
    void gyro(double t, const Quat& q) { s.gyro(t, q); }
    void fc(double t, double r, double p, double h) { s.fc_attitude(t, r, p, h); }
    void fix(double t, const Vec3& ne, double sp, double c) { s.gps_ned(t, ne, 2, 12, sp, c); }
    void height(double t, double a, double v) { s.height(t, a, v); }
    void frame(double t) {
        frames++;
        frame_times.push_back(t);
        s.frame(t, nullptr);
        for (const RaceEvent& e : s.events())
            if (e.kind == RaceEvent::kLap) { laps++; last_lap = e.lap_s; best_laps += e.best; }
        if (t < 2.0) return;   // aligning
        const Pose p = s.pose(t), tr = fl.truth(t);
        if (!p.att || !p.pos) { worst_px = 1e9; return; }
        if (!p.north) return;   // not yet anchored (north from the course: not moving yet)
        if (north_t < 0) north_t = t;
        if (t < north_t + 3.0) return;   // the first alignment settling (gates sliding into place)
        // Position: GPS's noise, its lag taken off, and carried between fixes.
        worst_m = std::max(worst_m, norm(p.p - tr.p));
        // Attitude: every gate centre in the picture, where it is drawn (from the true
        // position) vs where it is.
        for (const GateNed& g : s.gates()) {
            double u0, v0, u1, v1;
            const Vec3 ct = rotate(motion::qconj(tr.q), g.c - tr.p);
            if (!lens.project(ct, &u0, &v0) || !lens.inside(u0, v0) || norm(ct) < 5) continue;
            const Vec3 ce = rotate(motion::qconj(p.q), g.c - tr.p);
            if (!lens.project(ce, &u1, &v1)) { worst_px = 1e9; continue; }
            const double e = std::hypot(u1 - u0, v1 - v0);
            sum_px += e;
            checked++;
            if (e > worst_px) { worst_px = e; worst_t = t; }
        }
    }
};

static void flight(const char* name, ar_synth::Flight fl, PoseConfig pc, double max_px, FILE* rec = nullptr) {
    SessionConfig sc;
    sc.pose = trackers();
    pc.tilt_deg = fl.tilt;
    pc.thrust_tau_s = 0;   // the made-up flight sways without its path following: no lean to read north from
    sc.pose = pc;
    sc.lens = Lens::fisheye_hfov(1920, 1080, 150);
    Session s;
    s.configure(sc);
    if (rec) s.record(rec);
    Driver d{ s, fl, sc.lens };
    fl.run(d);
    const double lap = 2 * kPi * fl.radius / fl.speed;
    std::printf("%s: %d pictures, north from %.2f s, %d gate checks, attitude error mean %.1f px, worst %.1f px at %.2f s; "
                "position worst %.2f m; %d laps, last %.2f s (true %.2f)\n",
                name, d.frames, d.north_t, d.checked, d.checked ? d.sum_px / d.checked : 0, d.worst_px, d.worst_t,
                d.worst_m, d.laps, d.last_lap, lap);
    CHECK(d.checked > 1000);
    CHECK(d.worst_px < max_px);
    CHECK(d.worst_m < 1.0);
    CHECK(d.north_t >= 0 && d.north_t < fl.wait_s + 2.0);   // no compass: ten straight fixes flying
    CHECK(d.laps == (int)((fl.fly_s - (-fl.start_deg * kDeg) / fl.omega()) / lap));
    CHECK(near(d.last_lap, lap, 0.15));
}

// The air unit restarts mid-session: its clock starts again from zero. What came on the old
// clock goes, and the second flight is tracked as the first was (before, every sample on the
// new clock was older than the last on the old one and was dropped: no attitude, no GPS).
static void clock_restart() {
    ar_synth::Flight fl;
    fl.fly_s = 40;
    SessionConfig sc;
    sc.pose = trackers();
    PoseConfig pc = trackers();
    pc.tilt_deg = fl.tilt;
    pc.thrust_tau_s = 0;   // the made-up flight sways without its path following: no lean to read north from
    sc.pose = pc;
    sc.lens = Lens::fisheye_hfov(1920, 1080, 150);
    Session s;
    s.configure(sc);
    Driver first{ s, fl, sc.lens };
    fl.run(first);
    Driver second{ s, fl, sc.lens };
    fl.run(second);
    std::printf("clock restart: second run %d gate checks, worst %.1f px, position worst %.2f m, %d laps\n",
                second.checked, second.worst_px, second.worst_m, second.laps);
    CHECK(second.checked > 1000 && second.worst_px < 25 && second.worst_m < 1.0);
    CHECK(second.laps == first.laps);
    GateNed g;
    const char* why = "";
    CHECK(drop_gate(s.pose(second.frame_times.back()), 0, 6, 0, &g, &why));
}

// Landing after laps: the flight's race summed up for a while, gone at the next arming;
// the lap in the air dropped (the next flight starts at gate 1).
static void race_summary(bool again) {
    ar_synth::Flight fl;
    SessionConfig sc;
    sc.pose = trackers();
    PoseConfig pc = trackers();
    pc.tilt_deg = fl.tilt;
    pc.thrust_tau_s = 0;   // the made-up flight sways without its path following: no lean to read north from
    sc.pose = pc;
    sc.lens = Lens::fisheye_hfov(1920, 1080, 150);
    Session s;
    s.configure(sc);
    s.set_armed(0, false);
    s.set_armed(0.01, true);
    Driver d{ s, fl, sc.lens };
    fl.run(d);
    const double end = d.frame_times.back();
    Scene sc2;
    s.frame(end, &sc2);
    CHECK((int)sc2.race.laps.size() == d.laps && d.laps >= 2 && !sc2.race.summary.show);
    s.set_armed(end + 0.1, false);
    sc2.clear();
    s.frame(end + 2, &sc2);
    const RaceText::Summary& m = sc2.race.summary;
    const double lap = 2 * kPi * fl.radius / fl.speed;
    std::printf("race summary: %d laps, best %.2f, average %.2f, last %.2f, total %.2f (true lap %.2f)\n",
                (int)m.laps.size(), m.best, m.avg, m.last, m.total, lap);
    CHECK(m.show && near(m.since, 1.9, 1e-6) && (int)m.laps.size() == d.laps);
    CHECK(near(m.best, lap, 0.2) && near(m.avg, lap, 0.2) && m.best <= m.avg && near(m.total, m.avg * m.laps.size(), 1e-9));
    CHECK(m.new_best && m.before == 0);   // (no course from the library: none kept)
    CHECK(!s.race().in_lap() && s.race().next_gate() == 0);
    if (again) {   // Armed again: gone at once, and this flight's laps start from none.
        s.set_armed(end + 3, true);
        sc2.clear();
        s.frame(end + 3.1, &sc2);
        CHECK(!sc2.race.summary.show && sc2.race.laps.empty());
        return;
    }
    sc2.clear();
    s.frame(end + 1 + Session::kSummaryS, &sc2);
    CHECK(!sc2.race.summary.show);
}

// A recording plays back to the same poses and laps.
static void recording() {
    ar_synth::Flight fl;
    fl.fly_s = 30;
    PoseConfig pc = trackers();
    char path[] = "/tmp/ar_test_rec_XXXXXX";
    const int fd = mkstemp(path);
    FILE* f = fdopen(fd, "w");
    flight("recorded", fl, pc, 25, f);
    std::fclose(f);

    SessionConfig sc;
    sc.pose = trackers();
    pc.tilt_deg = fl.tilt;
    pc.thrust_tau_s = 0;   // the made-up flight sways without its path following: no lean to read north from
    sc.pose = pc;
    Session a, b;
    a.configure(sc);
    b.configure(sc);
    Driver da{ a, fl, sc.lens };
    fl.run(da);
    f = std::fopen(path, "r");
    char line[256];
    int n = 0, frames = 0, bad = 0;
    double ft = -1;
    while (std::fgets(line, sizeof(line), f)) {
        if (line[0] == '#') continue;
        n++;
        ft = -1;
        if (!b.play(line, &ft)) { bad++; continue; }
        if (ft >= 0) {
            b.frame(ft, nullptr);
            frames++;
        }
    }
    std::fclose(f);
    unlink(path);
    CHECK(bad == 0 && n > 5000 && frames == da.frames);
    const double t = da.frame_times.back();
    const Pose pa = a.pose(t), pb = b.pose(t);
    // Printed to 4 decimals: the same within a hair.
    CHECK(pb.att && pb.pos && norm(pa.p - pb.p) < 0.05);
    CHECK(near(std::fabs(pa.q.w * pb.q.w + pa.q.x * pb.q.x + pa.q.y * pb.q.y + pa.q.z * pb.q.z), 1, 1e-6));
    CHECK(a.race().laps() == b.race().laps() && b.gates().size() == 5);
}

// A fresh folder for a library of courses.
static std::string temp_dir() {
    char d[] = "/tmp/ar_test_lib_XXXXXX";
    return mkdtemp(d) ? std::string(d) : std::string();
}

static void remove_dir(const std::string& d) {
    std::string cmd = "rm -rf '" + d + "'";
    CHECK(std::system(cmd.c_str()) == 0);
}

static void session_commands() {
    const std::string dir = temp_dir();
    Session s;
    SessionConfig sc;
    sc.pose = trackers();
    sc.library_dir = dir;
    s.configure(sc);
    std::string reply;
    // Not recording, a drop starts a recording - if it can drop: no GPS, nothing changes.
    CHECK(!s.command(0, "drop", &reply) && reply == "not dropped: no GPS" && !s.recording());
    CHECK(s.command(0, "record", &reply) && s.recording());
    CHECK(!s.command(0, "drop", &reply) && reply == "not dropped: no GPS");
    // Hovering still, facing east, 10 m up, from t0 to t1.
    auto hover = [&](Session& ss, double t0, double t1, double lat) {
        for (double t = t0; t < t1; t += 0.05) {
            ss.gyro(t, Quat());
            ss.fc_attitude(t, 0, 0, 90);
            ss.gps(t, lat, -73.6, 2, 9, 0, 0);
            ss.height(t, 10, 0);
        }
    };
    // Not a fix to set the origin by: too few satellites.
    s.gps(0.1, 45.5, -73.6, 2, 4, 0, 0);
    CHECK(!s.has_origin());
    hover(s, 0.2, 2.2, 45.5);
    CHECK(s.has_origin());
    CHECK(s.command(2.15, "drop 15", &reply) && reply == "gate 1" && s.recording());
    CHECK(s.command(2.15, "finish", &reply) && reply == "COURSE 1: 1 gate" && !s.recording());
    CHECK(s.course_id() == "course-1" && s.course_name() == "COURSE 1");
    CHECK(s.gates().size() == 1 && near(s.gates()[0].c.y, 15, 0.1) && near(s.gates()[0].heading, 90, 0.5));
    std::vector<Gate> saved;
    CHECK(s.library().load("course-1", &saved) && saved.size() == 1 && near(saved[0].lat, 45.5, 1e-6) && saved[0].lon > -73.6);
    // A new session, the same place: selected, the course is placed once the origin is known.
    Session s2;
    s2.configure(sc);
    CHECK(s2.gates().empty() && s2.course_id().empty());
    CHECK(s2.command(0, "select course-1", &reply) && reply == "COURSE 1: 1 gate" && s2.gates().empty());
    s2.gps(0, 45.5001, -73.6, 2, 9, 0, 0);
    CHECK(s2.gates().size() == 1 && near(s2.gates()[0].c.x, -11.1, 0.1) && near(s2.gates()[0].c.y, 15, 0.1));
    CHECK(!s2.command(0, "select course-9", &reply) && reply == "no course course-9");
    CHECK(s.command(2.15, "ghost off", &reply) && reply == "ghost off");
    CHECK(s.command(2.15, "race", &reply));
    CHECK(!s.command(2.15, "jump", &reply));
    CHECK(s.command(2.15, "none", &reply) && s.gates().empty() && s.course_id().empty());
    // A scene with no gates: nothing (the race text only comes with gates).
    Scene sc2;
    s.frame(2.15, &sc2);
    CHECK(sc2.mesh.vertices() == 0 && sc2.plates.empty() && !sc2.race.show);
    CHECK(s.command(2.15, "record", &reply) && s.command(2.15, "drop 20", &reply) && s.command(2.15, "finish", &reply));
    CHECK(reply == "COURSE 2: 1 gate");
    hover(s, 2.2, 3.2, 45.5);
    sc2.clear();
    s.frame(3.15, &sc2);
    CHECK(sc2.mesh.vertices() > 1000 && sc2.race.show && !sc2.race.in_lap && sc2.race.gate == 1 && near(sc2.race.dist_m, 20, 0.5));
    CHECK(sc2.race.course == "COURSE 2" && sc2.race.lap == 0 && !sc2.race.has_delta);
    CHECK(sc2.plates.size() == 1 && sc2.plates[0].number == 1 && near(sc2.plates[0].x, sc.lens.w / 2.0, 2));
    // Recording, then cancelled: back to the course raced before.
    CHECK(s.command(3.15, "record", &reply) && s.gates().empty() && s.course_id().empty());
    CHECK(s.command(3.15, "drop", &reply) && s.command(3.15, "cancel", &reply) && reply == "recording cancelled");
    CHECK(!s.recording() && s.course_id() == "course-2" && s.gates().size() == 1);
    // A drop while racing it: refused, the race goes on. Recording is asked for.
    CHECK(!s.command(3.15, "drop", &reply) && !s.recording() && s.course_id() == "course-2" && s.gates().size() == 1);
    CHECK(!s.command(3.15, "drop 15", &reply) && !s.recording() && s.course_id() == "course-2");
    CHECK(s.command(3.15, "record", &reply) && s.command(3.15, "drop", &reply) && reply == "gate 1" && s.recording());
    CHECK(s.course_id().empty() && s.gates().size() == 1 && near(s.gates()[0].c.y, 0, 0.1));
    CHECK(s.command(3.15, "cancel", &reply) && s.course_id() == "course-2");
    CHECK(s.library().list().size() == 2);
    // Deleted: gone from the library, and put away if it was raced.
    CHECK(s.command(3.15, "delete course-2", &reply) && reply == "COURSE 2 deleted" && s.course_id().empty() && s.gates().empty());
    CHECK(s.library().list().size() == 1 && !s.command(3.15, "delete course-2", &reply));
    // With the gyro gone, the flight controller alone still draws.
    for (double t = 3.2; t < 4.2; t += 0.2) s.fc_attitude(t, 0, 0, 90);
    CHECK(s.pose(4.0).att && s.pose(4.0).north);
    remove_dir(dir);
}

// The library: courses by where they are, named in turn; the old single file brought in.
static void library() {
    const std::string dir = temp_dir();
    Library lib(dir);
    CHECK(lib.list().empty());
    // An old single course file, brought in as COURSE 1, once.
    const std::string old = dir + "/../ar_test_old_course.txt";
    std::vector<Gate> here(3);
    here[0] = { 45.5000, -73.6000, 5, 0, 5 };
    here[1] = { 45.5003, -73.6000, 5, 90, 5 };
    here[2] = { 45.5003, -73.5996, 5, 180, 5 };
    CHECK(save_course(old, here));
    CHECK(lib.import(old, 100) && !lib.import(old, 100));
    std::vector<Gate> far(1, Gate{ 46.0, -73.6, 5, 0, 5 });
    CHECK(lib.add(far, 200) == "course-2");
    const std::vector<CourseInfo> all = lib.list();
    CHECK(all.size() == 2 && all[0].name == "COURSE 1" && all[1].name == "COURSE 2" && all[0].recorded == 100);
    CHECK(all[0].gates == 3 && near(all[0].lat, 45.5002, 1e-4));
    // Round the gates and back: 33.4 m north, 31.2 m east, 45.7 m back.
    CHECK(near(all[0].length_m, 33.36 + 31.19 + 45.66, 0.5));
    // Near (45.5, -73.6): the first, its middle 24.5 m away; the second is 55 km off.
    std::vector<CourseInfo> near_here = lib.nearby(45.5, -73.6, 2000);
    CHECK(near_here.size() == 1 && near_here[0].id == "course-1" && near(near_here[0].dist_m, 24.5, 1));
    CHECK(lib.nearby(45.8, -73.6, 100000).size() == 2 && lib.nearby(45.8, -73.6, 100000)[0].id == "course-2");
    CHECK(near(distance_m(45.5, -73.6, 46.0, -73.6), 55597, 5));
    CHECK(lib.remove("course-1") && lib.list().size() == 1 && lib.add(here, 300) == "course-3");
    CHECK(!lib.load("../x", &here) && !lib.remove("a/b"));
    // What the Companion sends, at the limits of what it may: kept, and read back as it was sent, every gate.
    {
        std::string made;
        const std::string text = "# name EDGES\n10 20 -500 0 1\n10.001 20 69.9 359.5 100\n10 20.001 117 720 6 199.5\n10.001 20.001 2.5 -90 6\n";
        CHECK(lib.put("", text, 400, &made).empty() && !made.empty());
        std::vector<Gate> got;
        CHECK(lib.load(made, &got) && got.size() == 4);
        if (got.size() == 4) {
            CHECK(got[0].lat == 10 && got[0].lon == 20 && got[0].height == -500 && got[0].heading == 0 && got[0].size == 1 && got[0].over == 0);
            CHECK(near(got[1].lat, 10.001, 1e-8) && got[1].height == 69.9 && got[1].heading == 359.5 && got[1].size == 100);
            CHECK(near(got[2].lon, 20.001, 1e-8) && got[2].height == 117 && got[2].heading == 0 && got[2].size == 6 && got[2].over == 199.5);
            CHECK(got[3].height == 2.5 && got[3].heading == 270 && got[3].size == 6);
        }
    }
    std::remove(old.c_str());
    remove_dir(dir);
}

// Recording a course by flying it: a gate at each press, then finished - the gates turned to
// face along the course, saved, raced.
static void course_recording() {
    // Headings along the loop: a 40 m square flown A B C D (north, east), each gate facing
    // from the one before it to the one after.
    std::vector<GateNed> sq(4);
    const Vec3 corner[4] = { { 0, 0, -5 }, { 0, 40, -5 }, { 40, 40, -5 }, { 40, 0, -5 } };
    for (int i = 0; i < 4; i++) { sq[i].c = corner[i]; sq[i].heading = 90; }
    smooth_headings(&sq);
    CHECK(near(sq[0].heading, 135, 1e-6) && near(sq[1].heading, 45, 1e-6));
    CHECK(near(sq[2].heading, 315, 1e-6) && near(sq[3].heading, 225, 1e-6));
    std::vector<GateNed> two(sq.begin(), sq.begin() + 2);
    smooth_headings(&two);
    CHECK(near(two[0].heading, 90, 1e-6) && near(two[1].heading, 90, 1e-6));   // first to second
    std::vector<GateNed> one(1, sq[0]);
    one[0].heading = 12;
    smooth_headings(&one);
    CHECK(one[0].heading == 12);

    const std::string dir = temp_dir();
    SessionConfig sc;
    sc.pose = trackers();
    sc.library_dir = dir;
    Session s;
    s.configure(sc);
    std::string reply;
    // Hovering at (north, east) metres from the origin, 5 m up, facing east, t0 to t1.
    const double lat0 = 45.5, lon0 = -73.6;
    auto hover = [&](double t0, double t1, double n, double e) {
        for (double t = t0; t < t1; t += 0.05) {
            s.gyro(t, Quat());
            s.fc_attitude(t, 0, 0, 90);
            s.gps(t, lat0 + n / 111194.93, lon0 + e / (111194.93 * std::cos(lat0 * kDeg)), 2, 10, 0, 0);
            s.height(t, 5, 0);
            s.frame(t, nullptr);
        }
    };
    hover(0, 2, 0, 0);
    CHECK(!s.command(2, "finish", &reply) && reply == "not recording");
    CHECK(s.command(2, "record", &reply) && reply == "recording: drop the gates");
    CHECK(s.command(2, "drop", &reply) && reply == "gate 1" && s.recording());
    Scene sc2;
    s.frame(2, &sc2);
    CHECK(sc2.race.recording && sc2.race.gates == 1 && sc2.race.flash == "gate 1");
    hover(2, 4, 0, 40);
    CHECK(s.command(4, "drop", &reply) && reply == "gate 2");
    hover(4, 6, 40, 40);
    CHECK(s.command(6, "drop", &reply) && reply == "gate 3");
    CHECK(s.command(6, "drop", &reply) && s.command(6, "undo", &reply) && reply == "gate 4 removed" && s.recording());
    hover(6, 8, 40, 0);
    CHECK(s.command(8, "drop", &reply) && reply == "gate 4");
    std::vector<Gate> saved;
    CHECK(s.library().list().empty());   // nothing kept until it is finished
    CHECK(s.command(8, "finish", &reply) && reply == "COURSE 1: 4 gates" && !s.recording());
    CHECK(s.gates().size() == 4 && near(s.gates()[0].heading, 135, 1) && near(s.gates()[2].heading, 315, 1));
    CHECK(near(s.gates()[1].c.y, 40, 0.5) && near(s.gates()[2].c.x, 40, 0.5) && near(s.gates()[0].c.z, -5, 0.3));
    CHECK(s.library().load("course-1", &saved) && saved.size() == 4 && near(saved[1].heading, 45, 1));
    // The course to select at the next start, whatever finished it: said once.
    {
        std::string id = "?";
        CHECK(s.take_course_change(&id) && id == "course-1" && !s.take_course_change(&id));
        CHECK(s.command(8, "record", &reply) && !s.take_course_change(&id));   // recording: not yet
        CHECK(s.command(8, "cancel", &reply) && !s.take_course_change(&id));   // back at the same
    }
    // Its best lap, kept in its file: none yet, then set, read back, and the gates as they were.
    {
        CourseInfo ci;
        CHECK(s.library().find("course-1", &ci) && ci.best_s == 0 && ci.name == "COURSE 1");
        Library lib(dir);
        CHECK(lib.set_best("course-1", 13.69) && lib.find("course-1", &ci) && near(ci.best_s, 13.69, 1e-6) && ci.name == "COURSE 1");
        std::vector<Gate> again;
        CHECK(lib.load("course-1", &again) && again.size() == 4 && near(again[1].heading, 45, 1) && near(again[0].lat, saved[0].lat, 1e-8));
        CHECK(!lib.set_best("course-9", 10) && !lib.set_best("course-1", 0) && !lib.set_best("course-1", 0.09));
        // One kept before laps had a least time: not read.
        CHECK(save_course(dir + "/course-1.txt", again, "# name COURSE 1\n# recorded 5\n# best 0.090\n"));
        CHECK(lib.find("course-1", &ci) && ci.best_s == 0 && ci.recorded == 5);
    }
    sc2.clear();
    s.frame(8.2, &sc2);
    CHECK(!sc2.race.recording && sc2.race.show && sc2.race.gate == 1);
    // A second course: the first stays as it is; selecting while recording is refused.
    CHECK(s.command(8, "record", &reply) && s.command(8, "drop", &reply) && reply == "gate 1" && s.gates().size() == 1);
    CHECK(!s.command(8, "select course-1", &reply) && reply == "recording: finish or cancel first");
    CHECK(s.command(8, "finish", &reply) && reply == "COURSE 2: 1 gate");
    CHECK(s.library().load("course-1", &saved) && saved.size() == 4 && s.library().list().size() == 2);
    CHECK(s.command(8, "select course-1", &reply) && s.gates().size() == 4 && near(s.gates()[2].c.x, 40, 0.5));
    // Nothing recorded: nothing kept, the course before back.
    CHECK(s.command(8, "record", &reply) && !s.command(8, "finish", &reply) && reply == "nothing recorded");
    CHECK(s.course_id() == "course-1" && s.library().list().size() == 2);
    remove_dir(dir);
}

// The lap being flown, and how it goes against the best: at each gate and at the line.
static void lap_delta() {
    std::vector<GateNed> g(3);
    for (int i = 0; i < 3; i++) { g[i].c = { 20.0 * i, 0, -10 }; g[i].heading = 0; g[i].size = 4; }
    Race r;
    r.set_gates(g);
    std::vector<RaceEvent> ev;
    double t = 0;
    auto fly = [&](Vec3 a, Vec3 b, double secs) {
        for (int i = 1; i <= (int)(secs * 20); i++) { t += 0.05; r.step(t, lerp(a, b, i / (secs * 20)), &ev); }
    };
    const Vec3 start{ -10, 0, -10 }, end{ 50, 0, -10 }, back{ 50, 30, -10 }, home{ -10, 30, -10 };
    // Lap 1: north at 10 m/s (6 s), round and back in 12 s.
    r.step(t, start, &ev);
    fly(start, end, 6);
    CHECK(r.lap_number() == 1);
    double d = 0;
    CHECK(!r.delta(&d));                      // no best yet
    fly(end, back, 3); fly(back, home, 6); fly(home, start, 3);
    // Lap 2: north at 20 m/s - gate 2 (20 m in) 1 s sooner, gate 3 2 s sooner.
    const Vec3 mid{ 10, 0, -10 }, after2{ 30, 0, -10 };
    fly(start, mid, 1.0);                     // through gate 1: lap 1 ends (17.5 s), lap 2 begins
    CHECK(r.lap_number() == 2 && r.has_best() && near(r.best(), 17.5, 0.06));
    CHECK(!r.delta(&d));                      // at the line: no best before the first lap
    fly(mid, after2, 1.0);                    // through gate 2: 1 s in, the best took 2 s
    CHECK(r.delta(&d) && near(d, -1.0, 0.06));
    fly(after2, end, 1.0);                    // through gate 3: 2 s in, the best took 4 s
    CHECK(r.delta(&d) && near(d, -2.0, 0.06));
    fly(end, back, 3); fly(back, home, 6); fly(home, start, 3);
    fly(start, mid, 1.0);                     // the line: 15 s against 17.5
    CHECK(r.lap_number() == 3 && r.delta(&d) && near(d, -2.5, 0.06) && near(r.best(), 15.0, 0.06));
    r.restart();
    CHECK(!r.delta(&d) && r.lap_number() == 0);
}

// Sitting still: the gate must stay put whatever the GPS, the barometer and a compass-less
// heading do; then flying, the position follows again at once.
static void stillness() {
    PoseFilter pf;
    PoseConfig pc = trackers();
    pc.tilt_deg = 0;
    pf.configure(pc);
    pf.set_armed(false);
    ar_synth::rnd_seed(7);
    auto noise = [](double a) { return a * (2.0 * ar_synth::rnd() / ar_synth::kRndMax - 1.0); };
    double wander_x = 0, wander_y = 0;
    double max_dev = 0, max_turn = 0;
    Vec3 first;
    bool have_first = false;
    // Picked up and turned 20 degrees at 30 s, put back at 31 s (the gyro alone says so).
    auto handled = [](double t) { return t >= 30 && t < 31; };
    Vec3 before{}, after{};
    for (int k = 0; k <= 6000; k++) {   // 60 s at 100 Hz
        const double t = k * 0.01;
        pf.gyro(t, handled(t) ? from_euler(0, 0, 20 * std::sin(kPi * (t - 30))) : Quat());
        if (k == 2990) before = pf.at(t).p;
        if (k == 3300) after = pf.at(t).p;
        if (k % 20 == 0 && !(t > 29.9 && t < 31.1)) pf.fc_attitude(   // its own turn not given
            t + 0.06, noise(0.3), noise(0.3), 90 + 0.2 * t);   // heading drifting
        if (k % 10 == 3) {
            wander_x = wander_x * 0.99 + noise(0.1);              // GPS wander (about 0.6 m round
            wander_y = wander_y * 0.99 + noise(0.1);              // its spot) and noise
            // Its speed at rest: mostly under 0.3 m/s, now and then 0.9 (as a receiver on the bench).
            const double sp = k % 170 == 3 || k % 170 == 13 ? 0.9 : std::fabs(noise(0.3));
            pf.fix(t + 0.15, { wander_x + noise(1.5), wander_y + noise(1.5), 0 }, sp, noise(180) + 180);
        }
        if (k % 10 == 6) pf.height(t + 0.06, -7.0 + noise(0.4), noise(0.2));   // drifted, disarmed
        if (t >= 5 && k % 10 == 0 && !(t >= 29.9 && t < 33)) {
            const Pose p = pf.at(t);
            CHECK(p.pos && p.att && p.still);
            if (!have_first) { first = p.p; have_first = true; }
            max_dev = std::max(max_dev, norm(p.p - first));
            CHECK(std::fabs(p.p.z) < 0.05);   // disarmed, on the ground (glided there)
            const Vec3 f = p.forward();
            // (until handled: moving, it takes the flight controller's heading, drifted 6 degrees by then)
            if (t < 29.9) max_turn = std::max(max_turn, std::fabs(angle_diff(std::atan2(f.y, f.x) / kDeg, 90)));
        }
    }
    std::printf("still: held within %.2f m over 55 s, camera turned at most %.2f deg (FC heading drifted 6); "
                "handled and put back: %.2f m from before\n", max_dev, max_turn, norm(after - before));
    CHECK(max_dev < 0.6 && max_turn < 1.0);
    CHECK(norm(after - before) < 0.01);
    // Armed (Betaflight zeroes the height there), then flying east at 10 m/s from t = 60.
    pf.set_armed(true);
    const Vec3 hold = pf.at(60).p;
    double worst = 0;
    for (int k = 6001; k <= 6400; k++) {
        const double t = k * 0.01, ft = std::max(0.0, t - 60.5);
        pf.gyro(t, Quat());
        if (k % 20 == 0) pf.fc_attitude(t + 0.06, 0, 0, 90);
        if (k % 10 == 3) pf.fix(t + 0.15, { hold.x + noise(1.0), hold.y + 10 * ft + noise(1.0), 0 }, t > 60.5 ? 10 : 0, 90);
        if (k % 10 == 6) pf.height(t + 0.06, 3 + noise(0.2), 0);
        if (t >= 61.5) {
            const Pose p = pf.at(t);
            CHECK(!p.still);
            worst = std::max(worst, std::hypot(p.p.x - hold.x, p.p.y - (hold.y + 10 * ft)));
            CHECK(std::fabs(-p.p.z - 3) < 0.5);
        }
    }
    std::printf("moving: within %.2f m of the truth, 1 s after it set off\n", worst);
    CHECK(worst < 1.5);

    // Carried 40 m without a turn: the hold lets go at the first fix that far.
    PoseFilter pf2;
    pf2.configure(pc);
    for (int k = 0; k <= 500; k++) {
        const double t = k * 0.01;
        pf2.gyro(t, Quat());
        if (k % 20 == 0) pf2.fc_attitude(t, 0, 0, 90);
        if (k % 10 == 3) pf2.fix(t + 0.15, { t < 3 ? 0.0 : 40.0, 0, 0 }, 0, 0);
        if (k % 10 == 6) pf2.height(t, 2, 0);
    }
    CHECK(near(pf2.at(5).p.x, 40, 0.5));
}

// The fixes as the 12-06 flights gave them: taken every 0.1 s, each asked for 0.15 s later
// or - just missed - 0.25 s later, after a repeat of the one before, the next one then
// skipped. Flying a 1 g turn at 10 m/s, the place drawn stays on the true one, and moves
// smoothly picture to picture.
static void fix_times() {
    PoseFilter pf;
    PoseConfig pc = trackers();
    pc.tilt_deg = 0;
    pf.configure(pc);
    const double R = 10.0, w = 1.0;   // 10 m/s round a 10 m circle
    auto truth = [&](double t) { return Vec3{ R * std::cos(w * t), R * std::sin(w * t), 0 }; };
    auto fix_of = [&](int n, double stamp) {   // the fix taken at n * 0.1, stamped at `stamp`
        const double tf = n * 0.1;
        double c = std::fmod((w * tf + kPi / 2) / kDeg, 360.0);
        pf.fix(stamp, truth(tf), R * w, c < 0 ? c + 360 : c);
    };
    double worst = 0, jerk = 0;
    Vec3 p1{}, p2{};
    for (int k = 0; k <= 3000; k++) {   // 30 s at 100 Hz
        const double t = k * 0.01;
        pf.gyro(t, axis_angle(0, 1, 0, -w * t));
        if (k % 20 == 0) pf.fc_attitude(t + 0.03, 0, 0, std::fmod((w * t) / kDeg + 90, 360.0));
        if (k % 10 == 5) {
            // Asked every 0.1 s, 0.15 s after a fix is taken; in every 0.7 s one answer is
            // the fix before again, and the next is the one after the one missed, on time.
            const int n = k / 10 - 1, ph = (k / 10) % 7;
            if (ph == 3) fix_of(n - 1, t);        // a repeat
            else fix_of(n, t);                    // (after it: a step of two)
        }
        if (k % 17 == 0) pf.height(t + 0.03, 5, 0);
        if (t < 3) continue;
        const Pose p = pf.at(t);
        CHECK(p.pos);
        worst = std::max(worst, norm(Vec3{ p.p.x, p.p.y, 0 } - truth(t)));
        if (t > 3.05) jerk = std::max(jerk, norm((p.p - p1) - (p1 - p2)) / 1e-4);
        p2 = p1;
        p1 = p.p;
    }
    std::printf("fix times: within %.2f m of the truth in a 1 g turn at 10 m/s, drawn acceleration at most %.0f m/s2\n", worst, jerk);
    CHECK(worst < 0.25 && jerk < 40);
}

// A flight controller whose heading is 180 degrees off at take-off (the 19:06 flight on
// 12-06) and has a compass: the course flown turns north round within a few seconds of
// flying straight, and the flight controller's heading does not turn it back.
static void wrong_heading() {
    PoseFilter pf;
    PoseConfig pc = trackers();
    pc.tilt_deg = 0;
    pf.configure(pc);
    pf.set_compass(true);
    double err_at_3 = 0, err_end = 0;
    for (int k = 0; k <= 1000; k++) {   // flying north at 10 m/s, the FC says south
        const double t = k * 0.01;
        pf.gyro(t, Quat());
        if (k % 20 == 0) pf.fc_attitude(t + 0.03, 0, 0, 180);
        if (k % 10 == 5) pf.fix(t + 0.15, { 10 * t, 0, 0 }, 10, 0);
        if (k % 17 == 0) pf.height(t + 0.03, 5, 0);
        const Pose p = pf.at(t);
        if (!p.att) continue;
        const Vec3 f = p.forward();
        const double e = std::fabs(angle_diff(std::atan2(f.y, f.x) / kDeg, 0));
        if (k == 300) err_at_3 = e;
        if (k == 1000) err_end = e;
    }
    std::printf("wrong heading: %.1f degrees off after 3 s of flight, %.1f after 10\n", err_at_3, err_end);
    CHECK(err_at_3 < 5 && err_end < 5);
}

// A slalom north at 10 m/s, the flight controller's heading 15 degrees off all along (as
// one pulled to the course in turns is): the lean against the velocity's change turns north
// right, and the flight controller's heading does not turn it back.
static void thrust_heading() {
    PoseFilter pf;
    PoseConfig pc = trackers();
    pc.tilt_deg = 0;
    pf.configure(pc);
    pf.set_compass(true);
    const double A = 4.0, w = 2 * kPi * 0.7;   // m/s2 sideways, 0.7 Hz
    double err = 0;
    for (int k = 0; k <= 6000; k++) {   // 60 s at 100 Hz
        const double t = k * 0.01;
        const double roll = std::atan2(A * std::sin(w * t), 9.81) / kDeg;   // leaning east: right side down
        pf.gyro(t, motion::qmul(from_euler(roll, 0, 0), camera_mount(0)));
        if (k % 20 == 0) pf.fc_attitude(t + 0.03, roll, 0, 15);
        if (k % 10 == 5) {
            const double tf = t - 0.15;   // taken 0.15 s before it is stamped
            const double ve = -A / w * std::cos(w * tf), e = -A / (w * w) * std::sin(w * tf);
            double c = std::atan2(ve, 10.0) / kDeg;
            pf.fix(t, { 10 * tf, e, 0 }, std::hypot(10.0, ve), c < 0 ? c + 360 : c);
        }
        if (k % 17 == 0) pf.height(t + 0.03, 5, 0);
        if (k == 6000) {
            const Vec3 f = rotate(motion::qmul(pf.at(t).q, motion::qconj(camera_mount(0))), { 1, 0, 0 });
            err = angle_diff(std::atan2(f.y, f.x) / kDeg, 0);
        }
    }
    std::printf("thrust heading: %.1f degrees off after a minute of slalom (the flight controller's: 15)\n", err);
    CHECK(std::fabs(err) < 4);
}

// The Kalman filter on a flight that obeys the model it is built on: thrust along the body's
// up, gravity, drag against a wind - a left-hand circuit, banking and pitching, the thrust
// varying; the flight controller's heading 12 degrees off all along. With the model alone,
// and with the accelerometer (its readings offset): where it is drawn against where it is,
// and north.
static void kalman(bool accel) {
    PoseFilter pf;
    PoseConfig pc = trackers();
    pc.tilt_deg = 0;
    pc.ekf = true;
    pc.ekf_accel = accel;
    pf.configure(pc);
    pf.set_compass(true);
    pf.set_armed(true);
    const double g = 9.80665, k = 0.40, dt = 0.005;
    const Vec3 wind{ 2.0, -1.5, 0 };
    const Quat c0 = motion::qnorm(Quat{ 0.7, 0.2, -0.4, 0.5 });   // the gyro's arbitrary start
    const double bias[3] = { 0.25, -0.15, 0.2 };                  // the accelerometer's offset, camera axes
    Vec3 p{ 0, 0, -5 }, v{}, u{};
    struct Fix { double t; Vec3 p, v; };
    std::vector<Fix> sent;
    double worst = 0, sum2 = 0, north = 0;
    int n = 0;
    for (int i = 0; i <= 14000; i++) {   // 70 s
        const double t = i * dt, ft = t - 4;   // at rest 4 s, then flying
        const bool fly = ft > 0;
        const double ramp = fly ? std::min(1.0, ft / 2) : 0;
        const double hd = fly ? -23.0 * ft : 0;
        const double roll = ramp * (-24 + 9 * std::sin(0.9 * ft)), pitch = ramp * (-16 + 7 * std::sin(0.5 * ft));
        const Quat wb = from_euler(roll, pitch, hd), wc = motion::qmul(wb, camera_mount(0));
        const Vec3 up = rotate(wb, { 0, 0, -1 });
        const double f = fly ? g / -up.z + 2.5 * ramp * std::sin(0.7 * ft) : g;
        const Vec3 a = fly ? up * f + Vec3{ 0, 0, g } - (v - wind) * k : Vec3{};
        const Vec3 sf = fly ? a - Vec3{ 0, 0, g } : Vec3{ 0, 0, -g };   // what an accelerometer feels, world
        const Quat qg = motion::qmul(motion::qconj(c0), wc);
        if (i % 3 == 0) {
            pf.gyro(t, qg);
            pf.accel(t, u);
        }
        if (i % 40 == 0)
            pf.fc_attitude(t + 0.03, roll, pitch, std::fmod(hd + 12 + 36000, 360.0));
        if (i % 20 == 7) {   // a fix every 0.1 s, stamped 0.15 s later
            double c = std::atan2(v.y, v.x) / kDeg;
            pf.fix(t + 0.15, { p.x, p.y, 0 }, std::hypot(v.x, v.y), c < 0 ? c + 360 : c);
        }
        if (i % 33 == 3) pf.height(t + 0.03, -p.z, -v.z);
        if (i % 3 == 0 && ft > 30) {
            const Pose q = pf.at(t);
            CHECK(q.pos && q.att);
            const double e = norm(q.p - p);
            worst = std::max(worst, e);
            sum2 += e * e;
            n++;
            const Vec3 fw = rotate(motion::qmul(q.q, motion::qconj(camera_mount(0))), { 1, 0, 0 });
            north = std::max(north, std::fabs(angle_diff(std::atan2(fw.y, fw.x) / kDeg, hd)));
        }
        // on to the next step: the accelerometer summed in the gyro's start frame, with its offset
        const Vec3 b = rotate(qg, { bias[0], bias[1], bias[2] });
        u = u + (rotate(motion::qconj(c0), sf) + b) * dt;
        p = p + v * dt + a * (0.5 * dt * dt);
        v = v + a * dt;
    }
    std::printf("kalman (%s): drawn within %.2f m of the truth (rms %.2f) and north within %.1f degrees, 30 to 70 s; "
                "the flight controller's heading 12 off\n", accel ? "accelerometer" : "model", worst, std::sqrt(sum2 / n), north);
    CHECK(worst < 0.5 && north < 4.0);
}

// The eye's two halves. A textured picture moved by a known amount is followed to a tenth
// of a pixel; and points of a still world seen from a camera that turned and moved give
// back the way it moved, with the turn the gyro gave a degree wrong.
static void picture_flow() {
    const int w = 240, h = 136;
    ar_synth::rnd_seed(3);
    // smooth random texture: blurred noise
    std::vector<float> tex((size_t)(w + 40) * (h + 40));
    for (float& v : tex) v = (float)(ar_synth::rnd() % 256);
    for (int pass = 0; pass < 3; pass++) {
        std::vector<float> t2 = tex;
        for (int y = 1; y < h + 39; y++)
            for (int x = 1; x < w + 39; x++) {
                float s = 0;
                for (int j = -1; j <= 1; j++)
                    for (int i = -1; i <= 1; i++) s += tex[(size_t)(y + j) * (w + 40) + x + i];
                t2[(size_t)y * (w + 40) + x] = s / 9;
            }
        tex.swap(t2);
    }
    auto shot = [&](float ox, float oy, std::vector<uint8_t>* out) {
        out->resize((size_t)w * h);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                const float fx = x + 20 + ox, fy = y + 20 + oy;
                const int x0 = (int)fx, y0 = (int)fy;
                const float ax = fx - x0, ay = fy - y0;
                const float* p = &tex[(size_t)y0 * (w + 40) + x0];
                const float v = (p[0] * (1 - ax) + p[1] * ax) * (1 - ay) + (p[w + 40] * (1 - ax) + p[w + 41] * ax) * ay;
                (*out)[(size_t)y * w + x] = (uint8_t)std::lround(std::min(255.0f, std::max(0.0f, (v - 96) * 4)));
            }
    };
    std::vector<uint8_t> a, b;
    shot(0, 0, &a);
    shot(-3.4f, 2.2f, &b);   // the scene moves right 3.4 and up 2.2 in the picture
    FlowTracker tr;
    FlowConfig fc;
    fc.levels = 3;
    tr.configure(fc);
    std::vector<TrackedPoint> pairs;
    tr.step(a.data(), nullptr, w, h, &pairs);
    CHECK(tr.step(b.data(), nullptr, w, h, &pairs));
    double worst = 0;
    for (const TrackedPoint& p : pairs) worst = std::max(worst, (double)std::hypot(p.x1 - p.x0 - 3.4f, p.y1 - p.y0 + 2.2f));
    std::printf("picture flow: %zu points followed, the worst %.2f px off\n", pairs.size(), worst);
    CHECK(pairs.size() >= 30 && worst < 0.15);

    // The direction of travel: 150 points 10 to 80 m away, the camera moved 0.3 m and turned 3 degrees.
    const Lens lens = Lens::fisheye_hfov(480, 270, 134);
    const Quat turn = motion::qnorm(Quat{ std::cos(0.026), 0.3 * std::sin(0.026), 0.9 * std::sin(0.026), 0.3 * std::sin(0.026) });   // first-from-second
    const Vec3 move = Vec3{ 0.25, -0.05, 0.95 } * (0.3 / std::sqrt(0.25 * 0.25 + 0.05 * 0.05 + 0.95 * 0.95));
    std::vector<TrackedPoint> pts;
    for (int i = 0; i < 150; i++) {
        const double u0 = 20 + ar_synth::rnd() % 440, v0 = 20 + ar_synth::rnd() % 230, d = 10 + ar_synth::rnd() % 70;
        // the point, in the first camera: along its pixel's ray
        const double dx = u0 - lens.cx, dy = v0 - lens.cy, r = std::hypot(dx, dy), th = r / lens.f;
        const Vec3 p1 = Vec3{ dx / r * std::sin(th), dy / r * std::sin(th), std::cos(th) } * d;
        const Vec3 p2 = rotate(motion::qconj(turn), p1 - move);   // in the second
        double u1, v1;
        if (!lens.project(p2, &u1, &v1)) continue;
        pts.push_back({ (float)u0, (float)v0, (float)(u1 + 0.1 * (ar_synth::rnd() % 200 - 100) / 100.0), (float)(v1 + 0.1 * (ar_synth::rnd() % 200 - 100) / 100.0) });
    }
    const double w1[3] = { 0.01, -0.012, 0.008 };   // the gyro's turn, off by about a degree
    TravelFit fit;
    CHECK(fit_travel(lens, pts, motion::qnorm(motion::qmul(motion::qexp(w1), turn)), &fit));
    const Vec3 dir = move * (1.0 / norm(move));
    const double off = std::acos(std::min(1.0, dot(fit.dir, dir))) / kDeg;
    std::printf("travel fit: the direction %.2f degrees off, %d of %zu points agreeing\n", off, fit.used, pts.size());
    CHECK(off < 2.0 && fit.used > 100);
}

// North from the picture in the pose: flying a circle with north 25 degrees off and the
// flight controller's heading as wrong, the readings of the direction of travel (each a few
// degrees out) bring north back and keep it.
static void picture_north() {
    PoseFilter pf;
    PoseConfig pc = trackers();
    pc.tilt_deg = 0;
    pc.thrust_tau_s = 0;   // (the circle is flown flat: no lean to read)
    pf.configure(pc);
    pf.set_compass(true);
    ar_synth::rnd_seed(5);
    auto noise = [](double a) { return a * (2.0 * ar_synth::rnd() / ar_synth::kRndMax - 1.0); };
    const double R = 30, w = 0.3;   // 9 m/s
    double err = 0;
    for (int k = 0; k <= 4000; k++) {   // 40 s
        const double t = k * 0.01, hd = w * t / kDeg + 90;   // the nose along the way it goes
        const Quat wc = motion::qmul(from_euler(0, 0, hd), camera_mount(0));
        pf.gyro(t, wc);
        if (k % 20 == 0) pf.fc_attitude(t + 0.03, 0, 0, std::fmod(hd + 25 + 720, 360.0));
        if (k % 10 == 5) {
            const double tf = t - 0.15;
            double c = std::fmod(w * tf / kDeg + 90, 360.0);
            pf.fix(t, { R * std::cos(w * tf), R * std::sin(w * tf), 0 }, R * w, c);
        }
        if (k % 17 == 0) pf.height(t + 0.03, 5, 0);
        if (k % 7 == 3 && k > 200) {
            // the direction of travel, camera axes: straight ahead, a few degrees out
            const double a = noise(6) * kDeg;
            pf.travel(t - 0.07, t - 0.003, { std::sin(a), 0, std::cos(a) }, 100, 1.5);
        }
        if (k == 4000) {
            const Vec3 f = pf.at(t).forward();
            err = angle_diff(std::atan2(f.y, f.x) / kDeg, hd);
        }
    }
    std::printf("picture north: %.1f degrees off after 40 s (started 25 off)\n", err);
    CHECK(std::fabs(err) < 2.0);
}

// Pictures stamped in the past (the radio's clock re-found): held, unless it lasts.
static void picture_clock() {
    PictureClock c;
    double u = 0;
    CHECK(c.take(100.0, 0.0, &u) && u == 100.0);
    CHECK(c.take(100.1, 0.1, &u) && u == 100.1);
    CHECK(!c.take(83.8, 0.12, &u) && u == 100.1);          // 16.3 s in the past: the newest held
    CHECK(c.take(100.2, 0.2, &u) && u == 100.2);           // good ones between
    CHECK(c.take(100.0, 0.25, &u) && u == 100.0);          // a little behind: jitter, taken
    for (double w = 0.3; w < 2.3; w += 0.1) CHECK(!c.take(83.9 + w, w, &u) && u == 100.2);
    CHECK(c.take(86.3, 2.4, &u) && u == 86.3);             // in the past for 2 s: started over
    CHECK(c.take(86.4, 2.5, &u) && u == 86.4);
    // In the future: not taken, and the good ones after it are.
    CHECK(!c.take(102.8, 2.6, &u) && u == 86.4);
    CHECK(c.take(86.6, 2.7, &u) && u == 86.6);
    CHECK(c.take(89.6, 5.7, &u) && u == 89.6);             // the video out for 3 s: time went on, taken
    for (double w = 5.8; w < 7.7; w += 0.1) CHECK(!c.take(100 + w, w, &u) && u == 89.6);
    CHECK(c.take(107.9, 7.9, &u) && u == 107.9);           // there for good: the clock itself
    CHECK(c.take(108.0, 8.0, &u) && u == 108.0);

    // The air unit's clock, held while the video is out for a moment.
    AirClock a;
    CHECK(!a.take(false, 0) && a.take(true, 1) && a.take(false, 2.5) && a.take(false, 10.9));
    CHECK(a.take(true, 11) && a.take(false, 20.9) && !a.take(false, 21.1) && !a.take(false, 22) && a.take(true, 23));
}

// The HUD frames go up with later pictures: by the median of what they met.
static void hud_lead() {
    HudLead h;
    CHECK(h.lead() == 0);
    double t = 10.0;
    for (uint64_t g = 1; g <= 40; g++) {
        h.drawn(g, t);
        h.lit(g, t + (g % 3 == 0 ? 0.020 : 0.010));   // a third 20 ms on, the rest 10
        h.lit(g, t + (g % 3 == 0 ? 0.020 : 0.010));   // seen twice: once
        t += 0.0167;
    }
    CHECK(std::fabs(h.lead() - 0.010) < 1e-9);
    for (uint64_t g = 41; g <= 140; g++) { h.drawn(g, t); h.lit(g, t + 0.020); t += 0.0167; }
    CHECK(std::fabs(h.lead() - 0.020) < 1e-9);
    h.drawn(141, t);
    h.lit(141, t + 3.0);              // not the next picture: not taken
    h.lit(999, t);                    // a frame not drawn here
    CHECK(std::fabs(h.lead() - 0.020) < 1e-9);
}

// With the vblanks: 100 pictures a second on a 60 Hz screen, each HUD frame up two flips after
// the one it was drawn on. The lead goes 30, 40, 30 ms: each frame's own, where the median has
// a third of them 10 ms wrong. Also with every seventh flip not seen.
static void hud_lead_each() {
    for (int skip : { 0, 7 }) {
        HudLead h;
        const double flip = 1 / 60.0, old = 0.012;   // a picture is 12 ms old at the soonest
        auto shown = [&](int k) { return std::floor((k * flip - old) / 0.01 + 1e-6) * 0.01; };
        int wrong = 0, median_wrong = 0;
        for (int k = 10; k < 400; k++) {
            if (!skip || k % skip) h.lit((uint64_t)(k - 2), shown(k), k * flip);
            h.drawn((uint64_t)k, shown(k));
            const double want = shown(k + 2) - shown(k);
            if (k < 100) continue;
            wrong += std::fabs(h.lead(shown(k)) - want) > 1e-6;
            median_wrong += std::fabs(h.lead() - want) > 1e-6;
        }
        CHECK(median_wrong > 80);
        CHECK(skip ? wrong < 50 : wrong == 0);
        std::printf("lead of each frame: %d of 300 wrong, the median %d (flips missed: %s)\n", wrong, median_wrong, skip ? "1 in 7" : "none");
    }
}

// Placed by the tracker, and the flight controller's newest sample past the picture shown: the turn
// from that picture on is the camera's, not the camera's with a guess of it taken off first.
static void tracked_ahead() {
    Session s;
    SessionConfig c;
    c.pose.tilt_deg = 0;
    s.configure(c);
    s.set_together(0, true);
    s.gps(0.01, 45.0, 7.0, 2, 14, 0, 0, 1);
    s.set_armed(0.02, true);
    // Swinging about the upright at 8 Hz, 3 degrees: to the camera (its y down) and to the airframe.
    auto yaw = [](double t) { return 0.05 * std::sin(2 * kPi * 8 * t); };
    auto cam = [&](double t) { return axis_angle(0, 1, 0, yaw(t)); };
    int past = 0;
    double worst = 0;
    double fc = 0.02;
    for (int i = 3; i < 180; i++) {
        const double t = i / 60.0, to = t + 0.015;          // the picture shown, and the one drawn for
        s.gyro(t, cam(t));
        for (; fc < t + 0.012; fc += 0.01) {                // the flight controller's have come further
            const double w = (yaw(fc - FcGyro::kLateS + 5e-4) - yaw(fc - FcGyro::kLateS - 5e-4)) / 1e-3 / kDeg;
            uint8_t p[18] = {};
            auto put = [&](int k, double x) { const int16_t v = (int16_t)std::lround(x); p[k] = (uint8_t)v; p[k + 1] = (uint8_t)(v >> 8); };
            put(4, 2048);
            put(10, -w * FcGyro::kPerDps);
            s.fc_answer(fc, 102, p, 18);
        }
        s.gps_ned(t, {}, 2, 14, 0, 0, 1);
        VioState x;
        x.t = t - 0.03;                                     // it answers a little later
        x.q = axis_angle(0, 0, 1, yaw(x.t));
        x.cam = camera_mount(0);
        x.p = { 0, 0, -5 };
        x.placed = x.ok = true;
        x.sd_v = 0.1;
        s.vio(x, 1);
        s.ahead(t, to, motion::qmul(motion::qconj(cam(t)), cam(to)));
        s.frame(to, nullptr);
        if (i < 60) continue;
        past += fc - 0.01 - FcGyro::kLateS > t;
        const Quat want = motion::qmul(axis_angle(0, 0, 1, yaw(to)), camera_mount(0));
        double r[3];
        motion::qlog(motion::qmul(motion::qconj(want), s.pose(to).q), r);
        worst = std::max(worst, std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]) / kDeg);
    }
    std::printf("drawn by the tracker 15 ms past the picture, swinging 3 deg at 8 Hz: %.2f deg off at most (%d of 120 with a sample past the picture)\n", worst, past);
    CHECK(past > 30);
    CHECK(worst < 0.15);
}

// Drawn for a picture later than the one shown: turned by what the camera's samples say it has
// turned since, not by the rate between the last two pictures.
static void drawn_ahead() {
    Session s;
    SessionConfig c;
    s.configure(c);
    double t = 0;
    for (; t < 3.0 - 1e-9; t += 0.01) {
        s.gyro(t, Quat{});
        s.fc_attitude(t, 0, 0, 90);
        s.frame(t, nullptr);
    }
    s.gyro(t, Quat{});                        // still up to this picture; then it begins to turn
    const Pose shown = s.pose(t);
    CHECK(shown.att);
    auto apart = [](const Quat& a, const Quat& b) {
        double r[3];
        motion::qlog(motion::qmul(motion::qconj(a), b), r);
        return std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
    };
    CHECK(apart(shown.q, s.pose(t + 0.02).q) < 1e-9);      // nothing says so yet
    const double z[3] = { 0, 0, 0.04 };
    const Quat turn = motion::qexp(z);
    s.ahead(t - 0.01, t + 0.02, turn);                     // not the newest picture's: not taken
    CHECK(apart(shown.q, s.pose(t + 0.02).q) < 1e-9);
    s.ahead(t, t + 0.02, turn);
    CHECK(apart(motion::qmul(shown.q, turn), s.pose(t + 0.02).q) < 1e-9);
    CHECK(std::fabs(apart(shown.q, s.pose(t + 0.01).q) - 0.02) < 1e-9);    // part of the way: part of the turn
    CHECK(apart(shown.q, s.pose(t).q) < 1e-12);
    CHECK(apart(shown.q, s.pose(t + 0.03).q) < 1e-9);      // well past what was given: as without
    const double z1[3] = { 0, 0, 0.02 };
    s.gyro(t + 0.01, motion::qexp(z1));                    // the next picture: the turn given is over
    CHECK(std::fabs(apart(shown.q, s.pose(t + 0.02).q) - 0.04) < 1e-6);    // (on at the rate between the two)
    s.ahead(t + 0.01, t + 0.5, turn);                      // too far ahead to be a picture's: not taken
    CHECK(std::fabs(apart(shown.q, s.pose(t + 0.02).q) - 0.04) < 1e-6);
}

// A driver that spoils inputs now and then: one value in each kind that is no number, or that
// nothing real reads. The pose must come through as if they had not been sent.
struct Spoiler : Driver {
    Spoiler(Session& s, const ar_synth::Flight& f, const Lens& l) : Driver{ s, f, l } {}
    int k = 0;
    void spoil(double t) {
        static const double bad[] = { NAN, INFINITY, -INFINITY, 1e300 };
        const double x = bad[k % 4];
        switch (k++ % 9) {
        case 0: s.gyro(t, Quat{ x, 0, 0, 0 }); break;
        case 1: s.gyro(t, Quat{ 0, 0, 0, 0 }); break;
        case 2: s.fc_attitude(t, x, 0, 0); break;
        case 3: s.gps_ned(t, Vec3{ x, 0, 0 }, 2, 12, 3, 0); break;
        case 4: s.gps_ned(t, Vec3{ 0, 0, 0 }, 2, 12, x, 0); break;
        case 5: s.height(t, x, 0); break;
        case 6: s.height(t, 3, x); break;
        case 7: s.accel(t, Vec3{ x, x, x }, 10, 10); break;
        case 8: s.travel(t - 0.1, t, Vec3{ x, 0, 0 }, 100, 5); break;
        }
        s.gyro(x == 1e300 ? NAN : x, Quat{ 1, 0, 0, 0 });
    }
    void frame(double t) { spoil(t); Driver::frame(t); }
};

static void spoiled() {
    ar_synth::Flight fl;
    fl.fly_s = 40;
    for (bool ekf : { false, true }) {
        SessionConfig sc;
        sc.pose = trackers();
        sc.pose.ekf = ekf;
        sc.pose.thrust_tau_s = 0;
        sc.pose.tilt_deg = fl.tilt;
        Session a, b;
        a.configure(sc);
        b.configure(sc);
        Driver da{ a, fl, sc.lens };
        fl.run(da);
        // the same flight, something spoiled before each of the pictures
        Spoiler db(b, fl, sc.lens);
        fl.run(db);
        const double t = da.frame_times.back();
        const Pose pa = a.pose(t), pb = b.pose(t);
        CHECK(pb.att && pb.pos && finite(pb.p) && norm(pa.p - pb.p) < 1e-6);
        CHECK(a.race().laps() == b.race().laps());
    }
    // One answer stamped far ahead does not shut out the ones after it.
    PoseConfig pc;
    PoseFilter f;
    f.configure(pc);
    for (int i = 0; i < 40; i++) {
        const double t = 10 + i * 0.05;
        f.gyro(t, camera_mount(pc.tilt_deg));
        f.fc_attitude(i == 10 ? t + 600 : t, 0, 0, 0);
        f.height(i == 12 ? t + 600 : t, 3, 0);
        f.fix(i == 14 ? t + 600 : t, Vec3{ 0, 0, 0 }, 0, 0);
    }
    const Pose p = f.at(11.95);
    CHECK(p.att && p.pos && norm(p.p - Vec3{ 0, 0, -3 }) < 0.5);
}

static void put(std::vector<uint8_t>* v, long x, int n) { for (int i = 0; i < n; i++) v->push_back((uint8_t)((unsigned long)x >> (8 * i))); }

// The flight controller's answers as the air unit stamped them: read, and written down with
// nothing in them that says where the flight was.
static void answers() {
    char path[] = "/tmp/ar_test_ans_XXXXXX";
    const int fd = mkstemp(path);
    FILE* f = fdopen(fd, "w");
    Session s;
    SessionConfig sc;
    s.configure(sc);
    s.record(f);
    s.set_exact_times(1, true);
    s.set_armed(1, true);   // (on the ground, disarmed, the height is zero by definition)
    const long lat = 123456789, lon = -987654321;
    for (int i = 0; i < 60; i++) {
        const double t = 1 + i * 0.05;
        s.gyro(t, camera_mount(sc.pose.tilt_deg));
        std::vector<uint8_t> g{ 2, 14 }, a, h;
        put(&g, lat + i * 9, 4); put(&g, lon, 4); put(&g, 100, 2); put(&g, 200, 2); put(&g, 0, 2); put(&g, 140, 2);
        s.fc_answer(t, 106, g.data(), (int)g.size());
        put(&a, 50, 2); put(&a, -100, 2); put(&a, 90, 2);      // 5 right, 10 nose up, east
        s.fc_answer(t, 108, a.data(), (int)a.size());
        put(&h, 250, 4); put(&h, 0, 2);
        s.fc_answer(t, 109, h.data(), (int)h.size());
        s.fc_answer(t, 106, g.data(), 5);                      // cut short: read as nothing
        s.fc_answer(t, 109, h.data(), 0);
    }
    s.fc_answer(500, 109, nullptr, 0);                         // stamped minutes ahead
    s.record(nullptr);
    std::fclose(f);
    const Pose p = s.pose(3.9);
    CHECK(p.att && near(-p.p.z, 2.5, 0.25));
    f = std::fopen(path, "r");
    char line[512], la[9], lo[9], b[4];
    auto hex = [&](long v, char* out) { out[0] = 0; for (int i = 0; i < 4; i++) { std::snprintf(b, sizeof(b), "%02x", (unsigned)((unsigned long)v >> (8 * i)) & 255); std::strcat(out, b); } };
    hex(lat, la);
    hex(lon, lo);
    int gps = 0, fixes = 0, atts = 0, heights = 0, told = 0;
    Session again;
    again.configure(sc);
    while (std::fgets(line, sizeof(line), f)) {
        if (std::strstr(line, la + 4) || std::strstr(line, lo)) told++;   // (its low bytes change)
        if (line[0] == 'S' && std::strstr(line, " 106 ")) { gps++; CHECK(std::strstr(line, " 106 020e0000000000000000") || std::strstr(line, " 106 020e000000\n")); }
        fixes += line[0] == 'P';
        atts += line[0] == 'A';
        heights += line[0] == 'H';
        double ft;
        if (line[0] != '#' && line[0] != 'Q' && !again.play(line, &ft)) { fails++; std::printf("FAIL not played: %s", line); }
    }
    std::fclose(f);
    unlink(path);
    CHECK(gps == 120 && told == 0 && fixes == 60 && atts == 60 && heights == 60);
    CHECK(again.exact_times() && norm(again.pose(3.9).p - p.p) < 0.02);
}

static void status() {
    Facts k;
    k.unit_known = k.unit_takes_ar = k.fc_alive = k.have_sensors = k.have_gps = k.fix = true;
    std::strcpy(k.variant, "BTFL");
    k.sensors = 1 | 2 | 8;
    k.sats = 12;
    CHECK(need_of(k) == Need::kNone && need_text(Need::kNone, 0).empty());
    auto with = [&](auto change) { Facts x = k; change(x); return need_of(x); };
    CHECK(with([](Facts& x) { x.unit_takes_ar = false; }) == Need::kAirUnit);
    CHECK(with([](Facts& x) { x.unit_known = x.unit_takes_ar = false; }) == Need::kNone);   // not said yet
    CHECK(with([](Facts& x) { x.fc_alive = false; }) == Need::kFc);
    CHECK(with([](Facts& x) { std::strcpy(x.variant, "INAV"); }) == Need::kBetaflight);
    CHECK(with([](Facts& x) { x.variant[0] = 0; }) == Need::kNone);
    CHECK(with([](Facts& x) { x.sensors &= ~1u; }) == Need::kAcc);
    CHECK(with([](Facts& x) { x.sensors &= ~2u; }) == Need::kBaro);
    CHECK(with([](Facts& x) { x.sensors &= ~8u; }) == Need::kGps);
    CHECK(with([](Facts& x) { x.gps_period_s = 1.0; }) == Need::kGpsSlow);
    CHECK(with([](Facts& x) { x.gps_period_s = 0.2; }) == Need::kNone);
    CHECK(with([](Facts& x) { x.fix = false; }) == Need::kSats && with([](Facts& x) { x.sats = 5; }) == Need::kSats);
    // By the picture (ar/vio): neither GPS nor barometer is asked for, the rest still is.
    auto seen = [&](int word, auto change) { Facts x = k; x.by_picture = true; x.word = word; x.sensors &= ~(8u | 2u); x.fix = false; x.sats = 0; change(x); return need_of(x); };
    CHECK(seen(0, [](Facts&) {}) == Need::kNone && seen(1, [](Facts&) {}) == Need::kStill && seen(2, [](Facts&) {}) == Need::kLost);
    CHECK(seen(1, [](Facts& x) { x.sensors &= ~1u; }) == Need::kAcc && seen(1, [](Facts& x) { x.fc_alive = false; }) == Need::kFc);
    CHECK(!no_gps(k));
    for (unsigned bit : { 2u, 8u }) { Facts x = k; x.sensors &= ~bit; CHECK(no_gps(x)); x.have_sensors = false; CHECK(!no_gps(x)); }
    {   // which it goes by: the picture, until there is a GPS; in a room with one, until that has a fix
        Facts gps = k, none = k, dark = k, off = k;
        none.sensors = 1;
        dark.fix = false; dark.sats = 0;
        off.have_sensors = false;
        PlaceBy b;
        CHECK(b.picture(0, none, 1, true, false, false, false) && b.picture(0, none, 1, true, true, true, false));
        CHECK(!b.picture(1, dark, 1, true, false, false, true) && b.picture(1, off, 1, true, false, false, true) && !b.picture(1, off, 1, true, false, false, false));
        CHECK(b.picture(2, dark, 1, true, true, false, false) && !b.picture(2, dark, 1, false, true, false, false));
        CHECK(!b.picture(2, none, 0, true, true, false, false) && b.picture(2, gps, 2, true, false, false, false));
        PlaceBy r;
        CHECK(r.picture(10, dark, 1, true, true, false, true) && r.picture(11, gps, 1, true, true, false, true));
        for (double t = 11; t < 30; t += 0.1) CHECK(r.picture(t, gps, 1, true, true, true, true));      // armed: as it was
        for (double t = 30; t < 32.8; t += 0.1) CHECK(r.picture(t, gps, 1, true, true, false, true));
        CHECK(!r.picture(33.5, gps, 1, true, true, false, true) && !r.picture(34, dark, 1, true, true, true, false));
    }
    {   // the room's size: the one kept for a quad without a GPS, outdoors by itself for one with it
        Facts none = k, gps = k, quiet = k;
        none.sensors = 1 | 2;
        quiet.have_sensors = false;
        RoomSize r;
        r.load(6);
        CHECK(r.now() == 6 && !r.gps());
        r.heard(quiet, false, false); CHECK(r.now() == 6);
        r.heard(gps, false, false);   CHECK(r.now() == -1 && r.gps());        // found: outdoors
        r.heard(quiet, false, false); CHECK(r.now() == -1);                   // (silent a moment)
        CHECK(!r.choose(8, true) && r.now() == 8);                            // in a room all the same: not kept
        r.heard(gps, false, false);   CHECK(r.now() == 8);
        r.heard(gps, true, false);    CHECK(r.now() == -1);                   // a fix: it is outside
        CHECK(!r.choose(5, true)); r.heard(gps, true, false); CHECK(r.now() == 5);
        r.heard(none, false, false);  CHECK(r.now() == 6 && !r.gps());        // the other quad: as it was kept
        CHECK(r.choose(0, true) && r.now() == 0);
        r.heard(gps, false, true);    CHECK(!r.gps() && r.now() == 0);        // never changed in the air
        r.heard(gps, false, false);   CHECK(r.gps());
        CHECK(r.choose(9, false) && r.now() == 9);                            // no quad linked: for either
        r.heard(none, false, false);  CHECK(r.now() == 9);
        r.load(-7); CHECK(r.now() == -1);
        RoomSize late;                                                        // first heard in the air: taken then
        late.heard(gps, false, true); CHECK(late.now() == -1);
    }
    for (int n = 1; n <= (int)Need::kLost; n++) CHECK(!need_text((Need)n, 3).empty());
    CHECK(need_text(Need::kSats, 3) == "WAITING FOR GPS: 3 SATELLITES");
}

// What is learned of a quad, as its file keeps it.
static void quad_file() {
    Learned l;
    CHECK(!l.ready());
    l.acc_1g = 4096; l.mount = l.lens = l.gps = true;
    l.tilt_deg = 32.5; l.yaw_deg = -1.25; l.roll_deg = 0.5; l.hfov_deg = 141.2; l.gps_period_s = 0.2;
    const std::string dir = temp_dir(), path = dir + "/q.txt";
    CHECK(save_quad(path, l));
    Learned r;
    CHECK(load_quad(path, &r) && r.ready() && r.text() == l.text());
    CHECK(!load_quad(dir + "/none.txt", &r) && r.text() == l.text());
    for (const char* bad : { "", "quad 1 acc 2048", "quad 2 acc 2048 mount 1 20 0 0 lens 1 128 gps 1 0.1",
                             "quad 1 acc nan mount 1 20 0 0 lens 1 128 gps 1 0.1", "quad 1 acc 2048 mount 1 200 0 0 lens 1 128 gps 1 0.1",
                             "quad 1 acc 2048 mount 1 20 0 0 lens 1 12 gps 1 0.1", "quad 1 acc 2048 mount 1 20 0 0 lens 1 128 gps 1 -4" })
        CHECK(!r.parse(bad) && r.text() == l.text());
    remove_dir(dir);
}

// What the pilot set for a quad, in its own file: nothing in it is as without one, what is out of range is not taken.
static void own_file() {
    const std::string dir = temp_dir(), path = dir + "/q.own";
    CHECK(!load_own(path).set() && load_own(path).gps_delay_s() == 0);
    CHECK(change_own(path, [](QuadOwn& o) { o.model = "Ascent Lite+"; }));
    QuadOwn o = load_own(path);
    CHECK(!o.set() && o.model == "Ascent Lite+" && o.gps_delay_s() == 0);
    CHECK(change_own(path, [](QuadOwn& x) { x.lens_deg = 140; x.gps = QuadOwn::kCustom; x.gps_ms = 95; }));
    o = load_own(path);
    CHECK(o.set() && o.lens_deg == 140 && near(o.gps_delay_s(), 0.095, 1e-9) && o.model == "Ascent Lite+");
    CHECK(change_own(path, [](QuadOwn& x) { x.gps = QuadOwn::kM8; x.model = "a\nb"; }));
    o = load_own(path);
    CHECK(o.gps == QuadOwn::kM8 && near(o.gps_delay_s(), QuadOwn::kM8Ms / 1000.0, 1e-9) && o.model == "ab");
    const std::string was = o.text();
    for (const char* bad : { "", "own 1", "own 2 lens 0 gps m10 0 model x", "own 1 lens 60 gps m10 0 model x", "own 1 lens 200 gps m10 0 model x",
                             "own 1 lens 0 gps custom 10 model x", "own 1 lens 0 gps custom 900 model x", "own 1 lens 0 gps m10 60 model x",
                             "own 1 lens 0 gps m9 0 model x", "own 1 lens nan gps m10 0 model x" })
        CHECK(!o.parse(bad) && o.text() == was);
    CHECK(o.parse("own 1 lens 0 gps m10 0 model") && o.model.empty());
    // The rest is a line of its own, only once some of it is set: the first is as goggles before it read and wrote it.
    CHECK(!o.set() && !o.given().any() && o.fc_delay_s() < 0 && o.text().find('\n') == std::string::npos);
    CHECK(change_own(path, [](QuadOwn& x) { x = QuadOwn(); x.model = "Ascent Lite"; x.tilt = 0; x.yaw = -3; x.roll = 2; x.acc = 4096; x.rate = 5; x.fc_ms = 0; }));
    o = load_own(path);
    CHECK(o.text() == "own 1 lens 0 gps m10 0 model Ascent Lite\nfine 1 tilt 0 yaw -3 roll 2 acc 4096 rate 5 fc 0" && o.set() && o.fc_delay_s() == 0);
    const Given g = o.given();
    CHECK(g.any() && g.tilt_deg == 0 && g.yaw_deg == -3 && g.roll_deg == 2 && g.acc_1g == 4096 && near(g.gps_period_s, 0.2, 1e-9));
    CHECK(change_own(path, [](QuadOwn& x) { x.yaw = x.roll = x.acc = x.fc_ms = QuadOwn::kNone; x.rate = 0; }));
    CHECK(load_own(path).text() == "own 1 lens 0 gps m10 0 model Ascent Lite\nfine 1 tilt 0 rate 0" && load_own(path).given().gps_period_s == 0);
    for (const char* bad : { "fine 2 tilt 30", "fine 1 tilt", "fine 1 tilt 71", "fine 1 tilt -1", "fine 1 yaw 11", "fine 1 roll -11", "fine 1 acc 2000", "fine 1 rate 1",
                             "fine 1 fc 61", "fine 1 tilt 30 x 1", "fine 1 tilt nan", "tilt 30" })
        CHECK(o.parse(std::string("own 1 lens 140 gps m10 0 model x\n") + bad) && o.lens_deg == 140 && !o.given().any() && o.fc_ms == QuadOwn::kNone);
    remove_dir(dir);
}

// Values given for a quad, over what is learned of it: used at once, enough to start on, not kept as
// learned, and gone once taken away.
static void given_values() {
    SessionConfig sc;
    sc.learn = true;
    auto quad = [&](Session& s, const char* line) {
        s.configure(sc);
        Learned l;
        CHECK(l.parse(line));
        s.set_quad(0, l);
    };
    const char* const known = "quad 1 acc 2048 mount 1 24.00 1.00 -1.00 lens 1 140.00 gps 1 0.1000";
    Session s;
    quad(s, known);
    CHECK(!s.learning());
    QuadOwn own;
    own.tilt = 40;
    own.rate = 5;
    s.give(1, own.given());
    CHECK(!s.learning() && s.quad().tilt_deg == 40 && s.quad().yaw_deg == 1 && s.quad().roll_deg == -1 && near(s.quad().gps_period_s, 0.2, 1e-9));
    CHECK(s.config().pose.tilt_deg == 40 && s.config().pose.yaw_deg == 1 && near(s.config().pose.gps_period_s, 0.2, 1e-9));
    Learned l;
    CHECK(s.take_quad(&l) && l.text() == known);        // its file: what was learned
    s.give(2, Given());
    CHECK(s.quad().text() == known && s.config().pose.tilt_deg == 24 && near(s.config().pose.gps_period_s, 0.1, 1e-9));
    // One nothing is learned of, or not all: what is given counts as known.
    const char* const none = "quad 1 acc 0 mount 0 25.00 0.00 0.00 lens 1 140.00 gps 0 0.1000";
    Session n;
    quad(n, none);
    CHECK(n.learning());
    own = QuadOwn();
    own.yaw = 4;                                        // (which way it is turned says nothing of its tilt)
    own.acc = 1024;
    own.rate = 10;
    n.give(1, own.given());
    CHECK(n.learning() && !n.quad().mount && n.quad().yaw_deg == 4);
    own.tilt = 30;
    n.give(2, own.given());
    CHECK(!n.learning() && n.quad().mount && n.quad().tilt_deg == 30 && n.quad().yaw_deg == 4 && n.quad().roll_deg == 0 && n.quad().acc_1g == 1024);
    CHECK(n.take_quad(&l) && l.text() == none);
    n.give(3, Given());
    CHECK(n.learning() && n.config().pose.tilt_deg == 25);
    // Another quad after it, with nothing given: nothing of this one's left.
    n.give(4, own.given());
    n.give(5, Given());
    n.set_quad(5, Learned());
    CHECK(n.learning() && n.quad().acc_1g == 0 && !n.quad().mount && n.config().pose.yaw_deg == 0);
    // Betaflight's delay, and a recording says it.
    FILE* f = tmpfile();
    s.record(f);
    s.set_fc_delay(3, 0.035);
    CHECK(near(s.config().pose.fc_delay_exact_s, 0.035, 1e-9) && near(s.config().pose.fc_delay_s, 0.055, 1e-9));
    s.record(nullptr);
    Session back;
    back.configure(SessionConfig());
    std::rewind(f);
    char line[512];
    while (std::fgets(line, sizeof(line), f)) if (line[0] != '#') CHECK(back.play(line, nullptr));
    std::fclose(f);
    CHECK(near(back.config().pose.fc_delay_exact_s, 0.035, 1e-9));
    s.set_fc_delay(4, -1);
    CHECK(s.config().pose.fc_delay_exact_s == PoseConfig().fc_delay_exact_s && s.config().pose.fc_delay_s == PoseConfig().fc_delay_s);
}

// The GPS's delay set for a quad: a fix is taken that much earlier, 0 is as ever, and a recording says so.
static void gps_delay_set() {
    auto at_1s = [](Session& s) {   // north at 10 m/s, stamped 0.1 s after each fix
        s.set_exact_times(0, true);
        for (int i = 0; i <= 30; i++) {
            const double t = i * 0.1;
            s.gyro(t, Quat{ 1, 0, 0, 0 });
            s.fc_attitude(t, 0, 0, 0);
            s.height(t, 5, 0);
            s.gps_ned(t, Vec3{ 10 * (t - 0.1), 0, 0 }, 2, 12, 10, 0);
        }
        s.gyro(3.05, Quat{ 1, 0, 0, 0 });
        return s.pose(3.05).p.x;
    };
    SessionConfig sc;
    sc.pose = trackers();
    sc.pose.gps_delay_s = PoseConfig().gps_delay_s;
    Session as_ever, set0, set100;
    for (Session* s : { &as_ever, &set0, &set100 }) s->configure(sc);
    set0.set_gps_delay(0, 0);
    const std::string dir = temp_dir(), path = dir + "/f.kar";
    FILE* f = std::fopen(path.c_str(), "w");
    set100.record(f);
    set100.set_gps_delay(0, 0.1);
    CHECK(near(set100.config().pose.gps_delay_exact_s, 0.1, 1e-9) && near(set100.config().pose.gps_delay_s, 0.12, 1e-9));
    const double a = at_1s(as_ever), b = at_1s(set0), c = at_1s(set100);
    CHECK(a == b);
    CHECK(near(c - a, 0.4, 0.1));      // 40 ms more at 10 m/s
    CHECK(near(c, 30.5, 0.3));         // and with the true delay, where it is
    set100.record(nullptr);
    std::fclose(f);
    Session back;
    back.configure(sc);
    char line[512];
    int said = 0;
    f = std::fopen(path.c_str(), "r");
    while (std::fgets(line, sizeof(line), f)) {
        said += !std::strncmp(line, "LG ", 3);
        if (line[0] != '#') CHECK(back.play(line, nullptr));
    }
    std::fclose(f);
    CHECK(said == 1 && near(back.config().pose.gps_delay_exact_s, 0.1, 1e-9));
    // a recording begun later says it too; back to 0, as ever
    f = std::fopen(path.c_str(), "w");
    set100.record(f);
    set100.record(nullptr);
    set100.set_gps_delay(4, 0);
    std::fclose(f);
    f = std::fopen(path.c_str(), "r");
    bool first = false;
    while (std::fgets(line, sizeof(line), f)) first |= !std::strcmp(line, "LG 0 0.100\n");
    std::fclose(f);
    CHECK(first && set100.config().pose.gps_delay_exact_s == PoseConfig().gps_delay_exact_s && set100.config().pose.gps_delay_s == PoseConfig().gps_delay_s);
    remove_dir(dir);
}

// A made-up quad unlike the one all this was tuned on: its camera, lens, accelerometer and GPS
// found from nothing, with a gyro in the camera and without; kept; and not touched by a bad flight.
static void learning(bool camera_gyro, bool given = false) {
    const double tilt = 38, yaw = 3, roll = -2, hfov = 150, one_g = 4096, gps_s = 0.2;
    const Quat mount = camera_mount(tilt, yaw, roll);
    auto body = [](double t) {   // turns about every axis, once it flies
        const double u = std::max(0.0, t - 10);
        return from_euler(35 * std::sin(u * 1.3), 20 * std::sin(u * 0.9 + 1) - 20 * std::sin(1.0), 60 * std::sin(u * 0.5));
    };
    Session s;
    SessionConfig sc;
    sc.learn = true;
    s.configure(sc);
    s.set_picture(480, 270, 1.0);
    // With wrong ones given, the right ones are learned underneath all the same.
    Given wrong;
    if (given) {
        wrong.tilt_deg = 20;
        wrong.yaw_deg = -5;
        wrong.gps_period_s = 0.1;
        s.give(0, wrong);
    }
    s.set_quad(0, Learned());
    FILE* rec = tmpfile();
    s.record(rec);
    CameraFromFc stand;
    s.set_stand_in(0, !camera_gyro);
    CHECK(s.learning() && s.learning_percent() < 100);
    std::vector<Vec3> dirs;
    ar_synth::rnd_seed(7);
    auto rnd = [] { return 2.0 * ar_synth::rnd() / ar_synth::kRndMax - 1.0; };
    double ready = -1;
    Learned l;
    bool kept = false;
    for (int i = 0; i < 100 * 120; i++) {
        const double t = i * 0.01;
        if (i == 800) s.set_armed(t, true);
        if (i % 2 == 0) {        // 50 a second: the accelerometer and gyro, forward-left-up counts
            double r[3];
            motion::qlog(motion::qmul(motion::qconj(body(t - 0.005)), body(t + 0.005)), r);
            const double k = FcGyro::kPerDps / kDeg / 0.01;
            const bool still = t < 10;
            std::vector<uint8_t> p;
            put(&p, std::lround(still ? 3 * rnd() : 800 * rnd()), 2); put(&p, std::lround(still ? 3 * rnd() : 800 * rnd()), 2);
            put(&p, std::lround(one_g + (still ? 3 : 2000) * rnd()), 2);
            const int16_t g[3] = { (int16_t)std::lround(r[0] * k), (int16_t)std::lround(-r[1] * k), (int16_t)std::lround(-r[2] * k) };
            for (int16_t x : g) put(&p, x, 2);
            s.fc_answer(t + FcGyro::kLateS, 102, p.data(), (int)p.size());
            stand.add(t + FcGyro::kLateS, g);
        }
        const Quat cam = motion::qmul(body(t), mount);
        if (camera_gyro) s.gyro(t, cam);
        if (i % 5 == 0) {        // the GPS asked 20 times a second, a fix 5 times
            const double tf = std::floor(t / gps_s) * gps_s, u = std::max(0.0, tf - 10);
            s.gps_ned(t, Vec3{ 30 * std::sin(u * 0.3), 30 * std::cos(u * 0.3), 0 }, 2, 14, u > 0 ? 9 : 0, std::fmod(360 + 90 - u * 0.3 / kDeg + 3600, 360));
        }
        if (i % 10 == 0 && t > 11) {   // a pair of pictures: far points through the true lens
            const double t1 = t - 0.1;
            const Quat turn = motion::qmul(motion::qconj(motion::qmul(body(t1), mount)), cam);
            const Lens lens = Lens::fisheye_hfov(480, 270, hfov);
            std::vector<TrackedPoint> pts;
            for (int k = 0; k < 90; k++) {
                const float x = (float)(240 + 200 * rnd()), y = (float)(135 + 110 * rnd());
                float gx, gy;
                if (turned_pixel(lens, turn, x, y, &gx, &gy)) pts.push_back({ x, y, gx + 0.1f * (float)rnd(), gy + 0.1f * (float)rnd() });
            }
            Quat turn0 = turn;
            if (!camera_gyro) {
                Quat a, b;
                stand.set_mount(s.quad().body_from_cam());
                if (!stand.at(t1, &a) || !stand.at(t - 0.001, &b)) continue;
                turn0 = motion::qmul(motion::qconj(a), b);
            }
            // The turn as fitted: with the lens taken too wide the picture seems to turn more.
            double r[3];
            motion::qlog(turn, r);
            const double wide = s.hfov() / hfov;
            const double x[3] = { r[0] * wide, r[1] * wide, r[2] };
            float sw[kSwimN];
            const bool has = swim(480, 270, s.hfov(), turn0, pts, sw);
            s.seen(t1, t, motion::qexp(x), (int)pts.size(), s.hfov(), has ? sw : nullptr);
        }
        if (ready < 0 && !s.learning()) ready = t;
        kept |= s.take_quad(&l);
    }
    if (given) {
        const Learned use = s.quad();
        CHECK(ready > 0 && use.tilt_deg == 20 && use.yaw_deg == -5 && use.gps_period_s == 0.1 && near(use.acc_1g, one_g, 30));
        CHECK(kept && l.mount && near(l.tilt_deg, tilt, 1.5) && near(l.yaw_deg, yaw, 1.5) && near(l.gps_period_s, gps_s, 0.02));
        s.give(121, Given());
    }
    const Learned& q = s.quad();
    std::printf("learned with%s a gyro in the camera, after %.0f s flying: %s\n", camera_gyro ? "" : "out", ready - 10, q.text().c_str());
    CHECK(ready > 0 && ready < 100 && kept && l.ready() && s.learning_percent() == 100);
    CHECK(near(q.acc_1g, one_g, 30) && near(q.gps_period_s, gps_s, 0.02));
    CHECK(near(q.tilt_deg, tilt, 1.5) && near(q.yaw_deg, yaw, 1.5) && near(q.roll_deg, roll, 1.5));
    CHECK(near(q.hfov_deg, hfov, camera_gyro ? 3 : 6));
    if (given) { std::fclose(rec); return; }
    // Played back: the same quad known at the same moment, or learned over again from the same lines.
    s.record(nullptr);
    for (bool again : { false, true }) {
        Session b;
        SessionConfig bc;
        bc.learn = again;
        b.configure(bc);
        b.set_picture(480, 270, 1.0);
        if (again) b.set_quad(0, Learned());
        std::rewind(rec);
        char line[512];
        int bad = 0;
        double ft;
        while (std::fgets(line, sizeof(line), rec)) bad += line[0] != '#' && !b.play(line, &ft);
        CHECK(bad == 0 && !b.learning() && near(b.quad().tilt_deg, q.tilt_deg, 0.2) && near(b.quad().hfov_deg, q.hfov_deg, 1.5));
        if (!again) CHECK(b.quad().text() == q.text());
    }
    std::fclose(rec);
    // Another quad: nothing of this one's left. This one again: known at once.
    s.set_quad(121, Learned());
    CHECK(s.learning() && !s.take_quad(&l));
    s.set_quad(122, l);
    CHECK(!s.learning() && !s.take_quad(&l));
}

// A small quad with no gyro in the camera, that shakes: its turns never say how the camera sits well
// enough, but how wide the lens is they do, which is all the picture's way asks for. And not when one half of
// them says another width than the other. (Made-up turns.)
static void shaky_learning() {
    for (bool same : { true, false }) {
        Calibrator c;
        c.start(Learned());
        uint32_t seed = 7;
        auto rnd = [&] { seed = seed * 1664525u + 1013904223u; return (seed >> 8) / 8388608.0 - 1.0; };
        const Quat mount = camera_mount(15, -6, -5);
        const int16_t flat[3] = { 0, 0, 2048 }, none[3] = { 0, 0, 0 };
        for (int i = 0; i < 60; i++) c.fc_imu(i * 0.02, flat, none);
        int ready = -1;
        for (int i = 0; i < 200; i++) {
            const double t0 = 2 + i * 0.1;
            // roll and yaw mostly, the rate the same through each turn
            const double w[3] = { 40 * std::sin(i * 0.9), 8 * std::sin(i * 0.37), 60 * std::cos(i * 0.23) };
            int16_t g[3];
            for (int k = 0; k < 3; k++) g[k] = (int16_t)(w[k] * FcGyro::kPerDps * (k ? -1 : 1));
            for (int k = 0; k < 6; k++) c.fc_imu(t0 + FcGyro::kLateS + k * 0.02 - 0.001, flat, g);
            const Vec3 body{ w[0] * kDeg * 0.1, w[1] * kDeg * 0.1, w[2] * kDeg * 0.1 };
            const Vec3 v = rotate(motion::qconj(mount), body);
            const double k = 128.0 / (same || i < 60 ? 134.0 : 160.0), e = 1.2 * kDeg;
            const double x[3] = { v.x * k + e * rnd(), v.y * k + e * rnd(), v.z + e * rnd() };
            c.seen(t0, t0 + 0.099, motion::qexp(x), 90, 128, nullptr);
            if (ready < 0 && c.now().ready_by_picture()) ready = i;
        }
        std::printf("a shaky quad with no gyro in the camera%s: %s; %s\n", same ? "" : ", its lens said two ways", c.now().text().c_str(), c.debug().c_str());
        if (same) CHECK(ready > 0 && ready < 180 && !c.now().mount && near(c.now().hfov_deg, 134, 6) && c.percent(true) == 100);
        else CHECK(ready < 0 && !c.now().lens);
    }
}

// A quad whose lens is known, carried about on the ground with its pictures saying another width: left as it
// is. The same in the air: taken. And one never known: learned on the ground, by hand.
static void lens_left_on_the_ground() {
    enum { kCarried, kAfterLanding, kFlying, kNew };
    for (int what : { kCarried, kAfterLanding, kFlying, kNew }) {
        Calibrator c;
        Learned l;
        CHECK(l.parse("quad 1 acc 2048 mount 1 19 0 0 lens 1 134.00 gps 1 0.1"));
        if (what != kCarried && what != kFlying) l.lens = false;
        c.start(l);
        const int16_t flat[3] = { 0, 0, 2048 }, none[3] = { 0, 0, 0 };
        double t = 0;
        auto pictures = [&](double truth, int n) {
            for (int i = 0; i < n; i++, t += 0.1) {
                for (int k = 0; k < 5; k++) c.fc_imu(t + k * 0.02, flat, none);
                float sw[kSwimN];
                for (int k = 0; k < kSwimN; k++) { const double e = swim_hfov(c.now().hfov_deg, k) / truth - 1; sw[k] = (float)(0.1 + 20 * e * e); }
                c.seen(t, t + 0.09, Quat(), 90, c.now().hfov_deg, sw);
            }
        };
        if (what == kAfterLanding) {
            c.armed(true);
            pictures(134, 300);
            c.armed(false);
            CHECK(c.now().lens && near(c.now().hfov_deg, 134, 1.5));
        }
        const double was = c.now().hfov_deg;
        if (what == kFlying) c.armed(true);
        pictures(112, 600);
        std::printf("a lens of 134, then pictures that say 112, %s: %.1f\n",
                    what == kCarried ? "carried" : what == kAfterLanding ? "carried after landing" : what == kFlying ? "flying" : "a new quad, by hand", c.now().hfov_deg);
        if (what == kCarried || what == kAfterLanding) CHECK(c.now().hfov_deg == was && c.now().lens);
        else CHECK(c.now().lens && near(c.now().hfov_deg, 112, 2));
    }
}

// The lens known by the air unit's camera, or its model where it does not say which: not learned,
// whatever the pictures say of it; and learned again on one that is not known.
static void lens_by_camera() {
    // A GT Pro with a Lite+'s camera; each with its own; and one swapped for a camera not known.
    CHECK(known_lens("Ascent GT Pro 4W", "os02k10") == 134 && known_lens("Ascent Lite+", "os02k10") == 134);
    CHECK(known_lens("Ascent Lite", "cv2004") == 127 && known_lens("Ascent GT Pro 4W", "cv2004") == 127);
    CHECK(known_lens("Ascent Lite+", "ps5280") == 0 && known_lens("Ascent GT Pro 4W", "ps5280") == 0 && known_lens("BETAFPV P1 Air", "sc231ai") == 0);
    CHECK(known_lens("", "os02k10") == 134 && known_lens("Ascent Lite", "cv2004x") == 0);
    CHECK(known_lens("Ascent Lite", "") == 127 && known_lens("Ascent Lite+", "") == 134);
    CHECK(known_lens("Ascent Nexus X5", "") == 134 && known_lens("Ascent Nexus", "") == 0 && known_lens("Ascent GT Pro 4W", "") == 0);
    CHECK(known_lens("BETAFPV P1 Air", "") == 0 && known_lens("", "") == 0 && known_lens("Ascent Lite++", "") == 0);
    Session s;
    SessionConfig sc;
    sc.learn = true;
    s.configure(sc);
    s.set_picture(1920, 1080, 1.0);
    Learned l;
    CHECK(l.parse("quad 1 acc 2048 mount 1 14 0 0 lens 1 136.99 gps 1 0.1"));
    s.set_quad(0, l);
    s.fix_lens(1, known_lens("Ascent Lite", "cv2004"));
    CHECK(!s.learning() && s.hfov() == 127 && s.quad().tilt_deg == 14);
    CHECK(s.take_quad(&l) && l.hfov_deg == 127);
    s.set_quad(2, Learned());              // another quad with the same camera
    CHECK(s.learning() && s.quad().lens && s.hfov() == 127);
    s.fix_lens(3, 0);
    s.set_quad(3, Learned());              // and one whose lens is to be learned
    CHECK(s.learning() && !s.quad().lens);
}

// While something is missing, or the quad is not known yet: no gates drawn, no laps counted.
static void nothing_wrong_drawn() {
    ar_synth::Flight fl;
    for (int what = 0; what < 3; what++) {
        SessionConfig sc;
        sc.pose = trackers();
        sc.pose.tilt_deg = fl.tilt;
        sc.learn = what == 1;
        Session s;
        s.configure(sc);
        if (what == 2) s.set_need(0, Need::kBaro, 12);
        struct Seen : Driver {
            Seen(Session& s, const ar_synth::Flight& f, const Lens& l) : Driver{ s, f, l } {}
            size_t drawn = 0;
            std::string need;
            int learning = -1;
            void frame(double t) { Scene o; s.frame(t, &o); drawn += o.plates.size(); need = o.race.need; learning = o.race.learning; }
        } d(s, fl, sc.lens);
        fl.run(d);
        CHECK((what == 0) == (s.race().laps() > 0) && (what == 0) == (d.drawn > 0));
        CHECK((what == 2) == !d.need.empty() && (what == 1) == (d.learning >= 0));
    }
}

// The recording says what the goggles' running clock is at its own time: at the first
// picture, every 10 s, and at once when the two jump - and still plays back.
static void two_clocks() {
    FILE* f = tmpfile();
    Session s;
    s.configure(SessionConfig());
    s.record(f);
    for (int i = 0; i < 2500; i++) s.clock(100 + i * 0.01, 30 + i * 0.01 + (i % 2 ? 0.001 : 0));   // 25 s: 3 lines
    s.clock(7, 55.01);          // the air unit started again: one more
    s.clock(7.01, 55.02);
    s.record(nullptr);
    std::rewind(f);
    char line[256];
    std::vector<std::pair<double, double>> got;
    while (std::fgets(line, sizeof line, f)) {
        double t = 0, g = 0;
        if (std::sscanf(line, "# clock %lf %lf", &t, &g) == 2) got.push_back({ t, g });
    }
    std::fclose(f);
    CHECK(got.size() == 4);
    if (got.size() != 4) return;
    CHECK(got[0].first == 100 && got[0].second == 30);
    CHECK(std::fabs(got[2].first - 120) < 0.05 && std::fabs(got[2].second - got[2].first + 70) < 0.002);
    CHECK(got[3].first == 7 && got[3].second == 55.01);
}

// Which gyro turns the view, by itself and chosen (AR panel > Gyro).
static void gyro_choice() {
    const GyroFrom kinds[] = { GyroFrom::kAuto, GyroFrom::kCamera, GyroFrom::kFc };
    for (GyroFrom want : kinds) {
        const bool fc = want == GyroFrom::kFc;
        {   // both there
            GyroChoice c;
            for (int i = 0; i < 1000; i++) CHECK(c.fc(want, i * 0.01, true, i < 50 ? -1 : i / 2 * 0.02, true) == (fc && i >= 50));
        }
        {   // a camera without one: the flight controller's, whatever was chosen
            GyroChoice c;
            for (int i = 0; i < 1000; i++) CHECK(c.fc(want, i * 0.01, false, i / 2 * 0.02, true) == (fc || i * 0.01 > GyroChoice::kShowS));
        }
        {   // a flight controller that sends none: the camera's
            GyroChoice c;
            for (int i = 0; i < 1000; i++) CHECK(!c.fc(want, i * 0.01, true, -1, true));
        }
    }
    // The flight controller's, chosen, is kept while the video is out for 10 s, and left once
    // pictures come without it for 3 s.
    GyroChoice c;
    double t = 0;
    for (; t < 5; t += 0.01) CHECK(c.fc(GyroFrom::kFc, t, true, t, true));
    for (; t < 15; t += 0.01) CHECK(c.fc(GyroFrom::kFc, t, false, 4.99, false));
    for (; t < 17.8; t += 0.01) CHECK(c.fc(GyroFrom::kFc, t, true, 4.99, true));
    for (; t < 19; t += 0.01) c.fc(GyroFrom::kFc, t, true, 4.99, true);
    CHECK(!c.fc(GyroFrom::kFc, t, true, 4.99, true));
}

// A recording played with the other gyro (tools/ar_gyro.hpp): the view turns as it did.
static void other_gyro() {
    Learned k;
    k.tilt_deg = 20; k.yaw_deg = 2; k.roll_deg = -1;
    const Quat mount = k.body_from_cam();
    auto body = [](double t) {
        const double r[3] = { 0.5 * std::sin(t * 1.3), 0.4 * std::sin(t * 0.9), 0.8 * std::sin(t * 0.7) };
        return motion::qexp(r);
    };
    auto rate = [](auto at, double t, double r[3]) {
        motion::qlog(motion::qmul(motion::qconj(at(t - 0.001)), at(t + 0.001)), r);
        for (int i = 0; i < 3; i++) r[i] /= 0.002;
    };
    auto cam = [&](double t) { return motion::qmul(body(t), mount); };
    for (int by_fc = 0; by_fc < 2; by_fc++) {   // as it was flown
        FILE* f = tmpfile();
        if (by_fc) std::fprintf(f, "T 0 1\n");
        for (int i = 100; i < 2100; i++) {
            const double t = i * 0.01;
            const Quat q = cam(t);
            // (the one it was flown with says something else, to be sure it is not what comes out)
            std::fprintf(f, "G %.4f %.6f %.6f %.6f %.6f\nU %.4f 0 0 0 10 10\n", t, q.x, q.w, q.y, q.z, t);
            for (int j = 0; j < 10; j++) {
                double w[3];
                rate(cam, t + j * 0.001, w);
                std::fprintf(f, "I %.4f %.6f %.6f %.6f 0 0 -1\n", t + j * 0.001, w[0], w[1], w[2]);
            }
            if (i % 2 == 0) {
                double w[3];
                rate(body, t, w);
                const double c = FcGyro::kPerDps / kDeg;
                const int16_t g[3] = { (int16_t)std::lround(w[0] * c), (int16_t)std::lround(-w[1] * c), (int16_t)std::lround(-w[2] * c) };
                std::fprintf(f, "S %.4f 102 000000000000", t + FcGyro::kLateS);
                for (int16_t x : g) std::fprintf(f, "%02x%02x", (uint16_t)x & 255, (uint16_t)x >> 8);
                std::fprintf(f, "\n");
            }
            std::fprintf(f, "GA %.4f %.4f 1 0 0 0\nF %.4f\n", t, t + 0.005, t + 0.005);
        }
        std::rewind(f);
        Session s;
        CHECK(s.play(("L 0 " + k.text()).c_str(), nullptr));   // (as a recording has it)
        const GyroLines::Which w = by_fc ? GyroLines::kCamera : GyroLines::kFc;
        GyroLines lines(f, w);
        char l[1024];
        int n = 0, said = 0, drawn = 0, ahead = 0;
        Quat first;
        double worst = 0, t0 = 0;
        while (lines.next(l, s)) {
            double t, a, b, c, d;
            int on;
            drawn += l[0] == 'F';
            ahead += l[0] == 'G' && l[1] == 'A';
            if (std::sscanf(l, "T %lf %d", &t, &on) == 2) said += on ? 1 : 100;
            if (std::sscanf(l, "G %lf %lf %lf %lf %lf", &t, &a, &b, &c, &d) == 5) {
                const Quat q{ a, b, c, d };
                if (!n++) { first = q; t0 = t; }
                const Quat e = motion::qmul(motion::qconj(motion::qmul(motion::qconj(first), q)), motion::qmul(motion::qconj(cam(t0)), cam(t)));
                double r[3];
                motion::qlog(e, r);
                worst = std::max(worst, std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]) / kDeg);
            }
            CHECK(s.play(l, nullptr) || l[0] == 'I');   // (a sample is not for the session)
        }
        std::fclose(f);
        CHECK(drawn == 2000 && n > 1990 && (size_t)n == lines.given() && lines.given() + lines.without() == 2000);
        CHECK(worst < 0.5);
        CHECK(s.stand_in() == !by_fc && said == (by_fc ? 0 : 1) && (by_fc ? ahead > 1990 : ahead == 0));
        std::printf("  the other gyro, flown by the %s: %.2f deg off at most in 20 s\n", by_fc ? "flight controller's" : "camera's", worst);
    }
}

int main() {
    gyro_choice();
    other_gyro();
    hud_lead();
    hud_lead_each();
    tracked_ahead();
    drawn_ahead();
    two_clocks();
    picture_clock();
    geometry();
    lens();
    course_file();
    dropping();
    racing();
    spoiled();
    answers();
    status();
    quad_file();
    own_file();
    gps_delay_set();
    lens_by_camera();
    lens_left_on_the_ground();
    shaky_learning();
    learning(true);
    learning(false);
    learning(true, true);
    given_values();
    nothing_wrong_drawn();
    far_course();
    video_out();
    session_commands();
    library();
    lap_delta();
    stillness();
    fix_times();
    wrong_heading();
    thrust_heading();
    kalman(false);
    kalman(true);
    picture_flow();
    picture_north();
    course_recording();
    PoseConfig pc = trackers();
    flight("flight", ar_synth::Flight(), pc, 25);
    // No compass, the flight controller's heading 40 degrees off: north from the GPS course
    // instead. Lined up on the first straight fixes flying (within the nose's sway), settled
    // over the next seconds (up to ~3.5 degrees then, 45 px), then held: the gates are where
    // they are, 10 px on average. A compass does better (the flight above): 25.
    ar_synth::Flight off;
    off.fc_heading_error = 40;
    pc.heading_from_course = true;
    flight("course heading", off, pc, 50);
    recording();
    clock_restart();
    race_summary(false);
    race_summary(true);
    std::printf(fails ? "%d failed\n" : "all passed\n", fails);
    return fails != 0;
}
