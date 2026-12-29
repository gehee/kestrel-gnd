#pragma once

// The status icons on the left blade's ARM line - WiFi AP on, Debug on - as
// strokes in the 32-unit design box hud/vec_icons.cpp draws in. One shape for
// both engines: the VRX Pro rasterizes it with Cairo (hud/vec_icons.cpp), the
// AR9311 draws the same strokes as LVGL lines (ui_lvgl/hud_view.cpp).

#include <cmath>
#include <vector>

namespace canopy {

enum class StatusIcon { Wifi, Debug, OutOfStep };

struct IconPoint { float x, y; };
// A polyline of `width`, round-capped; one point is a dot that wide.
struct IconStroke { float width; bool closed; std::vector<IconPoint> points; };
// `ink` is the box the strokes cover, half a stroke included, as in
// vec_icons.cpp: the icon is sized and placed by it.
struct IconShape { float ink_x, ink_y, ink_w, ink_h; std::vector<IconStroke> strokes; };

// On the ARM line, in the blade's design units: an icon's ink height, and
// the space after each icon of the group.
constexpr float kStatusIconH = 12.0f, kStatusSp = 7.0f;

inline std::vector<IconPoint> icon_arc(float cx, float cy, float rx, float ry, float a0, float a1, int n) {
    std::vector<IconPoint> points;
    for (int i = 0; i <= n; ++i) {
        const float t = a0 + (a1 - a0) * float(i) / float(n);
        points.push_back({cx + rx * std::cos(t), cy + ry * std::sin(t)});
    }
    return points;
}

inline IconShape status_icon(StatusIcon which) {
    constexpr float pi = 3.14159265f;
    if (which == StatusIcon::Wifi) {
        // A source dot and two waves rising from it.
        return {5.4f, 9.6f, 21.2f, 16.8f, {
            {4.8f, false, {{16.0f, 24.0f}}},
            {2.8f, false, icon_arc(16.0f, 24.0f, 7.5f, 7.5f, -0.75f * pi, -0.25f * pi, 10)},
            {2.8f, false, icon_arc(16.0f, 24.0f, 13.0f, 13.0f, -0.75f * pi, -0.25f * pi, 16)},
        }};
    }
    if (which == StatusIcon::OutOfStep) {
        // A warning triangle with its mark: the camera and the screen out of step.
        return {3.6f, 4.6f, 24.8f, 22.8f, {
            {2.6f, true, {{16.0f, 6.2f}, {26.8f, 26.0f}, {5.2f, 26.0f}}},
            {2.8f, false, {{16.0f, 13.0f}, {16.0f, 18.6f}}},
            {3.2f, false, {{16.0f, 22.6f}}},
        }};
    }
    // A bug: a head, a body split down its back, three legs a side.
    std::vector<IconPoint> body = icon_arc(16.0f, 19.0f, 5.2f, 7.0f, 0.0f, 2.0f * pi, 24);
    body.pop_back();
    IconShape bug{4.7f, 6.2f, 22.6f, 21.9f, {
        {4.8f, false, {{16.0f, 8.6f}}},
        {2.4f, true, body},
        {1.6f, false, {{16.0f, 13.5f}, {16.0f, 24.5f}}},
    }};
    const IconPoint legs[3][2] = {{{11.2f, 15.0f}, {6.5f, 12.0f}}, {{10.8f, 19.5f}, {5.8f, 19.5f}}, {{11.2f, 24.0f}, {6.5f, 27.0f}}};
    for (const auto& leg : legs) {
        bug.strokes.push_back({2.2f, false, {leg[0], leg[1]}});
        bug.strokes.push_back({2.2f, false, {{32.0f - leg[0].x, leg[0].y}, {32.0f - leg[1].x, leg[1].y}}});
    }
    return bug;
}

}  // namespace canopy
