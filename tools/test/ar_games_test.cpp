// Host test of what is flown over the picture beside the gates: the games' rules (ar/games),
// the best lap's ghost and the rabbit (ar/race), the ceiling, the mini-map, and all of them
// through ar::Session.
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <set>

#include "ar/session.hpp"
#include "tools/test/ar_pilot.hpp"
#include "tools/test/ar_synth.hpp"

using namespace ar;
using ar_pilot::Pilot;

static int fails = 0;
#define CHECK(x) do { if (!(x)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)

static Field field(double radius = 120, double limit = 120) {
    Field f;
    f.known = true;
    f.radius = radius;
    f.limit = limit;
    return f;
}

static bool well_placed(const Hoop& h, const Field& f, double half_height) {
    const double up = -h.c.z;
    return f.inside(h.c) && up - half_height >= Field::kClearM - 1e-6 && up + half_height <= f.top() + 1e-6;
}

static GameText say(const Game& g, double t) {
    GameText x;
    g.text(t, true, &x);
    return x;
}

// The quad takes off and climbs to h.
template <class G>
static void take_off(Pilot& q, G& g, const Field& f, double h) {
    while (-q.p.z < h - 0.5) { q.to({ q.p.x, q.p.y, -h }, 6); g.step(q.t, q.pose(), f); }
}

static void flown() {
    Flown f;
    double lo, hi;
    CHECK(!f.at({ 0, 0, 0 }, &lo, &hi));
    f.add({ 5, 5, -10 });
    f.add({ 6, 5, -14 });
    CHECK(f.at({ 5, 6, 0 }, &lo, &hi) && lo == 10 && hi == 14);
    CHECK(!f.at({ 40, 5, 0 }, &lo, &hi));
    f.add({ 1e7, 0, 0 });      // off its edge: left out
    f.add({ NAN, 0, 0 });
    CHECK(!f.at({ 1e7, 0, 0 }, &lo, &hi));
    // A disc is passed where the path goes through it, not beside it and not along it.
    double at, off;
    CHECK(through({ 10, 0, 0 }, { 1, 0, 0 }, 3, { 8, 1, 0 }, { 12, 1, 0 }, &at, &off) && std::fabs(at - 0.5) < 1e-9 && std::fabs(off - 1) < 1e-9);
    CHECK(!through({ 10, 0, 0 }, { 1, 0, 0 }, 3, { 8, 4, 0 }, { 12, 4, 0 }));
    CHECK(!through({ 10, 0, 0 }, { 1, 0, 0 }, 3, { 8, 1, 0 }, { 9, 1, 0 }));
    // The room: under the country's limit, and over the floor whatever it is.
    CHECK(field(120, 120).top() == 60 && field(120, 30).top() == 25 && field(120, 0).top() == 60);
    CHECK(field(120, 0).height(0, 3, {}) == 6 && field(120, 30).height(100, 3, {}) == 22);
}

