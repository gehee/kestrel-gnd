// Host test of display/chase.hpp with race_next.hpp and lock_target.hpp: a model
// of EARLY FRAME's deadline commit in step with the camera, the vblank where the
// display lock would put it, pictures coming over an uneven link.
//   g++ -std=c++17 -I. -o chase_test tools/test/chase_test.cpp
#include <cmath>
#include <cstdio>
#include <memory>
#include <random>
#include "display/chase.hpp"
#include "display/lock_target.hpp"
#include "display/race_next.hpp"

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

struct Pic { uint64_t pts; bool early; double row_us; uint64_t t; };
using Ptr = std::shared_ptr<Pic>;
struct Out { double wait = 0; int up = 0, lost = 0, skipped = 0, pauses = 0, late_refresh = 0; };

// 120 fps on 120 Hz as measured on a Lite+: top decoded 12.7 ms after the
// capture, the last slice in 15.4, decoded 16.3; each up to jitter us later,
// one in a hundred by spike us. head < 0: whole pictures. miss: one refresh
// lost at picture 3000 (a stall). keep: early ones kept beside a waiting one.
static Out run(int head, double jitter, double spike, bool miss = false, bool keep = true) {
    const double P = 8333, commit = 1200, slack = 600, reach = 3800, margin = 1000, cutoff = 1300;
    const int N = 6000;
    std::mt19937 rnd(7);
    std::uniform_real_distribution<double> r(0, 1);
    std::vector<double> top(N), in(N), done(N), u;
    for (int i = 0; i < N; i++) {
        const double c = i * P + 100000;
        top[i] = c + 12700 + r(rnd) * jitter;
        in[i] = std::max(top[i] + 300, c + 15400 + r(rnd) * jitter + (r(rnd) < 0.01 ? spike : 0));
        done[i] = in[i] + 900;
        double ready = done[i];
        if (head >= 0) {
            ready = std::max(top[i], head ? double(display::chase_ready_us(uint64_t(in[i]), uint64_t(done[i]), head, reach, margin, commit)) : in[i]);
            ready = std::min(ready, done[i]);
        }
        u.push_back(display::lock_mod(ready, P));
    }
    double w, l;
    const double vb0 = display::lock_target(u, P, cutoff, 0, &w, &l);
    display::Chase chase;
    chase.set({head, 1000});
    Out o;
    Ptr latest;
    display::RaceNext<Ptr> next;
    int qi = 0, last = -1;
    bool bet_up = false;
    double boundary = 0;
    uint64_t shown = UINT64_MAX;
    for (double vb = vb0 + 20 * P; vb < 100000 + (N - 2) * P; vb += P) {
        // The commit's stretch before this vblank, in steps of 50 us.
        for (double t = vb - commit; t <= vb - slack; t += 50) {
            while (true) {   // the queue: tops and wholes in time order
                const int i = qi / 2;
                if (i >= N) break;
                const bool early = qi % 2 == 0;
                const double at = early ? top[i] : done[i];
                if (at > t) break;
                qi++;
                if (early && head < 0) continue;
                auto p = std::make_shared<Pic>(Pic{uint64_t(i), early, 0, uint64_t(at)});
                if (early) chase.top(p->pts, p->t); else chase.whole(p->pts, p->t);
                if (!early && p->pts == shown) {
                    shown = UINT64_MAX;
                    const bool lost = at > boundary;
                    o.lost += lost;
                    if (bet_up) chase.bet(lost, uint64_t(at));
                    bet_up = false;
                    continue;
                }
                if (next.offer(latest, p, keep)) continue;
                latest = p;
            }
            if (!latest) continue;
            if (miss && std::fabs(vb - vb0 - 3000 * P) < 1) continue;
            chase.publish(uint64_t(t));
            bool bet = false;
            const auto safe = [&](const Ptr& p) {
                bet = false;
                double eta = in[p->pts] <= t ? in[p->pts] + 900 : 0;
                if (!eta && chase.betting()) { eta = double(chase.guess(p->t, uint64_t(t))); bet = true; }
                if (!eta || vb + reach < eta + margin) return false;
                boundary = vb + reach;
                return true;
            };
            if (latest->early && !safe(latest)) continue;
            next.commit(latest, safe);
            if (latest->early) { shown = latest->pts; bet_up = bet; }
            const int n = int(latest->pts);
            if (last >= 0) o.skipped += n - last - 1;
            last = n;
            o.wait += vb - (100000 + n * P);
            if (n > 3500) o.late_refresh += vb - (100000 + n * P) > (head < 0 ? 26000 : 22500);
            o.up++;
            latest = nullptr;
            next.reset();
            break;
        }
    }
    o.wait /= o.up * 1000.0;
    o.pauses = int(chase.take_pauses());
    std::printf("head %5d, jitter %4.0f, spike %5.0f: up %.2f ms after the capture, %d skipped, %d lost of %d\n", head, jitter, spike,
                o.wait, o.skipped, o.lost, o.up);
    return o;
}

