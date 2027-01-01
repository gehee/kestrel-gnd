// SPDX-License-Identifier: GPL-3.0-or-later
#include "analog/picture_i420.hpp"

#if defined(__aarch64__)
#include <arm_neon.h>
#endif
#include <algorithm>
#include <cstring>

namespace analog::i420 {
namespace {

// Two rows mixed, w of 256 the second's, and the colour's share dy added.
void mix(uint8_t* __restrict d, const uint8_t* __restrict a, const uint8_t* __restrict b, int w, const int8_t* __restrict dy) {
    int i = 0;
#if defined(__aarch64__)
    if (w == 0) {
        for (; i + 16 <= 720; i += 16) vst1q_u8(d + i, vsqaddq_u8(vld1q_u8(a + i), vld1q_s8(dy + i)));
    } else {
        const uint8x16_t wb = vdupq_n_u8((uint8_t)w), wa = vdupq_n_u8((uint8_t)(256 - w));
        const auto at = [&](int k) __attribute__((always_inline)) {
            const uint8x16_t x = vld1q_u8(a + k), y = vld1q_u8(b + k);
            const uint16x8_t l = vmlal_u8(vmull_u8(vget_low_u8(x), vget_low_u8(wa)), vget_low_u8(y), vget_low_u8(wb));
            const uint16x8_t h = vmlal_high_u8(vmull_high_u8(x, wa), y, wb);
            return vsqaddq_u8(vrshrn_high_n_u16(vrshrn_n_u16(l, 8), h, 8), vld1q_s8(dy + k));
        };
        // A cache line at a time, the source asked for ahead (a sixth less time on a Cortex-A53).
        for (; i + 64 <= 720; i += 64) {
            __builtin_prefetch(a + i + 256);
            __builtin_prefetch(b + i + 256);
            const uint8x16_t p = at(i), q = at(i + 16), r = at(i + 32), t = at(i + 48);
            vst1q_u8(d + i, p);
            vst1q_u8(d + i + 16, q);
            vst1q_u8(d + i + 32, r);
            vst1q_u8(d + i + 48, t);
        }
        for (; i + 16 <= 720; i += 16) vst1q_u8(d + i, at(i));
    }
#endif
    for (; i < 720; i++) d[i] = (uint8_t)std::clamp(((a[i] * (256 - w) + b[i] * w + 128) >> 8) + dy[i], 0, 255);
}
// Three samples to four across, their middles kept.
void widen(uint8_t* __restrict d, const uint8_t* __restrict s, int n) {
    for (int i = 0; i < n / 3; i++) {
        const uint16_t a = s[3 * i], b = s[3 * i + 1], c = s[3 * i + 2];
        d[4 * i] = (uint8_t)a;
        d[4 * i + 1] = (uint8_t)((a * 3 + b * 5 + 4) >> 3);
        d[4 * i + 2] = (uint8_t)((c * 3 + b * 5 + 4) >> 3);
        d[4 * i + 3] = (uint8_t)c;
    }
}
// The colours: the camera's are BT.601, the display's matrix is BT.709's and fixed. 360 pairs of U and V to the
// display's, and what the two luma samples of each pair change by (greys stay). All of it fits 16 bits.
void colours(uint8_t* __restrict u, uint8_t* __restrict v, int8_t* __restrict dy, const uint8_t* __restrict s) {
    int i = 0;
#if defined(__aarch64__)
    const int16x8_t mid = vdupq_n_s16(128);
    for (; i + 8 <= 360; i += 8) {
        const uint8x8x2_t p = vld2_u8(s + 2 * i);
        const int16x8_t a = vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(p.val[0])), mid);
        const int16x8_t b = vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(p.val[1])), mid);
        const int16x8_t x = vrshrq_n_s16(vmlaq_n_s16(vmulq_n_s16(a, 19), b, 117), 10);
        const int16x8_t y = vrshrq_n_s16(vmlaq_n_s16(vmulq_n_s16(a, 77), b, 26), 10);
        const int8x8_t k = vrshrn_n_s16(vmlaq_n_s16(vmulq_n_s16(a, -15), b, -27), 7);
        vst1_u8(u + i, vqmovun_s16(vaddq_s16(vaddq_s16(a, x), mid)));
        vst1_u8(v + i, vqmovun_s16(vaddq_s16(vaddq_s16(b, y), mid)));
        const int8x8x2_t two = vzip_s8(k, k);
        vst1q_s8(dy + 2 * i, vcombine_s8(two.val[0], two.val[1]));
    }
#endif
    for (; i < 360; i++) {
        const int a = s[2 * i] - 128, b = s[2 * i + 1] - 128;
        u[i] = (uint8_t)std::clamp(128 + a + ((19 * a + 117 * b + 512) >> 10), 0, 255);
        v[i] = (uint8_t)std::clamp(128 + b + ((77 * a + 26 * b + 512) >> 10), 0, 255);
        dy[2 * i] = dy[2 * i + 1] = (int8_t)((-15 * a - 27 * b + 64) >> 7);
    }
}

}  // namespace

void black(uint8_t* out) {
    memset(out, 16, kU);
    memset(out + kU, 128, (size_t)kBytes - kU);
}

// The buffer is the display's, uncached: written once and never read. A 4:3 row goes straight there, a wide one is made
// in ordinary memory first.
void convert(uint8_t* out, const Field& f, bool bars) {
    const bool wide = f.aspect != 0;
    const int shown = f.aspect == 2 ? f.rows * 3 / 4 : f.rows;
    const int top = f.first + (f.rows - shown) / 2;
    // (rows past the field's end: its last one)
    const int last = std::min(f.first + f.rows, f.lines) - 1;
    alignas(16) uint8_t row[kW], tmp[720], u[kW / 2], v[kW / 2], tu[360], tv[360];
    alignas(16) int8_t dy[720];
    if (last < top) { black(out); return; }
    if (!wide && bars) black(out);
    int have = -1;
    for (int c = 0; c < kH / 2; c++) {
        const int from = std::min(top + (2 * c + 1) * shown / kH, last) & ~1;
        if (from != have) {
            have = from;
            colours(tu, tv, dy, f.chroma + (size_t)from * 720);
            if (wide) { widen(u, tu, 360); widen(v, tv, 360); }
        }
        for (int r = 2 * c; r < 2 * c + 2; r++) {
            // the place in the field of this row's middle, in 1/256 rows
            const int at = std::max(0, ((2 * r + 1) * shown * 256 / kH - 256) / 2);
            const int s = std::min(top + (at >> 8), last), e = std::min({s + 1, top + shown - 1, last});
            uint8_t* o = out + (size_t)(f.flip ? kH - 1 - r : r) * kW;
            uint8_t* y = wide ? tmp : o + 120;
            mix(y, f.luma + (size_t)s * 720, f.luma + (size_t)e * 720, at & 255, dy);
            if (wide) { widen(row, tmp, 720); memcpy(o, row, kW); }
        }
        const size_t d = (size_t)(f.flip ? kH / 2 - 1 - c : c) * (kW / 2);
        if (wide) {
            memcpy(out + kU + d, u, kW / 2);
            memcpy(out + kV + d, v, kW / 2);
        } else {
            memcpy(out + kU + d + 60, tu, 360);
            memcpy(out + kV + d + 60, tv, 360);
        }
    }
}

}  // namespace analog::i420
