#pragma once
// Whether the screen on the HDMI plug says it takes sound: from its own description (EDID).
#include <cstddef>
#include <cstdint>
#include <string>

namespace sound {

enum class ScreenSound { kUnknown, kTakes, kNone };
ScreenSound edid_sound(const uint8_t* e, size_t n);
// Of the screen that is connected, as the kernel read it.
ScreenSound screen_sound(const std::string& sysfs = "/sys");

}  // namespace sound