int main() {
    using display::Chase;
    using display::ChaseConf;
    CHECK(ChaseConf().head_us == 3000 && ChaseConf().lost_permille == 20);
    CHECK(ChaseConf::parse("3000 15").head_us == 3000 && ChaseConf::parse("3000 15").lost_permille == 15);
    CHECK(ChaseConf::parse("0").head_us == 0 && ChaseConf::parse("0").lost_permille == 20);
    for (const char* s : {"", "off", "-5", "9000", (const char*)nullptr}) CHECK(ChaseConf::parse(s).head_us == -1);
    // Ready: the head start, no more than the scan-out allows, never later than the last slice.
    CHECK(display::chase_ready_us(100000, 100900, 2000, 3800, 1000, 1200) == 98000);
    CHECK(display::chase_ready_us(100000, 100900, 8000, 3800, 1000, 1200) == 96900);
    CHECK(display::chase_ready_us(100000, 100900, 8000, 500, 1000, 1200) == 100000);

    // Bets: none until the gaps are known, a pause after too many lost, then again.
    Chase c;
    c.set({3000, 20});
    c.publish(1);
    CHECK(!c.betting() && c.guess(1000, 1000) == 0);
    for (int i = 0; i < 100; i++) { c.top(i, i * 8333 + 1000); c.whole(i, i * 8333 + 4600 + i % 10); }
    c.publish(900000);
    CHECK(c.betting() && c.guess(1000000, 1000000) >= 1003600 && c.guess(1000000, 1000000) <= 1003609);
    CHECK(c.guess(1000000, 1010000) == 1010700);
    for (int i = 0; i < 100; i++) c.bet(i == 40 || i == 80, 1000000 + i * 8333);
    CHECK(c.betting());                      // two of a hundred prove nothing
    c.bet(true, 1900000);
    CHECK(!c.betting() && c.take_pauses() == 1);
    c.publish(1900000 + Chase::kPauseUs - 1);
    CHECK(!c.betting());
    c.publish(1900000 + Chase::kPauseUs);
    CHECK(c.betting());
    c.set({0, 20});
    CHECK(!c.betting());

    // A minute at 120 fps, one picture in `every` lost: how many wrong ones are seen, how many pauses.
    struct Minute { int lost = 0, pauses = 0; double betting = 0; };
    const auto minute = [](double one_in, int permille, bool even, unsigned seed, int seconds = 60) {
        Chase k;
        k.set({3000, permille});
        for (int i = 0; i < 100; i++) { k.top(i, i * 8333 + 1000); k.whole(i, i * 8333 + 4600); }
        std::mt19937 rnd(seed);
        std::uniform_real_distribution<double> r(0, 1);
        Minute m;
        const int n = seconds * 120;
        for (int i = 0; i < n; i++) {
            const uint64_t t = 1000000 + uint64_t(i) * 8333;
            k.publish(t);
            if (!k.betting()) continue;
            m.betting += 1.0 / n;
            const bool lost = one_in > 0 && (even ? i % int(one_in) == 0 : r(rnd) < 1 / one_in);
            m.lost += lost;
            k.bet(lost, t);
        }
        m.pauses = int(k.take_pauses());
        return m;
    };
    // One in 80, under the 2 % a pause took before: 90 wrong pictures a minute then, with no pause at all.
    const Minute before = minute(80, 1000, true, 1), now = minute(80, 20, true, 1);
    std::printf("1 in 80 lost: %d wrong a minute never paused, %d with %d pauses\n", before.lost, now.lost, now.pauses);
    CHECK(before.lost == 90 && before.pauses == 0);
    CHECK(now.lost < before.lost / 2 && now.pauses >= 2);
    // Going on for ten minutes: each pause longer than the last, to a wrong picture every few seconds at most.
    const Minute on = minute(80, 20, true, 1, 600);
    std::printf("  ten minutes of it: %d wrong, betting %.0f %%\n", on.lost, on.betting * 100);
    CHECK(on.lost < 120);
    // A good link (1 in 400, lost at random) keeps its bets.
    double kept = 0;
    int pauses = 0;
    for (unsigned s = 1; s <= 20; s++) { const Minute m = minute(400, 20, false, s, 600); kept += m.betting / 20; pauses += m.pauses; }
    std::printf("1 in 400 lost: betting %.1f %%, %d pauses in 200 minutes\n", kept * 100, pauses);
    CHECK(kept > 0.95);
    // Quiet for long enough, a pause is a short one again.
    Chase d;
    d.set({3000, 20});
    for (int i = 0; i < 100; i++) { d.top(i, i * 8333 + 1000); d.whole(i, i * 8333 + 4600); }
    const auto lose = [&](uint64_t at) { for (int i = 0; i < 3; i++) d.bet(true, at + i); return at + 2; };
    const auto paused = [&](uint64_t from, uint64_t us) { d.publish(from + us - 1); const bool p = !d.betting(); d.publish(from + us); return p && d.betting(); };
    uint64_t at = lose(1000000);
    CHECK(paused(at, Chase::kPauseUs));
    at = lose(at + Chase::kPauseUs + 1000000);
    CHECK(paused(at, 2 * Chase::kPauseUs));
    at = lose(at + 2 * Chase::kPauseUs + Chase::kCalmUs);
    CHECK(paused(at, Chase::kPauseUs));
    for (uint64_t us = Chase::kPauseUs, i = 0; i < 8; i++, us = std::min(us * 2, Chase::kMaxPauseUs)) at = lose(at + us + 1000000);
    CHECK(paused(at, Chase::kMaxPauseUs));

    // On a steady link: each step sooner than the last, none lost on last slices only.
    const Out whole = run(-1, 600, 0), safe = run(0, 600, 0), early = run(3000, 600, 0);
    CHECK(whole.lost == 0 && safe.lost == 0 && early.lost == 0);
    CHECK(safe.wait < whole.wait - 0.5 && early.wait < whole.wait - 2.0);
    CHECK(whole.skipped + safe.skipped + early.skipped <= 3);
    // An uneven one: last slices only still never lose; bets do, a few.
    const Out w2 = run(-1, 1500, 3000), s2 = run(0, 1500, 3000), e2 = run(3000, 1500, 3000);
    CHECK(s2.lost == 0);
    CHECK(e2.lost > 0 && e2.lost < e2.up / 50);
    CHECK(e2.wait < w2.wait - 2.0 && e2.skipped <= w2.skipped + 10);   // refused bets are pictures skipped
    // One refresh missed: back in time at once - and not where early ones are not kept.
    const Out back = run(3000, 600, 0, true), stuck = run(3000, 600, 0, true, false);
    CHECK(back.late_refresh == 0);
    CHECK(stuck.late_refresh > 1000);
    std::printf(fails ? "chase_test: %d FAILED\n" : "chase_test: all passed\n", fails);
    return fails != 0;
}
