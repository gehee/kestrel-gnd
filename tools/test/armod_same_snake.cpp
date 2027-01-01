#include "ar/snake.hpp"
#include "tools/test/armod_same.hpp"

// Snake: the flights every game gets (not in a room: it is not played in one), and then its own -
// pellets taken with the tail kept clear of, so that it grows; tight circles until the tail is
// flown into; the next pellet, which starts another run; and a landing in the middle of a run.
void snake_same() {
    played_same("snake", GameId::kSnake, 12, 6, false);
    int pictures = 0, hits = 0, most = 0;
    for (uint32_t seed = 1; seed <= 8; seed++) {
        Field f = field(seed % 2 ? 120 : 80, 120);
        if (seed % 3 == 0) f.play.set(square(55, 10, 0));
        Both g("snake", GameId::kSnake, seed);
        const Snake& sn = static_cast<const Snake&>(*g.a);
        Pair pair{ *g.a, *g.b };
        pair.st.look = seed % 4 == 0 ? Look::kLowPoly : Look::kNeon;
        Pilot q;
        auto step = [&] {
            f.flown.add(q.p);
            pair.step(q, f);
            most = std::max(most, sn.score());
        };
        while (-q.p.z < 12) { q.to({ q.p.x, q.p.y, -13 }, 6); step(); }
        for (int run = 0; run < 3; run++) {
            for (const double until = q.t + 70; q.t < until;) { ar_pilot::fly_snake(q, sn, 11); step(); }
            // Round and round, tighter than the tail is long: into it.
            const Vec3 c = q.p;
            const bool was_over = sn.state() == Snake::kOver;
            for (const double until = q.t + 40; q.t < until && (was_over || sn.state() == Snake::kRun);) {
                const double a = q.t * 1.6;
                q.to({ c.x + 5 * std::cos(a), c.y + 5 * std::sin(a), c.z }, 8);
                step();
            }
            hits += !was_over && sn.state() == Snake::kOver;
            if (run == 1) for (const double until = q.t + 12; q.t < until;) { q.to(q.p, 1, true); step(); }   // (over, and nothing taken: the next run by itself)
        }
        for (const double until = q.t + 30; q.t < until;) { ar_pilot::fly_snake(q, sn, 11); step(); }
        g.a->landed(q.t);
        g.b->landed(q.t);
        for (double later : { 0.5, 5.0, 14.0, 16.0, 30.0 }) pair.look(q, "landed", later);
        while (-q.p.z < 12) { q.to({ q.p.x, q.p.y, -13 }, 6); step(); }
        for (const double until = q.t + 40; q.t < until;) { ar_pilot::fly_snake(q, sn, 11); step(); }
        g.done(pair, "snake", seed);
        pictures += pair.steps;
    }
    CHECK(hits >= 4 && most >= 5);
    std::printf("  snake, its own flights: %d pictures, the tail flown into %d times, %d pellets in a run at the most\n", pictures, hits, most);
}
