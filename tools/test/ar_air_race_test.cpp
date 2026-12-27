// Host test of Air Race (ar/air_race): how a quad's bank is measured, at 90 degrees too and
// whatever its nose does; what a gate gives for it; which gates are passed; where they are put up;
// and races flown whole by the made-up pilot, well and badly.
#include <cstdio>
#include <cstring>
#include <memory>

#include "ar/session.hpp"
#include "tools/test/ar_pilot.hpp"

using namespace ar;
using ar_pilot::Pilot;

static int fails = 0;
#define CHECK(x) do { if (!(x)) { if (fails < 40) std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)

static Vec3 dir(double deg) { return { std::cos(deg * kDeg), std::sin(deg * kDeg), 0 }; }
static double apart(double a, double b) { return std::fabs(std::remainder(a - b, 360.0)); }

static void bank() {
    double b = 0;
    for (double h : { 0.0, 77.0, 180.0, 301.0 })
        for (int roll = -180; roll <= 180; roll += 10)
            for (int pitch = -80; pitch <= 80; pitch += 10) {
                // Its nose the way it flies: the roll, however far down the nose is.
                CHECK(bank_about(from_euler(roll, pitch, h), dir(h), &b) && apart(b, roll) < 1e-6);
                // Leaned forward and then rolled about the way it flies: what it was rolled by.
                const Quat q = motion::qmul(from_euler(0, 0, h), motion::qmul(axis_angle(1, 0, 0, roll * kDeg), axis_angle(0, 1, 0, pitch * kDeg)));
                CHECK(bank_about(q, dir(h), &b) && apart(b, roll) < 1e-6);
            }
    // Right side down is right.
    const Vec3 up = rotate(from_euler(90, 0, 0), { 0, 0, -1 });
    CHECK(up.y > 0.999 && bank_about(from_euler(90, 0, 0), dir(0), &b) && std::fabs(b - 90) < 1e-9);
    CHECK(bank_about(from_euler(-90, 0, 0), dir(0), &b) && std::fabs(b + 90) < 1e-9);
    // At 90 degrees nothing jumps as the nose goes through level, up, down or to the side.
    for (double r : { 90.0, -90.0 })
        for (int yaw = -20; yaw <= 20; yaw += 5)
            for (int pitch = -40; pitch <= 40; pitch += 5) {
                double c = 0;
                CHECK(bank_about(from_euler(r, pitch, yaw), dir(0), &b) && bank_about(from_euler(r, pitch + 1, yaw), dir(0), &c));
                CHECK(apart(b, r) < 7.5 && apart(b, c) < 0.5);
            }
    CHECK(!bank_about(from_euler(0, 0, 175), dir(0), &b));   // backwards
}

static void points() {
    for (int most : { 100, 150, 200, 300 }) {
        CHECK(AirRace::score_of(most, 0) == most && AirRace::score_of(most, 10) == most && AirRace::score_of(most, -10) == most);
        CHECK(AirRace::score_of(most, 45) == 0 && AirRace::score_of(most, -46) == 0 && AirRace::score_of(most, 180) == 0);
        for (int d = 10; d < 45; d++) CHECK(AirRace::score_of(most, d + 1) <= AirRace::score_of(most, d) && AirRace::score_of(most, d) == AirRace::score_of(most, -d));
    }
    CHECK(AirRace::score_of(300, 27.5) == 150 && AirRace::score_of(300, 30) == 130 && AirRace::score_of(150, 20) == 105);
    CHECK(AirRace::score_of(300, NAN) == 0);
    CHECK(AirRace::score_of(400, 20, 20, 60) == 400 && AirRace::score_of(400, 40, 20, 60) == 200 && AirRace::score_of(400, 60, 20, 60) == 0);
}

static AirRace::Gate gate(AirRace::Move m, int side = 0) { AirRace::Gate g; g.move = m; g.side = side; return g; }

