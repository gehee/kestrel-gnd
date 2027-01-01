#pragma once
// Solid things drawn in the AR: flat pieces that cover the picture, halved where the lens bends
// them so that two of them meet without a crack, and the little geometry that goes with them.
// For Floating Island and the low-poly look (ar/lowpoly).
#include <algorithm>
#include <cmath>

#include "ar/draw.hpp"

namespace ar {
namespace solid {

const Vec3 kUp{ 0, 0, -1 };
inline Vec3 along(double heading) { return { std::cos(heading), std::sin(heading), 0 }; }
inline Vec3 cross(const Vec3& a, const Vec3& b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
inline Vec3 unit(const Vec3& a) { const double l = norm(a); return l > 1e-12 ? a * (1 / l) : Vec3{ 0, 0, 1 }; }

inline double near_segment(const Vec3& a, const Vec3& b, const Vec3& p) {
    const Vec3 d = b - a;
    const double l = dot(d, d);
    return norm(a + d * (l > 1e-9 ? std::clamp(dot(p - a, d) / l, 0.0, 1.0) : 0.0) - p);
}

// What of a flat shape is on the side of a plane its normal points to (keep > 0), or the other.
constexpr int kMostSides = 40;
struct Shape {
    int n = 0;
    union { Vec3 v[kMostSides]; };   // (not cleared: only the first n are anything)
    Shape() {}
    Shape(const Shape& o) : n(o.n) { std::copy(o.v, o.v + o.n, v); }   // (only the corners it has)
    Shape& operator=(const Shape& o) { n = o.n; std::copy(o.v, o.v + o.n, v); return *this; }
};
inline void clip(const Shape& in, const Vec3& at, const Vec3& normal, double keep, Shape* out) {
    out->n = 0;
    for (int i = 0; i < in.n; i++) {
        const Vec3 &a = in.v[i], &b = in.v[(i + 1) % in.n];
        const double da = dot(a - at, normal) * keep, db = dot(b - at, normal) * keep;
        if (da >= 0 && out->n < kMostSides) out->v[out->n++] = a;
        if ((da >= 0) != (db >= 0) && out->n < kMostSides) out->v[out->n++] = a + (b - a) * (da / (da - db));
    }
    if (out->n < 3) out->n = 0;
}

inline float shown(double d) { return (float)(0.3 + 0.7 * std::clamp((d - 0.6) / 3.0, 0.0, 1.0)); }   // very near, more of the picture is seen through it

bool wave_shape(const Pen& pen, const Rgb& c, float a, const Vec3* v, int n, const float* k);   // (ar/wave)

struct Dot { Vec3 w; double d = 0; float x = 0, y = 0, a = 0, k = 1; bool ok = false; };   // k: how light there
struct Paint {
    const Pen& pen;
    Rgb c;
    float a;
    Dot dot_at(const Vec3& w, float k = 1) const {
        Dot o;
        o.w = w;
        o.k = k;
        o.ok = pen.corner(w, &o.x, &o.y, &o.d);
        o.a = a * shown(o.d);
        return o;
    }
    // An edge is halved while the lens bends it, whichever of its two triangles asks: they meet without a crack.
    bool bends(const Dot& p, const Dot& q) const {
        const Vec3 d = q.w - p.w;
        const double l2 = dot(d, d);
        if (l2 <= 0.4 * 0.4) return false;
        // (no part of it is nearer than the nearer end less half of it: most edges are done here, without a root)
        const double least = std::min(p.d, q.d), far = 0.34 * least;
        if (far > 0 && l2 * (1.17 * 1.17) < far * far) return false;
        const double l = std::sqrt(l2);
        return l > 0.34 * near_segment(p.w, q.w, pen.eye());
    }
    void tri(const Dot& p, const Dot& q, const Dot& r, int deep) const {
        const float w = (float)pen.lens().w, h = (float)pen.lens().h;
        if (p.ok && q.ok && r.ok &&
            ((p.x < 0 && q.x < 0 && r.x < 0) || (p.x > w && q.x > w && r.x > w) || (p.y < 0 && q.y < 0 && r.y < 0) || (p.y > h && q.y > h && r.y > h))) return;
        const bool pq = deep > 0 && bends(p, q), qr = deep > 0 && bends(q, r), rp = deep > 0 && bends(r, p);
        if (!pq && !qr && !rp) {
            if (!p.ok || !q.ok || !r.ok) return;
            float* o = pen.mesh()->grow(3);
            for (const Dot* at : { &p, &q, &r }) {
                o[0] = at->x;
                o[1] = at->y;
                o[2] = std::min(1.0f, c.r * at->k) * at->a;
                o[3] = std::min(1.0f, c.g * at->k) * at->a;
                o[4] = std::min(1.0f, c.b * at->k) * at->a;
                o[5] = at->a;
                o += 6;
            }
            if (pen.mesh()->deep) for (const Dot* at : { &p, &q, &r }) pen.mesh()->z.push_back(pen.depth(at->d));
            return;
        }
        if (!p.ok && !q.ok && !r.ok) {   // all of it behind the camera
            const Vec3 m = (p.w + q.w + r.w) * (1 / 3.0);
            const double b = std::max(norm(p.w - m), std::max(norm(q.w - m), norm(r.w - m)));
            const Vec3 cam = pen.to_camera(m);
            if (cam.z < 0 && norm(cam) > b * 1.5) return;
        }
        if (pq && qr && rp) {
            const Dot a = dot_at((p.w + q.w) * 0.5, (p.k + q.k) * 0.5f), b = dot_at((q.w + r.w) * 0.5, (q.k + r.k) * 0.5f), e = dot_at((r.w + p.w) * 0.5, (r.k + p.k) * 0.5f);
            tri(p, a, e, deep - 1); tri(a, q, b, deep - 1); tri(e, b, r, deep - 1); tri(a, b, e, deep - 1);
        } else if (pq) {
            const Dot a = dot_at((p.w + q.w) * 0.5, (p.k + q.k) * 0.5f);
            tri(r, p, a, deep - 1); tri(r, a, q, deep - 1);
        } else if (qr) {
            const Dot a = dot_at((q.w + r.w) * 0.5, (q.k + r.k) * 0.5f);
            tri(p, q, a, deep - 1); tri(p, a, r, deep - 1);
        } else {
            const Dot a = dot_at((r.w + p.w) * 0.5, (r.k + p.k) * 0.5f);
            tri(q, r, a, deep - 1); tri(q, a, p, deep - 1);
        }
    }
    // Of corners v (k: how light at each); far: all of it is within this of the first, where that is known.
    void shape(const Vec3* v, int n, const float* k = nullptr, double far = -1) const {
        if (n < 3) return;
        if (pen.front() && wave_shape(pen, c, a, v, n, k)) return;
        if (far < 0) {
            double far2 = 0;
            for (int i = 1; i < n; i++) {
                const Vec3 d = v[i] - v[0];
                far2 = std::max(far2, dot(d, d));
            }
            far = std::sqrt(far2);
        }
        if (pen.misses(v[0], far)) return;
        if (n <= kMostSides && !pen.mesh()->deep && flat(norm(v[0] - pen.eye()), far)) {
            Spots<kMostSides> at;
            if (spots(v, k, n, &at)) { fan(at, n); return; }
        }
        const Dot first = dot_at(v[0], k ? k[0] : 1);
        Dot last = dot_at(v[1], k ? k[1] : 1);
        for (int i = 2; i < n; i++) {
            const Dot next = dot_at(v[i], k ? k[i] : 1);
            tri(first, last, next, 7);
            last = next;
        }
    }
    // All within far of a point d away: so far off that the lens bends none of its edges (see bends).
    static bool flat(double d, double far) { return 2 * far * 1.17 < 0.34 * (d - far); }

    // Corners four at a time: where, how much of the picture they cover, how light, and which sides of
    // the picture they are off it on, a bit for each (16: it cannot be drawn).
    template <int N> struct Spots {
        static constexpr int kFours = (N + 3) / 4;
        union Four { F4 v; float f[4]; Four() {} };   // (nothing cleared: there are thousands of these)
        union Bits { I4 v; int32_t i[4]; Bits() {} };
        Four x[kFours], y[kFours], a[kFours], k[kFours];
        Bits off[kFours];
    };
    template <int N> bool spots(const Vec3* v, const float* k, int n, Spots<N>* o) const {
        if (pen.lens().kind != Lens::kFisheye) return false;
        const float w = (float)pen.lens().w, h = (float)pen.lens().h;
        for (int i = 0; i < n; i += 4) {
            const int m = std::min(4, n - i), z = i / 4;
            const Vec3 *p = v + i, *q[4] = { p, p + std::min(1, m - 1), p + std::min(2, m - 1), p + m - 1 };
            F4 d;
            const I4 ok = pen.corners(q, &o->x[z].v, &o->y[z].v, &d);
            const F4 x = o->x[z].v, y = o->y[z].v;
            o->a[z].v = a * (0.3f + 0.7f * min4(all4(1), max4(all4(0), (d - 0.6f) * (1 / 3.0f))));   // (shown())
            o->off[z].v = ((x < 0) & 1) | ((x > w) & 2) | ((y < 0) & 4) | ((y > h) & 8) | (~ok & 16);
            for (int j = 0; j < 4; j++) o->k[z].f[j] = k ? k[i + std::min(j, m - 1)] : 1;
        }
        return true;
    }
    template <int N> void put(const Spots<N>& s, int i, float* o) const {
        const int z = i >> 2, j = i & 3;
        const float al = s.a[z].f[j], k = s.k[z].f[j];
        o[0] = s.x[z].f[j];
        o[1] = s.y[z].f[j];
        o[2] = std::min(1.0f, c.r * k) * al;
        o[3] = std::min(1.0f, c.g * k) * al;
        o[4] = std::min(1.0f, c.b * k) * al;
        o[5] = al;
    }
    // A shape none of whose edges bends: its triangles, the corners' colours made once.
    void fan(const Spots<kMostSides>& at, int n) const {
        float f[kMostSides][6];
        int every = 31, any = 0;
        for (int i = 0; i < n; i++) {
            const int o = at.off[i >> 2].i[i & 3];
            every &= o;
            any |= o;
        }
        if (every) return;
        for (int i = 0; i < n; i++) put(at, i, f[i]);
        float* q = pen.mesh()->grow(3 * (n - 2));
        int made = 0;
        for (int i = 2; i < n; i++) {
            if (any) {
                const int p = at.off[0].i[0], r = at.off[(i - 1) >> 2].i[(i - 1) & 3], t = at.off[i >> 2].i[i & 3];
                if ((p & r & t) || ((p | r | t) & 16)) continue;
            }
            std::copy(f[0], f[0] + 6, q);
            std::copy(f[i - 1], f[i - 1] + 6, q + 6);     // (each row by itself: one row's pointer does not reach the next row)
            std::copy(f[i], f[i] + 6, q + 12);
            q += 18;
            made++;
        }
        if (made < n - 2) pen.mesh()->v.resize(pen.mesh()->v.size() - 18 * (size_t)(n - 2 - made));
    }
    // One triangle of a prop's, as fan().
    template <int N> void three(const Spots<N>& at, int p, int r, int t) const {
        const int a0 = at.off[p >> 2].i[p & 3], a1 = at.off[r >> 2].i[r & 3], a2 = at.off[t >> 2].i[t & 3];
        if ((a0 & a1 & a2) || ((a0 | a1 | a2) & 16)) return;
        float* q = pen.mesh()->grow(3);
        put(at, p, q);
        put(at, r, q + 6);
        put(at, t, q + 12);
    }
};


}  // namespace solid
}  // namespace ar
