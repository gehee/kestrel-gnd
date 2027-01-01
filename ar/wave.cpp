#include "ar/wave.hpp"

#include <algorithm>
#include <cmath>

#include "ar/scene.hpp"
#include "ar/solid.hpp"

namespace ar {

using namespace solid;

void Wave::put(double t, const Vec3& c, double r, double low_z, double high_z) {
    c_ = { c.x, c.y, (low_z + high_z) / 2 };
    r_ = std::max(r, 1.0);
    low_z_ = low_z;
    high_z_ = high_z;
    put_t_ = t_ = t;
    since_ = close_since_ = -1;
    near_ = false;
    state_ = at_once_ ? kDone : kWaiting;
}

// Its middle, and eight places near its rim, high and low.
double Wave::in_view(const Pose& p, const Lens& lens) const {
    const Quat q = motion::qconj(p.q);
    int in = 0, all = 0;
    for (int i = -1; i < 16; i++) {
        Vec3 at = c_;
        if (i >= 0) {
            at = at + along(i / 2 * kPi / 4) * (0.8 * r_);
            at.z = i & 1 ? low_z_ : low_z_ + (high_z_ - low_z_) * 0.6;
        }
        double u, v;
        const int weight = i < 0 ? 4 : 1;
        all += weight;
        if (lens.project(rotate(q, at - p.p), &u, &v) && lens.inside(u, v)) in += weight;
    }
    return (double)in / all;
}

void Wave::start(double t, const Pose& p, bool inside) {
    // From the left to the right of who looks at it, and away.
    Vec3 on = inside ? p.forward() : c_ - p.p;
    on.z = 0;
    if (norm(on) < 0.2) on = std::hypot(p.v.x, p.v.y) > 1 ? Vec3{ p.v.x, p.v.y, 0 } : Vec3{ 1, 0, 0 };
    on = unit(on);
    n_ = unit(Vec3{ -on.y, on.x, 0 } * 0.8 + on * 0.6);
    soft_ = std::clamp(r_ * 0.22, 4.0, 13.0);
    speed_ = (2 * r_ + (low_z_ - high_z_) + soft_) / kLastsS;
    t0_ = t;
    state_ = kRunning;
}

void Wave::step(double t, const Pose& p, const Lens& lens) {
    t_ = t;
    quad_ = p.p;
    if (state_ == kRunning && (t - t0_) > kLastsS + kFillS + soft_ / speed_) state_ = kDone;
    if (state_ != kWaiting) return;
    const double off = std::hypot(p.p.x - c_.x, p.p.y - c_.y) - r_;
    const bool close = off < kCloseM;
    close_since_ = !close ? -1 : close_since_ < 0 ? t : close_since_;
    near_ = off < near_m() * (near_ ? kAway : 1);
    const double in = near_ ? in_view(p, lens) : 0;
    if (in < kOutOfView) since_ = -1;
    else if (in >= kInView && since_ < 0) since_ = t;
    if (since_ >= 0 && t - since_ >= kHoldS) start(t, p, close);
    else if ((close && t - close_since_ >= kCloseHoldS) || t - put_t_ >= kMostWaitS) start(t, p, close);
}

Front Wave::front(double t) const {
    Front f;
    f.o = c_ - n_ * r_;
    f.n = n_;
    f.foot = low_z_;
    f.at = (t - t0_) * speed_;
    f.soft = soft_;
    f.slow = kFillS * speed_;
    f.rise = std::min(soft_ * 0.35, 3.5);
    f.by = kByQuadM;
    f.free = kFreeM;
    f.quad = quad_;
    return f;
}

bool Wave::there_at(const Vec3& w, const Vec3& quad) const {
    if (state_ != kRunning) return state_ != kWaiting;
    Front f = front(t_);
    f.quad = quad;
    return f.seen(w) >= 1;
}

Pen Wave::pen(const Pen& p, double t, const SceneState& st) const {
    Pen o = p;
    if (state_ != kRunning) return o;
    Front f = front(t);
    f.quad = p.eye();
    f.light = st.pal.next;
    o.set_front(f);
    return o;
}

void Wave::marker(const Pen& p, double t, const SceneState& st) const {
    if (state_ != kWaiting) return;
    double u, v, d;
    const bool drawn = p.point(c_, &u, &v, &d);
    if (!drawn || !p.lens().inside(u, v, 40)) {
        p.arrow(p.to_camera(c_), st.pal.next, st.pal.ground, 70, 40);
        return;
    }
    // A small open diamond that beats slowly.
    const float s = (17 + 2 * (float)std::sin(t * 3)) * p.scale(), x = (float)u, y = (float)v;
    for (int pass = 0; pass < 2; pass++) {
        const float w = (pass ? 3.0f : 6.0f) * p.scale(), a = pass ? 0.95f : 0.55f;
        const Rgb& c = pass ? st.pal.next : st.pal.ground;
        p.stroke(x, y - s, x + s, y, w, c, a);
        p.stroke(x + s, y, x, y + s, w, c, a);
        p.stroke(x, y + s, x - s, y, w, c, a);
        p.stroke(x - s, y, x, y - s, w, c, a);
    }
}

namespace solid {

namespace {
struct Spot {
    Vec3 w;                      // where it stands when all of it is there
    Dot at;                      // and where and how it is drawn now
    float lit = 0;
    double passed = 0;
};
struct Waved {
    const Pen& pen;
    const Paint paint;
    const Front& f;
    Spot spot(const Vec3& w, float k) const {
        Spot s;
        s.w = w;
        s.at = paint.dot_at(f.place(w), k);
        s.at.a *= (float)f.seen(w);
        s.lit = (float)f.glow(w);
        s.passed = f.passed(w);
        return s;
    }
    Spot half(const Spot& a, const Spot& b) const { return spot((a.w + b.w) * 0.5, (a.at.k + b.at.k) * 0.5f); }
    // By the edge alone, as the two triangles that share it must do the same.
    bool split(const Spot& a, const Spot& b) const {
        const double lo = std::min(a.passed, b.passed), hi = std::max(a.passed, b.passed);
        const Vec3 d = b.w - a.w;
        if (hi > 0 && lo < 1.6 * f.soft && dot(d, d) > 0.16 * f.soft * f.soft) {
            const float px = a.at.x - b.at.x, py = a.at.y - b.at.y, few = 45 * pen.scale();   // (so small in the picture that nothing is seen of it)
            if (!a.at.ok || !b.at.ok || px * px + py * py > few * few) return true;
        }
        return paint.bends(a.at, b.at);
    }
    void put(const Spot& s) const {
        const Rgb c = mix({ std::min(1.0f, paint.c.r * s.at.k), std::min(1.0f, paint.c.g * s.at.k), std::min(1.0f, paint.c.b * s.at.k) }, f.light, 0.75f * s.lit);
        pen.vtx(s.at.x, s.at.y, c, s.at.a, Pen::kOver, pen.depth(s.at.d));
    }
    void tri(const Spot& a, const Spot& b, const Spot& c, int deep) const {
        if (a.at.a <= 0 && b.at.a <= 0 && c.at.a <= 0 && std::max({ a.passed, b.passed, c.passed }) <= 0) return;
        const float w = (float)pen.lens().w, h = (float)pen.lens().h;
        const Dot &p = a.at, &q = b.at, &r = c.at;
        if (p.ok && q.ok && r.ok &&
            ((p.x < 0 && q.x < 0 && r.x < 0) || (p.x > w && q.x > w && r.x > w) || (p.y < 0 && q.y < 0 && r.y < 0) || (p.y > h && q.y > h && r.y > h))) return;
        const bool ab = deep > 0 && split(a, b), bc = deep > 0 && split(b, c), ca = deep > 0 && split(c, a);
        if (!ab && !bc && !ca) {
            if (!p.ok || !q.ok || !r.ok) return;
            put(a); put(b); put(c);
        } else if (ab && bc && ca) {
            const Spot x = half(a, b), y = half(b, c), z = half(c, a);
            tri(a, x, z, deep - 1); tri(x, b, y, deep - 1); tri(z, y, c, deep - 1); tri(x, y, z, deep - 1);
        } else if (ab) {
            const Spot x = half(a, b);
            tri(c, a, x, deep - 1); tri(c, x, b, deep - 1);
        } else if (bc) {
            const Spot x = half(b, c);
            tri(a, b, x, deep - 1); tri(a, x, c, deep - 1);
        } else {
            const Spot x = half(c, a);
            tri(b, c, x, deep - 1); tri(b, x, a, deep - 1);
        }
    }
    // Its sides, alight where the front is.
    void side(const Vec3& a, const Vec3& b, float a0) const {
        const double l = norm(b - a), px = l * pen.lens().f / std::max(1.0, norm(a - pen.eye()));
        const int n = std::clamp((int)std::ceil(std::min(l / (0.4 * f.soft), px / (40 * pen.scale()))), 1, 8);
        float x0 = 0, y0 = 0, l0 = 0, z0 = 0;
        for (int i = 0; i <= n; i++) {
            const Vec3 w = lerp(a, b, (double)i / n);
            const float lit = (float)f.glow(w) * a0;
            float x, y;
            double d;
            const bool ok = pen.corner(f.place(w), &x, &y, &d);
            const float z = pen.depth(d * 0.995);
            if (i && ok && l0 >= 0 && lit + l0 > 0.1f) {
                const float dx = x - x0, dy = y - y0, m = std::sqrt(dx * dx + dy * dy);
                if (m > 0.5f) {
                    const float t = 0.9f * pen.scale() / m, nx = -dy * t, ny = dx * t;
                    pen.vtx(x0 + nx, y0 + ny, f.light, l0, Pen::kAdd, z0); pen.vtx(x + nx, y + ny, f.light, lit, Pen::kAdd, z); pen.vtx(x - nx, y - ny, f.light, lit, Pen::kAdd, z);
                    pen.vtx(x0 + nx, y0 + ny, f.light, l0, Pen::kAdd, z0); pen.vtx(x - nx, y - ny, f.light, lit, Pen::kAdd, z); pen.vtx(x0 - nx, y0 - ny, f.light, l0, Pen::kAdd, z0);
                }
            }
            x0 = x;
            y0 = y;
            z0 = z;
            l0 = ok ? lit : -1;
        }
    }
};
}  // namespace

bool wave_shape(const Pen& pen, const Rgb& c, float a, const Vec3* v, int n, const float* k) {
    const Front& f = *pen.front();
    double lo = 1e18, hi = -1e18, far2 = 0, all = 0;
    for (int i = 0; i < n; i++) {
        const double x = f.passed(v[i]);
        lo = std::min(lo, x);
        hi = std::max(hi, x);
        const Vec3 d = v[i] - v[0];
        far2 = std::max(far2, dot(d, d));
    }
    if (hi <= 0) return true;                                 // not there yet
    const double far = std::sqrt(far2), off = norm(v[0] - f.quad) - far;
    all = f.whole(off);
    if (lo >= std::max(1.6 * f.soft, all)) return false;
    if (pen.misses(v[0], far + f.rise)) return true;
    const Waved w{ pen, Paint{ pen, c, a }, f };
    const Spot first = w.spot(v[0], k ? k[0] : 1);
    Spot last = w.spot(v[1], k ? k[1] : 1);
    for (int i = 2; i < n; i++) {
        const Spot next = w.spot(v[i], k ? k[i] : 1);
        w.tri(first, last, next, 6);
        last = next;
    }
    // (not of what is only a speck from here, nor of what is only a shadow)
    const double wide = far * pen.lens().f / (pen.scale() * std::max(1.0, off + far));
    if (a > 0.5f && lo < 1.6 * f.soft && wide > 14)
        for (int i = 0; i < n; i++) {
            // (of a small one half of them is enough: what is beside it has the others)
            if (wide < 90 && (n == 4 ? i != 1 && i != 2 : n == 3 && i != 1)) continue;
            w.side(v[i], v[(i + 1) % n], 0.9f);
        }
    return true;
}

}  // namespace solid

}  // namespace ar
