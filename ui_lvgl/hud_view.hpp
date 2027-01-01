#pragma once
#include "canopy_wedge.hpp"
#include "hud_buffer.hpp"
#include "hud_renderer.hpp"
#include "slot_regions.hpp"
#include "perspective_text.hpp"
#include "arena_panel.hpp"
#include "lvgl.h"
#include <array>
#include <map>
#include <vector>

namespace kestrel_ui {
// The analog receiver's WINGS (hud_analog.cpp): each wing's rows, from its
// foot up, in the VRX Pro's 360ths of the screen's height, and its columns in
// half heights.
struct WingsGeometry {
    static constexpr float kGap = 8, kSlot[6] = {13.5f, 10.8f, 21.6f, 10.8f, 6.3f, 10.8f};
    static constexpr float kColumn = 0.42f, kMargin = 0.045f, kIcon = 0.075f;
    static constexpr float kSmall = 0.060f, kMiddle = 0.066f, kBig = 0.15f;   // its type
    int width, height;
    float u;   // the UI scale
    hud_place::Placement place;
    float row[6], top = 0;
    WingsGeometry(int width, int height, float scale, const hud_place::Placement& place);
    float px(float half_heights) const;
    float y(float row) const;               // a row's bottom, pixels
    float edge(bool left) const;            // the HUD's edge that side, pixels
    bool has_bars() const;                  // a 4:3 picture leaves room beside it
    float column(bool bars) const;          // a wing's width
    hud_ipc::Region region(bool left, float text_width) const;
};
// Passive LVGL View: it draws HudData exactly as provided. No Model, backend,
// input socket, telemetry parsing, command path or framebuffer access.
class HudView final : public HudRenderer {
public:
    // scale: the UI scale in tenths (5..20), for the renderer's life; panels:
    // what it is laid out for (its regions, what it bakes): the canopy,
    // ARENA or the analog receiver's WINGS - a renderer draws the one it was
    // made for.
    // place: where the HUD sits (ui/hud_place.hpp), likewise.
    HudView(int width, int height, const std::string& assets, int scale = 10, HudPanels panels = HudPanels::Canopy,
            hud_place::Placement place = {});
    ~HudView() override;
    const hud_ipc::Layout& layout() const override { return layout_; }
    void render(const HudData& data, HudBuffer& buffer, uint32_t slot) override;
    size_t cache_bytes() const override { return text_.cached_bytes(); }
    uint64_t rasters() const override { return text_.rasterizations(); }
private:
    struct Asset {
        std::vector<uint8_t> pixels;
        lv_image_dsc_t image{};
        int x = 0, y = 0;
        void load(const std::string& path, int width, int height);
        static bool fits(const std::string& path, int width, int height);
        void bake(int width, int height, bool left, float s, const hud_place::Edges& place);
        void describe(int width, int height);
    } assets_[2];
    // ARENA's hex panels: baked once, put in the theme's ground when it changes.
    struct ArenaPanel {
        ArenaPanelMask mask;
        std::vector<uint8_t> pixels;
        lv_image_dsc_t image{};
        int theme = -1;
    } arena_[2];
    int width_, height_;
    float scale_;  // the UI scale, 1 = 1.0x
    hud_place::Placement placement_;   // where the HUD sits
    hud_place::Edges place_;           // ...as its edges
    HudPanels panels_ = HudPanels::Canopy;
    hud_ipc::Layout layout_;
    PerspectiveText text_;
    HudData data_;
    // As VectorHud: a region whose inputs are those of the frame before is
    // copied from it, not drawn again - a reading on the right blade no
    // longer costs the left one and the status line.
    SlotRegions slots_;
    const HudBuffer* last_buffer_ = nullptr;
    int previous_slot_ = -1;
    uint32_t reused_ = 0;
    std::vector<uint8_t> signature(size_t region) const;
public:
    uint32_t reused_regions() const override { return reused_; }
    const hud_ipc::Rect* known_damage(size_t region) const override { return partials_ >> region & 1u ? &partial_[region] : nullptr; }
private:
    lv_obj_t* screen_ = nullptr;
    std::array<lv_obj_t*, 3> objects_{};
    static void draw_event(lv_event_t* event);
    void panel(lv_layer_t* layer, bool left);
    void status(lv_layer_t* layer);
    void arena_panel(lv_layer_t* layer, bool left);                // hud_arena.cpp
    void analog_canopy(lv_layer_t* layer, bool left);              // hud_analog.cpp
    void analog_wings(lv_layer_t* layer, bool left);
    float wings_pixels(float size) const;
    float wings_text_reach() const;
    // The analog HUD's readings change once a second beside a decoder that
    // has both cores: only the rows that did are drawn again (partial), not
    // their blade. analog_rows: the rows' areas that differ between two of its
    // frames, on one side; false: not that kind of change, the blade whole.
    bool analog_rows(const AnalogHud& from, const AnalogHud& to, bool left, std::vector<lv_area_t>& areas) const;
    bool partial(HudBuffer& buffer, uint32_t slot, size_t region);
    struct Drawn { bool valid = false; int theme = 0; AnalogHud analog; };
    std::array<std::array<Drawn, 2>, 2> drawn_;   // [slot][side]: what its pixels show
    std::array<hud_ipc::Rect, 2> partial_{};      // the last frame's, by side: its damage
    uint32_t partials_ = 0;
    void arena_theme(int theme);
    void arena_quad(lv_layer_t* layer, bool left, float x0, float y0, float x1, float y1, const float* rgb, float alpha);
    void track(lv_layer_t* layer, bool left, float start, float end, float y, float height,
               int segments, float level, const float* rgb, float alpha, float block, float lit_k = 1.0f);
    float arm_line_reach() const;
    // A track segment's coverage, rasterized once (hud_view.cpp).
    struct QuadMask {
        std::vector<uint8_t> pixels;
        lv_image_dsc_t image{};
        int x = 0, y = 0, width = 0, height = 0;
    };
    std::map<std::array<int, 8>, QuadMask> quad_masks_;
    const QuadMask& quad_mask(const std::array<canopy::Point, 4>& q);
    // The blades' rules, baked once with the view (canopy_wedge.hpp): left
    // and right, the top one and the bottom one.
    struct Rule {
        std::vector<RuleTile> tiles;
        std::vector<lv_image_dsc_t> images;
    } rules_[2][2];
};
} // namespace kestrel_ui
