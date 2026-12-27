// Host test of the play area (ar/area): its geometry, a corner at a time through the pilot's
// button, its files, and that every game keeps all it puts up inside it - round, bent, narrow
// and tiny ones, over many seeds.
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <functional>

#include "ar/session.hpp"
#include "ar/user_button.hpp"
#include "tools/test/ar_pilot.hpp"

using namespace ar;
using ar_pilot::Pilot;

static int fails = 0;
#define CHECK(x) do { if (!(x)) { if (fails < 40) std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)

static Area shape(std::initializer_list<Vec3> c, double turn = 0, Vec3 at = {}) {
    Area a;
    for (const Vec3& p : c) {
        const double x = p.x * std::cos(turn) - p.y * std::sin(turn), y = p.x * std::sin(turn) + p.y * std::cos(turn);
        a.c[a.n++] = { x + at.x, y + at.y, -8 };
    }
    return a;
}

struct Case { const char* name; Area a; bool popup, runner, coins, tower, race = true; };   // what there is room for
static std::vector<Case> cases() {
    return {
        { "square 80 m", shape({ { -40, -40 }, { 40, -40 }, { 40, 40 }, { -40, 40 } }), true, true, true, true },
        { "five corners, the take-off outside", shape({ { 30, -50 }, { 110, -40 }, { 130, 30 }, { 70, 70 }, { 25, 40 } }), true, true, true, true },
        { "an L", shape({ { -10, -10 }, { 120, -10 }, { 120, 30 }, { 30, 30 }, { 30, 120 }, { -10, 120 } }, 0.4), true, true, true, true },
        { "a U", shape({ { 0, 0 }, { 100, 0 }, { 100, 100 }, { 70, 100 }, { 70, 30 }, { 30, 30 }, { 30, 100 }, { 0, 100 } }, -0.7, { -20, 10 }), true, true, true, true },
        { "narrow, 26 m", shape({ { -60, -13 }, { 90, -13 }, { 90, 13 }, { -60, 13 } }, 1.1), true, true, true, true, false },
        { "very narrow, 14 m", shape({ { -50, -7 }, { 100, -7 }, { 100, 7 }, { -50, 7 } }, 0.3), true, false, true, false, false },
        { "a star's arms", shape({ { 60, 0 }, { 15, 15 }, { 0, 60 }, { -15, 15 }, { -60, 0 }, { -15, -15 }, { 0, -60 }, { 15, -15 } }), true, true, true, true },
        { "tiny, 12 m", shape({ { 20, 20 }, { 32, 20 }, { 32, 32 }, { 20, 32 } }), false, false, false, false, false },
    };
}

// How far p is from the edges, found another way: walking along them, and turning round p.
static double room_by_hand(const Area& a, const Vec3& p) {
    double near = 1e9, turn = 0;
    for (int i = 0; i < a.n; i++) {
        const Vec3 &q = a.c[i], &r = a.c[(i + 1) % a.n];
        for (int k = 0; k <= 2000; k++) { const Vec3 e = lerp(q, r, k / 2000.0); near = std::min(near, std::hypot(e.x - p.x, e.y - p.y)); }
        turn += std::remainder(std::atan2(r.y - p.y, r.x - p.x) - std::atan2(q.y - p.y, q.x - p.x), 2 * kPi);
    }
    return std::fabs(turn) > kPi ? near : -near;
}

