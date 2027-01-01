#pragma once
#include "perspective_text.hpp"
#include "ui/model.hpp"
#include "ui/hud_theme.hpp"
#include <array>
#include <istream>
#include <vector>

namespace kestrel_ui {
// One build-time raster per theme. No logo/background rasterization on target.
class IdleScene {
public:
    IdleScene(const std::string& assets, int width, int height);
    ~IdleScene();
    bool prepare(const Model& model, uint64_t now);
    void draw(lv_layer_t* layer, const Model& model, uint64_t now);
    // Whether draw() puts any pixel on the screen for this model.
    bool paints(const Model& model, uint64_t now) const;
    // The artwork's pixels (width x height, ARGB8888) when draw() puts exactly
    // that image on the whole screen, else null.
    const uint32_t* artwork(const Model& model, uint64_t now) const;
    // Whether draw() is the zoom into the picture (it changes every frame).
    bool zooming(const Model& model, uint64_t now) const;
    // The wordmark moved dx pixels across inside the artwork, as the VRX Pro
    // moves it aside while a blade unfolds (idle-title.kui). The furthest it
    // goes either way, 0 without that asset. True when the artwork changed;
    // *dirty is then the screen area to repaint.
    int title_reach() const { return title_.shift; }
    bool set_title_dx(int dx, lv_area_t* dirty);
private:
    std::vector<int> columns_;   // the zoom's source column for each screen column
    std::vector<uint32_t> faded_;   // a source row faded, picked from by the zoom
    bool draw_zoom(lv_layer_t* layer, float t);
    struct Title {
        int x = 0, y = 0, w = 0, h = 0, sx = 0, sw = 0, shift = 0;
        std::vector<uint32_t> plain;           // the background under the span, sw x h
        std::array<std::vector<uint8_t>, 4> layers; // w x h each: two shadows, "fpv", "OS"
        std::vector<uint32_t> sprite;          // the layers in the theme's colours, premultiplied
    } title_;
    int title_dx_ = 0;
    void load_title(const std::string& path);
    void colour_title(const HudTheme& theme);
    std::string path_;
    int width_, height_;
    std::string loaded_theme_;
    std::vector<uint8_t> pixels_;
    lv_image_dsc_t image_{};
    PerspectiveText text_;
    void drop_image();
    void use_pixels(const std::string& theme, int baked_w, int baked_h, const Model& model);
    bool load_packed(std::istream& file, const std::string& theme, uint32_t themes, int w, int h, const Model& model);
    static std::vector<uint8_t> shrink(const std::vector<uint8_t>& in, int iw, int ih, int w, int h);
};
}
