// The analog receiver's HUD on the software HUD, as the VRX Pro draws it:
// HUD Style CANOPY (hud/hud_canopy.cpp's draw_analog_canopy) and WINGS
// (hud/hud_analog.cpp's draw_analog_hud) - the same rows at the same places,
// from HudData::analog. REC is not among them: these receivers record no
// analog picture (the decoder has both cores).
#include "hud_view.hpp"
#include "ui/hud_theme.hpp"
#include "src/draw/lv_draw_private.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace kestrel_ui {
namespace {
constexpr const char* kDroneGlyph = "\xee\x80\x80";
constexpr const char* kGogglesGlyph = "\xee\x80\x81";
lv_color_t color(const float* rgb) { return lv_color_make(uint8_t(rgb[0] * 255), uint8_t(rgb[1] * 255), uint8_t(rgb[2] * 255)); }
const float* tone(const HudTheme& th, AnalogHud::Tone t, const float* amber) {
    return t == AnalogHud::Tone::Amber ? amber : t == AnalogHud::Tone::Accent ? th.accent : th.quiet;
}
}

// ---- CANOPY: HD's blades, rails and tracks, one track a side ---------------

void HudView::analog_canopy(lv_layer_t* layer, bool left) {
    const auto& d = data_.analog;
    const auto& th = hud_theme_at(data_.theme);
    const auto& a = assets_[left ? 0 : 1];
    lv_draw_image_dsc_t image; lv_draw_image_dsc_init(&image);
    image.src = &a.image; image.recolor = color(th.ground); image.recolor_opa = LV_OPA_COVER;
    lv_area_t area{a.x, a.y, a.x + int(a.image.header.w) - 1, a.y + int(a.image.header.h) - 1};
    lv_draw_image(layer, &image, &area);

    const auto frame = canopy::screen_frame(width_, height_, scale_);
    auto baseline = [&](float size) { return 512 - (canopy::kTextBig - size) * scale_ * 0.25f / frame.U; };
    constexpr float kEdge = 14;
    const float kUnit[3] = {th.text[0] * 0.72f, th.text[1] * 0.72f, th.text[2] * 0.72f};
    const float igap = 8, icon_slot = 14 * 1.35f * frame.U / frame.UX;
    auto text = [&](const std::string& s, float x, float y, float size, const float* rgb) {
        text_.panel(layer, s, left, x, y, size, !left, rgb, 1);
        return text_.design_advance(s, size);
    };
    const auto signal = tone(th, d.signal_tone, canopy::kAlertAmber);

    // The rails, quiet: the state word cut into the left one's top, as DISARMED is in HD.
    const std::string word = !left ? std::string() : d.locked ? "LOCKED" : "NO SIGNAL";
    constexpr float kWordX = 60;
    for (int row = 0; row < 2; ++row) {
        const Rule& rule = rules_[left ? 0 : 1][row];
        auto column = [&](float x) { return int32_t(std::lround(canopy::project(width_, height_, left, x, 456, scale_, place_).x)); };
        const bool cut = row == 0 && !word.empty();
        const int32_t gap_a = cut ? column(kWordX - 8) : 0, gap_b = cut ? column(kWordX + text_.design_advance(word, canopy::kTextState) + 10) : 0;
        const lv_area_t saved = layer->_clip_area;
        for (size_t i = 0; i < rule.tiles.size(); ++i) {
            const auto& t = rule.tiles[i];
            const int32_t x1 = t.x, x2 = t.x + t.width - 1;
            auto part = [&](int32_t from, int32_t to) {
                lv_area_t clip = saved;
                clip.x1 = std::max(clip.x1, from); clip.x2 = std::min(clip.x2, to);
                if (clip.x1 > clip.x2) return;
                layer->_clip_area = clip;
                lv_draw_image_dsc_t line; lv_draw_image_dsc_init(&line);
                line.src = &rule.images[i]; line.recolor = color(th.quiet); line.recolor_opa = LV_OPA_COVER;
                lv_area_t at{t.x, t.y, t.x + t.width - 1, t.y + t.height - 1};
                lv_draw_image(layer, &line, &at);
            };
            if (!cut) part(x1, x2);
            else { part(x1, std::min(x2, gap_a - 1)); part(std::max(x1, gap_b), x2); }
        }
        layer->_clip_area = saved;
    }
    if (!word.empty())
        text(word, kWordX, 456 + canopy::kTextState * scale_ / frame.U / 2, canopy::kTextState, d.locked ? th.accent : th.quiet);

    // The one gauge a side, at HD's main track: LOCK, mirrored by SIG.
    {
        const char* name = left ? "LOCK" : "SIG";
        const float* rgb = left ? tone(th, d.lock_tone, canopy::kAlertAmber) : signal;
        const float w = text(name, kEdge, 527, canopy::kTextLabel, rgb);
        const int lit = left ? d.lock_segments : d.signal_segments;
        track(layer, left, kEdge + w + 12, 271, 525, 9, AnalogHud::kCanopySegments,
              float(lit) / AnalogHud::kCanopySegments, rgb, 1, 1);
    }
    if (left) {
        const float w = text(d.cn, kEdge, 512, canopy::kTextBig, signal);
        text("dB", kEdge + w, baseline(canopy::kTextUnit), canopy::kTextUnit, kUnit);
        // (Its icon's slot kept empty: the rows' text lines up.)
        text(d.antenna, kEdge + icon_slot + igap, 560, canopy::kTextRow, th.text);
        // This receiver's temperature and supply, each in its own alert.
        float x = kEdge;
        text(kGogglesGlyph, x, 584, canopy::kTextRow, th.text);
        x += icon_slot + igap;
        if (!d.temperature.empty())
            x += text("VRX " + d.temperature, x, 584, canopy::kTextRow, canopy::alert_rgb(d.temperature_alert, th.text));
        if (!d.supply.empty())
            text((d.temperature.empty() ? "" : "  ") + d.supply, x, 584, canopy::kTextRow, canopy::alert_rgb(d.supply_alert, th.text));
    } else {
        const float w = text(d.frequency, kEdge, baseline(canopy::kTextSmall), canopy::kTextSmall, kUnit);
        text(d.channel, kEdge + w + 10 * frame.U / frame.UX, 512, canopy::kTextBig, th.text);
        text(kDroneGlyph, kEdge, 560, canopy::kTextRow, th.text);
        text(d.band, kEdge + icon_slot + igap, 560, canopy::kTextRow, th.text);
    }
}

