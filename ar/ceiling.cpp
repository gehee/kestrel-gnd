#include "ar/ceiling.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "ar/scene.hpp"

namespace ar {

namespace {
constexpr Rgb kOverRed{ 1.0f, 0.28f, 0.2f };
constexpr double kCellM = 10.0;
constexpr int kCells = 5;              // from the middle to each side

Rgb colour(double left, const SceneState& st) { return left < 0 ? kOverRed : left < kCeilingNearM ? kWarn : st.pal.after; }
}  // namespace

void draw_ceiling(const Pen& pen, const Ceiling& c, const SceneState& st) {
    if (!(c.metres > 0)) return;
    const Vec3& eye = pen.eye();
    const double left = c.metres + eye.z;   // under it
    if (std::fabs(left) >= kCeilingSeenM) return;
    const float near = (float)(1 - std::fabs(left) / kCeilingSeenM), a = std::min(1.0f, near * 1.8f);
    const Rgb col = colour(left, st);
    // The net's lines stand still in the world, on whole tens of metres; it fades out round the quad.
    const double x0 = std::round(eye.x / kCellM) * kCellM, y0 = std::round(eye.y / kCellM) * kCellM, z = -c.metres;
    auto light = [&](double x, double y) {
        const double q = 1 - std::hypot(x - eye.x, y - eye.y) / (kCells * kCellM);
        return (float)std::min(1.0, std::max(0.0, q * 1.5));
    };
    // A faint sheet,
    constexpr int kN = 2 * kCells + 1;
    P2 at[kN][kN];
    bool ok[kN][kN];
    for (int i = 0; i < kN; i++)
        for (int j = 0; j < kN; j++) {
            const Vec3 w{ x0 + (i - kCells) * kCellM, y0 + (j - kCells) * kCellM, z };
            double u = 0, v = 0;
            ok[i][j] = pen.point(w, &u, &v);
            at[i][j] = { (float)u, (float)v, 0, light(w.x, w.y) };
        }
    for (int i = 0; i + 1 < kN; i++)
        for (int j = 0; j + 1 < kN; j++) {
            if (!ok[i][j] || !ok[i + 1][j] || !ok[i][j + 1] || !ok[i + 1][j + 1]) continue;
            const P2* q[4] = { &at[i][j], &at[i + 1][j], &at[i + 1][j + 1], &at[i][j + 1] };
            if (q[0]->k + q[1]->k + q[2]->k + q[3]->k <= 0) continue;
            bool seen = false;
            for (const P2* p : q) seen = seen || pen.lens().inside(p->x, p->y, -200);
            if (!seen) continue;
            for (int k : { 0, 1, 2, 0, 2, 3 }) pen.vtx(q[k]->x, q[k]->y, col, 0.22f * a * q[k]->k, Pen::kAdd);
        }
    // and the net on it.
    constexpr int kM = 4 * kCells + 1;
    Vec3 l[kM];
    float k[kM];
    for (int dir = 0; dir < 2; dir++)
        for (int i = 1; i + 1 < kN; i++) {
            for (int j = 0; j < kM; j++) {
                const double s = (i - kCells) * kCellM, r = (j - 2 * kCells) * kCellM / 2;
                l[j] = dir ? Vec3{ x0 + s, y0 + r, z } : Vec3{ x0 + r, y0 + s, z };
                k[j] = light(l[j].x, l[j].y);
            }
            // (covering, not only light: it is mostly the bright sky that is behind it)
            pen.line(l, kM, false, 0.12, 1.8f, 7, col, 0.85f * a, Pen::kOver, k);
        }
}

void ceiling_text(const Ceiling& c, bool flying, double height, CeilingText* o) {
    if (!(c.metres > 0)) {
        o->level = 1;
        if (!flying) std::snprintf(o->text, sizeof(o->text), "%s: SET CEILING HEIGHT", c.from[0] ? c.from : "NO HEIGHT LIMIT KNOWN");
        else if (height > kNoCeilingM) std::snprintf(o->text, sizeof(o->text), "CEILING NOT SET");
        return;
    }
    const double left = c.metres - height;
    if (!flying) {
        std::snprintf(o->text, sizeof(o->text), "CEILING %.0f M OVER TAKE-OFF (%s)", c.metres, c.from);
    } else if (left < 0) {
        o->level = 2;
        std::snprintf(o->text, sizeof(o->text), "%.0f M OVER THE CEILING", std::ceil(-left));
    } else if (left < kCeilingSeenM) {
        o->level = left < kCeilingNearM ? 1 : 0;
        std::snprintf(o->text, sizeof(o->text), "CEILING %.0f M: %.0f M LEFT", c.metres, std::floor(left));
    }
}

}  // namespace ar
