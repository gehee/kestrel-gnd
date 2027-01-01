#include <cmath>

#include "tools/test/armod_same.hpp"

// Coin Run as a mod's script (mods/coin-run, the kind "coins" in armod/kind_coins.cpp) beside the
// built-in one. The flights every game gets (played_same) do not suit it: without a play area
// its targets are the coins left so far, and a quad that flies to those sets no more. So it has
// flights of its own, three sorts of them:
//
//   the open field   coins set by flying round it, runs to the last coin (a first, a faster, a
//                    slower one), the next run by itself, Down once, late and twice, the button,
//                    a landing in the middle of a run and after one, on the ground and up again
//   a play area      coins spread over it at once, a coin flown by before the clock may start, the
//                    button, another area with the coins in it and one with coins out of it, the
//                    area gone, one too small, all of it in the air and on the ground
//   coins from files given through keeps()->give() as the session gives them, refused when there
//                    are some out or they are no good, in and out of the play area
//
// Each game is told of its field as the session tells it (moved() when it is put out, with each
// play area and after the coins are given), and what it would keep (take_change, kept_at,
// kept_best) is asked of both, picture by picture, and must agree as well.
namespace {

constexpr int kAll = CoinRun::kCoins;

struct Tally {
    int pictures = 0, flights = 0, landings = 0, worst = 0;
    int flown = 0, closer = 0, spread = 0, early = 0;                   // coins set by flying, some nearer after 90 s; spread; flown by too early
    int runs = 0, best = 0, slower = 0, by_itself = 0;
    int down = 0, down_late = 0, down_twice = 0, down_none = 0;
    int button_area = 0, button_once = 0, button_twice = 0;
    int on_ground = 0;                                                   // Down or the button with the quad standing
    int stayed = 0, went_on = 0, renewed = 0, no_room = 0, cut = 0;      // another field: the coins stay, a run goes on, new coins; no room; a run cut by landing
    int given = 0, refused = 0, given_out = 0, kept = 0, kept_late = 0;
    int partial = 0;                                                     // a landing and a take-off with some of the coins out
    int far_out = 0;                                                     // out of the field, or far out of the play area, in a run
    int seen_before = 0, seen_after = 0;                                 // the coins drawn before the first take-off, and after a landing
    int sessions = 0;
} tally;

// One flight of the two games, side by side.
struct Flight {
    Both g;
    const CoinRun& cr;
    Pair pair;
    Field f;
    Pilot q;
    bool poll = true;         // what would be kept is asked for with every picture, as the session does
    int kept = 0, keeps_off = 0;
    double round_a = 0;
    uint32_t seed;

    Flight(uint32_t seed_, const Field& field_, const Area* area = nullptr)
        : g("coin-run", GameId::kCoins, seed_), cr(static_cast<const CoinRun&>(*g.a)), pair{ *g.a, *g.b }, f(field_), seed(seed_) {
        pair.st.look = seed % 4 == 0 ? Look::kLowPoly : Look::kNeon;
        pair.st.day = seed % 3 != 0;
        look("made");
        CHECK(g.gb.keeps() != nullptr);   // (before the first take-off: the session asks for the files then)
        if (area) f.play.set(*area);
        moved();   // as the session does with the game it has just put out
    }
    ~Flight() {
        CHECK(keeps_off == 0);
        g.done(pair, "coin-run", seed);
        tally.pictures += pair.steps;
        tally.kept += kept;
        tally.worst = std::max(tally.worst, g.b->vm().worst());
    }