static void geometry() {
    Rng r;
    r.seed(7);
    for (const Case& c : cases()) {
        PlayArea p;
        p.set(c.a);
        for (int i = 0; i < 150; i++) {
            const Vec3 at{ r.in(-150, 150), r.in(-150, 150), 0 };
            const double m = c.a.room(at);
            CHECK(std::fabs(m - room_by_hand(c.a, at)) < 0.1);
            CHECK(m <= p.widest() + 0.05);
        }
        for (int i = 0; i < 20000; i++) {   // the table never says other than the edges do
            const Vec3 at{ r.in(-150, 150), r.in(-150, 150), 0 };
            const double need = r.in(-20, 20);
            CHECK(p.at_least(at, need) == (c.a.room(at) >= need));
        }
        Vec3 s[50];
        for (double need : { 0.5, 3.0, 5.0, 8.0, 12.9 }) {
            const int n = p.spots(r, need, {}, 10, s, 50);
            CHECK((n > 0) == (p.widest() > need));
            for (int i = 0; i < n; i++) CHECK(c.a.room(s[i]) >= need && norm(s[i]) >= 10);
        }
        CHECK(p.spots(r, 1, {}, 1000, s, 50) == 0);
    }
    PlayArea p;
    CHECK(!p.ok() && !p.at_least({}, 1));
    p.set(shape({ { -40, -40 }, { 40, -40 }, { 40, 40 }, { -40, 40 } }));
    CHECK(std::fabs(p.widest() - 40) < 0.1 && std::fabs(p.area().square_m() - 6400) < 1e-6);
    const Area l = cases()[2].a;
    CHECK(!l.clear(lerp(l.c[1], l.c[2], 0.5) * 0.98, lerp(l.c[4], l.c[5], 0.5) * 0.98) && l.clear({ 5, 5, 0 }, { 10, 8, 0 }));
}

static void making() {
    std::string say;
    Area out;
    AreaMaker m;
    CHECK(!m.on());
    m.start();
    const Vec3 home;
    CHECK(!m.undo(&say) && !m.finish(&out, &say) && m.on());
    CHECK(m.put({ 0, 0, -5 }, &home, &say) && say == "corner 1");
    CHECK(!m.put({ 3, 0, -5 }, &home, &say) && say.find("too near corner 1") != say.npos);
    CHECK(!m.put({ 501, 0, -5 }, &home, &say) && say.find("too far") != say.npos);
    CHECK(m.put({ 50, 0, -5 }, &home, &say));
    CHECK(!m.finish(&out, &say) && say == "3 corners needed: 2 so far" && m.on() && m.area().n == 2);
    CHECK(m.put({ 50, 50, -5 }, &home, &say));
    CHECK(!m.put({ 1, 1, -5 }, &home, &say) && say.find("hold to finish") != say.npos);   // back where it began
    CHECK(!m.put({ 25, -30, -5 }, &home, &say) && say.find("cross") != say.npos && m.area().n == 3);
    CHECK(m.put({ 80, 20, -5 }, &home, &say) && m.crossed());                             // closed, it would cross
    CHECK(!m.finish(&out, &say) && say.find("cross") != say.npos && m.on());
    CHECK(m.undo(&say) && !m.crossed() && m.put({ 0, 50, -5 }, &home, &say));
    CHECK(m.finish(&out, &say) && !m.on() && out.n == 4 && say == "play area set: 2500 m2");
    // Nowhere wide enough for a ring.
    m.start();
    for (const Vec3& p : { Vec3{ 0, 0, -5 }, Vec3{ 100, 0, -5 }, Vec3{ 100, 9, -5 }, Vec3{ 0, 9, -5 } }) CHECK(m.put(p, nullptr, &say));
    CHECK(!m.finish(&out, &say) && say.find("10 m wide") != say.npos);
    m.cancel();
    CHECK(!m.on() && !m.area().n);
    // No more than there is room for.
    m.start();
    for (int i = 0; i < Area::kMax; i++) CHECK(m.put({ 100 * std::cos(i * 0.3), 100 * std::sin(i * 0.3), -5 }, nullptr, &say));
    CHECK(!m.put({ 0, 0, 0 }, nullptr, &say) && m.finish(&out, &say) && out.n == Area::kMax);
}