// How a quad is held against each kind of gate, whatever way it flies.
static void holds() {
    double a = 0, off = 0;
    for (double h : { 0.0, 77.0, 180.0, 301.0 }) {
        auto turned = [&](double roll, double pitch, double nose) { return motion::qmul(from_euler(roll, pitch, h), axis_angle(0, 0, 1, nose * kDeg)); };
        for (double lean : { 0.0, -20.0, -40.0 })
            for (int nose = -180; nose <= 180; nose += 15) {
                // Turned about its own upright, leaned as it flies: where the nose is, all but what the lean makes of it.
                const double slack = lean < -30 ? 9 : 2.5;
                CHECK(AirRace::held(gate(AirRace::kBackward), turned(0, lean, nose), dir(h), &a, &off) && std::fabs(off - (std::abs(nose) - 180)) < slack && apart(a, nose) < slack);
                for (int side : { -1, 1 }) CHECK(AirRace::held(gate(AirRace::kSideways, side), turned(0, lean, nose), dir(h), &a, &off) && apart(off * side, nose - 90 * side) < slack);
            }
        // Left is not right, forward is neither.
        CHECK(AirRace::held(gate(AirRace::kSideways, -1), turned(0, -20, -90), dir(h), &a, &off) && std::fabs(off) < 1);
        CHECK(AirRace::held(gate(AirRace::kSideways, -1), turned(0, -20, 90), dir(h), &a, &off) && std::fabs(off) > 170);
        CHECK(AirRace::held(gate(AirRace::kSideways, 1), turned(0, -20, 0), dir(h), &a, &off) && off < -89);
        // Tail first in the middle of a flip, or on its back: not flown backward.
        CHECK(AirRace::held(gate(AirRace::kBackward), turned(0, 180, 0), dir(h), &a, &off) && !AirRace::score_of(400, off, 20, 60));
        CHECK(AirRace::held(gate(AirRace::kBackward), turned(100, 0, 180), dir(h), &a, &off) && !AirRace::score_of(400, off, 20, 60));
        // On its back by a roll to either side, or by half a flip, and however the nose hangs.
        for (double pitch : { 0.0, -20.0, 30.0 })
            for (int roll = -180; roll <= 180; roll += 10)
                CHECK(AirRace::held(gate(AirRace::kUpsideDown), turned(roll, pitch, 0), dir(h), &a, &off) && off <= 0 && std::fabs(off - (std::abs(roll) - 180)) < 5);
        CHECK(AirRace::held(gate(AirRace::kUpsideDown), turned(0, 170, 0), dir(h), &a, &off) && std::fabs(off) < 1);
        CHECK(!AirRace::held(gate(AirRace::kUpsideDown), turned(0, 88, 0), dir(h), &a, &off));
    }
}

struct Fly {
    Field f;
    Games gs;
    double t = 0;
    Quat cam = camera_mount(25);
    Fly(uint32_t seed, double radius = 120) {
        f.known = true;
        f.radius = radius;
        f.limit = 120;
        gs.set(GameId::kAirRace, seed);
    }
    AirRace& g() { return static_cast<AirRace&>(*gs.game()); }
    void at(const Vec3& p, const Vec3& v, const Quat& body, double dt) {
        Pose o;
        o.q = motion::qmul(body, cam);
        o.p = p;
        o.v = v;
        o.att = o.north = o.pos = true;
        t += dt;
        g().step(t, o, f);
    }
    void start() { for (int i = 0; i < 3; i++) at({ 0, 0, -10 }, { 8, 0, 0 }, Quat(), 0.05); }
    // Through a gate from just before it to just after, banked so before and so after, coming in
    // askew by so many degrees; across, up: beside its middle.
    void as_asked(int i, double off = 0, double pitch = -20) {
        const AirRace::Gate q = g().gate(i);
        const double h = q.heading / kDeg, a = q.ask() + off * (q.side ? q.side : 1);
        const Vec3 n = dir(h);
        const Quat b = q.spun() ? motion::qmul(from_euler(0, pitch, h), axis_angle(0, 0, 1, a * kDeg)) : from_euler(a, pitch, h);
        at(q.c - n, n * 12, b, 1);
        at(q.c + n, n * 12, b, 0.1);
    }
    void pass(int i, double b0, double b1, double pitch = -20, double askew = 0, double across = 0, double up = 0, double from = -1, double to = 1) {
        const AirRace::Gate q = g().gate(i);
        const double h = q.heading / kDeg + askew;
        const Vec3 n = dir(h), c = q.c + q.right() * across - Vec3{ 0, 0, up };
        at(c + n * from, n * 12, from_euler(b0, pitch, h), 1);   // (a second on: no path flown from the one before)
        at(c + n * to, n * 12, from_euler(b1, pitch, h), 0.1);
    }
};

