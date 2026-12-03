#pragma once
#include "base/settings.hpp"

// GROUND UNIT > DISPLAY > No Signal: what the screen shows while no picture
// comes (saved as "no_signal"). One setting for every receiver the box has.
// SNOW only where a receiver has it to show (the analog one's noise); the HD
// link has nothing to draw then, and a stored SNOW keeps its last picture.
namespace base {
enum NoSignal {
    kNoSignalSnow = 0,   // the receiver's own noise (analog)
    kNoSignalIdle = 1,   // back to the idle screen until a picture comes
    kNoSignalLast = 2,   // the last picture stays
};
// A picture missing this long counts as gone: the idle screen comes back.
inline constexpr uint64_t kNoSignalIdleAfterUs = 1500000;
namespace setting {
inline constexpr Setting<int> no_signal{"no_signal", kNoSignalIdle};
}
}  // namespace base
