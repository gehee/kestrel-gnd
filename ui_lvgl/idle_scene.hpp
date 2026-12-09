#pragma once
#include "perspective_text.hpp"
#include "ui/model.hpp"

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
private:
    std::vector<int> columns_;   // the zoom's source column for each screen column
    std::vector<uint32_t> faded_;   // a source row faded, picked from by the zoom
    bool draw_zoom(lv_layer_t* layer, float t);
    std::string path_;
    int width_, height_;
    std::string loaded_theme_;
    std::vector<uint8_t> pixels_;
    lv_image_dsc_t image_{};
    PerspectiveText text_;
    void drop_image();
    static std::vector<uint8_t> shrink(const std::vector<uint8_t>& in, int iw, int ih, int w, int h);
};
}
