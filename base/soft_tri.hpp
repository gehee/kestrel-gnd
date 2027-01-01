#pragma once
// What of a model is drawn by the processor, where no chip does it (armod/scene to render/soft_mesh): a triangle as it
// lies in the picture, in one colour or with a model's texture on it.
#include <cstdint>

#include "base/scene3d.hpp"

namespace scene3d {

struct SoftTri {
    float x[3], y[3];
    float u[3] = { 0, 0, 0 }, v[3] = { 0, 0, 0 };   // in the texture, 1 is all of it
    uint32_t colour = 0;                            // 0xAARRGGBB, premultiplied; the texture times this
    const Model* image = nullptr;                   // whose texture, nullptr: none
    bool whole = false;                             // what the texture says of how much it covers is not looked at
};

}  // namespace scene3d
