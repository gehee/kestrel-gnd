#pragma once
// The HUD's settings (see Setting, base/settings.hpp).

#include "base/settings.hpp"
#include "ui/settings.hpp"   // the UI's own: the style, theme, clock, scale

namespace hud::setting {

// HUD > Trick Score: freestyle tricks read from the air unit's camera IMU, scored on the HUD
// (motion/tricks.hpp); and the best flight's score, kept for the next.
inline constexpr Setting<int> trick_mode{"trick_mode", 1};   // 0 OFF 1 AUTO (armed only) 2 ON (armed or not)
inline constexpr Setting<int> trick_best{"trick_best", 0};
// The trick library's record of each trick (motion::trick_moves()'s ids): times landed, and the most
// turns landed with.
inline MadeSetting<int> trick_landed(const char* id) { return {std::string("trick_landed_") + id, 0}; }
inline MadeSetting<int> trick_turns(const char* id) { return {std::string("trick_turns_") + id, 0}; }
// How far up the air unit's camera is tilted on the airframe, degrees: found
// at each arming, saved for the next flight.
inline constexpr Setting<int> imu_cam_tilt_deg{"imu_cam_tilt_deg", 0};
// DISPLAY > Brightness, Picture Scale (percent); UI Scale is the UI's (ui/settings.hpp).
inline constexpr Setting<int> brightness{"brightness", 50};
inline constexpr Setting<int> picture_scale{"picture_scale", 100};
// The menu's background clip, the canopy's antialiased edges, 4x MSAA.
inline constexpr Setting<bool> bg_video_enabled{"bg_video_enabled", true};
inline constexpr Setting<bool> hud_feather{"hud_feather", true};
inline constexpr Setting<bool> hud_msaa{"hud_msaa", false};
// The OSD at all, its plane's z-position, its stats period (ms), and the
// stats on the console.
inline constexpr Setting<int> enable_osd{"enable_osd", 1};
inline constexpr Setting<int> osd_zpos{"osd_zpos", 2};
inline constexpr Setting<int> osd_refresh{"osd_refresh", 1000};
inline constexpr Setting<bool> stats{"stats", false};

}  // namespace hud::setting
