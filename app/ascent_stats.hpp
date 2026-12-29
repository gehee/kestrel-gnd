#pragma once
// The stats screen's numbers on the AR9311 receivers (HUD > Stats): the VRX
// Pro's (hud/osd_gallery.cpp, stats_history_update and stats_refresh) from
// what this box has - each picture as the screen put it up
// (PlaneScreen::take_shown), the link as the radio has it, the air radio's
// resends - cut into the same StatsView by the same build_stats
// (ui/gallery_stats.hpp). The page draws it (ui_lvgl/view_stats.cpp).
//
// Pictures are taken every main-loop pass whether the page is open or not, so
// it opens on the last three minutes; the view is worked out only while it is
// open.
#include "display/plane_screen.hpp"
#include "screen/best_flow.hpp"
#include "ui/gallery_stats.hpp"
#include "system/air/radio.hpp"
#include "system/gnd/radio.hpp"

#include <cstdint>
#include <deque>
#include <memory>
#include <vector>

namespace ascent {

class Stats {
public:
    // Every pass: the pictures shown since the last one, with the link as it is
    // now, and the resends.
    void take(display::PlaneScreen& screen, const gnd::RadioState& link, air::Radio& air, uint64_t now);
    // While the page is open: the view of the window (0..4: 2 s, 5 s, 10 s,
    // 1 min, 3 min) if it is due again, else null - four times a second for
    // the short windows, less for the long ones, and at once on another one.
    std::shared_ptr<const StatsView> view(int window, uint64_t now, const display::PlaneScreen& screen,
                                          const gnd::RadioState& link, bool resend_known, float vtx_temp_c,
                                          float vrx_temp_c);
    // The pictures shown since then: their median latency, and how many never
    // were (DISPLAY > Best Settings).
    screen::best::Measured measured(uint64_t since_us) const;
    // The screen's mode (it does not change while the app runs): for the page's SCREEN MODE.
    void screen_mode(int w, int h, float hz) { screen_w_ = w; screen_h_ = h; screen_mode_hz_ = hz; }
    // The page closed: the scratch the views were cut from let go of.
    void closed();
    static int window_seconds(int window);

private:
    // Three minutes of pictures at 60 fps is 11400 of them: kept small (these
    // receivers have 128 MB, a few free) - 168 bytes, the slices packed - and
    // StatsFrame (176) made only for the window shown, while it is built.
    struct Pic {
        uint64_t t_us, shown_us, cap_us;
        float enc, rf, dec, dec_wait, disp, disp_wait, exp, read, video_mbps, link_mbps;
        uint32_t lost;
        int16_t dist_m;
        uint16_t freq_mhz, skipped;
        int8_t snr, bw;
        uint8_t mcs, air_dbm, air, key;
        uint8_t nslices;                       // each slice on its own (0: not timed so)
        PackedSlices slices;
    };
    std::deque<Pic> pics_;
    std::deque<StatsResend> resends_;
    std::vector<StatsFrame> frames_;       // the window's, while the page is open
    std::vector<StatsResend> win_resends_;
    std::vector<display::PlaneScreen::ShownPicture> shown_;
    uint64_t view_us_ = 0;
    int view_window_ = -1;
    int screen_w_ = 0, screen_h_ = 0;
    float screen_mode_hz_ = 0;
};

}  // namespace ascent
