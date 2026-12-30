// SPDX-License-Identifier: GPL-3.0-or-later
// aap8: mode 59's stream at half the bytes, for a radio whose bus does not carry 33 MB/s (the AR8030 on SDIO).
// The radio still reads the tap at the full rate and sends of each read its angle alone, 8 bits: FM is in the angle.
// What the decoder wants of the reads' size (zero, I / Q balance, C/N, fades, holes) goes beside it, thinned out.
// The same code on the radio (firmware/) and here (tests, the model's radio). Integers only.
//
// Frame: the 78 bytes of the mode 59 header with byte 24 = AAP8_MODE, then two units of AAP8_UNIT bytes:
//   2016 angles   round(256 x angle / turn), the angle of the read as it comes (no zero, no balance taken off)
//    126 sizes    of every 16th read (0, 16 ...), max + 3/8 min of |I|, |Q|, at most 255
//     60 reads    I, Q as they come: two windows of 15 reads, every second one, their place moving from unit to unit
//      2 zero
// and two more bytes (zero): with 18 bytes of packet header before the first frame every unit starts on a word.
// Several frames may come in one packet, one after the other.
#ifndef AAP8_H
#define AAP8_H
#include <stdint.h>
#define AAP8_MODE 62
#define AAP8_READS 2016
#define AAP8_SIZES 126
#define AAP8_WINS 2
#define AAP8_UNIT (AAP8_READS + AAP8_SIZES + AAP8_WINS * 30 + 2)
#define AAP8_FRAME (78 + 2 * AAP8_UNIT + 2)

// the angle of (I, Q), 256 a turn, rounded: 14 steps of CORDIC (within 0.01 of the exact value before rounding)
static inline uint8_t aap8_angle(int I, int Q) {
    static const int32_t at[14] = {536870912, 316933406, 167458907, 85004756, 42667331, 21354465, 10679838, 5340245,
                                   2670163, 1335087, 667544, 333772, 166886, 83443};   // atan(2^-n), 2^32 a turn
    if (!I && !Q) return 0;
    uint32_t a = 0; int32_t x = I * 65536, y = Q * 65536;
    if (x < 0) { x = -x; y = -y; a = 0x80000000u; }
    for (int n = 0; n < 14; n++) {
        const int32_t dx = x >> n, dy = y >> n;
        if (y > 0) { x += dy; y -= dx; a += (uint32_t)at[n]; } else { x -= dy; y += dx; a -= (uint32_t)at[n]; }
    }
    return (uint8_t)((a + 0x800000u) >> 24);
}
// the table: the index is a read's 16 bits as they lie in memory (I the low byte, Q the high one)
static inline void aap8_table(uint8_t *t) { for (int v = 0; v < 65536; v++) t[v] = aap8_angle((int8_t)(v & 255), (int8_t)(v >> 8)); }
static inline uint8_t aap8_size(uint32_t v) {
    int a = (int8_t)(v & 255), b = (int8_t)(v >> 8); if (a < 0) a = -a; if (b < 0) b = -b;
    const int hi = a > b ? a : b, lo = a > b ? b : a, s = hi + ((3 * lo) >> 3); return (uint8_t)(s > 255 ? 255 : s);
}
// n x 16 reads (32-bit aligned, two in a word) to 16 n angles at o (32-bit aligned) and n sizes at z
static inline void aap8_run(const uint8_t *restrict t, const uint32_t *restrict s, uint8_t *restrict o, uint8_t *restrict z, unsigned n) {
    uint32_t *restrict q = (uint32_t *)(void *)o;
    for (; n; n--, s += 8, q += 4) {
        uint32_t a = s[0], b = s[1];
        *z++ = aap8_size(a & 0xffff);
        q[0] = t[a & 0xffff] | (uint32_t)t[a >> 16] << 8 | (uint32_t)t[b & 0xffff] << 16 | (uint32_t)t[b >> 16] << 24; a = s[2]; b = s[3];
        q[1] = t[a & 0xffff] | (uint32_t)t[a >> 16] << 8 | (uint32_t)t[b & 0xffff] << 16 | (uint32_t)t[b >> 16] << 24; a = s[4]; b = s[5];
        q[2] = t[a & 0xffff] | (uint32_t)t[a >> 16] << 8 | (uint32_t)t[b & 0xffff] << 16 | (uint32_t)t[b >> 16] << 24; a = s[6]; b = s[7];
        q[3] = t[a & 0xffff] | (uint32_t)t[a >> 16] << 8 | (uint32_t)t[b & 0xffff] << 16 | (uint32_t)t[b >> 16] << 24;
    }
}
// the reads beside them: s the unit's 2016 reads, z the byte after the sizes; turn: a count of the units
static inline void aap8_wins(const uint32_t *restrict s, uint8_t *restrict z, uint32_t turn) {
    for (int n = 0; n < AAP8_WINS; n++) {
        const uint32_t *q = s + 4 + 504 * n + ((turn * 60u) % 480u);      // (every second read: the low half of a word)
        for (int j = 0; j < 15; j++) { const uint32_t v = q[j]; *z++ = (uint8_t)v; *z++ = (uint8_t)(v >> 8); }
    }
    z[0] = z[1] = 0;
}
// one unit: 2016 reads to AAP8_UNIT bytes at o (32-bit aligned)
static inline void aap8_unit(const uint8_t *restrict t, const uint32_t *restrict s, uint8_t *restrict o, uint32_t turn) {
    aap8_run(t, s, o, o + AAP8_READS, AAP8_SIZES);
    aap8_wins(s, o + AAP8_READS + AAP8_SIZES, turn);
}
#endif