static GameText say(const Game& g, double t) { GameText x; g.text(t, true, &x); return x; }

static void passes() {
    // Every angle, each side, and every amount off it: what is asked for, and never the other side.
    int seen[AirRace::kMoves][2] = {};
    for (uint32_t seed = 1; seed <= 60; seed++) {
        Fly w(seed);
        if (seed % 2) { w.cam = camera_mount(10.6, 3, -2); w.f.body_from_cam = w.cam; }   // the quad's bank, however the camera sits on it
        w.start();
        AirRace& g = w.g();
        CHECK(g.state() == AirRace::kRun && g.count() == AirRace::kAhead);
        int sum = 0, all = 0, n[AirRace::kMoves] = {};
        bool was = false;
        for (int k = 0; k < AirRace::kGates; k++) {
            CHECK(g.done() == k && g.count() > 0);
            if (!g.count()) return;
            const AirRace::Gate q = g.gate(0);
            const bool hard = q.move >= AirRace::kBank90, sided = q.move == AirRace::kBank45 || q.move == AirRace::kBank90 || q.move == AirRace::kSideways;
            if (!k) CHECK(q.move == AirRace::kLevel);
            CHECK(!(hard && was));
            was = hard;
            n[q.move]++;
            CHECK((q.side != 0) == sided && q.most == AirRace::points_for(q.move));
            seen[q.move][q.side > 0]++;
            static const double kOff[] = { 0, 6, -9, 15, -20, 27.5, -30, 44, -60 };
            const bool other = sided && k % 4 == 3;   // as far, but to the other side
            double off = other ? -2 * std::fabs(q.ask()) : kOff[(k + seed) % 9];
            w.as_asked(0, off, q.spun() ? 0 : -10.0 * (k % 5));
            if (q.move == AirRace::kUpsideDown || q.move == AirRace::kBackward) off = -std::fabs(off);   // no too far there
            const int got = g.result(k).got;
            // (upside down it is seen along the way it flies: the nose down makes a little of the angle)
            const double slack = q.move == AirRace::kUpsideDown ? 13 : 1e-6;
            CHECK(got <= AirRace::score_of(q.most, std::max(0.0, std::fabs(off) - slack), q.full(), q.none()) && got >= AirRace::score_of(q.most, std::fabs(off) + slack, q.full(), q.none()));
            CHECK(apart(g.off(), off) < slack + 1e-6);
            if (other) CHECK(got == 0 && !std::strcmp(g.said(), "WRONG SIDE"));
            if (off == 0) CHECK(got == q.most && !std::strcmp(g.said(), "FULL POINTS"));
            sum += got;
            all += q.most;
        }
        CHECK(n[AirRace::kLevel] == 2 && n[AirRace::kBank45] == 4 && n[AirRace::kBank90] == 2 && n[AirRace::kSideways] == 2 && n[AirRace::kUpsideDown] == 1 && n[AirRace::kBackward] == 1);
        CHECK(all == 2600 && g.most() == 2600 && g.score() == sum && g.best() == sum);
        CHECK(g.state() == AirRace::kOver && !g.count() && std::strstr(say(g, w.t).title, " OF 2600"));
        // The next starts by itself, its angles in another order, the best kept.
        w.at({ 0, 0, -10 }, { 8, 0, 0 }, Quat(), Game::kAgainS + 0.5);
        CHECK(g.state() == AirRace::kRun && g.done() == 0 && g.score() == 0 && g.best() == sum);
    }
    for (AirRace::Move m : { AirRace::kBank45, AirRace::kBank90, AirRace::kSideways }) CHECK(seen[m][0] > 25 && seen[m][1] > 25);

    // Rolling as it goes through: the bank as it crossed, between the two pictures.
    Fly r(3);
    r.start();
    r.pass(0, -10, 30, -20, 0, 0, 0, -1, 3);    // a quarter of the way: level
    CHECK(std::fabs(r.g().off()) < 0.01 && r.g().result(0).got == 100);
    // Coming in askew, leaned as it flies: no fault of the bank's.
    Fly a(4);
    a.start();
    a.pass(0, 0, 0, -35, 25);
    CHECK(a.g().result(0).got == 100);
    // Far askew, in a turn: still counted about the way it flies.
    Fly h(7);
    h.start();
    for (int k = 0; k < AirRace::kGates; k++) {
        const AirRace::Gate q = h.g().gate(0);
        if (q.spun()) { h.as_asked(0); continue; }
        h.pass(0, q.ask(), q.ask(), -30, k % 2 ? 70 : -70, 0, 0, -0.5, 0.5);
        CHECK(h.g().result(k).got == q.most && std::fabs(h.g().off()) < 1e-6);
    }
    // One that is flown through blind is wider to hit.
    for (uint32_t seed = 1; seed < 9; seed++) {
        Fly b(seed);
        b.start();
        while (b.g().count()) {
            const AirRace::Gate q = b.g().gate(0);
            const int k = b.g().done();
            b.pass(0, 0, 0, 0, 0, 5.5);
            CHECK((b.g().done() == k + 1) == q.spun());
            if (b.g().done() == k) b.as_asked(0);
        }
    }
    // Backwards through it, beside it, over it and a jump past it: not through.
    for (int k = 0; k < 4; k++) {
        Fly b(5);
        b.start();
        AirRace& g = b.g();
        const AirRace::Gate q = g.gate(0);
        if (k == 0) b.pass(0, 0, 0, 0, 180);
        if (k == 1) b.pass(0, 0, 0, 0, 0, 4.6);
        if (k == 2) b.pass(0, 0, 0, 0, 0, 0, 4.6);
        if (k == 3) { b.at(q.c - q.normal() * 1, q.normal() * 12, Quat(), 1); b.at(q.c + q.normal() * 1, q.normal() * 12, Quat(), 0.5); }
        CHECK(g.score() == 0 && g.done() == 0);
        // Farther on, past it: missed, and the next is the one to fly to.
        b.at(q.c + q.normal() * 6 + q.right() * 7, q.normal() * 12, Quat(), 1);
        CHECK(g.done() == 1 && g.result(0).missed && g.result(0).got == 0 && g.count() == AirRace::kAhead && !std::strcmp(say(g, b.t).flash, "MISSED"));
    }
    // Through the second: the first is missed, and this one counts.
    Fly s(6);
    s.start();
    s.as_asked(1);
    CHECK(s.g().done() == 2 && s.g().result(0).missed && s.g().result(1).got == s.g().result(1).most);
    // Not flown to: missed, and the rest comes up from where the quad is.
    const int done = s.g().done();
    for (int i = 0; i < 450; i++) s.at({ 0, 30, -10 }, { 0, 0, 0 }, Quat(), 0.05);
    CHECK(s.g().done() == done + 1 && s.g().count() == AirRace::kAhead);
}

