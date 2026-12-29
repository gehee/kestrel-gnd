#pragma once
// A question or a notice in a panel in the middle of the screen, over the
// picture and over the menu, that takes the keys while it shows: a screen
// mode on trial, Calibrate Screen's steps. Laid out here once (prompt_layout)
// as plain fills and strings, so the VRX Pro's GLES (hud/osd_prompt.cpp) and
// the AR9311's LVGL (ui_lvgl/view.cpp) draw the same panel.
#include "ui/hud_theme.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace kestrel_ui {

struct PromptKey {
    std::string key, does;   // "ENTER", "Keep"
    bool operator==(const PromptKey& o) const { return key == o.key && does == o.does; }
};

// A line of a list on the panel: a step and how it went ("PASS").
struct PromptItem {
    enum Tone { Waiting, Now, Good, Bad, Quiet };
    std::string label, mark;
    Tone tone = Waiting;
    bool operator==(const PromptItem& o) const { return label == o.label && mark == o.mark && tone == o.tone; }
};

}  // namespace kestrel_ui
#include "ui/best_card.hpp"   // Fusion: what Best Settings shows
#include "ui/image_view.hpp"  // ImageBar: what VIDEO > Image shows
namespace kestrel_ui {

struct Prompt {
    std::string title;               // the heading, small, in the accent; empty: no prompt
    std::string subject;             // what it is about, large (a mode); may be empty
    std::vector<std::string> lines;  // what to do, wrapped to the panel
    std::vector<PromptKey> keys;     // the keys it takes, along its foot
    std::string countdown;           // the seconds left ("21 s"), large, in amber
    std::string footer;              // what happens then, small and quiet
    std::vector<PromptItem> items;   // a list, under the countdown (the steps of a sequence)
    // At least this many lines, and room for a countdown, keys and a footer
    // even where there is none: the panel keeps its size through a sequence
    // of them (Calibrate Screen's), one panel whose words change. The room
    // not used is left at the bottom, not between the words.
    int min_lines = 0;
    // 0..1: a bar on its way across the picture, above the panel, and a mark in
    // each of its corners - a picture that stopped or went is seen at once
    // (Calibrate Screen's steps). Under 0: none.
    float sweep = -1;
    // Best Settings' card, in place of all of it but the keys.
    Fusion fusion{};
    // VIDEO > Image's bar, in place of all of it.
    ImageBar image{};
    bool empty() const { return title.empty(); }
    bool operator==(const Prompt& o) const {
        return title == o.title && subject == o.subject && lines == o.lines && keys == o.keys && countdown == o.countdown && footer == o.footer && items == o.items &&
               min_lines == o.min_lines && sweep == o.sweep && fusion == o.fusion && image == o.image;
    }
    bool operator!=(const Prompt& o) const { return !(*this == o); }
};

// Best Settings' prompt with its card moved on: p the flow's (screen/best_flow.hpp),
// empty once it closed, which fades what was shown.
struct CardPrompt {
    CardMotion motion;
    Prompt shown;
    const Prompt& frame(Prompt p, uint64_t now) {
        Fusion f = motion.frame(std::move(p.fusion), now);
        if (!p.empty()) shown = std::move(p);
        if (f.on) shown.fusion = std::move(f); else shown = {};
        return shown;
    }
    bool visible() const { return motion.visible(); }
    bool moving() const { return motion.moving(); }
};

// Prompt::sweep at a time: across in 2 s, over and over.
inline float sweep_at(uint64_t now_us) { return float(now_us % 2000000) / 2000000.0f; }

// A colour an op keeps: a theme's, or one mixed for the panel.
struct PromptRgb {
    float v[3] = {0, 0, 0};
    PromptRgb() = default;
    PromptRgb(const float* c) : v{c[0], c[1], c[2]} {}
    operator const float*() const { return v; }
};
inline PromptRgb prompt_mix(const float* a, const float* b, float t) {
    PromptRgb c;
    for (int i = 0; i < 3; i++) c.v[i] = a[i] + (b[i] - a[i]) * t;
    return c;
}

// One thing to draw: a fill (x, y, w, h, from the top left), a triangle
// (p: its corners' x and y, on whole pixels) or a string (its left, centre or
// right at x by align 0/1/2, its baseline at y, size pixels high).
struct PromptOp {
    bool text = false, tri = false;
    std::array<float, 6> p{};
    float x = 0, y = 0, w = 0, h = 0, size = 0;
    int align = 0;
    std::string s;
    PromptRgb rgb;
    float alpha = 1;
    bool operator==(const PromptOp& o) const {
        return text == o.text && tri == o.tri && p == o.p && x == o.x && y == o.y && w == o.w && h == o.h && size == o.size && align == o.align &&
               s == o.s && alpha == o.alpha && rgb.v[0] == o.rgb.v[0] && rgb.v[1] == o.rgb.v[1] && rgb.v[2] == o.rgb.v[2];
    }
};

// The panel centred on (cx, cy), u pixels to a 1080p pixel, no wider than
// max_w and no taller than max_h (smaller all over where it would be);
// measure(s, size) is the engine's width of a string.
template <class Measure>
std::vector<PromptOp> prompt_layout(const Prompt& p, float cx, float cy, float u, float max_w, float max_h,
                                    const HudTheme& T, Measure measure) {
    std::vector<PromptOp> ops;
    if (p.empty()) return ops;
    if (p.fusion.on) {
        const float u0 = max_h / 0.94f / 1080;   // a 1080p pixel of the picture, without UI Scaling
        return card_layout<PromptOp, PromptRgb>(p.fusion, p.keys, cx, cy, u0, max_w / 0.92f / u0, u / u0, T, measure);
    }
    if (p.image.on) {
        const float u0 = max_h / 0.94f / 1080;
        return image_layout<PromptOp, PromptRgb>(p.image, cx, cy, u0, max_w / 0.92f / u0, u / u0, T, measure);
    }
    // The picture, and its strip for the bar: the panel leaves room for it.
    const float sw = max_w / 0.92f, sh = max_h / 0.94f, u0 = sh / 1080, strip = 30 * u0;
    if (p.sweep >= 0) max_h = std::min(max_h, sh - 2 * (strip + 26 * u0));
    // Laid out again smaller where it would be taller than max_h.
    for (int pass = 0; pass < 3; pass++) {
        ops.clear();
        const float w = std::min(1000.0f * u, max_w), pad = 44 * u, inner = w - 2 * pad;
        const float f_title = 24 * u, f_subject = 44 * u, f_line = 26 * u, f_key = 26 * u, f_foot = 21 * u;
        const float f_item = 23 * u, item_h = 34 * u;
        const float line_h = 38 * u;

        // The lines wrapped at spaces to the panel.
        std::vector<std::string> wrapped;
        for (const std::string& line : p.lines) {
            std::string cur;
            size_t i = 0;
            while (i <= line.size()) {
                size_t sp = line.find(' ', i);
                if (sp == std::string::npos) sp = line.size();
                const std::string word = line.substr(i, sp - i);
                const std::string trial = cur.empty() ? word : cur + " " + word;
                if (!cur.empty() && measure(trial, f_line) > inner) {
                    wrapped.push_back(cur);
                    cur = word;
                } else cur = trial;
                i = sp + 1;
            }
            wrapped.push_back(cur);
        }

        const bool fixed = p.min_lines > 0;
        const size_t nlines = wrapped.size();
        const size_t spare = (size_t)std::max(0, p.min_lines - (int)nlines);
        float h = pad + f_title;
        if (!p.subject.empty()) h += 26 * u + f_subject;
        if (nlines) h += 22 * u + nlines * line_h - (line_h - f_line);
        else if (spare) h += 22 * u + f_line - line_h;
        h += spare * line_h;
        if (fixed || !p.countdown.empty()) h += 26 * u + f_subject;
        if (!p.items.empty()) h += 24 * u + p.items.size() * item_h;
        if (fixed || !p.keys.empty()) h += 40 * u + f_key;
        if (fixed || !p.footer.empty()) h += 22 * u + f_foot;
        h += pad;
        if (h > max_h && pass < 2) {
            u *= max_h / h;
            continue;
        }
        const float x = cx - w / 2, y0 = cy - h / 2;
        // Fills on whole pixels: LVGL draws whole pixels and GLES would blend
        // a fraction (the accent bar 2.67 px high at 720p), so both engines
        // are given the same edges.
        auto fill = [&](float fx, float fy, float fw, float fh, const float* c, float a) {
            PromptOp o; o.x = std::round(fx); o.y = std::round(fy);
            o.w = std::max(1.0f, std::round(fx + fw) - o.x); o.h = std::max(1.0f, std::round(fy + fh) - o.y);
            o.rgb = c; o.alpha = a; ops.push_back(o);
        };
        auto say = [&](const std::string& s, float sx, float sy, float size, int align, const float* c, float a) {
            PromptOp o; o.text = true; o.s = s; o.x = sx; o.y = sy; o.size = size; o.align = align; o.rgb = c; o.alpha = a;
            ops.push_back(o);
        };
        if (p.sweep >= 0) {
            const float l = cx - sw / 2, t = cy - sh / 2, r = l + sw, b = t + sh, len = 54 * u0, thick = 6 * u0;
            for (const float cy_ : {t, b - thick}) for (const float cx_ : {l, r - len}) fill(cx_, cy_, len, thick, T.text, 1);
            for (const float cy_ : {t, b - len}) for (const float cx_ : {l, r - thick}) fill(cx_, cy_, thick, len, T.text, 1);
            // In at the left edge, out at the right.
            const float sy = std::max(t + 12 * u0, y0 - 24 * u0 - strip), bar = 110 * u0, at = l - bar + p.sweep * (sw + bar);
            fill(l, sy, sw, strip, T.ground, 0.80f);
            const float from = std::max(l, at), to = std::min(r, at + bar);
            if (to - from >= 1) fill(from, sy, to - from, strip, T.accent, 1);
        }
        fill(x, y0, w, h, T.ground, 0.96f);
        fill(x, y0, w, 4 * u, T.accent, 1);
        float y = y0 + pad + f_title;
        say(p.title, cx, y, f_title, 1, T.accent, 1);
        if (!p.subject.empty()) {
            y += 26 * u + f_subject;
            say(p.subject, cx, y, f_subject, 1, T.text, 1);
        }
        if (nlines) {
            y += 22 * u + f_line;
            for (size_t i = 0; i < nlines; i++) {
                if (i) y += line_h;
                say(wrapped[i], cx, y, f_line, 1, T.text, 0.92f);
            }
        }
        if (fixed || !p.countdown.empty()) {
            y += 26 * u + f_subject;
            say(p.countdown, cx, y, f_subject, 1, T.warn, 1);
        }
        if (!p.items.empty()) {
            y += 24 * u;
            const float lx = x + pad + 16 * u, rx = x + w - pad - 16 * u;
            for (const PromptItem& it : p.items) {
                const float base = y + item_h * 0.5f + f_item * 0.36f;
                const float* lc = it.tone == PromptItem::Waiting || it.tone == PromptItem::Quiet ? T.quiet : T.text;
                const float* mc = it.tone == PromptItem::Good ? T.accent : it.tone == PromptItem::Bad ? T.crit
                                : it.tone == PromptItem::Now ? T.warn : T.quiet;
                if (it.tone == PromptItem::Now) fill(x + pad, y, inner, item_h, T.accent, 0.16f);
                say(it.label, lx, base, f_item, 0, lc, 1);
                if (!it.mark.empty()) say(it.mark, rx, base, f_item, 2, mc, 1);
                y += item_h;
            }
        }
        if (fixed || !p.keys.empty()) {
            y += 40 * u;
            fill(x + pad, y - 18 * u, inner, std::max(1.0f, 1.5f * u), T.quiet, 0.35f);
            y += f_key;
            const float gap = 56 * u, sp = 12 * u;
            float total = 0;
            for (size_t i = 0; i < p.keys.size(); i++)
                total += (i ? gap : 0) + measure(p.keys[i].key, f_key) + sp + measure(p.keys[i].does, f_key);
            float kx = cx - total / 2;
            for (const PromptKey& k : p.keys) {
                say(k.key, kx, y, f_key, 0, T.accent, 1);
                kx += measure(k.key, f_key) + sp;
                say(k.does, kx, y, f_key, 0, T.text, 1);
                kx += measure(k.does, f_key) + gap;
            }
        }
        if (fixed || !p.footer.empty()) {
            y += 22 * u + f_foot;
            say(p.footer, cx, y, f_foot, 1, T.quiet, 1);
        }
        return ops;
    }
    return ops;
}

}  // namespace kestrel_ui
