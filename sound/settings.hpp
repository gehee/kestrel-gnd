#pragma once
// The settings file's keys for live sound (base/settings.hpp).
#include "base/settings.hpp"

namespace sound::setting {
// DISPLAY > HDMI Sound: the air unit's microphone played live on the HDMI
// screen. Off by default: with it off the air unit is not asked for sound
// outside a recording, and the HDMI sound device is left closed.
inline constexpr Setting<bool> hdmi_sound{"hdmi_sound", false};
}  // namespace sound::setting