static void files() {
    char d[] = "/tmp/ar_area_XXXXXX";
    const std::string dir = std::string(mkdtemp(d)) + "/areas";
    const AreaFiles f(dir);
    AreaFiles::Kept k, l;
    CHECK(!f.load(10, 20, &l) && !f.remove(k));
    k.lat = 10;
    k.lon = 20;
    k.a = shape({ { 0, 0 }, { 60, 0 }, { 60, 60 }, { 0, 60 } });
    CHECK(f.save(k, nullptr, 1000));
    CHECK(f.load(10.0002, 20.0002, &l) && l.a.n == 4 && norm(l.a.c[2] - k.a.c[2]) < 0.02);   // in it
    CHECK(f.load(9.9995, 20, &l) && !f.load(9.998, 20, &l));                                 // 55 m from it, 222 m
    // Another field's, made in the same second: a file of its own. Each is found where it is.
    AreaFiles::Kept b = k;
    b.lat = 10.002;
    b.a = shape({ { 0, 0 }, { 50, 0 }, { 0, 50 } });
    CHECK(f.save(b, nullptr, 1000));
    CHECK(f.load(10.0021, 20.0001, &l) && l.a.n == 3 && f.load(10.0002, 20.0002, &l) && l.a.n == 4);
    // One flown anew goes in the place of the one before, wherever its first corner is.
    AreaFiles::Kept c = k;
    c.lat = 10.0003;
    c.a = shape({ { 0, 0 }, { 30, 0 }, { 40, 20 }, { 30, 40 }, { 0, 30 } });
    CHECK(f.save(c, &k, 2000) && f.load(10.0004, 20.0001, &l) && l.a.n == 5);
    CHECK(!f.remove(k) && f.remove(c) && f.load(10.0021, 20.0001, &l) && !f.load(9.9995, 20, &l));
    for (int i = 1; i <= 25; i++) { c.lat = 11 + i * 0.01; CHECK(f.save(c, nullptr, 3000 + i)); }
    int n = 0;
    if (DIR* o = opendir(dir.c_str())) { while (dirent* e = readdir(o)) n += e->d_name[0] != '.'; closedir(o); }
    CHECK(n == AreaFiles::kKeep);
    // Broken ones are not taken.
    for (const char* bad : { "at 50 50\n0 0 5\n9 9 5\n", "0 0 5\n50 0 5\n0 50 5\n", "at 50 500\n0 0 5\n50 0 5\n0 50 5\n", "at 50 50\n0 0 5\n50 0 5\n0 nan 5\n" }) {
        FILE* o = std::fopen((dir + "/1.txt").c_str(), "w");
        std::fputs(bad, o);
        std::fclose(o);
        CHECK(!f.load(50, 50, &l));
    }
    CHECK(std::system((std::string("rm -r ") + d).c_str()) == 0);
}

static void button() {
    UserButton b;
    uint64_t t = 0;
    auto at = [&](bool known, bool down) { return b.step(known, down, t += 100000); };
    CHECK(at(true, true) == UserButton::kNothing);       // held as it is first heard of: no press
    CHECK(at(true, false) == UserButton::kNothing);
    CHECK(at(true, true) == UserButton::kDown && at(true, false) == UserButton::kPress);
    CHECK(at(true, true) == UserButton::kDown);
    int holds = 0;
    for (int i = 0; i < 40; i++) holds += at(true, true) == UserButton::kHold;
    CHECK(holds == 1 && at(true, false) == UserButton::kNothing);
    CHECK(at(true, true) == UserButton::kDown && at(false, true) == UserButton::kNothing);   // the link lost while it is down
    CHECK(at(true, false) == UserButton::kNothing && at(true, true) == UserButton::kDown);
}

static GameText say(const Game& g, double t) {
    GameText x;
    g.text(t, true, &x);
    return x;
}

