// Host test of the games in a room: the two games' rules in a room (ar::Room), flown by a made-up whoop
// that knows where it is; and a session that goes by the picture (ar/vio) of a made-up room, for
// how far off a gate is by the time it is flown through.
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "ar/session.hpp"
#include "tools/test/ar_pilot.hpp"
#include "tools/test/ar_quad.hpp"

using namespace ar;
using namespace ar_quad;
using ar_pilot::Pilot;

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

namespace {

// ---- the rules

Field indoors(double size) {
    Field f;
    f.known = true;
    f.room.on = true;
    f.room.size = size;
    return f;
}

void check_gate(const Hoop& h, const Field& f, const Vec3& from, double far_m) {
    CHECK(h.r == Room::kRadiusM);
    CHECK(f.inside(h.c, f.room.wall() - 1e-9));
    const double d = std::hypot(h.c.x - from.x, h.c.y - from.y);
    CHECK(d > Room::kLeastM - 0.05 && d < far_m + 0.05);
    CHECK(std::fabs(h.c.z - from.z) < Room::kStepM + 0.05);          // no higher or lower than it can be sure of
    CHECK(-h.c.z - h.r > 0.2 && -h.c.z + h.r < 2.3);
}

void popup() {
    for (uint32_t seed = 1; seed <= 24; seed++) {
        static const double kSizes[] = { 0, 4, 5, 6, 8, 20 };
        const Field f = indoors(kSizes[seed % 6]);
        Games gs;
        gs.set(GameId::kPopup, seed);
        PopupGates& g = static_cast<PopupGates&>(*gs.game());
        Pilot q;
        while (-q.p.z < 1.0) { q.to({ 0.3, 0, -1.2 }, 0.5); g.step(q.t, q.pose(), f); }
        Vec3 last{ 1e9, 0, 0 };
        int seen = 0;
        while (q.t < 90) {
            Vec3 to;
            if (g.targets(&to, 1)) q.to(to, 1.2); else q.to(q.p, 1, true);
            const Vec3 from = q.p;
            g.step(q.t, q.pose(), f);
            if (!g.up() || norm(g.gate().c - last) < 1e-9) continue;
            last = g.gate().c;
            seen++;
            check_gate(g.gate(), f, from, Room::kFarM);
            if (!(f.room.size > 0)) CHECK(f.out(last) >= Room::kHomeM);
        }
        CHECK(seen >= 10 && g.score() > 20 && g.missed() == 0);
        g.landed(q.t);
        CHECK(!g.up());
    }
}

void runner() {
    for (uint32_t seed = 1; seed <= 24; seed++) {
        static const double kSizes[] = { 0, 4, 5, 6, 8, 20 };
        const Field f = indoors(kSizes[seed % 6]);
        Games gs;
        gs.set(GameId::kRunner, seed);
        SkyRunner& g = static_cast<SkyRunner&>(*gs.game());
        Pilot q;
        while (-q.p.z < 1.0) { q.to({ 0.3, 0, -1.2 }, 0.5); g.step(q.t, q.pose(), f); }
        int most = 0;
        Vec3 past;
        while (q.t < 90) {
            Vec3 to[2];
            const int n = g.targets(to, 2);
            most = std::max(most, n);
            if (n) {   // from the side it faces: round to its front first, as a pilot does
                const Hoop& h = g.ring(0);
                const Vec3 a{ h.y.y * h.x.z - h.y.z * h.x.y, h.y.z * h.x.x - h.y.x * h.x.z, 0 };
                past = q.p;
                q.to(dot(q.p - h.c, a) < -0.3 || std::hypot(q.p.x - h.c.x, q.p.y - h.c.y) < 0.4 ? h.c + a * 0.3 : h.c - a * 0.8, 1.2);
            } else q.to(q.p, 1, true);
            g.step(q.t, q.pose(), f);
            for (int i = 0; i < g.count(); i++) {
                CHECK(g.ring(i).r == Room::kRadiusM && f.inside(g.ring(i).c, f.room.wall() - 1e-9));
                CHECK(-g.ring(i).c.z - g.ring(i).r > 0.2 && -g.ring(i).c.z + g.ring(i).r < 2.3);
                CHECK(norm(g.ring(i).c - q.p) < Room::kNearM + Room::kOnFarM + 1.0);   // all of it near
            }
        }
        CHECK(most == SkyRunner::kIndoorRings && g.best() >= 15);
    }
}

// A place that has wandered out of the room is not where the quad is: the room goes with it.
void wandered() {
    Field f = indoors(5);
    f.room.hold(f.home, { 2, 1, -1 });
    CHECK(norm(f.room.moved) == 0);
    f.room.hold(f.home, { 6.5, -3, -1 });
    CHECK(std::fabs(f.room.moved.x - 1.5) < 1e-9 && std::fabs(f.room.moved.y + 0.5) < 1e-9 && f.inside({ 6.5, -3, -1 }, -1e-9));
    f.room.hold(f.home, { NAN, 0, 0 });
    CHECK(finite(f.room.moved));
    // Nothing of it is there when it is off.
    const Field out;
    CHECK(!out.room.on && out.flying() == Field::kFlyingM);
}

// ---- a made-up room, seen

// Walls, floor and ceiling, painted: how much there is on them, of the field's (1).
struct Box {
    ar_field::World w;
    double paint = 0.5;
    // half a metre beyond the 6 m of clear floor
    static constexpr double kX0 = -0.5, kX1 = 6.5, kY = 3.5, kH = 2.6;
    double shade(const Vec3& o, const Vec3& d) const {
        double best = 1e9;
        int side = 0;
        auto hit = [&](double t, int s) { if (t > 0 && t < best) { best = t; side = s; } };
        if (d.x > 1e-9) hit((kX1 - o.x) / d.x, 1); else if (d.x < -1e-9) hit((kX0 - o.x) / d.x, 2);
        if (d.y > 1e-9) hit((kY - o.y) / d.y, 3); else if (d.y < -1e-9) hit((-kY - o.y) / d.y, 4);
        if (d.z > 1e-9) hit(-o.z / d.z, 5); else if (d.z < -1e-9) hit((-kH - o.z) / d.z, 6);
        const Vec3 p = o + d * best;
        const double u = side <= 2 ? p.y : p.x, v = side <= 4 ? p.z : p.y;
        // (the carpet as it is; a ceiling has next to nothing on it)
        const double k = side == 5 ? 0.7 : side == 6 ? paint * 0.2 : paint;
        return 90 + 12 * side + k * (w.at(u * 40 + 131 * side, v * 40 + 57 * side) - 130) + k * 0.5 * (w.at(u * 160 + 31 * side, v * 160) - 130);
    }
};

constexpr double speed = 1.0;                    // m/s, about
constexpr double kLoopM = 13.6;                  // once round
double round_at(double t) {
    const double s = std::max(0.0, t - kRest - 1.5), w = 2 * kPi * speed / kLoopM;
    return s < 4 ? w * s * s * s * (1 - s / 8) / 16 : w * (2 + (s - 4));
}
double ease(double x) { x = std::min(1.0, std::max(0.0, x)); return x * x * x * (10 - 15 * x + 6 * x * x); }
Vec3 round_room(double t) {
    const double a = round_at(t), up = ease((t - kRest) / 2.5);
    return { 2.4 * (1 - std::cos(a)), 1.9 * std::sin(a), -0.05 - 1.15 * up - 0.25 * (1 - std::cos(1.7 * a)) * up };
}
double nose_room(double t) { return ease((t - kRest - 1) / 5) * (kPi / 2 - round_at(t)); }   // the way it goes

// And another: figures of eight that stop at their middle, looking to one side and the other.
double eight_at(double t) {
    const double s = std::max(0.0, t - kRest - 1.5), T = 9 / speed, n = std::floor(s / T);
    return 2 * kPi * (n + ease((s / T - n) / 0.8));
}
Vec3 eight(double t) {
    const double a = eight_at(t), up = ease((t - kRest) / 2.5);
    return { 2.7 * (1 - std::cos(a)), 1.4 * std::sin(2 * a), -0.05 - 0.95 * up - 0.3 * (1 - std::cos(a)) * up };
}
double nose_eight(double t) { return 0.9 * std::sin(0.45 * std::max(0.0, t - kRest - 1.5)) * ease((t - kRest - 1) / 5); }

// And one that mostly stands in the air: a metre and a half on, eight seconds there, and on again.
Vec3 stands(double t) {
    const double s = std::max(0.0, t - kRest - 2), up = ease((t - kRest) / 2.5), n = std::floor(s / 10);
    return { 1.5 * (n + ease((s - 10 * n) / 2)) * (t < kRest + 22 ? 1 : 0) + (t < kRest + 22 ? 0 : 3.0), 0.02 * std::sin(1.1 * s) * up, -0.05 - 1.1 * up };
}
double nose_stands(double t) { return 0.05 * std::sin(0.6 * std::max(0.0, t - kRest)); }

// A picture of it, each pixel the middle of four: what is finer than a pixel would flicker.
void shoot_room(const Box& box, double t, int seed, std::vector<uint8_t>* g) {
    static const Lens L = Lens::fisheye_hfov(kW, kH, 127);
    g->resize((size_t)kW * kH);
    for (int y = 0; y < kH; y++) {
        const Pose p = truth(t + ((double)y / kH - 0.5) * VioConfig().readout_s);
        for (int x = 0; x < kW; x++) {
            double v = 0;
            for (int k = 0; k < 4; k++) v += box.shade(p.p, rotate(p.q, L.ray(x + (k & 1) * 0.5 - 0.25, y + (k >> 1) * 0.5 - 0.25)));
            v = v / 4 + ((int)(ar_field::hash(x, y, seed) & 7) - 3.5);
            (*g)[(size_t)y * kW + x] = (uint8_t)std::min(255.0, std::max(0.0, v));
        }
    }
}

struct Seen {
    std::vector<double> off[3];     // a gate's place 3, 5 and 10 s after it was put up, m
    double up5 = 0, end = 0, high = 0;
    int seen = 0, known = 0, gates = 0, in_wall = 0, again = 0;
    double late_high = 0, late_off = 0;   // how far off its height and its place are, once it has been round a few times
};
constexpr double kAfter[3] = { 3, 5, 10 };

double at(std::vector<double> v, double q) {
    if (v.empty()) return 1e9;
    const size_t k = std::min(v.size() - 1, (size_t)(q * v.size()));
    std::nth_element(v.begin(), v.begin() + k, v.end());
    return v[k];
}

Seen fly(const Box& box, GameId game, double until, int every) {
    Session s;
    SessionConfig c;
    c.lens = Lens::fisheye_hfov(kW, kH, 127);
    c.pose.tilt_deg = kTilt + 2;
    s.configure(c);
    s.set_by_picture(0, true);
    Extras x;
    x.game = game;
    x.indoor = true;
    x.room_m = 6;
    s.set_extras(x);
    Seen o;
    Quad q{ &s };
    VioFlight eye;
    std::vector<uint8_t> grey;
    std::vector<Pose> is, says;
    Vec3 last{ 1e9, 0, 0 };
    Scene scene;
    for (int i = 0; i / 60.0 < until; i++) {
        const double t = i / 60.0;
        q.until(t);
        s.set_armed(t, t >= 3);
        if (i % every == 0) {
            shoot_room(box, t, i, &grey);
            VioFeed f;
            s.take_feed(t, &f);
            f.lens_known = true;
            const VioFlight::Out r = eye.step(f, grey.data(), nullptr, kW, kH, Lens::fisheye_hfov(kW, kH, 127), t);
            s.vio(r.s, r.flight);
        }
        s.frame(t, &scene);
        const Pose p = s.pose(t), r = truth(t);
        is.push_back(r);
        says.push_back(p);
        if (t < kRest + 2) continue;
        o.seen++;
        o.known += p.pos;
        if (!p.pos) continue;
        o.end = std::hypot(p.p.x - r.p.x, p.p.y - r.p.y);
        o.high = std::max(o.high, std::fabs(p.p.z - r.p.z));
        if (t > until - 15) { o.late_high = std::max(o.late_high, std::fabs(p.p.z - r.p.z)); o.late_off = std::max(o.late_off, o.end); }
        o.again = eye.vio().known_again();
        Vec3 to[2];
        const Game* g = s.games().game();
        const int n = g->targets(to, 2);
        if (!n || norm(to[n - 1] - last) < 1e-9) continue;
        last = to[n - 1];
        // Where in the room that gate is seen.
        const Vec3 w = r.p + rotate(r.q, rotate(motion::qconj(p.q), last - p.p));
        o.gates++;
        o.in_wall += w.x < Box::kX0 + Room::kRadiusM || w.x > Box::kX1 - Room::kRadiusM || std::fabs(w.y) > Box::kY - Room::kRadiusM ||
                     -w.z < Room::kRadiusM - 0.2 || -w.z > Box::kH - Room::kRadiusM + 0.2;
    }
    // A gate put up 4 m ahead, and by how much it has moved about the room when it is looked at later.
    for (size_t i = (size_t)((kRest + 4) * 60); i < is.size(); i += 6)
        for (int k = 0; k < 3; k++) {
            const size_t j = i + (size_t)(kAfter[k] * 60);
            if (j >= is.size() || !says[i].pos || !says[j].pos) continue;
            const double h = way.nose(i / 60.0);
            const Vec3 real = is[i].p + Vec3{ std::cos(h) * 4, std::sin(h) * 4, 0 };
            const Vec3 put = says[i].p + rotate(says[i].q, rotate(motion::qconj(is[i].q), real - is[i].p));
            const Vec3 now = is[j].p + rotate(is[j].q, rotate(motion::qconj(says[j].q), put - says[j].p));
            o.off[k].push_back(norm(now - real));
        }
    return o;
}

void say(const char* what, const Seen& o) {
    std::printf("  %s: a gate is off by %.2f m after 3 s, %.2f after 5, %.2f after 10 (worst tenth %.2f, %.2f, %.2f); place off %.2f m at the end, height %.2f at the worst; known %d of %d; %d gates, %d in a wall\n",
                what, at(o.off[0], .5), at(o.off[1], .5), at(o.off[2], .5), at(o.off[0], .9), at(o.off[1], .9), at(o.off[2], .9), o.end, o.high, o.known, o.seen, o.gates, o.in_wall);
}

}  // namespace

