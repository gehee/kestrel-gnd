#pragma once
#include "lvgl.h"
#include <array>
#include <string>
#include <vector>
namespace kestrel_ui {
// Betaflight's cells baked at this screen's size (tools/ui_bf_bake.cpp, KBF2),
// laid out as the VRX Pro lays them: the 53 x 20 canvas over the whole screen,
// each run of cells from its column, a letter as wide as itself.
class BetaflightAtlas {
public:
    explicit BetaflightAtlas(const std::string& path);
    bool available() const {return !pixels_.empty();}
    // Each glyph as the VRX Pro draws it: a soft shadow 1.5 px down and right
    // at 55%, then the glyph in the theme's text colour at 92%.
    void draw(lv_layer_t* layer,const std::array<uint16_t,1060>& grid,int width,int height,lv_color_t text) const;
    // The shadow's offset at this screen's height, pixels.
    static int shadow_px(int height) {return (3*height+1080)/2160;}
    // The screen rows a canvas row covers, its shadow included.
    static void row_span(int row,int height,int& y1,int& y2) {y1=row*height/20;y2=(row+1)*height/20-1+shadow_px(height);}
private:
    int glyph_width_=36, glyph_height_=54;
    std::vector<uint32_t> pixels_;
    std::array<lv_image_dsc_t,512> glyphs_{};
    std::array<int,512> advance_q8_{};
};
}
