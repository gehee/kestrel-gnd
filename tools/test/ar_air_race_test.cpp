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
            }
        // How far the nose is up or down makes no difference to what a bank is worth.
        for (AirRace::Move m : { AirRace::kLevel, AirRace::kBank45, AirRace::kBank90 })
            for (int side : { -1, 1 })
                for (int wrong : { 0, 20, 30 })
                    for (int pitch = -70; pitch <= 70; pitch += 10) {
                        const AirRace::Gate g = gate(m, m == AirRace::kLevel ? 0 : side);
                        CHECK(AirRace::held(g, from_euler(g.ask() + wrong * side, pitch, h), dir(h), &a, &off) && std::fabs(std::fabs(off) - wrong) < 1e-6);
                        CHECK(AirRace::score_of(250, off) == AirRace::score_of(250, wrong));
                    }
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
    Fly(uint32_t seed, double radius = 120, AirRace::Level level = AirRace::kHard) {
        f.known = true;
        f.radius = radius;
        f.limit = 120;
        gs.set(GameId::kAirRace, seed);
        g().set_level(0, level);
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
            const bool hard = q.move >= AirRace::kBank90, sided = q.move == AirRace::kBank45 || q.move == AirRace::kBank90;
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
        CHECK(n[AirRace::kLevel] == 2 && n[AirRace::kBank45] == 5 && n[AirRace::kBank90] == 3 && n[AirRace::kUpsideDown] == 1 && n[AirRace::kBackward] == 1);
        CHECK(all == 2500 && g.most() == 2500 && g.score() == sum && g.best() == sum);
        CHECK(g.state() == AirRace::kOver && !g.count() && std::strstr(say(g, w.t).title, " OF 2500"));
        // The next starts by itself, its angles in another order, the best kept.
        w.at({ 0, 0, -10 }, { 8, 0, 0 }, Quat(), Game::kAgainS + 0.5);
        CHECK(g.state() == AirRace::kRun && g.done() == 0 && g.score() == 0 && g.best() == sum);
    }
    for (AirRace::Move m : { AirRace::kBank45, AirRace::kBank90 }) CHECK(seen[m][0] > 25 && seen[m][1] > 25);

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
    for (int i = 0; i < AirRace::kLateS * 20 + 50; i++) s.at({ 0, 30, -10 }, { 0, 0, 0 }, Quat(), 0.05);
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
                // (HARD's gap, the speed it is reckoned with 10 m/s or so; turned round, less of it as the crow flies)
                CHECK(d > 14 && d < 1.2 * AirRace::kFastMs * AirRace::gap_s(AirRace::kHard, p.move, q.move));
                for (int j = 0; j < i; j++) CHECK(j == i - 1 || std::hypot(q.c.x - g.gate(j).c.x, q.c.y - g.gate(j).c.y) > 30);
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
        CHECK(w.g().done() == AirRace::kGates && w.g().most() == 1950 && w.g().score() == 1950);
    }
}

