#pragma once
// A game's own picture (cover.jpg, armod/package.hpp): found among the mods, and unpacked. hud/ar_covers.hpp keeps them for
// the VRX Pro's canvas, ui_lvgl/page_ops.hpp for LVGL.
#include <cstdint>
#include <string>
#include <vector>

#include "armod/library.hpp"

namespace ar_cover {
constexpr int kSmallW = 320, kSmallH = 180;
// The file of a picture named as PageOp::Image has it, "<mod>/<file>"; null: there is none.
const std::string* bytes(const armod::Library& l, const std::string& name);
// B, G, R, A bytes, w x h: a JPEG unpacked, or made small. Empty: it cannot be.
std::vector<uint32_t> unpack(const std::string& jpeg, bool small, int* w, int* h);
}
