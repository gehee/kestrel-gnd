// The games in a world - Bando, and Worlds' island and canyon - against the built-in ones: the flights every game
// gets, and then their own: through what is lit and what is not, into walls and rock, down shafts, over sloping
// ground, under a low ceiling, with the wave they come up as and without it, in both looks.
#include "ar/bando.hpp"
#include "ar/canyon.hpp"
#include "ar/sky_rock.hpp"
#include "tools/test/armod_same.hpp"

namespace {

// Both are told the same, and looked at after it.
struct Duel {
    Both g;
    Pair pair;
    Field f;
    Pilot q;
    double hill = 0;             // the ground is so much higher than the take-off, and rises to the north
    Duel(const char* mod, GameId id, uint32_t seed) : g(mod, id, seed), pair{ *g.a, *g.b } {}
    void step() {
        f.flown.add(q.p);
        if (hill) f.ground = { true, -hill - 0.12 * q.p.x, -0.12, 0, q.p.x, q.p.y };
        pair.step(q, f);
    }
    // Put there, and on to b in a straight line; not one path with what was before.
    void go(const Vec3& a, const Vec3& b, double speed) {
        const Vec3 d = b - a;
        const double len = norm(d);
        q.t += 1;
        q.k += 100;
        q.p = a;
        q.v = d * (speed / std::max(1e-9, len));
        if (std::hypot(d.x, d.y) > 0.1) q.yaw = std::atan2(d.y, d.x) / kDeg;
        q.pitch = 0;
        for (const double until = q.t + len / speed; q.t < until;) {
            q.k++;
            q.t = q.k * 0.01;
            q.p = q.p + q.v * 0.01;
            step();
        }
    }
    void hold(double secs, const Vec3& at) { for (const double until = q.t + secs; q.t < until;) { q.to(at, 6, true); step(); } }
    void up(double h) { while (-q.p.z < h - 0.3) { q.to({ q.p.x, q.p.y, -h }, 6); step(); } }
    void at_once() { g.a->show_at_once(); g.b->show_at_once(); }
    void restart() { g.a->restart(q.t); g.b->restart(q.t); pair.look(q, "down"); }
    void again() { g.a->again(q.t); g.b->again(q.t); pair.look(q, "button"); }
    void moved() { g.a->moved(q.t, f); g.b->moved(q.t, f); pair.look(q, "moved"); }
    void land() {
        g.a->landed(q.t);
        g.b->landed(q.t);
        for (double later : { 0.0, 0.5, 5.0, 14.0, 16.0, 30.0 }) pair.look(q, "landed", later);
        q.t += 31;
        q.k += 3100;
        q.p.z = 0;
        q.v = Vec3();
    }
};

}  // namespace

