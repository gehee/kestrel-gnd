// Host test of the one tracker given a GPS and a barometer as well (ar/vio, Session::set_together):
// no worse than they are by themselves, on through their gaps, begun in the air, set right by a marker.
#include <cstdio>
#include <string>
#include <unistd.h>

#include "tools/test/ar_quad.hpp"

using namespace ar;
using namespace ar_quad;

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

namespace {

const Lens kLens = Lens::fisheye_hfov(kW, kH, 127);

struct How {
    bool one = true;
    double until = 26;
    double blind = 0;                       // no picture is looked at before
    double lost0 = 1e9, lost1 = 1e9;        // no fix between the two
    Vec3 off{};                             // how far off fixes and heights are, besides their swing
    const Marker* marker = nullptr;
};
struct Went {
    double mid = 0, p90 = 0, jump = 0;      // metres off in the air
    double by_marker = 0, after = 0;        // the same passing a marker, and in the 2 s after
    double worst_lost = 0;                  // without a fix, the first kAloneS of it
    int air = 0, known = 0, by_one = 0, marked = 0, known_late = 0;
};

double part(std::vector<double> v, double f) {
    if (v.empty()) return 1e9;
    std::sort(v.begin(), v.end());
    return v[std::min(v.size() - 1, (size_t)(v.size() * f))];
}

Went fly(Session& s, const How& h) {
    ar_field::World world;
    if (h.marker) { world.has_marker = true; world.m = *h.marker; }
    Went o;
    Quad q{ &s };
    q.nose = 0;                              // (here it has a compass)
    VioFlight eye;
    MarkerEye reader;
    SessionConfig c;
    c.lens = kLens;
    c.pose.tilt_deg = kTilt;
    s.configure(c);
    s.set_compass(0, true);
    s.set_together(0, h.one);
    std::vector<uint8_t> grey, full;
    std::vector<double> err, err_mark, err_after;
    struct Late { double t; VioFlight::Out v; };
    std::vector<Late> out;
    Pose before;
    double seen_t = -1e9;
    const PoseConfig late;   // (as late as they are taken to be)
    for (int i = 0; i / 60.0 < h.until; i++) {
        const double t = i / 60.0;
        q.until(t);
        s.set_armed(t, t >= 3);
        // The camera's gyro, wandering a little; ten fixes and heights a second, late, swinging.
        const double g[3] = { 0.0002 * t, -0.0003 * t, 0.0002 * t };
        s.gyro(t, motion::qmul(motion::qexp(g), truth(t).q));
        if (i % 6 == 0) {
            const double m = t - late.gps_delay_s;
            const Vec3 v = rate(m), p = place(m) + h.off;
            if (!(t >= h.lost0 && t < h.lost1))
                s.gps_ned(t, { p.x + 0.5 * std::sin(t), p.y + 0.5 * std::cos(t / 1.3), 0 }, 2, 14, std::hypot(v.x, v.y), std::fmod(std::atan2(v.y, v.x) / kDeg + 360, 360), 1);
            s.height(t, -place(t - late.fc_delay_s).z - h.off.z + 0.5 * std::sin(t / 1.7), -rate(t - late.fc_delay_s).z);
        }
        while (!out.empty() && out.front().t + 0.05 <= t) {
            s.vio(out.front().v.s, out.front().v.flight);
            out.erase(out.begin());
        }
        if (h.one && i % 4 == 0 && t >= h.blind) {
            shoot(world, t, i, &grey);
            VioFeed f;
            s.take_feed(t, &f);
            f.lens_known = f.mount_known = true;
            if (h.marker && norm(h.marker->c - truth(t).p) < 12) {
                // (as hud/ar_vision: read at twice the size)
                Lens big = Lens::fisheye_hfov(kW * 2, kH * 2, 127);
                big.cx = kLens.cx * 2 + 0.5;
                big.cy = kLens.cy * 2 + 0.5;
                world.picture(big, truth(t), i, &full);
                world.picture(kLens, truth(t), i, &grey);
                std::vector<Sighting> seen;
                const TagReader::Pic a{ grey.data(), kW, kH }, b{ full.data(), kW * 2, kH * 2 };
                reader.look(a, &b, kLens, t, { *h.marker }, &seen, &f.known);
                f.day_m = 2;
                if (!f.known.empty()) seen_t = t;
            }
            out.push_back({ t, eye.step(f, grey.data(), nullptr, kW, kH, kLens, t) });
        }
        const Pose p = s.pose(t), r = truth(t);
        s.frame(t, nullptr);
        if (t < 8) continue;
        o.air++;
        o.known += p.pos;
        o.by_one += s.placed(t);
        if (t > h.lost0 + Session::kAloneS + 1 && t < h.lost1) o.known_late += p.pos;
        if (!p.pos) { before = Pose(); continue; }
        const double e = norm(p.p - r.p);
        if (t > h.lost0 && t < std::min(h.lost1, h.lost0 + Session::kAloneS)) o.worst_lost = std::max(o.worst_lost, e);
        err.push_back(e);
        if (seen_t > 0 && t - seen_t < 1 && eye.vio().marked() > 10) err_mark.push_back(e);
        else if (seen_t > 0 && t - seen_t > 1 && t - seen_t < 3) err_after.push_back(e);
        if (before.pos) o.jump = std::max(o.jump, norm(p.p - before.p - (r.p - truth(t - 1 / 60.0).p)));
        before = p;
    }
    o.mid = part(err, 0.5);
    o.p90 = part(err, 0.9);
    o.by_marker = part(err_mark, 0.5);
    o.after = part(err_after, 0.5);
    o.marked = eye.vio().marked();
    return o;
}

void say(const char* what, const Went& f) {
    std::printf("  %s: off by %.2f m, %.2f at p90; %.0f mm from one picture to the next at most; known in %d of %d, by the one tracker in %d\n",
                what, f.mid, f.p90, f.jump * 1e3, f.known, f.air, f.by_one);
}

void better() {
    Session a, b;
    How h;
    h.one = false;
    const Went alone = fly(a, h);
    say("GPS and barometer", alone);
    char path[] = "/tmp/ar_together_XXXXXX";
    FILE* rec = fdopen(mkstemp(path), "w");
    b.record(rec);
    h.one = true;
    const Went one = fly(b, h);
    say("with the picture", one);
    CHECK(alone.by_one == 0 && one.by_one > one.air * 0.98 && one.known == one.air);
    // (A swing as slow as this one is no more the picture's to see than the GPS's; its ends are.)
    CHECK(one.mid < alone.mid * 1.15 && one.p90 < alone.p90 && one.jump < 0.12);
    const Pose end = b.pose(25.9);
    std::fclose(rec);
    // Its recording, played: the same place, by the same.
    Session again;
    SessionConfig c;
    c.lens = kLens;
    c.pose.tilt_deg = kTilt;
    again.configure(c);
    rec = std::fopen(path, "r");
    char line[1024];
    int bad = 0;
    while (std::fgets(line, sizeof line, rec)) {
        double ft = -1;
        if (line[0] != '#' && !again.play(line, &ft)) bad++;
        if (ft >= 0) again.frame(ft, nullptr);
    }
    std::fclose(rec);
    unlink(path);
    CHECK(!bad && again.together() && again.placed(25.9) && norm(again.pose(25.9).p - end.p) < 0.1);
    // Off again: GPS and barometer as they always were.
    again.set_together(26, false);
    CHECK(!again.placed(26) && again.pose(25.9).pos);
}

void no_fix() {
    Session s;
    How h;
    h.lost0 = 12;
    h.lost1 = 25;
    h.until = 30;
    const Went f = fly(s, h);
    say("no fix for 13 s", f);
    std::printf("    without one off by %.2f m at the worst in the first 10 s\n", f.worst_lost);
    CHECK(f.worst_lost < 5 && f.known_late == 0 && f.jump < 8);   // on for 10 s; then it does not pretend to know
    CHECK(s.placed(29.9) && norm(s.pose(29.9).p - truth(29.9).p) < 2.5);
}

void in_the_air() {
    Session s;
    How h;
    h.blind = 12;
    h.until = 24;
    const Went f = fly(s, h);
    say("no picture until in the air", f);
    CHECK(f.known == f.air && f.by_one > 60 * 11 && s.placed(23.9) && norm(s.pose(23.9).p - truth(23.9).p) < 2);
}

void marker() {
    // By the way round, read from some metres before it, and passed again some 20 s later.
    const double at = 13;
    const Pose p = truth(at);
    const Vec3 ahead = rate(at) * (1 / norm(rate(at)));
    Marker m{ 7, 0.67, p.p + ahead * 7 + Vec3{ 0, 0, 1.5 }, Quat() };
    m.q = motion::qmul(from_euler(0, 0, std::atan2(ahead.y, ahead.x) / kDeg), camera_mount(0));
    How h;
    h.off = { 1.4, -1.2, 0.9 };
    h.until = 24;
    Session a, b;
    const Went without = fly(a, h);
    h.marker = &m;
    const Went with = fly(b, h);
    say("the GPS 2 m off", without);
    say("and a marker by the way", with);
    std::printf("    seen in %d pictures: off by %.2f m passing it, %.2f in the 2 s after\n", with.marked, with.by_marker, with.after);
    CHECK(with.marked > 10 && with.by_marker < 0.4 && with.after < without.mid * 0.4);
}

}  // namespace

int main(int argc, char** argv) {
    const std::string only = argc > 1 ? argv[1] : "";
    if (only.empty() || only == "better") better();
    if (only.empty() || only == "no_fix") no_fix();
    if (only.empty() || only == "in_the_air") in_the_air();
    if (only.empty() || only == "marker") marker();
    std::printf(fails ? "%d failed\n" : "ar_together_test: all passed\n", fails);
    return fails != 0;
}
