#pragma once
// A recording's camera samples (the I lines of a .kar), and the turn they make: for the tools
// that give a replayed Session what the goggles had of them when each frame was drawn
// (Session::ahead; on the goggles, motion::ImuStream::turn_ahead).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "ar/geom.hpp"

namespace ar {

struct Sample { double t; double w[3]; };
// The camera's turn from a to b (camera at a from camera at b) by the samples up to index n,
// each rate held from its sample to the next; past the newest, the mean of its last 4 ms, dying
// away over fade seconds as on the goggles (0: held).
inline Quat turn(const std::vector<Sample>& s, size_t n, double a, double b, double fade = 0.005) {
    Quat q;
    if (!n || b <= a) return q;
    size_t i = std::upper_bound(s.begin(), s.begin() + n, a, [](double x, const Sample& y) { return x < y.t; }) - s.begin();
    if (i) i--;
    double at = a;
    while (at < b) {
        const bool more = i + 1 < n;
        const double to = more ? std::min(b, s[i + 1].t) : b;
        double span = to - at;
        double w[3] = { s[i].w[0], s[i].w[1], s[i].w[2] };
        if (!more) {
            int k = 0;
            w[0] = w[1] = w[2] = 0;
            for (size_t j = n; j-- > 0 && s[n - 1].t - s[j].t < 0.004; k++) for (int c = 0; c < 3; c++) w[c] += s[j].w[c];
            for (double& x : w) x /= std::max(1, k);
            if (fade > 0) span = fade * (1 - std::exp(-span / fade));
        }
        if (to > at && to - at < 0.1) {
            const double r[3] = { w[0] * span, w[1] * span, w[2] * span };
            q = motion::qnorm(motion::qmul(q, motion::qexp(r)));
        }
        at = to;
        if (more && to >= s[i + 1].t) i++;
    }
    return q;
}

// An I line taken (true), in time order.
inline bool take_sample(const char* line, std::vector<Sample>* into) {
    if (line[0] != 'I' || line[1] != ' ') return false;
    Sample x;
    if (std::sscanf(line + 1, "%lf %lf %lf %lf", &x.t, &x.w[0], &x.w[1], &x.w[2]) == 4 && (into->empty() || x.t > into->back().t)) into->push_back(x);
    return true;
}

}  // namespace ar
