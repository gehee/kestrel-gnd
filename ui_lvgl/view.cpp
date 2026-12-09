#include "view.hpp"
#include "argb_blend.h"
#include "src/draw/lv_draw_private.h"
#include "ui/hud_theme.hpp"
#include "ui/channel_page.hpp"
#include "ui/clock.hpp"
#include "ui/text_wrap.hpp"
#include "system/gnd/radio.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <sstream>
#ifdef __aarch64__
#include <arm_neon.h>
#endif

namespace kestrel_ui {
namespace {
constexpr float kListText = 20;   // a menu value's size, and a wrapped list's, at scale 1
lv_color_t color(const float* rgb) { return lv_color_make(uint8_t(rgb[0] * 255), uint8_t(rgb[1] * 255), uint8_t(rgb[2] * 255)); }
lv_opa_t opacity(float v) { return lv_opa_t(std::clamp(v * 255, 0.0f, 255.0f)); }
int equal_prefix(const uint32_t* a,const uint32_t* b,int width) {
    int x=0;
#ifdef __aarch64__
    for(;x+16<=width;x+=16) {
        auto different=vorrq_u32(veorq_u32(vld1q_u32(a+x),vld1q_u32(b+x)),veorq_u32(vld1q_u32(a+x+4),vld1q_u32(b+x+4)));
        different=vorrq_u32(different,vorrq_u32(veorq_u32(vld1q_u32(a+x+8),vld1q_u32(b+x+8)),veorq_u32(vld1q_u32(a+x+12),vld1q_u32(b+x+12))));
        if(vmaxvq_u32(different))break;
    }
#endif
    while(x<width && a[x]==b[x])++x;
    return x;
}
void hidden(lv_obj_t* object, bool hide) {
    if (lv_obj_has_flag(object, LV_OBJ_FLAG_HIDDEN) == hide) return;
    if (hide) lv_obj_add_flag(object, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_remove_flag(object, LV_OBJ_FLAG_HIDDEN);
}
bool intersect(lv_area_t& out, const lv_area_t& a, const lv_area_t& b) {
    out = {std::max(a.x1, b.x1), std::max(a.y1, b.y1), std::min(a.x2, b.x2), std::min(a.y2, b.y2)};
    return out.x1 <= out.x2 && out.y1 <= out.y2;
}
// The parts of r outside n row bands that span the same columns, top to bottom.
int carve(const lv_area_t& r, const lv_area_t* bands, int n, lv_area_t* out) {
    int k = 0;
    auto add = [&](int x1, int y1, int x2, int y2) { if (x1 <= x2 && y1 <= y2) out[k++] = {x1, y1, x2, y2}; };
    const int bx1 = bands[0].x1, bx2 = bands[0].x2;
    add(r.x1, r.y1, std::min(r.x2, bx1 - 1), r.y2);
    add(std::max(r.x1, bx2 + 1), r.y1, r.x2, r.y2);
    const int x1 = std::max(r.x1, bx1), x2 = std::min(r.x2, bx2);
    int y = r.y1;
    for (int i = 0; i < n; ++i) { add(x1, y, x2, std::min(r.y2, bands[i].y1 - 1)); y = std::max(y, bands[i].y2 + 1); }
    add(x1, y, x2, r.y2);
    return k;
}
// Splits r into pieces that each lie wholly inside or wholly outside every one
// of n (at most 16) areas: fn(piece, mask), bit i set inside areas[i].
template <class F> void split(const lv_area_t& r, const lv_area_t* areas, int n, F&& fn) {
    int ys[34], ny = 0, xs[34];
    ys[ny++] = r.y1; ys[ny++] = r.y2 + 1;
    for (int i = 0; i < n; ++i) for (int y : {areas[i].y1, areas[i].y2 + 1}) if (y > r.y1 && y <= r.y2) ys[ny++] = y;
    std::sort(ys, ys + ny); ny = int(std::unique(ys, ys + ny) - ys);
    for (int b = 0; b + 1 < ny; ++b) {
        // Every area covers the whole band or none of it.
        const int y1 = ys[b], y2 = ys[b + 1] - 1;
        unsigned band = 0; int nx = 0;
        xs[nx++] = r.x1; xs[nx++] = r.x2 + 1;
        for (int i = 0; i < n; ++i) {
            if (areas[i].y1 > y1 || areas[i].y2 < y2 || areas[i].x1 > r.x2 || areas[i].x2 < r.x1) continue;
            band |= 1u << i;
            for (int x : {areas[i].x1, areas[i].x2 + 1}) if (x > r.x1 && x <= r.x2) xs[nx++] = x;
        }
        std::sort(xs, xs + nx); nx = int(std::unique(xs, xs + nx) - xs);
        for (int s = 0; s + 1 < nx; ++s) {
            const lv_area_t piece{xs[s], y1, xs[s + 1] - 1, y2};
            unsigned mask = 0;
            for (int i = 0; i < n; ++i) if ((band >> i & 1) && areas[i].x1 <= piece.x1 && areas[i].x2 >= piece.x2) mask |= 1u << i;
            fn(piece, mask);
        }
    }
}
// The picker's labels over the blades: the state line, then the tab names.
constexpr const char* picker_labels[2][2] = {{"<  GROUND UNIT", "HUD   DISPLAY   DVR   SYSTEM"},
                                             {"AIR UNIT  >", "VIDEO   RADIO   SERIAL   INFO"}};
void rect(lv_layer_t* layer, int x, int y, int w, int h, const float* rgb, float alpha, int border = 0) {
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = color(rgb); d.bg_opa = border ? lv_opa_t(0) : opacity(alpha);
    d.border_color = color(rgb); d.border_opa = border ? opacity(alpha) : lv_opa_t(0); d.border_width = border;
    lv_area_t a{x, y, x + w - 1, y + h - 1};
    lv_draw_rect(layer, &d, &a);
}
}
View::View(const Controller& controller, int w, int h, const std::string& assets, HudSource* hud)
    : controller_(controller), model_(controller.model()), hud_(hud), width_(w), height_(h), text_(assets + "/canopy-font.kuf", w, h, 512 * 1024), idle_(assets, w, h), bf_atlas_(assets+"/betaflight.kui") {
    if (!hud_) { owned_hud_ = std::make_unique<InlineHud>(w, h, assets); hud_ = owned_hud_.get(); }
    screen_ = lv_screen_active();
    lv_obj_remove_style_all(screen_);
    lv_obj_set_style_bg_opa(screen_, LV_OPA_TRANSP, 0);
    lv_obj_remove_flag(screen_, LV_OBJ_FLAG_SCROLLABLE);
    idle_object_ = lv_obj_create(screen_);
    lv_obj_remove_style_all(idle_object_); lv_obj_set_size(idle_object_, w, h);
    lv_obj_remove_flag(idle_object_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(idle_object_, draw_event, LV_EVENT_DRAW_MAIN, this);
    // Bake native-size alpha strips once. Pulsing changes only their opacity;
    // it neither regenerates glyphs nor asks the HUD worker to redraw wings.
    const int depth = h * 15 / 100;
    for (int side = 0; side < 2; ++side) {
        auto& pixels = edge_pixels_[side]; pixels.resize(size_t(w) * depth);
        for (int y = 0; y < depth; ++y) {
            const float t = float(side ? depth - 1 - y : y) / std::max(1, depth - 1);
            std::fill_n(pixels.data() + size_t(y) * w, w, uint8_t(255 * (1-t) * (1-t)));
        }
        auto& image = edge_images_[side]; image.header.magic = LV_IMAGE_HEADER_MAGIC;
        image.header.cf = LV_COLOR_FORMAT_A8; image.header.w = w; image.header.h = depth;
        image.header.stride = w; image.data_size = pixels.size(); image.data = pixels.data();
        auto* object = edge_objects_[side] = lv_obj_create(screen_);
        lv_obj_remove_style_all(object); lv_obj_remove_flag(object, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_pos(object, 0, side ? h-depth : 0); lv_obj_set_size(object, w, depth);
        lv_obj_add_event_cb(object, draw_event, LV_EVENT_DRAW_MAIN, this);
    }
    picker_ = lv_obj_create(screen_);
    lv_obj_remove_style_all(picker_);
    // Only the two label rows live here (picker_band). Hiding a full-height
    // picker used to invalidate/redraw both complete HUD wings at every
    // open/fold keyframe. Placed, as the others below, by apply_scale().
    lv_obj_remove_flag(picker_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(picker_, draw_event, LV_EVENT_DRAW_MAIN, this);
    lv_obj_add_flag(picker_, LV_OBJ_FLAG_HIDDEN);
    menu_ = lv_obj_create(screen_);
    lv_obj_remove_style_all(menu_);
    lv_obj_set_size(menu_, int(std::lround(w * 0.34f)), h);
    lv_obj_remove_flag(menu_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(menu_, draw_event, LV_EVENT_DRAW_MAIN, this);
    lv_obj_add_flag(menu_, LV_OBJ_FLAG_HIDDEN);
    sync_hud_objects();
    channel_=lv_obj_create(screen_);
    lv_obj_remove_style_all(channel_);
    lv_obj_remove_flag(channel_,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(channel_,draw_event,LV_EVENT_DRAW_MAIN,this);
    lv_obj_add_flag(channel_,LV_OBJ_FLAG_HIDDEN);
    // The idle status word ("Ready", or the live binding state) over the idle
    // artwork, where the artwork used to bake "Ready".
    status_=lv_obj_create(screen_);
    lv_obj_remove_style_all(status_);
    lv_obj_remove_flag(status_,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(status_,draw_event,LV_EVENT_DRAW_MAIN,this);
    lv_obj_add_flag(status_,LV_OBJ_FLAG_HIDDEN);
    clock_=lv_obj_create(screen_);
    lv_obj_remove_style_all(clock_);
    lv_obj_remove_flag(clock_,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(clock_,draw_event,LV_EVENT_DRAW_MAIN,this);
    bf_object_=lv_obj_create(screen_);lv_obj_remove_style_all(bf_object_);
    lv_obj_set_size(bf_object_,w,h);lv_obj_remove_flag(bf_object_,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(bf_object_,draw_event,LV_EVENT_DRAW_MAIN,this);
    lv_obj_move_to_index(bf_object_,1);
    debug_object_=lv_obj_create(screen_);lv_obj_remove_style_all(debug_object_);
    lv_obj_remove_flag(debug_object_,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(debug_object_,draw_event,LV_EVENT_DRAW_MAIN,this);
    // The freestyle tricks: over the HUD and the menu (hidden while it is open), under the gallery.
    tricks_obj_=lv_obj_create(screen_);lv_obj_remove_style_all(tricks_obj_);
    lv_obj_set_size(tricks_obj_,w,h);lv_obj_remove_flag(tricks_obj_,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(tricks_obj_,LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(tricks_obj_,draw_event,LV_EVENT_DRAW_MAIN,this);
    library_obj_=lv_obj_create(screen_);lv_obj_remove_style_all(library_obj_);
    lv_obj_set_size(library_obj_,w,h);lv_obj_remove_flag(library_obj_,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(library_obj_,LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(library_obj_,draw_event,LV_EVENT_DRAW_MAIN,this);
    lv_obj_add_flag(library_obj_,LV_OBJ_FLAG_HIDDEN);
    gallery_=lv_obj_create(screen_);lv_obj_remove_style_all(gallery_);
    lv_obj_set_size(gallery_,w,h);lv_obj_remove_flag(gallery_,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(gallery_,draw_event,LV_EVENT_DRAW_MAIN,this);
    lv_obj_add_flag(gallery_,LV_OBJ_FLAG_HIDDEN);
    // Above everything, in the top right corner the blade never reaches.
    rec_object_=lv_obj_create(screen_);lv_obj_remove_style_all(rec_object_);
    lv_obj_remove_flag(rec_object_,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(rec_object_,draw_event,LV_EVENT_DRAW_MAIN,this);
    fps_object_=lv_obj_create(screen_);lv_obj_remove_style_all(fps_object_);
    lv_obj_remove_flag(fps_object_,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(fps_object_,draw_event,LV_EVENT_DRAW_MAIN,this);
    capture_screen_=lv_obj_create(nullptr);lv_obj_remove_style_all(capture_screen_);
    menu_capture_=lv_obj_create(capture_screen_);lv_obj_remove_style_all(menu_capture_);
    lv_obj_remove_flag(menu_capture_,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(menu_capture_,draw_event,LV_EVENT_DRAW_MAIN,this);
    apply_scale();
}
float View::fit(const std::string& text, float px, float width) const {
    const float advance = text_.canvas_advance(text, px);
    return advance > width && width > 0 ? px * width / advance : px;
}
lv_area_t View::picker_band() const {
    // The labels' extent in mockup units (draw_picker), projected at the
    // scale: from over the state word's cap height to under the tab names.
    const auto frame = canopy::screen_frame(width_, height_);
    const float top = 407 + canopy::kTextState * 0.25f / frame.U - canopy::kTextState / frame.U;
    const float bottom = 427 + canopy::kTextUnit * 0.25f / frame.U + canopy::kTextUnit * 0.35f / frame.U;
    float y1 = float(height_), y2 = 0;
    for (int side = 0; side < 2; ++side) {
        const float reach = 14 + std::max(text_.design_advance(picker_labels[side][0], canopy::kTextState),
                                          text_.design_advance(picker_labels[side][1], canopy::kTextUnit));
        for (float x : {-canopy::kBleed, 14.0f, reach}) for (float y : {top, bottom}) {
            const auto p = canopy::project(width_, height_, side == 0, x, y, ui_scale_);
            y1 = std::min(y1, p.y); y2 = std::max(y2, p.y);
        }
    }
    const int margin = std::max(4, height_ / 108);
    // Room for the names to move with their blade: up when it is picked, down
    // when the other one is (canopy::kLiftPicked, kLiftOther).
    const float lift = canopy::kLiftHalfHeights * height_ * 0.5f;
    const int up = int(std::ceil(lift * canopy::kLiftPicked)), down = int(std::ceil(-lift * canopy::kLiftOther));
    return {0, std::clamp(int(y1) - margin - up, 0, height_ - 1), width_ - 1, std::clamp(int(y2) + margin + down, 0, height_ - 1)};
}
void View::apply_scale() {
    if (applied_scale_ == model_.ui_scale) return;
    applied_scale_ = model_.ui_scale;
    ui_scale_ = std::clamp(model_.ui_scale, 5, 20) / 10.0f;
    const int w = width_, h = height_;
    const float u = unit();
    auto place = [](lv_obj_t* o, int x, int y, int ow, int oh) { lv_obj_set_pos(o, x, y); lv_obj_set_size(o, std::max(1, ow), std::max(1, oh)); };
    const auto band = picker_band();
    place(picker_, 0, band.y1, w, band.y2 - band.y1 + 1);
    // The channel band grows with its words, so its chart keeps its height
    // (the VRX Pro's draw_canopy_ui: share 0.41 x the scale there).
    const int channel_top = h - int(h * std::clamp(0.38f * ui_scale_, 0.22f, 0.9f));
    place(channel_, 0, channel_top, w, h - channel_top);
    // Over the idle status word and the cancel hint under it (draw_status).
    const float px = 45.8f * u, baseline = h * 0.867f;
    const int status_top = std::max(0, int(baseline - px * 1.3f));
    place(status_, 0, status_top, w, std::min(h, int(baseline + px * 1.1f)) - status_top);
    place(clock_, w / 3, 0, w / 3, int(96 * u));
    const int debug_w = std::min(w, int(w / 3 * std::max(1.0f, ui_scale_)));
    place(debug_object_, w - debug_w, h - int(36 * u), debug_w, int(36 * u));
    const int fps_w = std::min(w / 2, int(w / 4 * std::max(1.0f, ui_scale_)));
    place(fps_object_, w - fps_w, 0, fps_w, int(54 * u));
    place(rec_object_, w / 4, h - int(48 * u), w / 2, int(48 * u));
    picker_text_ = {{{1, 1, 0, 0}, {1, 1, 0, 0}}};
    gallery_signature_.clear();
    lv_obj_invalidate(screen_);
}
View::~View() { for(auto& image:thumbnail_images_){lv_image_cache_drop(&image);lv_image_header_cache_drop(&image);} lv_obj_delete(capture_screen_);lv_obj_clean(screen_); drop_menu_snapshot(); }
void View::draw_edge(lv_layer_t* layer, int side) {
    if (!edge_opacity_) return;
    lv_draw_image_dsc_t d; lv_draw_image_dsc_init(&d);
    d.src = &edge_images_[side]; d.recolor_opa = LV_OPA_COVER;
    d.recolor = edge_level_ == 2 ? lv_color_make(255,76,63) : lv_color_make(255,183,38);
    d.opa = edge_opacity_;
    const int depth = edge_images_[side].header.h, y = side ? height_-depth : 0;
    lv_area_t area{0,y,width_-1,y+depth-1}; lv_draw_image(layer,&d,&area);
}
void View::drop_menu_snapshot() {
    if (!menu_snapshot_) return;
    lv_image_cache_drop(menu_snapshot_); lv_image_header_cache_drop(menu_snapshot_);
    lv_draw_buf_destroy(menu_snapshot_); menu_snapshot_ = nullptr;
}
void View::prepare_menu_snapshot() {
    // Live serial counters can change forty times a second. Sample passive
    // content at 4 Hz; button/selection/theme changes still refresh immediately.
    if (menu_snapshot_ && menu_version_ == model_.menu_version && old_tab_ == model_.tab &&
        old_selected_ == model_.selected && old_theme_ == model_.theme && now_ >= menu_snapshot_checked_us_ &&
        now_ - menu_snapshot_checked_us_ < 250000) return;
    menu_snapshot_checked_us_ = now_;
    // Snapshot a derived preview. The View never mutates controller state.
    menu_preview_ = model_; frame_layout_.reset();
    if (model_.stage == MenuStage::Pick) {
        menu_preview_->tab = model_.remembered_section(); menu_preview_->selected = menu_preview_->first_row(now_); menu_preview_->stage = MenuStage::Browse;
    }
    const auto& menu = *menu_preview_;
    std::ostringstream signature;
    signature << menu.side << ':' << menu.tab << ':' << menu.selected << ':' << menu.theme << ':' << menu.ui_scale << ':'
              << (menu.stage == MenuStage::Edit) << ':' << menu.selected_help(now_);
    for (const auto& row : menu.rows(now_)) {
        signature << '\n' << row.id << ':' << row.name << ':' << row.value << ':' << row.disabled << row.editable << row.action << row.heading << menu.pending(row.id);
        for(const auto& option:row.options)signature<<':'<<option;
    }
    const std::string key = signature.str();
    if (menu_snapshot_ && key == menu_snapshot_signature_) {
        // Several queued keys can return to the same selection in one tick.
        // A version change alone must not repaint an unchanged cached blade.
        menu_damage_applied_=true;
        return;
    }
    const float progress = menu_progress_;
    const int active_side = active_menu_side_;
    active_menu_side_ = model_.side; menu_progress_ = 1; capturing_menu_ = true;
    lv_obj_set_pos(menu_, active_menu_side_ ? width_ - lv_obj_get_width(menu_) : 0, 0);
    // Stable browsing changes only selected/value rows and their help text.
    // Patch those bands into the cached blade. Scrolling, editing and geometry
    // changes use a fresh capture, with exact pixel damage determined below.
    if(menu_snapshot_ && menu_cached_model_ && menu_cached_layout_ && progress==1 && menu.stage==MenuStage::Browse &&
       menu_cached_model_->stage==MenuStage::Browse && menu.side==menu_cached_model_->side &&
       menu.tab==menu_cached_model_->tab && menu.theme==menu_cached_model_->theme &&
       menu.ui_scale==menu_cached_model_->ui_scale && menu.side_tabs()==menu_cached_model_->side_tabs()) {
        const auto reveal=menu_reveal(1);
        const int w=reveal.x2-reveal.x1+1,h=reveal.y2-reveal.y1+1;
        const auto& before=*menu_cached_layout_;
        const auto after=menu_layout(menu,w,h);
        if(before.start==after.start && before.rows.size()==after.rows.size() &&
           std::min(int(before.rows.size()),before.start+before.visible)==std::min(int(after.rows.size()),after.start+after.visible)) {
            std::vector<lv_area_t> bands;
            for(int i=after.start;i<std::min(int(after.rows.size()),after.start+after.visible);++i) {
                const auto& a=before.rows[i];const auto& b=after.rows[i];
                const bool changed=(i==menu.selected)!=(i==menu_cached_model_->selected) ||
                    std::tie(a.id,a.name,a.value,a.heading,a.disabled,a.editable,a.action)!=std::tie(b.id,b.name,b.value,b.heading,b.disabled,b.editable,b.action) ||
                    menu.pending(b.id)!=menu_cached_model_->pending(a.id);
                if(changed) {
                    const int top=reveal.y1+after.top(i);
                    bands.push_back({reveal.x1,std::max(0,top-2),reveal.x2,std::min(height_-1,top+after.heights[i]+2)});
                }
            }
            if(before.help_lines!=after.help_lines) bands.push_back({reveal.x1,
                std::max(0,reveal.y1+int(std::floor(std::min(before.help_y,after.help_y)-24*after.u))),reveal.x2,reveal.y2});
            bool ok=true;
            capture_layout_=&after;
            lv_image_cache_drop(menu_snapshot_);
            for(const auto& a:bands) {
                lv_obj_set_pos(menu_capture_,a.x1,a.y1);lv_obj_set_size(menu_capture_,w,a.y2-a.y1+1);
                auto* part=lv_snapshot_take(menu_capture_,LV_COLOR_FORMAT_ARGB8888);
                if(!part) {ok=false;break;}
                for(int row=0;row<int(part->header.h);++row)
                    std::memcpy(menu_snapshot_->data+(a.y1+row)*menu_snapshot_->header.stride,
                                part->data+row*part->header.stride,w*4);
                lv_draw_buf_destroy(part);lv_obj_invalidate_area(menu_,&a);
            }
            capture_layout_=nullptr;
            if(ok) {
                menu_cached_layout_=after;
                menu_cached_model_=menu;menu_snapshot_signature_=key;++menu_snapshot_count_;menu_damage_applied_=true;
                capturing_menu_=false;menu_progress_=progress;active_menu_side_=active_side;return;
            }
        }
    }
    auto* previous_snapshot=menu_snapshot_;
    // Preserve the original translucent panel over the video. Cache only the
    // settled layout; moving panels are laid out in their interpolated bounds.
    const auto bounds=menu_reveal(1);
    const auto layout=menu_layout(menu,bounds.x2-bounds.x1+1,bounds.y2-bounds.y1+1);
    capture_layout_=&layout;
    menu_snapshot_ = lv_snapshot_take(menu_, LV_COLOR_FORMAT_ARGB8888);
    capture_layout_=nullptr;
    capturing_menu_ = false; menu_progress_ = progress; active_menu_side_ = active_side;
    lv_obj_set_pos(menu_, active_side ? width_ - lv_obj_get_width(menu_) : 0, 0);
    if (menu_snapshot_) {
        menu_cached_model_=menu;menu_cached_layout_=layout;
        menu_snapshot_signature_ = key; ++menu_snapshot_count_;
        if(previous_snapshot && previous_snapshot->header.w==menu_snapshot_->header.w &&
           previous_snapshot->header.h==menu_snapshot_->header.h) {
            // A selection/value change usually affects two rows and the help
            // text. Retain all other pixels instead of repainting the blade.
            std::vector<lv_area_t> damage;
            const int w=menu_snapshot_->header.w,h=menu_snapshot_->header.h;
            const int ox=lv_obj_get_x(menu_),oy=lv_obj_get_y(menu_);
            for(int row=0;row<h;++row) {
                const auto* old=reinterpret_cast<const uint32_t*>(previous_snapshot->data+row*previous_snapshot->header.stride);
                const auto* fresh=reinterpret_cast<const uint32_t*>(menu_snapshot_->data+row*menu_snapshot_->header.stride);
                const int left=equal_prefix(old,fresh,w);if(left==w)continue;
                int right=w-1;
                while(right>left && old[right]==fresh[right])--right;
                lv_area_t a{ox+left,oy+row,ox+right,oy+row};
                if(!damage.empty() && a.y1<=damage.back().y2+8) {
                    auto& last=damage.back();last.x1=std::min(last.x1,a.x1);last.x2=std::max(last.x2,a.x2);last.y2=a.y2;
                } else damage.push_back(a);
            }
            if(damage.size()>24)lv_obj_invalidate(menu_);
            else for(const auto& a:damage)lv_obj_invalidate_area(menu_,&a);
            menu_damage_applied_=true;
        } else lv_obj_invalidate(menu_);
    }
    if(previous_snapshot) {
        lv_image_cache_drop(previous_snapshot);lv_image_header_cache_drop(previous_snapshot);lv_draw_buf_destroy(previous_snapshot);
    }
}
void View::draw_event(lv_event_t* e) {
    auto* self = static_cast<View*>(lv_event_get_user_data(e));
    auto* target = lv_event_get_target(e);
    auto* layer = lv_event_get_layer(e);
    const auto started = monotonic_us();
    if (target == self->idle_object_) self->draw_idle(layer);
    else if (target == self->edge_objects_[0] || target == self->edge_objects_[1])
        self->draw_edge(layer, target == self->edge_objects_[0] ? 0 : 1);
    else if (target == self->menu_ || target == self->menu_capture_) self->draw_menu(layer);
    else if (target == self->picker_) self->draw_picker(layer);
    else if (target == self->channel_) self->draw_channel(layer);
    else if (target == self->status_) self->draw_status(layer);
    else if (target == self->clock_) {
        const float u=self->unit(), size=24.0f*u;
        const float x=(self->width_-self->text_.canvas_advance(self->clock_text_,size))/2;
        self->text_.canvas(layer,self->clock_text_,x,36.0f*u,size,false,hud_theme_at(self->model_.theme).text,.9f);
    }
    else if (target == self->rec_object_) self->draw_rec(layer);
    else if(target==self->bf_object_ && self->bf_visible_) self->bf_atlas_.draw(layer,self->bf_grid_,self->width_,self->height_,color(hud_theme_at(self->model_.theme).text));
    else if(target==self->debug_object_) self->text_.canvas(layer,self->debug_text_,self->width_-18*self->unit(),self->height_-12*self->unit(),
        self->fit(self->debug_text_,18.0f*self->unit(),lv_obj_get_width(self->debug_object_)-18*self->unit()),true,hud_theme_at(self->model_.theme).quiet,1);
    else if(target==self->gallery_) self->draw_gallery(layer);
    else if(target==self->tricks_obj_) self->draw_tricks(layer);
    else if(target==self->library_obj_) self->draw_library(layer);
    else if(target==self->fps_object_) self->text_.canvas(layer,self->fps_text_,self->width_-18*self->unit(),32.0f*self->unit(),
        self->fit(self->fps_text_,20.0f*self->unit(),lv_obj_get_width(self->fps_object_)-18*self->unit()),true,hud_theme_at(self->model_.theme).text,1);
    else for (size_t i = 0; i < self->hud_objects_.size(); ++i) if (target == self->hud_objects_[i]) { self->draw_hud(layer, i); break; }
    // --profile: where a frame's drawing goes, by part.
    const auto& huds = self->hud_objects_;
    const int part = target == self->idle_object_ ? 0 : target == self->picker_ ? 2 :
                     std::find(huds.begin(), huds.end(), target) != huds.end() ? 1 : 3;
    self->draw_us_[part] += monotonic_us() - started;
}
void View::plan_solid_ground() {
    solids_ = 0;
    // Only the live, moving blade (a settled one is its snapshot image), and
    // nothing drawn below it there.
    if (menu_progress_ <= 0 || menu_progress_ >= 1 || model_.channel_open || lv_obj_has_flag(menu_, LV_OBJ_FLAG_HIDDEN) ||
        edge_opacity_ || LV_USE_OS != LV_OS_NONE || idle_.paints(model_, now_) || bf_visible_) return;
    const lv_opa_t ground = opacity(0.94f * std::min(1.0f, menu_progress_ * 1.6f));
    if (ground <= LV_OPA_MIN || ground >= LV_OPA_MAX) return;
    const auto reveal = menu_reveal(menu_progress_);
    // The picker labels fade below the blade: their band keeps the general
    // path.
    lv_area_t band; lv_obj_get_coords(picker_, &band);
    if (!lv_obj_has_flag(picker_, LV_OBJ_FLAG_HIDDEN)) {
        if (reveal.y1 < band.y1) solid_[solids_++] = {reveal.x1, reveal.y1, reveal.x2, std::min(reveal.y2, band.y1 - 1)};
        if (reveal.y2 > band.y2) solid_[solids_++] = {reveal.x1, std::max(reveal.y1, band.y2 + 1), reveal.x2, reveal.y2};
    } else solid_[solids_++] = reveal;
    // No HUD region below either.
    for (size_t i = 0; i < hud_objects_.size(); ++i) {
        if (!hud_drawn_at(i)) continue;
        lv_area_t area, overlap; lv_obj_get_coords(hud_objects_[i], &area);
        for (int j = 0; j < solids_; ++j) if (intersect(overlap, area, solid_[j])) { solids_ = 0; return; }
    }
    const lv_color_t c = color(hud_theme_at(model_.theme).ground);
    // The ground over the cleared buffer: itself.
    solid_argb_ = kestrel_argb_mix(uint32_t(ground) << 24 | uint32_t(c.red) << 16 | uint32_t(c.green) << 8 | c.blue, 0);
}
bool View::store_solid_ground(lv_layer_t* layer) {
    auto* buf = layer->draw_buf;
    if (!solids_ || capturing_menu_ || !buf || buf->header.cf != LV_COLOR_FORMAT_ARGB8888) return false;
    // Every queued task has drawn (one synchronous software unit): the
    // buffer is final below the blade.
    for (auto* t = layer->draw_task_head; t; t = t->next) if (t->state != LV_DRAW_TASK_STATE_READY) return false;
    const int stride = int(buf->header.stride / 4);
    for (int i = 0; i < solids_; ++i) {
        lv_area_t a;
        if (!intersect(a, solid_[i], layer->_clip_area)) continue;
        auto* first = reinterpret_cast<uint32_t*>(buf->data + size_t(a.y1 - layer->buf_area.y1) * buf->header.stride) + (a.x1 - layer->buf_area.x1);
        for (int y = 0; y <= a.y2 - a.y1; ++y) std::fill_n(first + size_t(y) * stride, a.x2 - a.x1 + 1, solid_argb_);
    }
    return true;
}
bool View::hud_drawn_at(size_t i) const {
    // As draw_hud() decides; hidden objects are not drawn at all.
    const auto role = hud_layout_.regions[i].role;
    return !lv_obj_has_flag(hud_objects_[i], LV_OBJ_FLAG_HIDDEN) && hud_->image(i) && model_.hud_visible() &&
           !(menu_progress_ > 0 && ((role == hud_ipc::Role::LeftWing && active_menu_side_ == 0) ||
                                    (role == hud_ipc::Role::RightWing && active_menu_side_ == 1)));
}
void View::draw_idle(lv_layer_t* layer) {
    idle_.draw(layer, model_, now_);
}
void View::sync_hud_objects() {
    if (hud_layout_ == hud_->layout()) return;
    for (auto* object : hud_objects_) lv_obj_delete(object);
    hud_objects_.clear(); hud_layout_ = hud_->layout(); motion_offset_={};
    for (size_t i = 0; i < hud_layout_.regions.size(); ++i) {
        const auto& r = hud_layout_.regions[i]; auto* object = lv_obj_create(screen_);
        lv_obj_remove_style_all(object); lv_obj_remove_flag(object, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_pos(object, r.x, r.y); lv_obj_set_size(object, r.width, r.height);
        lv_obj_add_event_cb(object, draw_event, LV_EVENT_DRAW_MAIN, this);
        // HUD is below picker/menu, including when a worker reconnects.
        lv_obj_move_to_index(object, int(i + (bf_object_?2:1))); hud_objects_.push_back(object);
    }
}
void View::draw_hud(lv_layer_t* layer, size_t index) {
    const auto* image = hud_->image(index); if (!image || !model_.hud_visible()) return;
    const auto& r = hud_layout_.regions.at(index);
    if (menu_progress_ > 0 && ((r.role == hud_ipc::Role::LeftWing && active_menu_side_ == 0) ||
                             (r.role == hud_ipc::Role::RightWing && active_menu_side_ == 1))) return;
    lv_draw_image_dsc_t d; lv_draw_image_dsc_init(&d); d.src = image; d.opa = LV_OPA_COVER;
    lv_area_t area; lv_obj_get_coords(hud_objects_[index],&area);
    lv_draw_image(layer, &d, &area);
}
void View::draw_picker(lv_layer_t* layer) {
    const auto& th = hud_theme_at(model_.theme);
    // In with the canopy's wake, out as a blade unfolds (and back as it folds).
    const float alpha = (1 - menu_progress_) * wake_;
    // Mockup rows: the same at any scale (sizes and rows both grow with it).
    const auto frame = canopy::screen_frame(width_, height_);
    text_.set_scale(ui_scale_);
    for (int side = 0; side < 2; ++side) {
        const bool selected = side == model_.side;
        text_.collect_bounds(&picker_text_[side]);
        // Lifted or lowered with their blade, as on the VRX Pro, where they
        // are set in the blade's own space.
        text_.panel(layer, picker_labels[side][0], side == 0, 14,
                    407 + canopy::kTextState * 0.25f / frame.U,
                    canopy::kTextState, side != 0, selected ? th.accent : th.quiet, alpha, lift_px_[side]);
        text_.panel(layer, picker_labels[side][1], side == 0, 14,
                    427 + canopy::kTextUnit * 0.25f / frame.U,
                    canopy::kTextUnit, side != 0, selected ? th.text : th.quiet, alpha * (selected ? 0.85f : 0.6f), lift_px_[side]);
    }
    text_.collect_bounds(nullptr);
    text_.set_scale(1);
}
void View::draw_channel(lv_layer_t* layer) {
    // RADIO > Channel's page, as the VRX Pro's shows it (hud/osd_channel.cpp):
    // what the cursor is on and the link's channel and mode across the top,
    // then AUTO and each channel's level and 30 s peak.
    const auto& scan=model_.backend.channels;
    const auto& theme=hud_theme_at(model_.theme);
    const float u=unit();
    const int top=lv_obj_get_y(channel_), pad=int(28*u), bottom=height_-int(108*u);
    const float amber[]={.95f,.79f,.30f}, danger[]={.93f,.33f,.28f};
    rect(layer,0,top,width_,height_-top,theme.ground,.94f);
    // Words never run off the band's right edge: a long one is set smaller.
    auto label=[&](const std::string& s,float x,float y,float size,const float* rgb,float alpha=1) {
        text_.canvas(layer,s,x,y,fit(s,size*u,width_-pad-x),false,rgb,alpha);
    };
    const int cursor=model_.channel_mhz;
    const bool on_auto=cursor<=0;
    // The top line: the cursor's, and on the right where the link is.
    const std::string link=channel_link_text(scan);
    label(link,width_-pad-text_.canvas_advance(link,18*u),top+40*u,18,theme.quiet);
    if(on_auto) {
        const auto now=monotonic_us();
        const bool refused=model_.channel_refused_us && now>=model_.channel_refused_us && now-model_.channel_refused_us<3000000;
        label(channel_auto_text(scan),pad,top+40*u,22,
              !scan.auto_channels?(refused?danger:theme.quiet):theme.text);
    } else {
        const ChannelReading* selected=nullptr;
        for(const auto& c:scan.readings) if(c.mhz==cursor) selected=&c;
        std::string line=std::to_string(cursor)+" MHz";
        if(selected) line+=selected->dbm?"   "+std::to_string(selected->dbm)+" dBm, 30 s peak "+std::to_string(selected->peak_dbm):
                                         std::string("   NOT MEASURED");
        if(selected) line+="   "+selected->rule;
        label(line,pad,top+40*u,23,theme.text);
    }
    // AUTO, a slot of its own: lit while AUTO or AUTO HOP (RADIO > Channel
    // Hop) is in force, greyed where not offered.
    const int chart_top=top+int(78*u), chart_height=bottom-chart_top;
    const float slot_w=56*u;
    {
        const int x=pad, w=int(slot_w-10*u);
        const bool on=scan.mode>=0, chosen=cursor==Model::kChannelAuto;
        rect(layer,x,chart_top,w,chart_height,on?theme.text:theme.quiet,on?.30f:scan.auto_channels?.14f:.05f);
        if(chosen) rect(layer,x-int(2*u),chart_top-int(4*u),w+int(4*u),chart_height+int(8*u),theme.accent,1,std::max(1,int(2*u)));
        label("AUTO",x,bottom+26*u,14,on?theme.text:theme.quiet,scan.auto_channels?1:.5f);
    }
    const float left=pad+slot_w+20*u, right=width_-pad, pitch=(right-left)/std::max<size_t>(1,scan.readings.size());
    auto bar_y=[&](int dbm) {return bottom-int(std::clamp((dbm+110)/60.0f,0.0f,1.0f)*chart_height);};
    if(scan.readings.empty()) label("SCANNING",left+(right-left)/2-60*u,chart_top+chart_height/2,22,theme.quiet);
    for(size_t i=0;i<scan.readings.size();++i) {
        const auto& c=scan.readings[i]; const int x=int(left+i*pitch), w=std::max(2,int(pitch)-4);
        const bool chosen=c.mhz==cursor;
        if(c.dbm) {
            const float* hue=c.dbm<=-88?theme.data:c.dbm<=-80?amber:danger;
            rect(layer,x,bar_y(c.dbm),w,bottom-bar_y(c.dbm),hue,scan.fresh?.8f:.25f);
        } else rect(layer,x,bottom-int(8*u),w,int(8*u),theme.quiet,.5f,std::max(1,int(u)));   // not measured: an outline
        if(c.peak_dbm) rect(layer,x,bar_y(c.peak_dbm),w,std::max(1,int(2*u)),theme.text,.65f);
        if(chosen) rect(layer,x-int(2*u),chart_top-int(4*u),w+int(4*u),chart_height+int(8*u),theme.accent,1,std::max(1,int(2*u)));
        if(c.mhz==scan.current_mhz) label("LINK",x,chart_top-12*u,14,theme.accent);
        if(chosen || i%std::max<size_t>(1,scan.readings.size()/12)==0)
            label(std::to_string(c.mhz),x,bottom+26*u,14,theme.quiet);
    }
    label("LEFT / RIGHT  Select     UP  Quietest     DOWN  Current     OK  Apply     BACK  Close",pad,height_-46*u,20,theme.text);
    label(!scan.fresh?"Scan stale; waiting for radio":model_.feedback,pad,height_-17*u,18,theme.quiet);
}
void View::draw_rec(lv_layer_t* layer) {
    // REC at the bottom centre, small, as the VRX Pro draws it (hud/hud_strip.cpp):
    // a red dot, REC in the quiet colour, the time in the theme's text; or why a
    // recording went off, in amber.
    if (rec_time_.empty() && rec_why_.empty()) return;
    const auto& theme = hud_theme_at(model_.theme);
    static const float red[] = {1.0f, 0.30f, 0.25f}, amber[] = {1.0f, 0.72f, 0.15f};
    const float u = unit(), size = 18.0f * u, gap = size * 0.45f, baseline = height_ - 18.0f * u;
    const int dot = std::max(2, int(size * 0.45f));
    const std::string& word = rec_time_.empty() ? rec_why_ : std::string("REC");
    const float word_w = text_.canvas_advance(word, size);
    const float time_w = rec_time_.empty() ? 0.0f : gap + text_.canvas_advance(rec_time_, size);
    const float total = dot + gap + word_w + time_w;
    float x = (width_ - total) / 2;
    // A plate in the canopy's ground colour behind it, so it reads over a
    // grey or white picture as well as a dark one (as hud/hud_strip.cpp).
    const float pad = size * 0.55f;
    rect(layer, int(x - pad), int(baseline - size * 1.00f), int(total + 2 * pad), int(size * 1.30f), theme.ground, 0.62f);
    rect(layer, int(x), int(baseline - size * 0.70f), dot, dot, red, 1);
    x += dot + gap;
    if (rec_time_.empty()) { text_.canvas(layer, word, x, baseline, size, false, amber, 1); return; }
    text_.canvas(layer, word, x, baseline, size, false, theme.quiet, 1);
    text_.canvas(layer, rec_time_, x + word_w + gap, baseline, size, false, theme.text, 1);
}

void View::draw_status(lv_layer_t* layer) {
    // Where the artwork used to bake "Ready": the idle word ("HD Ready"), same
    // font, size and place, or the pairing window's headline and the line
    // under it, in every receiver's words (ui/idle_screen.hpp).
    const auto& theme = hud_theme_at(model_.theme);
    const float px = 45.8f * unit(), baseline = height_ * 0.867f;
    const int ts = std::max(1, int(2.57f * unit() + 0.5f));
    static const float shadow[] = {0, 0, 0.05f};
    auto shadowed = [&](const std::string& s, float x, float y, float size, const float* rgb, float soft) {
        text_.canvas(layer, s, x, y, size, false, shadow, 0.35f * soft, 2 * ts, 2 * ts);
        text_.canvas(layer, s, x, y, size, false, shadow, 0.60f * soft, ts, ts);
        text_.canvas(layer, s, x, y, size, false, rgb, 1.0f);
    };
    const BindText bind = bind_text(model_.bind_state, model_.bind_secs_left, model_.bind_peer);
    if (bind.head.empty()) {
        const IdleReady r = idle_ready();
        const std::string lead = std::string(r.lead) + " ";
        const float lw = text_.canvas_advance(lead, px), x = (width_ - lw - text_.canvas_advance(r.word, px)) / 2 + title_dx_;
        shadowed(lead, x, baseline, px, theme.text, 1);
        shadowed(r.word, x + lw, baseline, px, theme.accent, 1);
        return;
    }
    shadowed(bind.head, (width_ - text_.canvas_advance(bind.head, px)) / 2 + title_dx_, baseline, px, theme.accent, 1);
    const float cpx = px * 0.52f, cby = baseline + px * 0.62f;
    shadowed(bind.sub, (width_ - text_.canvas_advance(bind.sub, cpx)) / 2 + title_dx_, cby, cpx, theme.quiet, 0.9f);
}
void View::draw_gallery(lv_layer_t* layer) {
    // As the VRX Pro's gallery: its words and controls follow UI Scaling (uw),
    // its pictures - the grid of previews - keep their size (u). Words are
    // set smaller where they would run out of their tile or the screen, and
    // a dialog grows with its words only as far as the screen has room.
    const auto& theme=hud_theme_at(model_.theme);const float u=height_/1080.0f,uw=unit();
    const bool playing=model_.scene==SceneMode::GalleryPlayback;
    auto label=[&](const std::string& s,float x,float y,float size,const float* rgb,float right=0) {
        // x, y: pixels; size: 1080p pixels at 1.0x; right: where it must end.
        text_.canvas(layer,s,x,y,fit(s,size*uw,(right>0?right:width_-24*u)-x),false,rgb,1);
    };
    if(playing) {
        const float bar=140*uw;
        rect(layer,0,0,width_,int(bar),theme.ground,.88f);
        const std::string state=model_.backend.playback_seeking?"SEEKING":model_.backend.playback_paused?"PAUSED":"PLAYBACK";
        label(state,32*u,42*uw,26,theme.accent);
        label(model_.backend.media.playback_id,32*u+text_.canvas_advance(state,26*uw)+40*uw,42*uw,22,theme.text);
        const auto elapsed=model_.backend.playback_position_us/1000000,total=model_.backend.playback_duration_us/1000000;
        label(std::to_string(elapsed)+" / "+std::to_string(total)+" s   LEFT/RIGHT: keyframe   OK: pause/resume   BACK: gallery   DOWN: bar   UP: HUD " + std::string(!model_.backend.playback_hud?"UNAVAILABLE":model_.playback_hud_enabled?"ON":"OFF"),32*u,82*uw,20,theme.text);
        const int left=int(32*u),right=width_-left;
        const auto duration=model_.backend.playback_duration_us;
        const double progress=duration?double(std::min(model_.backend.playback_position_us,duration))/duration:0;
        const int head=left+int((right-left)*progress);
        const int track=std::max(2,int(6*uw));
        rect(layer,left,int(108*uw),right-left,track,theme.quiet,.65f);
        if(head>left)rect(layer,left,int(108*uw),head-left,track,theme.accent,1);
        rect(layer,std::clamp(head-track/2,left,right-track),int(101*uw),track,int(20*uw),theme.text,1);
        if(!model_.backend.playback_error.empty())label(model_.backend.playback_error,32*u,bar+35*uw,24,theme.accent);
        else if(!model_.backend.playback_telemetry_error.empty())label("Recorded HUD unavailable",32*u,bar+35*uw,24,theme.accent);
        return;
    }
    rect(layer,0,0,width_,height_,theme.ground,.95f);
    label("RECORDINGS",48*u,70*uw,36,theme.accent);
    const auto& clips=model_.backend.recordings;
    if(clips.empty())label("No recordings in this folder",48*u,180*u,28,theme.text);
    const int selected=std::clamp(model_.gallery_selected,0,std::max(0,int(clips.size())-1));
    const int start=selected/6*6;
    // The grid sits between the title and the key line, which grow with uw.
    const float grid_top=std::max(130*u,70*uw+40*u),grid_bottom=std::min(1000*u,height_-80*uw-24*u);
    const float tile_h=std::min(230*u,(grid_bottom-grid_top-2*35*u)/3),pitch=tile_h+35*u;
    const int border=std::max(1,int(2*uw));
    for(int i=start;i<std::min(start+6,int(clips.size()));++i) {
        const int slot=i-start;const float x=(48+(slot%2)*920)*u,y=grid_top+(slot/2)*pitch;
        rect(layer,int(x),int(y),int(880*u),int(tile_h),theme.quiet,.12f);
        if(i==selected)rect(layer,int(x),int(y),int(880*u),int(tile_h),theme.accent,1,border);
        if(thumbnails_[slot]) {
            lv_draw_image_dsc_t d;lv_draw_image_dsc_init(&d);d.src=&thumbnail_images_[slot];
            const auto& image=*thumbnails_[slot];
            lv_area_t area{int(x+20*u),int(y+25*u),int(x+20*u)+image.width-1,int(y+25*u)+image.height-1};
            lv_draw_image(layer,&d,&area);
        } else label("NO PREVIEW",x+40*u,y+tile_h*0.53f,20,theme.quiet,x+345*u);
        // The words beside the preview share the tile's height.
        const float tx=x+365*u,tr=x+860*u,line=std::min(tile_h/3.4f,64*uw);
        label(clips[i].name,tx,y+tile_h*0.27f,19,theme.text,tr);
        label(std::to_string(clips[i].bytes/(1024*1024))+" MiB",tx,y+tile_h*0.27f+line,23,theme.quiet,tr);
        label("OK  PLAY",tx,y+tile_h*0.27f+2*line,20,i==selected?theme.accent:theme.quiet,tr);
    }
    label("ARROWS  Select     OK  Play     REC  Actions     BACK  Live video",48*u,height_-80*uw,24,theme.text);
    label(model_.feedback,48*u,height_-35*uw,20,theme.quiet);
    // A dialog: designed 1140 wide at 1080p, its contents in its own units
    // (k), centred, as large as the scale asks and the screen allows.
    struct Dialog { float k,x,y; };
    auto dialog=[&](float design_h) {
        const float k=std::min({uw,width_*0.96f/1140,height_*0.96f/design_h});
        Dialog d{k,(width_-1140*k)/2,(height_-design_h*k)/2};
        rect(layer,0,0,width_,height_,theme.ground,.65f);
        rect(layer,int(d.x),int(d.y),int(1140*k),int(design_h*k),theme.ground,1);
        rect(layer,int(d.x),int(d.y),int(1140*k),int(design_h*k),theme.accent,1,std::max(1,int(2*k)));
        return d;
    };
    auto say=[&](const Dialog& d,const std::string& s,float x,float y,float size,const float* rgb) {
        // x, y in the dialog's design units (its top left at 0,0).
        text_.canvas(layer,s,d.x+x*d.k,d.y+y*d.k,fit(s,size*d.k,(1090-x)*d.k),false,rgb,1);
    };
    auto box=[&](const Dialog& d,float x,float y,float w,float h,const float* rgb,int edge) {
        rect(layer,int(d.x+x*d.k),int(d.y+y*d.k),int(w*d.k),int(h*d.k),rgb,1,std::max(1,int(edge*d.k)));
    };
    if(model_.backend.export_busy) {
        const auto d=dialog(430);
        say(d,"EXPORT WITH HUD",50,65,32,theme.text);
        auto name=model_.backend.export_file;
        if(name.size()>64)name=name.substr(0,61)+"...";
        say(d,name,50,125,24,theme.text);
        say(d,model_.backend.export_message,50,185,22,theme.quiet);
        const auto progress=std::clamp(model_.backend.export_percent,0,100);
        rect(layer,int(d.x+50*d.k),int(d.y+240*d.k),int(940*d.k),std::max(2,int(10*d.k)),theme.quiet,.5f);
        if(progress)rect(layer,int(d.x+50*d.k),int(d.y+240*d.k),int(940*d.k*progress/100),std::max(2,int(10*d.k)),theme.accent,1);
        say(d,std::to_string(progress)+"%",1010,255,24,theme.text);
        say(d,"BACK  Cancel export",50,385,24,theme.text);
        return;
    }
    if(!model_.gallery_action_name.empty() && model_.gallery_delete_name.empty()) {
        const auto d=dialog(480);
        say(d,"RECORDING ACTIONS",50,65,32,theme.text);
        const auto& name=model_.gallery_action_name;
        say(d,name.size()>70?name.substr(0,32)+"..."+name.substr(name.size()-32):name,50,120,24,theme.text);
        for(int i=0;i<2;++i) {
            const bool chosen=i==int(model_.gallery_action);
            const bool available=i || model_.recording_export_available();
            const float y=155+i*95;
            box(d,50,y,1040,80,chosen?theme.accent:theme.quiet,chosen?3:1);
            say(d,i?"DELETE":"EXPORT WITH HUD",80,y+52,28,available?theme.text:theme.quiet);
            if(!available)say(d,"UNAVAILABLE",790,y+50,20,theme.quiet);
        }
        if(!model_.feedback.empty())say(d,model_.feedback,50,395,20,theme.quiet);
        say(d,"ARROWS  Select     OK  Choose     BACK / REC  Close",50,450,20,theme.text);
    }
    if(!model_.gallery_delete_name.empty()) {
        const auto d=dialog(430);
        say(d,"Delete this recording?",50,65,32,theme.text);
        const auto& name=model_.gallery_delete_name;
        say(d,name.size()>70?name.substr(0,32)+"..."+name.substr(name.size()-32):name,50,125,24,theme.text);
        say(d,"Video, thumbnail and recorded HUD data will be removed.",50,180,20,theme.quiet);
        for(int i=0;i<2;++i) {
            const bool chosen=bool(i)==model_.gallery_delete_chosen;
            const float x=50+i*560;
            box(d,x,235,480,85,chosen?theme.accent:theme.quiet,chosen?3:1);
            say(d,i?"DELETE":"CANCEL",x+155,290,28,chosen?theme.accent:theme.text);
        }
        say(d,"LEFT / RIGHT  Choose     OK  Confirm     BACK  Cancel",50,385,20,theme.text);
    }
}
lv_area_t View::menu_reveal(float progress) const {
    const float p = std::clamp(progress, 0.0f, 1.0f), e = p * p * (3 - 2 * p);
    const float fh = std::tan(0.785f / 2) * 3.2f;
    const float top = (fh - canopy::screen_frame(width_, height_).MY(456)) / (2 * fh) * height_;
    const int y = int(std::lround(top + (height_ * 0.06f - top) * e));
    const int h = int(std::lround(height_ - top + (height_ * 0.92f - (height_ - top)) * e));
    const int w = int(std::lround(width_ * (0.31f + 0.03f * e)));
    const int x = active_menu_side_ ? width_ - w : 0;
    return {x, y, x + w - 1, y + h - 1};
}
View::MenuLayout View::menu_layout(const Model& menu_model,int w,int h) const {
    const float u=height_/1080.0f*menu_model.ui_scale/10.0f;
    const int pad=int(22*u),row_h=int(50*u),list_top=pad+int(78*u);
    const auto rows=menu_model.rows(now_);
    const int extra=menu_model.stage==MenuStage::Edit?int(80*u):0;
    std::vector<std::string> help_lines;
    std::istringstream paragraphs(menu_model.selected_help(now_));
    std::string paragraph;
    while (std::getline(paragraphs, paragraph) && help_lines.size() < 10) {
        std::istringstream words(paragraph); std::string word, line;
        while (words >> word) {
            const auto candidate = line.empty() ? word : line + " " + word;
            if (!line.empty() && text_.canvas_advance(candidate,18*u) > w - 2 * pad) {
                help_lines.push_back(line); line.clear();
                if (help_lines.size() >= 10) break;
            }
            line = line.empty() ? word : line + " " + word;
        }
        if (!line.empty() && help_lines.size() < 10) help_lines.push_back(line);
    }
    const float help_y = h - pad - 18 * 1.4f * u * help_lines.size();
    const float list_bottom = help_y - 20 * u;
    const int n = int(rows.size()), selected = menu_model.selected;
    std::vector<int> heights(rows.size(), row_h);
    std::vector<std::vector<std::string>> wrapped(rows.size());
    const float list_size = kListText * u, line_h = list_size * 1.4f;
    bool taller = false;
    for (int i = 0; i < n; ++i) {
        if (rows[i].heading || rows[i].id != "caps") continue;
        wrapped[i] = wrap_list(rows[i].value, w - 2 * pad, [&](const std::string& t) { return text_.canvas_advance(t, list_size); });
        heights[i] = std::max(row_h, int(std::ceil(line_h * wrapped[i].size() + row_h - line_h)));
        taller = taller || heights[i] > row_h;
    }
    const int room = int(list_bottom - list_top - extra);
    int visible = std::clamp(room / row_h, 3, 16);
    int start = std::clamp(selected - (visible - 1) / 2, 0, std::max(0, n - visible));
    if (taller) {
        // Rows of their own heights: the selected one in, then as many as fit
        // after it, then before it.
        auto span = [&](int a, int b) { int t = 0; for (int r = a; r < b; ++r) t += heights[r]; return t; };
        while (start < selected && span(start, selected + 1) > room) ++start;
        int used = 0; visible = 0;
        while (start + visible < n && visible < 16 && (used + heights[start + visible] <= room || start + visible <= selected))
            used += heights[start + visible++];
        while (start > 0 && start + visible >= n && visible < 16 && used + heights[start - 1] <= room) { --start; ++visible; used += heights[start]; }
    }
    return {u,help_y,pad,row_h,list_top,extra,start,visible,rows,help_lines,heights,wrapped};
}
void View::draw_menu(lv_layer_t* layer) {
    const auto& menu_model = menu_preview_ ? *menu_preview_ : model_;
    const auto& th = hud_theme_at(model_.theme);
    const auto reveal = menu_reveal(menu_progress_);
    const int x = reveal.x1, y = reveal.y1, w = reveal.x2 - x + 1, h = reveal.y2 - y + 1;
    if (!capturing_menu_ && menu_snapshot_ && menu_progress_ == 1) {
        lv_draw_image_dsc_t d; lv_draw_image_dsc_init(&d); d.src = menu_snapshot_;
        lv_area_t image_area{active_menu_side_ ? width_ - lv_obj_get_width(menu_) : 0, 0, 0, height_ - 1};
        image_area.x2 = image_area.x1 + int(menu_snapshot_->header.w) - 1;
        lv_draw_image(layer, &d, &image_area);
        return;
    }
    if(!capture_layout_ && (!frame_layout_ || frame_layout_->model!=&menu_model ||
                            frame_layout_->width!=w || frame_layout_->height!=h))
        frame_layout_=FrameLayout{&menu_model,w,h,menu_layout(menu_model,w,h)};
    const auto& layout=capture_layout_?*capture_layout_:frame_layout_->layout;
    const float u=layout.u;
    const int pad=layout.pad,row_h=layout.row_h;
    const float ground_alpha = 0.94f * std::min(1.0f, menu_progress_ * 1.6f);
    if (store_solid_ground(layer)) {
        lv_area_t pieces[5];
        for (int i = 0, n = carve(reveal, solid_.data(), solids_, pieces); i < n; ++i)
            rect(layer, pieces[i].x1, pieces[i].y1, pieces[i].x2 - pieces[i].x1 + 1, pieces[i].y2 - pieces[i].y1 + 1, th.ground, ground_alpha);
    } else rect(layer, x, y, w, h, th.ground, ground_alpha);
    rect(layer, x, y, w, std::max(1, int(3 * u)), th.accent, menu_progress_);
    if (menu_progress_ <= 0.5f) return;
    const float content_alpha = (menu_progress_ - 0.5f) * 2;
    text_.canvas(layer, active_menu_side_ ? "AIR UNIT" : "GROUND UNIT", pad, pad + 14 * u, 15 * u, false, th.accent, content_alpha, x, y);
    int tab_x = pad;
    const auto tabs = menu_model.side_tabs();
    // The section names share the blade's width: at the larger scales they
    // are set smaller (with their gaps) rather than run off its edge.
    float tab_size = 21 * u, tab_gap = 26 * u, tabs_width = tab_gap * (int(tabs.size()) - 1);
    for (int tab : tabs) tabs_width += text_.canvas_advance(Model::tab_name(tab), tab_size);
    if (tabs_width > w - 2 * pad && tabs_width > 0) { const float k = 0.97f * (w - 2 * pad) / tabs_width; tab_size *= k; tab_gap *= k; }
    for (int tab : tabs) {
        const std::string title = Model::tab_name(tab);
        const int tw = int(text_.canvas_advance(title,tab_size));
        text_.canvas(layer, title, tab_x, pad + 52 * u, tab_size, false,
                      tab == menu_model.tab ? th.text : th.quiet, content_alpha, x, y);
        if (tab == menu_model.tab) rect(layer, x + tab_x, y + pad + int(61 * u), tw, std::max(1, int(3 * u)), th.accent, content_alpha);
        tab_x += tw + int(tab_gap);
    }
    const int list_top=layout.list_top;
    rect(layer, x + pad, y + list_top - int(6 * u), w - 2 * pad, 1, th.quiet, 0.3f);
    const auto& rows=layout.rows;
    const bool editing = menu_model.stage == MenuStage::Edit;
    const int extra=layout.extra;
    const auto& help_lines=layout.help_lines;
    const float help_y=layout.help_y,list_bottom=help_y-20*u;
    const int start=layout.start,visible=layout.visible;
    const float lit[] = {std::min(1.0f, th.ground[0] * 1.6f), std::min(1.0f, th.ground[1] * 1.6f), std::min(1.0f, th.ground[2] * 1.6f)};
    // LVGL draws the blade once per damaged area: leave out rows whose band
    // (with a row of margin for glyphs) lies outside the area drawn now.
    const auto& clip = layer->_clip_area;
    auto outside = [&](int top, int bottom) { return y + bottom + row_h < clip.y1 || y + top - row_h > clip.y2; };
    int ry = list_top;
    for (int i = start; i < std::min(int(rows.size()), start + visible); ++i) {
        const int band = layout.heights[i] + (i == menu_model.selected && editing ? extra : 0);
        if (outside(ry, ry + band)) { ry += rows[i].heading ? row_h : band; continue; }
        if (rows[i].heading) {
            text_.canvas(layer, rows[i].name, pad, ry + row_h * 0.72f, 15 * u, false, th.quiet, 0.9f * content_alpha, x, y);
            rect(layer, x + pad, y + ry + int(row_h * 0.86f), w - 2 * pad, 1, th.quiet, 0.3f * content_alpha);
            ry += row_h; continue;
        }
        const bool selected = i == menu_model.selected;
        const bool expanded = selected && editing;
        const int rh = layout.heights[i] + (expanded ? extra : 0);
        if (selected) {
            rect(layer, x + pad / 2, y + ry + 2, w - pad, rh - 4, lit, 0.95f * content_alpha);
            rect(layer, x + pad / 2, y + ry + 2, w - pad, rh - 4, th.accent, content_alpha, std::max(1, int(3 * u)));
        }
        if (!layout.wrapped[i].empty()) {
            // A list (AIR UNIT > CAPABILITIES): its lines under its heading,
            // at the values' size, as the VRX Pro draws it.
            const float list_size = kListText * u, line_h = list_size * 1.4f;
            for (size_t l = 0; l < layout.wrapped[i].size(); ++l)
                text_.canvas(layer, layout.wrapped[i][l], pad, ry + (row_h - line_h) * 0.5f + line_h * l + line_h * 0.5f + list_size * 0.36f,
                             list_size, false, th.text, content_alpha * (selected ? 1 : 0.82f), x, y);
            ry += rh; continue;
        }
        const float baseline = ry + row_h * 0.5f + 23 * u * 0.36f;
        text_.canvas(layer, rows[i].name, pad, baseline, 23 * u, false, rows[i].disabled ? th.quiet : th.text, content_alpha * (selected || rows[i].disabled ? 1 : 0.82f), x, y);
        if (expanded) {
            const int current = menu_model.option_index(), n = int(rows[i].options.size());
            for (int delta = -1; delta <= 1; ++delta) {
                const int choice = current + delta;
                if (choice < 0 || choice >= n) continue;
                const float size = (delta == 0 ? 30 : 18) * u;
                text_.canvas(layer, rows[i].options[choice], w - pad, ry + rh * 0.5f + delta * 34 * u + size * 0.36f,
                             size, true, delta == 0 ? th.accent : th.quiet, content_alpha * (delta == 0 ? 1 : 0.7f), x, y);
            }
            ry += rh; continue;
        }
        const float available = w - 2 * pad - text_.canvas_advance(rows[i].name,23*u) - 16 * u;
        const float value_width = text_.canvas_advance(rows[i].value,20*u);
        const float size = value_width > available && available > 0 ? std::max(12 * u, 20 * u * available / value_width) : 20 * u;
        text_.canvas(layer, rows[i].value + (menu_model.pending(rows[i].id) ? " *" : ""), w - pad, baseline, size, true,
                     rows[i].disabled ? th.quiet : selected ? th.accent : rows[i].editable ? th.text : th.quiet, content_alpha * (selected ? 1 : 0.85f), x, y);
        ry += rh;
    }
    if (!help_lines.empty()) rect(layer, x + pad, y + int(help_y - 10 * u), w - 2 * pad, 1, th.quiet, 0.35f * content_alpha);
    const float help_color[] = {th.text[0] * 0.7f, th.text[1] * 0.7f, th.text[2] * 0.7f};
    for (size_t i = 0; i < help_lines.size(); ++i) {
        const float line = help_y + 18 * 1.4f * u * i + 18 * 0.9f * u;
        if (!outside(int(line), int(line))) text_.canvas(layer, help_lines[i], pad, line, 18 * u, false, help_color, content_alpha, x, y);
    }
    auto arrow = [&](float cy, bool up) {
        lv_draw_triangle_dsc_t tri; lv_draw_triangle_dsc_init(&tri);
        const int cx = x + w / 2, sy = y + int(cy), size = std::max(1, int(6 * u));
        tri.p[0] = {cx - size, sy + (up ? size / 2 : -size / 2)};
        tri.p[1] = {cx + size, tri.p[0].y}; tri.p[2] = {cx, sy + (up ? -size / 2 : size / 2)};
        tri.bg_color = color(th.quiet); tri.bg_opa = opacity(0.8f * content_alpha); lv_draw_triangle(layer, &tri);
    };
    if (start > 0) arrow(list_top + 2 * u, true);
    if (start + visible < int(rows.size())) arrow(list_bottom + 6 * u, false);

}
void View::update(uint64_t now) {
    menu_damage_applied_=false; frame_layout_.reset();
    apply_scale();
    text_.begin_frame(); const bool idle_reloaded = idle_.prepare(model_, now);
    // A reloaded artwork has the wordmark centred: put it back where it was.
    if (idle_reloaded && title_dx_) { lv_area_t dirty; idle_.set_title_dx(title_dx_, &dirty); }
    now_ = now;
    const bool gallery=model_.scene==SceneMode::GalleryBrowse ||
        (model_.scene==SceneMode::GalleryPlayback && model_.playback_controls_visible);
    hidden(gallery_,!gallery);
    // Out of the gallery, its six previews go too (the main loop empties
    // the thumbnail cache then): kept, they held up to 1.4 MB for nothing.
    // Hidden objects draw nothing, and update() runs between refreshes.
    if(model_.scene!=SceneMode::GalleryBrowse && model_.scene!=SceneMode::GalleryPlayback)
        for(int slot=0;slot<6;++slot) if(thumbnails_[slot]) {
            lv_image_cache_drop(&thumbnail_images_[slot]);lv_image_header_cache_drop(&thumbnail_images_[slot]);
            thumbnails_[slot].reset();thumbnail_images_[slot]={};
            lv_obj_invalidate(gallery_);
        }
    if(gallery) {
        const int first=std::max(0,model_.gallery_selected)/6*6;
        for(int slot=0;slot<6;++slot) {
            const auto image=first+slot<int(model_.backend.recordings.size())?model_.backend.recordings[first+slot].thumbnail:nullptr;
            if(image==thumbnails_[slot])continue;
            lv_image_cache_drop(&thumbnail_images_[slot]);lv_image_header_cache_drop(&thumbnail_images_[slot]);
            thumbnails_[slot]=image;auto& d=thumbnail_images_[slot];d={};
            if(image) {
                d.header.magic=LV_IMAGE_HEADER_MAGIC;d.header.cf=LV_COLOR_FORMAT_ARGB8888;
                d.header.w=image->width;d.header.h=image->height;d.header.stride=image->width*4;
                d.data_size=image->argb.size()*4;d.data=reinterpret_cast<const uint8_t*>(image->argb.data());
            }
            lv_obj_invalidate(gallery_);
        }
        std::ostringstream signature;
        signature<<int(model_.scene)<<':'<<model_.gallery_selected<<':'<<model_.theme<<':'<<model_.feedback<<':'
            <<model_.backend.export_busy<<':'<<model_.backend.export_percent<<':'<<model_.backend.export_file<<':'<<model_.backend.export_message<<':'
            <<model_.gallery_action_name<<':'<<int(model_.gallery_action)<<':'<<model_.recording_export_available()<<':'
            <<model_.gallery_delete_name<<':'<<model_.gallery_delete_chosen<<':'
            <<model_.backend.playback_position_us/100000<<':'<<model_.backend.playback_duration_us/1000000<<':'<<model_.backend.playback_seeking<<':'
            <<model_.playback_hud_enabled<<bool(model_.backend.playback_hud)<<model_.backend.playback_telemetry_error<<model_.backend.playback_paused<<':'<<model_.backend.media.playback_id<<':'<<model_.backend.playback_error;
        if(model_.scene==SceneMode::GalleryBrowse) for(const auto& clip:model_.backend.recordings)signature<<clip.name<<':'<<clip.bytes<<';';
        if(signature.str()!=gallery_signature_) {
            const auto next=signature.str();
            if(model_.scene==SceneMode::GalleryPlayback && gallery_signature_.rfind(std::to_string(int(SceneMode::GalleryPlayback))+":",0)==0) {
                const lv_area_t header{0,0,width_-1,std::min(height_-1,int(200.0f*unit()))};
                lv_obj_invalidate_area(gallery_,&header);
            } else lv_obj_invalidate(gallery_);
            gallery_signature_=next;
        }
    }
    const bool replay=model_.scene==SceneMode::GalleryPlayback;
    const auto& grid=replay?model_.backend.playback_grid:model_.backend.bf_grid;
    const bool bf=model_.bf_osd && model_.hud_visible() && (replay?model_.backend.playback_osd_fresh:model_.backend.serial.fresh(now));
    if(bf && bf_visible_ && old_theme_!=model_.theme) lv_obj_invalidate(bf_object_);   // its colour
    if(bf!=bf_visible_ || (bf && bf_grid_!=grid)) {
        bf_visible_=bf;
        for(int row=0;row<20;++row) for(int col=0;col<53;++col) {
            const int i=row*53+col;
            const auto glyph=bf?grid[i]:0;
            if(glyph==bf_grid_[i])continue;
            bf_grid_[i]=glyph;
            // A letter is as wide as itself: a change moves the rest of its
            // row's run, so the row is drawn again.
            int y1,y2;BetaflightAtlas::row_span(row,height_,y1,y2);
            lv_area_t area{0,y1,width_-1,std::min(y2,height_-1)};
            lv_obj_invalidate_area(bf_object_,&area);
        }
    }
    const auto debug=!replay && model_.debug && model_.hud_visible() && !model_.menu_open?model_.backend.radio_debug:std::string();
    if(debug!=debug_text_ || old_theme_!=model_.theme) {debug_text_=debug;lv_obj_invalidate(debug_object_);}
    const auto rate=model_.fps_counter?model_.backend.frame_rate:std::string();
    if(rate!=fps_text_ || old_theme_!=model_.theme) {fps_text_=rate;lv_obj_invalidate(fps_object_);}
    auto clock=replay?(model_.hud_visible() && model_.clock?model_.backend.playback_clock:std::string()):model_.clock_text(std::time(nullptr),now);
    auto hud_data = controller_.hud_data(now);
    // REC at the bottom centre in every state and HUD style, and nowhere else
    // (as the VRX Pro draws it, hud/hud_strip.cpp); or, for 5 s, why a
    // recording went off or would not start.
    const auto& media = model_.backend.media;
    const auto rec_time = replay ? std::string() : controller_.recording_time(now);
    const auto rec_why = !replay && rec_time.empty() && !media.recording && !media.recording_failure.empty() &&
        now >= media.recording_failure_us && now - media.recording_failure_us < 5000000 ? media.recording_failure : std::string();
    if (rec_time != rec_time_ || rec_why != rec_why_ || old_theme_ != model_.theme) {
        rec_time_ = rec_time; rec_why_ = rec_why; lv_obj_invalidate(rec_object_);
    }
    if(clock!=clock_text_ || old_theme_!=model_.theme) {
        clock_text_=clock; lv_obj_invalidate(clock_);
    }
    hud_->update(hud_data, now);
    sync_hud_objects();
    const bool hud_changed = hud_revision_ != hud_->revision();
    const float dt = last_tick_ ? std::min(0.1f, float(now - last_tick_) / 1000000) : 0;
    last_tick_ = now;
    // The canopy awake and a side being picked, as on the VRX Pro: the picked
    // blade lifts a little and the other sinks. A stall is not a leap.
    const float step = std::min(dt, 1.0f / 30.0f);
    const bool picking = model_.menu_open && model_.stage == MenuStage::Pick && !model_.channel_open && !model_.library_open;
    const float old_wake = wake_;
    const auto old_lift_px = lift_px_;
    wake_ = canopy::ease_to(wake_, model_.menu_open ? 1.0f : 0.0f, canopy::kWakeTau, step);
    for (int side = 0; side < 2; ++side) {
        lift_[side] = canopy::ease_to(lift_[side], canopy::pick_lift_target(picking, model_.side == side), canopy::kLiftTau, step);
        // A lift of 1 is kLiftHalfHeights of the half height, up the screen.
        lift_px_[side] = -int(std::lround(lift_[side] * canopy::kLiftHalfHeights * height_ * 0.5f));
    }
    const bool pick_moving = wake_ != old_wake || lift_px_ != old_lift_px ||
                             wake_ != (model_.menu_open ? 1.0f : 0.0f) ||
                             lift_[0] != canopy::pick_lift_target(picking, model_.side == 0) ||
                             lift_[1] != canopy::pick_lift_target(picking, model_.side == 1);
    const float pixels_per_world=height_/(2*std::tan(.785f/2)*3.2f);
    const bool motion=model_.hud_visible() && model_.dynamic && !model_.menu_open;
    const float dx=replay?model_.backend.playback_dx:model_.backend.hud_dx;
    const float dy=replay?model_.backend.playback_dy:model_.backend.hud_dy;
    // The native software HUD moves without resampling its cached images.
    // Preserve bank telemetry for recording, but keep live and replay panels level.
    const std::array<int,2> offset{motion?int(std::lround(dx*pixels_per_world)):0,
        motion?-int(std::lround(dy*pixels_per_world)):0};
    if(offset!=motion_offset_ || lift_px_!=old_lift_px) {
        for(size_t i=0;i<hud_objects_.size();++i) {
            auto* object=hud_objects_[i];
            const auto role=hud_layout_.regions[i].role;
            const int lift=role==hud_ipc::Role::LeftWing?lift_px_[0]:role==hud_ipc::Role::RightWing?lift_px_[1]:0;
            const int old_lift=role==hud_ipc::Role::LeftWing?old_lift_px[0]:role==hud_ipc::Role::RightWing?old_lift_px[1]:0;
            if(offset[0]!=motion_offset_[0]) lv_obj_set_style_translate_x(object,offset[0],0);
            if(offset[1]+lift!=motion_offset_[1]+old_lift) lv_obj_set_style_translate_y(object,offset[1]+lift,0);
        }
        // LVGL invalidates both the old and new bounds; no full-screen damage.
        motion_offset_=offset;
    }
    const int warning = model_.link_edge_warning ? (replay?model_.backend.playback_warning:controller_.link_warning()) : 0;
    const float edge_target = warning && model_.hud_visible() ? 1 : 0;
    edge_fade_ = canopy::edge_fade(edge_fade_, edge_target, dt);
    const int prior_level = edge_level_;
    if (warning) edge_level_ = warning;
    const float pulse = edge_level_ == 2 ? canopy::edge_pulse(replay?model_.backend.playback_position_us:now) : 1;
    const int edge_opacity = int(255 * .75f * edge_fade_ * pulse);
    if (edge_opacity != edge_opacity_ || prior_level != edge_level_) {
        edge_opacity_ = edge_opacity;
        for (auto* object : edge_objects_) lv_obj_invalidate(object);
    }
    const bool unfolded = model_.menu_open && model_.stage != MenuStage::Pick;
    // Do not rebuild on telemetry changes during motion. A bounded snapshot
    // is refreshed in the picker or when the fully opened content changes.
    // Keep the outgoing blade intact during closure, even though the model has
    // already returned to Pick (or the user changes the next side quickly).
    if (!model_.channel_open && model_.menu_open && (menu_progress_ == 0 || (unfolded && menu_progress_ == 1))) prepare_menu_snapshot();
    const float target = unfolded ? 1 : 0;
    const auto old_reveal = menu_reveal(menu_progress_);
    const float next = model_.hud_visible() ? menu_progress_ + std::clamp(target - menu_progress_, -dt / 0.24f, dt / 0.24f) : 0;
    const bool moving = next != menu_progress_;
    const bool wing_visibility_changed = (menu_progress_ == 0) != (next == 0);
    // The wordmark and "Ready" move into the part of the picture an unfolded
    // blade leaves free, as on the VRX Pro (draw_idle_title: 0.34 of the
    // half-width, eased), and back as it folds. Not for the channel page or
    // the trick library, which are not a blade up one side.
    const bool title_aside = unfolded && !model_.channel_open && !model_.library_open;
    if (title_aside) title_side_ = model_.side;
    title_open_ = std::clamp(title_open_ + std::clamp((title_aside ? 1.0f : 0.0f) - title_open_, -dt / 0.24f, dt / 0.24f), 0.0f, 1.0f);
    const float title_ease = title_open_ * title_open_ * (3 - 2 * title_open_);
    const int title_dx = int(std::lround((title_side_ == 0 ? 1 : -1) * title_ease * 0.17f * width_));
    const bool title_moving = title_dx != title_dx_;
    if (title_moving) {
        lv_area_t dirty;
        if (idle_.set_title_dx(title_dx, &dirty)) lv_obj_invalidate_area(idle_object_, &dirty);
        title_dx_ = title_dx;
        lv_obj_invalidate(status_);
    }
    animating_ = moving || pick_moving || title_moving || model_.visual.animating || edge_fade_ != edge_target || (edge_fade_ > 0 && edge_level_ == 2);
    menu_progress_ = next;
    if (unfolded) active_menu_side_ = model_.side;
    const bool right_side = active_menu_side_ != 0;
    const int menu_w = lv_obj_get_width(menu_);
    const int mx = right_side ? width_ - menu_w : 0;
    if (moving || old_tab_ != model_.tab || model_.menu_version != menu_version_) lv_obj_set_pos(menu_, mx, 0);
    hidden(menu_, next <= 0 || model_.channel_open || model_.library_open);
    // The picker fades back in as the blade folds into the canopy.
    hidden(picker_, model_.channel_open || model_.library_open || menu_progress_ == 1 ||
                    (!model_.menu_open && menu_progress_ == 0 && wake_ == 0));
    hidden(channel_,!model_.channel_open);
    if(model_.channel_open && (old_channel_!=model_.channel_open || channel_revision_!=model_.backend.channels.revision ||
                              menu_version_!=model_.menu_version || old_theme_!=model_.theme)) lv_obj_invalidate(channel_);
    old_channel_=model_.channel_open; channel_revision_=model_.backend.channels.revision;
    // The idle status word: "HD Ready" shows wherever the idle artwork does;
    // the pairing window's words whatever is up (its results come with a
    // link). Repaint it when it appears, the bind state or its countdown
    // changes, or the theme changes.
    const bool show_status = (idle_.paints(model_, now_) && !model_.backend.vrx.link_valid(now_)) ||
                             model_.bind_state != gnd::BIND_IDLE;
    hidden(status_, !show_status);
    if (show_status && (!old_status_ready_ || model_.bind_state != old_bind_state_ ||
                        model_.bind_secs_left != old_bind_secs_ || old_theme_ != model_.theme))
        lv_obj_invalidate(status_);
    old_status_ready_ = show_status; old_bind_state_ = model_.bind_state; old_bind_secs_ = model_.bind_secs_left;
    const auto& t = model_.backend.vrx;
    const auto& flight = model_.backend.flight;
    const bool flight_fresh = flight.stamp_us && now >= flight.stamp_us && now - flight.stamp_us < 2000000;
    const bool fresh = t.fresh(now), valid = t.link_valid(now);
    const bool hud_visible = model_.hud_visible();
    for (size_t i = 0; i < hud_objects_.size(); ++i)
        hidden(hud_objects_[i], !hud_visible || hud_layout_.regions[i].role == hud_ipc::Role::Status);
    const bool appearance = !initialized_ || old_theme_ != model_.theme || old_fresh_ != fresh || old_valid_ != valid || old_details_ != model_.show_details || old_hud_visible_ != hud_visible;
    const bool data = !initialized_ || model_.backend.flight_version != flight_version_ || flight_fresh != old_flight_fresh_ ||
        t.connected != presented_.connected || t.mcs != presented_.mcs ||
        t.frequency_mhz != presented_.frequency_mhz || t.frequency_raw != presented_.frequency_raw || t.distance_raw != presented_.distance_raw ||
        t.quality_raw != presented_.quality_raw || t.voltage_mv != presented_.voltage_mv ||
        t.cpu_temperature_x100 != presented_.cpu_temperature_x100 || t.rf_temperature_raw != presented_.rf_temperature_raw;
    const bool menu = old_menu_ != model_.menu_open || old_tab_ != model_.tab || old_selected_ != model_.selected || model_.menu_version != menu_version_;
    const bool counters = t.status_frames != presented_.status_frames || t.unknown_frames != presented_.unknown_frames ||
                          t.bad_frames != presented_.bad_frames || model_.rejected_inputs != rejected_inputs_;
    if (appearance || (!moving && menu && !menu_damage_applied_) || (moving && next == 0) ||
        (!moving && !menu_snapshot_ && (data || (model_.menu_open && (model_.tab == 2 || model_.tab == 4 || model_.tab == 6) && counters))))
        lv_obj_invalidate(menu_);
    else if (moving) {
        // The content translates and fades with the blade, so the whole union
        // changes (not just its edges). Repaint its old and new bounds.
        lv_obj_invalidate_area(menu_, &old_reveal);
        const auto reveal = menu_reveal(next); lv_obj_invalidate_area(menu_, &reveal);
    }
    if (appearance || menu) lv_obj_invalidate(picker_);
    else if (wake_ != old_wake || lift_px_ != old_lift_px) {
        // The names fading in with the wake, or moving with their blade: where
        // each side's were painted, and the same moved by its blade's step. Not
        // the whole band: across the screen it is half a million pixels.
        if (picker_text_[0].x1 > picker_text_[0].x2 || picker_text_[1].x1 > picker_text_[1].x2) lv_obj_invalidate(picker_);
        else for (int side = 0; side < 2; ++side) {
            lv_area_t moved = picker_text_[side];
            const int dy = lift_px_[side] - old_lift_px[side];
            moved.y1 += dy; moved.y2 += dy;
            lv_obj_invalidate_area(picker_, &picker_text_[side]);
            if (dy) lv_obj_invalidate_area(picker_, &moved);
        }
    }
    else if (moving) {
        // The labels fade with the blade; the rest of the picker band is empty.
        if (picker_text_[0].x1 > picker_text_[0].x2 || picker_text_[1].x1 > picker_text_[1].x2) lv_obj_invalidate(picker_);
        else for (const auto& area : picker_text_) lv_obj_invalidate_area(picker_, &area);
    }
    if (appearance || (menu && next == 0)) {
        for (auto* object : hud_objects_) lv_obj_invalidate(object);
    } else {
        // Only the pixels the renderer changed, within each region it changed.
        if (hud_changed) for (size_t i = 0; i < hud_objects_.size(); ++i)
            if (hud_->changed_regions() & (1u << i)) {
                const auto d = hud_->damage(i);
                lv_area_t area; lv_obj_get_coords(hud_objects_[i], &area);
                const int64_t x1 = area.x1 + int64_t(d.x), y1 = area.y1 + int64_t(d.y);
                lv_area_t part{int32_t(std::min<int64_t>(x1, area.x2)), int32_t(std::min<int64_t>(y1, area.y2)),
                               int32_t(std::min<int64_t>(x1 + int64_t(d.width) - 1, area.x2)),
                               int32_t(std::min<int64_t>(y1 + int64_t(d.height) - 1, area.y2))};
                lv_obj_invalidate_area(hud_objects_[i], &part);
            }
        if (wing_visibility_changed) {
            for (size_t i = 0; i < hud_objects_.size(); ++i)
                if ((hud_layout_.regions[i].role == hud_ipc::Role::LeftWing && active_menu_side_ == 0) ||
                    (hud_layout_.regions[i].role == hud_ipc::Role::RightWing && active_menu_side_ == 1)) lv_obj_invalidate(hud_objects_[i]);
        }
    }
    const bool status_visible = model_.show_status(now);
    // Static artwork stays centered behind either menu; only visibility/theme or
    // acquisition text changes invalidate it.
    const bool idle_appearance = !initialized_ || old_fresh_ != fresh || old_valid_ != valid || old_details_ != model_.show_details || old_hud_visible_ != hud_visible;
    // The idle screen's own changes: the zoom into the picture repaints it
    // every frame; the reveal's state changes it.
    const auto reveal = model_.reveal.state();
    const bool zooming = idle_.zooming(model_, now);
    if (zooming) animating_ = true;
    if (idle_reloaded || idle_appearance || status_visible != old_status_ || (valid && old_menu_ != model_.menu_open) ||
        zooming || reveal != old_reveal_) lv_obj_invalidate(idle_object_);
    old_status_ = status_visible; old_reveal_ = reveal;
    presented_ = t; initialized_ = true;
    old_fresh_ = fresh; old_valid_ = valid; old_theme_ = model_.theme;
    old_menu_ = model_.menu_open; old_tab_ = model_.tab; old_selected_ = model_.selected;
    menu_version_ = model_.menu_version; old_details_ = model_.show_details;
    old_hud_visible_ = hud_visible;
    rejected_inputs_ = model_.rejected_inputs;
    flight_version_ = model_.backend.flight_version; old_flight_fresh_ = flight_fresh;
    hud_revision_ = hud_->revision();
    update_tricks(now);
    update_library(now);
    plan_solid_ground();
}
} // namespace kestrel_ui