// All a game has up is in the area, over the ground, under the ceiling and off the take-off.
static void check_in(GameId id, const Game& game, const Field& f, const char* name) {
    const int before = fails;
    const Area& a = f.play.area();
    auto ok = [&](const Vec3& c, double half, double half_h, double home) {
        CHECK(a.room(c) >= half + Area::kFenceM - 0.01);
        CHECK(-c.z - half_h >= Field::kClearM - 1e-6 && -c.z + half_h <= f.top() + 1e-6);
        CHECK(f.out(c) >= home - 1e-6);
    };
    if (id == GameId::kPopup) {
        const PopupGates& g = static_cast<const PopupGates&>(game);
        if (g.up()) ok(g.gate().c, PopupGates::kRadiusM, PopupGates::kRadiusM, PopupGates::kHomeM);
    } else if (id == GameId::kRunner) {
        const SkyRunner& g = static_cast<const SkyRunner&>(game);
        for (int i = 0; i < g.count(); i++) {
            ok(g.ring(i).c, SkyRunner::kRadiusM, SkyRunner::kRadiusM, SkyRunner::kHomeM);
            for (int j = 0; j < i; j++) CHECK(norm(g.ring(i).c - g.ring(j).c) > 2 * SkyRunner::kRadiusM);   // none through another
        }
    } else if (id == GameId::kCoins) {
        const CoinRun& g = static_cast<const CoinRun&>(game);
        CHECK(g.set() == 0 || g.set() == CoinRun::kCoins);
        for (int i = 0; i < g.set(); i++) {
            ok(g.coin(i), 1, 1, CoinRun::kHomeM);
            for (int j = 0; j < i; j++) CHECK(norm(g.coin(i) - g.coin(j)) >= CoinRun::kLeastApartM);
        }
    } else if (id == GameId::kAirRace) {
        const AirRace& g = static_cast<const AirRace&>(game);
        for (int i = 0; i < g.count(); i++) {
            ok(g.gate(i).c, AirRace::kRadiusM, AirRace::kRadiusM, AirRace::kHomeM);
            for (int j = 0; j < i; j++) CHECK(norm(g.gate(i).c - g.gate(j).c) > 2.9 * AirRace::kRadiusM);
        }
    } else {
        const DiveTower& g = static_cast<const DiveTower&>(game);
        if (g.up()) for (int i = 0; i < 3; i++) ok(g.ring(i).c, DiveTower::kFootM, 0, DiveTower::kHomeM);
    }
    if (fails != before && fails < 40) std::printf("   in %s, %s\n", name, game_name(id));
}

static void games() {
    for (const Case& c : cases())
        for (GameId id : { GameId::kPopup, GameId::kRunner, GameId::kCoins, GameId::kTower, GameId::kAirRace }) {
            const bool room = id == GameId::kPopup ? c.popup : id == GameId::kRunner ? c.runner : id == GameId::kCoins ? c.coins : id == GameId::kAirRace ? c.race : c.tower;
            int up = 0, other = 0, steps = 0, reached = 0, short_runs = 0;
            const int kSeeds = 24;
            for (int seed = 1; seed <= kSeeds; seed++) {
                static Field f;
                f = Field();
                f.known = true;
                f.limit = seed % 3 == 0 ? 25 : seed % 3 == 1 ? 120 : 0;
                f.play.set(c.a);
                Games gs;
                gs.set(id, seed * 7919);
                Game& g = *gs.game();
                g.moved(0, f);
                Pilot q;
                q.yaw = seed * 77;
                q.p = { seed % 5 * 8.0 - 16, seed % 4 * 8.0 - 12, 0 };
                while (-q.p.z < 9) { q.to({ q.p.x, q.p.y, -10 }, 6); f.flown.add(q.p); g.step(q.t, q.pose(), f); }
                Vec3 to[32], first;
                for (int k = 0; k < 4500; k++) {
                    const int n = g.targets(to, 32);
                    if (n) q.to(id == GameId::kTower ? to[0] - Vec3{ 0, 0, 5 } : to[0], 9);
                    else q.to(c.a.c[k / 500 % c.a.n] * 0.8 + Vec3{ 0, 0, -3 }, 9);
                    f.flown.add(q.p);
                    g.step(q.t, q.pose(), f);
                    if (k % 5 == 0) check_in(id, g, f, c.name);
                    up += n > 0;
                    steps++;
                    if (k == 2000 && n) {   // the pilot's button: all of it somewhere else, and in the area again
                        first = to[0];
                        g.again(q.t);
                        q.to(q.p, 1, true);
                        g.step(q.t, q.pose(), f);
                        check_in(id, g, f, c.name);
                        if (g.targets(to, 32)) other += norm(to[0] - first) > 3;
                    }
                }
                if (id == GameId::kPopup) reached += static_cast<PopupGates&>(g).score() > 0;
                if (id == GameId::kRunner) { reached += static_cast<SkyRunner&>(g).best() >= 5; short_runs += static_cast<SkyRunner&>(g).best() < 5; }
                if (id == GameId::kCoins) reached += static_cast<CoinRun&>(g).set() && static_cast<CoinRun&>(g).left() < CoinRun::kCoins;
                if (id == GameId::kAirRace) reached += static_cast<AirRace&>(g).best() > 0;
                if (!room) {
                    const GameText x = say(g, q.t);
                    CHECK(x.warn && std::strstr(x.sub, "PLAY AREA"));
                }
            }
            std::printf("%-36s %-13s up %3d %% of the time, elsewhere again %d of %d, flown %d\n", c.name, game_name(id), 100 * up / steps, other, kSeeds, reached);
            CHECK(room ? up > steps * 7 / 10 : up == 0);
            // (the take-off in the star's middle leaves the race one arm or two)
            if (room) CHECK(other >= (id == GameId::kAirRace && !std::strcmp(c.name, "a star's arms") ? kSeeds / 3 : kSeeds * 2 / 3));
            if (room && id != GameId::kTower) CHECK(reached >= kSeeds * 3 / 4);
        }
    // The tower with room for it, but only near the pilot: that is what is said.
    Field f;
    f.known = true;
    f.play.set(shape({ { -14, -14 }, { 14, -14 }, { 14, 14 }, { -14, 14 } }));
    Games gs;
    gs.set(GameId::kTower, 3);
    Pilot q;
    for (int i = 0; i < 400; i++) { q.to({ 0, 0, -10 }, 6, true); gs.game()->step(q.t, q.pose(), f); }
    CHECK(!static_cast<DiveTower*>(gs.game())->up() && std::strstr(say(*gs.game(), q.t).sub, "FROM THE TAKE-OFF"));
    // Far outside, the pilot is told to come back; a little outside, things go on being put up inside.
    Games gp;
    gp.set(GameId::kPopup, 5);
    f.play.set(cases()[1].a);
    Pilot far;
    far.p = { -60, 0, 0 };
    for (int i = 0; i < 400; i++) { far.to({ -60, 0, -10 }, 6, true); gp.game()->step(far.t, far.pose(), f); }
    CHECK(!static_cast<PopupGates*>(gp.game())->up() && std::strstr(say(*gp.game(), far.t).sub, "OUT OF THE PLAY AREA"));
    while (far.p.x < 5) { far.to({ 10, 0, -10 }, 6); gp.game()->step(far.t, far.pose(), f); }
    CHECK(static_cast<PopupGates*>(gp.game())->up() && f.play.area().room(far.p) < 0);
}

