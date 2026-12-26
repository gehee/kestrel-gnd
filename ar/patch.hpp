#pragma once
// Corners of a picture, found and followed into the next one: what ar/ground and ar/vio share.
// The way of following is that of fr0gOS Live AR (github.com/fr0gzero/fr0gzero-Goggle, src/ar, MIT).
#include <cstdint>
#include <vector>

namespace ar {

struct Grey { int w = 0, h = 0; std::vector<uint8_t> px; };
constexpr int kPyrLevels = 3;
using Pyr = Grey[kPyrLevels];           // the picture, and it halved twice

void build_pyramid(const uint8_t* grey, int w, int h, Pyr& out);
// One corner from picture a, at (u, v), into picture b: (*gu, *gv) is where to start looking,
// then where it was found (Lucas-Kanade, coarse to fine, from level top). False: lost.
bool follow_corner(const Pyr& a, const Pyr& b, int top, float u, float v, float* gu, float* gv);
// The strongest corner in x0..x1, y0..y1 (8 pixels or more inside the picture) stronger than
// best, where mask (or null) is not 0: *bx, *by, left alone if there is none.
float best_corner(const Grey& im, const uint8_t* mask, int x0, int y0, int x1, int y1, float best, int* bx, int* by);

}  // namespace ar