// Each level asks for its own figures, and keeps its own best; another level is another race.
static void levels() {
    static const int kWant[AirRace::kLevels][AirRace::kMoves] = { { 4, 8, 0, 0, 0 }, { 3, 5, 4, 0, 0 }, { 2, 5, 3, 1, 1 } };
    static const int kMost[AirRace::kLevels] = { 1600, 2050, 2500 };
    CHECK(AirRace().level() == AirRace::kEasy);
    Fly w(11, 120, AirRace::kEasy);
    int bests[AirRace::kLevels];
    for (int l = 0; l < AirRace::kLevels; l++) {
        const AirRace::Level level = (AirRace::Level)l;
        AirRace& g = w.g();
        g.set_level(w.t, level);
        CHECK(g.level() == level && g.best() == 0 && g.best_text().empty() && g.done() == 0 && !g.count());
        w.start();
        CHECK(!std::strncmp(say(g, w.t).sub, AirRace::level_name(level), std::strlen(AirRace::level_name(level))));
        int n[AirRace::kMoves] = {};
        bool was = false;
        for (int k = 0; k < AirRace::kGates && g.count(); k++) {
            const AirRace::Move m = g.gate(0).move;
            const bool hard = m >= AirRace::kBank90;
            CHECK(!(hard && was) && (k || m == AirRace::kLevel));
            was = hard;
            n[m]++;
            w.as_asked(0, k == l ? 90 : 0);   // (one of them badly)
        }
        for (int m = 0; m < AirRace::kMoves; m++) CHECK(n[m] == kWant[l][m]);
        CHECK(g.state() == AirRace::kOver && g.most() == kMost[l] && g.score() < kMost[l] && g.best() == g.score());
        CHECK(std::strstr(say(g, w.t).sub, AirRace::level_name(level)));
        bests[l] = g.best();
    }
    for (int l = 0; l < AirRace::kLevels; l++) {
        w.g().set_level(w.t, (AirRace::Level)l);
        CHECK(w.g().best() == bests[l] && w.g().state() == AirRace::kReady);
        w.g().set_level(w.t, (AirRace::Level)l);   // (no other: nothing starts over)
    }
    w.g().set_level(w.t, AirRace::kEasy);
    w.start();
    w.as_asked(0);
    w.g().set_level(w.t, AirRace::kEasy);
    CHECK(w.g().done() == 1);
    // In Angle mode EASY is all there, MEDIUM's 90 degrees are 45.
    for (AirRace::Level l : { AirRace::kEasy, AirRace::kMedium }) {
        Fly a(5, 120, l);
        a.f.angle_mode = true;
        a.start();
        while (a.g().count()) { CHECK(a.g().gate(0).move != AirRace::kBank90); a.as_asked(0); }
        CHECK(a.g().most() == (l == AirRace::kEasy ? 1600 : 1650));
    }
}

// How far apart in metres and in seconds flown, by a pilot who turns no tighter than the quad banked 35 degrees or so does,
// on open ground and in play areas: a football pitch's, one as wide as it is long, and one hardly wide enough.
static void spaced() {
    struct Place { const char* name; double n, e; double least_s, middle_s; };
    for (const Place& a : { Place{ "open", 0, 0, 3.5, 5 }, Place{ "100 x 60 m", 100, 60, 2.8, 5 }, Place{ "80 x 80 m", 80, 80, 2.8, 5 }, Place{ "45 x 30 m", 45, 30, 1.2, 2 } }) {
        double easy = 0;
        for (int l = 0; l < AirRace::kLevels; l++) {
            std::vector<double> m, s;
            int up[AirRace::kAhead + 1] = {}, late = 0;
            for (uint32_t seed = 1; seed <= 40; seed++) {
                Fly w(seed, 120, (AirRace::Level)l);
                if (a.n > 0) {
                    Area r;
                    r.n = 4;
                    r.c[0] = { 20, -a.e / 2, -8 }; r.c[1] = { 20 + a.n, -a.e / 2, -8 }; r.c[2] = { 20 + a.n, a.e / 2, -8 }; r.c[3] = { 20, a.e / 2, -8 };
                    w.f.play.set(r);
                }
                Vec3 p{ 25, 0, -12 }, last;
                double h = 0, since = 0;
                const double v = 8.2, dt = 0.05;   // as flown on 2026-12-27
                AirRace& g = w.g();
                int done = 0;
                for (int i = 0; i < 8000 && g.state() != AirRace::kOver; i++) {
                    Vec3 to = g.count() ? g.gate(0).c : Vec3{ 20 + a.n / 2, 0, -12 };
                    if (g.count()) {   // round to its front, then through it
                        const Vec3 n = g.gate(0).normal(), d = to - p;
                        const double ahead = dot(d, n);
                        if (ahead > 0) to = to - n * (0.6 * std::min(ahead, 40.0));
                        if (ahead > 0 && ahead < 6) to = g.gate(0).c + n * 5.0;
                    }
                    const double turn = std::remainder(std::atan2(to.y - p.y, to.x - p.x) - h, 2 * kPi), most = 6.9 / v * dt;
                    h += std::min(most, std::max(-most, turn));
                    const Vec3 vel{ v * std::cos(h), v * std::sin(h), std::min(4.0, std::max(-4.0, to.z - p.z)) };
                    p = p + vel * dt;
                    const Vec3 next = g.count() ? g.gate(0).c : Vec3();
                    w.at(p, vel, from_euler(0, -15, h / kDeg), dt);
                    if (g.count()) up[g.count()]++;
                    if (g.done() == done) continue;
                    done = g.done();
                    late += g.result(done - 1).missed;
                    if (done > 1) { m.push_back(std::hypot(next.x - last.x, next.y - last.y)); s.push_back(w.t - since); }
                    last = next;
                    since = w.t;
                }
                CHECK(g.done() == AirRace::kGates);
            }
            if (s.empty()) { CHECK(false); continue; }
            std::sort(m.begin(), m.end());
            std::sort(s.begin(), s.end());
            const size_t n = s.size();
            const int all = std::max(1, up[1] + up[2] + up[3]);
            std::printf("%-11s %-6s %3.0f %3.0f %3.0f m, %4.1f %4.1f %4.1f s from gate to gate (tenth, middle, nine tenths), least %.0f m %.1f s; 1, 2, 3 up %d %d %d %%; %d of %zu missed\n", a.name, AirRace::level_name((AirRace::Level)l),
                        m[n / 10], m[n / 2], m[n * 9 / 10], s[n / 10], s[n / 2], s[n * 9 / 10], m[0], s[0], 100 * up[1] / all, 100 * up[2] / all, 100 * up[3] / all, late, n);
            CHECK(s[n / 10] > a.least_s && s[n / 2] > a.middle_s && late < (int)n / 10);
            if (!l) easy = s[n / 2];
            else if (!a.n) CHECK(s[n / 2] < easy);   // EASY has the widest
        }
    }
}