void bando_same() {
    played_same("bando", GameId::kBando, 6, 1, false, false);
    int lit = 0, others = 0, walls = 0, dives = 0, bests = 0, worst = 0, pictures = 0, lifted = 0, low = 0;
    double slowest = 0;
    for (uint32_t seed = 1; seed <= 10; seed++) {
        Duel w("bando", GameId::kBando, seed);
        const Bando& r = static_cast<const Bando&>(*w.g.a);
        w.f = field(seed % 3 ? 120 : 200, seed % 5 == 0 || seed == 7 ? 24 : 120);
        if (seed % 4 == 1) w.f.play.set(square(65, 20, 0));
        const bool hill = seed == 4 || seed == 7;
        w.pair.st.look = seed % 2 ? Look::kNeon : Look::kLowPoly;
        w.pair.st.day = seed % 3 == 0;
        if (seed % 2 == 0) w.pair.lens = Lens::fisheye_hfov(1280, 720, 127);
        if (seed > 3) w.at_once();
        w.q.yaw = seed * 40;
        Rng dice;
        dice.seed(seed * 7);
        for (int flight = 0; flight < 3; flight++) {
            w.up(10);
            w.hold(1, w.q.p);
            for (int i = 0; i < 4000 && r.wave().waiting(); i++) { Vec3 to; w.q.to(r.targets(&to, 1) ? Vec3{ to.x, to.y, -10 } : w.q.p, 6); w.step(); }
            for (int i = 0; i < 900 && r.wave().running(); i++) { w.q.to(w.q.p, 1, true); w.step(); }
            CHECK(r.up());
            const double base = r.base();
            if (hill) {                                            // the ground is found to be higher than it was thought
                w.hill = seed == 4 ? 8 : 20;
                w.go(r.world(r.length() / 2, -40, 8), r.world(r.length() / 2, -14, 8), 6);
                low += r.lit() < 0;
                const Vec3 at = r.world(r.length() / 2, -14, 8);
                w.go(at, at + (at - r.world(r.length() / 2, 0, 8)) * 4.0, 9);   // away from it: it goes up behind the pilot
                lifted += r.base() > base + 0.2;
            }
            for (int i = 0; i < 26 && r.up(); i++) {
                if (r.lit() < 0) { w.hold(1, w.q.p); continue; }
                const int what = i % 9;
                Bando::Gap gap = r.gap(r.lit());
                if (what == 4) gap = r.gap((int)(dice.next() % (uint32_t)r.gaps()));
                if (what == 5) {                                   // the same one again
                    const Vec3 m = r.middle(gap), n = r.normal(gap);
                    w.go(m + n * 3.0, m - n * 3.0, 9);
                    const Vec3 back = m - n * 3.0;
                    w.go(back, m + n * 3.0, 9);
                    continue;
                }
                if (what == 6) {                                   // somewhere through it, whatever is there
                    w.go(r.world(-5, dice.in(0, r.depth()), dice.in(-2, r.height())), r.world(r.length() + 5, dice.in(0, r.depth()), dice.in(0, r.height())), 14);
                    continue;
                }
                if (what == 7) {                                   // down the shaft
                    for (int k = 0; k < r.gaps(); k++) {
                        const Bando::Gap& g = r.gap(k);
                        bool all = g.face == Bando::kSlab && g.level == r.storeys();
                        for (int l = 1; all && l <= r.storeys(); l++) all = r.hole(l, g.i, g.j);
                        if (!all) continue;
                        const Vec3 top = r.middle(g);
                        w.go(top + Vec3{ 0, 0, -4 }, { top.x, top.y, -(r.base() + 2.5) }, seed % 2 ? 9 : 6);
                        break;
                    }
                    continue;
                }
                const Vec3 m = r.middle(gap), n = r.normal(gap) * (i % 2 ? -1.0 : 1.0);
                const double off = what == 3 ? 1.5 : 0;
                const Vec3 x = r.world(off, off, 0) - r.world(0, 0, 0);
                w.go(m + n * 4.0 + x, m - n * 4.0 + x, 10);
                if (what == 8) w.hold(17, w.q.p);                  // so long that the chain is over
            }
            lit += r.lit_passed();
            others += r.passed() - r.lit_passed();
            walls += r.walls();
            dives += r.dives();
            const int had = r.best();
            if (flight == 1) {
                w.restart();
                w.hold(3, { 0, 0, -12 });
                w.again();
                w.hold(3, { 0, 0, -12 });
                if (seed % 2) w.f.play.set(square(12, 20, 0)); else w.f.play.set(square(70, 30, 0));
                w.moved();
                w.hold(4, { 0, 0, -12 });
                w.f.play.set(Area());
                w.moved();
                w.hold(3, { 0, 0, -12 });
            }
            w.land();
            bests += r.best() > had && had > 0;
        }
        w.g.done(w.pair, "bando", seed);
        pictures += w.pair.steps;
        worst = std::max(worst, w.g.b->vm().worst());
        slowest = std::max(slowest, w.g.b->vm().slowest_ms());
    }
    CHECK(lit > 100 && others > 40 && walls > 20 && dives > 10 && bests > 0 && lifted > 0 && low > 0 && worst < 1500);
    std::printf("  bando, its own flights: %d pictures, %d lit gaps, %d others, %d walls and floors, %d dives, %d bests beaten, %d times lifted, %d times too low; %d steps a picture at the most, %.3f ms\n",
                pictures, lit, others, walls, dives, bests, lifted, low, worst, slowest);
}