static void popup() {
    for (uint32_t seed = 1; seed <= 12; seed++) {
        const Field f0 = field(seed % 2 ? 120 : 70, seed % 3 ? 120 : 30);
        Field f = f0;
        Games gs;
        gs.set(GameId::kPopup, seed);
        PopupGates& g = static_cast<PopupGates&>(*gs.game());
        Pilot q;
        CHECK(!g.up());
        take_off(q, g, f, 10);
        int seen = 0;
        Vec3 last{ 1e9, 0, 0 };
        while (q.t < 150) {
            Vec3 to;
            if (g.targets(&to, 1)) q.to(to, 12); else q.to({ 0, 0, -10 }, 12);
            f.flown.add(q.p);
            const Vec3 from = q.p;
            g.step(q.t, q.pose(), f);
            if (!g.up() || norm(g.gate().c - last) < 1e-9) continue;
            last = g.gate().c;
            seen++;
            CHECK(well_placed(g.gate(), f, PopupGates::kRadiusM));
            const double d = std::hypot(last.x - from.x, last.y - from.y);
            CHECK(d > PopupGates::kNearM - 1 && d < PopupGates::kFarM + 1);
            CHECK(g.left(q.t) >= 4.7 && g.left(q.t) <= 16);
        }
        CHECK(seen > 10 && g.score() > 10 && g.best_streak() >= 5);
        // Not flown to, a gate goes and the streak with it; the next still comes.
        const int missed = g.missed(), score = g.score();
        const Vec3 stay = q.p;
        for (double t1 = q.t + 40; q.t < t1;) { q.to(stay, 5, true); g.step(q.t, q.pose(), f); }
        CHECK(g.missed() >= missed + 2 && g.streak() == 0 && g.score() <= score + 1);
        // Outside the field nothing is put up, and it says so.
        while (f.inside(q.p, -5)) { q.to({ f.radius + 50, 0, -10 }, 15); g.step(q.t, q.pose(), f); }
        for (double t1 = q.t + 20; q.t < t1;) { q.to({ f.radius + 20, 0, -10 }, 5, true); g.step(q.t, q.pose(), f); }
        CHECK(!g.up() && say(g, q.t).warn);
        g.landed(q.t);
        CHECK(!g.up() && std::strstr(say(g, q.t + 1).title, "SCORE") && !std::strstr(say(g, q.t + 20).title, "SCORE"));
    }
    // A jump of the place is no path flown: no gate is passed by it.
    Games gs;
    gs.set(GameId::kPopup, 3);
    PopupGates& g = static_cast<PopupGates&>(*gs.game());
    const Field f = field();
    Pilot q;
    take_off(q, g, f, 10);
    for (int i = 0; i < 20 && !g.up(); i++) { q.to({ 0, 0, -10 }, 1, true); g.step(q.t, q.pose(), f); }
    CHECK(g.up());
    Pose p = q.pose();
    p.p = g.gate().c + (g.gate().c - q.p) * 0.2;
    g.step(q.t + 0.01, p, f);
    CHECK(g.score() == 0);
    p.p = { NAN, 0, 0 };
    g.step(q.t + 0.02, p, f);
    CHECK(g.up());
}

static void runner() {
    for (uint32_t seed = 1; seed <= 16; seed++) {
        Field f = field(seed % 4 == 0 ? 60 : seed % 4 == 1 ? 80 : 120, seed % 3 ? 120 : 25);
        Games gs;
        gs.set(GameId::kRunner, seed);
        SkyRunner& g = static_cast<SkyRunner&>(*gs.game());
        Pilot q;
        q.p = { f.radius * 0.6 * std::cos(seed), f.radius * 0.6 * std::sin(seed), 0 };   // from anywhere in it
        q.yaw = seed * 77;
        take_off(q, g, f, 10);
        const double sp = 8 + seed % 3 * 5;
        int seen = 0;
        Hoop last;
        while (q.t < 240) {
            Vec3 to[SkyRunner::kRings];
            const int n = g.targets(to, SkyRunner::kRings);
            if (n) q.to(to[0], sp); else q.to({ 0, 0, -10 }, sp);
            f.flown.add(q.p);
            g.step(q.t, q.pose(), f);
            if (!g.count() || norm(g.ring(g.count() - 1).c - last.c) < 1e-9) continue;
            CHECK(g.count() == SkyRunner::kRings);
            last = g.ring(g.count() - 1);
            seen++;
            for (int i = 0; i < g.count(); i++) CHECK(well_placed(g.ring(i), f, SkyRunner::kRadiusM));
            for (int i = 1; i < g.count(); i++) {   // gentle: each within reach of the one before
                const Vec3 d = g.ring(i).c - g.ring(i - 1).c;
                const double l = std::hypot(d.x, d.y);
                CHECK(l > 8 && l < 70 && std::fabs(d.z) <= 0.12 * 40 + 1e-6);
                CHECK(std::fabs(f.out(g.ring(i).c)) >= 11);
            }
        }
        CHECK(seen > 30 && g.best() > 25);
        // Three missed: over. Then the next starts by itself, and the best is kept.
        const int best = g.best();
        const Vec3 stay = q.p;
        bool over = false;
        for (double t1 = q.t + 60; q.t < t1 && !over;) { q.to(stay, 5, true); g.step(q.t, q.pose(), f); over = g.state() == SkyRunner::kOver; }
        CHECK(over && g.misses() == SkyRunner::kMisses && !g.count());
        CHECK(std::strstr(say(g, q.t).sub, "RUN OVER"));
        for (double t1 = q.t + Game::kAgainS + 1; q.t < t1;) { q.to(stay, 5, true); g.step(q.t, q.pose(), f); }
        CHECK(g.state() == SkyRunner::kRun && g.passed() == 0 && g.best() == best);
    }
}

