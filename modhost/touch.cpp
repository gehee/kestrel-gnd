#include "modhost/touch.hpp"

#include <algorithm>
#include <cmath>

namespace modhost {

void Tris::add(const float* a, const float* b, const float* c) {
    for (const float* p : { a, b, c }) v_.insert(v_.end(), p, p + 3);
}

void Tris::build() {
    box_.clear();
    order_.resize(count());
    for (uint32_t i = 0; i < order_.size(); i++) order_[i] = i;
    if (order_.empty()) return;
    box_.reserve(order_.size());
    Box all;
    all.many = (uint32_t)order_.size();
    box_.push_back(all);
    for (uint32_t i = 0; i < box_.size(); i++) split(i);
    double r = 0;
    for (int k = 0; k < 3; k++) { middle[k] = (box_[0].lo[k] + box_[0].hi[k]) / 2; r += std::pow(box_[0].hi[k] - box_[0].lo[k], 2); }
    radius = 0.5 * std::sqrt(r);
    double all_n[3] = { 0, 0, 0 }, area = 0;
    for (double& c : centre) c = 0;
    for (size_t t = 0; t < count(); t++) {
        const float* p = &v_[9 * t];
        double u[3], w[3];
        for (int k = 0; k < 3; k++) { u[k] = p[3 + k] - p[k]; w[k] = p[6 + k] - p[k]; }
        const double n[3] = { u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0] };
        const double a = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        area += a;
        for (int k = 0; k < 3; k++) { all_n[k] += n[k]; centre[k] += a * (p[k] + p[3 + k] + p[6 + k]) / 3.0; }
    }
    const double l = std::sqrt(all_n[0] * all_n[0] + all_n[1] * all_n[1] + all_n[2] * all_n[2]);
    if (area > 0) for (double& c : centre) c /= area;
    flat_ = area > 0 && l > 0.7 * area;
    if (flat_) for (int k = 0; k < 3; k++) normal_[k] = all_n[k] / l;
}

void Tris::split(uint32_t at) {
    Box b = box_[at];
    for (int k = 0; k < 3; k++) { b.lo[k] = 1e30f; b.hi[k] = -1e30f; }
    for (uint32_t i = b.first; i < b.first + b.many; i++)
        for (int c = 0; c < 9; c++) {
            const float x = v_[9 * (size_t)order_[i] + (size_t)c];
            b.lo[c % 3] = std::min(b.lo[c % 3], x);
            b.hi[c % 3] = std::max(b.hi[c % 3], x);
        }
    if (b.many > 6) {
        int k = 0;
        for (int q = 1; q < 3; q++) if (b.hi[q] - b.lo[q] > b.hi[k] - b.lo[k]) k = q;
        const auto mid = [&](uint32_t t) { const float* p = &v_[9 * (size_t)t]; return p[k] + p[k + 3] + p[k + 6]; };
        const uint32_t half = b.many / 2;
        std::nth_element(order_.begin() + b.first, order_.begin() + b.first + half, order_.begin() + b.first + b.many, [&](uint32_t x, uint32_t y) { return mid(x) < mid(y); });
        Box l, r;
        l.first = b.first; l.many = half;
        r.first = b.first + half; r.many = b.many - half;
        b.left = (uint32_t)box_.size();
        b.many = 0;
        box_.push_back(l);
        box_.push_back(r);
    }
    box_[at] = b;
}

