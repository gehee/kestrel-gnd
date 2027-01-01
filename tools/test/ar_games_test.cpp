// Host test of what is flown over the picture beside the gates: the games' rules (ar/games),
// the best lap's ghost and the rabbit (ar/race), the ceiling, the mini-map, and all of them
// through ar::Session.
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <set>

#include "ar/bando.hpp"
#include "ar/canyon.hpp"
#include "ar/playground.hpp"
#include "ar/session.hpp"
#include "ar/sky_rock.hpp"
#include "tools/test/ar_pilot.hpp"
#include "tools/test/ar_synth.hpp"

using namespace ar;
using ar_pilot::Pilot;

// How often the memory was asked for some.
static long g_news = 0;
void* operator new(std::size_t n) {
    g_news++;
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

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

// Without a barometer the height may be metres too low from the take-off on: flying is seen by the speed then.
static void too_low() {
    for (bool room : { false, true }) {
        Field f = field();
        f.room.on = room;
        Games gs;
        gs.set(GameId::kPopup, 1);
        Game& g = *gs.game();
        Pilot q;
        auto fly = [&](double secs, double speed, double low) {
            for (const double end = q.t + secs; q.t < end;) {
                q.to({ 1000, 0, 0 }, speed);
                Pose p = q.pose();
                p.p.z += low;
                g.step(q.t, p, f);
            }
        };
        fly(20, 1.5, 6);                // carried to where it takes off
        CHECK(!g.in_flight());
        for (int i = 0; i < 5; i++) { fly(1, 6, 6); fly(2, 0, 6); }   // as fast as that, never for long
        CHECK(!g.in_flight());
        fly(4, 6, 6);
        CHECK(g.in_flight() == !room);  // (in a room the height is the picture's own)
    }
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
    const Field low = field(120, 12);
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

// Snake: the tail grows with the pellets, and is hit from the side but not from above, nor right behind.
static void snake() {
    const Lens lens = Lens::fisheye_hfov(1920, 1080, 150);
    SceneState st;
    Mesh2D mesh;
    auto well_put = [](const Snake& g, const Field& f) {
        for (int i = 0; i < g.pellets(); i++) {
            const Vec3& c = g.pellet(i);
            CHECK(f.inside(c, Snake::kPelletM) && f.out(c) >= Snake::kHomeM - 1e-6);
            CHECK(-c.z - Snake::kPelletM >= Field::kClearM - 1e-6 && -c.z + Snake::kPelletM <= f.top() + 1e-6);
            for (int j = 0; j < i; j++) CHECK(std::hypot(c.x - g.pellet(j).x, c.y - g.pellet(j).y) >= Snake::kApartM - 1e-6);
        }
    };
    // Flown by the pilot: pellets taken, the tail as long as they make it, never more of it than there may be.
    int longest = 0, runs_over = 0;
    for (uint32_t seed = 1; seed <= 8; seed++) {
        Field f = field(seed % 2 ? 120 : 80, seed % 3 ? 120 : 30);
        Games gs;
        gs.set(GameId::kSnake, seed);
        Snake& g = static_cast<Snake&>(*gs.game());
        Pilot q;
        CHECK(!g.pellets() && g.best_text().empty());
        take_off(q, g, f, 10);
        for (int i = 0; i < 5; i++) { q.to({ 0, 0, -10 }, 1, true); g.step(q.t, q.pose(), f); }
        CHECK(g.pellets() == Snake::kPellets && g.state() == Snake::kRun && g.score() == 0 && g.length() == Snake::kStartM);
        int score = 0, most = 0;
        Vec3 was[Snake::kPellets];
        while (q.t < 240) {
            const int n = g.targets(was, Snake::kPellets);
            ar_pilot::fly_snake(q, g, 10 + seed);
            f.flown.add(q.p);
            g.step(q.t, q.pose(), f);
            if (g.state() == Snake::kRun && g.score() == score + 1) {   // one taken: it was within reach, and the tail is longer by it
                double off = 1e9;
                for (int i = 0; i < n; i++) off = std::min(off, norm(was[i] - q.p));
                CHECK(off < Snake::kTakeM + 0.5);
                CHECK(std::fabs(g.length() - std::min(Snake::kMostM, Snake::kStartM + Snake::kGrowM * g.score())) < 1e-9);
            } else if (g.state() == Snake::kOver && score) {
                runs_over++;
            }
            score = g.state() == Snake::kRun ? g.score() : 0;
            most = std::max(most, score);
            CHECK(g.points() <= Snake::kPoints && g.length() <= Snake::kMostM);
            CHECK(g.tail() < g.length() + 2 * Snake::kPointM + 1);   // (a step can be longer than a point's gap)
            if (q.k % 50 == 0) well_put(g, f);
            if (q.k % 20) continue;
            mesh.clear();
            g.draw(q.t, Pen(lens, q.pose(), 0.5f, &mesh), st);
            CHECK(mesh.vertices() < Snake::kMostDrawn * 18 + Snake::kEdged * 84 + 6000);
            for (size_t i = 0; i < mesh.v.size(); i += 97) CHECK(std::isfinite(mesh.v[i]));
        }
        CHECK(most >= 12 && g.best() == most);
        CHECK(g.best_text() == std::to_string(most) + " PELLETS");
        longest = std::max(longest, most);
        // Once the tail is long: full where it has been flown that far.
        if (g.state() == Snake::kRun && g.score() >= 10) CHECK(g.tail() >= g.length() - 1e-6);
        // Seen from anywhere, no more of it than a picture's worth.
        int seen = 0;
        for (int i = 0; i < 64; i++) {
            Pose p;
            p.att = p.pos = p.north = true;
            p.p = { (i % 4 - 1.5) * 40, (i / 4 % 4 - 1.5) * 40, -12 };
            p.q = from_euler(0, 0, i / 16 * 90);
            mesh.clear();
            g.draw(q.t, Pen(lens, p, 0.5f, &mesh), st);
            CHECK(mesh.vertices() < Snake::kMostDrawn * 18 + Snake::kEdged * 84 + 6000);
            seen = std::max(seen, mesh.vertices());
        }
        CHECK(seen > 500);
        // Down: from nothing again, the best kept, new pellets.
        g.restart(q.t);
        CHECK(g.state() == Snake::kRun && g.score() == 0 && g.tail() == 0 && g.points() == 0 && g.length() == Snake::kStartM && !g.pellets() && g.best() == most);
        for (int i = 0; i < 300; i++) { ar_pilot::fly_snake(q, g, 10); g.step(q.t, q.pose(), f); }
        CHECK(g.pellets() == Snake::kPellets && g.tail() > 15);
        // The clock from the start again: a new run on the new one.
        g.other_clock();
        q.k = 0;
        q.t = 0;
        for (int i = 0; i < 600; i++) { ar_pilot::fly_snake(q, g, 10); g.step(q.t, q.pose(), f); }
        CHECK(g.state() == Snake::kRun && g.pellets() == Snake::kPellets && g.tail() > 15 && g.best() == most);
        mesh.clear();
        g.draw(q.t, Pen(lens, q.pose(), 0.5f, &mesh), st);
        CHECK(mesh.vertices() > 0);
        // Landed: how it went, for a while.
        g.landed(q.t);
        CHECK(!g.pellets() && !g.points() && std::strstr(say(g, q.t + 1).title, "PELLET") && std::strstr(say(g, q.t + 1).sub, "BEST"));
        CHECK(!std::strcmp(say(g, q.t + 20).title, "SNAKE"));
    }
    CHECK(longest >= 25);
    std::printf("snake: the longest run %d pellets, %d runs ended on the tail\n", longest, runs_over);

    // By hand, with no pellet to be had (the field too small for one): the tail stays kStartM long.
    struct Walk {
        Games gs;
        Field f = field(8);
        double t = 0;
        Vec3 p{ 0, 0, -10 };
        Walk() { gs.set(GameId::kSnake, 1); to({ 0, 0, -10 }); }
        Snake& g() { return static_cast<Snake&>(*gs.game()); }
        void at(const Vec3& to_, const Vec3& v) {
            Pose o;
            o.att = o.pos = o.north = true;
            o.p = p = to_;
            o.v = v;
            g().step(t += 0.01, o, f);
        }
        void to(const Vec3& goal, double speed = 10) {   // straight there
            const Vec3 d = goal - p;
            const double l = norm(d);
            const int n = std::max(1, (int)std::ceil(l / (speed * 0.01)));
            const Vec3 from = p, v = l > 1e-9 ? d * (speed / l) : Vec3();
            for (int i = 1; i <= n; i++) at(lerp(from, goal, (double)i / n), v);
        }
    };
    // The tail as the quad sees it, looking south: how much of what is lit is in its own colour and how much amber.
    struct Lit { int own = 0, amber = 0; };
    auto lit = [&](const Snake& g, double t, const Vec3& eye) {
        Pose o;
        o.att = o.north = o.pos = true;
        o.p = eye;
        o.q = motion::qmul(from_euler(0, 0, 180), camera_mount(0));
        mesh.clear();
        g.draw(t, Pen(lens, o, 0.5f, &mesh), st);
        Lit n;
        for (size_t i = 0; i + 5 < mesh.v.size(); i += 6) {
            const float* c = &mesh.v[i + 2];
            if (std::max({ c[0], c[1], c[2] }) < 0.15f) continue;   // the dark under it, and what is all but out
            (c[0] > 1.15f * c[2] ? n.amber : n.own)++;   // (its rails are near white: warm or cold all the same)
        }
        return n;
    };
    {   // Across it, 26 m back along it: hit, at the crossing.
        Walk w;
        w.to({ 14, 0, -10 });
        w.to({ 14, 6, -10 });
        w.to({ 7, 6, -10 });
        CHECK(w.g().state() == Snake::kRun && !w.g().pellets() && std::fabs(w.g().tail() - 27) < 2.5);
        // It is in the picture, in its own colour while the way on is clear of it,
        CHECK(!w.g().tail_ahead() && lit(w.g(), w.t, w.p).own > 60 && !lit(w.g(), w.t, w.p).amber);
        w.to({ 7, 2.5, -10 });
        CHECK(w.g().state() == Snake::kRun && w.g().tail_ahead() && say(w.g(), w.t).warn && std::strstr(say(w.g(), w.t).sub, "TAIL"));
        // amber where the way on goes into it, the rest as it was,
        CHECK(lit(w.g(), w.t, w.p).amber > 20 && lit(w.g(), w.t, w.p).own > 20);
        w.to({ 7, 1.9, -10 });
        CHECK(w.g().state() == Snake::kOver && !std::strcmp(say(w.g(), w.t).flash, "TAIL HIT") && std::strstr(say(w.g(), w.t).sub, "RUN OVER"));
        // all of it amber once hit, and gone in a moment; nothing to hit meanwhile, and the next run starts by itself.
        CHECK(lit(w.g(), w.t, { 7, 6, -10 }).amber > 60 && !lit(w.g(), w.t, { 7, 6, -10 }).own);
        CHECK(!lit(w.g(), w.t + Snake::kFadeS + 0.01, { 7, 6, -10 }).amber && !mesh.vertices());
        w.to({ 7, -6, -10 });
        w.to({ 7, 6, -10 });
        CHECK(w.g().state() == Snake::kOver && !w.g().points());
        for (int i = 0; i < 100 * (int)Game::kAgainS; i++) w.to({ 7 + 3 * std::cos(i * 0.01), 6 + 3 * std::sin(i * 0.01), -10 }, 3);
        CHECK(w.g().state() == Snake::kRun && w.g().score() == 0);
    }
    for (const double over : { 2.5, -2.5, 1.5, -1.5 }) {   // over it or under it by more than kHitM is no hit; by less it is
        Walk w;
        w.to({ 14, 0, -10 });
        w.to({ 14, 6, -10 });
        w.to({ 7, 6, -10 - over });
        w.to({ 7, -4, -10 - over });
        CHECK((w.g().state() == Snake::kRun) == (std::fabs(over) > Snake::kHitM));
    }
    {   // Beside it, kHitM and a little away: nothing.
        Walk w;
        w.to({ 30, 0, -10 });
        w.to({ 30, 2.3, -10 });
        w.to({ 2, 2.3, -10 });
        CHECK(w.g().state() == Snake::kRun && w.g().tail() >= Snake::kStartM && w.g().tail() < Snake::kStartM + 2.5);
    }
    {   // Back the way it came: what is right behind cannot be hit; what is kSafeM back along it can.
        Walk w;
        w.to({ 12, 0, -10 });
        w.to({ 4, 0, -10 });      // 8 m back: the tail there is 16 m behind
        CHECK(w.g().state() == Snake::kRun && !w.g().tail_ahead());
        w.to({ 12, 0, -10 });     // and on again: 8 m and less behind
        w.to({ 12.5, 0, -10 });
        CHECK(w.g().state() == Snake::kRun);
        Walk b;
        b.to({ 14, 0, -10 });
        b.to({ 3, 0, -10 });      // 11 m back: 22 m behind
        CHECK(b.g().state() == Snake::kOver);
        // Turning on the spot, and drifting about it, is no hit either.
        Walk h;
        h.to({ 20, 0, -10 });
        for (int i = 0; i < 3000; i++) h.at({ 20 + 0.8 * std::cos(i * 0.02), 0.8 * std::sin(i * 0.02), -10 }, { 0, 0, 0 });
        CHECK(h.g().state() == Snake::kRun);
    }
    {   // A jump of the place is no path flown: nothing is hit by it, and no tail is laid across it.
        Walk w;
        w.to({ 30, 0, -10 });
        w.at({ 5, 60, -10 }, { 10, 0, 0 });
        CHECK(w.g().state() == Snake::kRun && w.g().points() <= 1);
        w.to({ 5, -20, -10 });     // through where the tail was
        CHECK(w.g().state() == Snake::kRun);
    }
    // In a play area: every pellet in it; one too small says so and puts nothing up.
    for (const double side : { 90.0, 12.0 }) {
        static Field f;
        f = Field();
        f.known = true;
        Area a;
        a.n = 4;
        const Vec3 c[4] = { { 20, -side / 2, -8 }, { 20 + side, -side / 2, -8 }, { 20 + side, side / 2, -8 }, { 20, side / 2, -8 } };
        for (int i = 0; i < 4; i++) a.c[i] = c[i];
        f.play.set(a);
        Games gs;
        gs.set(GameId::kSnake, 5);
        Snake& g = static_cast<Snake&>(*gs.game());
        g.moved(0, f);
        Pilot q;
        take_off(q, g, f, 10);
        int up = 0;
        for (int i = 0; i < 9000; i++) {
            if (g.pellets()) ar_pilot::fly_snake(q, g, 10); else q.to({ 20 + side / 2, 0, -10 }, 8, true);
            f.flown.add(q.p);
            g.step(q.t, q.pose(), f);
            up += g.pellets() > 0;
            if (i % 50 == 0) well_put(g, f);
        }
        if (side > 50) CHECK(up > 8500 && g.best() >= 8);
        else CHECK(!up && say(g, q.t).warn && std::strstr(say(g, q.t).sub, "PLAY AREA"));
    }
}

// All through the session, as the goggles drive it.
static void session() {
    for (GameId id : { GameId::kPopup, GameId::kTower, GameId::kCoins, GameId::kAirRace, GameId::kSnake, GameId::kSkyRock, GameId::kCanyon }) {
        Session s;
        SessionConfig c;
        c.lens = Lens::fisheye_hfov(1920, 1080, 150);
        s.configure(c);
        s.set_layers(false, false, false);
        Extras x;
        x.game = id;
        x.race_level = AirRace::kHard;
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
        if (id == GameId::kTower) CHECK(static_cast<const DiveTower*>(g)->dives() >= 2);
        if (id == GameId::kCoins) CHECK(static_cast<const CoinRun*>(g)->best() > 0);
        if (id == GameId::kAirRace) CHECK(static_cast<const AirRace*>(g)->best() > 2000);
        if (id == GameId::kSnake) CHECK(static_cast<const Snake*>(g)->best() >= 10);
        if (id == GameId::kSkyRock) CHECK(static_cast<const SkyRock*>(g)->lit_passed() >= 5 && static_cast<const SkyRock*>(g)->hits() == 0);
        if (id == GameId::kCanyon) CHECK(static_cast<const Canyon*>(g)->runs() >= 1 && static_cast<const Canyon*>(g)->found() >= 1);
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

// The way flown, kept flight by flight.
static void ghost_lines() {
    Mesh2D mesh;
    SceneState st;
    st.day = false;
    const Lens lens = Lens::fisheye_hfov(1920, 1080, 150);
    Pose p;
    p.att = p.pos = p.north = true;
    p.q = motion::qmul(from_euler(0, 0, 0), camera_mount(0));
    auto fly = [&](GhostLines& g, double y, double from, double to) {
        for (double x = from; x <= to; x += 0.2) { p.p = { x, y, -10 }; g.add(p); }
    };
    auto draw = [&](GhostLines& g, const Vec3& eye, int flights) {
        mesh.clear();
        Pose at = p;
        at.p = eye;
        g.draw(Pen(lens, at, 0.5f, &mesh), 1, flights, st);
        return mesh.vertices();
    };
    GhostLines g;
    fly(g, 0, 0, 100);
    CHECK(!g.flights() && !draw(g, { 0, 0, -10 }, 3));       // the one in the air is not a ghost
    g.end();
    CHECK(g.flights() == 1 && g.points(0) > 40 && g.points(0) <= 51 && draw(g, { 0, 0, -10 }, 1) > 0);
    CHECK(!draw(g, { 0, 0, -10 }, 0) && !draw(g, { 0, 300, -10 }, 1) && !draw(g, { 150, 0, -10 }, 1));   // off; too far; behind
    for (size_t i = 0; i < mesh.v.size(); i++) CHECK(std::isfinite(mesh.v[i]));
    fly(g, 5, 0, 10);
    g.end();
    CHECK(g.flights() == 1);                                 // armed for a moment: not a flight
    for (int i = 1; i < 6; i++) { fly(g, i * 10, 0, 100); g.end(); }
    CHECK(g.flights() == GhostLines::kFlights);
    CHECK(draw(g, { 0, 50, -10 }, 3) > draw(g, { 0, 50, -10 }, 1));
    // The heading or the place not known: nothing taken.
    GhostLines n;
    p.north = false;
    fly(n, 0, 0, 100);
    n.end();
    CHECK(!n.flights());
    p.north = true;
    // A jump is not a line across the field.
    fly(n, 0, 0, 40);
    fly(n, 60, 0, 40);
    n.end();
    CHECK(n.points(0) >= 40);
    CHECK(!draw(n, { 20, 30, -10 }, 1) || [&] {
        for (size_t i = 0; i < mesh.v.size(); i += 6) if (std::fabs(mesh.v[i] - 960) < 40) return false;   // (straight ahead there is none)
        return true;
    }());
    // A long one: bounded, all of it still there, and no more drawn than can be in a picture.
    GhostLines l;
    for (int lap = 0; lap < 60; lap++)
        for (double a = 0; a < 2 * kPi; a += 0.005) { p.p = { 40 * std::cos(a), 40 * std::sin(a), -10.0 - lap * 0.05 }; l.add(p); }
    l.end();
    CHECK(l.points(0) <= GhostLines::kPoints && l.points(0) * l.gap(0) > 60 * 2 * kPi * 40 * 0.9);
    p.q = motion::qmul(from_euler(0, 0, 180), camera_mount(0));   // (from its edge and from past it: it is to the south)
    for (const double x : { 0.0, 25.0, 40.0, 60.0 }) {   // (in the middle: every line as far off as the next)
        int some = 0;
        for (int i = 0; i < 200; i++) {
            const int v = draw(l, { x, -20, -10 }, 1);
            CHECK(v < 650 * 12);
            some += v > 0;
        }
        CHECK(some > 90);
    }
}

// Through the session: the last flight's lines on the next, the battery changed between them.
static void session_lines() {
    Session s;
    SessionConfig c;
    c.lens = Lens::fisheye_hfov(1920, 1080, 150);
    s.configure(c);
    s.set_layers(false, false, false);
    Scene scene;
    Pilot q;
    auto step = [&] { q.feed(s); s.frame(q.t, &scene); };
    auto flight = [&](bool* seen) {
        for (int i = 0; i < 300; i++) { q.to({}, 1, true); step(); }
        s.set_armed(q.t, true);
        *seen = false;
        for (const double t0 = q.t; q.t < t0 + 30;) {
            q.to({ 30 * std::cos(q.t * 0.25), 30 * std::sin(q.t * 0.25), -10 }, 7);
            step();
            *seen |= scene.mesh.vertices() > 0;
        }
        s.set_armed(q.t, false);
    };
    bool seen = false;
    flight(&seen);
    CHECK(!seen && s.ghost_lines().flights() == 1);   // kept with the option off
    Extras x;
    x.lines = 1;
    s.set_extras(x);
    q = Pilot();                                      // the air unit's clock from the start again
    flight(&seen);
    CHECK(seen && s.ghost_lines().flights() == 2);
    x.lines = 0;
    s.set_extras(x);
    step();
    CHECK(scene.mesh.v.empty());
}

// The playground's other stations: the trick box and the loop gate, and the one score.
static void playground() {
    auto stand = [](Pilot& q, Game& g, const Field& f, const Vec3& at, int steps) {   // put there, and left there a moment
        q.p = at;
        q.v = {};
        q.t += 1;
        q.k = (int)std::lround(q.t * 100);
        for (int i = 0; i < steps; i++) { q.steer({}); g.step(q.t, q.pose(), f); }
    };
    auto landed = [](const motion::TrickMove& m, int turns = 1) {
        motion::Trick tr;
        tr.kind = m.kind;
        tr.dir = m.dir;
        tr.turns = turns;
        tr.secs = 0.5;
        tr.points = motion::trick_points(m.kind, turns);
        return tr;
    };
    // Round the loop drawn over the gate, from before it to after it, so many times, in secs each.
    auto loop = [](Pilot& q, Playground& g, const Field& f, int way, double turns, double secs, double side = 0, double r = 5) {
        const Vec3 c = g.gate().c, n = g.gate_normal() * (double)way, up{ 0, 0, -1 }, mid = c + up * r + g.gate().x * side;
        q.t += 1;
        const int steps = (int)(secs * 100 * (turns + 0.2));
        for (int i = 0; i <= steps; i++) {
            const double a = -0.1 * 2 * kPi + 2 * kPi * i / (secs * 100);
            Pose p;
            p.att = p.north = p.pos = true;
            p.p = mid + (up * -std::cos(a) + n * std::sin(a)) * r;
            p.v = (up * std::sin(a) + n * std::cos(a)) * (2 * kPi * r / secs);
            q.t += 0.01;
            g.step(q.t, p, f);
        }
        q.k = (int)std::lround(q.t * 100);
    };
    const std::vector<motion::TrickMove>& moves = motion::trick_moves();
    for (uint32_t seed = 1; seed <= 10; seed++) {
        Field f = field(120, 120);
        if (seed > 6) {   // in a play area
            Area a;
            const Vec3 c[4] = { { -40, -50, -8 }, { 110, -50, -8 }, { 110, 70, -8 }, { -40, 70, -8 } };
            for (const Vec3& p : c) a.c[a.n++] = p;
            f.play.set(a);
        }
        Games gs;
        gs.set(GameId::kTower, seed);
        Playground& g = static_cast<Playground&>(*gs.game());
        Pilot q;
        q.yaw = seed * 40;
        take_off(q, g, f, 10);
        q.to({ 0, 0, -10 }, 3); g.step(q.t, q.pose(), f);
        CHECK(g.up() && g.box_up() && g.gate_up());
        // Apart, off the take-off, in the field, clear of the ground and under the ceiling.
        const Vec3 at[3] = { g.ring(0).c, g.box(), g.gate().c };
        for (int i = 0; i < 3; i++) {
            for (int j = 0; j < i; j++) CHECK(std::hypot(at[i].x - at[j].x, at[i].y - at[j].y) >= Playground::kApartM - 1e-6);
            CHECK(f.out(at[i]) >= DiveTower::kHomeM - 1e-6 && f.inside(at[i], 3));
        }
        // The box's corners and the loop drawn over the gate too, not only their middles.
        for (int i = 0; i < 4; i++) CHECK(f.inside(g.box() + Vec3{ i & 1 ? 6.0 : -6.0, i & 2 ? 6.0 : -6.0, 0 }));
        for (int way = -1; way <= 1; way += 2) CHECK(f.inside(g.gate().c + g.gate_normal() * (5.0 * way)) && f.inside(g.gate().c + g.gate().x * (3.0 * way)));
        CHECK(g.box_side() == 12 && -g.box().z == 16 && -g.gate().c.z == 9 && std::fabs(dot(g.gate_normal(), g.gate().x)) < 1e-9);
        Vec3 map[4];
        CHECK(g.targets(map, 4) == 3 && g.targets(map, 2) == 2);
        const int first = g.asked();
        CHECK(first >= 0 && motion::trick_move_level(moves[first]) == 0 && moves[first].kind != motion::TrickKind::kOrbit);
        const int other = (first + 1) % 4;   // (the library's first are flips and rolls)
        CHECK(moves[other].kind != moves[first].kind || moves[other].dir != moves[first].dir);

        // A trick out of the box is the Trick Score's alone.
        g.trick(q.t, landed(moves[first]));
        CHECK(g.score() == 0 && g.tricks() == 0 && std::strstr(say(g, q.t).title, "PLAYGROUND 0") && std::strstr(say(g, q.t).sub, "BOX: "));
        // In it: any trick its points, the one asked for twice, and then another is asked for.
        stand(q, g, f, g.box(), 30);
        CHECK(!std::strcmp(say(g, q.t).title, moves[first].kind == motion::TrickKind::kFlip ? (moves[first].dir > 0 ? "BACKFLIP" : "FRONT FLIP") : say(g, q.t).title));
        g.trick(q.t, landed(moves[other]));
        const int one = motion::trick_points(moves[other].kind, 1);
        CHECK(g.score() == one && g.tricks() == 1 && g.asked() == first && g.mult() == 1);
        g.trick(q.t, landed(moves[first]));
        CHECK(g.score() == one + 2 * motion::trick_points(moves[first].kind, 1) && g.asked() != first && g.asked() >= 0 && g.mult() == 1);
        CHECK(std::strstr(say(g, q.t).flash, "+"));
        motion::Trick orbit;
        orbit.kind = motion::TrickKind::kOrbit;
        orbit.points = 50;
        const int before = g.score();
        g.trick(q.t, orbit);
        CHECK(g.score() == before);
        // Just out of it, the trick read a moment later still counts; long after, not.
        // (one that is not asked for so early, so its points are not doubled)
        int hard = 0;
        while (motion::trick_move_level(moves[hard]) < 2) hard++;
        const int wild = motion::trick_points(moves[hard].kind, 1);
        stand(q, g, f, g.box() + Vec3{ 30, 0, 0 }, 5);
        g.trick(q.t, landed(moves[hard]));
        CHECK(g.score() == before + wild);
        stand(q, g, f, g.box() + Vec3{ 30, 0, 0 }, 100);
        g.trick(q.t, landed(moves[hard]));
        CHECK(g.score() == before + wild && g.tricks() == 3);

        // The gate: through, over the top and through again is a loop, and soon after the box it counts double.
        const int way = seed % 2 ? 1 : -1;
        g.trick(q.t, landed(moves[hard]));   // (not in the box)
        stand(q, g, f, g.box(), 5);
        g.trick(q.t, landed(moves[hard]));
        const int s0 = g.score();
        loop(q, g, f, way, 1, 3);
        CHECK(g.loops() == 1 && g.mult() == 2 && g.score() - s0 == g.last_points() && g.last_points() >= 2 * 170 && g.last_points() <= 2 * 180);
        CHECK(g.looping() && std::strstr(say(g, q.t).title, "OVER THE TOP") && say(g, q.t).bar > 0.5);
        // Slower is less; twice round is two; off the middle is less.
        stand(q, g, f, g.gate().c + Vec3{ 0, 0, -30 }, 1300);
        CHECK(!g.looping());
        loop(q, g, f, way, 1, 5);
        CHECK(g.loops() == 2 && g.mult() == 1 && g.last_points() >= 95 && g.last_points() <= 105);
        loop(q, g, f, -way, 2, 3);
        CHECK(g.loops() == 4);
        const int middle = g.last_points();
        loop(q, g, f, way, 1, 3, 2.5);
        CHECK(g.loops() == 5 && g.last_points() < middle);
        // Round too wide a way, beside it, or too slowly: none.
        loop(q, g, f, way, 1, 3, 6);
        loop(q, g, f, way, 1, 7);
        CHECK(g.loops() == 5);
        // Through it and round its side at its own height, not over it: none.
        {
            const Vec3 c = g.gate().c, n = g.gate_normal(), x = g.gate().x;
            q.t += 10;
            for (int i = 0; i <= 400; i++) {
                const double a = -0.3 + 2 * kPi * i / 300;
                Pose p;
                p.att = p.north = p.pos = true;
                p.p = c + x * (5 - 5 * std::cos(a)) + n * (5 * std::sin(a));
                q.t += 0.01;
                g.step(q.t, p, f);
            }
            CHECK(g.loops() == 5);
        }
        // Landed: how it went, and the best kept.
        const int total = g.score();
        g.landed(q.t);
        CHECK(g.best_score() == total && g.best_text() == std::to_string(total) + " POINTS");
        CHECK(std::strstr(say(g, q.t + 1).title, "PLAYGROUND") && std::strstr(say(g, q.t + 1).sub, "5 LOOPS") && std::strstr(say(g, q.t + 1).sub, "TRICKS"));
        CHECK(std::strstr(say(g, q.t + 30).sub, "TRICK BOX"));
    }
    // A play area whose edges run across the box's corners: all of the box is in it, or there is no box.
    // (18 m wide there is room for its sides and not for its corners.)
    for (double wide : { 18.0, 26.0 }) {
        int boxes = 0;
        for (uint32_t seed = 1; seed <= 20; seed++) {
            Field f = field();
            Area a;
            const double h = wide / 2 * 0.70710678;
            const Vec3 c[4] = { { -30 + h, -30 - h, -8 }, { 120 + h, 120 - h, -8 }, { 120 - h, 120 + h, -8 }, { -30 - h, -30 + h, -8 } };
            for (const Vec3& p : c) a.c[a.n++] = p;
            f.play.set(a);
            CHECK(f.bounded());
            Games gs;
            gs.set(GameId::kTower, seed);
            Playground& g = static_cast<Playground&>(*gs.game());
            Pilot q;
            take_off(q, g, f, 10);
            for (int i = 0; i < 400; i++) { q.to({ 0, 0, -10 }, 3); g.step(q.t, q.pose(), f); }
            boxes += g.box_up();
            if (g.box_up())
                for (int i = 0; i < 4; i++) CHECK(f.inside(g.box() + Vec3{ i & 1 ? 6.0 : -6.0, i & 2 ? 6.0 : -6.0, 0 }));
        }
        CHECK(wide < 20 ? boxes == 0 : boxes == 20);
    }
    // Under a low ceiling: no tower and no room to loop, a smaller box near the ground that asks for nothing that ends lower.
    Field low = field(120, 18);
    for (uint32_t seed = 1; seed <= 30; seed++) {
        Games gs;
        gs.set(GameId::kTower, seed);
        Playground& g = static_cast<Playground&>(*gs.game());
        Pilot q;
        take_off(q, g, low, 6);
        q.to({ 0, 0, -6 }, 3); g.step(q.t, q.pose(), low);
        CHECK(!g.up() && !g.gate_up() && g.box_up() && g.box_side() == 10 && -g.box().z == 8 && !say(g, q.t).warn);
        stand(q, g, low, g.box(), 5);
        for (int i = 0; i < 12; i++) {
            const motion::TrickKind k = moves[g.asked()].kind;
            CHECK(k != motion::TrickKind::kSplitS && k != motion::TrickKind::kPowerLoop && k != motion::TrickKind::kHalfMatty && k != motion::TrickKind::kOrbit);
            const int was = g.asked();
            g.trick(q.t, landed(moves[was]));
            CHECK(g.asked() != was);
        }
        // Levelled by Betaflight it does not turn over: a yaw spin is all there is to ask for.
        low.angle_mode = true;
        stand(q, g, low, g.box(), 5);
        CHECK(moves[g.asked()].kind == motion::TrickKind::kYawSpin);
        g.trick(q.t, landed(moves[g.asked()]));
        CHECK(moves[g.asked()].kind == motion::TrickKind::kYawSpin);
        low.angle_mode = false;
    }
    // What it draws is bounded, with the quad in the box, at the gate and far off.
    Games gs;
    gs.set(GameId::kTower, 3);
    Playground& g = static_cast<Playground&>(*gs.game());
    const Field f = field();
    Pilot q;
    take_off(q, g, f, 10);
    q.to({ 0, 0, -10 }, 3); g.step(q.t, q.pose(), f);
    SceneState st;
    Scene scene;
    const Lens lens = Lens::fisheye_hfov(1920, 1080, 150);
    for (const Vec3& from : { Vec3{ 0, 0, -10 }, g.box(), g.box() + Vec3{ 14, 3, 2 }, g.gate().c + g.gate_normal() * 12.0, g.ring(0).c + Vec3{ 0, 0, -8 } })
        for (int yaw = 0; yaw < 360; yaw += 30) {
            Pose p = q.pose();
            p.p = from;
            p.q = from_euler(0, -10, yaw);
            scene.clear();
            const Pen pen(lens, p, 0.5f, &scene.mesh);
            g.draw(q.t + yaw * 0.01, pen, st);
            g.labels(q.t, pen, st, &scene);
            CHECK(scene.mesh.vertices() < 30000 && scene.labels <= 3);
            for (float v : scene.mesh.v) if (!std::isfinite(v)) { CHECK(false); break; }
        }
}

// Bando: the building, its gaps, its walls, the dive down its shaft.
static void bando() {
    // Along a straight way from a to b, at so many m/s.
    auto go = [](Bando& g, const Field& f, double* t, const Vec3& a, const Vec3& b, double speed = 12) {
        const double len = norm(b - a);
        const int n = std::max(2, (int)(len / speed * 100));
        *t += 1;   // (not one path with what was before)
        for (int i = 0; i <= n; i++) {
            Pose p;
            p.att = p.north = p.pos = true;
            p.p = a + (b - a) * ((double)i / n);
            p.v = (b - a) * (speed / std::max(1e-9, len));
            *t += 0.01;
            g.step(*t, p, f);
        }
    };
    auto through = [&](Bando& g, const Field& f, double* t, const Bando::Gap& gap, double side = 0, int way = 1) {
        const Vec3 m = g.middle(gap), n = g.normal(gap) * (double)way, x = gap.face == Bando::kSlab ? g.world(1, 0, 0) - g.world(0, 0, 0) : Vec3{ -n.y, n.x, 0 };
        go(g, f, t, m + x * side - n * 3.0, m + x * side + n * 3.0, gap.face == Bando::kSlab ? 4 : 12);   // (no faster down than that: PULL OUT is another test)
    };
    for (uint32_t seed = 1; seed <= 12; seed++) {
        Field f = field(seed % 3 ? 120 : 200, seed % 4 == 0 ? 28 : 120);
        if (seed > 8) {   // in a play area
            Area a;
            const double k = seed == 12 ? 0.5 : 1;
            const Vec3 c[4] = { { -40 * k, -60 * k, -8 }, { 130 * k, -60 * k, -8 }, { 130 * k, 80 * k, -8 }, { -40 * k, 80 * k, -8 } };
            for (const Vec3& p : c) a.c[a.n++] = p;
            f.play.set(a);
        }
        Games gs;
        gs.set(GameId::kBando, seed);
        gs.game()->show_at_once();
        Bando& g = static_cast<Bando&>(*gs.game());
        Pilot q;
        q.yaw = seed * 50;
        take_off(q, g, f, 10);
        q.to({ 0, 0, -10 }, 3); g.step(q.t, q.pose(), f);
        CHECK(g.up());
        if (!g.up()) continue;
        double t = q.t;
        // In the field, off the take-off, over the ground, under the ceiling; smaller where there is less room.
        const int n = g.storeys();
        CHECK(g.bays_x() >= 3 && g.bays_x() <= 5 && g.bays_y() >= 2 && g.bays_y() <= 3 && n == (seed % 4 == 0 ? 2 : 3));
        if (seed <= 8) CHECK(g.bays_x() == 5 && g.bays_y() == 3);
        if (seed == 12) CHECK(g.bays_x() < 5);
        CHECK(g.base() >= Field::kClearM + 1 - 1e-9 && g.base() + g.height() <= f.top() + 1e-9);
        for (int i = 0; i < 4; i++) {
            const Vec3 c = g.world(i & 1 ? g.length() : 0, i & 2 ? g.depth() : 0, 0);
            CHECK(f.inside(c) && f.out(c) >= Bando::kHomeM - 1e-6);
        }
        // Its front is to the take-off.
        const Vec3 front = g.world(g.length() / 2, 0, 0), back = g.world(g.length() / 2, g.depth(), 0);
        CHECK(f.out(front) < f.out(back));
        // A way through each wall on each storey; the shaft's holes one over the other; the lowest floor whole.
        int shaft = 0;
        for (int k = 0; k < n; k++)
            for (int w = 0; w < 4; w++) {
                int open = 0;
                for (int i = 0; i < (w < 2 ? g.bays_x() : g.bays_y()); i++) open += g.wall(w, k, i) != Bando::kSolid;
                CHECK(open >= 1);
            }
        Bando::Gap roof;
        for (int i = 0; i < g.bays_x(); i++)
            for (int j = 0; j < g.bays_y(); j++) {
                CHECK(!g.hole(0, i, j));
                bool all = true;
                for (int l = 1; l <= n; l++) all &= g.hole(l, i, j);
                if (all) { shaft++; roof = { Bando::kSlab, (int8_t)n, (int8_t)i, (int8_t)j }; }
            }
        CHECK(shaft == 1 && g.gaps() >= 4 * n + n);
        CHECK(g.lit() >= 0 && g.gap(g.lit()).face == Bando::kFront);
        Vec3 map[2];
        CHECK(g.targets(map, 2) == 1 && std::strstr(say(g, t).sub, "LIT GAP FRONT, FLOOR"));

        // The lit gap: its points, and another is lit; soon after, the next is worth twice, then three times.
        int total = 0;
        for (int i = 1; i <= 3; i++) {
            const Bando::Gap lit = g.gap(g.lit());
            through(g, f, &t, lit, i == 2 ? 2.5 : 0, lit.face == Bando::kSlab ? -1 : i % 2 ? -1 : 1);
            total += 100 * i;
            CHECK(g.score() == total && g.chain() == i && g.lit_passed() == i && !(g.gap(g.lit()) == lit));
            CHECK(std::strstr(say(g, t).flash, "LIT GAP +") && say(g, t).good && say(g, t).bar > 0.8);
        }
        // Another gap: a little, once; back through it at once, nothing; later, again.
        int other = 0;
        while (other == g.lit() || g.gap(other).face == Bando::kSlab) other++;
        through(g, f, &t, g.gap(other));
        CHECK(g.score() == total + 25);
        through(g, f, &t, g.gap(other), 0, -1);
        CHECK(g.score() == total + 25 && g.passed() == 4);
        t += 3;
        through(g, f, &t, g.gap(other));
        CHECK(g.score() == total + 50 && g.chain() == 3);
        // Through a wall: nothing, said, and the chain is over. Just beside a gap is still the gap.
        Bando::Gap solid;
        for (int w = 0; w < 4 && solid.face < 0; w++)
            for (int k = 0; k < n && solid.face < 0; k++)
                for (int i = 0; i < (w < 2 ? g.bays_x() : g.bays_y()); i++)
                    if (g.wall(w, k, i) == Bando::kSolid) { solid = { (int8_t)w, (int8_t)k, (int8_t)i, 0 }; break; }
        if (solid.face >= 0) {
            t += 5;
            through(g, f, &t, solid);
            CHECK(g.walls() == 1 && g.chain() == 0 && g.score() == total + 50 && std::strstr(say(g, t).flash, "THROUGH A WALL") && !say(g, t).good);
            const Bando::Gap lit = g.gap(g.lit());
            through(g, f, &t, lit, 0, lit.face == Bando::kSlab ? -1 : 1);
            total += 100;
            CHECK(g.chain() == 1 && g.score() == total + 50);
        }
        // Up through the lowest floor is through a floor.
        const int walls = g.walls();
        t += 5;
        go(g, f, &t, g.world(4, 4, -2), g.world(4, 4, 2), 4);
        CHECK(g.walls() == walls + 1 && std::strstr(say(g, t).flash, "THROUGH A FLOOR") && g.inside());
        // Down the shaft from over the roof to the lowest storey: the dive, and each hole a gap.
        t += 20;
        const int s0 = g.score(), dives = g.dives();
        const Vec3 top = g.middle(roof);
        const int lit_in_shaft = g.gap(g.lit()).face == Bando::kSlab && g.gap(g.lit()).i == roof.i && g.gap(g.lit()).j == roof.j;
        go(g, f, &t, top + Vec3{ 0, 0, -4 }, { top.x, top.y, -(g.base() + 3.5) }, 9);
        CHECK(g.dives() == dives + 1 && g.score() - s0 == 250 + 25 * n + (lit_in_shaft ? 75 : 0) && std::strstr(say(g, t).flash, "SHAFT DIVE"));
        // Still falling fast over the lowest floor: pull out.
        CHECK(std::strstr(say(g, t).title, "PULL OUT") && say(g, t).warn);
        // Up the shaft is no dive.
        t += 20;
        go(g, f, &t, { top.x, top.y, -(g.base() + 3.5) }, top + Vec3{ 0, 0, -4 }, 9);
        CHECK(g.dives() == dives + 1);
        // Round it, outside: nothing.
        const int s1 = g.score(), w1 = g.walls();
        t += 5;
        go(g, f, &t, g.world(-6, -6, 5), g.world(g.length() + 6, -6, 5));
        go(g, f, &t, g.world(-6, -6, g.height() + 3), g.world(g.length() + 6, g.depth() + 6, g.height() + 3));
        CHECK(g.score() == s1 && g.walls() == w1 && !g.inside());
        // Landed: how it went, and the best kept.
        g.landed(t);
        CHECK(g.best() == s1 && g.best_text() == std::to_string(s1) + " POINTS" && std::strstr(say(g, t + 1).sub, "GAPS") && std::strstr(say(g, t + 1).sub, "1 DIVE "));
        CHECK(std::strstr(say(g, t + 30).sub, "TAKE OFF"));

        // What it draws is bounded and finite, from outside, inside and against a wall.
        g.step(t + 40, q.pose(), f);
        q.t = t + 40;
        take_off(q, g, f, 10);
        for (int i = 0; i < 300 && !g.up(); i++) { q.to({ 0, 0, -10 }, 3); g.step(q.t, q.pose(), f); }
        CHECK(g.up());
        SceneState st;
        Scene scene;
        const Lens lens = Lens::fisheye_hfov(1920, 1080, 150);
        int most = 0;
        for (const Vec3& from : { Vec3{ 0, 0, -10 }, g.world(g.length() / 2, g.depth() / 2, 3.5), g.world(g.length() / 2, 0.6, 3.5), g.world(4, 4, g.height() + 6),
                                  g.world(-10, -10, g.height() / 2), g.world(g.length() / 2, g.depth() / 2, g.height() - 0.3) })
            for (int yaw = 0; yaw < 360; yaw += 45)
                for (int pitch = -60; pitch <= 60; pitch += 60) {
                    Pose p = q.pose();
                    p.p = from;
                    p.q = from_euler(0, pitch, yaw);
                    scene.clear();
                    const Pen pen(lens, p, 0.5f, &scene.mesh);
                    g.draw(q.t, pen, st);
                    most = std::max(most, scene.mesh.vertices());
                    for (float v : scene.mesh.v) if (!std::isfinite(v)) { CHECK(false); break; }
                }
        CHECK(most > 1000 && most < 40000);
        if (seed == 1) std::printf("bando: %d vertices at most\n", most);
    }
    // No room for a storey under the ceiling, or in the play area: it says so, and puts nothing up.
    for (int which = 0; which < 2; which++) {
        Field f = which ? field() : field(120, 14);
        if (which) {
            Area a;
            const Vec3 c[4] = { { -20, -20, -8 }, { 40, -20, -8 }, { 40, 30, -8 }, { -20, 30, -8 } };
            for (const Vec3& p : c) a.c[a.n++] = p;
            f.play.set(a);
        }
        Games gs;
        gs.set(GameId::kBando, 5);
        gs.game()->show_at_once();
        Bando& g = static_cast<Bando&>(*gs.game());
        Pilot q;
        take_off(q, g, f, 6);
        for (int i = 0; i < 300; i++) { q.to({ 0, 0, -6 }, 3); g.step(q.t, q.pose(), f); }
        CHECK(!g.up() && say(g, q.t).warn && std::strstr(say(g, q.t).sub, which ? "TOO SMALL" : "CEILING"));
    }
}

// Bando on the ground: its walls reach it everywhere on a slope, nothing of it to fly through is nearer to
// it than on the level, and what is found out about the ground later is not seen to move it.
static void bando_ground() {
    struct Rig {
        Field f;
        Games gs;
        Pilot q;
        double t = 0;
        double a = 0, b = 0, z = 0;                 // the ground: down, and its slopes
        Rig(uint32_t seed, const Field& from) : f(from) { gs.set(GameId::kBando, seed); gs.game()->show_at_once(); }
        Bando& g() { return static_cast<Bando&>(*gs.game()); }
        void know(const Vec3& p) { f.ground.ok = true; f.ground.a = a; f.ground.b = b; f.ground.x = p.x; f.ground.y = p.y; f.ground.z = z + a * p.x + b * p.y; }
        double ground(const Vec3& p) const { return -(z + a * p.x + b * p.y); }   // over the take-off
        // At p for so long, looking at the building or straight away from it.
        void stay(const Vec3& p, double secs, bool look, bool known = true) {
            Pose o;
            o.att = o.north = o.pos = true;
            o.p = p;
            const Vec3 to = (g().world(g().length() / 2, g().depth() / 2, 0) - p) * (look ? 1.0 : -1.0);
            o.q = motion::qmul(from_euler(0, 0, std::atan2(to.y, to.x) / kDeg), camera_mount(0));
            for (const double end = t + secs; t < end;) {
                t += 0.01;
                if (known) know(p);
                g().step(t, o, f);
            }
        }
        double worst() {                            // from its foot to the ground, the most over all of its walls
            double most = 0;
            for (int i = 0; i <= 20; i++)
                for (int w = 0; w < 4; w++) {
                    const double x = w < 2 ? g().length() * i / 20 : w == 2 ? 0 : g().length(), y = w >= 2 ? g().depth() * i / 20 : w == 0 ? 0 : g().depth();
                    const Vec3 p = g().world(x, y, 0);
                    most = std::max(most, std::fabs(g().base() + g().foot(x, y) - ground(p)));
                }
            return most;
        }
        double high() {                             // the highest ground under it
            double h = -1e9;
            for (int i = 0; i < 4; i++) h = std::max(h, ground(g().world(i & 1 ? g().length() : 0, i & 2 ? g().depth() : 0, 0)));
            return h;
        }
        bool clear() { return g().lit() >= 0 && g().base() + g().gap(g().lit()).level * Bando::kStoreyM - high() >= Field::kClearM - 1e-6; }
        bool put_up() {
            take_off(q, g(), f, 10);
            for (int i = 0; i < 300 && !g().up(); i++) { q.to({ 0, 0, -10 }, 3); g().step(q.t, q.pose(), f); }
            t = q.t;
            return g().up();
        }
    };
    const double kSlope[5][3] = { { 0, 0, 0 }, { 0.08, 0.05, 0 }, { -0.07, 0.06, 0 }, { 0.02, -0.10, 1.5 }, { -0.05, -0.05, -2 } };
    for (int i = 0; i < 5; i++)
        for (uint32_t seed = 1; seed <= 4; seed++) {
            Rig r(seed, field());
            Bando& g = r.g();
            r.a = kSlope[i][0]; r.b = kSlope[i][1]; r.z = kSlope[i][2];
            CHECK(r.put_up());
            if (!g.up()) continue;
            // Not known yet: as high as the take-off, its lowest floor as far over that as ever.
            CHECK(std::fabs(g.base() - 4) < 1e-9 && std::fabs(g.base() + g.foot(3, 3)) < 1e-9);
            // Found while it is looked at: its floors stay, its foot goes there, never by more than a crawl.
            const Vec3 from = g.world(g.length() / 2, -45, 8);
            const double base = g.base();
            double was[4], fast = 0;
            auto feet = [&](double* o) { for (int k = 0; k < 4; k++) o[k] = g.foot(k & 1 ? g.length() : 0, k & 2 ? g.depth() : 0); };
            feet(was);
            for (int k = 0; k < 500; k++) {
                r.stay(from, 0.1, true);
                double now[4];
                feet(now);
                for (int c = 0; c < 4; c++) { fast = std::max(fast, std::fabs(now[c] - was[c]) / 0.1); was[c] = now[c]; }
                CHECK(g.base() == base && r.clear());      // no gap too near to the ground is lit
            }
            CHECK(fast < Bando::kCreepMostMs * 1.2);
            if (r.high() < base - Bando::kPlinthM) CHECK(r.worst() < 0.2);
            // Behind the pilot, and far enough: all of it is right, and as high over the ground as on the level.
            r.stay(g.world(g.length() / 2, -70, 8), 0.1, false);
            CHECK(g.base() - r.high() >= Field::kClearM + Bando::kOverLowM - Bando::kLiftM - 1e-9 && g.base() >= base);
            CHECK(r.worst() < 0.2 && r.clear() && g.base() + g.height() <= r.f.top() + 1e-9);
            for (int k = 0; k < 4; k++) CHECK(g.foot(k & 1 ? g.length() : 0, k & 2 ? g.depth() : 0) <= -Bando::kPlinthM);
            // And the pilot in it: nothing jumps, and the ground lost again leaves it.
            const double b1 = g.base(), f1 = g.foot(5, 5);
            r.f.ground.ok = false;
            r.stay(g.world(g.length() / 2, g.depth() / 2, 3), 2, true, false);
            CHECK(g.base() == b1 && g.foot(5, 5) == f1);
            // Its foot is closed: through that is through a wall, under the ground it stands on is not.
            const int walls = g.walls(), passed = g.passed();
            auto cross = [&](double h) {
                r.t += 2;
                for (int k = 0; k <= 50; k++) { Pose p; p.att = p.north = p.pos = true; p.p = g.world(12, -3 + 0.12 * k, h); r.t += 0.01; g.step(r.t, p, r.f); }
            };
            if (g.foot(12, 0) < -2.5) {
                cross(-2);
                CHECK(g.walls() == walls + 1 && g.passed() == passed && std::strstr(say(g, r.t).flash, "THROUGH A WALL"));
            }
            cross(g.foot(12, 0) - 1);
            CHECK(g.walls() <= walls + 1 && g.passed() == passed);
            // Its walls are drawn down to the ground and past it: the lowest that is dark in the picture is under where they meet.
            Pose p;
            p.att = p.north = p.pos = true;
            p.p = g.world(g.length() / 2, -30, 6);
            const Vec3 to = g.world(g.length() / 2, 0, 0) - p.p;
            p.q = motion::qmul(from_euler(0, 0, std::atan2(to.y, to.x) / kDeg), camera_mount(0));
            Scene scene;
            const Lens lens = Lens::fisheye_hfov(1920, 1080, 127);
            const Pen pen(lens, p, 0.5f, &scene.mesh);
            g.draw(r.t, pen, SceneState());
            for (int k = 1; k < 10; k++) {
                double u, v, u1, v1;
                const double x = g.length() * k / 10;
                CHECK(pen.point(g.world(x, 0, g.foot(x, 0)), &u, &v) && pen.point(g.world(x, 0, g.foot(x, 0) - 0.8 * Bando::kUnderM), &u1, &v1));
                const std::vector<float>& m = scene.mesh.v;
                auto dark = [&](double px, double py) {          // the most that covers there
                    float most = 0;
                    for (size_t n = 0; n + 18 <= m.size(); n += 18) {
                        const float *A = &m[n], *B = A + 6, *C = A + 12;
                        auto side = [&](const float* i, const float* j) { return (j[0] - i[0]) * (py - i[1]) - (j[1] - i[1]) * (px - i[0]); };
                        const double s0 = side(A, B), s1 = side(B, C), s2 = side(C, A);
                        if ((s0 >= 0 && s1 >= 0 && s2 >= 0) || (s0 <= 0 && s1 <= 0 && s2 <= 0)) most = std::max(most, std::min({ A[5], B[5], C[5] }));
                    }
                    return most;
                };
                CHECK(dark(u, v) > 0.5f && dark(u1, v1) > 0.5f);
            }
        }
    // Under a low ceiling there is no room to lift it: with the ground too near, no gap is lit rather than a low one.
    Rig r(5, field(120, 18));
    CHECK(r.put_up() && r.g().storeys() == 1);
    r.z = -3;
    r.stay(r.g().world(r.g().length() / 2, -40, 8), 1, true);
    CHECK(r.g().lit() < 0 || r.clear());
    r.stay(r.g().world(r.g().length() / 2, -70, 8), 1, false);
    CHECK(r.g().lit() < 0 ? say(r.g(), r.t).warn && std::strstr(say(r.g(), r.t).sub, "TOO NEAR THE GROUND") : r.clear());
    CHECK(r.g().base() + r.g().height() <= r.f.top() + 1e-9);
}

// The Companion's "Solid walls": what the walls of both cover, less and more, and never all of the picture.
static void solid_walls() {
    for (const GameId id : { GameId::kBando, GameId::kSkyRock, GameId::kCanyon }) {
        Field f = field(200);
        Games gs;
        Pilot q;
        gs.set(id, 3);
        gs.game()->show_at_once();
        Game& g = *gs.game();
        take_off(q, g, f, 10);
        for (int i = 0; i < 1500; i++) { q.to({ 0, 0, -10 }, 3); g.step(q.t, q.pose(), f); }
        Vec3 at[2];
        CHECK(g.targets(at, 1) == 1);
        Pose p;
        p.att = p.north = p.pos = true;
        p.p = { 0, 0, -10 };
        const Vec3 to = at[0] - p.p;
        p.q = motion::qmul(from_euler(0, 0, std::atan2(to.y, to.x) / kDeg), camera_mount(0));
        const Lens lens = Lens::fisheye_hfov(1920, 1080, 127);
        double sum[3];
        size_t size[3];
        const float k[3] = { 0.5f, 1, 1.4f };
        for (int i = 0; i < 3; i++) {
            Scene s;
            SceneState st;
            st.cover = k[i];
            CHECK(st.covers(0.9f) <= 0.95f);
            g.draw(q.t, Pen(lens, p, 0.5f, &s.mesh), st);
            sum[i] = 0;
            size[i] = s.mesh.v.size();
            for (size_t n = 5; n < s.mesh.v.size(); n += 6) { sum[i] += s.mesh.v[n]; CHECK(s.mesh.v[n] <= 1); }
        }
        CHECK(size[0] > 600 && size[0] == size[1] && size[1] == size[2] && sum[0] < 0.95 * sum[1] && sum[2] > 1.01 * sum[1]);
    }
}

// Floating Island: where it hangs, its tunnels, its stone, what counts, and how it is drawn.
static void sky_rock() {
    auto rock = [](Games& gs) -> SkyRock& { return static_cast<SkyRock&>(*gs.game()); };
    auto wait = [](Pilot& q, SkyRock& g, const Field& f) {   // (it looks for a shape for some pictures)
        take_off(q, g, f, 10);
        for (int i = 0; i < 1500 && !g.up(); i++) { q.to({ 0, 0, -10 }, 3, true); g.step(q.t, q.pose(), f); }
    };
    auto area = [](Field& f, double x0, double y0, double x1, double y1) {
        Area a;
        const Vec3 c[4] = { { x0, y0, -8 }, { x1, y0, -8 }, { x1, y1, -8 }, { x0, y1, -8 } };
        for (const Vec3& p : c) a.c[a.n++] = p;
        f.play.set(a);
    };
    int kinds[4] = {}, sizes[5] = {}, count[SkyRock::kTunnels + 1] = {};
    for (uint32_t seed = 1; seed <= 60; seed++) {
        // Under 120 m, and under ceilings that leave less and less; on the open field, in a big area, in a small one.
        Field f = field(seed % 3 ? 120 : 200, seed % 5 == 1 ? 37 : seed % 5 == 2 ? 33 : seed % 5 == 3 ? 26 : 120);
        if (seed % 4 == 1) area(f, -60, -70, 130, 90);
        if (seed % 4 == 2) area(f, -12, -28, 100, 28);
        if (seed % 4 == 3) area(f, -50, -36, 125, 36);
        if (seed % 6 == 0) {   // ground that climbs away from the take-off
            f.ground.ok = true;
            f.ground.a = -0.06;
        }
        Games gs;
        gs.set(GameId::kSkyRock, seed);
        gs.game()->show_at_once();
        SkyRock& g = rock(gs);
        Pilot q;
        q.yaw = seed * 50;
        wait(q, g, f);
        CHECK(g.up());
        if (!g.up()) { std::printf("seed %u: %s\n", seed, say(g, q.t).sub); continue; }
        sizes[g.size()]++;
        count[g.tunnels()]++;
        // All of it, its collars too: in the field, off the take-off, over the least height and the ground, under the ceiling.
        auto inside = [&](const Vec3& c) {
            const double up = -c.z;
            return f.inside(c, -1e-6) && f.out(c) >= SkyRock::kHomeM - 1e-6 && up >= f.low + SkyRock::kOverLowM + f.rise(c) - 1e-6 && up <= f.top() + 1e-6;
        };
        bool all = true;
        for (int i = 0; i < g.corners(); i++) all &= inside(g.corner(i));
        CHECK(all && g.bottom() >= Field::kClearM + 1 - 1e-6 && g.top() <= f.top() + 1e-6);
        // Two to four tunnels, one of them not just straight; each high over the ground, wide enough, open, and whole between its ends.
        CHECK(g.tunnels() >= 2 && g.tunnels() <= SkyRock::kTunnels);
        bool bent = false;
        for (int i = 0; i < g.tunnels(); i++) {
            const SkyRock::Tunnel& u = g.tunnel(i);
            kinds[u.kind]++;
            bent |= u.kind == SkyRock::kCurved || u.kind == SkyRock::kSloping;
            CHECK(u.r >= 3 && u.n >= 4);
            bool open = true, whole = true, wide = true;
            for (int k = 0; k + 1 < u.n; k++)
                for (double x = 0; x < 1; x += 0.25) {
                    const Vec3 p = lerp(u.at[k], u.at[k + 1], x);
                    open &= !g.in_stone(p) && g.tunnel_at(p) == i;
                    CHECK(-p.z > Field::kClearM + 6);
                }
            for (int k = 0; k < u.n; k++)
                for (int s = 0; s < SkyRock::kSides; s++) {
                    // Its flat sides are nowhere nearer than its radius, and in the middle of it there is stone behind them.
                    const Vec3 a = u.wall[k][s] - u.at[k], b = u.wall[k][(s + 1) % SkyRock::kSides] - u.at[k], d = b - a;
                    wide &= norm(a - d * (dot(a, d) / dot(d, d))) >= u.r - 1e-6;
                    if (k == u.n / 2) whole &= g.in_stone(u.at[k] + a * ((u.r + 0.9) / norm(a)));
                }
            CHECK(open && whole && wide);
            for (int e = 0; e < 2; e++) {
                all = true;
                for (const Vec3& p : u.rim[e]) all &= inside(p);
                CHECK(all && std::fabs(norm(u.out[e]) - 1) < 1e-9);
                for (double d = 0.5; d < 9; d += 0.5) CHECK(!g.in_stone(u.mouth(e) + u.out[e] * d));   // nothing before it
            }
            for (int j = 0; j < i; j++) {   // stone between two of them
                double least = 1e9;
                for (int k = 0; k < u.n; k++) for (int m = 0; m < g.tunnel(j).n; m++) least = std::min(least, norm(u.at[k] - g.tunnel(j).at[m]));
                CHECK(least >= u.r + g.tunnel(j).r + 1.5);
            }
        }
        CHECK(bent);
        CHECK(g.lit() >= 0 && std::strstr(say(g, q.t).sub, "LIT: "));
        Vec3 to[2];
        CHECK(g.targets(to, 2) == 2 && norm(to[0] - g.tunnel(g.lit()).mouth(g.lit_end())) < 1e-9);

        // The quad flies every tunnel both ways (the shaft down alone), and touches nothing.
        for (int i = 0; i < g.tunnels(); i++)
            for (int e = 0; e < (g.tunnel(i).kind == SkyRock::kShaft ? 1 : 2); e++) {
                const int passed = g.passed();
                double worst = 0;
                for (const double t1 = q.t + 90; q.t < t1 && g.passed() == passed;) {
                    ar_pilot::fly_tunnel(q, g, i, e, 11);
                    g.step(q.t, q.pose(), f);
                    if (g.in_stone(q.p)) worst = 1;
                }
                for (int k = 0; k < 400; k++) { q.steer(g.tunnel(i).out[1 - e] * 6); g.step(q.t, q.pose(), f); if (k > 150 && g.tunnel_at(q.p, 3) < 0) break; }
                CHECK(g.passed() == passed + 1 && g.hits() == 0 && worst == 0);
                if (g.hits()) { std::printf("seed %u tunnel %d (%d) from %d\n", seed, i, g.tunnel(i).kind, e); return; }
            }
        if (seed > 24) continue;

        // The lit ones: their points, and the next sooner after is worth more. As it says it.
        g.restart(q.t);
        for (int i = 0; i < 1500 && !g.up(); i++) { q.to({ 0, 0, -14 }, 8); g.step(q.t, q.pose(), f); }
        CHECK(g.up() && g.score() == 0);
        CHECK(std::hypot(q.p.x - g.middle().x, q.p.y - g.middle().y) > g.half() + SkyRock::kClearM - 1);   // never round the quad
        int total = 0;
        for (int i = 1; i <= 3 && g.up(); i++) {
            const int lit = g.lit(), worth = SkyRock::points_of(g.tunnel(lit).kind), chain = g.chain();
            const double t0 = q.t;
            for (const double t1 = q.t + 90; q.t < t1 && g.lit_passed() < i;) { ar_pilot::fly_rock(q, g, 13); g.step(q.t, q.pose(), f); }
            CHECK(g.lit_passed() == i && g.passed() == i && g.lit() != lit);
            CHECK(g.chain() == 1 || (g.chain() == chain + 1 && q.t - t0 <= SkyRock::kChainS + 0.1));
            total += worth * g.chain();
            CHECK(g.score() == total && std::strstr(say(g, q.t).flash, " +") && say(g, q.t).good && say(g, q.t).bar > 0.9);
        }
        // Another way round, or another tunnel, a little; the same again at once nothing; turned round in it, nothing.
        double t = q.t;
        auto go = [&](const Vec3& a, const Vec3& b, bool on) {   // straight, at 10 m/s; on: from where it was
            const int n = std::max(2, (int)(norm(b - a) * 10));
            if (!on) t += 1;
            for (int i = on; i <= n; i++) {
                Pose p;
                p.att = p.north = p.pos = true;
                p.p = lerp(a, b, (double)i / n);
                p.v = (b - a) * (10 / std::max(1e-9, norm(b - a)));
                p.v.z = std::min(p.v.z, 5.0);
                t += 0.01;
                g.step(t, p, f);
            }
        };
        auto along = [&](int which, int from, int stop) {        // down its middle; stop: only so many points in, and back
            const SkyRock::Tunnel& u = g.tunnel(which);
            auto at = [&](int k) { return from ? u.at[u.n - 1 - k] : u.at[k]; };
            Vec3 last = at(0) + u.out[from] * 4;
            go(last, at(0), false);
            const int n = stop ? stop : u.n - 1;
            for (int k = 1; k <= n; k++) go(at(k - 1), at(k), true);
            if (stop) for (int k = stop; k > 0; k--) go(at(k), at(k - 1), true);
            const int e = stop ? from : 1 - from;
            go(u.mouth(e), u.mouth(e) + u.out[e] * 4, true);
        };
        const int lit = g.lit(), wrong = 1 - g.lit_end(), s0 = g.score(), n0 = g.passed();
        t += 5;
        along(lit, wrong, 0);
        CHECK(g.score() == s0 + SkyRock::kOtherPoints && g.passed() == n0 + 1 && g.lit() == lit && g.hits() == 0);
        along(lit, g.lit_end(), 2);
        CHECK(g.passed() == n0 + 1 && g.running() < 0 && g.lit() == lit);
        // Into the stone: nothing, said, and the chain is over; once, however long it is in it.
        for (int i = 0; i < 6; i++) {
            const int hits = g.hits();
            const Vec3 m = g.middle(), side = m + Vec3{ std::cos(i * 1.05), std::sin(i * 1.05), 0 } * (g.half() + 6);
            Vec3 in = side + (m - side) * 0.75;
            bool open = false;
            for (double k = 0; k <= 1; k += 0.01) {
                const Vec3 p = lerp(side, in, k);
                open |= g.tunnel_at(p, 2) >= 0;
                for (int j = 0; j < g.tunnels(); j++) for (int e = 0; e < 2; e++) open |= norm(p - g.tunnel(j).mouth(e)) < 9;
            }
            if (open || !g.in_stone(in)) continue;
            for (double k = 0; k <= 1; k += 0.01) if (g.in_stone(lerp(side, in, k))) { in = lerp(side, in, std::min(1.0, k + 0.04)); break; }   // (just into it)
            t += 3;
            go(side, in, false);
            CHECK(g.hits() == hits + 1 && g.chain() == 0 && std::strstr(say(g, t).flash, "INTO THE ROCK") && !say(g, t).good);
        }
        // Out through a tunnel's side: a hit, and no pass.
        {
            const int hits = g.hits(), passed = g.passed();
            const SkyRock::Tunnel& u = g.tunnel(0);
            t += 5;
            go(u.at[0] + u.out[0] * 3, u.at[0], false);
            for (int k = 1; k <= u.n / 2; k++) go(u.at[k - 1], u.at[k], true);
            Vec3 a;                      // to a side where no other tunnel is just behind the wall
            for (int s = 0; s < SkyRock::kSides; s++) {
                const Vec3 to = u.wall[u.n / 2][s] - u.at[u.n / 2];
                bool other = false;
                for (int j = 1; j < g.tunnels(); j++) for (int m = 0; m < g.tunnel(j).n; m++) other |= norm(u.at[u.n / 2] + to * (4.8 / norm(to)) - g.tunnel(j).at[m]) < 5.5;
                if (!other) a = to;
            }
            CHECK(g.running() == 0);
            go(u.at[u.n / 2], u.at[u.n / 2] + a * ((u.r + 1.0) / norm(a)), true);
            CHECK(g.hits() == hits);     // (as far as the GPS may be off, still the tunnel)
            go(u.at[u.n / 2] + a * ((u.r + 1.0) / norm(a)), u.at[u.n / 2] + a * ((u.r + 1.75) / norm(a)), true);
            CHECK(g.hits() == hits + 1 && g.running() < 0 && g.passed() == passed);
        }
        // Down the shaft too fast to get round: pull out.
        for (int i = 0; i < g.tunnels(); i++)
            if (g.tunnel(i).kind == SkyRock::kShaft) {
                const SkyRock::Tunnel& u = g.tunnel(i);
                bool said = false;
                Pose p;
                p.att = p.north = p.pos = true;
                p.v = { 0, 0, 16 };
                t += 5;
                for (double d = -4; d < 6; d += 0.16) { p.p = u.at[0] + Vec3{ 0, 0, d }; t += 0.01; g.step(t, p, f); said |= std::strstr(say(g, t).title, "PULL OUT") && say(g, t).warn; }
                CHECK(said);
            }
        // Landed: how it went, the best kept.
        const int score = g.score();
        g.landed(t);
        CHECK(!g.up() && g.best() >= score && g.best_text() == std::to_string(g.best()) + " POINTS" && std::strstr(say(g, t + 1).sub, "TUNNEL"));
        CHECK(std::strstr(say(g, t + 30).sub, "TAKE OFF"));
    }
    CHECK(kinds[SkyRock::kStraight] > 5 && kinds[SkyRock::kSloping] > 5 && kinds[SkyRock::kCurved] > 20 && kinds[SkyRock::kShaft] > 10);
    CHECK(sizes[0] > 5 && sizes[1] > 2 && sizes[2] > 2 && sizes[3] + sizes[4] > 2 && count[2] > 5 && count[3] > 5 && count[4] > 0);

    // Drawn: finite, bounded, the same shape for the same seed, and nothing asked of the memory once it has been.
    int outside = 0, within = 0;
    for (uint32_t seed = 1; seed <= 6; seed++) {
        const Field f = field(200, 120);
        Games gs;
        gs.set(GameId::kSkyRock, seed);
        gs.game()->show_at_once();
        SkyRock& g = rock(gs);
        Pilot q;
        wait(q, g, f);
        if (!g.up()) { CHECK(false); continue; }
        SceneState st;
        Scene scene;
        const Lens lens = Lens::fisheye_hfov(1920, 1080, 150);
        auto look = [&](const Vec3& from, double yaw, double pitch) {
            Pose p = q.pose();
            p.p = from;
            p.q = motion::qmul(from_euler(0, pitch, yaw), camera_mount(0));
            scene.clear();
            const Pen pen(lens, p, 0.5f, &scene.mesh);
            g.draw(q.t, pen, st);
            g.labels(q.t, pen, st, &scene);
            for (float v : scene.mesh.v) if (!std::isfinite(v)) { CHECK(false); break; }
            return scene.mesh.vertices();
        };
        for (int a = 0; a < 360; a += 30)
            for (const double r : { 3.0, 12.0, 40.0 })
                for (const double h : { -15.0, 0.0, 22.0 }) {
                    const Vec3 m = g.middle(), p = { m.x + (g.half() + r) * std::cos(a * kDeg), m.y + (g.half() + r) * std::sin(a * kDeg), m.z - h };
                    outside = std::max(outside, look(p, a + 180, -std::atan2(h, g.half() + r) / kDeg));
                }
        for (int i = 0; i < g.tunnels(); i++)
            for (int k = 0; k < g.tunnel(i).n; k++)
                for (int yaw = 0; yaw < 360; yaw += 60)
                    for (int pitch = -60; pitch <= 60; pitch += 60) within = std::max(within, look(g.tunnel(i).at[k] + Vec3{ 0.7, 0, 0.9 }, yaw, pitch));
        // In the stone itself it is only lines: the picture is not covered.
        look(g.tunnel(0).at[g.tunnel(0).n / 2] + (g.tunnel(0).wall[g.tunnel(0).n / 2][1] - g.tunnel(0).at[g.tunnel(0).n / 2]) * 1.7, 0, 0);
        CHECK(!g.in_stone(q.p));
    }
    CHECK(outside > 1000 && outside <= 7000 && within > 1000 && within <= 16600);
    std::printf("floating island: %d vertices at most from outside, %d from inside; rocks of 2, 3, 4 tunnels: %d %d %d; of each size: %d %d %d %d %d\n", outside, within, count[2], count[3], count[4], sizes[0], sizes[1], sizes[2], sizes[3], sizes[4]);

    // No room: under the ceiling, in the area; indoors. It says so, and puts nothing up.
    for (int which = 0; which < 3; which++) {
        Field f = which ? field() : field(120, 22);
        if (which == 1) area(f, -20, -20, 40, 30);
        f.room.on = which == 2;
        Games gs;
        gs.set(GameId::kSkyRock, 5);
        gs.game()->show_at_once();
        SkyRock& g = rock(gs);
        Pilot q;
        take_off(q, g, f, 6);
        for (int i = 0; i < 400; i++) { q.to({ 0, 0, -6 }, 3); g.step(q.t, q.pose(), f); }
        CHECK(!g.up() && say(g, q.t).warn && std::strstr(say(g, q.t).sub, which == 0 ? "CEILING" : which == 1 ? "TOO SMALL" : "NOT INDOORS"));
    }
}

// ---- the low-poly look (AR panel > ART STYLE)

// How much of the picture is still seen through a mesh at a pixel: 1, nothing drawn there.
static double seen_through(const Mesh2D& m, double x, double y) {
    double left = 1;
    for (size_t i = 0; i + 18 <= m.v.size(); i += 18) {
        const float *a = &m.v[i], *b = a + 6, *c = a + 12;
        const double d = ((double)b[1] - c[1]) * (a[0] - c[0]) + ((double)c[0] - b[0]) * (a[1] - c[1]);
        if (std::fabs(d) < 1e-9) continue;
        const double p = (((double)b[1] - c[1]) * (x - c[0]) + ((double)c[0] - b[0]) * (y - c[1])) / d;
        const double q = (((double)c[1] - a[1]) * (x - c[0]) + ((double)a[0] - c[0]) * (y - c[1])) / d;
        if (p < 0 || q < 0 || p + q > 1) continue;
        left *= 1 - (p * a[5] + q * b[5] + (1 - p - q) * c[5]);
    }
    return left;
}

static Pose eye_at(const Vec3& from, const Vec3& to) {
    Pose p;
    p.att = p.north = p.pos = true;
    p.p = from;
    const Vec3 d = to - from;
    p.q = motion::qmul(from_euler(0, -std::atan2(d.z, std::hypot(d.x, d.y)) / kDeg, std::atan2(d.y, d.x) / kDeg), camera_mount(0));
    return p;
}

// What looks solid is solid and what looks open is open: the island's painted faces lie on the rock and over
// none of its mouths, and what stands on it is off them; rays through the rock and past it, through the
// building's walls and its gaps, and through a gate, are covered and free as the game has it.
static void low_poly() {
    const Lens lens = Lens::fisheye_hfov(1920, 1080, 127);
    SceneState low;
    low.look = Look::kLowPoly;
    CHECK(SceneState().look == Look::kNeon);
    int solid_rays = 0, slivers = 0, open_rays = 0, most = 0, inside = 0, houses = 0, props = 0, facets = 0;
    for (uint32_t seed = 1; seed <= 16; seed++) {
        const Field f = field(200, seed % 4 == 1 ? 37 : seed % 4 == 2 ? 26 : 120);
        Games gs;
        gs.set(GameId::kSkyRock, seed);
        gs.game()->show_at_once();
        const SkyRock& g = static_cast<const SkyRock&>(*gs.game());
        Pilot q;
        take_off(q, *gs.game(), f, 10);
        for (int i = 0; i < 1500 && !g.up(); i++) { q.to({ 0, 0, -10 }, 3, true); gs.game()->step(q.t, q.pose(), f); }
        CHECK(g.up() && g.painted() > 100);
        if (!g.up()) continue;
        int off = 0, over = 0;
        for (int i = 0; i < g.painted(); i++) {
            const Vec3* v;
            const int n = g.painted(i, &v);
            CHECK(n >= 3);
            Vec3 c, across;
            for (int k = 0; k < n; k++) c = c + v[k] * (1.0 / n);
            for (int k = 0; k < n; k++) {
                const Vec3 a = v[k] - c, b = v[(k + 1) % n] - c;
                across = across + Vec3{ a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
            }
            if (norm(across) < 0.1) continue;                      // (a sliver)
            const Vec3 by = across * (0.02 / norm(across));
            facets++;
            // On the rock, not in the air. (Some of it is left in a tunnel, behind its mouth: the tunnel is drawn over that.)
            off += !g.in_stone(c + by) && !g.in_stone(c - by) && g.tunnel_at(c) < 0;
            for (int w = 0; w < g.tunnels(); w++)
                for (int e = 0; e < 2; e++) {                      // over no mouth's opening
                    const Vec3 m = c - g.tunnel(w).mouth(e), o = g.tunnel(w).out[e];
                    over += dot(m, o) > -0.5 && dot(m, o) < 6 && norm(m - o * dot(m, o)) < g.tunnel(w).r;
                }
        }
        CHECK(off == 0 && over == 0);
        for (int i = 0; i < g.props().count(); i++) {
            const lowpoly::Props::Prop& p = g.props()[i];
            props++;
            houses += p.kind == lowpoly::Props::kHouse;
            CHECK(g.in_stone(p.at + Vec3{ 0, 0, 0.6 }) && -p.at.z + p.h * 1.12 <= f.top() + 1e-6);   // on the rock, and under the ceiling
            for (int w = 0; w < g.tunnels(); w++)
                for (int e = 0; e < 2; e++)
                    for (double d = 0; d < 12; d += 0.5) {         // off the way in and out
                        const Vec3 m = g.tunnel(w).mouth(e) + g.tunnel(w).out[e] * d;
                        const double up = p.at.z - m.z;            // (how far over its foot)
                        if (up > -g.tunnel(w).r && up < p.h + g.tunnel(w).r) CHECK(std::hypot(m.x - p.at.x, m.y - p.at.y) > g.tunnel(w).r + p.r);
                    }
        }
        // Rays from round it, past it and through it.
        Rng rng;
        rng.s = seed;
        for (int view = 0; view < 6; view++) {
            const Vec3 m = g.middle(), dir{ std::cos(view * 1.05), std::sin(view * 1.05), 0 };
            const Pose p = eye_at(m + dir * (g.half() + rng.in(8, 30)) + Vec3{ 0, 0, rng.in(-24, 12) }, m);
            Mesh2D mesh[2];
            for (int k = 0; k < 2; k++) g.draw(q.t, Pen(lens, p, 0.5f, &mesh[k]), k ? low : SceneState());
            most = std::max(most, mesh[1].vertices());
            const Pen pen(lens, p, 0.5f, &mesh[0]);
            for (int r = 0; r < 60; r++) {
                const Vec3 to = m + Vec3{ rng.in(-1.2, 1.2) * g.half(), rng.in(-1.2, 1.2) * g.half(), rng.in(-0.8, 0.8) * (g.top() - g.bottom()) };
                double u, v, stone = 0;
                if (!pen.point(to, &u, &v) || !lens.inside(u, v)) continue;
                const Vec3 way = (to - p.p) * (1 / norm(to - p.p)), side{ -way.y, way.x, 0 }, up{ 0, 0, -1 };
                bool near = false;
                for (double d = 1; d < 4 * g.half() + 60; d += 0.25) {
                    const Vec3 at = p.p + way * d;
                    stone += g.in_stone(at) ? 0.25 : 0;
                    for (const Vec3& o : { side * 2.5, side * -2.5, up * 2.5, up * -2.5 }) near |= g.in_stone(at + o);
                    near |= -at.z > g.top() - 3 && std::hypot(at.x - m.x, at.y - m.y) < g.half() + 3;   // (what stands on it)
                    for (int w = 0; w < 2 * g.tunnels(); w++) near |= norm(at - g.tunnel(w / 2).mouth(w % 2)) < 8;   // (the collars, the arrow)
                }
                auto left = [&](const Mesh2D& z) { return std::min(seen_through(z, u, v), seen_through(z, u + 0.7, v + 0.4)); };   // (not on a seam)
                if (stone > 2) {
                    solid_rays++;
                    // (Under some mouths a sliver of its face is missing, in either look: no more than there was.)
                    if (left(mesh[0]) < 0.4) CHECK(left(mesh[1]) < 0.2);
                    else slivers++;
                } else if (!near && stone == 0) {
                    open_rays++;
                    CHECK(seen_through(mesh[1], u, v) > 0.95);
                }
            }
        }
        for (int i = 0; i < g.tunnels(); i++)
            for (int k = 0; k < g.tunnel(i).n; k++)
                for (int yaw = 0; yaw < 360; yaw += 60) {
                    Mesh2D mesh;
                    const Vec3 at = g.tunnel(i).at[k];
                    g.draw(q.t, Pen(lens, eye_at(at, at + Vec3{ std::cos(yaw * kDeg), std::sin(yaw * kDeg), yaw % 120 ? 0.5 : -0.5 }), 0.5f, &mesh), low);
                    inside = std::max(inside, mesh.vertices());
                    for (float v : mesh.v) if (!std::isfinite(v)) { CHECK(false); break; }
                }
    }
    CHECK(slivers * 300 < solid_rays);
    CHECK(solid_rays > 800 && open_rays > 150 && houses > 20 && props > 300 && facets > 5000);
    CHECK(most > 1500 && most <= 16000 && inside <= 12000);

    // Bando: a ray is stopped by its walls and floors, and goes through its windows, blown-out bays and holes.
    int walled = 0, through = 0, bando_most = 0;
    for (uint32_t seed = 1; seed <= 12; seed++) {
        const Field f = field(200, 120);
        Games gs;
        gs.set(GameId::kBando, seed);
        gs.game()->show_at_once();
        const Bando& g = static_cast<const Bando&>(*gs.game());
        Pilot q;
        take_off(q, *gs.game(), f, 10);
        for (int i = 0; i < 600 && !g.up(); i++) { q.to({ 0, 0, -10 }, 3, true); gs.game()->step(q.t, q.pose(), f); }
        CHECK(g.up());
        if (!g.up()) continue;
        const double L = g.length(), D = g.depth(), H = g.height(), B = Bando::kBayM, S = Bando::kStoreyM;
        Rng rng;
        rng.s = seed;
        for (int view = 0; view < 8; view++) {
            // In its own measures: along it, into it, up.
            const double a = view * 0.8, e[3] = { L / 2 + (L / 2 + 14) * std::cos(a), D / 2 + (D / 2 + 14) * std::sin(a), rng.in(1, H + 9) };
            const Pose p = eye_at(g.world(e[0], e[1], e[2]), g.world(L / 2, D / 2, H / 2));
            Mesh2D mesh;
            const Pen pen(lens, p, 0.5f, &mesh);
            g.draw(q.t, pen, low);
            bando_most = std::max(bando_most, mesh.vertices());
            for (int r = 0; r < 120; r++) {
                const double to[3] = { rng.in(0, L), rng.in(0, D), rng.in(0.5, H - 0.5) }, d[3] = { to[0] - e[0], to[1] - e[1], to[2] - e[2] };
                double u, v;
                if (!pen.point(g.world(to[0], to[1], to[2]), &u, &v) || !lens.inside(u, v)) continue;
                bool shut = false, edge = false;
                for (int face = 0; face < 4; face++) {
                    const int ax = face < Bando::kLeft ? 1 : 0;
                    const double plane = face == Bando::kBack ? D : face == Bando::kRight ? L : 0, k = (plane - e[ax]) / d[ax];
                    if (!(k > 0) || k > 50) continue;
                    const double s0 = e[1 - ax] + d[1 - ax] * k, h = e[2] + d[2] * k, len = ax ? L : D;
                    if (s0 < -1 || s0 > len + 1 || h > H + 1) continue;
                    if (s0 < 0.8 || s0 > len - 0.8 || h > H - 0.8 || h < 0.8) { edge = true; continue; }
                    const int bay = (int)(s0 / B), l = (int)(h / S);
                    const double x = std::min(s0 - bay * B, (bay + 1) * B - s0), y = std::min(h - l * S, (l + 1) * S - h);
                    const double wx = g.wall(face, l, bay) == Bando::kWindow ? (B - Bando::kWindowM) / 2 : 0, wy = wx > 0 ? (S - Bando::kWindowHighM) / 2 : 0;
                    if (g.wall(face, l, bay) == Bando::kSolid) (x > 0.1 && y > 0.1 ? shut : edge) = true;
                    else if (x < wx - 0.1 || y < wy - 0.1) shut = true;
                    else if (x < wx + 0.8 || y < wy + 0.8) edge = true;
                }
                for (int l = 0; l <= g.storeys(); l++) {
                    const double k = (l * S - e[2]) / d[2], x = e[0] + d[0] * k, y = e[1] + d[1] * k;
                    if (!(k > 0) || k > 50 || x < -1 || y < -1 || x > L + 1 || y > D + 1) continue;
                    if (x < 0.8 || y < 0.8 || x > L - 0.8 || y > D - 0.8) { edge = true; continue; }
                    const int i = (int)(x / B), j = (int)(y / B);
                    if (!g.hole(l, i, j)) shut = true;
                    else if (std::min({ x - i * B, (i + 1) * B - x, y - j * B, (j + 1) * B - y }) < 1.1) edge = true;
                }
                if (shut) { walled++; CHECK(std::min(seen_through(mesh, u, v), seen_through(mesh, u + 0.7, v + 0.4)) < 0.2); }
                else if (!edge) { through++; CHECK(seen_through(mesh, u, v) > 0.8); }
            }
        }
    }
    CHECK(walled > 2000 && through > 100);

    // A gate: its opening is free, from any side, and the ring is there round it.
    for (const double r : { 1.0, 2.5, 3.0 })
        for (const double far : { 4.0, 15.0, 60.0 })
            for (const double a : { 0.0, 0.5, 1.1 }) {
                const Hoop h{ { 0, 0, -12 }, { 0, 1, 0 }, { 0, 0, -1 }, r };
                Mesh2D mesh;
                const Pen pen(lens, eye_at({ -far * std::cos(a), far * std::sin(a), -12 }, h.c), 0.5f, &mesh);
                draw_hoop(pen, h, SceneState().pal.other, 0.62f, 0, 0, true, 1, low, r < 2 ? 0.5 : 1);
                int ring = 0;
                for (int k = 0; k < 16; k++) {
                    const double b = k * kPi / 8;
                    double u, v;
                    CHECK(pen.point(h.at(0.8 * std::cos(b), 0.8 * std::sin(b)), &u, &v));
                    if (a < 1) CHECK(seen_through(mesh, u, v) > 0.99);
                    CHECK(pen.point(h.at(1 / std::cos(kPi / 12) * 1.05 * std::cos(b), 1 / std::cos(kPi / 12) * 1.05 * std::sin(b)), &u, &v));
                    ring += seen_through(mesh, u, v) < 0.2;
                }
                CHECK(ring >= 6 && mesh.vertices() > 0 && mesh.vertices() <= 2000);
            }

    // Every game so: finite, and nothing asked of the memory once it has been drawn.
    for (GameId id : { GameId::kPopup, GameId::kCoins, GameId::kTower, GameId::kAirRace, GameId::kBando, GameId::kSnake, GameId::kSkyRock }) {
        const Field f = field(200, 120);
        Games gs;
        gs.set(id, 5);
        gs.game()->show_at_once();
        Pilot q;
        take_off(q, *gs.game(), f, 10);
        Scene scene;
        long asked = 0;
        for (int i = 0; i < 6000; i++) {
            q.to({ 30 * std::cos(q.t * 0.3), 30 * std::sin(q.t * 0.3), -11 }, 8);
            gs.game()->step(q.t, q.pose(), f);
            if (i % 40) continue;
            for (int k = 0; k < 2; k++) {
                scene.clear();
                const Pen pen(lens, q.pose(), 0.5f, &scene.mesh);
                const long before = g_news;
                gs.game()->draw(q.t, pen, low);
                if (k) asked += g_news - before;
            }
            for (float v : scene.mesh.v) if (!std::isfinite(v)) { CHECK(false); break; }
        }
        CHECK(asked == 0);
    }
    std::printf("low poly: island %d vertices at most from outside, %d from inside, building %d; %d rays stopped by rock and %d past it, %d by walls and %d through gaps\n",
                most, inside, bando_most, solid_rays, open_rays, walled, through);
}

// A trick through the session: to the game, and in the recording as a command.
static void session_trick() {
    Session s;
    SessionConfig c;
    c.lens = Lens::fisheye_hfov(1920, 1080, 150);
    s.configure(c);
    s.set_layers(false, false, false);
    Extras x;
    x.game = GameId::kTower;
    s.set_extras(x);
    Pilot q;
    Scene scene;
    auto step = [&] { q.feed(s); s.frame(q.t, &scene); };
    for (int i = 0; i < 300; i++) { q.to({}, 1, true); step(); }
    s.set_armed(q.t, true);
    while (-q.p.z < 9) { q.to({ 0, 0, -10 }, 5); step(); }
    const Playground* g = static_cast<const Playground*>(s.games().game());
    // (the heading is found from the way flown: nothing is up until it is)
    int labels = 0;
    while (q.t < 40) { q.to({ 30 * std::cos(q.t * 0.3), 30 * std::sin(q.t * 0.3), -10 }, 8); step(); labels = std::max(labels, scene.labels); }
    CHECK(g->up() && g->box_up() && g->gate_up() && labels >= 2 && scene.map.show == false);
    while (norm(q.p - g->box()) > 2 && q.t < 80) { q.to(g->box(), 10); step(); }
    motion::Trick tr;
    tr.kind = motion::TrickKind::kRoll;
    tr.points = 100;
    s.trick(q.t, tr);
    CHECK(g->tricks() == 1 && g->score() >= 100);
    std::string reply = "x";
    CHECK(s.command(q.t, "trick 0,2,-1,0.80", &reply) && reply.empty() && g->tricks() == 2 && g->score() >= 400);
    CHECK(!s.command(q.t, "trick 99,1,1,0", &reply));
    step();
    CHECK(scene.race.flash.empty() && std::strstr(scene.game.flash, "DOUBLE FRONT FLIP"));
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

// With parts' names: those alone.
int main(int n, char** v) {
    const struct { const char* name; void (*run)(); } parts[] = {
        { "flown", flown },
        { "too_low", too_low }, { "popup", popup },
        { "coins", coins },
        { "tower", tower },
        { "snake", snake },
        { "mates", mates },
        { "ceiling", ceiling },
        { "minimap", minimap },
        { "session", session },
        { "session_ghost", session_ghost },
        { "playground", playground },
        { "bando", bando },
        { "bando_ground", bando_ground },
        { "sky_rock", sky_rock },
        { "low_poly", low_poly },
        { "solid_walls", solid_walls },
        { "session_trick", session_trick },
        { "ghost_lines", ghost_lines },
        { "session_lines", session_lines },
        { "session_coins", session_coins },
    };
    for (const auto& p : parts) {
        bool on = n < 2;
        for (int i = 1; i < n; i++) on |= !std::strcmp(v[i], p.name);
        if (on) p.run();
    }
    std::printf(fails ? "%d failed\n" : "ar_games_test: all passed\n", fails);
    return fails ? 1 : 0;
}
