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
    // Across the line at point i, by its neighbours.
    auto across = [&](int i, float* nx, float* ny) {
        const P2& a0 = closed ? p[(i - 1 + n) % n] : p[std::max(i - 1, 0)];
        const P2& a1 = closed ? p[(i + 1) % n] : p[std::min(i + 1, n - 1)];
        float dx = a1.x - a0.x, dy = a1.y - a0.y;
        const float l = std::sqrt(dx * dx + dy * dy);
        if (l < 1e-6f) { dx = 1; dy = 0; } else { dx /= l; dy /= l; }
        *nx = -dy;
        *ny = dx;
    };
    const int segs = closed ? n : n - 1;
    float nxi, nyi, nxj, nyj;
    across(0, &nxi, &nyi);
    for (int s = 0; s < segs; s++, nxi = nxj, nyi = nyj) {
        const int j = (s + 1) % n;
        across(j, &nxj, &nyj);
        const P2 &A = p[s], &B = p[j];
        const float lix = A.x + nxi * A.w, liy = A.y + nyi * A.w, rix = A.x - nxi * A.w, riy = A.y - nyi * A.w;
        const float ljx = B.x + nxj * B.w, ljy = B.y + nyj * B.w, rjx = B.x - nxj * B.w, rjy = B.y - nyj * B.w;
        const float ai = a * A.k, aj = a * B.k;
        // one half: edge (nothing) to the middle (a)
        vtx(lix, liy, c, 0, mode); vtx(A.x, A.y, c, ai, mode); vtx(ljx, ljy, c, 0, mode);
        vtx(A.x, A.y, c, ai, mode); vtx(B.x, B.y, c, aj, mode); vtx(ljx, ljy, c, 0, mode);
        // the other
        vtx(A.x, A.y, c, ai, mode); vtx(rix, riy, c, 0, mode); vtx(B.x, B.y, c, aj, mode);
        vtx(rix, riy, c, 0, mode); vtx(rjx, rjy, c, 0, mode); vtx(B.x, B.y, c, aj, mode);
    }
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
        double u, v, d;
        if (!point(pts[i], &u, &v, &d)) {
            whole = false;
            flush(false);
            continue;
        }
        const float w = (float)std::min<double>(max_px, std::max<double>(min_px, lens_.f * width_m / d));
        left += u < -w;
        right += u > lens_.w + w;
        above += v < -w;
        below += v > lens_.h + w;
        run.push_back({ (float)u, (float)v, w, k ? k[i] : 1.0f });
    }
    flush(closed && whole);
}

void Pen::ring(const Hoop& h, double s, int steps, double width_m, float min_px, float max_px, const Rgb& c, float a, Mode mode) const {
    Vec3 pts[64];
    steps = std::min(steps, 64);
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

void Pen::glow(float x, float y, float r, const Rgb& c, float a) const {
    const int n = 14;
    float px = x + r, py = y;
    for (int i = 1; i <= n; i++) {
        const float an = (float)(2 * kPi * i / n), qx = x + r * std::cos(an), qy = y + r * std::sin(an);
        vtx(x, y, c, a, kAdd); vtx(px, py, c, 0, kAdd); vtx(qx, qy, c, 0, kAdd);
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
