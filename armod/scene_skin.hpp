#pragma once
// A model that moves: its corners hang on joints, and each joint has a place for each frame - a 3 x 4 matrix by rows, in
// the model's own axes. Worked out the same way by the mod's process and by the goggles, which believe none of its sums.
#include <algorithm>
#include <cmath>
#include <vector>

#include "armod/scene_wire.hpp"

namespace armod {
namespace skin {

struct Box { double lo[3] = { 1e9, 1e9, 1e9 }, hi[3] = { -1e9, -1e9, -1e9 }; bool any() const { return hi[0] >= lo[0]; }
    void add(const float* p) { for (int i = 0; i < 3; i++) { lo[i] = std::min(lo[i], (double)p[i]); hi[i] = std::max(hi[i], (double)p[i]); } } };

inline void put(const float* m, const double* p, double* o) {
    for (int r = 0; r < 3; r++) o[r] = m[4 * r] * p[0] + m[4 * r + 1] * p[1] + m[4 * r + 2] * p[2] + m[4 * r + 3];
}
// The matrix a corner has between two frames. frames: joints matrices for each, one frame after the other.
inline void at(const wire::Skin& s, const float* frames, int joints, int a, int b, float mix, float* o) {
    std::fill(o, o + 12, 0.0f);
    for (int k = 0; k < 4; k++) {
        if (!s.w[k]) continue;
        const float *x = frames + 12 * ((size_t)a * (size_t)joints + s.j[k]), *y = frames + 12 * ((size_t)b * (size_t)joints + s.j[k]);
        const float w = s.w[k] / 255.0f;
        for (int i = 0; i < 12; i++) o[i] += w * (x[i] + (y[i] - x[i]) * mix);
    }
}
// The ball about middle that nothing of it ever leaves, whatever it plays. box: of the corners that hang on each joint.
inline double reach(const std::vector<Box>& box, const float* frames, int n, const double* middle) {
    double most = 0;
    const int joints = (int)box.size();
    for (int j = 0; j < joints; j++) {
        if (!box[(size_t)j].any()) continue;
        for (int f = 0; f < n; f++)
            for (int c = 0; c < 8; c++) {
                const Box& b = box[(size_t)j];
                const double p[3] = { c & 1 ? b.hi[0] : b.lo[0], c & 2 ? b.hi[1] : b.lo[1], c & 4 ? b.hi[2] : b.lo[2] };
                double q[3];
                put(frames + 12 * ((size_t)f * (size_t)joints + (size_t)j), p, q);
                most = std::max(most, (q[0] - middle[0]) * (q[0] - middle[0]) + (q[1] - middle[1]) * (q[1] - middle[1]) + (q[2] - middle[2]) * (q[2] - middle[2]));
            }
    }
    return std::sqrt(most);
}

}  // namespace skin
}  // namespace armod
