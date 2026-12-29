#pragma once
// The idle screen's wordmark and the octagon behind it, floating: where each
// is at a time (hud/hud_idle.cpp draws them). The VRX Pro's only: the AR9311s'
// idle screen is one still picture. In half screen heights, from the screen's
// centre, y up.
#include <algorithm>
#include <array>
#include <cmath>

namespace kestrel_ui::idle_float {

constexpr float kDim = 0.35f;          // the background's darkening, for the lime to read on its grass
constexpr float kRingAlpha = 0.55f;
constexpr float kInSeconds = 0.9f;     // from the boot splash's wordmark to this one's size

inline float ease(float t) { t = std::clamp(t, 0.0f, 1.0f); return t * t * (3.0f - 2.0f * t); }

struct Point { float x, y; };

struct Pose {
    float in = 1;                  // 0..1: how far the octagon and the darkening have come in
    float word_h = 0.976f;         // the wordmark image's height
    float word_x = 0, word_y = 0;  // its centre
    float ring_x = 0, ring_y = 0, ring_scale = 1;
    float yaw = 0, pitch = 0, roll = 0;   // the octagon's, in radians
};

// t: seconds since the idle screen came up. It starts as the boot splash left
// the wordmark (splash/splash.c), still, and the drift swells from there.
// Every period differs, so the two never move as one and no loop is seen.
inline Pose pose(float t) {
    auto wave = [t](float period, float phase) { return std::sin(t * 6.2831853f / period + phase); };
    const float in = ease(t / kInSeconds), a = ease(t / 3.0f);
    Pose p;
    p.in = in;
    p.word_h = 0.663f + (0.976f - 0.663f) * in;
    p.word_x = a * 0.0333f * wave(14, 0.4f);
    p.word_y = 0.08f + (0.052f - 0.08f) * in + a * 0.0333f * wave(9, 0);
    p.ring_x = a * -0.048f * wave(17, 0);
    p.ring_y = 0.074f - a * 0.037f * wave(13, 1);
    p.ring_scale = (0.8f + 0.2f * in) * (1.0f + a * 0.036f * wave(11, 0));
    p.yaw = a * 0.26f * wave(19, 0.6f);
    p.pitch = a * 0.18f * wave(15, 2);
    p.roll = a * 0.044f * wave(23, 0);
    return p;
}

// The octagon's corners at radius r (kOuter, kInner), flat side up, turned in
// depth as the pose says, about its own centre.
constexpr int kSides = 8;
constexpr float kOuter = 0.676f, kInner = 0.585f;
inline std::array<Point, kSides> ring(const Pose& p, float r) {
    std::array<Point, kSides> out;
    for (int i = 0; i < kSides; ++i) {
        const float at = (i + 0.5f) * 6.2831853f / kSides + p.roll;
        const float x = r * std::cos(at), y = r * std::sin(at);
        const float z = x * std::sin(p.yaw) + y * std::sin(p.pitch), near = 2.78f / (2.78f + z);
        out[size_t(i)] = {x * std::cos(p.yaw) * near, y * std::cos(p.pitch) * near};
    }
    return out;
}

}  // namespace kestrel_ui::idle_float