// ---- WINGS: at the sides, in the bars beside a 4:3 picture -----------------

// The VRX Pro's measures (hud/hud_analog.cpp), in units of the HUD's half
// height (its frustum_h), and where they are on this screen: flat, not
// through the canopy's perspective.
WingsGeometry::WingsGeometry(int w, int h, float s, const hud_place::Placement& p)
    : width(w), height(h), u(s), place(p) {
    float d = 6;
    for (int i = 0; i < 6; ++i) { row[i] = d; d += kSlot[i] + kGap; }
    top = d - kGap + 6;
}
float WingsGeometry::px(float half_heights) const { return half_heights * height / 2; }
float WingsGeometry::y(float d) const {
    // The wing's middle (64) at the screen's, moved whole by HUD Height.
    return height * (0.5f - place.height / 100.0f - (d - 64) * u / 360);
}
float WingsGeometry::edge(bool left) const {
    const auto e = hud_place::edges(place);
    return left ? width * e.left : width * (1 - e.right);
}
float WingsGeometry::column(bool bars) const {
    return bars ? width / 2.0f - px(4.0f / 3.0f) : px(kColumn * u);
}
bool WingsGeometry::has_bars() const { return float(width) / height > 4.0f / 3.0f + 0.3f; }
hud_ipc::Region WingsGeometry::region(bool left, float text_width) const {
    float w = std::max(column(false), px(kMargin * u) + text_width);
    if (has_bars()) w = std::max(w, column(true));
    const int reach = std::clamp(int(std::ceil(w)) + 2, 8, width / 2 - 4);
    const int x0 = left ? int(std::floor(edge(true))) : std::max(width / 2, int(std::ceil(edge(false))) - reach);
    const int x1 = left ? std::min(width / 2, x0 + reach) : int(std::ceil(edge(false)));
    const int y0 = std::clamp(int(std::floor(y(top))) - 2, 0, height - 8), y1 = std::clamp(int(std::ceil(y(0))) + 2, y0 + 8, height);
    return {uint32_t(x0), uint32_t(y0), uint32_t(x1 - x0), uint32_t(y1 - y0),
            left ? hud_ipc::Role::LeftWing : hud_ipc::Role::RightWing};
}

