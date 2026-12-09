// HUD Style ARENA on the software HUD: the VRX Pro's panels (hud/hud_arena.cpp)
// with the words every receiver gives them (ui/arena.hpp, carried in HudData),
// each side through its wing's yaw and the canopy's slant.
#include "hud_view.hpp"
#include "ui/hud_theme.hpp"

namespace kestrel_ui {
void HudView::arena_theme(int theme) {
    for (auto& a : arena_) {
        if (a.theme == theme) continue;
        lv_image_cache_drop(&a.image); lv_image_header_cache_drop(&a.image);
        a.pixels = arena_panel_pixels(a.mask, hud_theme_at(theme).ground);
        a.theme = theme;
        a.image = {};
        a.image.header.magic = LV_IMAGE_HEADER_MAGIC; a.image.header.cf = LV_COLOR_FORMAT_ARGB8888;
        a.image.header.w = a.mask.width; a.image.header.h = a.mask.height; a.image.header.stride = a.mask.width * 4;
        a.image.data_size = a.pixels.size(); a.image.data = a.pixels.data();
    }
}
// A small world rectangle (a bar's segment, the REC mark), as its wing sees
// it: a rectangle of its size where its centre lands. At a few pixels the
// slant within one does not show; the bar's run still follows it, and LVGL's
// triangles dropped halves of quads this small.
void HudView::arena_quad(lv_layer_t* layer, bool left, float x0, float y0, float x1, float y1, const float* rgb, float alpha) {
    const ArenaGeometry g(width_, height_, scale_);
    const auto p0 = g.project(left, x0, y1), p1 = g.project(left, x1, y1), p2 = g.project(left, x1, y0), p3 = g.project(left, x0, y0);
    const float cx = (p0.x + p1.x + p2.x + p3.x) / 4, cy = (p0.y + p1.y + p2.y + p3.y) / 4;
    const float w = (std::hypot(p1.x - p0.x, p1.y - p0.y) + std::hypot(p2.x - p3.x, p2.y - p3.y)) / 2;
    const float h = (std::hypot(p3.x - p0.x, p3.y - p0.y) + std::hypot(p2.x - p1.x, p2.y - p1.y)) / 2;
    lv_draw_rect_dsc_t rect; lv_draw_rect_dsc_init(&rect);
    rect.bg_color = lv_color_make(uint8_t(rgb[0] * 255), uint8_t(rgb[1] * 255), uint8_t(rgb[2] * 255));
    rect.bg_opa = lv_opa_t(std::clamp(alpha * 255, 0.0f, 255.0f));
    const int l = int(std::lround(cx - w / 2)), t = int(std::lround(cy - h / 2));
    lv_area_t area{l, t, l + std::max(1, int(std::lround(w))) - 1, t + std::max(1, int(std::lround(h))) - 1};
    lv_draw_rect(layer, &rect, &area);
}
void HudView::arena_panel(lv_layer_t* layer, bool left) {
    const auto& panel = data_.arena_panels[left ? 0 : 1];
    const auto& a = arena_[left ? 0 : 1];
    const ArenaGeometry g(width_, height_, scale_);
    if (!a.pixels.empty()) {
        lv_draw_image_dsc_t image; lv_draw_image_dsc_init(&image);
        image.src = &a.image;
        lv_area_t area{a.mask.x, a.mask.y, a.mask.x + a.mask.width - 1, a.mask.y + a.mask.height - 1};
        lv_draw_image(layer, &image, &area);
    }
    const float s = scale_, y0 = g.content_y();
    // The bars: segments from the edge inward on the right, as the VRX Pro's
    // stacked_bar runs them reversed there.
    using namespace arena;
    const int total = bar_segments(s);
    const float step = kSegment + kSpacing;
    for (const auto& bar : panel.bars) {
        const auto counts = segments(bar, total);
        float x = left ? g.bar_x(true) : g.bar_x(false) + kBarWidth * s - kSegment;
        const float y = y0 + bar.y * s, h = bar.height * s;
        for (size_t i = 0; i < counts.size(); ++i)
            for (int n = 0; n < counts[i]; ++n) {
                arena_quad(layer, left, x, y, x + kSegment, y + h, bar.parts[i].rgb.data(), 0.9f);
                x += left ? step : -step;
            }
    }
    const float x = g.content_x(left);
    for (const auto& row : panel.rows) {
        const float y = y0 + row.y * s;
        if (row.rec_mark) {
            constexpr float red[3] = {0.95f, 0.15f, 0.15f};
            arena_quad(layer, left, x, y + 0.012f, x + 0.018f * s, y + 0.030f, red, 1);
        }
        const auto at = g.mockup(left, x, y);
        text_.panel(layer, row.text.text, left, at[0], at[1], row.size, !left, row.text.rgb.data(), 1);
        // The lead before the text: past its end on the left, before its
        // start on the right (both further from the edge).
        if (!row.lead.text.empty())
            text_.panel(layer, row.lead.text, left, at[0] + text_.design_advance(row.text.text, row.size), at[1],
                        row.size, !left, row.lead.rgb.data(), 1);
    }
}
} // namespace kestrel_ui