// Areas of any shape, and the pilot anywhere: whatever is put up is in them.
static void any_shape() {
    Rng r;
    r.seed(20261224);
    int up[6] = {}, none[6] = {};
    for (int k = 0; k < 250; k++) {
        static Field f;
        f = Field();
        f.known = true;
        f.limit = k % 2 ? 40 : 120;
        f.home = { r.in(-80, 80), r.in(-80, 80), 0 };
        Area a;
        const int n = 3 + r.next() % 14;
        const double big = r.in(10, 150);
        for (int i = 0; i < n; i++) {   // round a middle, now near it and now far
            const double an = 2 * kPi * (i + r.in(-0.3, 0.3)) / n, d = big * r.in(0.25, 1);
            a.c[a.n++] = { d * std::cos(an), d * std::sin(an), -8 };
        }
        f.play.set(a);
        for (int id = 1; id <= 5; id++) {
            Games gs;
            gs.set((GameId)id, k + 1);
            Game& g = *gs.game();
            g.moved(0, f);
            Pilot q;
            q.p = { r.in(-60, 60), r.in(-60, 60), -10 };
            q.yaw = r.in(0, 360);
            Vec3 to[32];
            for (int again = 0; again < 6; again++) {
                for (int i = 0; i < 30; i++) { q.to(q.p + Vec3{ 1, 0, 0 }, 4); g.step(q.t, q.pose(), f); }
                (g.targets(to, 32) ? up : none)[id]++;
                check_in((GameId)id, g, f, "any shape");
                g.again(q.t);
            }
        }
    }
    for (int id = 1; id <= 5; id++) std::printf("any shape: %-13s up %d, no room %d\n", game_name((GameId)id), up[id], none[id]);
    for (int id = 1; id <= 4; id++) CHECK(up[id] > 500);
}

