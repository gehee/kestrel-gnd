#pragma once
// Where DISPLAY > Refresh Sync puts the vblank against the pictures: shared by
// the lock that moves the screen (display_lock.cpp, NUDGE and FOLLOW) and the
// one that moves the camera (lead_lock.hpp, LEAD), and tested without a
// display (tools/test/lead_lock_test.cpp).
#include <algorithm>
#include <cmath>
#include <vector>

namespace display {

// A better position by less than this is not worth a move, us.
constexpr double kLockStayUs = 30;
// A picture past the deadline is not shown a refresh late: the next one
// overtakes it and it is dropped, a visible stutter. Weighed as this much
// wait, a position with 1 fewer of 200 dropped is worth 0.5 ms more wait for
// the rest (minimizing the wait alone kept ~5% past it, 20 MHz worse).
constexpr double kLockDroppedUs = 100000;

inline double lock_wrap(double x, double P) {   // into [-P/2, P/2)
    x = std::fmod(x, P);
    if (x >= P / 2) x -= P;
    if (x < -P / 2) x += P;
    return x;
}
inline double lock_mod(double x, double P) { x = std::fmod(x, P); return x < 0 ? x + P : x; }

// The cost of the vblank at shift g on the samples' reference (u: each
// picture's phase in the refresh P, us): each picture shows at the first
// vblank at least cutoff_us after it arrives - the expected wait to it, a
// dropped one counted as kLockDroppedUs. Also that wait alone, and the share
// of pictures past the deadline.
inline double lock_cost(const std::vector<double> &u, double P, double cutoff_us, double g, double *wait,
                        double *late) {
    const double C = P - cutoff_us;
    const size_t N = u.size();
    double w = 0;
    int n_late = 0;
    for (double s : u) {
        const double x = lock_mod(s - g, P);
        if (x <= C + 0.01) w += P - x;
        else { w += 2 * P - x; n_late++; }
    }
    if (wait) *wait = N ? w / N : 0;
    if (late) *late = N ? (double)n_late / N : 0;
    return N ? (w + n_late * kLockDroppedUs) / N : 0;
}

// Where the vblank should be, as a shift on that reference: the cost is least
// with the deadline just after one of the pictures (between those points it
// only grows), so those are the candidates. Of the ones within stay_us of the
// best, the nearest to G, where the vblank is now. Also the expected wait and
// the share of pictures past the deadline at G.
// lock_cost at every candidate at once, from the pictures sorted: the wait is
// N P less the pictures' phases after g (s - g, plus P for those before g)
// plus P for each one late - those after g + P - cutoff, round the circle -
// so a candidate costs two binary searches, not a pass over all N (LEAD looks
// at 10 s of pictures: 1200 of them at 120 fps). Same figures as lock_cost.
struct LockCostSorted {
    std::vector<double> s;
    double P = 0, C = 0, sum = 0;
    LockCostSorted(const std::vector<double> &u, double P_, double cutoff_us) : s(u), P(P_), C(P_ - cutoff_us) {
        std::sort(s.begin(), s.end());
        for (double v : s) sum += v;
    }
    size_t below(double v) const { return (size_t)(std::lower_bound(s.begin(), s.end(), v) - s.begin()); }
    size_t at_most(double v) const { return (size_t)(std::upper_bound(s.begin(), s.end(), v) - s.begin()); }
    double operator()(double g) const {
        const size_t N = s.size();
        if (!N) return 0;
        const double xsum = sum - N * g + P * below(g);
        // late: x > C + 0.01, x = s - g round the circle, so s in (g + C + 0.01, g + P)
        const double lo = g + C + 0.01;
        size_t late;
        if (lo >= P) late = below(g) - std::min(below(g), at_most(lo - P));
        else late = (N - at_most(lo)) + below(g);
        const double w = N * P - xsum + P * late;
        return (w + late * kLockDroppedUs) / N;
    }
};

inline double lock_target(const std::vector<double> &u, double P, double cutoff_us, double G,
                          double *wait_now, double *late_now, double stay_us = kLockStayUs) {
    const size_t N = u.size();
    const double now = lock_cost(u, P, cutoff_us, G, wait_now, late_now);
    if (!N) return G;
    const LockCostSorted cost(u, P, cutoff_us);
    std::vector<double> gs, ws;
    gs.reserve(N);
    ws.reserve(N);
    double best = 1e18;
    for (double s : u) {
        const double g = lock_mod(s + cutoff_us, P);
        const double w = cost(g);
        gs.push_back(g);
        ws.push_back(w);
        if (w < best) best = w;
    }
    if (now <= best + stay_us) return G;
    double pick = G, dist = 1e18;
    for (size_t i = 0; i < N; i++) {
        if (ws[i] > best + stay_us) continue;
        const double dd = std::fabs(lock_wrap(gs[i] - G, P));
        if (dd < dist) { dist = dd; pick = gs[i]; }
    }
    return pick;
}

}  // namespace display
