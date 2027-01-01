#pragma once
// The words of an AR picture and the panels they stand on: the race, a game's figure, the laps, the numbers over the
// gates, home. Laid out once for the receivers that have AR, each with a painter of its own: the VRX Pro's canvas
// (hud/osd_ar.cpp) and the DJI Goggles 3's (app/goggles_ar.cpp).
//
// A painter P has, in screen pixels from the top left, y of a word its baseline, align 0 from x, 1 centred, 2 up to it:
//   fill(x, y, w, h, colour, alpha)   frame(x, y, w, h, thickness, colour, alpha)   text(s, x, y, size, align, colour, alpha)
//   text_fx(the same, glow, how much)   text_w(s, size)
//   world(on): what follows stands at a place in the world, and moves with every picture
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <string>

#include "ar/session.hpp"
#include "hud/ar_view.hpp"
#include "ui/hud_theme.hpp"

namespace ar_words {

inline std::string upper(std::string s) {
    for (char& c : s) c = (char)std::toupper((unsigned char)c);
    return s;
}
// What is missing, or waited for, by the name of what is on.
inline const char* name_on(bool area, bool gates, const char* game, bool signal, bool home) {
    return area ? "PLAY AREA" : game && *game ? game : gates ? "AR GATES" : signal ? "SIGNAL MAP" : home ? "HOME POINT" : "AR";
}

// What else is on the screen where the race's card goes.
struct Summary { bool stats = false, tricks = false; };   // Betaflight's STATS page; the tricks' card

// left, top: the picture's corner on the screen; its size there is a.w x a.h. scale: DISPLAY > UI Scaling.
template <class P>
void paint(P& p, const ArView& a, const HudTheme& th, float left, float top, float scale, const Summary& card) {
    const bool armed = a.armed, gates_on = a.gates;
    const int pw = a.w, ph = a.h;
    const float sx = (float)pw / (float)a.lens_w, sy = (float)ph / (float)a.lens_h;

    // The next two gates' numbers, on plates of the theme's ground.
    p.world(true);
    for (const ar::Plate& n : a.scene.plates) {
        const float x = left + n.x * sx, y = top + n.y * sy, s = n.size * sy;
        const float c[3] = { n.colour.r, n.colour.g, n.colour.b };
        p.fill(x - s * 0.5f, y - s * 0.5f, s, s, th.ground, 0.78f * n.alpha);
        p.text(std::to_string(n.number).c_str(), x, y + s * 0.3f, s * 0.8f, 1, c, n.alpha);
    }
    p.world(false);

    if (a.patches) {
        const float s = a.lens_h * 0.11f, y0 = a.lens_h * 0.6f, gap = s * 0.5f;
        const float x0 = a.lens_w * 0.5f - 2 * s - 1.5f * gap;
        for (int k = 0; k < 4; k++) {
            const std::string n = std::to_string(k + 1);
            p.text(n.c_str(), left + (x0 + k * (s + gap) + s / 2) * sx, top + (y0 + s * 1.45f) * sy, 40.0f * sy, 1, th.text, 1.0f);
        }
    }

    // The race, top centre under the strip: the lap and its time with how it goes against
    // the best (green ahead, amber behind - fixed colours, as the canopy's warnings), then
    // the course, the best, the next gate and how far.
    const ar::RaceText& r = a.scene.race;
    const float u = (float)ph / 1080.0f * scale;
    const float cx = left + pw * 0.5f;
    // Something missing, or the quad being learned: said with a course out, and without one on
    // the ground where the strip does not say it already (AR Gates left on is no reason to have it in every flight's picture).
    struct Panel { float x0 = 0, y0 = 0, x1 = 0, y1 = 0; } panels[5];   // where they are drawn, for home's text
    const bool missing = !r.need.empty(), learning = !missing && r.learning >= 0;
    const ar::GameText& game = a.scene.game;
    static const float kAhead[3] = { 0.35f, 1.0f, 0.45f }, kBehind[3] = { 1.0f, 0.72f, 0.15f }, kOver[3] = { 1.0f, 0.35f, 0.28f };
    if (game.show && !missing && !learning) {   // a game: its figure, the rest under it, the time left
        const char* sub = r.no_heading ? "NO HEADING YET: FLY FORWARD A FEW SECONDS" : game.sub;
        const bool warn = game.warn || r.no_heading;
        const float y0 = top + 120.0f * u, w = std::max(300.0f * u, std::max(p.text_w(game.title, 46.0f * u), p.text_w(sub, 18.0f * u)) + 64.0f * u);
        panels[0] = { cx - w * 0.5f, y0, cx + w * 0.5f, y0 + 86.0f * u };
        p.fill(cx - w * 0.5f, y0, w, 86.0f * u, th.ground, a.plate);
        p.text(game.title, cx, y0 + 48.0f * u, 46.0f * u, 1, warn && !r.no_heading ? kBehind : th.text, 1.0f);
        p.text(sub, cx, y0 + 74.0f * u, 18.0f * u, 1, warn ? kBehind : th.quiet, 0.95f);
        if (game.bar >= 0) {
            p.fill(cx - w * 0.5f, y0 + 82.0f * u, w, 4.0f * u, th.quiet, 0.35f);
            p.fill(cx - w * 0.5f, y0 + 82.0f * u, w * std::min(1.0f, game.bar), 4.0f * u, game.bar < 0.25f ? kBehind : th.accent, 1.0f);
        }
    } else if ((r.show || game.show || ((missing || learning) && !armed && !a.said)) && !r.summary.show) {
        char lap[48], sub[128], delta[16] = "";
        if (r.recording) {
            std::snprintf(lap, sizeof(lap), "RECORDING");
            std::snprintf(sub, sizeof(sub), "%d %s    HOLD TO FINISH", r.gates, r.gates == 1 ? "GATE" : "GATES");
            if (missing) std::snprintf(sub, sizeof(sub), "%s", r.need.c_str());
        } else if (missing) {
            std::snprintf(lap, sizeof(lap), "NO %s", name_on(a.making, gates_on, a.game_name.c_str(), a.signal, a.home));
            std::snprintf(sub, sizeof(sub), "%s", r.need.c_str());
        } else if (learning) {
            std::snprintf(lap, sizeof(lap), "LEARNING THIS QUAD  %d%%", r.learning);
            if (gates_on && !a.making) std::snprintf(sub, sizeof(sub), "FLY AND TURN FOR A MINUTE: GATES AND LAPS START BY THEMSELVES");
            else if (a.room_m >= 0 && a.by_picture) std::snprintf(sub, sizeof(sub), "FLY AND LOOK LEFT AND RIGHT: %s STARTS BY ITSELF", name_on(false, false, a.game_name.c_str(), a.signal, a.home));
            else std::snprintf(sub, sizeof(sub), "FLY AND TURN FOR A MINUTE: %s STARTS BY ITSELF", name_on(a.making, false, a.game_name.c_str(), a.signal, a.home));
        } else {
            if (r.in_lap) std::snprintf(lap, sizeof(lap), "LAP %d   %s", r.lap, ar::format_time(r.lap_s).c_str());
            else std::snprintf(lap, sizeof(lap), "GATE 1 TO START");
            if (r.in_lap && r.has_delta)   // U+2212 minus
                std::snprintf(delta, sizeof(delta), "%s%.2f", r.delta_s < 0 ? "\xE2\x88\x92" : "+", std::fabs(r.delta_s));
            const std::string name = r.course.empty() ? std::string() : ar_words::upper(r.course) + "    ";
            if (r.dist_m < 0) std::snprintf(sub, sizeof(sub), "%sNO GPS", name.c_str());
            else if (r.no_heading) std::snprintf(sub, sizeof(sub), "%sNO HEADING YET: FLY FORWARD A FEW SECONDS", name.c_str());
            else std::snprintf(sub, sizeof(sub), "%sBEST %s    GATE %d/%d  %.0f M", name.c_str(),
                               r.best_s > 0 ? ar::format_time(r.best_s).c_str() : "--.--", r.gate, r.gates, r.dist_m);
        }
        const float y0 = top + 120.0f * u;
        const float wl = p.text_w(lap, 46.0f * u), wd = delta[0] ? p.text_w(delta, 30.0f * u) + 18.0f * u : 0.0f;
        const float w = std::max(wl + wd, p.text_w(sub, 18.0f * u)) + 64.0f * u;
        panels[0] = { cx - w * 0.5f, y0, cx + w * 0.5f, y0 + 86.0f * u };
        p.fill(cx - w * 0.5f, y0, w, 86.0f * u, th.ground, a.plate);
        p.text(lap, cx - wd * 0.5f, y0 + 48.0f * u, 46.0f * u, 1, th.text, 1.0f);
        if (delta[0])
            p.text(delta, cx - wd * 0.5f + wl * 0.5f + 18.0f * u, y0 + 46.0f * u, 30.0f * u, 0,
                    r.delta_s < 0 ? kAhead : kBehind, 1.0f);
        const bool warn = missing || (!r.recording && !learning && (r.dist_m < 0 || r.no_heading));
        p.text(sub, cx, y0 + 76.0f * u, 18.0f * u, 1, warn ? kBehind : th.quiet, 0.95f);
    }
    // The lap counter, top right: the lap being flown (or how many are done), a block for
    // each lap of this flight - the best in the accent, as the HUD's meters - and the last.
    if (r.show && !r.recording && !r.summary.show && (r.in_lap || !r.laps.empty())) {
        const float w = 250.0f * u, h = 86.0f * u;
        const float x1 = left + pw - 48.0f * u, x0 = x1 - w, y0 = top + 120.0f * u;
        panels[1] = { x0, y0, x1, y0 + h };
        p.fill(x0, y0, w, h, th.ground, 0.62f);
        p.fill(x0 + 14.0f * u, y0, w - 28.0f * u, 3.0f * u, th.accent, 0.9f);
        char b[32];
        p.text("LAP", x0 + 22.0f * u, y0 + 30.0f * u, 18.0f * u, 0, th.quiet, 0.95f);
        std::snprintf(b, sizeof(b), "%d", r.in_lap ? r.lap : (int)r.laps.size());
        p.text(b, x0 + 22.0f * u, y0 + 76.0f * u, 50.0f * u, 0, th.text, 1.0f);
        const int n = (int)r.laps.size();
        if (n) {
            std::snprintf(b, sizeof(b), "%d DONE", n);
            p.text(b, x1 - 22.0f * u, y0 + 30.0f * u, 18.0f * u, 2, th.quiet, 0.95f);
            const int best = (int)(std::min_element(r.laps.begin(), r.laps.end()) - r.laps.begin());
            const int shown = std::min(n, 10);
            const float bw = 12.0f * u, gap = 4.0f * u;
            for (int k = 0; k < shown; k++) {
                const int i = n - shown + k;
                const float bx = x1 - 22.0f * u - (shown - k) * (bw + gap) + gap;
                p.fill(bx, y0 + 42.0f * u, bw, 12.0f * u, i == best ? th.accent : th.quiet, i == best ? 1.0f : 0.7f);
            }
            std::snprintf(b, sizeof(b), "LAST %s", ar::format_time(r.laps.back()).c_str());
            p.text(b, x1 - 22.0f * u, y0 + 76.0f * u, 18.0f * u, 2, th.text, 0.95f);
        }
    }

    // Landed: the flight's race on a card - under the tricks' card when that one is up, at
    // the top while Betaflight's STATS page is - the best lap (NEW BEST if it beat the
    // course's before this flight), the laps, the average, the last, the time in all, and a
    // bar for each lap, as long as it took (the best in the accent).
    if (r.summary.show) {
        const ar::RaceText::Summary& m = r.summary;
        const float sn = (float)m.since;
        auto ramp = [](float x) { return x < 0 ? 0.0f : x > 1 ? 1.0f : x; };
        const float al = ramp(sn / 0.25f) * ramp(((float)ar::Session::kSummaryS - sn) / 0.6f);
        const float cw = 1180.0f * u, ch = 196.0f * u;
        const float x0 = cx - cw / 2;
        const bool stats = card.stats, tcard = card.tricks;
        const float tricks_y = stats ? top + 34.0f * u : top + ph * 0.30f - 75.0f * u;
        const float y0 = tcard ? tricks_y + 150.0f * u + 18.0f * u : stats ? top + 34.0f * u : top + ph * 0.30f - ch / 2;
        panels[2] = { x0, y0, x0 + cw, y0 + ch };
        p.fill(x0, y0, cw, ch, th.ground, 0.82f * al);
        p.frame(x0, y0, cw, ch, std::max(1.0f, 3.0f * u), th.accent, 0.55f * al);
        p.fill(x0 + 20.0f * u, y0, cw - 40.0f * u, 4.0f * u, th.accent, al);
        char b[96];
        std::snprintf(b, sizeof(b), "RACE%s%s", m.course.empty() ? "" : "  \xC2\xB7  ", ar_words::upper(m.course).c_str());
        p.text(b, x0 + 40.0f * u, y0 + 52.0f * u, 22.0f * u, 0, th.quiet, al);
        p.text("BEST LAP", x0 + 40.0f * u, y0 + 84.0f * u, 18.0f * u, 0, th.quiet, al);
        p.text_fx(ar::format_time(m.best).c_str(), x0 + 40.0f * u, y0 + 160.0f * u, 74.0f * u, 0, th.text, al,
                   th.accent, m.new_best ? ramp((sn - 0.8f) / 0.3f) : 0.0f);
        if (m.new_best && m.before > 0 && sn > 0.8f) {
            const float ba = al * ramp((sn - 0.8f) / 0.2f);
            p.fill(x0 + 330.0f * u, y0 + 104.0f * u, 168.0f * u, 46.0f * u, th.accent, ba);
            static const float kInk[3] = { 0.02f, 0.05f, 0.08f };
            p.text("NEW BEST", x0 + 414.0f * u, y0 + 136.0f * u, 24.0f * u, 1, kInk, ba);
        } else if (m.before > 0) {
            std::snprintf(b, sizeof(b), "BEST BEFORE %s", ar::format_time(m.before).c_str());
            p.text(b, x0 + 330.0f * u, y0 + 136.0f * u, 20.0f * u, 0, th.quiet, al * ramp((sn - 0.8f) / 0.2f));
        }
        // The figures, one after the other.
        const float fx = x0 + 560.0f * u;
        const char* label[4] = { "LAPS", "AVERAGE", "LAST", "TOTAL" };
        std::string val[4] = { std::to_string(m.laps.size()), ar::format_time(m.avg), ar::format_time(m.last),
                               ar::format_time(m.total) };
        for (int k = 0; k < 4; k++) {
            const float fa = al * ramp((sn - 0.35f - 0.18f * k) / 0.3f);
            p.text(label[k], fx + 150.0f * u * k, y0 + 52.0f * u, 19.0f * u, 0, th.quiet, fa);
            p.text_fx(val[k].c_str(), fx + 150.0f * u * k, y0 + 96.0f * u, 32.0f * u, 0, th.text, fa);
        }
        // The laps as bars, from the bottom up, as long as each took against the slowest.
        const int n = (int)m.laps.size(), shown = std::min(n, 24);
        if (shown > 0) {
            double hi = 0, lo = 1e9;
            for (double l : m.laps) { hi = std::max(hi, l); lo = std::min(lo, l); }
            const int best = (int)(std::min_element(m.laps.begin(), m.laps.end()) - m.laps.begin());
            const float area = cw - (fx - x0) - 40.0f * u, gap = 6.0f * u;
            const float bw = std::min(34.0f * u, area / shown - gap), base = y0 + ch - 22.0f * u, full = 60.0f * u;
            for (int k = 0; k < shown; k++) {
                const int i = n - shown + k;
                const float rise = ramp((sn - 1.0f - 0.05f * k) / 0.25f);
                const double f0 = hi > lo ? 0.35 + 0.65 * (m.laps[i] - lo * 0.9) / (hi - lo * 0.9) : 1.0;
                const float bh = (float)std::min(1.0, f0) * full * rise;
                p.fill(fx + k * (bw + gap), base - bh, bw, bh, i == best ? th.accent : th.data, (i == best ? 1.0f : 0.75f) * al);
            }
        }
        // (moving: the wake at the end, after ar_mu_ is let go, keeps it drawn)
    }

    // Its heading being put right: whatever is on turns with it. Under the panels, over the ceiling.
    float under = panels[0].x1 > 0 ? panels[0].y1 : top + 120.0f * u;
    const bool waiting = r.waiting && !missing && !learning && !(panels[0].x1 > 0);   // (the panel says it itself)
    if ((r.turning || waiting) && !r.summary.show) {
        const char* say = waiting ? "NO HEADING YET: FLY FORWARD A FEW SECONDS" : "INACCURATE HEADING: FLY A BIT TO SETTLE IT";
        const float size = 26.0f * u, w = p.text_w(say, size) + 48.0f * u, h = 46.0f * u, y0 = under + (panels[0].x1 > 0 ? 8.0f * u : 0.0f);
        panels[4] = { cx - w * 0.5f, y0, cx + w * 0.5f, y0 + h };
        p.fill(cx - w * 0.5f, y0, w, h, th.ground, 0.72f);
        p.text(say, cx, y0 + 32.0f * u, size, 1, kBehind, 1.0f);
        under = y0 + h;
    }

    // The ceiling's figure, under the panels.
    if (a.scene.ceiling.text[0] && !r.summary.show) {
        const ar::CeilingText& c = a.scene.ceiling;
        const float size = (c.level == 2 ? 32.0f : 24.0f) * u, w = p.text_w(c.text, size);
        const float y = under + size + 14.0f * u;
        panels[3] = { cx - w * 0.5f, y - size, cx + w * 0.5f, y + 8.0f * u };
        p.text_fx(c.text, cx, y, size, 1, c.level == 2 ? kOver : c.level ? kBehind : th.text, 1.0f);
    }

    // The mini-map's words: north, how far its edge is, and once the video is gone where the
    // quad was last seen.
    if (a.scene.map.show) {
        const ar::MapText& t = a.scene.map;
        const float x0 = left + a.map_x, y0 = top + a.map_y, s = a.map_size;
        p.text_fx("N", x0 + s * 0.5f, y0 + 22.0f * u, 18.0f * u, 1, th.text, 0.95f);
        p.text_fx(t.range, x0 + s - 8.0f * u, y0 + s - 9.0f * u, 16.0f * u, 2, th.text, 0.95f);
        if (t.line[0]) p.text_fx(t.line, x0, y0 + s + 34.0f * u, 26.0f * u, 0, kBehind, 1.0f);
    }

    // The ghost's and the rabbit's names, with the gap.
    p.world(true);
    for (int i = 0; i < a.scene.labels; i++) {
        const ar::Label& t = a.scene.label[i];
        const float c[3] = { t.colour.r, t.colour.g, t.colour.b };
        p.text_fx(t.text, left + t.x * sx, top + t.y * sy, t.size * u, 1, c, t.alpha);
    }

    // Home's distance, over its post or by its arrow; under the race's panels where it would
    // run into one.
    if (a.scene.home.show) {
        const ar::HomeText& h = a.scene.home;
        const float k = (float)ph / 1080.0f, x = left + h.x * sx;
        float y = top + h.y * sy;
        char b[32];
        std::snprintf(b, sizeof(b), h.none_in_fc ? "NO RESCUE HOME  %.0f M" : "HOME %.0f M", h.dist_m);
        const float w = p.text_w(b, 24.0f * k) + 20.0f * k, half = 18.0f * k, gap = 8.0f * k;
        for (const Panel& n : panels)
            if (n.x1 > n.x0 && x + w * 0.5f + gap > n.x0 && x - w * 0.5f - gap < n.x1 && y + half + gap > n.y0 && y - half - gap < n.y1)
                y = n.y1 + half + gap;
        p.fill(x - w * 0.5f, y - half, w, 2 * half, th.ground, 0.7f);
        const float amber[3] = { ar::kWarn.r, ar::kWarn.g, ar::kWarn.b };
        p.text(b, x, y + 9.0f * k, 24.0f * k, 1, h.none_in_fc ? amber : th.text, 1.0f);
    }

    p.world(false);
    // A lap's time, or what a switch or the menu just did: with or without a course.
    if (r.flash.empty() && game.show && game.flash[0])
        p.text_fx(game.flash, cx, top + ph * 0.34f, 54.0f * u, 1, game.good ? th.accent : th.text, 1.0f);
    if (!r.flash.empty())
        p.text(ar_words::upper(r.flash).c_str(), cx, top + ph * 0.34f, (r.flash.size() > 18 ? 40.0f : 60.0f) * u, 1,
                r.flash_best ? th.accent : th.text, 1.0f);
}

}  // namespace ar_words