void island_same() {
    played_same("worlds", GameId::kSkyRock, 4, 1, false, false);
    int lit = 0, others = 0, hits = 0, bests = 0, worst = 0, pictures = 0, pulls = 0, chains = 0, labels = 0;
    double slowest = 0;
    for (uint32_t seed = 1; seed <= 6; seed++) {
        Duel w("worlds", GameId::kSkyRock, seed);
        const SkyRock& r = static_cast<const SkyRock&>(*w.g.a);
        w.f = field(seed % 3 ? 120 : 200, seed == 5 ? 40 : 120);
        if (seed % 4 == 1) w.f.play.set(square(75, 20, 0));
        w.pair.st.look = seed % 2 ? Look::kNeon : Look::kLowPoly;
        w.pair.st.day = seed % 3 == 0;
        if (seed % 2 == 0) w.pair.lens = Lens::fisheye_hfov(1280, 720, 127);
        if (seed > 2) w.at_once();
        w.q.yaw = seed * 40;
        for (int flight = 0; flight < 3; flight++) {
            w.up(10);
            for (int i = 0; i < 4000 && (!r.up() || r.wave().waiting()); i++) { Vec3 to; w.q.to(r.targets(&to, 1) ? Vec3{ to.x, to.y, -10 } : Vec3{ 0, 0, -10 }, 5); w.step(); }
            for (int i = 0; i < 900 && r.wave().running(); i++) { w.q.to(w.q.p, 1, true); w.step(); }
            CHECK(r.up());
            // To the lit ways as the pilot of the other tests does; then straight along each tunnel, and into the rock.
            const double until = w.q.t + 55;
            while (w.q.t < until) { ar_pilot::fly_rock(w.q, r, 11); w.step(); chains = std::max(chains, r.chain()); }
            for (int i = 0; i < r.tunnels(); i++)
                for (int e = 0; e < 2; e++) {
                    const SkyRock::Tunnel& u = r.tunnel(i);
                    const int from = e ? u.n - 1 : 0, by = e ? -1 : 1;
                    Vec3 a = u.mouth(e) + u.out[e] * 5;
                    for (int k = 0, at = from; k < u.n; k++, at += by) { w.go(a, u.at[at], 12); a = u.at[at]; pulls += r.pull_out(w.q.t); }
                    w.go(a, u.mouth(1 - e) + u.out[1 - e] * 5, 12);
                }
            const Vec3 mid = r.middle();
            w.go(mid + Vec3{ -60, 3, 2 }, mid + Vec3{ 60, -4, 1 }, 15);
            w.hold(1, w.q.p);
            lit += r.lit_passed();
            others += r.passed() - r.lit_passed();
            hits += r.hits();
            const int had = r.best();
            if (flight == 1) {
                w.restart();
                w.hold(3, { 0, 0, -12 });
                w.again();
                w.hold(3, { 0, 0, -12 });
                if (seed % 2) w.f.play.set(square(14, 20, 0)); else w.f.play.set(square(80, 30, 0));
                w.moved();
                w.hold(4, { 0, 0, -12 });
                w.f.play.set(Area());
                w.moved();
                w.hold(3, { 0, 0, -12 });
            }
            w.land();
            bests += r.best() > had && had > 0;
        }
        w.g.done(w.pair, "worlds", seed);
        pictures += w.pair.steps;
        labels += w.pair.labels;
        worst = std::max(worst, w.g.b->vm().worst());
        slowest = std::max(slowest, w.g.b->vm().slowest_ms());
    }
    std::printf("  island, its own flights: %d pictures, %d lit tunnels (%d on end), %d others, %d times into the rock, %d pulled out, %d bests beaten, %d labels; %d steps a picture at the most, %.3f ms\n",
                pictures, lit, chains, others, hits, pulls, bests, labels, worst, slowest);
    CHECK(lit > 30 && chains > 1 && others > 20 && hits > 10 && bests > 0 && labels > 100 && worst < 1500);
}