static std::string temp_dir() {
    char d[] = "/tmp/ar_games_XXXXXX";
    return mkdtemp(d);
}

static void coins() {
    Field f = field(120, 60);
    Games gs;
    gs.set(GameId::kCoins, 5);
    CoinRun& g = static_cast<CoinRun&>(*gs.game());
    Pilot q;
    take_off(q, g, f, 8);
    CHECK(g.set() == 0);   // none at the take-off
    double a = 0;
    while (g.set() < CoinRun::kCoins && q.t < 200) {
        a += 0.01 * 10 / 50;
        q.to({ (40 + 12 * std::sin(a * 3)) * std::cos(a), (40 + 12 * std::sin(a * 3)) * std::sin(a), -10 - 6 * std::sin(a) }, 10);
        g.step(q.t, q.pose(), f);
    }
    CHECK(g.set() == CoinRun::kCoins);
    CHECK(!g.running());
    std::set<int> heights;
    for (int i = 0; i < g.set(); i++) {
        const Vec3 c = g.coin(i);
        CHECK(f.inside(c) && f.out(c) >= CoinRun::kHomeM && -c.z >= Field::kClearM + 1 && -c.z <= f.top());
        heights.insert((int)(-c.z / 3));
        for (int j = 0; j < i; j++) CHECK(std::hypot(c.x - g.coin(j).x, c.y - g.coin(j).y) >= CoinRun::kCloserM);
    }
    CHECK(heights.size() >= 3);
    CHECK(g.take_change() && !g.take_change());
    // Taken in any order, each once, the clock from the first to the last.
    double t0 = 0;
    auto round = [&](double speed) {
        t0 = 0;
        for (double t1 = q.t + 300; q.t < t1;) {
            Vec3 to;
            if (!g.targets(&to, 1)) break;
            q.to(to, speed);
            const int left = g.left();
            g.step(q.t, q.pose(), f);
            if (g.running() && !t0) t0 = q.t;
            CHECK(g.left() == left || g.left() < left);
            if (!g.left()) break;
        }
        return q.t - t0;
    };
    const double first = round(8);
    CHECK(g.left() == 0 && std::fabs(g.best() - first) < 0.05 && g.take_change());
    for (double t1 = q.t + Game::kAgainS + 0.5; q.t < t1;) { q.to({ 0, 0, -10 }, 8, true); g.step(q.t, q.pose(), f); }
    CHECK(g.left() == CoinRun::kCoins && !g.running());
    const double second = round(14);
    CHECK(second < first && std::fabs(g.best() - second) < 0.05 && g.take_change());
    // Landed in the middle of a run: it does not count, the coins stay.
    for (double t1 = q.t + Game::kAgainS + 0.5; q.t < t1;) { q.to({ 0, 0, -10 }, 8, true); g.step(q.t, q.pose(), f); }
    while (g.left() > 15) { Vec3 to; g.targets(&to, 1); q.to(to, 8); g.step(q.t, q.pose(), f); }
    g.landed(q.t);
    CHECK(g.left() == CoinRun::kCoins && std::fabs(g.best() - second) < 0.05 && !g.take_change());
    // Down: from the start; twice: new coins.
    g.restart(100000);
    CHECK(g.set() == CoinRun::kCoins);
    g.restart(100010);
    CHECK(g.set() == CoinRun::kCoins);
    g.restart(100012);
    CHECK(g.set() == 0 && g.best() == 0);

    // The files: by place, rounded to no more than it matters, the oldest gone.
    const std::string dir = temp_dir();
    const CoinFiles files(dir + "/coins");
    CoinRun::Kept k, l;
    CHECK(!files.load(10, 20, &l));
    k.lat = 10;
    k.lon = 20;
    k.best_s = 34.5;
    for (int i = 0; i < CoinRun::kCoins; i++) k.coins.push_back({ i * 11.0, -i * 3.0, -5.0 - i });
    CHECK(files.save(k, 1000));
    CHECK(files.load(10.0001, 20, &l) && l.coins.size() == k.coins.size() && std::fabs(l.best_s - 34.5) < 0.01);   // 11 m off
    CHECK(norm(l.coins[7] - k.coins[7]) < 0.1);
    CHECK(!files.load(10.001, 20, &l));                                                                            // 111 m
    k.best_s = 30;
    CHECK(files.save(k, 2000) && files.load(10, 20, &l) && std::fabs(l.best_s - 30) < 0.01);
    for (int i = 1; i <= 25; i++) { k.lat = 10 + i * 0.01; CHECK(files.save(k, 3000 + i)); }
    int n = 0;
    if (DIR* d = opendir((dir + "/coins").c_str())) {
        while (dirent* e = readdir(d)) n += e->d_name[0] != '.';
        closedir(d);
    }
    CHECK(n == CoinFiles::kKeep);
    CHECK(files.load(10.25, 20, &l));   // the newest is there
    // Broken ones are not taken: too few, a coin on the ground.
    mkdir((dir + "/bad").c_str(), 0755);
    FILE* o = std::fopen((dir + "/bad/1.txt").c_str(), "w");
    std::fprintf(o, "pilot 1 1\nbest 3\n");
    for (int i = 0; i < CoinRun::kCoins; i++) std::fprintf(o, "%d 0 %d\n", i * 10, i ? 8 : 0);
    std::fclose(o);
    CHECK(!CoinFiles(dir + "/bad").load(1, 1, &l));
    CHECK(std::system(("rm -r " + dir).c_str()) == 0);
}

