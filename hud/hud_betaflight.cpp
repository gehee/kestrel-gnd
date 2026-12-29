// The flight controller's own OSD: Betaflight's 53x20 canvas over the
// picture (HUD > Betaflight OSD), each cell a glyph or a letter.
#include "hud/osd_detail.hpp"

void OSD::draw_betaflight(Frame& f) {
    auto& screen_w = f.screen_w;
    auto& screen_h = f.screen_h;
    auto& mvp_hud_c = f.mvp_hud_c;
    auto& frustum_h = f.frustum_h;
    auto& frustum_w = f.frustum_w;
    auto& is_menu_open = f.is_menu_open;
    auto& canopy_on = f.canopy_on;
    // --- MSP OSD ---
    // Betaflight's canvas was always drawn flat white, the one thing on
    // screen a theme change did nothing to. Every glyph here is white on
    // transparent already (BetaflightGlyphs::draw_glyph, and the ASCII path
    // below) bar the battery icon's own fill colours, so tinting the whole
    // canvas in the theme's text role - the same role every other reading
    // uses - carries it along with everything else without a second table
    // of which glyph is which.
    const HudTheme& msp_theme = hud_theme_current();
    auto draw_msp_span_func = [&](float x, float y, const std::vector<uint16_t>& span) {
        float cw, ch;
        msp_osd.get_cell_size(cw, ch);

        // Each cell's texture is rendered at the size it is drawn at, on screen: a 64x64
        // texture squashed into a cell 36x54 (a third narrower than tall) made the letters
        // condensed and soft, next to the canopy's, which are drawn at their own pixel size.
        // The canvas spans the picture, so a cell is the picture's pixels over the grid.
        const float pic = dev ? dev->picture_scale() / 100.0f : 1.0f;
        const float px_per_unit_x = (float)screen_w * pic / (2.0f * frustum_w);
        const float px_per_unit_y = (float)screen_h * pic / (2.0f * frustum_h);
        const int tw = std::max(8, (int)lroundf(cw * px_per_unit_x));
        const int th = std::max(8, (int)lroundf(ch * px_per_unit_y));
        if (tw != char_tex_w_ || th != char_tex_h_) {      // a new size: draw them all again
            for (int i = 0; i < 1024; i++)
                if (char_tex_cache[i]) { canvas_->free_image(char_tex_cache[i]); char_tex_cache[i] = 0; }
            char_tex_w_ = tw;
            char_tex_h_ = th;
            for (int i = 0; i < 1024; i++) { char_w_px_[i] = 0; char_adv_px_[i] = 0; }
        }

        auto ensure = [&](uint16_t char_idx) {
            if (char_adv_px_[char_idx] != 0) return;           // done (a blank one has an advance too)
            // Every receiver's rule for a cell (BetaflightGlyphs::measure_cell): an icon a whole
            // cell wide, a letter as wide as itself. Drawn at this cell's size on screen.
            const BetaflightGlyphs::Cell cell = BetaflightGlyphs::measure_cell(char_idx, tw, th);
            char_w_px_[char_idx] = cell.width;
            char_adv_px_[char_idx] = (float)cell.advance;
            if (char_idx == ' ') return;                        // nothing to draw

            cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, cell.width, th);
            cairo_t *cr = cairo_create(surface);
            BetaflightGlyphs::draw_cell(cr, char_idx, tw, th);
            const int w = cell.width;
            unsigned char* data = cairo_image_surface_get_data(surface);
            render::ImageId tex;
            tex = canvas_->make_image(w, th, data);
            char_tex_cache[char_idx] = tex;
            cairo_destroy(cr);
            cairo_surface_destroy(surface);
        };

        // A soft drop shadow, as the canopy's type has, so it reads on bright video; the whole
        // span's shadows first, so a glyph's shadow never lies over its neighbour. Then the
        // glyphs, slightly dimmed like the canopy's.
        const float sx = 1.5f / px_per_unit_x, sy = 1.5f / px_per_unit_y;
        for (int pass = 0; pass < 2; pass++) {
            float pen_px = 0;                                    // along the run, pixels
            for (uint16_t char_idx : span) {
                if (char_idx >= 1024) { pen_px += tw; continue; }
                ensure(char_idx);
                const float cx = x + pen_px / px_per_unit_x;
                if (char_tex_cache[char_idx] != 0) {
                    const float qw = char_w_px_[char_idx] / px_per_unit_x;
                    if (pass == 0)
                        canvas_->icon(char_tex_cache[char_idx], cx + sx, y - sy, qw, ch, 0.0f, 0.0f, 0.0f, 0.55f);
                    else
                        canvas_->icon(char_tex_cache[char_idx], cx, y, qw, ch,
                                  msp_theme.text[0], msp_theme.text[1], msp_theme.text[2], 0.92f);
                }
                pen_px += char_adv_px_[char_idx];
            }
        }
    };

    // Full 53x20 Betaflight canvas, centred and fitted to the visible area.
    // Drawn on the centre matrix so it stays flat: the side panels are rotated
    // into perspective, which is wrong for a character grid the pilot reads.
    // With the canopy up, the elements whose values it shows read off this
    // canvas are left blank, so a figure is never on screen twice: the
    // voltage it shows (cell or pack, HUD > Canopy Voltage), current, flight
    // mode, speed, Link Quality, DISARMED, and armed the timer it counts. A
    // value the air unit got from the flight controller over MSP instead
    // leaves its element drawn, as do RSSI, altitude, attitude and the rest.
    // With the canopy off the canvas is drawn whole - it is the whole picture
    // then.
    //
    // Never while the canopy is awake: its unfolded blades are meant to be
    // the topmost thing on screen, but this canvas is 53x20
    // cells of dense text with no gaps to read through - over the menu it
    // just looked like noise laid across it. The FC's own OSD is still
    // running underneath; it comes back the moment the menu closes.
    // Nor over the idle screen: entering it clears the canvas (MspOsd::set_idle),
    // so the last flight's characters are neither laid over the background nor
    // back with the picture before the flight controller redraws. The warp out
    // of it (TRANSITION) has a picture coming: what arrives from there is shown.
    // The same rule as the AR9311's LVGL view (ascent_main.cpp).
    msp_osd.set_idle(f.vs == VideoState::Background);
    if (prefs_.bf_osd && !is_menu_open && !f.image) {
        if (msp_osd.has_blink()) signal_render(prof::kWakeAnim);   // its blinking cells
        canvas_->set_transform(mvp_hud_c);

        const float avail_w = 2.0f * frustum_w;
        const float avail_h = 2.0f * frustum_h;
        const int   gw = MspOsd::grid_w();
        const int   gh = MspOsd::grid_h();

        // Independently, not aspect-locked: Betaflight's HD canvas is
        // defined to map its 53x20 grid onto the WHOLE video frame, one
        // axis at a time, not onto a fixed-aspect block centred in it. The
        // previous line kept the aspect ratio the old side-panel layout
        // used (0.045 / 0.03375, tuned for a narrow strip down each side)
        // and shrank whichever axis ran out first to preserve it. On this
        // screen's 16:9 the width branch was already exact, but the height
        // it derived from that aspect came out to ~89% of the frame - a gap
        // close to a full row's height at both the top and the bottom - so
        // anything near row 0 or row 19 landed inside that margin instead
        // of on the physical edge, however precisely its column was placed.
        // Dividing each axis by its own cell count fills the frame exactly,
        // in whatever aspect that produces per cell - the one the real
        // canvas has - so both ends of both axes land on the true edges.
        const float cw = avail_w / (float)gw;
        const float ch = avail_h / (float)gh;

        msp_osd.set_cell_size(cw, ch);
        // draw_region()'s y is the first row's baseline and rows descend from
        // it, so start one cell below the top of the fitted block.
        unsigned hide = 0;
        if (canopy_on) {
            hide = (!prefs_.per_cell ? BfTelem::kElPackV : BfTelem::kElCellV) | BfTelem::kElAmps |
                   BfTelem::kElMode | BfTelem::kElSpeed | BfTelem::kElLq | BfTelem::kElArm;
            if (canopy_arm_prev_ == 1) hide |= BfTelem::kElTimer;   // the canopy's timer slot, armed
            // Only where the canopy's value is that element's: one the flight
            // controller sends over MSP leaves its element on the canvas.
            hide &= msp_osd.get_telem().osd_src;
        }
        msp_osd.draw_region(0, 0, gh, gw,
                            -((float)gw * cw) / 2.0f,
                            ((float)gh * ch) / 2.0f - ch,
                            draw_msp_span_func, hide);
    }

    prof::mark(prof::kBfGrid);
}
