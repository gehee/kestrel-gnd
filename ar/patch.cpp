#include "ar/patch.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace ar {

namespace {
constexpr int kWin = 4;                         // 9 x 9 patches
constexpr int kN = 2 * kWin + 1, kNN = kN * kN;

// A patch of (2 half + 1) squared at a place between pixels, 5 bits below the point.
void grab(const uint8_t* im, int w, float x, float y, int half, int16_t* o) {
    const int ix = (int)std::floor(x), iy = (int)std::floor(y);
    const int fx = (int)((x - ix) * 64), fy = (int)((y - iy) * 64);
    const int a = (64 - fx) * (64 - fy), b = fx * (64 - fy), c = (64 - fx) * fy, d = fx * fy, n = 2 * half + 1;
    for (int j = 0; j < n; j++, o += n) {
        const uint8_t* p = im + (iy - half + j) * w + ix - half;
        const uint8_t* q = p + w;
        for (int i = 0; i < n; i++) o[i] = (int16_t)((a * p[i] + b * p[i + 1] + c * q[i] + d * q[i + 1]) >> 7);
    }
}

}  // namespace

void build_pyramid(const uint8_t* grey, int w, int h, Pyr& out) {
    for (int l = 0; l < kPyrLevels; l++) {
        Grey& o = out[l];
        o.w = w >> l;
        o.h = h >> l;
        o.px.resize((size_t)o.w * o.h);
        if (l == 0) { std::memcpy(o.px.data(), grey, o.px.size()); continue; }
        const Grey& a = out[l - 1];
        for (int y = 0; y < o.h; y++) {
            const uint8_t* p = &a.px[(size_t)(2 * y) * a.w];
            const uint8_t* q = p + a.w;
            uint8_t* d = &o.px[(size_t)y * o.w];
            for (int x = 0; x < o.w; x++) d[x] = (uint8_t)((p[2 * x] + p[2 * x + 1] + q[2 * x] + q[2 * x + 1] + 2) >> 2);
        }
    }
}

// One corner from picture a, at (u, v), into picture b: (*gu, *gv) is where to start looking,
// then where it was found (Lucas-Kanade, coarse to fine).
bool follow_corner(const Pyr& a, const Pyr& b, int top, float u, float v, float* gu, float* gv) {
    float dx = *gu - u, dy = *gv - v;
    const float m = kWin + 2;
    for (int l = top; l >= 0; l--) {
        const int w = a[l].w, h = a[l].h;
        const float s = 1.0f / (1 << l), x = (u + 0.5f) * s - 0.5f, y = (v + 0.5f) * s - 0.5f;
        auto in = [&](float px, float py) { return px > m && py > m && px < w - 2 - m && py < h - 2 - m; };
        if (!in(x, y)) {
            if (l) continue;
            return false;
        }
        int16_t t[(kN + 2) * (kN + 2)], gx[kNN], gy[kNN], tt[kNN], im[kNN];
        grab(a[l].px.data(), w, x, y, kWin + 1, t);
        float g0 = 0, g1 = 0, g2 = 0;
        for (int j = 0; j < kN; j++) {
            const int16_t* r = t + (j + 1) * (kN + 2) + 1;
            int32_t sxx = 0, sxy = 0, syy = 0;
            for (int i = 0; i < kN; i++) {
                const int gX = (r[i + 1] - r[i - 1]) >> 1, gY = (r[i + kN + 2] - r[i - kN - 2]) >> 1;
                gx[j * kN + i] = (int16_t)gX;
                gy[j * kN + i] = (int16_t)gY;
                tt[j * kN + i] = r[i];
                sxx += gX * gX; sxy += gX * gY; syy += gY * gY;
            }
            g0 += (float)sxx; g1 += (float)sxy; g2 += (float)syy;
        }
        const float det = g0 * g2 - g1 * g1, tr = g0 + g2;
        if (det < 1e-3f * tr * tr || tr < 2e4f) {
            if (l) continue;
            return false;
        }
        float qx = x + dx * s, qy = y + dy * s;
        for (int it = 0; it < 8; it++) {
            if (!in(qx, qy)) {
                if (l) break;
                return false;
            }
            grab(b[l].px.data(), w, qx, qy, kWin, im);
            float bx = 0, by = 0;
            for (int j = 0; j < kN; j++) {
                int32_t ex = 0, ey = 0;
                for (int i = j * kN; i < j * kN + kN; i++) {
                    const int e = tt[i] - im[i];
                    ex += e * gx[i];
                    ey += e * gy[i];
                }
                bx += (float)ex;
                by += (float)ey;
            }
            const float mx = (g2 * bx - g1 * by) / det, my = (g0 * by - g1 * bx) / det;
            qx += mx;
            qy += my;
            if (mx * mx + my * my < 0.0009f) break;
        }
        if (l == 0) {   // does it still look the same?
            if (!in(qx, qy)) return false;
            grab(b[0].px.data(), w, qx, qy, kWin, im);
            int32_t mean = 0, e = 0;
            for (int i = 0; i < kNN; i++) mean += tt[i] - im[i];
            mean /= kNN;
            for (int i = 0; i < kNN; i++) e += std::abs(tt[i] - im[i] - mean);
            if (e > 14 * 32 * kNN) return false;
        }
        if (in(qx, qy)) { dx = (qx - x) / s; dy = (qy - y) / s; }
    }
    *gu = u + dx;
    *gv = v + dy;
    return true;
}

float best_corner(const Grey& im, const uint8_t* mask, int x0, int y0, int x1, int y1, float best, int* bx, int* by) {
    for (int y = y0; y < y1; y += 2)
        for (int x = x0; x < x1; x += 2) {
            const uint8_t* p = &im.px[(size_t)y * im.w + x];
            if (mask && !mask[(size_t)y * im.w + x]) continue;
            const int a = p[3] - p[-3], b = p[3 * im.w] - p[-3 * im.w], e = p[2 * im.w + 2] - p[-2 * im.w - 2], f = p[2 * im.w - 2] - p[-2 * im.w + 2];
            if (a * a + b * b + e * e + f * f < 500) continue;
            int32_t sxx = 0, sxy = 0, syy = 0;
            for (int j = -2; j <= 2; j++)
                for (int i = -2; i <= 2; i++) {
                    const uint8_t* r = p + j * im.w + i;
                    const int gx = r[1] - r[-1], gy = r[im.w] - r[-im.w];
                    sxx += gx * gx; sxy += gx * gy; syy += gy * gy;
                }
            const float d = (sxx - syy) * 0.5f, s = (sxx + syy) * 0.5f - std::sqrt(d * d + (float)sxy * sxy);
            if (s > best) { best = s; *bx = x; *by = y; }
        }
    return best;
}

}  // namespace ar