// A text of `size` half heights (the VRX Pro's canvas text: a cell of 64, its
// type at 40), in canvas()'s pixels: it takes the UI scale itself.
float HudView::wings_pixels(float size) const {
    return size * height_ / 2 * canopy::kFontPixels / canopy::kTextCellHeight;
}
// The widest a wing's rows can be, so its region never clips one.
float HudView::wings_text_reach() const {
    float most = 0;
    for (const char* s : {"ANT A  100/100", "NO SIGNAL", "5999 MHz"})
        most = std::max(most, text_.canvas_advance(s, wings_pixels(WingsGeometry::kSmall) * scale_));
    return most;
}
void HudView::analog_wings(lv_layer_t* layer, bool left) {
    const auto& d = data_.analog;
    const auto& th = hud_theme_at(data_.theme);
    const WingsGeometry g(width_, height_, scale_, placement_);
    static constexpr float kAmber[3] = {0.95f, 0.65f, 0.15f};
    const bool bars = d.bars && g.has_bars();
    const float edge = g.edge(left), col = g.column(bars), in = left ? 1.0f : -1.0f;
    const float e = edge + in * g.px(WingsGeometry::kMargin * scale_);
    auto rect = [&](float x0, float y0, float x1, float y1, const float* rgb, float alpha) {
        if (x0 > x1) std::swap(x0, x1);
        const QuadMask& mask = quad_mask({canopy::Point{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}});
        if (mask.pixels.empty()) return;
        lv_draw_image_dsc_t image; lv_draw_image_dsc_init(&image);
        image.src = &mask.image; image.recolor = color(rgb); image.recolor_opa = LV_OPA_COVER;
        image.opa = lv_opa_t(alpha * 255);
        lv_area_t area{mask.x, mask.y, mask.x + mask.width - 1, mask.y + mask.height - 1};
        lv_draw_image(layer, &image, &area);
    };
    // Its cell's bottom at row d, as the VRX Pro's text: the baseline a quarter up.
    auto text = [&](const std::string& s, int row, float size, const float* rgb, float up = 0) {
        text_.canvas(layer, s, e, g.y(g.row[row]) - g.px((size / 4 + up) * scale_), wings_pixels(size), !left, rgb, 1);
    };
    // Over the picture a shade under each wing; in the bars none. Then its foot.
    if (!bars) {
        lv_draw_rect_dsc_t shade; lv_draw_rect_dsc_init(&shade);
        shade.bg_color = lv_color_black(); shade.bg_opa = lv_opa_t(0.35f * 255);
        const float far = edge + in * col;
        lv_area_t area{int32_t(std::lround(std::min(edge, far))), int32_t(std::lround(g.y(g.top))),
                       int32_t(std::lround(std::max(edge, far))) - 1, int32_t(std::lround(g.y(0))) - 1};
        lv_draw_rect(layer, &shade, &area);
    }
    rect(edge, g.y(0) - g.px(0.006f * scale_), edge + in * col, g.y(0), th.accent, 0.9f);

    // From the bottom: the icon, a small line, a large one, a small one, the gauge, its name.
    {
        // HD's icon glyph is 14 mockup rows tall at the rows' type size, the
        // middle of its cell the icon's: on the row, that is half its height up.
        const float size = canopy::kTextRow * WingsGeometry::kIcon / (14 * canopy::screen_frame(width_, height_).U);
        text(left ? kGogglesGlyph : kDroneGlyph, 0, size, th.quiet, (WingsGeometry::kIcon - size) / 2);
    }
    auto alert = [&](int level) { return level >= 2 ? canopy::kAlertRed : level == 1 ? kAmber : th.text; };
    const float* rgb = tone(th, left ? d.lock_tone : d.signal_tone, kAmber);
    if (left) {
        text(d.temperature, 1, WingsGeometry::kSmall, alert(d.temperature_alert));
        text(d.supply, 2, WingsGeometry::kMiddle * 1.2f, alert(d.supply_alert));
        text(d.antenna, 3, WingsGeometry::kSmall, th.text);
    } else {
        const bool named = !d.channel.empty();
        text(named ? d.frequency : "MHz", 1, WingsGeometry::kSmall, th.text);
        text(named ? d.channel : d.frequency.substr(0, d.frequency.find(' ')), 2, WingsGeometry::kBig * (named ? 0.8f : 0.6f), th.text);
        text(d.locked ? d.cn + " dB" : "NO SIGNAL", 3, WingsGeometry::kSmall, rgb);
    }
    // The gauge: equal blocks filling from the screen's edge.
    const float pitch = g.px(WingsGeometry::kColumn * scale_ * 0.80f) / AnalogHud::kWingSegments, block = pitch * 10 / 13;
    const int lit = left ? d.lock_segments : d.signal_segments;
    const float y0 = g.y(g.row[4]), y1 = y0 - g.px(0.035f * scale_);
    for (int i = 0; i < AnalogHud::kWingSegments; ++i) {
        const float x = e + in * i * pitch;
        rect(x, y1, x + in * block, y0, i < lit ? rgb : th.quiet, i < lit ? 1.0f : 0.35f);
    }
    text(left ? "LOCK" : "SIG", 5, WingsGeometry::kSmall, rgb);
}