static void where() {
    int turns = 0, with = 0;
    double least = 1e9, most = 0;
    for (uint32_t seed = 1; seed <= 200; seed++) {
        Fly w(seed, seed % 3 == 0 ? 60 : seed % 3 == 1 ? 90 : 120);
        w.f.limit = seed % 4 ? 120 : 30;
        w.start();
        AirRace& g = w.g();
        for (int k = 0; k < AirRace::kGates && g.count(); k++) {
            for (int i = 0; i < g.count(); i++) {
                const AirRace::Gate& q = g.gate(i);
                const double h = -q.c.z;
                CHECK(w.f.inside(q.c, AirRace::kRadiusM) && w.f.out(q.c) >= AirRace::kHomeM);
                CHECK(h - AirRace::kRadiusM >= (w.f.limit > 100 ? AirRace::kLowM : 3) - 1e-6 && h + AirRace::kRadiusM <= w.f.top() + 1e-6);
                if (q.move == AirRace::kUpsideDown) CHECK(h - AirRace::kRadiusM >= AirRace::kLowOverM - 1e-6);
                if (q.move == AirRace::kBank90) CHECK(h - AirRace::kRadiusM >= AirRace::kLow90M - 1e-6);
                if (!i) continue;
                const AirRace::Gate& p = g.gate(i - 1);
                const double d = std::hypot(q.c.x - p.c.x, q.c.y - p.c.y), turn = std::remainder(q.heading - p.heading, 2 * kPi);
                least = std::min(least, d);
                most = std::max(most, d);
                CHECK(d > 10 && d < 70);
                if (p.move == AirRace::kUpsideDown) CHECK(-p.c.z - h > 1.5 || h - AirRace::kRadiusM < AirRace::kLowM + 0.1);   // lower, or as low as any
                if (p.side) { turns++; with += turn * p.side > 0; }
            }
            w.as_asked(0);
        }
        CHECK(g.done() == AirRace::kGates);
    }
    std::printf("gates %.0f to %.0f m apart; %d of %d turns to the side of the bank\n", least, most, with, turns);
    CHECK(with > turns * 95 / 100);
    // In Angle mode, and under a low ceiling, nothing is asked for that cannot be flown.
    for (int k = 0; k < 2; k++) {
        Fly w(9 + k);
        if (k) w.f.limit = 17; else w.f.angle_mode = true;
        w.start();
        while (w.g().count()) { const AirRace::Gate q = w.g().gate(0); CHECK(q.move != AirRace::kBank90 && q.move != AirRace::kUpsideDown); w.as_asked(0); }
        CHECK(w.g().done() == AirRace::kGates && w.g().most() == 2150 && w.g().score() == 2150);
    }
}

