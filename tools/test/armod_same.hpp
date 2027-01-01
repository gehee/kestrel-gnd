#pragma once
// For the tests of AR mods: a game that came as C++ and is now a mod's script, flown beside the
// built-in one. Both are given the same flight, a picture at a time, and what they say, where
// their targets are, their best and every corner of what they draw must be the same.
//
//   played_same("popup-gates", GameId::kPopup, 18, 6)   the flights most games need
//   Pair                                                for a game that needs flights of its own
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

#include "ar/scene.hpp"
#include "armod/library.hpp"
#include "armod/package.hpp"
#include "armod/script_game.hpp"
#include "tools/test/ar_pilot.hpp"

using namespace ar;
using namespace armod;
using ar_pilot::Pilot;

inline int fails = 0;
#define CHECK(x) do { if (!(x)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)

inline Field field(double radius = 120, double limit = 120) {
    Field f;
    f.known = true;
    f.radius = radius;
    f.limit = limit;
    return f;
}

inline std::shared_ptr<Package> builtin(const char* id) {
    auto p = std::make_shared<Package>();
    std::string why;
    if (!load_folder(std::string(ARMOD_MODS_DIR) + "/" + id, PackageLimits(), p.get(), &why)) { std::printf("  %s: %s\n", id, why.c_str()); fails++; }
    return p;
}

inline bool same(const GameText& a, const GameText& b) {
    return a.show == b.show && !std::strcmp(a.title, b.title) && !std::strcmp(a.sub, b.sub) && a.bar == b.bar && a.warn == b.warn && !std::strcmp(a.flash, b.flash) && a.good == b.good;
}

// What a mod's script played against what happened: each event of its game is heard, and once.
inline void heard(const char* mod, const ScriptGame& g) {
    auto n = [&](const char* k) { const auto it = g.counts().find(k); return it == g.counts().end() ? 0 : it->second; };
    auto flashed = [&](const char* begins) {
        const std::string want = std::string("hud.flash ") + begins;
        return (int)std::count_if(g.log().begin(), g.log().end(), [&](const std::string& l) { return l.find(want) != std::string::npos; });
    };
    const std::string id = mod;
    const int before = fails, best = n("sound.best");
    if (id == "popup-gates") {
        CHECK(n("sound.pass") + n("sound.bonus") + best == n("pass") && n("sound.miss") == n("expire"));
    } else if (id == "coin-run") {
        CHECK(n("sound.go") == flashed("20 COINS OUT") && n("sound.point") + n("sound.done") + best == n("take"));
        CHECK(n("sound.done") + best == flashed("TIME ") + flashed("BEST TIME "));
    } else if (id == "snake") {
        CHECK(n("sound.over") == n("hit") && n("sound.point") + best == n("take") && best == flashed("BEST "));
    } else if (id == "freestyle-playground") {
        CHECK(n("sound.point") + n("sound.bonus") + best == n("dive") + n("box_trick") + n("loop") && n("sound.miss") == n("dive_low") + n("dive_missed"));
    } else if (id == "air-race") {
        CHECK(n("sound.bonus") + n("sound.pass") <= n("pass") && n("sound.bonus") + n("sound.pass") + n("sound.miss") >= n("pass") + n("miss") + n("expire"));
        CHECK(n("sound.done") + best <= n("sound.go") && n("sound.count") <= 3 * (n("sound.done") + best));
    } else if (id == "lockdown") {
        CHECK(n("sound.wave") == n("wave") && n("sound.aimed") == n("aim") && n("sound.shot") == n("shot") && n("sound.hit") == n("hit") && n("hit") <= n("shot"));
        CHECK(n("sound.down") + best == n("down") && n("sound.hurt") + n("sound.over") == n("struck") && n("sound.over") == flashed("OVERRUN"));
    } else if (id == "bando") {
        CHECK(n("sound.crash") == flashed("THROUGH ") && n("sound.crash") <= n("hit") && n("sound.bonus") >= flashed("SHAFT DIVE") - best);
        CHECK(n("sound.point") + n("sound.bonus") + n("sound.pass") + best == flashed("GAP +") + flashed("LIT GAP +") + flashed("SHAFT DIVE +"));
    } else if (id == "worlds") {
        CHECK(n("sound.crash") == flashed("INTO THE ROCK") && n("sound.crash") <= n("hit") && n("sound.go") == n("run_start") && n("sound.over") == n("run_lost"));
        CHECK(n("sound.point") + n("sound.bonus") + n("sound.pass") + n("sound.done") + best >= n("run_end") && n("sound.point") + n("sound.bonus") + n("sound.pass") <= n("pass") + n("close"));
    } else CHECK(!"a game whose sounds nobody checks");
    if (fails != before) for (const auto& [k, v] : g.counts()) std::printf("  %s: %s %d\n", mod, k.c_str(), v);
}

