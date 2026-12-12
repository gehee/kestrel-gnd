#pragma once
#include "font_atlas.hpp"
#include "lvgl.h"
#include <map>
#include <memory>
#include <array>
#include <tuple>

namespace kestrel_ui {
class PerspectiveText {
public:
    PerspectiveText(const std::string& font_path, int width, int height, size_t budget = 1024 * 1024);
    ~PerspectiveText();
    void begin_frame();
    float advance(const std::string& text) const { return font_.advance(text)*scale_; }
    // The UI scale: canvas() text is drawn this much larger, and panel() text
    // is laid out in the canopy frame at this scale (canopy::screen_frame),
    // so a panel's type, rows and rules grow together.
    void set_scale(float scale);
    float scale() const { return scale_; }
    float canvas_advance(const std::string& text, float pixels) const;
    float design_advance(const std::string& text, float size) const;
    // offset_y: pixels the whole panel is moved by (a blade lifted), outside
    // the raster's key, so moving it never draws the glyphs again.
    void panel(lv_layer_t* layer, const std::string& text, bool left, float x,
               float y, float size, bool right_align, const float* rgb, float alpha, int offset_y = 0);
    void canvas(lv_layer_t* layer, const std::string& text, float x, float baseline,
                float pixels, bool right_align, const float* rgb, float alpha,
                int offset_x = 0, int offset_y = 0);
    // While set, every painted text's bounds are added to *area (x1 > x2: empty).
    void collect_bounds(lv_area_t* area) { bounds_ = area; }
    size_t cached_bytes() const { return bytes_; }
    uint64_t rasterizations() const { return rasterizations_; }
    static size_t loaded_fonts();
private:
    using Key = std::tuple<std::string, std::array<float, 8>, int>;
    struct Cached {
        canopy::AlphaSurface surface;
        lv_image_dsc_t image{};
        uint64_t used = 0;
    };
    // The menu's native sizes, one atlas per pixel size from the bank on
    // disk, shared by every PerspectiveText in the process. Each keeps the
    // sizes it drew lately; begin_frame lets go of the rest, so moving UI
    // Scaling through its range does not leave every size loaded.
    // frame: the begin_frame count it was last drawn in; used: the call it
    // was last asked for in, which tells apart sizes drawn in one frame.
    struct NativeFont { std::shared_ptr<const FontAtlas> atlas; uint64_t frame = 0, used = 0; };
    const FontAtlas* native_font(float pixels) const;
    std::string bank_;
    mutable std::map<int,NativeFont> native_fonts_;
    mutable uint64_t font_calls_ = 0;
    mutable uint64_t drawn_ = 0;  // the begin_frame count text was last drawn in
    uint64_t frames_ = 0;
    FontAtlas font_;
    int width_, height_;
    float scale_=1, column_=1;  // column_: one mockup column at scale_, screen units
    size_t bytes_ = 0;
    size_t budget_;
    lv_area_t* bounds_ = nullptr;
    uint64_t clock_ = 0, rasterizations_ = 0;
    std::map<Key, Cached> cache_;
    void paint(lv_layer_t* layer, const std::string& text, const std::array<canopy::Point, 4>& quad,
               const float* rgb, float alpha, int offset_x = 0, int offset_y = 0, const FontAtlas* native = nullptr);
    void remove(std::map<Key, Cached>::iterator entry);
};
} // namespace kestrel_ui
