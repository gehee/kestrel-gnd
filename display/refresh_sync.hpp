#pragma once
// What a display says of its Refresh Sync, the same on every display (the
// VRX Pro's display lock, the AR9311 screen), for the menu's row and help
// (screen/refresh_sync_menu.hpp).

namespace display {

// Refresh Sync (DISPLAY > Refresh Sync, Sync To, Sync Margin): the screen's
// refresh held in step with the pictures, where the display can
// (platform::Caps::phase_lock - elsewhere the values are kept and nothing
// holds). Its settings, and what it sees as of its last pass: for the menu's
// help line and a screen recording's rate.
struct RefreshSync {
    int mode = 0;               // what runs: 0 OFF, 2 FOLLOW, 3 LEAD (the air unit's camera follows the screen)
    int slice = 1;              // what it times the refresh to: 1 a picture's first slice, 2 its last
    int margin_us = 0;          // the refresh this much later than where the expected wait is least
    float mode_hz = 0;          // the screen mode's refresh
    float camera_fps = 0;       // the camera's measured rate (0: not known yet)
    bool holding = false;       // it holds the screen in step now
    const char* why = nullptr;  // if not, why (its log line)
};

}  // namespace display