// What a gate costs a real quad: 12 m/s, rolling 500 degrees a second, there a tenth of a second
// before the gate and until as long after it, pushing 1.2 g all along, then back and up with 2.5.
// Over ground that rises they rise with it; under a low ceiling none over it asks for 90 degrees; over ground
// that falls away they are where they were.
static void uphill() {
    int high = 0, tight = 0, over = 0;
    for (uint32_t seed = 1; seed <= 60; seed++) {
        Fly w(seed);
        w.f.ground = { true, 0, -0.2, 0, 0, 0 };   // up to the north, 1 in 5
        if (seed % 3 == 0) w.f.limit = 27;
        w.start();
        AirRace& g = w.g();
        CHECK(g.count() > 0);
        // All of a race, each gate as it is put up, by the ground as it was known then.
        auto look = [&](const AirRace::Gate& q) {
            const double rise = w.f.rise(q.c), under = -q.c.z - AirRace::kRadiusM - rise;
            CHECK(-q.c.z - AirRace::kRadiusM >= (seed % 3 ? AirRace::kLowM : 3) - 1e-6);
            if (q.move == AirRace::kUpsideDown) { CHECK(under >= AirRace::kLowOverM - 1e-6); over += rise > 5; }
            else if (seed % 3) { CHECK(under >= AirRace::kLowM - 1e-6); high += rise > 5; }
            else if (q.move == AirRace::kBank90) CHECK(under >= AirRace::kLow90M - 1e-6);
            else tight += under < AirRace::kLow90M;
        };
        for (int i = 0; i < g.count(); i++) look(g.gate(i));
        for (int k = 0; k < AirRace::kGates && g.count() > 0; k++) {
            const int had = g.count();
            const Vec3 at = g.gate(had - 1).c;   // (it is known 60 m about here)
            w.f.ground = { true, -0.2 * at.x, -0.2, 0, at.x, at.y };
            w.as_asked(0);
            for (int i = had - 1; i < g.count(); i++) look(g.gate(i));
        }
        Fly a(seed), b(seed);
        b.f.ground = { true, 6, 0, 0, 0, 0 };
        a.start();
        b.start();
        CHECK(a.g().count() == b.g().count());
        for (int i = 0; i < a.g().count(); i++) CHECK(norm(a.g().gate(i).c - b.g().gate(i).c) < 1e-9);
    }
    CHECK(high > 10 && over > 5);
    std::printf("  uphill: %d gates over ground more than 5 m up and %d upside down, %d with little room under a low ceiling\n", high, over, tight);
}