// The coins: which are kept, and when.
static void coins() {
    static Field f;
    f.known = true;
    f.play.set(cases()[0].a);
    Games gs;
    gs.set(GameId::kCoins, 11);
    CoinRun& g = static_cast<CoinRun&>(*gs.game());
    g.moved(0, f);
    CHECK(std::strstr(say(g, 0).sub, "IN THE PLAY AREA"));
    Vec3 old[CoinRun::kCoins];
    for (int i = 0; i < CoinRun::kCoins; i++) old[i] = { -30 + 13.0 * (i % 5), 12 + 8.0 * (i / 5 % 3) + (i >= 15 ? -40 : 0), -8 };
    g.give(old, CoinRun::kCoins, 41);
    g.moved(0, f);
    CHECK(g.set() == CoinRun::kCoins && g.best() == 41);   // all of them in it: they and their best stay
    Pilot q;
    auto fly = [&](int n) { for (int i = 0; i < n; i++) { q.to({ 0, 0, -20 }, 6, true); g.step(q.t, q.pose(), f); } };
    fly(500);
    CHECK(g.best() == 41 && !g.take_change());
    g.again(q.t);
    fly(1);
    CHECK(g.set() == CoinRun::kCoins && g.best() == 0 && !g.running());
    fly(400);
    CHECK(!g.take_change());                               // not flown yet: the ones before are what is kept
    while (!g.running()) { Vec3 to; g.targets(&to, 1); q.to(to, 9); g.step(q.t, q.pose(), f); }
    CHECK(g.take_change() && !g.take_change());
    // Ones set before there was this area, one of them outside: new ones.
    Games g2;
    g2.set(GameId::kCoins, 12);
    CoinRun& h = static_cast<CoinRun&>(*g2.game());
    old[4].x = 60;
    h.give(old, CoinRun::kCoins, 41);
    h.moved(0, f);
    CHECK(h.set() == 0 && h.best() == 0);
    // Without an area the button asks first, as Down does: it takes a flight round to set them again.
    Games g3;
    g3.set(GameId::kCoins, 13);
    CoinRun& k = static_cast<CoinRun&>(*g3.game());
    k.give(old, CoinRun::kCoins, 41);
    k.again(100);
    CHECK(k.set() == CoinRun::kCoins && k.best() == 41);
    k.again(102);
    CHECK(k.set() == 0);
}

// All of it as the goggles drive it: the button's presses, the fixes, the picture.
struct Rig {
    Session s;
    Pilot q;
    Scene scene;
    UserButton button;
    bool down = false, fix = true;
    std::string reply;
    Rig(GameId game, bool gates = false) {
        SessionConfig c;
        c.lens = Lens::fisheye_hfov(1920, 1080, 127);
        s.configure(c);
        s.set_layers(gates, false, false);
        Extras x;
        x.game = game;
        x.area_files = true;
        s.set_extras(x);
        s.set_need(0, Need::kNone, 14);
    }
    void step() {
        s.gyro(q.t, q.pose().q);
        if (q.k % 20 == 0) s.fc_attitude(q.t + 0.03, 0, q.pitch, std::fmod(q.yaw + 720, 360));
        if (fix && q.k % 10 == 0) {
            const double c = std::atan2(q.v.y, q.v.x) / kDeg;
            Geo g;   // (a made-up place)
            g.set_origin(12, 34);
            double lat, lon;
            g.to_latlon(q.p, &lat, &lon);
            s.gps(q.t + 0.08, lat, lon, 2, 14, std::hypot(q.v.x, q.v.y), c < 0 ? c + 360 : c);
        }
        if (q.k % 15 == 0) s.height(q.t + 0.03, -q.p.z, -q.v.z);
        const char* const cmd[] = { nullptr, "user1 down", "user1 press", "user1 hold" };
        const int e = button.step(true, down, (uint64_t)(q.t * 1e6));
        if (cmd[e]) s.command(q.t, cmd[e], &reply);
        s.frame(q.t, &scene);
    }
    void rest(double sec) { for (double t1 = q.t + sec; q.t < t1;) { q.to(q.p, 1, true); step(); } }
    void fly(const Vec3& to, double speed = 9) { while (norm(to - q.p) > 1) { q.to(to, speed); step(); } }
    void press(double sec) {   // as it flies on
        down = true;
        for (double t1 = q.t + sec; q.t < t1;) { q.steer(q.v); step(); }
        down = false;
        q.steer(q.v);
        step();
    }
    void take_off() {
        rest(3);
        s.set_armed(q.t, true);
        fly({ q.p.x, q.p.y, -9 });
    }
    // The area's file: none is there, or this one.
    bool files(const AreaFiles* f) {
        double lat, lon;
        if (!s.want_area(&lat, &lon)) return false;
        AreaFiles::Kept k;
        const bool found = f && f->load(lat, lon, &k);
        s.give_area(found ? &k : nullptr);
        return true;
    }
};