static void tower() {
    for (uint32_t seed = 1; seed <= 10; seed++) {
        const Field f = field(120, seed % 2 ? 120 : 23);
        Games gs;
        gs.set(GameId::kTower, seed);
        DiveTower& g = static_cast<DiveTower&>(*gs.game());
        Pilot q;
        q.yaw = seed * 50;
        take_off(q, g, f, 10);
        q.to({ 0, 0, -10 }, 3); g.step(q.t, q.pose(), f);
        CHECK(g.up());
        const Vec3 c = g.ring(0).c;
        CHECK(f.out(c) >= DiveTower::kHomeM && f.inside(c, 9.9) && -c.z <= f.top() + 1e-6);
        if (seed % 2) CHECK(-c.z == 20 && DiveTower::kFloorM == 3);   // as high as it gets, and its foot
        CHECK(-g.ring(2).c.z >= DiveTower::kFloorM + 3 - 1e-6 && g.ring(1).c.z > c.z && g.ring(2).c.z > g.ring(1).c.z);
        auto dive = [&](double speed, double off, double level_at) {
            Pilot d = q;
            d.p = { c.x + off, c.y, c.z - 8 };
            d.v = {};
            d.t = q.t + 1;
            d.k = (int)(d.t * 100);
            while (-d.p.z > level_at && d.v.z >= 0) { d.steer({ 0, 0, speed }); g.step(d.t, d.pose(), f); }
            for (int i = 0; i < 120; i++) { d.steer({ 0, 0, 0 }); g.step(d.t, d.pose(), f); }
            d.steer({ 0, 0, -3 }); g.step(d.t, d.pose(), f);
            q = d;
        };
        const double low = -g.ring(2).c.z - 0.5;          // levelled out from here, once through the last
        dive(8, 0, low);
        CHECK(g.dives() == 1 && g.last() > 50 && g.last() < 85);
        const int slow = g.last();
        dive(low > 7 ? 12 : 11, 0, low);
        CHECK(g.dives() == 2 && g.last() > slow && g.best() == g.last());
        const int middle = g.last();
        dive(low > 7 ? 12 : 11, 3, low);                                // near the rings' edge: less
        CHECK(g.dives() == 3 && g.last() < middle && g.best() == middle);
        dive(8, 6, low);                                  // beside them: none
        CHECK(g.dives() == 3 && g.next() == 0);
        dive(8, 0, 4);                                    // under the floor: none
        CHECK(g.dives() == 3 && g.last() == 0);
        // Upwards through them is no dive.
        while (-q.p.z < -c.z + 5) { q.steer({ (c.x - q.p.x) * 3, (c.y - q.p.y) * 3, -6 }); g.step(q.t, q.pose(), f); }
        CHECK(g.next() == 0 && g.dives() == 3);
        // Too fast to stop above the floor: it says so while there is time.
        bool said = false;
        double at = 0;
        while (-q.p.z > 4) { q.steer({ (c.x - q.p.x) * 3, (c.y - q.p.y) * 3, 22 }); g.step(q.t, q.pose(), f); if (!said && std::strstr(say(g, q.t).title, "PULL OUT")) { said = true; at = -q.p.z; } }
        CHECK(said && at > 11);
    }
    // No room under a low ceiling: it says so, and puts nothing up.
    const Field low = field(120, 18);
    Games gs;
    gs.set(GameId::kTower, 1);
    Pilot q;
    take_off(q, *gs.game(), low, 10);
    q.to({ 0, 0, -10 }, 3); gs.game()->step(q.t, q.pose(), low);
    CHECK(!static_cast<DiveTower*>(gs.game())->up() && say(*gs.game(), q.t).warn);
}