bool Tris::ray(const double* o, const double* d, double most, double* t, double* n) const {
    if (box_.empty()) return false;
    bool found = false;
    uint32_t todo[64];
    int left = 0;
    todo[left++] = 0;
    while (left) {
        const Box& b = box_[todo[--left]];
        double lo = 0, hi = most;
        for (int k = 0; k < 3 && lo <= hi; k++) {
            if (std::fabs(d[k]) < 1e-12) { if (o[k] < b.lo[k] || o[k] > b.hi[k]) hi = -1; continue; }
            double a = (b.lo[k] - o[k]) / d[k], c = (b.hi[k] - o[k]) / d[k];
            if (a > c) std::swap(a, c);
            lo = std::max(lo, a - 1e-9);
            hi = std::min(hi, c + 1e-9);
        }
        if (lo > hi) continue;
        if (!b.many) { todo[left++] = b.left; todo[left++] = b.left + 1; continue; }
        for (uint32_t i = b.first; i < b.first + b.many; i++) {
            const float* p = &v_[9 * (size_t)order_[i]];
            double e[3], f[3], s[3];
            for (int k = 0; k < 3; k++) { e[k] = p[3 + k] - p[k]; f[k] = p[6 + k] - p[k]; s[k] = o[k] - p[k]; }
            const double h[3] = { d[1] * f[2] - d[2] * f[1], d[2] * f[0] - d[0] * f[2], d[0] * f[1] - d[1] * f[0] };
            const double det = e[0] * h[0] + e[1] * h[1] + e[2] * h[2];
            if (std::fabs(det) < 1e-14) continue;
            const double u = (s[0] * h[0] + s[1] * h[1] + s[2] * h[2]) / det;
            if (u < -1e-9 || u > 1 + 1e-9) continue;
            const double q[3] = { s[1] * e[2] - s[2] * e[1], s[2] * e[0] - s[0] * e[2], s[0] * e[1] - s[1] * e[0] };
            const double w = (d[0] * q[0] + d[1] * q[1] + d[2] * q[2]) / det;
            if (w < -1e-9 || u + w > 1 + 1e-9) continue;
            const double at = (f[0] * q[0] + f[1] * q[1] + f[2] * q[2]) / det;
            if (at < 0 || at > most) continue;
            most = at;
            found = true;
            if (n) { n[0] = e[1] * f[2] - e[2] * f[1]; n[1] = e[2] * f[0] - e[0] * f[2]; n[2] = e[0] * f[1] - e[1] * f[0]; }
        }
    }
    if (found) *t = most;
    return found;
}

namespace {
// The square of how far p is from a triangle (Ericson, Real-Time Collision Detection 5.1.5).
double to_triangle2(const double* p, const float* t) {
    double ab[3], ac[3], ap[3], best[3];
    const auto dot = [](const double* x, const double* y) { return x[0] * y[0] + x[1] * y[1] + x[2] * y[2]; };
    for (int k = 0; k < 3; k++) { ab[k] = t[3 + k] - t[k]; ac[k] = t[6 + k] - t[k]; ap[k] = p[k] - t[k]; }
    const auto at = [&](double v, double w) { double s = 0; for (int k = 0; k < 3; k++) { best[k] = ap[k] - v * ab[k] - w * ac[k]; s += best[k] * best[k]; } return s; };
    const double d1 = dot(ab, ap), d2 = dot(ac, ap);
    if (d1 <= 0 && d2 <= 0) return at(0, 0);
    double bp[3], cp[3];
    for (int k = 0; k < 3; k++) { bp[k] = p[k] - t[3 + k]; cp[k] = p[k] - t[6 + k]; }
    const double d3 = dot(ab, bp), d4 = dot(ac, bp);
    if (d3 >= 0 && d4 <= d3) return at(1, 0);
    const double vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) return at(d1 - d3 > 0 ? d1 / (d1 - d3) : 0, 0);
    const double d5 = dot(ab, cp), d6 = dot(ac, cp);
    if (d6 >= 0 && d5 <= d6) return at(0, 1);
    const double vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) return at(0, d2 - d6 > 0 ? d2 / (d2 - d6) : 0);
    const double va = d3 * d6 - d5 * d4;
    if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) { const double s = (d4 - d3) + (d5 - d6), w = s > 0 ? (d4 - d3) / s : 0; return at(1 - w, w); }
    const double s = va + vb + vc;
    return s > 0 ? at(vb / s, vc / s) : at(0, 0);
}
}  // namespace

double Tris::dist(const double* p, double most) const {
    if (box_.empty()) return most;
    double best = most * most;
    uint32_t todo[64];
    int left = 0;
    todo[left++] = 0;
    while (left) {
        const Box& b = box_[todo[--left]];
        double away = 0;
        for (int k = 0; k < 3; k++) { const double q = std::max({ b.lo[k] - p[k], p[k] - b.hi[k], 0.0 }); away += q * q; }
        if (away >= best) continue;
        if (!b.many) { todo[left++] = b.left; todo[left++] = b.left + 1; continue; }
        for (uint32_t i = b.first; i < b.first + b.many; i++) best = std::min(best, to_triangle2(p, &v_[9 * (size_t)order_[i]]));
    }
    return std::sqrt(best);
}

}  // namespace modhost