    // What the session would keep: asked of both, and it must be the same.
    void keeps() {
        Keeps *a = g.ga.keeps(), *b = g.gb.keeps();
        if (!a || !b) { keeps_off++; return; }
        const bool ca = a->take_change(), cb = b->take_change();
        bool same = ca == cb && a->kept_count() == b->kept_count() && a->kept_best() == b->kept_best();
        for (int i = 0; same && i < cr.set(); i++) same = norm(a->kept_at(i) - b->kept_at(i)) == 0;
        if (!same && !keeps_off++) std::printf("  coin-run: what is kept differs at %.2f: changed %d/%d, best %.3f/%.3f\n", q.t, ca, cb, a->kept_best(), b->kept_best());
        kept += ca && cb;
    }
    void look(const char* when, double later = 0) {
        if (later > 0) pair.look(q, when, later);
        else for (int i = 0; i < 3; i++) pair.look(q, when);   // (at the picture's own time, as a clock that runs is read; one of three is drawn)
        if (poll) keeps();
    }
    void step() {
        f.flown.add(q.p);
        pair.step(q, f);
        if (poll) keeps();
        // By a coin before the clock may start: it is not taken.
        if (cr.set() == kAll && cr.left() == kAll && !cr.running() && -q.p.z > 3)
            for (int i = 0; i < kAll; i++)
                if (norm(cr.coin(i) - q.p) < CoinRun::kTakeM - 0.5) { tally.early++; break; }
    }
    // Whether the script's game draws anything now (that it is what the built-in one draws, the Pair sees to).
    bool drawn() const {
        Mesh2D m;
        g.b->draw(q.t, Pen(pair.lens, q.pose(), 0.5f, &m), pair.st);
        return !m.v.empty();
    }
    void moved() {
        g.a->moved(q.t, f);
        g.b->moved(q.t, f);
        look("moved");
    }
    void area(const Area& a) {
        f.play.set(a);
        moved();
    }
    void down() {
        g.a->restart(q.t);
        g.b->restart(q.t);
        look("down");
    }
    void button() {
        g.a->again(q.t);
        g.b->again(q.t);
        look("button");
    }
    // As the session gives them: and then the game is told of its field, for they may not be in it.
    void give(const Vec3* at, int n, double best_s) {
        g.ga.keeps()->give(at, n, best_s);
        if (Keeps* b = g.gb.keeps()) b->give(at, n, best_s);
        moved();
    }
    void climb(double to = 10) {
        tally.flights++;
        while (-q.p.z < to - 0.3) { q.to({ q.p.x, q.p.y, -to }, 6); step(); }
    }
    void hover(double s) {
        for (const double until = q.t + s; q.t < until;) { q.to(q.p, 1, true); step(); }
    }
    void go(const Vec3& to, double speed, double s) {
        for (const double until = q.t + s; q.t < until;) { q.to(to, speed); step(); }
    }
    void stand(double s) {
        for (const double until = q.t + s; q.t < until;) { q.to({ q.p.x, q.p.y, -0.5 }, 1, true); step(); }
    }
    // Round the field, in and out and up and down, until the coins are all out or so long.
    void round(double s, double r = 40) {
        for (const double until = q.t + s; q.t < until && cr.set() < kAll;) {
            round_a += 0.01 * 10 / r;
            const double out = r + 0.3 * r * std::sin(round_a * 3);
            q.to({ out * std::cos(round_a), out * std::sin(round_a), -10 - 6 * std::sin(round_a) }, 10);
            step();
        }
    }
    // To the nearest coin, one after the other, until so many are left. True: a run to the last one.
    bool run(double speed, int until_left = 0) {
        const double before = cr.best();
        for (const double until = q.t + 600; q.t < until && cr.set() == kAll && cr.left() > until_left;) {
            Vec3 to;
            if (!g.a->targets(&to, 1)) break;
            q.to(to, speed);
            step();
        }
        if (cr.set() != kAll || cr.left()) return false;
        tally.runs++;
        (before <= 0 || cr.best() < before ? tally.best : tally.slower)++;
        return true;
    }
    // The run after one is over starts by itself: the coins are back (and the one it stands by is taken at once).
    void next_run() {
        CHECK(cr.left() == 0);
        hover(Game::kAgainS - 0.5);
        CHECK(cr.left() == 0);
        hover(1.1);
        CHECK(cr.left() >= kAll - 1);
        tally.by_itself += cr.left() >= kAll - 1;
    }
    // Down to the ground, and disarmed there.
    void land() {
        while (-q.p.z > 1.0) { q.to({ q.p.x, q.p.y, -0.5 }, 5); step(); }
        const bool cut = cr.running();
        g.a->landed(q.t);
        g.b->landed(q.t);
        look("landed");
        for (double later : { 0.5, 5.0, 14.0, 16.0, 30.0 }) look("landed", later);
        CHECK(!cr.running());
        tally.cut += cut;
        tally.landings++;
    }
};

// No play area: the coins are left where the quad flies.
void open_field(uint32_t seed) {
    Flight x(seed, field(seed % 2 ? 120 : 80, seed % 3 ? 120 : 30));
    const CoinRun& cr = x.cr;
    // Armed and standing: nothing to start over yet.
    x.stand(1);
    x.down();
    x.button();
    tally.down_none += cr.set() == 0;
    x.climb();
    CHECK(cr.set() == 0);
    if (seed % 3 == 0) {
        // Round and round a small place for longer than 90 s: after that they may be nearer to each other.
        x.round(130, 14);
        double least = 1e9;
        for (int i = 0; i < cr.set(); i++)
            for (int j = 0; j < i; j++) least = std::min(least, std::hypot(cr.coin(i).x - cr.coin(j).x, cr.coin(i).y - cr.coin(j).y));
        CHECK(least < CoinRun::kApartM && least >= CoinRun::kCloserM);
        tally.closer += least < CoinRun::kApartM;
    } else if (seed % 3 == 1) {
        // Some of them out, and the session says the field is another: they are set anew.
        x.round(10);
        CHECK(cr.set() > 0 && cr.set() < kAll);
        x.moved();
        CHECK(cr.set() == 0);
        tally.renewed += cr.set() == 0;
    } else {
        // Some of them out, a landing, and up again: they stay, and the rest follow.
        x.round(10);
        const int n = cr.set();
        CHECK(n > 0 && n < kAll);
        x.land();
        x.stand(17);
        x.down();
        x.climb();
        CHECK(cr.set() >= n);
        tally.partial += cr.set() >= n;
    }
    x.go({ x.f.radius + 30, 0, -10 }, 12, seed % 2 ? 14 : 0);   // (out of the field: none are left there)
    x.round(500);
    CHECK(cr.set() == kAll);
    tally.flown += cr.set() == kAll;

    // A first run, a faster one and a slower one.
    CHECK(x.run(8) && cr.best() > 0);
    const double first = cr.best();
    x.next_run();
    CHECK(x.run(14) && cr.best() < first);
    const double second = cr.best();
    x.next_run();
    x.run(6, 12);
    x.go({ x.f.radius + 40, 0, -10 }, 15, 12);   // (out of the field in the middle of it: the run goes on, and nothing else is said)
    tally.far_out += x.f.far(x.q.p) && cr.running();
    CHECK(x.run(6) && cr.best() == second);

    // Down in the middle of a run: from the start. Again later than 4 s: the same. Again at once: new coins.
    x.next_run();
    x.run(10, 14);
    CHECK(cr.running() && cr.left() <= 14);
    x.down();
    CHECK(cr.set() == kAll && cr.left() == kAll && !cr.running());
    tally.down += cr.left() == kAll;
    x.hover(CoinRun::kNewS + 0.2);
    x.down();
    CHECK(cr.set() == kAll && cr.left() == kAll && cr.best() == second);
    tally.down_late += cr.set() == kAll;

    // Landed in the middle of a run: it does not count, the coins stay. Down on the ground, and up again.
    x.run(10, 12);
    x.land();
    CHECK(cr.set() == kAll && cr.left() == kAll && cr.best() == second);
    x.stand(18);
    x.down();
    tally.on_ground += cr.set() == kAll;
    x.stand(CoinRun::kNewS + 1);
    x.climb();
    CHECK(x.run(12));
    x.land();   // (after the last coin: the time stays to be read)
    x.stand(2);
    x.g.a->other_clock();   // (the times are on another clock: the flight starts over)
    x.g.b->other_clock();
    x.look("clock");

    // Down twice: new coins, and the best time goes with the old ones.
    x.climb();
    x.run(10, 15);
    x.down();
    x.hover(CoinRun::kNewS - 0.2);
    x.down();
    CHECK(cr.set() == 0 && cr.best() == 0);
    tally.down_twice += cr.set() == 0;
    x.hover(2);
    x.round(500);
    CHECK(cr.set() == kAll);
    tally.flown += cr.set() == kAll;
    CHECK(x.run(10) && cr.best() > 0);

    // The button, with no play area: asked for twice, as Down is.
    x.next_run();
    x.run(10, 16);
    x.button();
    CHECK(cr.set() == kAll && cr.left() == kAll);
    tally.button_once += cr.set() == kAll;
    x.hover(1);
    x.button();
    CHECK(cr.set() == 0);
    tally.button_twice += cr.set() == 0;
    x.hover(2);
    x.button();   // (none out: nothing to do)
    x.round(500);
    CHECK(cr.set() == kAll);
    x.run(10, 10);

    // On the ground, Down twice: none are out when it takes off.
    x.land();
    x.down();
    x.stand(1);
    x.down();
    CHECK(cr.set() == 0);
    tally.on_ground += cr.set() == 0;
    x.stand(1);
    x.climb();
    x.round(20);
    CHECK(cr.set() > 0);
    x.land();
}

// A play area: the coins are spread over it at once.
void play_area(uint32_t seed) {
    const double half = seed % 2 ? 60 : 45;
    const Area big = square(half, 20, 0);
    Flight x(100 + seed, field(120, seed % 3 ? 120 : 30), &big);
    const CoinRun& cr = x.cr;
    x.stand(1);
    x.button();
    x.down();
    tally.down_none += cr.set() == 0;
    x.climb();
    CHECK(cr.set() == kAll);
    tally.spread += cr.set() == kAll;
    const int kept = x.kept;
    CHECK(x.run(20) && cr.best() > 0);   // (to the nearest at once: by it before the clock may start)
    CHECK(x.kept > kept);                // (spread, and now flown: the ones to keep)

    // In the middle of a run, a wider area with all the coins in it: they stay, and the run goes on.
    x.next_run();
    x.run(11, 14);
    int left = cr.left();
    CHECK(cr.running() && left <= 14 && left > 0);
    x.area(square(half + 15, 20, 0));
    CHECK(cr.set() == kAll && cr.left() == left && cr.running());
    tally.went_on += cr.running() && cr.left() == left;
    x.run(11, 12);
    x.go({ 20 + half + 15 + 60, 0, -10 }, 15, 12);   // (far out of it in the middle of the run: it goes on, and nothing else is said)
    tally.far_out += x.f.far(x.q.p) && cr.running();
    x.run(11, 9);
    // The area gone: the same.
    left = cr.left();
    x.area(Area());
    CHECK(cr.set() == kAll && cr.left() == left && cr.running());
    tally.stayed += cr.set() == kAll;
    CHECK(x.run(11));
    // With no area the button is asked for twice.
    x.next_run();
    x.button();
    CHECK(cr.set() == kAll);
    tally.button_once += cr.set() == kAll;
    x.hover(CoinRun::kNewS + 0.2);
    x.button();   // (later than 4 s: once more)
    CHECK(cr.set() == kAll);
    x.hover(CoinRun::kNewS + 0.2);

    // An area again, and smaller: coins are out of it, so there are new ones in it.
    x.run(11, 15);
    x.area(square(30, 20, 0));
    CHECK(cr.set() == 0);
    tally.renewed += cr.set() == 0;
    x.hover(0.1);
    CHECK(cr.set() == kAll);
    tally.spread += cr.set() == kAll;
    for (int i = 0; i < kAll; i++) CHECK(x.f.inside(cr.coin(i), CoinRun::kEdgeM));

    // The button, in a play area: new coins at once.
    x.run(12, 10);
    const Vec3 was = cr.coin(0);
    x.button();
    CHECK(cr.set() == 0);
    x.hover(0.1);
    CHECK(cr.set() == kAll && norm(cr.coin(0) - was) > 0);
    tally.button_area += cr.set() == kAll;
    CHECK(x.run(12));

    // Down twice: new coins too.
    x.next_run();
    x.run(12, 16);
    x.down();
    CHECK(cr.left() == kAll);
    tally.down += cr.left() == kAll;
    x.hover(1);
    x.down();
    CHECK(cr.set() == 0);
    tally.down_twice += cr.set() == 0;
    x.hover(0.1);
    CHECK(cr.set() == kAll);

    // An area too small for them: said in amber, looked for again every 2 s, and on the ground too.
    x.area(seed % 2 ? square(8, 0, 0) : square(7, 30, 0));
    x.hover(5);
    CHECK(cr.set() == 0);
    GameText said;
    x.g.b->text(x.q.t, true, &said);
    CHECK(said.warn && !std::strcmp(said.sub, "THE PLAY AREA IS TOO SMALL FOR THIS"));
    tally.no_room += said.warn;
    x.button();
    x.hover(3);
    x.down();
    x.hover(1);
    x.land();
    x.g.b->text(x.q.t + 20, true, &said);
    CHECK(said.warn);
    x.stand(17);
    x.button();
    x.stand(1);

    // The first one back, on the ground; up, and they are spread again.
    x.area(big);
    x.stand(1);
    x.climb();
    CHECK(cr.set() == kAll);
    tally.spread += cr.set() == kAll;
    CHECK(x.run(12));
    x.land();
    // The button on the ground: none out until it is up again.
    x.button();
    CHECK(cr.set() == 0);
    tally.on_ground += cr.set() == 0;
    x.stand(1);
    x.climb();
    CHECK(cr.set() == kAll);
    x.run(12, 12);
    x.land();
}

// Coins from the files, as the session gives them.
void from_files(uint32_t seed) {
    const bool in_area = seed % 2;
    const Area sq = square(60, 20, 0);
    Flight x(200 + seed, field(120, 120), in_area ? &sq : nullptr);
    const CoinRun& cr = x.cr;
    Rng dice;
    dice.seed(seed);
    Vec3 at[kAll], other[kAll], bad[kAll];
    for (int i = 0; i < kAll; i++) {   // (made up: a ring about the middle of the area)
        const double a = i * 18 * kDeg, r = 28 + 5 * (i % 3) + dice.in(0, 2);
        at[i] = { 20 + r * std::cos(a), r * std::sin(a), -(6.0 + 2 * (i % 5)) };
        other[i] = at[i] + Vec3{ 3, 3, -1 };
        bad[i] = at[i];
    }
    bad[7].y = std::nan("");
    // Not all of them, or one that is no place: refused.
    x.give(at, kAll - 1, 40);
    x.give(bad, kAll, 40);
    CHECK(cr.set() == 0);
    tally.refused += 2 * (cr.set() == 0);
    // With a best time; or with one that is no time.
    const double best_s = seed % 3 == 0 ? std::nan("") : seed % 3 == 1 ? 500 : 12;
    const int kept = x.kept;
    x.give(at, kAll, best_s);
    CHECK(cr.set() == kAll && norm(cr.coin(5) - at[5]) == 0 && cr.best() == (seed % 3 ? best_s : 0));
    CHECK(x.kept == kept);   // (as they are kept already)
    tally.given += cr.set() == kAll;
    Vec3 to[kAll];
    CHECK(x.drawn() && x.g.b->targets(to, kAll) == kAll && !x.g.b->best_text().empty() == (seed % 3 != 0));   // before the first take-off: they are seen
    tally.seen_before += x.drawn();
    // Some are out: no others are taken.
    x.give(other, kAll, 5);
    CHECK(norm(cr.coin(5) - at[5]) == 0 && cr.best() == (seed % 3 ? best_s : 0));
    tally.refused += norm(cr.coin(5) - at[5]) == 0;
    x.stand(1);
    x.climb();
    CHECK(x.run(12));
    CHECK(seed % 3 == 2 ? cr.best() == 12 : cr.best() > 12 && cr.best() < 500);
    CHECK(seed % 3 == 2 ? x.kept == kept : x.kept == kept + 1);   // (a better time: to be kept)
    x.land();
    x.stand(Game::kAgainS + 1);
    CHECK(!x.drawn() && x.g.b->targets(to, kAll) == 0);   // after the landing it is as it was left: all of them taken
    x.down();
    CHECK(x.drawn() && x.g.b->targets(to, kAll) == kAll);   // Down, on the ground: they are all there again
    tally.seen_after += x.drawn();
    x.stand(CoinRun::kNewS + 1);

    // New ones asked for on the ground, and coins given that are not all in the play area: there
    // they are no use. One is 2.5 m from its edge, and that is out; 2.9 m is in.
    x.down();
    x.stand(1);
    x.down();
    CHECK(cr.set() == 0);
    for (int i = 0; i < kAll; i++) other[i] = at[i];
    other[3] = { 20 + 60 - (seed % 4 < 2 ? 2.5 : 2.9), 5, -8 };
    x.give(other, kAll, 33);
    if (in_area && seed % 4 < 2) {
        CHECK(cr.set() == 0 && cr.best() == 0);
        tally.given_out += cr.set() == 0;
    } else {
        CHECK(cr.set() == kAll && cr.best() == 33);
        tally.given += cr.set() == kAll;
    }
    x.stand(1);
    x.climb();
    CHECK(cr.set() == kAll);
    x.run(12, 8);
    x.land();
}

// What is to be kept is not asked for until late: set by flying, then Down twice, then a play
// area. What was to be kept of the first ones is still owed when the next are out.
void kept_late(uint32_t seed) {
    Flight x(300 + seed, field(120, 120));
    const CoinRun& cr = x.cr;
    x.poll = false;
    x.climb();
    x.round(500);
    CHECK(cr.set() == kAll);
    x.down();
    x.hover(1);
    x.down();
    CHECK(cr.set() == 0);
    x.area(square(50, 20, 0));
    x.hover(1);
    CHECK(cr.set() == kAll);
    x.keeps();
    CHECK(x.kept == 1);
    tally.kept_late += x.kept;
    x.keeps();
    CHECK(x.kept == 1);
    x.poll = true;
    x.run(12, 10);
    x.land();
}

// In a session, on the ground before the first flight: the files are asked for once, the coins
// given are seen and read, and nothing is owed. (Places made up.)
void in_session(bool files) {
    Session sa, sb;
    Scene scene_a, scene_b;
    int off = 0, frames = 0;
    for (Session* s : { &sa, &sb }) {
        s->configure(SessionConfig());
        s->set_layers(false, false, false);
        Extras x;
        x.game = GameId::kCoins;
        x.coin_files = true;
        if (s == &sb) {
            auto src = std::make_shared<ScriptSource>();
            src->pkg = builtin("coin-run");
            src->key = "coin-run";
            src->name = "COIN RUN";
            x.mod = src;
        }
        s->set_extras(x);
    }
    CHECK(sb.games().source() != nullptr && sa.games().source() == nullptr);
    Pilot q;
    double lat = 0, lon = 0, lat_b = 0, lon_b = 0;
    CHECK(!sa.want_coins(&lat, &lon) && !sb.want_coins(&lat_b, &lon_b));
    auto stand = [&](int n) {
        for (int i = 0; i < n; i++) {
            q.to({}, 1, true);
            for (Session* s : { &sa, &sb }) {
                s->gyro(q.t, q.pose().q);
                if (q.k % 20 == 0) s->fc_attitude(q.t, 0, 0, 0);
                if (q.k % 10 == 0) s->gps(q.t, 12, 34, 2, 12, 0, 0);
                if (q.k % 15 == 0) s->height(q.t, 0, 0);
            }
            sa.frame(q.t, &scene_a);
            sb.frame(q.t, &scene_b);
            frames++;
            off += !(same(scene_a.game, scene_b.game) && scene_a.mesh.v == scene_b.mesh.v);
        }
    };
    stand(300);
    CHECK(!std::strcmp(scene_b.game.title, "COINS OUT 0 OF 20"));
    const bool wa = sa.want_coins(&lat, &lon), wb = sb.want_coins(&lat_b, &lon_b);
    CHECK(wa && wb && lat == lat_b && lon == lon_b);
    CHECK(!sa.want_coins(&lat, &lon) && !sb.want_coins(&lat_b, &lon_b));
    CoinRun::Kept k, out;
    k.lat = 12;
    k.lon = 34;
    k.best_s = 50;
    for (int i = 0; i < kAll; i++) k.coins.push_back({ 15 + i * 4.0, (i % 4) * 3.0, -8.0 - i % 3 });
    sa.give_coins(files ? &k : nullptr);
    sb.give_coins(files ? &k : nullptr);
    stand(100);
    CHECK(!std::strcmp(scene_b.game.title, files ? "20 COINS" : "COINS OUT 0 OF 20"));
    CHECK(!files || !std::strcmp(scene_b.game.sub, "THE FIRST STARTS THE CLOCK   BEST 50.00"));
    CHECK(!files || !scene_b.mesh.v.empty());
    CHECK(sa.games().game()->best_text() == sb.games().game()->best_text());
    Vec3 pa[kAll], pb[kAll];
    const int na = sa.games().game()->targets(pa, kAll), nb = sb.games().game()->targets(pb, kAll);
    CHECK(na == nb && na == (files ? kAll : 0));
    for (int i = 0; i < na && i < nb; i++) CHECK(norm(pa[i] - pb[i]) == 0);
    CHECK(!sa.take_coins(&out) && !sb.take_coins(&out));   // as they are kept already
    CHECK(off == 0);
    if (off) std::printf("  coin-run in a session: %d of %d pictures differ\n", off, frames);
    tally.pictures += frames;
    tally.sessions++;
}

}  // namespace

