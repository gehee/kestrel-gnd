#include "ar/draw.hpp"

#include <algorithm>
#include <cmath>

#include "ar/pose.hpp"

namespace ar {

Pen::Pen(const Lens& lens, const Pose& pose, float add_alpha, Mesh2D* out)
    : lens_(lens), eye_(pose.p), add_(std::min(1.0f, std::max(0.0f, add_alpha))),
      f_((float)lens.f), cx_((float)lens.cx), cy_((float)lens.cy), k1_((float)lens.k1), k2_((float)lens.k2), most_((float)(lens.max_deg * kDeg)), out_(out) {
    motion::qmat(motion::qconj(pose.q), m_);
    for (int i = 0; i < 9; i++) mf_[i] = (float)m_[i];
    if (lens.kind == Lens::kFisheye && lens.k1 == 0 && lens.k2 == 0 && lens.f > 0) {
        const double y = std::max(lens.cy, lens.h - lens.cy) / lens.f, x = std::max(lens.cx, lens.w - lens.cx) / lens.f;
        edge_y_ = y;
        corner_ = std::cos(std::min(kPi, std::sqrt(x * x + y * y)));
    }
}

bool Pen::point(const Vec3& w, double* u, double* v, double* d) const {
    const Vec3 c = to_camera(w);
    const double l = norm(c);
    if (d) *d = l;
    return l >= kNearM && lens_.project(c, u, v);
}

void Pen::strip(const P2* p, int n, bool closed, const Rgb& c, float a, Mode mode) const {
    if (n < 2) return;
    // Across the line at point i, by its neighbours: half its width.
    auto across = [&](int i, float* nx, float* ny) {
        const P2& a0 = closed ? p[i ? i - 1 : n - 1] : p[std::max(i - 1, 0)];
        const P2& a1 = closed ? p[i + 1 < n ? i + 1 : 0] : p[std::min(i + 1, n - 1)];
        float dx = a1.x - a0.x, dy = a1.y - a0.y;
        const float l = std::sqrt(dx * dx + dy * dy);
        if (l < 1e-6f) { dx = 1; dy = 0; } else { dx /= l; dy /= l; }
        *nx = -dy * p[i].w;
        *ny = dx * p[i].w;
    };
    const int segs = closed ? n : n - 1;
    const size_t was = out_->v.size();
    float* o = out_->grow(12 * segs);
    const float cover = mode == kAdd ? add_ : 1, W = (float)lens_.w, H = (float)lens_.h;
    const bool deep = out_->deep;
    auto edge = [&](float x, float y, const P2& q) { o[0] = x; o[1] = y; o[2] = o[3] = o[4] = o[5] = 0; o += 6; if (deep) out_->z.push_back(q.z); };
    auto middle = [&](const P2& q, const float* k) { if (deep) out_->z.push_back(q.z); o[0] = q.x; o[1] = q.y; o[2] = k[0]; o[3] = k[1]; o[4] = k[2]; o[5] = k[3]; o += 6; };
    float nxi, nyi, nxj, nyj, ki[4], kj[4];
    auto colour = [&](const P2& q, float* k) { const float l = a * q.k; k[0] = c.r * l; k[1] = c.g * l; k[2] = c.b * l; k[3] = l * cover; };
    across(0, &nxi, &nyi);
    colour(p[0], ki);
    for (int s = 0; s < segs; s++, nxi = nxj, nyi = nyj, std::copy(kj, kj + 4, ki)) {
        const int j = s + 1 < n ? s + 1 : 0;
        across(j, &nxj, &nyj);
        const P2 &A = p[s], &B = p[j];
        colour(B, kj);
        // (all of this piece past one edge of the picture)
        if ((A.x < -A.w && B.x < -B.w) || (A.x > W + A.w && B.x > W + B.w) || (A.y < -A.w && B.y < -B.w) || (A.y > H + A.w && B.y > H + B.w)) continue;
        // one half: edge (nothing) to the middle (a)
        edge(A.x + nxi, A.y + nyi, A); middle(A, ki); edge(B.x + nxj, B.y + nyj, B);
        middle(A, ki); middle(B, kj); edge(B.x + nxj, B.y + nyj, B);
        // the other
        middle(A, ki); edge(A.x - nxi, A.y - nyi, A); middle(B, kj);
        edge(A.x - nxi, A.y - nyi, A); edge(B.x - nxj, B.y - nyj, B); middle(B, kj);
    }
    out_->v.resize(was + (size_t)(o - (out_->v.data() + was)));
}

void Pen::line(const Vec3* pts, int n, bool closed, double width_m, float min_px, float max_px, const Rgb& c, float a,
               Mode mode, const float* k) const {
    std::vector<P2>& run = out_->run;
    run.clear();
    bool whole = true;
    // Past one edge with all its points: nothing of it is in the picture.
    int left = 0, right = 0, above = 0, below = 0;
    auto flush = [&](bool loop) {
        const int m = (int)run.size();
        if (left < m && right < m && above < m && below < m) strip(run.data(), m, loop, c, a, mode);
        run.clear();
        left = right = above = below = 0;
    };
    for (int i = 0; i < n; i++) {
        float u, v;
        double d;
        float lit = 1;
        Vec3 at = pts[i];
        if (waved_) {                      // (ar/wave: none of it before the front, brighter at it)
            lit = (float)std::min(1.6, front_.seen(at) + front_.glow(at));
            at = front_.place(at);
        }
        if (lit <= 0.01f || !corner(at, &u, &v, &d)) {
            whole = false;
            flush(false);
            continue;
        }
        const float w = (float)std::min<double>(max_px, std::max<double>(min_px, lens_.f * width_m / d));
        left += u < -w;
        right += u > lens_.w + w;
        above += v < -w;
        below += v > lens_.h + w;
        run.push_back({ u, v, w, waved_ ? std::min(1 / std::max(a, 0.01f), lit * (k ? k[i] : 1.0f)) : k ? k[i] : 1.0f, depth(d) });
    }
    flush(closed && whole);
}

int Pen::pieces(const Hoop& h, double s, int most) const {
    // As large as it can be here: 1.4 is more than the lens makes of anything away from its middle.
    const double r = 1.4 * lens_.f * h.r * s / std::max(kNearM, norm(h.c - eye_) - h.r);
    if (r <= 4 * kRoundPx) return std::min(8, most);
    return std::clamp((int)std::ceil(kPi / std::acos(1 - kRoundPx / r)), std::min(8, most), most);
}

void Pen::loop(const Hoop& h, double s, int steps, Loop* o) const {
    const int n = o->n = std::min(steps, Loop::kMost);
    const double c1 = std::cos(2 * kPi / n), s1 = std::sin(2 * kPi / n);
    double x = s, y = 0;
    Vec3 w[4];
    const Vec3* const at[4] = { &w[0], &w[1], &w[2], &w[3] };
    const bool four = lens_.kind == Lens::kFisheye;
    for (int i = 0; i < n; i += 4) {
        for (Vec3& p : w) {   // (round by turning the last one on; past the end, over the first ones again)
            p = h.at(x, y);
            const double t = x * c1 - y * s1;
            y = x * s1 + y * c1;
            x = t;
        }
        F4 u, v, d;
        I4 ok{};
        if (four) ok = corners(at, &u, &v, &d);
        for (int k = 0; k < 4 && i + k < n; k++) {
            if (four) { o->u[i + k] = u[k]; o->v[i + k] = v[k]; o->d[i + k] = d[k]; o->ok[i + k] = ok[k] != 0; continue; }
            double far = 0;
            o->ok[i + k] = corner(w[k], &o->u[i + k], &o->v[i + k], &far);
            o->d[i + k] = (float)far;
        }
    }
}

void Pen::ring(const Loop& l, double width_m, float min_px, float max_px, const Rgb& c, float a, Mode mode) const {
    P2 run[Loop::kMost];
    const float k = (float)(lens_.f * width_m), W = (float)lens_.w, H = (float)lens_.h;
    int m = 0, left = 0, right = 0, above = 0, below = 0;
    auto flush = [&](bool closed) {
        if (left < m && right < m && above < m && below < m) strip(run, m, closed, c, a, mode);
        m = left = right = above = below = 0;
    };
    for (int i = 0; i < l.n; i++) {
        if (!l.ok[i]) { flush(false); continue; }
        const float w = std::min(max_px, std::max(min_px, k / l.d[i]));
        left += l.u[i] < -w;
        right += l.u[i] > W + w;
        above += l.v[i] < -w;
        below += l.v[i] > H + w;
        run[m++] = { l.u[i], l.v[i], w, 1.0f, depth(l.d[i]) };
    }
    flush(m == l.n);
}

void Pen::ring(const Hoop& h, double s, int steps, double width_m, float min_px, float max_px, const Rgb& c, float a, Mode mode) const {
    if (!waved_) {
        Loop l;
        loop(h, s, pieces(h, s, std::min(steps, Loop::kMost)), &l);
        ring(l, width_m, min_px, max_px, c, a, mode);
        return;
    }
    Vec3 pts[Loop::kMost];
    steps = std::min(steps, Loop::kMost);
    for (int i = 0; i < steps; i++) {
        const double an = 2 * kPi * i / steps;
        pts[i] = h.at(s * std::cos(an), s * std::sin(an));
    }
    line(pts, steps, true, width_m, min_px, max_px, c, a, mode);
}

void Pen::rect(float x, float y, float w, float h, const Rgb& c, float a) const {
    vtx(x, y, c, a, kOver); vtx(x + w, y, c, a, kOver); vtx(x + w, y + h, c, a, kOver);
    vtx(x, y, c, a, kOver); vtx(x + w, y + h, c, a, kOver); vtx(x, y + h, c, a, kOver);
}

void Pen::disc(float x, float y, float r, const Rgb& c, float a, int sides) const {
    float px = x + r, py = y;
    for (int i = 1; i <= sides; i++) {
        const float an = (float)(2 * kPi * i / sides), qx = x + r * std::cos(an), qy = y + r * std::sin(an);
        vtx(x, y, c, a, kOver); vtx(px, py, c, a, kOver); vtx(qx, qy, c, a, kOver);
        px = qx;
        py = qy;
    }
}

void Pen::glow(float x, float y, float r, const Rgb& c, float a, float z) const {
    const int n = 14;
    float px = x + r, py = y;
    for (int i = 1; i <= n; i++) {
        const float an = (float)(2 * kPi * i / n), qx = x + r * std::cos(an), qy = y + r * std::sin(an);
        vtx(x, y, c, a, kAdd, z); vtx(px, py, c, 0, kAdd, z); vtx(qx, qy, c, 0, kAdd, z);
        px = qx;
        py = qy;
    }
}

void Pen::stroke(float x0, float y0, float x1, float y1, float w, const Rgb& c, float a) const {
    const float dx = x1 - x0, dy = y1 - y0, l = std::sqrt(dx * dx + dy * dy);
    if (l < 0.01f) return;
    const float nx = -dy / l * w * 0.5f, ny = dx / l * w * 0.5f;
    vtx(x0 + nx, y0 + ny, c, a, kOver); vtx(x1 + nx, y1 + ny, c, a, kOver); vtx(x1 - nx, y1 - ny, c, a, kOver);
    vtx(x0 + nx, y0 + ny, c, a, kOver); vtx(x1 - nx, y1 - ny, c, a, kOver); vtx(x0 - nx, y0 - ny, c, a, kOver);
}

void Pen::head(float tx, float ty, float fx, float fy, float s, const Rgb& c, const Rgb& ground, float a) const {
    const float bx = tx - fx * s, by = ty - fy * s;
    const float px = -fy * s * 0.6f, py = fx * s * 0.6f;
    const float o = std::min(6.0f, s * 0.2f), i = std::min(5.0f, s * 0.167f);   // a dark one under a bright one, a little smaller
    vtx(tx + fx * o, ty + fy * o, ground, 0.75f * a, kOver);
    vtx(bx + px * 1.25f - fx * i, by + py * 1.25f - fy * i, ground, 0.75f * a, kOver);
    vtx(bx - px * 1.25f - fx * i, by - py * 1.25f - fy * i, ground, 0.75f * a, kOver);
    vtx(tx, ty, c, a, kOver);
    vtx(bx + px, by + py, c, a, kOver);
    vtx(bx - px, by - py, c, a, kOver);
}

void Pen::arrow(const Vec3& cam, const Rgb& c, const Rgb& ground, double m, float s, float tip[2], float way[2]) const {
    double ax = cam.x, ay = cam.y;
    const double l = std::hypot(ax, ay);
    if (l < 1e-9) { ax = 0; ay = -1; } else { ax /= l; ay /= l; }
    const double hx = lens_.w / 2.0 - m, hy = lens_.h / 2.0 - m;
    const double k = std::min(std::fabs(ax) > 1e-9 ? hx / std::fabs(ax) : 1e9, std::fabs(ay) > 1e-9 ? hy / std::fabs(ay) : 1e9);
    const float tx = (float)(lens_.w / 2.0 + ax * k), ty = (float)(lens_.h / 2.0 + ay * k);
    head(tx, ty, (float)ax, (float)ay, s, c, ground);
    if (tip) { tip[0] = tx; tip[1] = ty; }
    if (way) { way[0] = (float)ax; way[1] = (float)ay; }
}

}  // namespace ar