static void session() {
    char d[] = "/tmp/ar_area_XXXXXX";
    const std::string dir = std::string(mkdtemp(d));
    const AreaFiles f(dir);
    AreaFiles::Kept now, was;
    {
        Rig r(GameId::kTower);
        r.rest(3);
        CHECK(r.files(&f) && !r.files(&f));
        // On the ground a press puts nothing.
        CHECK(r.s.command(r.q.t, "area new", &r.reply) && r.s.area_maker().on());
        r.press(0.3);
        CHECK(!r.s.area_maker().area().n && r.reply == "not placed: take off first");
        CHECK(std::strstr(r.scene.game.title, "NEW PLAY AREA") && std::strstr(r.scene.game.sub, "TAKE OFF"));
        r.take_off();
        CHECK(static_cast<const DiveTower*>(r.s.games().game())->up() == false);   // the game waits
        r.fly({ 45, -40, -9 });
        const Vec3 at = r.q.p;
        r.press(0.6);
        CHECK(r.reply == "corner 1" && norm(r.s.area_maker().area().c[0] - at) < 1.5);   // where it went down, not where it was let go
        CHECK(norm(r.q.p - at) > 4 && std::strstr(r.scene.game.title, "1 CORNER"));
        CHECK(r.scene.map.show && r.scene.mesh.vertices() > 0);
        r.fly({ 45, 40, -12 });
        r.press(0.3);
        r.press(2.5);
        CHECK(r.reply == "3 corners needed: 2 so far" && r.s.area_maker().on());
        // The fix lost: nothing is put anywhere.
        r.fix = false;
        r.s.set_need(r.q.t, Need::kSats, 0);
        r.press(0.3);
        CHECK(r.reply == "not placed: no GPS fix" && r.s.area_maker().area().n == 2);
        r.fix = true;
        r.s.set_need(r.q.t, Need::kNone, 14);
        r.rest(3);
        r.fly({ -30, 45, -9 });
        r.press(0.3);
        // Landed half way, and up again: it goes on from there.
        r.fly({ -30, 40, -1 });
        r.s.set_armed(r.q.t, false);
        r.rest(2);
        CHECK(r.s.area_maker().area().n == 3);
        r.s.set_armed(r.q.t, true);
        r.fly({ -30, -40, -9 });
        r.press(0.3);
        CHECK(r.s.area_maker().area().n == 4 && std::strstr(r.scene.game.sub, "HELD 2 S: DONE"));
        CHECK(!r.s.take_area(&now, &was));
        r.fly({ 0, 0, -10 });
        r.press(2.4);
        CHECK(!r.s.area_maker().on() && r.s.area().n == 4 && r.reply.find("play area set") == 0 && r.s.area_showing());
        CHECK(r.s.take_area(&now, &was) && now.a.n == 4 && !was.a.ok() && !r.s.take_area(&now, &was));
        CHECK(f.save(now, nullptr, 1000));
        // The game comes up in it by itself, and again with a press; held does nothing.
        r.rest(8);
        const DiveTower* g = static_cast<const DiveTower*>(r.s.games().game());
        CHECK(!r.s.area_showing() && g->up() && r.s.area().room(g->ring(0).c) >= 7.9);
        const Vec3 one = g->ring(0).c;
        r.press(2.5);
        CHECK(norm(g->ring(0).c - one) < 1e-9);
        r.press(0.3);
        r.rest(0.1);
        CHECK(g->up() && norm(g->ring(0).c - one) > 5 && r.s.area().room(g->ring(0).c) >= 7.9);
        // Begun anew and given up: the one before stays.
        CHECK(r.s.command(r.q.t, "area new", &r.reply) && r.s.command(r.q.t, "area cancel", &r.reply) && r.s.area().n == 4);
        CHECK(!r.s.take_area(&now, &was));
    }
    {   // Another day: it is found there, before the first thing is put up.
        Rig r(GameId::kPopup);
        r.take_off();
        r.rest(3);
        const PopupGates* g = static_cast<const PopupGates*>(r.s.games().game());
        CHECK(!g->up());                       // (nothing before the files have answered)
        CHECK(r.files(&f) && r.s.area().n == 4);
        for (int i = 0; i < 3000; i++) { ar_pilot::fly_game(r.q, r.s, 9); r.step(); if (g->up()) CHECK(r.s.area().room(g->gate().c) > 4.9); }
        CHECK(g->score() > 3 && !r.s.take_area(&now, &was));
        // Deleted: as it was without one.
        CHECK(r.s.command(r.q.t, "area delete", &r.reply) && !r.s.area().ok());
        CHECK(r.s.take_area(&now, &was) && !now.a.ok() && was.a.n == 4 && f.remove(was));
        double far = 0;
        for (int i = 0; i < 6000; i++) { ar_pilot::fly_game(r.q, r.s, 11); r.step(); if (g->up()) far = std::max(far, std::hypot(g->gate().c.x, g->gate().c.y)); }
        CHECK(far > 60);
        CHECK(!r.s.command(r.q.t, "area delete", &r.reply));
    }
    {   // With the gates, the button records a course as ever; with nothing on, nothing.
        Rig r(GameId::kNone, true);
        r.take_off();
        r.fly({ 20, 0, -9 });
        r.press(0.3);
        CHECK(r.reply == "gate 1" && r.s.recording());
        CHECK(!r.s.command(r.q.t, "area new", &r.reply) && !r.s.area_maker().on());
        r.fly({ 20, 30, -9 });
        r.press(0.3);
        r.press(2.5);
        CHECK(!r.s.recording() && r.s.gates().size() == 2);
        r.press(0.3);
        CHECK(r.reply.find("racing") == 0);
        CHECK(r.s.command(r.q.t, "area new", &r.reply) && !r.s.command(r.q.t, "record", &r.reply));
        const std::vector<GateNed> before = r.s.gates();
        r.press(0.3);
        CHECK(r.s.area_maker().area().n == 1 && r.s.gates().size() == 2 && norm(r.s.gates()[0].c - before[0].c) == 0);
        Rig n(GameId::kNone);
        n.take_off();
        n.reply = "-";
        n.press(0.3);
        n.press(2.5);
        CHECK(n.reply == "-" && !n.s.recording());
    }
    CHECK(std::system(("rm -r " + dir).c_str()) == 0);
}

