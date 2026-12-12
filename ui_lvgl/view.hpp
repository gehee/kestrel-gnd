#pragma once
#include "ui/model.hpp"
#include "ui/controller.hpp"
#include "hud_source.hpp"
#include "perspective_text.hpp"
#include "idle_scene.hpp"
#include "betaflight.hpp"
#include "lvgl.h"
#include <string>
#include <vector>
#include <optional>

namespace kestrel_ui {
class View {
public:
    View(const Controller& controller, int width, int height, const std::string& assets, HudSource* hud = nullptr);
    ~View();
    void update(uint64_t now);
    size_t text_cache_bytes() const { return text_.cached_bytes() + hud_->cache_bytes(); }
    uint64_t text_rasterizations() const { return text_.rasterizations() + hud_->rasters(); }
    bool animating() const { return animating_; }
    uint64_t menu_snapshots() const { return menu_snapshot_count_; }
    bool betaflight_available() const { return bf_atlas_.available(); }
    // DISPLAY > UI Scaling, as the VRX Pro's draw_canopy_ui takes it: one
    // unit, a 1080p pixel times the scale, that every flat size is drawn in.
    float unit() const { return height_ / 1080.0f * ui_scale_; }
    float ui_scale() const { return ui_scale_; }
    // The picker labels' band, at the scale: they sit over the blades.
    lv_area_t picker_band() const;
    // How far the idle wordmark and "Ready" are moved across, in pixels.
    int title_dx() const { return title_dx_; }
private:
    const Controller& controller_;
    const Model& model_;
    std::unique_ptr<HudSource> owned_hud_;
    HudSource* hud_ = nullptr;
    hud_ipc::Layout hud_layout_;
    uint64_t hud_revision_ = 0;
    std::vector<lv_obj_t*> hud_objects_;
    std::optional<Model> menu_preview_;
    std::optional<Model> menu_cached_model_;
    int width_, height_;
    PerspectiveText text_;
    IdleScene idle_;
    BetaflightAtlas bf_atlas_;
    lv_obj_t* bf_object_=nullptr;
    lv_obj_t* fps_object_=nullptr;
    // A question in the middle of the screen (ui/prompt.hpp), over everything.
    lv_obj_t* prompt_object_=nullptr;
    Prompt prompt_shown_;
    int prompt_theme_=-1;
    std::string fps_text_;
    std::array<uint16_t,1060> bf_grid_{};
    bool bf_visible_=false;
    std::array<int,2> motion_offset_{};
    // The canopy awake and a side being picked (canopy::ease_to): the picker's
    // names fade in with wake_, and each blade lifts or sinks by lift_ (its
    // HUD wing and its names together, lift_px_ pixels up).
    float wake_ = 0;
    std::array<float,2> lift_{};
    std::array<int,2> lift_px_{};
    // HUD > Trick Score (view_tricks.cpp): one object over the picture, three areas of it
    // repainted - the score band, the popup band, the card - each when it moves or changes.
    lv_obj_t* tricks_obj_=nullptr;
    std::array<std::string,3> trick_keys_;
    std::array<lv_area_t,3> trick_areas_{};
    bool hidden_tricks_=true;
    void update_tricks(uint64_t now);
    void draw_tricks(lv_layer_t* layer);
    void trick_text(lv_layer_t* layer, const std::string& s, float x, float baseline, float px, int align,
                    const float* c, float a, const float* glow = nullptr, float glow_a = 0.0f);
    // HUD > Trick Library (view_tricks.cpp): a page over everything but the gallery.
    lv_obj_t* library_obj_=nullptr;
    bool library_shown_=false;
    std::string library_sig_;
    uint64_t library_now_=0;
    lv_area_t library_stage_{}, library_sticks_{};
    void update_library(uint64_t now);
    void draw_library(lv_layer_t* layer);
    // HUD > Stats (view_stats.cpp): a page over everything but the gallery; its
    // figures repainted twice a second, its charts at each new view.
    lv_obj_t* stats_obj_=nullptr;
    bool stats_shown_=false;
    uint64_t stats_revision_=0, stats_full_us_=0;
    int stats_theme_=-1;
    std::shared_ptr<const StatsView> stats_view_, stats_figures_;
    void update_stats(uint64_t now);
    void draw_stats(lv_layer_t* layer);
    lv_obj_t* gallery_=nullptr;
    std::string gallery_signature_;
    std::array<lv_image_dsc_t,6> thumbnail_images_{};
    std::array<std::shared_ptr<const media::Thumbnail>,6> thumbnails_{};
    bool old_status_ = false;
    VideoReveal::State old_reveal_ = VideoReveal::State::Background;
    uint64_t now_ = 0;
    Telemetry presented_;
    bool initialized_ = false, old_fresh_ = false, old_valid_ = false;
    bool old_flight_fresh_ = false;
    uint64_t flight_version_ = 0;
    int old_theme_ = -1, old_selected_ = -1, old_tab_ = -1;
    uint64_t menu_version_ = 0;
    uint64_t rejected_inputs_ = 0;
    bool old_details_ = true;
    bool old_hud_visible_ = true;
    int active_menu_side_ = 0;
    bool old_menu_ = false;
    float menu_progress_ = 0;
    // The wordmark and "Ready" aside while a blade is unfolded (0..1, linear),
    // toward the side away from it; title_dx_ is the move in pixels.
    float title_open_ = 0;
    int title_side_ = 0, title_dx_ = 0;
    // Where the picker labels were painted, per side (x1 > x2: not yet known).
    std::array<lv_area_t,2> picker_text_{{{1,1,0,0},{1,1,0,0}}};
    // While the blade moves, nothing is drawn
    // below its ground in most of it (no artwork, OSD or HUD region): there
    // the ground is stored, without reading the screen.
    std::array<lv_area_t,2> solid_{};
    int solids_ = 0;
    uint32_t solid_argb_ = 0;
    void plan_solid_ground();
    bool store_solid_ground(lv_layer_t* layer);
    bool hud_drawn_at(size_t region) const;
    void draw_idle(lv_layer_t* layer);
    bool animating_ = false;
    bool capturing_menu_ = false;
    bool menu_damage_applied_ = false;
    lv_draw_buf_t* menu_snapshot_ = nullptr;
    std::string menu_snapshot_signature_;
    uint64_t menu_snapshot_count_ = 0;
    uint64_t menu_snapshot_checked_us_ = 0;
    uint64_t last_tick_ = 0;
    lv_obj_t* channel_ = nullptr;
    lv_obj_t* clock_ = nullptr;
    // The idle status word ("Ready" / live binding state) over the idle artwork.
    lv_obj_t* status_ = nullptr;
    bool old_status_ready_ = false;
    int old_bind_state_ = 0, old_bind_secs_ = 0;
    std::string clock_text_;
    std::array<lv_obj_t*,2> edge_objects_{};
    std::array<std::vector<uint8_t>,2> edge_pixels_;
    std::array<lv_image_dsc_t,2> edge_images_{};
    float edge_fade_ = 0;
    int edge_level_ = 0, edge_opacity_ = 0;
    void draw_edge(lv_layer_t*, int side);
    uint64_t channel_revision_ = 0;
    bool old_channel_ = false;
    lv_obj_t *screen_ = nullptr, *menu_ = nullptr, *picker_ = nullptr, *idle_object_ = nullptr;
    lv_obj_t *capture_screen_=nullptr,*menu_capture_=nullptr;
    struct MenuLayout {
        float u,help_y;
        int pad,row_h,list_top,extra,start,visible;
        std::vector<MenuRow> rows;
        std::vector<std::string> help_lines;
        // Each row's height, and a list row's lines (AIR UNIT > CAPABILITIES,
        // wrapped as on the VRX Pro): a row of them is as tall as they need.
        std::vector<int> heights;
        std::vector<std::vector<std::string>> wrapped;
        int top(int i) const { int y = list_top; for (int r = start; r < i; ++r) y += heights[r]; return y; }
    };
    std::optional<MenuLayout> menu_cached_layout_;
    const MenuLayout* capture_layout_=nullptr;
    // The layout of the frame being drawn. LVGL draws the blade once per
    // damaged area between two updates; lay it out once.
    struct FrameLayout { const Model* model; int width, height; MenuLayout layout; };
    std::optional<FrameLayout> frame_layout_;
    MenuLayout menu_layout(const Model&,int width,int height) const;
    void sync_hud_objects();
    void draw_hud(lv_layer_t* layer, size_t region);
    void draw_menu(lv_layer_t* layer);
    lv_area_t menu_reveal(float progress) const;
    void draw_picker(lv_layer_t* layer);
    void draw_channel(lv_layer_t* layer);
    void draw_status(lv_layer_t* layer);
    void draw_prompt(lv_layer_t* layer);
    float ui_scale_ = 1;
    int applied_scale_ = 0;
    // Moves and sizes the objects whose extent follows the scale, and
    // repaints the screen once, when UI Scaling changes.
    void apply_scale();
    // px, or smaller where text would be wider than width.
    float fit(const std::string& text, float px, float width) const;
    void draw_gallery(lv_layer_t* layer);
    void prepare_menu_snapshot();
    void drop_menu_snapshot();
    static void draw_event(lv_event_t* event);
public:
    // --profile: microseconds spent drawing idle art, HUD, picker and the
    // rest, since the last take.
    std::array<uint64_t, 4> take_draw_us() { auto t = draw_us_; draw_us_ = {}; return t; }
private:
    std::array<uint64_t, 4> draw_us_{};
};
} // namespace kestrel_ui