static void flyable() {
    for (int deg : { 45, 90 })
        for (double v0 : { 8.0, 12.0, 18.0 }) {
            const double dt = 0.001, rate = 500, hold = 0.1, t0 = -(hold + deg / rate), g = 9.81;
            Vec3 p, v{ v0, 0, 0 };
            double low = 0, at_side = 0, at_down = 0, turned = 0;
            for (double t = t0; t < 1.5; t += dt) {
                const double b = std::max(0.0, std::min({ (double)deg, (t - t0) * rate, deg - (t - hold) * rate })) * kDeg;
                const double push = (b > 0 ? 1.2 : v.z > 0 ? 2.5 : 1.0) * g;
                v = v + Vec3{ 0, push * std::sin(b), g - push * std::cos(b) } * dt;
                p = p + v * dt;
                if (std::fabs(t) < dt) { at_side = p.y; at_down = p.z; }
                low = std::max(low, p.z);
                turned = std::atan2(v.y, v.x) / kDeg;
            }
            std::printf("%d degrees at %.0f m/s: at the gate %.1f m aside and %.1f down, %.1f down at the lowest, turned %.0f degrees\n", deg, v0, at_side, at_down, low, turned);
            CHECK(at_side < AirRace::kRadiusM - 1 && at_down < AirRace::kRadiusM - 1);
            CHECK(low < 2);   // of at least kLow90M under the gate
            CHECK(turned > (deg == 90 ? 15 : 5));
        }
    // Over on its back at the gate and round again the same way back, 0.3 g kept up, then 2.5 to pull out.
    for (double rate : { 400.0, 600.0, 800.0 }) {
        const double dt = 0.001, hold = 0.1, t0 = -(hold + 180 / rate), g = 9.81;
        double z = 0, v = 0, low = 0, there = 0;
        for (double t = t0; t < 4; t += dt) {
            const double b = std::max(0.0, std::min({ 180.0, (t - t0) * rate, 180 - (t - hold) * rate }));
            v += (g - (b > 0 ? 0.3 : v > 0 ? 2.5 : 1.0) * g * std::cos(b * kDeg)) * dt;
            z += v * dt;
            if (std::fabs(t) < dt) there = z;
            low = std::max(low, z);
        }
        std::printf("upside down at %.0f degrees a second: %.1f m down at the gate, %.1f at the lowest\n", rate, there, low);
        CHECK(there < AirRace::kRadiusM && low < AirRace::kLowOverM + AirRace::kRadiusM - 3);
    }
}