// All of it, or one part: rules, round, eight, stands, back.
int main(int argc, char** argv) {
    const std::string only = argc > 1 ? argv[1] : "";
    auto part = [&](const char* p) { return only.empty() || only == p; };
    if (part("rules")) { popup(); runner(); wandered(); }
    const Box box;
    // As the recorded flights' flight controllers answered, and shook.
    answers = 50;
    shake = 4;
    for (const Way& w : { Way{ round_room, nose_room }, Way{ eight, nose_eight } })
        for (GameId g : { GameId::kPopup, GameId::kRunner }) {
            way = w;
            const bool round = w.place == round_room;
            if (round != (g == GameId::kPopup) || !part(round ? "round" : "eight")) continue;   // (each way once: it is slow)
            const Seen o = fly(box, g, 26, 4);
            say(round ? "round and round, Pop-up Gates" : "figures of eight, Sky Runner", o);
            CHECK(o.known > o.seen * 0.95 && o.gates > 0 && o.in_wall == 0);
            CHECK(at(o.off[1], .5) < 0.6 && at(o.off[1], .9) < 1.2);
        }
    if (part("stands")) {   // Standing still in the air it stays where it is: nothing there tells the picture how far anything is.
        way = { stands, nose_stands };
        const Seen o = fly(box, GameId::kPopup, 25, 4);
        say("standing in the air", o);
        CHECK(o.known > o.seen * 0.95);
        CHECK(at(o.off[1], .5) < 0.5 && at(o.off[1], .9) < 1.0 && o.end < 1.0);
    }
    if (part("back")) {   // Round the room time and again: it knows the corners it saw before, and does not wander on.
        way = { round_room, nose_room };
        const Seen o = fly(box, GameId::kPopup, 48, 4);
        say("round and round for long", o);
        std::printf("  put right by corners it knew %d times; in the last 15 s its height is off by %.2f m at the most, its place by %.2f\n", o.again, o.late_high, o.late_off);
        CHECK(o.again > 20 && o.late_high < 0.4 && o.late_off < 0.8);
    }
    std::printf(fails ? "%d failed\n" : "ar_indoor_test: all passed\n", fails);
    return fails != 0;
}