void canyon_same() {
    int runs = 0, hits = 0, found = 0, narrows = 0, bests = 0, worst = 0, pictures = 0, labels = 0, over = 0, crowded = 0;
    double slowest = 0;
    size_t kb = 0;
    for (uint32_t seed = 1; seed <= 6; seed++) {
        Duel w("worlds", GameId::kCanyon, seed);
        Canyon& r = static_cast<Canyon&>(*w.g.a);
        w.g.b->set_setting("world", 1);
        const auto keep = [&](int n) { r.ask(n); w.g.b->set_setting("canyon", n); w.pair.look(w.q, "kept"); };
        if (seed % 2) keep(20 + (int)seed);
        w.f = field(seed % 3 ? 120 : 70, seed == 5 ? 25 : 120);
        if (seed % 4 == 2) w.f.play.set(square(75, 20, 0));
        w.pair.st.look = seed % 2 ? Look::kNeon : Look::kLowPoly;
        w.pair.st.day = seed % 3 == 0;
        if (seed > 2) w.at_once();
        Rng dice;
        dice.seed(seed * 7);
        w.pair.look(w.q, "before");
        const auto fly = [&](double secs, double speed) {
            for (const double until = w.q.t + secs; w.q.t < until;) { ar_pilot::fly_canyon(w.q, r, speed); w.step(); crowded += r.crowded(); }
        };
        for (int flight = 0; flight < 3; flight++) {
            w.up(10);
            fly(seed == 5 ? 20 : flight ? 100 : 130, flight == 1 ? 8 : 6);
            const double had = r.best_s();
            if (r.up()) {
                for (int i = 0; i < r.finds(); i++) {              // each find, there and back
                    const Canyon::Find& a = r.find(i);
                    const Vec3 mid{ a.at.x, a.at.y, -(a.floor + a.roof) / 2 };
                    w.go(mid - a.way * 7.0, mid + a.way * 7.0, 9);
                    w.go(mid + a.way * 7.0, mid - a.way * 7.0, 9);
                }
                for (int i = 0; i < r.narrows(); i++) {            // the narrows, by one side of them, and into it
                    const Canyon::Narrow& n = r.narrow(i);
                    for (double off : { 0.0, 1.8, 4.5 }) {
                        const auto at = [&](double s) { Vec3 p = r.way_at(s).p; p.y += off; p.z -= 3.5; return p; };
                        Vec3 a = at(n.s0 - 3);
                        for (double s = n.s0; s < n.s1 + 6; s += 3) { w.go(a, at(s), 9); a = at(s); }
                    }
                }
                for (int i = 0; i < 12; i++) w.go({ dice.in(-90, 90), dice.in(-90, 90), -dice.in(8, 30) }, { dice.in(-90, 90), dice.in(-90, 90), -dice.in(8, 30) }, 16);
                // A run left on the way: over the top of it.
                w.go(r.way_at(r.head() - 6).p - Vec3{ 0, 0, 3.5 }, r.way_at(r.head() + 6).p - Vec3{ 0, 0, 3.5 }, 8);
                const bool ran = r.running();
                w.hold(14, { w.q.p.x, w.q.p.y, -r.high() - 5 });
                over += ran && !r.running();
            }
            runs += r.runs();
            hits += r.hits();
            found += r.found();
            narrows += r.clean_narrows();
            bests += had > 0;
            if (flight == 1) {
                w.restart();                                       // the same one, and it stays up
                fly(30, 7);
                w.again();                                         // another
                w.hold(1, w.q.p);
                fly(20, 6);
                w.restart();
                fly(5, 6);
                w.go({ 4, 0, -12 }, { 0, 0, -12 }, 4);
                w.again();
                fly(6, 6);
                w.f.play.set(seed % 2 ? square(14, 20, 0) : square(80, 20, 0));
                w.moved();
                fly(12, 6);
                w.f.play.set(Area());
                w.moved();
                fly(8, 6);
            }
            w.land();
            if (flight == 1) { if (seed == 1) keep(0); else if (seed == 2) keep(417); else if (seed == 3) keep(88); }
            if (seed == 6) { w.f.play.set(flight ? Area() : square(90, 0, 0)); w.moved(); }      // on the ground
        }
        w.g.done(w.pair, "worlds", seed);
        pictures += w.pair.steps;
        labels += w.pair.labels;
        worst = std::max(worst, w.g.b->vm().worst());
        slowest = std::max(slowest, w.g.b->vm().slowest_ms());
        kb = std::max(kb, w.g.b->vm().peak() >> 10);
        const auto offers = w.g.b->offers();
        CHECK(seed == 5 || (offers.count("canyon") && offers.at("canyon") == r.number()));
    }
    std::printf("  canyon: %d pictures, %d runs, %d left, %d hits, %d found, %d narrows clean, %d times a best run, %d pictures it waited for the quad, %d labels; %d steps a picture at the most, %.3f ms, %zu KB\n",
                pictures, runs, over, hits, found, narrows, bests, crowded, labels, worst, slowest, kb);
    CHECK(runs > 5 && over > 0 && hits > 20 && found > 15 && narrows > 5 && bests > 0 && labels > 100 && worst < 1500);
}

