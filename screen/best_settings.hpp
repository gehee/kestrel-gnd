#pragma once
// DISPLAY > Best Settings: which camera mode, screen mode, radio link profile
// and Frame Mode suit what the pilot wants - the lowest latency, the smoothest
// picture or the best one - on this air unit, this receiver and this screen.
// Every camera mode the air unit offers is paired with every screen mode this
// screen shows, and the pairs ranked: no list of products, so a new air unit
// or screen needs nothing here. Pure: no settings, no hardware. The flow that
// applies a pick is screen/best_flow.hpp; docs/best-settings.md.
//
// The latency shown is light to screen (light_ms). What is measured and kept is
// the goggle's own figure, a picture's capture to its place on the screen (HUD >
// latency), which is some ms less. It is an estimate until it has been measured, and moved by what the receiver measures now, so that the
// parts no table knows (this air unit's encoder, this receiver's decoder) are
// in it.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "display/screen_profile.hpp"   // in_step

namespace screen::best {

// Three goals, worked out from what there is, and the pilot's own preset for
// the air unit (Preset).
enum Goal { kLowLatency = 0, kSmooth = 1, kQuality = 2, kMine = 3 };
constexpr int kGoals = 3, kChoices = 4, kNoGoal = -1;
inline const char* goal_label(int g) {
    return g == kLowLatency ? "LOW LATENCY" : g == kSmooth ? "SMOOTH" : g == kQuality ? "QUALITY" : "CUSTOM";
}

// What a goal is for, on the card's foot.
inline const char* goal_about(int g) {
    return g == kLowLatency ? "The quickest picture, at the smallest size." : g == kSmooth ? "Evenly spaced pictures at the highest rate and size."
         : g == kQuality ? "60 pictures a second, each with more light and detail." : "Your own settings, kept for this air unit.";
}

// RADIO > Radio Priority's values (STEADY, BALANCED, BITRATE), and Frame Mode's (base/frame_mode.hpp).
enum { kLinkLowLatency = 0, kLinkBalanced = 1, kLinkQuality = 2 };
enum { kSplit = 0, kWhole = 1, kWholeDecode = 2, kEarly = 3 };
constexpr int kLeave = -1;   // not ours to change here

struct CameraMode {
    int index = -1;          // its place in VIDEO > Video Mode's list
    int lines = 0;           // 720, 864 or 1080: the size's class
    int fps = 0;
    int fov = 0;             // percent of the sensor's width, 0 not said
    bool wide = true;        // 16:9 (else 4:3)
    std::string label() const { return std::to_string(lines) + "p @ " + std::to_string(fps) + " fps"; }
    // As VIDEO reads it: at 4:3 the share of what 4:3 could take of the sensor.
    int view() const { return std::min(100, wide ? fov : (fov * 4 + 2) / 3); }
};

struct ScreenMode {
    std::string key;         // Screen Mode's key
    int w = 0, h = 0, hz = 0;
    bool native = true;      // not converted by the screen to another refresh
    std::string label() const { return std::to_string(h) + "p @ " + std::to_string(hz) + " Hz"; }
};

// The pilot's own settings for one air unit, by what they are rather than by
// their place in a list, which another version may change. The screen mode is
// kept for each screen; "" where this one has none yet.
struct Preset {
    int lines = 0, fps = 0;
    bool wide = true;
    int link = kLeave, kbps = kLeave;
    std::string screen;
    std::string text() const {   // the air unit's part
        return std::to_string(lines) + " " + std::to_string(fps) + " " + (wide ? "1 " : "0 ") + std::to_string(link) + " " + std::to_string(kbps);
    }
    static std::optional<Preset> parse(const std::string& s) {
        Preset p;
        int wide = 1;
        if (std::sscanf(s.c_str(), "%d %d %d %d %d", &p.lines, &p.fps, &wide, &p.link, &p.kbps) != 5 || p.lines <= 0 || p.fps <= 0 ||
            p.link < kLeave || p.link > kLinkQuality || p.kbps < kLeave)
            return {};
        p.wide = wide != 0;
        return p;
    }
};

// What some settings were measured to do with this air unit (pick_key).
struct Result {
    std::string key;
    float p50 = 0, p99 = 0;   // the HUD's figures (light_ms)
};
constexpr size_t kResults = 12;   // the last ones kept
inline void add_result(std::vector<Result>& v, const Result& r) {
    v.erase(std::remove_if(v.begin(), v.end(), [&](const Result& x) { return x.key == r.key; }), v.end());
    v.push_back(r);
    if (v.size() > kResults) v.erase(v.begin());
}
inline std::string results_text(const std::vector<Result>& v) {
    std::string s;
    for (const Result& r : v) {
        char b[48];
        std::snprintf(b, sizeof(b), " %.1f %.1f", r.p50, r.p99);
        s += (s.empty() ? "" : " ") + r.key + b;
    }
    return s;
}
inline std::vector<Result> parse_results(const std::string& s) {
    std::vector<Result> v;
    std::istringstream in(s);
    Result r;
    while (in >> r.key >> r.p50 >> r.p99) if (r.p50 > 0 && r.p99 >= r.p50) add_result(v, r);
    return v;
}

// What there is to pick from, and what runs now.
struct Facts {
    std::vector<CameraMode> cameras;   // those the air unit offers (none: not linked, or not said yet)
    std::vector<ScreenMode> screens;   // those this screen shows
    int camera_now = -1;               // the camera mode's index
    std::string screen_now;            // the screen mode's key, as it runs
    bool can_sync = false;             // the camera can be held to the screen, or the screen to the camera
    int link_now = kLeave;             // Radio Priority; kLeave where the radio has none (stock firmware)
    int frame_now = kLeave;            // Frame Mode; kLeave where the receiver has none
    bool early = false;                // this receiver has EARLY FRAME
    int max_mcs = -1;                  // the pilot's own caps: -1 none
    int max_bw_mhz = 0;                // 0 none
    int kbps_now = kLeave;             // Max Bitrate: 0 AUTO; kLeave where the air unit does not take it
    float latency_ms = -1;             // the HUD's, measured now, -1 not known
    std::optional<float> latency_held; // how far from the model it was, held (Flow): used in its place
    bool calibrated = false;
    std::string unit;                  // the air unit's name
    // What is kept (screen/best_store.hpp).
    int goal_saved = kNoGoal;          // the goal kept last with this air unit, else with any
    unsigned unit_id = 0;              // which air unit: its radio's MAC, 0 not known
    int unit_goal = kNoGoal;           // its own goal, kNoGoal none kept
    std::optional<Preset> preset;      // its CUSTOM
    std::vector<Result> measured;
    unsigned unit_last = 0;            // the air unit whose settings are on
    bool last_chose = false;           // ... and that one had a goal kept
};

// The size class a camera mode's or a screen's height is in.
inline int size_class(int h) { return h >= 1000 ? 1080 : h >= 800 ? 864 : 720; }

inline const CameraMode* camera_of(const Facts& f, int index) {
    for (const CameraMode& c : f.cameras) if (c.index == index) return &c;
    return nullptr;
}
inline const ScreenMode* screen_of(const Facts& f, const std::string& key) {
    for (const ScreenMode& s : f.screens) if (s.key == key) return &s;
    return nullptr;
}

inline bool pair_in_step(const CameraMode& c, const ScreenMode& s) { return s.native && display::in_step(s.hz, c.fps); }

// Light to screen from the HUD's figure, ms. That one starts as the camera
// captures the picture: before it a change in front of the camera waits half a
// camera frame on average, and after it the screen takes a moment to light. On
// a glass-to-glass rig (2026-12-28: a Lite+, a VRX Pro, 30 runs of 50 flashes)
// the rest was 2.5 ms, at every rate. Without it 60 fps looked as quick as 100
// and is 6 ms slower.
inline float light_ms(const CameraMode& c, float hud_ms) { return hud_ms + 500.0f / float(std::max(1, c.fps)) + 2.5f; }

// Capture to screen as the HUD has it, ms, before it is moved by a measurement.
// Fitted to those runs through light_ms: within some 2 ms of each (3 at 50
// fps). In step or not is no difference: 100 fps on 120 Hz took as long as on
// 100 (it is less even, not later). SPLIT took 3.5 to 5.6 ms off. FULL DECODE's
// part is a guess, and only ever used to move from.
inline float latency_model(const CameraMode& c, const ScreenMode& s, int frame) {
    const float cam = 1000.0f / float(std::max(1, c.fps)), scr = 1000.0f / float(std::max(1, s.hz));
    const float size = float(c.lines) / 1080.0f;
    float ms = 11.0f + 0.46f * cam + 0.32f * scr + 3.1f * size * size;
    if (frame == kSplit) ms -= std::min(0.44f * cam, 5.0f);
    // The same rig, 2026-12-29, 150 flashes each way: 3.3 ms at 864p120, 1.9 at
    // 720p100 and 2.4 at 1080p100 (each +-0.4). 1080p120 is not measured.
    if (frame == kEarly && c.fps >= 100) ms -= c.fps >= 120 ? 3.3f : 2.1f;
    if (frame == kWholeDecode) ms += 0.3f * cam;
    return ms;
}

// How far what the receiver measures now is from the model.
inline float latency_offset(const Facts& f) {
    if (f.latency_held) return *f.latency_held;
    const CameraMode* c = camera_of(f, f.camera_now);
    const ScreenMode* s = screen_of(f, f.screen_now);
    if (!c || !s || f.latency_ms <= 0) return 0;
    return std::clamp(f.latency_ms - latency_model(*c, *s, f.frame_now), -10.0f, 40.0f);
}

// The radio's rate at the most it may use, Mbps; 0 not known. Measured with
// Open8030: MCS 8 and 10 at 40 MHz, 10 at 20 MHz. Narrower goes with the width.
inline float link_mbps(const Facts& f, int link) {
    if (link < 0) return 0;                       // stock firmware: its own rules
    const int profile = link == kLinkQuality ? 10 : 8;
    const int mcs = f.max_mcs >= 0 ? std::min(profile, f.max_mcs) : profile;
    if (mcs != 8 && mcs != 10) return 0;          // no measured rate for it
    const int bw = f.max_bw_mhz > 0 ? std::min(f.max_bw_mhz, 40) : 40;
    if (bw == 40) return mcs == 10 ? 44.9f : 34.5f;
    return (mcs == 10 ? 31.3f : 24.0f) * float(bw) / 20.0f;
}
// The most video that is of it: the air unit codes for 70% x 82% of the rate,
// 40 Mbps at most (kestrel-air's radio_tgt_bitrate), under Max Bitrate (kbps).
inline float video_mbps(const Facts& f, int link, int kbps) {
    float v = std::min(40.0f, link_mbps(f, link) * 0.70f * 0.82f);
    if (kbps > 0 && v > 0) v = std::min(v, float(kbps) / 1000.0f);
    return v;
}

struct Pick {
    bool valid = false;
    CameraMode camera;
    ScreenMode screen;
    int link = kLeave, frame = kLeave, kbps = kLeave;
    bool in_step = false;
    float latency_ms = 0;      // light to screen, estimated
    float mbps = 0;            // 0 not known
};

inline int goal_link(const Facts& f, int goal) {
    if (f.link_now == kLeave) return kLeave;
    return goal == kLowLatency ? kLinkLowLatency : goal == kQuality ? kLinkQuality : kLinkBalanced;
}
// Whole pictures always: SPLIT is some ms sooner but not flyable. It stays the
// pilot's own choice. EARLY FRAME with the radio's lowest latency, so with LOW
// LATENCY, and with what is CUSTOM made of it.
inline int frame_for(const Facts& f, int link) {
    return f.frame_now == kLeave ? kLeave : f.early && link == kLinkLowLatency ? kEarly : kWhole;
}
// Max Bitrate AUTO for every goal: a cap is CUSTOM's.
inline int goal_kbps(const Facts& f) { return f.kbps_now == kLeave ? kLeave : 0; }
// Quality's rate: each picture exposed longer than at 100 or 120, so less
// noise in low light, and more of the bitrate for each.
constexpr int kQualityFps = 60;

inline Pick make_pick(const Facts& f, const CameraMode& c, const ScreenMode& s, int link, int frame, int kbps) {
    Pick p;
    p.valid = true;
    p.camera = c;
    p.screen = s;
    p.link = link;
    p.frame = frame;
    p.kbps = kbps;
    p.in_step = pair_in_step(c, s);
    p.latency_ms = light_ms(c, std::max(5.0f, latency_model(c, s, frame) + latency_offset(f)));
    p.mbps = video_mbps(f, link, kbps);
    return p;
}

// a better than b for the goal. In step first, whatever the goal; then Low
// Latency takes the smallest picture at the highest rate, Smooth the largest:
// a larger one than the screen too, which is shrunk to it.
inline bool better(const Facts& f, int goal, const Pick& a, const Pick& b) {
    // What of the picture the screen can show, and how wide it is.
    auto shown = [](const Pick& p) { return std::min(size_class(p.camera.lines), size_class(p.screen.h)); };
    auto fov = [](const Pick& p) { return p.camera.fov > 0 ? p.camera.fov : 100; };
    auto lat = [](const Pick& p) { return int(std::lround(p.latency_ms * 2)); };   // half a ms is no difference
    std::vector<int> x, y;
    for (int i = 0; i < 2; i++) {
        const Pick& p = i ? b : a;
        std::vector<int>& v = i ? y : x;
        if (goal == kLowLatency) v = {p.in_step, p.camera.fps, -size_class(p.camera.lines), fov(p), -lat(p)};
        else if (goal == kSmooth) v = {p.in_step, p.camera.fps, shown(p), size_class(p.camera.lines), fov(p), -lat(p)};
        else v = {p.in_step, -std::abs(p.camera.fps - kQualityFps), shown(p), size_class(p.camera.lines), fov(p), -lat(p)};
        // Then the larger screen mode (the HUD is sharper on it), then what
        // runs already: nothing changed for nothing.
        v.push_back(size_class(p.screen.h));
        v.push_back(p.screen.hz);
        v.push_back(p.screen.key == f.screen_now);
        v.push_back(p.camera.index == f.camera_now);
    }
    return x > y;
}

// The goal's pick; not valid with nothing to pick from. The picture keeps the
// shape it has (Aspect Ratio is the pilot's).
inline Pick pick(const Facts& f, int goal) {
    const CameraMode* now = camera_of(f, f.camera_now);
    const bool wide = !now || now->wide;
    Pick best;
    for (const CameraMode& c : f.cameras) {
        if (c.wide != wide || c.fps <= 0) continue;
        for (const ScreenMode& s : f.screens) {
            if (s.hz <= 0) continue;
            const Pick p = make_pick(f, c, s, goal_link(f, goal), frame_for(f, goal_link(f, goal)), goal_kbps(f));
            if (!best.valid || better(f, goal, p, best)) best = p;
        }
    }
    return best;
}

// The pilot's preset; not valid with none, or where the air unit offers its
// camera mode no more. A screen it was not kept with: the mode that suits its
// camera mode.
inline Pick preset_pick(const Facts& f) {
    if (!f.preset) return {};
    const Preset& m = *f.preset;
    for (const CameraMode& c : f.cameras) {
        if (c.lines != m.lines || c.fps != m.fps || c.wide != m.wide) continue;
        const int link = f.link_now == kLeave ? kLeave : m.link == kLeave ? int(kLinkBalanced) : m.link;
        const int kbps = f.kbps_now == kLeave ? kLeave : std::max(0, m.kbps);
        if (const ScreenMode* s = screen_of(f, m.screen)) return make_pick(f, c, *s, link, frame_for(f, link), kbps);
        Pick best;
        for (const ScreenMode& s : f.screens) {
            if (s.hz <= 0) continue;
            const Pick p = make_pick(f, c, s, link, frame_for(f, link), kbps);
            if (!best.valid || better(f, kSmooth, p, best)) best = p;
        }
        return best;
    }
    return {};
}
inline Preset preset_of(const Pick& p) {
    return {p.camera.lines, p.camera.fps, p.camera.wide, p.link, p.kbps, p.screen.key};
}
// The settings a measurement was made with, in one word.
inline std::string pick_key(const Pick& p) {
    return std::to_string(p.camera.lines) + "@" + std::to_string(p.camera.fps) + (p.camera.wide ? "" : "/4:3") + "|" + p.screen.key +
           "|" + std::to_string(p.link) + "|" + std::to_string(p.frame) + "|" + std::to_string(p.kbps);
}
inline const Result* measured_of(const Facts& f, const Pick& p) {
    if (!p.valid) return nullptr;
    const std::string key = pick_key(p);
    for (const Result& r : f.measured) if (r.key == key) return &r;
    return nullptr;
}

// What runs now, as a pick; not valid while the camera or the screen mode is
// not one of the lists'.
inline Pick current(const Facts& f) {
    const CameraMode* c = camera_of(f, f.camera_now);
    const ScreenMode* s = screen_of(f, f.screen_now);
    if (!c || !s) return {};
    return make_pick(f, *c, *s, f.link_now, f.frame_now, f.kbps_now);
}
inline bool same(const Pick& a, const Pick& b) {
    return a.valid && b.valid && a.camera.index == b.camera.index && a.screen.key == b.screen.key && a.link == b.link &&
           a.frame == b.frame && a.kbps == b.kbps;
}

// The camera and the screen are out of step and need not be: some pair here
// runs in step. What the HUD's sign and the row's warning are for - not for
// settings that run in step but are not the first choice, nor for a screen
// that has nothing better.
inline bool out_of_step(const Facts& f) {
    const Pick now = current(f);
    if (!now.valid || now.in_step) return false;
    return pick(f, kSmooth).in_step;
}

}  // namespace screen::best