static void mates() {
    // Laps of a ring at 10 m/s, then one at 9: the ghost is ahead, and the gap grows.
    std::vector<GateNed> gates;
    for (int i = 0; i < 4; i++) {
        GateNed g;
        g.c = { 40 * std::cos(i * kPi / 2), 40 * std::sin(i * kPi / 2), -10 };
        g.heading = std::fmod(i * 90.0 + 90, 360);
        gates.push_back(g);
    }
    Race r;
    r.set_gates(gates);
    r.follow(true);
    std::vector<RaceEvent> ev;
    double a = -0.3, t = 0, gap = 0;
    Race::Mate m;
    auto at = [](double x) { return Vec3{ 40 * std::cos(x), 40 * std::sin(x), -10 }; };
    while (a < 2 * kPi + 0.001) { CHECK(!r.mate_at(t, 0, &m) && !r.gap(t, 0, &gap)); r.step(t, at(a), &ev); t += 0.01; a += 0.01 * 10 / 40; }
    r.step(t, at(a), &ev);
    CHECK(r.laps() == 1 && std::fabs(r.best() - 2 * kPi * 4) < 0.05);
    const double lap0 = t;
    double most = 0;
    while (a < 4 * kPi - 1.5) {
        r.step(t, at(a), &ev);
        if (t - lap0 > 1) {
            const double b = 2 * kPi + (t - lap0) / 4;   // where the best lap was by now
            CHECK(r.mate_at(t, 0, &m) && norm(m.p - at(b)) < 0.8);
            if (t - lap0 < 22) CHECK(std::fabs(norm(m.v) - 10) < 0.5 && std::fabs(norm(m.a) - 2.5) < 0.6);
            CHECK(r.gap(t, 0, &gap));
            CHECK(std::fabs(gap - (t - lap0) * 0.1) < 0.12);
            most = gap;
            // The rabbit: so much farther on, and so much more behind it.
            double behind;
            CHECK(r.gap(t, 0.05, &behind) && behind > gap);
            if (t - lap0 < 20) { Race::Mate b5; CHECK(r.mate_at(t, 0.05, &b5) && norm(b5.p - at(2 * kPi + (t - lap0) * 1.05 / 4)) < 0.8 && norm(b5.v) > norm(m.v)); }
        }
        t += 0.01;
        a += 0.01 * 9 / 40;
    }
    CHECK(most > 2);
    // Far from its line there is no gap to give; back on it there is, the right one.
    for (int i = 0; i < 20; i++) { r.step(t, { 0, 0, -10 }, &ev); t += 0.01; }
    CHECK(!r.gap(t, 0, &gap));
    for (int i = 0; i < 20; i++) { r.step(t, at(a), &ev); t += 0.01; }
    CHECK(r.gap(t, 0, &gap) && gap > 2);

    // Drawn from kMateGoneM on, all there at kMateFadeM.
    const Lens lens = Lens::fisheye_hfov(1920, 1080, 150);
    SceneState st;
    CHECK(r.mate_at(t, 0, &m));
    size_t before = 0;
    for (double d : { 1.0, 2.4, 3.5, 8.0, 40.0 }) {
        Pose p;
        p.att = p.north = p.pos = true;
        p.q = motion::qmul(from_euler(0, 0, 30), camera_mount(0));
        p.p = m.p - p.forward() * d;
        Scene s;
        const Pen pen(lens, p, 0.5f, &s.mesh);
        build_mate(pen, r, t, 0, { 1, 1, 1 }, st, &s);
        CHECK((s.labels == 1) == (d > kMateGoneM) && s.mesh.v.empty() == (d < kMateGoneM));
        if (s.labels) CHECK(std::strncmp(s.label[0].text, "BEST +", 6) == 0 && s.label[0].alpha == (d > kMateFadeM ? 1.0f : s.label[0].alpha));
        if (d == 3.5) CHECK(s.label[0].alpha > 0.2f && s.label[0].alpha < 0.8f);
        for (size_t i = 0; i < s.mesh.v.size(); i++) CHECK(std::isfinite(s.mesh.v[i]));
        before = std::max(before, s.mesh.v.size());
    }
    CHECK(before / 6 < 5000);
}

