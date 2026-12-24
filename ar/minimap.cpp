#include "ar/minimap.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "ar/scene.hpp"

namespace ar {

void MiniMap::add(const Pose& p) {
    if (!p.pos || !finite(p.p)) return;
    p_ = p.p;
    const P at{ (float)p_.x, (float)p_.y };
    if (!seen_) lo_ = hi_ = at;
    lo_ = { std::min(lo_.x, at.x), std::min(lo_.y, at.y) };
    hi_ = { std::max(hi_.x, at.x), std::max(hi_.y, at.y) };
    seen_ = true;
    if (p.att && p.north) {
        const Vec3 f = p.forward();
        if (std::hypot(f.x, f.y) > 0.2) heading_ = (float)std::atan2(f.y, f.x);   // (straight up or down: as it was)
    }
    if (n_ && std::hypot(p_.x - way_[n_ - 1].x, p_.y - way_[n_ - 1].y) < gap_) return;
    if (n_ == kPoints) {
        for (int i = 0; 2 * i < n_; i++) way_[i] = way_[2 * i];
        n_ = (n_ + 1) / 2;
        gap_ *= 2;
    }
    way_[n_++] = at;
}

void MiniMap::where(const Vec3* home, char* out, int n) const {
    const Vec3 h = home ? *home : n_ ? Vec3{ way_[0].x, way_[0].y, 0 } : p_;
    const double dx = p_.x - h.x, dy = p_.y - h.y, d = std::hypot(dx, dy);
    static const char* const kDir[8] = { "N", "NE", "E", "SE", "S", "SW", "W", "NW" };
    const int k = ((int)std::lround(std::atan2(dy, dx) / (kPi / 4)) + 8) % 8;
    if (d < 3) std::snprintf(out, n, "AT %s, %.0f M UP", home ? "HOME" : "THE START", std::max(0.0, -p_.z));
    else std::snprintf(out, n, "%.0f M %s OF %s, %.0f M UP", d, kDir[k], home ? "HOME" : "THE START", std::max(0.0, -p_.z));
}

void MiniMap::draw(const Pen& pen, float x, float y, float size, const Vec3* home, const Vec3* targets, int n_targets, int next,
                   bool lost, const SceneState& st, MapText* out, const Area* area, bool open) const {
    if (!seen_) return;
    const Palette& pal = st.pal;
    const float u = size / 230.0f, cx = x + size / 2, cy = y + size / 2;
    const Vec3 mid = home ? *home : n_ ? Vec3{ way_[0].x, way_[0].y, 0 } : p_;
    // As far as the flight has been, in steps: it does not breathe as the quad comes and goes.
    double reach = std::max(std::max(hi_.x - mid.x, mid.x - lo_.x), std::max(hi_.y - mid.y, mid.y - lo_.y));
    for (int i = 0; area && i < area->n; i++)
        reach = std::max(reach, std::max(std::fabs(area->c[i].x - mid.x), std::fabs(area->c[i].y - mid.y)));
    double range = 50;
    for (int i = 0; range < reach * 1.05 && i < 16; i++) range *= i % 3 == 1 ? 2.5 : 2;   // 50 100 250 500 1000 2500
    const float px = (float)((size / 2 - 10 * u) / range);
    auto at = [&](double nx, double ey, float* ox, float* oy) {
        *ox = cx + (float)(ey - mid.y) * px;
        *oy = cy - (float)(nx - mid.x) * px;
        return std::fabs(*ox - cx) <= size / 2 - 4 * u && std::fabs(*oy - cy) <= size / 2 - 4 * u;
    };

    pen.rect(x, y, size, size, pal.ground, 0.55f);
    const float e = 1.5f * u;
    for (int s = 0; s < 2; s++) {
        pen.rect(x, s ? y + size - e : y, size, e, pal.other, 0.8f);
        pen.rect(s ? x + size - e : x, y, e, size, pal.other, 0.8f);
    }
    // half the range, round the middle
    P2 ring[32];
    for (int i = 0; i < 32; i++) {
        const double a = 2 * kPi * i / 32;
        ring[i] = { cx + (float)(range / 2 * std::cos(a)) * px, cy + (float)(range / 2 * std::sin(a)) * px, 1.2f * u, 1 };
    }
    pen.strip(ring, 32, true, pal.other, 0.45f, Pen::kOver);

    // the play area
    if (area && area->n) {
        float ax[Area::kMax], ay[Area::kMax];
        for (int i = 0; i < area->n; i++) at(area->c[i].x, area->c[i].y, &ax[i], &ay[i]);
        for (int i = 0; i < area->n && area->n > 1; i++) {
            const int j = (i + 1) % area->n;
            const bool hint = open && !j;   // (not closed yet)
            if (hint && area->n < 3) break;
            pen.stroke(ax[i], ay[i], ax[j], ay[j], (hint ? 1.2f : 2.2f) * u, pal.text, hint ? 0.35f : 0.8f);
        }
        for (int i = 0; open && i < area->n; i++) pen.disc(ax[i], ay[i], 3.5f * u, i == area->n - 1 ? pal.next : pal.text, 1, 6);
    }

    // the way flown, the newest brightest
    P2 way[kPoints + 1];
    for (int i = 0; i < n_; i++) {
        way[i].w = 1.8f * u;
        way[i].k = 0.35f + 0.65f * (float)(i + 1) / n_;
        at(way_[i].x, way_[i].y, &way[i].x, &way[i].y);
    }
    way[n_] = { 0, 0, 1.8f * u, 1 };
    at(p_.x, p_.y, &way[n_].x, &way[n_].y);
    pen.strip(way, n_ + 1, false, pal.after, 0.9f, Pen::kOver);

    if (home) {
        float hx, hy;
        at(home->x, home->y, &hx, &hy);
        pen.disc(hx, hy, 6 * u, pal.ground, 0.9f);
        pen.disc(hx, hy, 4.5f * u, pal.text, 1);
        pen.disc(hx, hy, 2 * u, pal.ground, 1);
    }
    for (int i = n_targets - 1; i >= 0; i--) {   // the next over the others
        float tx, ty;
        if (i == next || !at(targets[i].x, targets[i].y, &tx, &ty)) continue;
        pen.disc(tx, ty, 3 * u, pal.other, 0.9f, 6);
    }
    if (next >= 0 && next < n_targets) {
        float tx, ty;
        if (at(targets[next].x, targets[next].y, &tx, &ty)) {
            pen.disc(tx, ty, 6 * u, pal.ground, 0.9f);
            pen.disc(tx, ty, 4.5f * u, pal.next, 1);
        }
    }

    float qx, qy;
    at(p_.x, p_.y, &qx, &qy);
    if (lost) {   // a cross where it was seen last
        for (int s = -1; s <= 1; s += 2) pen.stroke(qx - 8 * u, qy - 8 * u * s, qx + 8 * u, qy + 8 * u * s, 7 * u, pal.ground, 0.9f);
        for (int s = -1; s <= 1; s += 2) pen.stroke(qx - 7 * u, qy - 7 * u * s, qx + 7 * u, qy + 7 * u * s, 3.5f * u, kWarn, 1);
    } else {
        const float fx = std::sin(heading_), fy = -std::cos(heading_), s = 17 * u;
        pen.head(qx + fx * s * 0.6f, qy + fy * s * 0.6f, fx, fy, s, pal.text, pal.ground);
    }
    out->show = true;
    out->lost = lost;
    std::snprintf(out->range, sizeof(out->range), "%.0f M", range);
    out->line[0] = 0;
    if (lost) {
        const int n = std::snprintf(out->line, sizeof(out->line), "LAST SEEN ");
        where(home, out->line + n, (int)sizeof(out->line) - n);
    }
}

}  // namespace ar