// SURPRISE ME: one of the two each flight, the same one with Down and the button; each has a best of its own.
void worlds_turns() {
    auto src = std::make_shared<ScriptSource>();
    src->pkg = builtin("worlds");
    src->key = "worlds";
    Games gs;
    gs.set(GameId::kMod, 5, src);
    ScriptGame& g = static_cast<ScriptGame&>(*gs.game());
    g.set_setting("world", 2);
    g.show_at_once();
    GameText x;
    static_cast<Game&>(g).text(0, true, &x);
    CHECK(!std::strcmp(x.title, "WORLDS"));
    Field f = field();
    Pilot q;
    int islands = 0, canyons = 0;
    for (int flight = 0; flight < 12; flight++) {
        const auto world = [&] { GameText y; static_cast<Game&>(g).text(q.t, true, &y); return !std::strncmp(y.title, "SKY CANYON", 10) ? 1 : !std::strncmp(y.title, "FLOATING ISLAND", 15) ? 0 : -1; };
        while (-q.p.z < 9.5) { q.to({ 0, 0, -10 }, 6); g.step(q.t, q.pose(), f); }
        const int which = world();
        CHECK(which >= 0);
        (which ? canyons : islands)++;
        for (int i = 0; i < 900; i++) {
            q.to({ 6 * std::cos(q.t * 0.6), 6 * std::sin(q.t * 0.6), -10 }, 5);
            g.step(q.t, q.pose(), f);
            if (i == 300) g.restart(q.t);
            if (i == 600) g.again(q.t);
            CHECK(world() == which);
        }
        static_cast<Game&>(g).landed(q.t);
        q.t += 31; q.k += 3100; q.p = q.v = Vec3();
    }
    CHECK(!g.stopped() && islands > 2 && canyons > 2);
    if (g.stopped()) std::printf("  worlds: %s\n", g.vm().why_text().c_str());
    std::printf("  worlds, SURPRISE ME: %d flights over an island, %d in a canyon\n", islands, canyons);
}