// Both given the same flight, a picture at a time: what they say, where their targets are and
// every corner of what they draw must be the same. How many pictures were not.
struct Pair {
    Game& a;
    Game& b;
    Lens lens;
    SceneState st;
    int steps = 0, off = 0, labels = 0;
    std::unique_ptr<Scene> la{ new Scene }, lb{ new Scene };
    std::string first;
    Pair(Game& a, Game& b) : a(a), b(b) { if (ScriptGame* g = dynamic_cast<ScriptGame*>(&b)) g->keep_log(true, 1 << 20); }
    void step(const Pilot& q, const Field& f) {
        a.step(q.t, q.pose(), f);
        b.step(q.t, q.pose(), f);
        look(q, "step");
    }
    void look(const Pilot& q, const char* when, double later = 0) {
        steps++;
        const double t = q.t + later;
        GameText ta, tb;
        a.text(t, true, &ta);
        b.text(t, true, &tb);
        Vec3 pa[32], pb[32];
        const int na = a.targets(pa, 32), nb = b.targets(pb, 32);
        bool ok = same(ta, tb) && na == nb && a.best_text() == b.best_text();
        for (int i = 0; ok && i < na; i++) ok = norm(pa[i] - pb[i]) == 0;
        Mesh2D ma, mb;
        if (steps % 3 == 0 || later > 0) {   // (drawn every third picture: it is most of the test's time)
            a.draw(t, Pen(lens, q.pose(), 0.5f, &ma), st);
            b.draw(t, Pen(lens, q.pose(), 0.5f, &mb), st);
            la->labels = lb->labels = 0;
            a.labels(t, Pen(lens, q.pose(), 0.5f, &ma), st, la.get());
            b.labels(t, Pen(lens, q.pose(), 0.5f, &mb), st, lb.get());
            bool words = la->labels == lb->labels;
            for (int i = 0; words && i < la->labels; i++) {
                const Label &x = la->label[i], &y = lb->label[i];
                words = !std::strcmp(x.text, y.text) && x.x == y.x && x.y == y.y && x.alpha == y.alpha;
            }
            if (!words && !off) std::printf("  labels: %d \"%s\" against %d \"%s\"\n", la->labels, la->labels ? la->label[0].text : "", lb->labels, lb->labels ? lb->label[0].text : "");
            labels += la->labels;
            ok = ok && words;
        }
        ok = ok && ma.v == mb.v;
        if (ok) return;
        if (!off++) {
            char s[400];
            std::snprintf(s, sizeof(s), "%s at %.2f: \"%s\" / \"%s\" bar %.3f targets %d mesh %zu, against \"%s\" / \"%s\" bar %.3f targets %d mesh %zu", when, t, ta.title, ta.sub,
                          ta.bar, na, ma.v.size(), tb.title, tb.sub, tb.bar, nb, mb.v.size());
            first = s;
        }
    }
};

inline Area square(double half, double cx = 0, double cy = 0) {
    Area a;
    a.n = 4;
    a.c[0] = { cx - half, cy - half, 0 };
    a.c[1] = { cx + half, cy - half, 0 };
    a.c[2] = { cx + half, cy + half, 0 };
    a.c[3] = { cx - half, cy + half, 0 };
    return a;
}