static void ceiling() {
    const Lens lens = Lens::fisheye_hfov(1920, 1080, 150);
    SceneState st;
    Ceiling c;
    c.metres = 120;
    std::snprintf(c.from, sizeof(c.from), "FRANCE");
    auto drawn = [&](double h) {
        Pose p;
        p.att = p.north = p.pos = true;
        p.q = motion::qmul(from_euler(0, 0, 0), camera_mount(25));
        p.p = { 3, 4, -h };
        Mesh2D m;
        float most = 0;
        draw_ceiling(Pen(lens, p, 0.5f, &m), c, st);
        for (size_t i = 5; i < m.v.size(); i += 6) most = std::max(most, m.v[i]);
        CHECK(m.vertices() < 9000);
        return most;
    };
    CHECK(drawn(10) == 0 && drawn(94) == 0 && drawn(100) > 0 && drawn(110) > drawn(100) && drawn(118) >= drawn(110) && drawn(125) > 0);
    auto text = [&](bool flying, double h) { CeilingText x; ceiling_text(c, flying, h, &x); return x; };
    CHECK(!text(true, 50).text[0]);
    CHECK(std::strstr(text(false, 0).text, "120 M") && std::strstr(text(false, 0).text, "FRANCE"));
    CHECK(std::strstr(text(true, 100.4).text, "19 M LEFT") && text(true, 100).level == 0 && text(true, 112).level == 1);
    CHECK(text(true, 121).level == 2 && std::strstr(text(true, 121.2).text, "2 M OVER"));
    // None known: said, never made up.
    c = Ceiling();
    CHECK(drawn(119) == 0 && std::strstr(text(false, 0).text, "NO HEIGHT LIMIT KNOWN") && std::strstr(text(false, 0).text, "SET"));
    CHECK(!text(true, 20).text[0] && std::strstr(text(true, 40).text, "NOT SET"));
}