// Recorded and played back, the area is where it was.
static void recorded() {
    char d[] = "/tmp/ar_area_XXXXXX";
    const std::string path = std::string(mkdtemp(d)) + "/a.kar";
    Area a;
    {
        Rig r(GameId::kPopup);
        FILE* o = std::fopen(path.c_str(), "w");
        r.s.record(o);
        r.rest(1);
        r.files(nullptr);
        r.take_off();
        r.s.command(r.q.t, "area new", &r.reply);
        for (const Vec3& p : { Vec3{ 40, -30, -9 }, Vec3{ 40, 40, -9 }, Vec3{ -30, 20, -9 } }) { r.fly(p); r.press(0.2); }
        r.press(2.2);
        CHECK(r.s.area().n == 3);
        a = r.s.area();
        r.s.record(nullptr);
        std::fclose(o);
    }
    Session s;
    FILE* in = std::fopen(path.c_str(), "r");
    char l[1024];
    int bad = 0;
    double t;
    while (std::fgets(l, sizeof(l), in)) if (l[0] != '#') { bad += !s.play(l, &t); CHECK(std::strstr(l, "12.0") != l); }
    std::fclose(in);
    CHECK(!bad && s.area().n == 3 && !s.area_maker().on());
    for (int i = 0; i < s.area().n; i++) CHECK(norm(s.area().c[i] - a.c[i]) < 0.1);
    CHECK(std::system((std::string("rm -r ") + d).c_str()) == 0);
}

int main() {
    geometry();
    making();
    files();
    button();
    coins();
    games();
    any_shape();
    session();
    recorded();
    std::printf(fails ? "%d failed\n" : "ar_area_test: all passed\n", fails);
    return fails ? 1 : 0;
}
