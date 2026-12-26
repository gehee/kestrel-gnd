#pragma once
// A made-up field to look at: pictures of it through the lens, from wherever a made-up flight is.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "ar/lens.hpp"
#include "ar/marker.hpp"
#include "ar/pose.hpp"

namespace ar_field {

using namespace ar;

inline uint32_t hash(int x, int y, int s) {
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + (uint32_t)s * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

// A field: grass and patches on flat ground, painted boards round it, sky, and a marker.
struct World {
    static constexpr int N = 1024;
    std::vector<uint8_t> tex = std::vector<uint8_t>((size_t)N * N);
    bool has_marker = false;
    Marker m;
    World() {
        auto noise = [](double x, double y, int per, int s) {
            const int ix = (int)std::floor(x), iy = (int)std::floor(y);
            double fx = x - ix, fy = y - iy;
            fx = fx * fx * (3 - 2 * fx);
            fy = fy * fy * (3 - 2 * fy);
            auto g = [&](int a, int b) { return (hash((ix + a) % per, (iy + b) % per, s) & 1023) / 1023.0; };
            return (g(0, 0) * (1 - fx) + g(1, 0) * fx) * (1 - fy) + (g(0, 1) * (1 - fx) + g(1, 1) * fx) * fy;
        };
        for (int y = 0; y < N; y++)
            for (int x = 0; x < N; x++)
                tex[(size_t)y * N + x] = (uint8_t)(50 + 70 * noise(x / 8.0, y / 8.0, N / 8, 1) + 60 * noise(x / 32.0, y / 32.0, N / 32, 2) +
                                                   40 * noise(x / 128.0, y / 128.0, N / 128, 3));
    }
    double at(double x, double y) const {   // tex, between its pixels
        const int ix = (int)std::floor(x), iy = (int)std::floor(y);
        const double fx = x - ix, fy = y - iy;
        auto g = [&](int a, int b) { return (double)tex[(size_t)((iy + b) & (N - 1)) * N + ((ix + a) & (N - 1))]; };
        return (g(0, 0) * (1 - fx) + g(1, 0) * fx) * (1 - fy) + (g(0, 1) * (1 - fx) + g(1, 1) * fx) * fy;
    }
    double shade(const Vec3& o, const Vec3& d) const {
        double best = 1e9, v = 200 + 30 * d.z;
        if (d.z > 1e-4) {
            const double t = -o.z / d.z, far = std::min(1.0, 15.0 / t);
            best = t;
            const double x = o.x + d.x * t, y = o.y + d.y * t;
            v = 130 + far * (at(x * 25, y * 25) - 130) + 0.5 * (at(x * 1.5 + 300, y * 1.5) - 130);
        }
        for (int i = 0; i < 16; i++) {   // boards 9 m wide, 8 m high, 60 m out
            const double a = i * kPi / 8, nx = std::cos(a), ny = std::sin(a), dn = d.x * nx + d.y * ny;
            if (dn < 0.3) continue;
            const double t = (60 - o.x * nx - o.y * ny) / dn;
            if (t <= 0 || t >= best) continue;
            const double u = -(o.x + d.x * t) * ny + (o.y + d.y * t) * nx, h = -(o.z + d.z * t);
            if (std::fabs(u) > 4.5 || h < 0 || h > 8) continue;
            best = t;
            v = at(u * 10 + 97 * i, h * 10);
        }
        if (has_marker) {
            const Vec3 n = rotate(m.q, { 0, 0, 1 }), l = rotate(motion::qconj(m.q), o - m.c), ld = rotate(motion::qconj(m.q), d);
            const double dn = dot(n, d);
            if (dn > 1e-3) {
                const double t = -l.z / ld.z, x = (l.x + ld.x * t) / m.size * 8 + 4, y = (l.y + ld.y * t) / m.size * 8 + 4;
                if (t > 0.1 && t < best && x > -1 && y > -1 && x < 9 && y < 9) {
                    const int cx = (int)std::floor(x), cy = (int)std::floor(y);
                    const bool in = cx >= 0 && cy >= 0 && cx < 8 && cy < 8, cell = cx >= 1 && cy >= 1 && cx < 7 && cy < 7;
                    v = !in || (cell && (tag_code(m.id) >> (35 - ((cy - 1) * 6 + cx - 1)) & 1)) ? 225 : 25;
                }
            }
        }
        return v;
    }
    void picture(const Lens& L, const Pose& p, int seed, std::vector<uint8_t>* g) const {
        g->resize((size_t)L.w * L.h);
        for (int y = 0; y < L.h; y++)
            for (int x = 0; x < L.w; x++) {
                const double v = shade(p.p, rotate(p.q, L.ray(x, y))) + ((int)(hash(x, y, seed) & 7) - 3.5);
                (*g)[(size_t)y * L.w + x] = (uint8_t)std::min(255.0, std::max(0.0, v));
            }
    }
};

}  // namespace ar_field
