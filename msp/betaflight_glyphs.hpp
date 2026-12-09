#ifndef BETAFLIGHT_GLYPHS_HPP
#define BETAFLIGHT_GLYPHS_HPP

#include <cairo.h>

// Betaflight OSD Character Map
// Based on https://www.betaflight.com/docs/development/OSD-Glyps

namespace BetaflightGlyphs {

// Draw a Betaflight OSD glyph using Cairo
// Returns true if the glyph was drawn, false if it's a standard ASCII character
bool draw_glyph(cairo_t* cr, int char_idx, int width, int height);

// One cell of Betaflight's canvas as every receiver draws it, in a cell tw x
// th pixels: an icon (draw_glyph) a whole cell wide, or a letter of the HUD's
// face (Chakra Petch SemiBold) at 0.84 of the cell's height, as wide as the
// letter itself, so a phrase is spaced as text is. The VRX Pro draws these at
// its cells' size on screen; the AR9311 bakes them at its screens' (720p,
// 1080p: tools/ui_bf_bake.cpp), each adding its own shadow and colour.
struct Cell {
    bool icon = false;
    int width = 0;         // the image's, pixels (a letter's has room around it)
    double advance = 0;    // how far the pen moves after it, pixels
};
Cell measure_cell(int code, int tw, int th);
// White on transparent at (0,0), on a surface measure_cell's width wide and
// th high. Nothing for a space.
void draw_cell(cairo_t* cr, int code, int tw, int th);

} // namespace BetaflightGlyphs

#endif // BETAFLIGHT_GLYPHS_HPP