static void minimap() {
    MiniMap m;
    char w[64];
    Pose p;
    p.att = p.north = p.pos = true;
    p.q = camera_mount(25);
    CHECK(!m.seen());
    for (int i = 0; i < 20000; i++) {   // half an hour of flying: no more points than there is room for
        p.p = { i * 0.5 * std::cos(i * 0.001), i * 0.02, -10 };
        m.add(p);
        CHECK(m.points() <= MiniMap::kPoints);
    }
    CHECK(m.points() > MiniMap::kPoints / 4);
    m.clear();
    const Vec3 home{ 10, 0, 0 };
    p.p = { 110, -100, -12.4 };
    m.add(p);
    m.where(&home, w, sizeof(w));
    CHECK(!std::strcmp(w, "141 M NW OF HOME, 12 M UP"));
    p.p = { 10, 1, 0 };
    m.add(p);
    m.where(&home, w, sizeof(w));
    CHECK(std::strstr(w, "AT HOME"));
    // On its square and nowhere else, whatever is far away.
    p.p = { 900, 300, -30 };
    m.add(p);
    Mesh2D mesh;
    MapText text;
    SceneState st;
    const Vec3 to[3] = { { 40, 40, -9 }, { 9000, 0, -9 }, { 10, -90, -9 } };
    for (int lost = 0; lost < 2; lost++) {
        mesh.clear();
        m.draw(Pen(Lens::fisheye_hfov(1920, 1080, 150), Pose(), 0.5f, &mesh), 48, 120, 230, &home, to, 3, 0, lost, st, &text);
        CHECK(text.show && text.lost == (lost == 1) && (std::strstr(text.line, "LAST SEEN ") != nullptr) == (lost == 1));
        CHECK(!std::strcmp(text.range, "1000 M"));
        CHECK(mesh.vertices() > 100 && mesh.vertices() < 4000);
        for (size_t i = 0; i < mesh.v.size(); i += 6)
            CHECK(mesh.v[i] >= 46 && mesh.v[i] <= 280 && mesh.v[i + 1] >= 118 && mesh.v[i + 1] <= 352);
    }
}

// All through the session, as the goggles drive it.
static void session() {
    for (GameId id : { GameId::kPopup, GameId::kRunner, GameId::kTower, GameId::kCoins, GameId::kAirRace }) {
        Session s;
        SessionConfig c;
        c.lens = Lens::fisheye_hfov(1920, 1080, 150);
        s.configure(c);
        s.set_layers(false, false, false);
        Extras x;
        x.game = id;
        x.map = x.ceiling_on = true;
        x.ceiling.metres = 60;
        s.set_extras(x);
        Pilot q;
        Scene scene;
        auto step = [&](bool draw) { q.feed(s); s.frame(q.t, draw ? &scene : nullptr); };
        for (int i = 0; i < 300; i++) { q.to({}, 1, true); step(i == 299); }
        CHECK(scene.game.show && std::strstr(scene.game.sub, id == GameId::kCoins ? "FLY ROUND" : "TAKE OFF"));
        CHECK(std::strstr(scene.ceiling.text, "60 M"));
        s.set_armed(q.t, true);
        while (-q.p.z < 9) { q.to({ 0, 0, -10 }, 5); step(false); }
        size_t most = 0;
        for (int i = 0; i < 12000; i++) {
            ar_pilot::fly_game(q, s, 11);
            step(i % 10 == 0);
            if (i % 10) continue;
            most = std::max(most, (size_t)scene.mesh.vertices());
            CHECK(scene.map.show && !scene.map.lost && scene.game.show);
        }
        CHECK(most < 40000);
        const Game* g = s.games().game();
        if (id == GameId::kPopup) CHECK(static_cast<const PopupGates*>(g)->score() > 20);
        if (id == GameId::kRunner) CHECK(static_cast<const SkyRunner*>(g)->best() > 20);
        if (id == GameId::kTower) CHECK(static_cast<const DiveTower*>(g)->dives() >= 2);
        if (id == GameId::kCoins) CHECK(static_cast<const CoinRun*>(g)->best() > 0);
        if (id == GameId::kAirRace) CHECK(static_cast<const AirRace*>(g)->best() > 2000);
        CHECK(s.race().laps() == 0);
        // The video goes: the map stays, with where it was.
        CHECK(s.lost_scene(&scene) && scene.map.lost && !scene.world && std::strstr(scene.map.line, "LAST SEEN"));
        CHECK(!scene.game.show && !scene.race.show);
        // Down starts the game again.
        std::string reply;
        CHECK(s.command(q.t, "race", &reply));
        if (id == GameId::kPopup) CHECK(static_cast<const PopupGates*>(g)->score() == 0);
        // The clock started over (the air unit's): the game goes on on the new one.
        q.k = 0;
        for (int i = 0; i < 2000; i++) { ar_pilot::fly_game(q, s, 11); step(i == 1999); }
        CHECK(scene.mesh.vertices() > 0);
        if (id == GameId::kPopup) CHECK(static_cast<const PopupGates*>(g)->up());
        // Off: nothing left of any of it.
        s.set_extras(Extras());
        step(true);
        CHECK(!s.games().game() && scene.mesh.v.empty() && !scene.game.show && !scene.map.show && !scene.ceiling.text[0] && !scene.labels);
        CHECK(!s.lost_scene(&scene));
    }
}