// ---- only what changed -----------------------------------------------------

bool HudView::analog_rows(const AnalogHud& a, const AnalogHud& b, bool left, std::vector<lv_area_t>& areas) const {
    // What moves other parts, or is the whole blade: drawn whole.
    if (a.style != b.style || a.locked != b.locked || a.bars != b.bars || a.channel != b.channel || a.band != b.band ||
        a.frequency != b.frequency) return false;
    const bool wings = b.style == AnalogHud::Wings;
    const auto& r = layout_.regions[left ? 0 : 1];
    auto add = [&](float x0, float y0, float x1, float y1) {
        constexpr int kPad = 3;   // glyph overhang and smoothed edges
        lv_area_t at{int32_t(std::floor(x0)) - kPad, int32_t(std::floor(y0)) - kPad, int32_t(std::ceil(x1)) + kPad, int32_t(std::ceil(y1)) + kPad};
        at.x1 = std::max(at.x1, int32_t(r.x)); at.y1 = std::max(at.y1, int32_t(r.y));
        at.x2 = std::min(at.x2, int32_t(r.x + r.width) - 1); at.y2 = std::min(at.y2, int32_t(r.y + r.height) - 1);
        if (at.x1 <= at.x2 && at.y1 <= at.y2) areas.push_back(at);
    };
    const bool cn = a.cn != b.cn || a.signal_tone != b.signal_tone;
    const bool lock = a.lock_segments != b.lock_segments || a.lock_tone != b.lock_tone;
    const bool signal = a.signal_segments != b.signal_segments || a.signal_tone != b.signal_tone;
    const bool temperature = a.temperature != b.temperature || a.temperature_alert != b.temperature_alert;
    const bool supply = a.supply != b.supply || a.supply_alert != b.supply_alert;
    if (wings) {
        const WingsGeometry g(width_, height_, scale_, placement_);
        // A row across the wing: a line of `size` from its bottom up.
        auto row = [&](int from, float size) {
            add(float(r.x), g.y(g.row[from]) - g.px(size * scale_), float(r.x + r.width), g.y(g.row[from]));
        };
        if (left) {
            if (temperature) row(1, WingsGeometry::kSmall);
            if (supply) row(2, WingsGeometry::kMiddle * 1.2f);
            if (a.antenna != b.antenna) row(3, WingsGeometry::kSmall);
        } else if (cn) row(3, WingsGeometry::kSmall);
        if (left ? lock : signal) { row(4, 0.035f); row(5, WingsGeometry::kSmall); }
        return true;
    }
    const auto frame = canopy::screen_frame(width_, height_, scale_);
    // Mockup columns x0..x1 of a line of `size` whose cell stands on row y, as the panel leans.
    auto line = [&](float x0, float x1, float y, float size) {
        const float top = y - size * scale_ / frame.U;
        float ax = float(width_), ay = float(height_), bx = 0, by = 0;
        for (float x : {x0, x1}) for (float at : {top, y}) {
            const auto p = canopy::project(width_, height_, left, x, at, scale_, place_);
            ax = std::min(ax, p.x); bx = std::max(bx, p.x); ay = std::min(ay, p.y); by = std::max(by, p.y);
        }
        add(ax, ay, bx, by);
    };
    constexpr float kEdge = 14;
    const float rows_x = kEdge + 14 * 1.35f * frame.U / frame.UX + 8;
    auto reach = [&](const std::string& s, const std::string& t, float size) {
        // The glyphs' bitmaps are a few pixels wider than their advance.
        return std::max(text_.design_advance(s, size), text_.design_advance(t, size)) + 6;
    };
    if (left) {
        if (cn) line(kEdge, kEdge + reach(a.cn + "dB", b.cn + "dB", canopy::kTextBig), 512, canopy::kTextBig);
        if (lock) line(kEdge, 275, 527, std::max(canopy::kTextLabel, 12 * frame.U / scale_));
        if (a.antenna != b.antenna) line(rows_x, rows_x + reach(a.antenna, b.antenna, canopy::kTextRow), 560, canopy::kTextRow);
        if (temperature || supply)
            line(rows_x, rows_x + reach("VRX " + a.temperature + "  " + a.supply, "VRX " + b.temperature + "  " + b.supply, canopy::kTextRow), 584, canopy::kTextRow);
    } else if (signal) line(kEdge, 275, 527, std::max(canopy::kTextLabel, 12 * frame.U / scale_));
    return true;
}
bool HudView::partial(HudBuffer& buffer, uint32_t slot, size_t region) {
    const bool left = region == 0;
    if (previous_slot_ < 0 || !data_.enabled || data_.analog.style == AnalogHud::Off || data_.layout() != panels_) return false;
    const auto& before = drawn_[size_t(previous_slot_)][region];
    auto& held = drawn_[slot][region];
    if (!before.valid || !held.valid || before.theme != data_.theme || held.theme != data_.theme) return false;
    std::vector<lv_area_t> stale, changed;
    if (!analog_rows(held.analog, data_.analog, left, stale) || !analog_rows(before.analog, data_.analog, left, changed)) return false;
    const auto& r = layout_.regions[region];
    lv_draw_buf_t draw{};
    if (lv_draw_buf_init(&draw, r.width, r.height, LV_COLOR_FORMAT_ARGB8888, r.width * 4, buffer.region(slot, region), r.bytes()) != LV_RESULT_OK)
        return false;
    held.valid = false;   // until drawn
    for (const auto& area : stale) {
        for (int32_t y = area.y1; y <= area.y2; ++y)
            std::memset(buffer.region(slot, region) + (size_t(y - int32_t(r.y)) * r.width + size_t(area.x1 - int32_t(r.x))) * 4, 0, size_t(lv_area_get_width(&area)) * 4);
        // As lv_canvas_init_layer and lv_canvas_finish_layer, clipped to the row.
        lv_layer_t layer; lv_memzero(&layer, sizeof(layer));
        layer.draw_buf = &draw; layer.color_format = LV_COLOR_FORMAT_ARGB8888;
        layer.buf_area = {int32_t(r.x), int32_t(r.y), int32_t(r.x + r.width) - 1, int32_t(r.y + r.height) - 1};
        layer._clip_area = layer.phy_clip_area = area;
        if (panels_ == HudPanels::Wings) analog_wings(&layer, left); else analog_canopy(&layer, left);
        while (layer.draw_task_head) {
            lv_draw_dispatch_wait_for_request();
            if (!lv_draw_dispatch_layer(lv_obj_get_display(objects_[region]), &layer)) { lv_draw_wait_for_finish(); lv_draw_dispatch_request(); }
        }
    }
    held = {true, data_.theme, data_.analog};
    hud_ipc::Rect d;
    for (const auto& area : changed)
        d = hud_ipc::unite(d, {uint32_t(area.x1) - r.x, uint32_t(area.y1) - r.y, uint32_t(lv_area_get_width(&area)), uint32_t(lv_area_get_height(&area))});
    partial_[region] = d; partials_ |= 1u << region;
    return true;
}
} // namespace kestrel_ui