// One of the games that came as C++ and is now a mod's script: both flown the same way - to the
// targets, standing still, out of the field, by the side of the targets; Down, the button, a
// landing and a second flight - in the open, in a play area and in a room. Nothing may differ.
inline void played_same(const char* mod, GameId id, int seeds, int least_targets, bool rooms = true, bool scores = true) {
    int pictures = 0, targets = 0;
    double slowest = 0;
    for (uint32_t seed = 1; seed <= (uint32_t)seeds; seed++) {
        const int where = rooms ? seed % 3 : seed % 2;   // (no rooms: for a game that is not played in one)
        Field f = field(seed % 2 ? 120 : 70, seed % 4 ? 120 : 30);
        if (where == 1) f.play.set(square(seed % 2 ? 60 : 35, 20, 0));
        if (where == 2) { f.room.on = true; f.room.size = seed % 2 ? 0 : 8; }
        Games ga, gb;
        ga.set(id, seed);
        auto src = std::make_shared<ScriptSource>();
        src->pkg = builtin(mod);
        src->key = mod;
        gb.set(GameId::kMod, seed, src);
        Game& a = *ga.game();
        ScriptGame& b = static_cast<ScriptGame&>(*gb.game());
        Pair pair{ a, b };
        pair.st.look = seed % 5 == 0 ? Look::kLowPoly : Look::kNeon;
        Pilot q;
        const double up = where == 2 ? 1.2 : 10, speed = where == 2 ? 1.5 : 12;
        pair.look(q, "before");
        while (-q.p.z < up - 0.3) { q.to({ q.p.x, q.p.y, -up }, where == 2 ? 1 : 6); pair.step(q, f); }
        int seen = 0;
        Vec3 last{ 1e9, 0, 0 };
        auto leg = [&](double until, int how) {
            while (q.t < until) {
                Vec3 to;
                const bool has = a.targets(&to, 1) > 0;
                if (has && norm(to - last) > 1e-9) { last = to; seen++; }
                if (how == 0 && has) q.to(to, speed);                       // to the target
                else if (how == 1) q.to(q.p, 1, true);                      // staying: they run out
                else if (how == 2) q.to({ f.radius + 60, 0, -up }, 15);     // out of the field
                else if (how == 3 && has) {                                 // by its side, and on
                    const Vec3 d = to - q.p;
                    const double l = std::max(1e-6, std::hypot(d.x, d.y)), by = where == 2 ? 1.2 : 6;
                    q.to({ to.x + d.x / l * 8 - d.y / l * by, to.y + d.y / l * 8 + d.x / l * by, to.z }, speed);
                } else q.to({ 0, 0, -up }, speed);
                f.flown.add(q.p);
                if (f.room.on) f.room.hold(f.home, q.p);
                pair.step(q, f);
            }
        };
        leg(q.t + 90, 0);
        leg(q.t + 35, 1);
        if (where != 2) leg(q.t + 25, 2);
        leg(q.t + 30, 0);
        leg(q.t + 40, 3);
        leg(q.t + 20, 0);
        // Down asks for it from the start, the button for it somewhere else; then it lands.
        a.restart(q.t);
        b.restart(q.t);
        leg(q.t + 20, 0);
        a.again(q.t);
        b.again(q.t);
        leg(q.t + 20, 0);
        a.landed(q.t);
        b.landed(q.t);
        for (double later : { 0.5, 5.0, 14.0, 16.0, 30.0 }) pair.look(q, "landed", later);
        // And up again: a second flight.
        while (-q.p.z < up + 1) { q.to({ q.p.x, q.p.y, -up - 2 }, where == 2 ? 1 : 6); pair.step(q, f); }
        leg(q.t + 30, 0);
        leg(q.t + 30, 1);
        CHECK(seen > least_targets && (!scores || !a.best_text().empty()));   // (a world is not scored in by flying to its middle)
        CHECK(!b.stopped() && pair.off == 0);
        heard(mod, b);
        const char* place = where == 0 ? "open" : where == 1 ? "area" : "room";
        if (pair.off) std::printf("  %s seed %u (%s): %d of %d pictures differ; first %s\n", mod, seed, place, pair.off, pair.steps, pair.first.c_str());
        if (b.stopped()) std::printf("  %s seed %u: %s\n", mod, seed, b.vm().why_text().c_str());
        pictures += pair.steps;
        targets += seen;
        slowest = std::max(slowest, b.vm().slowest_ms());
        if (seed == 1) std::printf("  %s: %d steps a picture at the most, %zu KB at the most\n", mod, b.vm().worst(), b.vm().peak() >> 10);
    }
    // (how near the script came to the time a picture may take, on this computer: the goggles are slower)
    std::printf("  %s as a script against the built-in: %d pictures, %d targets, %s; its slowest picture %.3f ms of the %g a mod may take\n", mod, pictures, targets,
                fails ? "see above" : "the same", slowest, VmLimits().frame_ms);
}

// The two of them for one flight of a test's own: a is the built-in game, b the mod's script.
struct Both {
    Games ga, gb;
    Game* a = nullptr;
    ScriptGame* b = nullptr;
    Both(const char* mod, GameId id, uint32_t seed) {
        ga.set(id, seed);
        auto src = std::make_shared<ScriptSource>();
        src->pkg = builtin(mod);
        src->key = mod;
        gb.set(GameId::kMod, seed, src);
        a = ga.game();
        b = static_cast<ScriptGame*>(gb.game());
    }
    // After the flight: nothing differed, and the script was not stopped.
    void done(const Pair& pair, const char* mod, uint32_t seed) const {
        CHECK(!b->stopped() && pair.off == 0);
        heard(mod, *b);
        if (pair.off) std::printf("  %s seed %u: %d of %d pictures differ; first %s\n", mod, seed, pair.off, pair.steps, pair.first.c_str());
        if (b->stopped()) std::printf("  %s seed %u: %s\n", mod, seed, b->vm().why_text().c_str());
    }
};