// Whole races, through the session, as the goggles see them.
static void session() {
    struct Way { const char* name; double off; bool level; };
    for (const Way& w : { Way{ "as asked", 0, false }, Way{ "20 degrees short or over", 20, false }, Way{ "never banked", 0, true } }) {
        Session s;
        SessionConfig c;
        c.lens = Lens::fisheye_hfov(1920, 1080, 127);
        c.pose.tilt_deg = 10.6;
        s.configure(c);
        s.set_layers(false, false, false);
        Extras x;
        x.game = GameId::kAirRace;
        s.set_extras(x);
        Pilot q;
        q.tilt = 10.6;
        Scene scene;
        auto step = [&] { q.feed(s); s.frame(q.t, &scene); };
        for (int i = 0; i < 300; i++) { q.to({}, 1, true); step(); }
        CHECK(std::strstr(scene.game.sub, "TAKE OFF"));
        s.set_armed(q.t, true);
        while (-q.p.z < 9) { q.to({ 0, 0, -10 }, 5); step(); }
        const AirRace& g = *static_cast<const AirRace*>(s.games().game());
        size_t most = 0;
        bool names = false, sizes = false;
        while (g.state() != AirRace::kOver && q.t < 200) {
            if (w.level) q.bank = q.spin = 0; else ar_pilot::bank_for(q, g, w.off);
            Vec3 to;
            if (g.targets(&to, 1)) q.to(to, 12); else q.to({ 0, 0, -12 }, 12);
            step();
            most = std::max(most, (size_t)scene.mesh.vertices());
            for (int i = 0; i < scene.labels; i++) {
                names |= !std::strcmp(scene.label[i].text, "LEFT 90\xC2\xB0") || !std::strcmp(scene.label[i].text, "RIGHT 90\xC2\xB0");
                sizes |= !std::strcmp(scene.label[i].text, "250") && scene.label[i].size > 40;
            }
        }
        std::printf("%s: %d of %d in %.0f s, %zu vertices at most\n", w.name, g.score(), g.most(), q.t, most);
        CHECK(g.done() == AirRace::kGates && g.most() == 2600 && names && sizes && most < 20000);   // (AR Gates' own: 25176)
        for (int i = 0; i < g.done(); i++) CHECK(!g.result(i).missed);
        if (w.level) CHECK(g.score() >= 200 && g.score() < 400);
        else if (w.off) CHECK(g.score() > 1700 && g.score() < 2300);
        else CHECK(g.score() == 2600);
        CHECK(std::strstr(scene.game.title, "SCORE ") && std::strstr(scene.game.title, " OF 2600") && std::strstr(scene.game.sub, "12 OF 12 GATES") && std::strstr(scene.game.sub, "TIME "));
        // Landed halfway through the next: what it came to.
        for (double t1 = q.t + 25; q.t < t1;) { ar_pilot::fly_game(q, s, 12); step(); }
        CHECK(g.done() > 0 && g.done() < AirRace::kGates);
        s.set_armed(q.t, false);
        for (int i = 0; i < 200; i++) { q.to(q.p, 1, true); step(); }
        CHECK(std::strstr(scene.game.title, "SCORE ") && std::strstr(scene.game.sub, " OF 12 GATES") && !std::strstr(scene.game.sub, "NEXT IN"));
        CHECK(!scene.labels);
    }
}

// Flown tail first for long, straight and fast, by the tracker's own course check too: north stays where it is.
static void long_backward() {
    for (bool compass : { true, false })
        for (double from : { 0.0, 8.0 }) {   // (the first gates of a race, forward, take as long)
            Session s;
            SessionConfig c;
            c.lens = Lens::fisheye_hfov(1920, 1080, 127);
            c.pose.tilt_deg = 10.6;
            c.pose.heading_from_course = !compass;
            s.configure(c);
            Extras x;
            x.game = GameId::kAirRace;
            s.set_extras(x);
            Pilot q;
            q.tilt = 10.6;
            Scene scene;
            auto step = [&] { q.feed(s); s.frame(q.t, &scene); };
            for (int i = 0; i < 300; i++) { q.to({}, 1, true); step(); }
            s.set_armed(q.t, true);
            while (-q.p.z < 9) { q.to({ 0, 0, -10 }, 5); step(); }
            double worst = 0, t0 = q.t;
            auto off = [&] {
                const Vec3 a = rotate(q.pose().q, { 1, 0, 0 }), b = rotate(s.pose(q.t).q, { 1, 0, 0 });
                return apart(std::atan2(a.y, a.x) / kDeg, std::atan2(b.y, b.x) / kDeg);
            };
            while (q.t < t0 + from) { q.steer({ 12, 0, 0 }); step(); }
            const double before = off();
            const Vec3 way = Vec3{ q.v.x, q.v.y, 0 } * (12 / std::max(1.0, std::hypot(q.v.x, q.v.y)));
            for (t0 = q.t; q.t < t0 + 5; step()) { q.spin = 180; q.steer(from ? way : Vec3{ 12, 0, 0 }); if (q.t > t0 + 1) worst = std::max(worst, off()); }
            std::printf("backward for 5 s, %s, %.0f s after take-off: north %.0f degrees off before, %.0f at most in it\n", compass ? "with a compass" : "without", from, before, worst);
            if (from || compass) CHECK(worst < 15);   // (without a compass and never flown forward, there is no telling)
        }
}

int main() {
    bank();
    points();
    holds();
    passes();
    where();
    uphill();
    flyable();
    session();
    long_backward();
    std::printf(fails ? "%d failed\n" : "ar_air_race_test: all passed\n", fails);
    return fails ? 1 : 0;
}
