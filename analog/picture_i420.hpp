// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// An analog field as the AR9311's display takes it: I420, 960x576 on the whole screen. Its firmware scales each
// axis by 0.5 to 2, so 960 is the least for a 1080p screen, and 720 samples in the middle of 960 are a 4:3
// picture on a 16:9 screen without any scaling across. Down the picture the field's rows are drawn out to 576.
#include <cstdint>

namespace analog::i420 {
constexpr int kW = 960, kH = 576;
constexpr int kBytes = kW * kH * 3 / 2;
constexpr int kU = kW * kH, kV = kU + kW * kH / 4;   // both multiples of 64, as the display needs

struct Field {
    const uint8_t* luma;     // 720 a row
    const uint8_t* chroma;   // 720 a row, U and V by turns, made on the even rows
    int lines;               // rows there are
    int first, rows;         // the picture's rows: 20 and 240 (NTSC), 22 and 286 (PAL)
    bool flip;
    int aspect;              // gnd::kOptAspect: 0 4:3, 1 16:9, 2 ZOOM (4:3 across the whole width, top and bottom cut)
};
// bars false: the black beside a 4:3 picture is in the buffer already (black(), or the 4:3 picture before): a quarter less to write.
void convert(uint8_t* out, const Field& f, bool bars = true);
void black(uint8_t* out);
}  // namespace analog::i420