void coins_same() {
    in_session(true);
    in_session(false);
    for (uint32_t seed = 1; seed <= 6; seed++) open_field(seed);
    for (uint32_t seed = 1; seed <= 6; seed++) play_area(seed);
    for (uint32_t seed = 1; seed <= 6; seed++) from_files(seed);
    for (uint32_t seed = 1; seed <= 2; seed++) kept_late(seed);
    const Tally& n = tally;
    CHECK(n.flown >= 12 && n.closer >= 2 && n.spread >= 18 && n.early > 0);
    CHECK(n.runs >= 40 && n.best >= 20 && n.slower >= 6 && n.by_itself >= 40);
    CHECK(n.down >= 12 && n.down_late >= 6 && n.down_twice >= 12 && n.down_none >= 12);
    CHECK(n.button_area >= 6 && n.button_once >= 12 && n.button_twice >= 6 && n.on_ground >= 18);
    CHECK(n.stayed >= 6 && n.went_on >= 6 && n.renewed >= 8 && n.no_room >= 6 && n.cut >= 12 && n.partial >= 2);
    CHECK(n.given >= 9 && n.refused >= 18 && n.given_out >= 1 && n.kept >= 40 && n.kept_late == 2 && n.seen_before >= 6 && n.seen_after >= 6 && n.sessions == 2);
    CHECK(n.flights >= 50 && n.landings >= 50 && n.far_out >= 12 && n.worst > 0 && n.worst < 300);
    std::printf("  coin-run as a script against the built-in: %d pictures, %s; %d steps a picture at the most\n", n.pictures, fails ? "see above" : "the same", n.worst);
    std::printf("  flights %d, landings %d (%d in the middle of a run, %d with some of the coins out)\n", n.flights, n.landings, n.cut, n.partial);
    std::printf("  coins set by flying %d times (%d with some nearer after 90 s), spread over a play area %d times, flown by before the clock may start in %d pictures\n", n.flown,
                n.closer, n.spread, n.early);
    std::printf("  runs to the last coin %d: a best time %d, slower than it %d; the next run by itself %d\n", n.runs, n.best, n.slower, n.by_itself);
    std::printf("  Down: once %d, again after 4 s %d, twice (new coins) %d, with none out %d; the button: in a play area %d, without one once %d and twice %d; on the ground %d\n",
                n.down, n.down_late, n.down_twice, n.down_none, n.button_area, n.button_once, n.button_twice, n.on_ground);
    std::printf("  another field: the coins stayed %d, a run went on %d, new coins %d; a play area too small %d; far out in a run %d\n", n.stayed, n.went_on, n.renewed, n.no_room,
                n.far_out);
    std::printf("  coins given %d, refused %d, given but not in the play area %d; to be kept %d times, owed from before %d; drawn before the first take-off %d, after a landing %d; asked for and given in a session %d\n",
                n.given, n.refused, n.given_out, n.kept, n.kept_late, n.seen_before, n.seen_after, n.sessions);
}
