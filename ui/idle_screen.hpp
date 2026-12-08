#pragma once
// The idle and lock screens as every receiver shows them: what they say and
// when. Each engine draws them its own way - the VRX Pro's in hud/hud_idle.cpp,
// hud/hud_lock.cpp and hud/hud_strip.cpp, the AR9311s' in ui_lvgl/idle_scene.cpp
// and ui_lvgl/view.cpp (draw_status) - from these.
#include "system/gnd/radio.hpp"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <string>

namespace kestrel_ui {

// The idle screen's word under the wordmark: "HD" in the text colour, "Ready"
// in the accent.
struct IdleReady { const char* lead; const char* word; };
inline IdleReady idle_ready() { return {"HD", "Ready"}; }

// The lock screen: an aircraft is connected and its video is coming.
//
// "Acquiring" is not "no picture". On the way out of a link the video stops
// seconds before the aircraft is conceded gone, so "connected and no video"
// would raise the lock screen on every dropout. What separates the two is
// whether video worth the name has arrived from THIS connection (`seen`): once
// it has, a stall dims the HUD instead of blacking out a picture that is merely
// late. Not while the menu is up: both own the centre of the frame, and the
// menu is the one being looked at. After the video arrives the screen holds
// until 1.2 s after the connection and fades over the last 0.4 s, so it is not
// cut mid-animation.
class LockScreen {
public:
    static constexpr uint64_t kMinUs = 1200000, kFadeUs = 400000;
    struct View {
        bool acquiring = false, holding = false;
        float fade = 0;   // 1 while acquiring, to 0 over the hold's last 0.4 s
        bool on() const { return acquiring || holding; }
    };
    // connected: an aircraft is here (each engine's evidence); seen: video
    // worth the name since `since()`; live: the engine is past its first
    // picture ever (the VRX Pro's warp out of the idle loop takes that one;
    // true where there is none).
    View update(uint64_t now, bool connected, bool seen, bool menu_open, bool live) {
        edge(now, connected);
        View v;
        v.acquiring = connected && !seen && !menu_open && live;
        v.holding = connected && seen && !menu_open && now < until_ && live;
        v.fade = v.acquiring ? 1.0f : until_ > now ? std::min(1.0f, float(until_ - now) / float(kFadeUs)) : 0.0f;
        return v;
    }
    // Where the receiver counts no frames: seen once the video is reported
    // fresh (`video_us`, its last report) after this connection began.
    View update_reported(uint64_t now, bool connected, uint64_t video_us, bool menu_open) {
        edge(now, connected);
        if (connected && video_us >= since_ && now >= video_us && now - video_us < 2000000) seen_ = true;
        return update(now, connected, seen_, menu_open, true);
    }
    // When this connection began (0: none yet).
    uint64_t since() const { return since_; }
private:
    void edge(uint64_t now, bool connected) {
        if (connected && !connected_) { since_ = now; until_ = now + kMinUs; seen_ = false; }
        connected_ = connected;
    }
    bool connected_ = false, seen_ = false;
    uint64_t since_ = 0, until_ = 0;
};

inline const char* lock_heading() { return "ACQUIRING VIDEO"; }
// The lock screen's second line: which stage the link is actually in. A stall
// is worth seeing - stuck on SEARCHING and stuck on WAITING FOR KEYFRAME are
// different problems. linked: the radio's link is up; mhz its channel (0: not
// known); asked: the video stream has been asked of the air unit (where the
// receiver cannot tell, true); telemetry: the flight controller's arrives
// (fresh, 3 s).
inline std::string lock_stage(bool linked, int mhz, bool asked, bool telemetry) {
    if (!linked && !telemetry) return "SEARCHING";
    if (linked && !asked) return mhz > 0 ? "LINK " + std::to_string(mhz) + " MHz" : std::string("LINK UP");
    if (!telemetry) return "HANDSHAKE";
    return "WAITING FOR KEYFRAME";
}

// The pairing window (gnd::BindState) in words: a headline and the line under
// it; both empty when there is none. Shown whatever else is up: its results
// (BOUND, ALREADY LINKED) come with a link.
struct BindText { std::string head, sub; };
inline BindText bind_text(int state, int secs_left, unsigned peer) {
    char b[48];
    switch (state) {
    case gnd::BIND_RUNNING:
        std::snprintf(b, sizeof b, "BINDING   %ds", secs_left);
        return {b, "Push the bind button on the air unit  -  bind again to cancel"};
    case gnd::BIND_OK:
        std::snprintf(b, sizeof b, "%02X:%02X:%02X:%02X   saved", (peer >> 24) & 0xFF, (peer >> 16) & 0xFF,
                      (peer >> 8) & 0xFF, peer & 0xFF);
        return {"BOUND", b};
    // Not a failure: the radio started hearing an air unit, so the window had
    // nothing left to look for.
    case gnd::BIND_LINKED: return {"ALREADY LINKED", "an air unit is already connected"};
    case gnd::BIND_FAILED: return {"NO AIR UNIT FOUND", "Push the bind button on the air unit"};
    default: return {};
    }
}

// The clock: 24-hour pads the hour ("09:11"), 12-hour does not ("9:11 AM") -
// the convention each is read with.
inline std::string clock_text(const std::tm& t, bool h24) {
    char b[16];
    if (h24) std::snprintf(b, sizeof b, "%02d:%02d", t.tm_hour, t.tm_min);
    else std::snprintf(b, sizeof b, "%d:%02d %s", t.tm_hour % 12 ? t.tm_hour % 12 : 12, t.tm_min, t.tm_hour < 12 ? "AM" : "PM");
    return b;
}

} // namespace kestrel_ui