// The ghost and the rabbit without the gates drawn: the laps are still run.
static void session_ghost() {
    ar_synth::Flight fl;
    fl.fly_s = 60;
    struct Sink {
        Session s;
        Scene scene;
        bool ghost = false, rabbit = false;
        void gates(const std::vector<GateNed>& g) { s.set_gates(g, 0); }
        void gyro(double t, const Quat& q) { s.gyro(t, q); }
        void fc(double t, double r, double p, double h) { s.fc_attitude(t, r, p, h); }
        void fix(double t, const Vec3& ne, double sp, double c) { s.gps_ned(t, ne, 2, 12, sp, c); }
        void height(double t, double a, double v) { s.height(t, a, v); }
        void frame(double t) {
            s.frame(t, &scene);
            for (int i = 0; i < scene.labels; i++) {
                ghost |= !std::strncmp(scene.label[i].text, "BEST", 4);
                rabbit |= !std::strncmp(scene.label[i].text, "RABBIT", 6);
            }
            CHECK(!scene.race.show && scene.plates.empty());
        }
    } k;
    SessionConfig c;
    c.pose.tilt_deg = fl.tilt;
    k.s.configure(c);
    k.s.set_layers(false, false, false);
    Extras x;
    x.ghost = true;
    x.rabbit = 0.1;
    k.s.set_extras(x);
    fl.run(k);
    CHECK(k.s.race().laps() >= 1 && k.rabbit);
    CHECK(!k.ghost);   // (on top of the quad: every lap is the same)
}

// The coins kept, given and asked for once.
static void session_coins() {
    Session s;
    s.configure(SessionConfig());
    s.set_layers(false, false, false);
    Extras x;
    x.game = GameId::kCoins;
    x.coin_files = true;
    s.set_extras(x);
    double lat = 0, lon = 0;
    CHECK(!s.want_coins(&lat, &lon));
    Pilot q;
    for (int i = 0; i < 300; i++) {
        q.to({}, 1, true);
        s.gyro(q.t, q.pose().q);
        if (i % 20 == 0) s.fc_attitude(q.t, 0, 0, 0);
        if (i % 10 == 0) s.gps(q.t, 12, 34, 2, 12, 0, 0);
        if (i % 15 == 0) s.height(q.t, 0, 0);
        s.frame(q.t, nullptr);
    }
    CHECK(s.want_coins(&lat, &lon) && std::fabs(lat - 12) < 1e-4 && std::fabs(lon - 34) < 1e-4);
    CHECK(!s.want_coins(&lat, &lon));
    CoinRun::Kept k;
    k.lat = 12;
    k.lon = 34;
    k.best_s = 50;
    for (int i = 0; i < CoinRun::kCoins; i++) k.coins.push_back({ 15 + i * 4.0, 0, -8 });
    s.give_coins(&k);
    const CoinRun* c = static_cast<const CoinRun*>(s.games().game());
    CHECK(c->set() == CoinRun::kCoins && c->best() == 50 && std::fabs(c->coin(3).x - 27) < 0.5);
    CoinRun::Kept out;
    CHECK(!s.take_coins(&out));   // as they are kept already
}

int main() {
    flown();
    popup();
    runner();
    coins();
    tower();
    mates();
    ceiling();
    minimap();
    session();
    session_ghost();
    session_coins();
    std::printf(fails ? "%d failed\n" : "ar_games_test: all passed\n", fails);
    return fails ? 1 : 0;
}