// What a gate costs a real quad: 12 m/s, rolling 500 degrees a second, there a tenth of a second
// before the gate and until as long after it, pushing 1.2 g all along, then back and up with 2.5.
// Over ground that rises they rise with it; under a low ceiling none over it asks for 90 degrees; over ground
// that falls away they are where they were.
static void uphill() {
    int high = 0, tight = 0, over = 0, lifted = 0;
    for (uint32_t seed = 1; seed <= 60; seed++) {
        Fly w(seed);
        w.f.ground = { true, 0, -0.2, 0, 0, 0 };   // up to the north, 1 in 5
        if (seed % 3 == 0) w.f.limit = 27;
        w.start();
        AirRace& g = w.g();
        CHECK(g.count() > 0);
        // All of a race, each gate as it is put up, by the ground as it was known then.
        auto look = [&](const AirRace::Gate& q, double slack = 0) {
            const double rise = w.f.rise(q.c), under = -q.c.z - AirRace::kRadiusM - rise;
            CHECK(-q.c.z - AirRace::kRadiusM >= (seed % 3 ? AirRace::kLowM : 3) - 1e-6);
            if (q.move == AirRace::kUpsideDown) { CHECK(under >= AirRace::kLowOverM - slack - 1e-6); over += rise > 5; }
            else if (seed % 3) { CHECK(under >= AirRace::kLowM - slack - 1e-6); high += rise > 5; }
            else if (q.move == AirRace::kBank90) CHECK(under >= AirRace::kLow90M - slack - 1e-6);
            else tight += under < AirRace::kLow90M;
        };
        for (int i = 0; i < g.count(); i++) look(g.gate(i));
        for (int k = 0; k < AirRace::kGates && g.count() > 0; k++) {
            // Known 60 m about the quad, 30 m before the gate: farther off they go up without, and those it finds too low are lifted.
            const Vec3 at = g.gate(0).c - g.gate(0).normal() * 30.0;
            w.f.ground = { true, -0.2 * at.x, -0.2, 0, at.x, at.y };
            const Vec3 was = g.gate(0).c;
            w.at(at, g.gate(0).normal() * 12.0, Quat(), 1);
            CHECK(std::hypot(g.gate(0).c.x - was.x, g.gate(0).c.y - was.y) < 1e-9 && g.gate(0).c.z <= was.z);
            lifted += g.gate(0).c.z < was.z - 0.4;
            for (int i = 0; i < g.count(); i++) if (w.f.ground.has(g.gate(i).c)) look(g.gate(i), 0.5);
            // Near it, it stays.
            const Vec3 now = g.gate(0).c;
            w.f.ground.z -= 5;
            w.at(now - g.gate(0).normal() * 20.0, g.gate(0).normal() * 12.0, Quat(), 1);
            CHECK(norm(g.gate(0).c - now) < 1e-9);
            w.f.ground.z += 5;
            w.as_asked(0);
        }
        Fly a(seed), b(seed);
        b.f.ground = { true, 6, 0, 0, 0, 0 };
        a.start();
        b.start();
        CHECK(a.g().count() == b.g().count());
        for (int i = 0; i < a.g().count(); i++) CHECK(norm(a.g().gate(i).c - b.g().gate(i).c) < 1e-9);
    }
    CHECK(high > 10 && over > 5 && lifted > 10);
    std::printf("  uphill: %d gates over ground more than 5 m up and %d upside down, %d with little room under a low ceiling, %d lifted\n", high, over, tight, lifted);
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
        x.race_level = AirRace::kHard;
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
        CHECK(g.done() == AirRace::kGates && g.most() == 2500 && names && sizes && most < 20000);   // (AR Gates' own: 25176)
        for (int i = 0; i < g.done(); i++) CHECK(!g.result(i).missed);
        if (w.level) CHECK(g.score() >= 200 && g.score() < 400);
        else if (w.off) {
            // Level and banked, by the bank alone: what 20 degrees off gives, 5 more or less. The other two (400)
            // go by north and the way flown as well, and the tracker's north is 20 degrees off by the end of this
            // made-up flight, whose turns are flown without a bank.
            for (int i = 0; i < g.done(); i++) {
                const AirRace::Done& r = g.result(i);
                if (r.most < 400) CHECK(r.got <= AirRace::score_of(r.most, 15) && r.got >= AirRace::score_of(r.most, 25));
                else CHECK(r.got > 100);
            }
        }
        else CHECK(g.score() == 2500);
        CHECK(std::strstr(scene.game.title, "SCORE ") && std::strstr(scene.game.title, " OF 2500") && std::strstr(scene.game.sub, "HARD   12 OF 12 GATES") && std::strstr(scene.game.sub, "TIME "));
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

// The distance set in the Companion: nearer or farther, still all twelve and inside, and no race started over for it.
static void spread() {
    double mean[3];
    const double set[3] = { 0.7, 1, 1.6 };
    for (int s = 0; s < 3; s++) {
        double sum = 0;
        int n = 0;
        for (uint32_t seed = 1; seed <= 60; seed++) {
            Fly w(seed, seed % 2 ? 120 : 200, (AirRace::Level)(seed % AirRace::kLevels));
            AirRace& g = w.g();
            g.set_spread(set[s]);
            w.start();
            for (int k = 0; k < AirRace::kGates && g.count(); k++) {
                for (int i = 0; i < g.count(); i++) CHECK(w.f.inside(g.gate(i).c, AirRace::kRadiusM));
                if (g.count() > 1) { sum += std::hypot(g.gate(1).c.x - g.gate(0).c.x, g.gate(1).c.y - g.gate(0).c.y); n++; }
                w.as_asked(0);
                if (k == 4) { const int done = g.done(); g.set_spread(set[s]); CHECK(g.done() == done && g.state() == AirRace::kRun); }
            }
            CHECK(g.done() == AirRace::kGates);
        }
        mean[s] = sum / std::max(1, n);
    }
    std::printf("gates apart at 70, 100, 160 %%: %.0f, %.0f, %.0f m\n", mean[0], mean[1], mean[2]);
    CHECK(mean[0] < 0.85 * mean[1] && mean[2] > 1.25 * mean[1]);
}

int main() {
    bank();
    points();
    holds();
    passes();
    where();
    levels();
    spaced();
    spread();
    uphill();
    flyable();
    session();
    long_backward();
    std::printf(fails ? "%d failed\n" : "ar_air_race_test: all passed\n", fails);
    return fails ? 1 : 0;
}
