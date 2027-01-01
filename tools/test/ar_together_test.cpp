// Host test of the one tracker given a GPS and a barometer as well (ar/vio, Session::set_together):
// no worse than they are by themselves, on through their gaps, begun in the air, set right by a marker.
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

const Lens kLens = Lens::fisheye_hfov(kW, kH, 127);

struct How {
    bool one = true;
    double until = 26;
    double blind = 0;                       // no picture is looked at before,
    double dark0 = 1e9, dark1 = 1e9;        // nor between these two
    double held0 = 1e9, held1 = 1e9;        // the video out: the last picture's time is drawn for, the rest goes on
    double lost0 = 1e9, lost1 = 1e9;        // no fix between the two
    bool gps_up = false;                    // the GPS says how high it is too
    Vec3 off{};                             // how far off fixes and heights are, besides their swing
    const Marker* marker = nullptr;
    double nose = 0;                        // how far off its compass is, degrees
};
struct Went {
    double mid = 0, p90 = 0, jump = 0;      // metres off in the air
    double by_marker = 0, after = 0;        // the same passing a marker, and in the 2 s after
    double worst_lost = 0;                  // without a fix, the first kAloneS of it
    double said0 = -1, said1 = -1;          // INACCURATE HEADING, first and last
    double first = -1, worst_nose = 0;      // drawn since when; the most its heading was off while it was, degrees
    int hidden_unsaid = 0, begun = 0;       // north not known, and not said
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
    q.nose = h.nose;                              // (here it has a compass)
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
        const bool held = t >= h.held0 && t < h.held1;
        if (!held) s.gyro(t, motion::qmul(motion::qexp(g), truth(t).q));
        if (i % 6 == 0) {
            const double m = t - late.gps_delay_s;
            const Vec3 v = rate(m), p = place(m) + h.off;
            if (!(t >= h.lost0 && t < h.lost1))
                s.gps_ned(t, { p.x + 0.5 * std::sin(t), p.y + 0.5 * std::cos(t / 1.3), 0 }, 2, 14, std::hypot(v.x, v.y), std::fmod(std::atan2(v.y, v.x) / kDeg + 360, 360), 1);
            if (h.gps_up) {   // whole metres, from the first fix up (as a recording has them: these fixes have no latitude)
                char q[64];
                std::snprintf(q, sizeof q, "Q %.4f %.1f\n", t, std::round(-p.z + 1.0 * std::sin(t / 9)));
                CHECK(s.play(q, nullptr));
            }
            s.height(t, -place(t - late.fc_delay_s).z - h.off.z + 0.5 * std::sin(t / 1.7), -rate(t - late.fc_delay_s).z);
        }
        while (!out.empty() && out.front().t + 0.05 <= t) {
            s.vio(out.front().v.s, out.front().v.flight);
            out.erase(out.begin());
        }
        if (h.one && i % 4 == 0 && t >= h.blind && !(t >= h.dark0 && t < h.dark1) && !(t >= h.held0 && t < h.held1)) {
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
            o.begun = out.back().v.flight;
        }
        const double drawn = held ? h.held0 : t;
        Scene scene;
        s.frame(drawn, &scene);
        if (held) continue;
        Pose p = s.pose(t);
        const Pose r = truth(t);
        if (!p.north) {                          // (nothing is drawn by it, and that is said)
            if (t >= 3 && p.att) o.hidden_unsaid += !scene.race.no_heading;
            p.pos = false;
        } else if (p.pos && t >= 3 && t >= h.blind + 0.2) {
            if (o.first < 0) o.first = t;
            o.worst_nose = std::max(o.worst_nose, std::fabs(angle_diff(heading_of(p.q), heading_of(r.q))));
        }
        if (scene.race.turning) { if (o.said0 < 0) o.said0 = t; o.said1 = t; }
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
    CHECK(alone.said0 < 0 && one.said0 < 0);   // (its heading was right all along)
    CHECK(alone.by_one == 0 && one.by_one > one.air * 0.97 && one.known == one.by_one && one.first < 9 && one.hidden_unsaid == 0);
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

// The barometer left out (ar_baro): the GPS's height in its place, from the take-off, and a recording that says so.
void no_baro() {
    Session s;
    char path[] = "/tmp/ar_together_XXXXXX";
    FILE* rec = fdopen(mkstemp(path), "w");
    s.record(rec);
    CHECK(s.baro());
    s.set_baro(0, false);
    How h;
    h.gps_up = true;
    const Went f = fly(s, h);
    std::fclose(rec);
    say("without the barometer", f);
    CHECK(!s.baro() && f.known > f.air * 0.97 && f.mid < 2.5 && f.p90 < 4 && f.jump < 0.2);
    // The barometer says nonsense: nothing of it is taken.
    Session deaf, played;
    deaf.set_baro(0, false);
    deaf.height(0.1, 500, 9);
    deaf.set_baro(0.2, true);
    CHECK(deaf.baro());
    rec = std::fopen(path, "r");
    char line[1024];
    int told = 0;
    while (std::fgets(line, sizeof line, rec)) {
        double ft = -1;
        told += !std::strncmp(line, "LB ", 3);
        played.play(line, &ft);
    }
    std::fclose(rec);
    unlink(path);
    CHECK(told == 1 && !played.baro());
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
    CHECK(f.known > f.air - 60 * 2 && f.by_one > 60 * 10 && s.placed(23.9) && norm(s.pose(23.9).p - truth(23.9).p) < 2);
}

void marker() {
    // By the way round, read from some metres before it, and passed again some 20 s later. One pass is as
    // good as its dozen pictures happen to be (0.3 to 0.9 m after it, by a tenth of a second): the middle of three.
    How h;
    h.off = { 1.4, -1.2, 0.9 };
    h.until = 24;
    auto one = [](How how, double at) {
        const Pose p = truth(at);
        const Vec3 ahead = rate(at) * (1 / norm(rate(at)));
        Marker m{ 7, 0.67, p.p + ahead * 7 + Vec3{ 0, 0, 1.5 }, Quat() };
        m.q = motion::qmul(from_euler(0, 0, std::atan2(ahead.y, ahead.x) / kDeg), camera_mount(0));
        how.marker = &m;
        Session s;
        return fly(s, how);
    };
    std::future<Went> none = std::async(std::launch::async, [&] { Session s; return fly(s, h); }), by[3];
    for (int k = 0; k < 3; k++) by[k] = std::async(std::launch::async, one, h, 12.9 + 0.1 * k);
    const Went without = none.get();
    say("the GPS 2 m off", without);
    std::vector<double> passing, after;
    for (auto& b : by) {
        const Went with = b.get();
        say("and a marker by the way", with);
        std::printf("    seen in %d pictures: off by %.2f m passing it, %.2f in the 2 s after\n", with.marked, with.by_marker, with.after);
        CHECK(with.marked > 10);
        passing.push_back(with.by_marker);
        after.push_back(with.after);
    }
    CHECK(part(passing, 0.5) < 0.4 && part(after, 0.5) < without.mid * 0.4);
}

void compass_off() {
    // Whatever it says: nothing is drawn before the way flown has told north, that is within seconds of flying,
    // and then all of it stays where it is.
    for (double nose : { 60.0, -120.0, 180.0 }) {
        Session s;
        How h;
        h.nose = nose;
        const Went f = fly(s, h);
        std::printf("  the compass %.0f degrees off: drawn from %.1f s, by a heading at most %.1f degrees off; begun %d times\n", nose, f.first, f.worst_nose, f.begun);
        CHECK(f.first > 4 && f.first < 9 && f.worst_nose < 6 && f.said0 < 0 && f.hidden_unsaid == 0);
        CHECK(f.by_one > f.air * 0.97 && f.p90 < 1.5);
    }
}

void compass_off_in_the_air() {
    // Begun in the air by that compass; and later no picture for a while: not back to what the compass says.
    Session s;
    How h;
    h.nose = -120;
    h.blind = 10;
    h.dark0 = 17;
    h.dark1 = 20;
    const Went f = fly(s, h);
    std::printf("  begun in the air by it: drawn by a heading at most %.1f degrees off; by the tracker in %d of %d\n", f.worst_nose, f.by_one, f.air);
    CHECK(f.worst_nose < 10 && f.by_one > 60 * 9 && s.placed(25.9) && norm(s.pose(25.9).p - truth(25.9).p) < 2);
}

void video_out() {
    // The video out for 2.5 s, the last picture's time drawn for meanwhile: nothing begins again.
    Session s;
    How h;
    h.nose = -120;
    h.held0 = 15;
    h.held1 = 17.5;
    Session t;
    How g;
    g.nose = -120;
    const Went f = fly(s, h), all = fly(t, g);
    std::printf("  the video out for 2.5 s: begun %d times (%d without), drawn by a heading at most %.1f degrees off, in %d of %d\n", f.begun, all.begun, f.worst_nose, f.by_one, f.air);
    CHECK(f.begun == all.begun && f.worst_nose < 10 && f.by_one > f.air * 0.9 && s.placed(25.9));
}

}  // namespace

int main(int argc, char** argv) {
    const std::string only = argc > 1 ? argv[1] : "";
    if (only.empty() || only == "better") better();
    if (only.empty() || only == "no_baro") no_baro();
    if (only.empty() || only == "no_fix") no_fix();
    if (only.empty() || only == "in_the_air") in_the_air();
    if (only.empty() || only == "marker") marker();
    if (only.empty() || only == "compass_off") compass_off();
    if (only.empty() || only == "compass_off_in_the_air") compass_off_in_the_air();
    if (only.empty() || only == "video_out") video_out();
    std::printf(fails ? "%d failed\n" : "ar_together_test: all passed\n", fails);
    return fails != 0;
}
