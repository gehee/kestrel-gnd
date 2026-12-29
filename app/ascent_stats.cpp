#include "app/ascent_stats.hpp"

#include "base/frame_mode.hpp"
#include "screen/refresh_sync_menu.hpp"

#include <algorithm>

namespace ascent {
namespace {
// Three minutes, the longest window, and a little: what is kept.
constexpr uint64_t kKeepUs = 190ULL * 1000000ULL;
}  // namespace

int Stats::window_seconds(int window) {
    static const int kWin[5] = { 2, 5, 10, 60, 180 };
    return kWin[std::clamp(window, 0, 4)];
}

void Stats::take(display::PlaneScreen& screen, const gnd::RadioState& link, air::Radio& air, uint64_t now) {
    shown_.clear();
    screen.take_shown(shown_);
    const gnd::LinkStats& a = link.link;
    const bool linked = a.state == gnd::kLinkUp;
    for (const auto& p : shown_) {
        Pic f{};
        // Where the VRX Pro stamps each entry as it is made: when it went up
        // here, which is the newest of it and keeps the history in order.
        f.t_us = p.vblank_us ? p.vblank_us : now;
        if (!pics_.empty() && f.t_us <= pics_.back().t_us) f.t_us = pics_.back().t_us + 1;
        f.shown_us = p.vblank_us;
        f.cap_us = p.cap_us;
        f.enc = p.enc_ms; f.rf = p.rf_ms; f.dec = p.dec_ms; f.dec_wait = p.dec_wait_ms;
        f.disp = p.disp_ms; f.disp_wait = p.disp_wait_ms;
        f.exp = p.exp_ms; f.read = p.read_ms;
        f.nslices = p.nslices;
        f.slices = p.slices;
        f.video_mbps = link.video_mbps;
        f.link_mbps = float(a.rx_data_rate_kbps) / 1000.0f;
        f.lost = link.frames_lost;
        f.snr = int8_t(std::clamp(a.snr, -127.0f, 127.0f));
        f.mcs = uint8_t(std::clamp(a.rx_mcs_val, 0, 255));
        f.bw = linked && a.bw_step >= 0 && a.bw_step < 6 ? int8_t(a.bw_step) : int8_t(-1);
        f.air_dbm = linked ? uint8_t(std::clamp(link.live_dbm, 0, 39)) : 0;
        f.freq_mhz = linked ? uint16_t(std::max(0, a.tx_freq)) : 0;
        f.dist_m = linked && link.dist_m >= 0 ? int16_t(std::min(32767, link.dist_m)) : int16_t(-1);
        f.air = p.air ? 1 : 0;
        f.key = p.key ? 1 : 0;
        f.skipped = p.skipped;
        pics_.push_back(f);
    }
    StatsResend r;
    while (air.take_resend(r)) resends_.push_back(r);
    const uint64_t cutoff = now > kKeepUs ? now - kKeepUs : 0;
    while (!pics_.empty() && pics_.front().t_us < cutoff) pics_.pop_front();
    while (!resends_.empty() && resends_.front().t_us < cutoff) resends_.pop_front();
}

screen::best::Measured Stats::measured(uint64_t since_us) const {
    screen::best::Measured m;
    std::vector<float> v;
    for (auto p = pics_.rbegin(); p != pics_.rend() && p->t_us >= since_us; ++p) {
        m.pictures++;
        m.skipped += p->skipped;
        if (p->air) v.push_back(p->enc + p->rf + p->dec + p->disp);
    }
    screen::best::set_latency(m, v);
    return m;
}

void Stats::closed() {
    std::vector<StatsFrame>().swap(frames_);
    std::vector<StatsResend>().swap(win_resends_);
    view_window_ = -1;
}

std::shared_ptr<const StatsView> Stats::view(int window, uint64_t now, const display::PlaneScreen& screen,
                                             const gnd::RadioState& link, bool resend_known, float vtx_temp_c,
                                             float vrx_temp_c) {
    const int ws = window_seconds(window);
    // These receivers repaint the page in tens of ms: a few rebuilds a second.
    const uint64_t every = ws <= 10 ? 250000 : ws <= 60 ? 500000 : 1000000;
    if (view_window_ == ws && now - view_us_ < every) return nullptr;
    view_window_ = ws;
    view_us_ = now;

    const uint64_t win_us = uint64_t(ws) * 1000000ULL;
    const uint64_t t0 = now > win_us + win_us / StatsView::kCols ? now - win_us - win_us / StatsView::kCols : 0;
    // The window's pictures as build_stats takes them.
    frames_.clear();
    auto p0 = std::lower_bound(pics_.begin(), pics_.end(), t0, [](const Pic& p, uint64_t t) { return p.t_us < t; });
    frames_.reserve(size_t(pics_.end() - p0));
    for (auto it = p0; it != pics_.end(); ++it) {
        const Pic& p = *it;
        StatsFrame f;
        f.t_us = p.t_us;
        f.stage[0] = p.enc; f.stage[1] = p.rf; f.stage[2] = p.dec; f.stage[3] = p.disp;
        f.wait[2] = p.dec_wait; f.wait[3] = p.disp_wait;
        f.exp_ms = p.exp; f.read_ms = p.read;
        f.nslices = p.nslices;
        f.slices = p.slices;
        f.video_mbps = p.video_mbps; f.link_mbps = p.link_mbps;
        f.lost = p.lost; f.snr = p.snr; f.mcs = p.mcs; f.bw = p.bw; f.air_dbm = p.air_dbm;
        f.freq_mhz = p.freq_mhz; f.dist_m = p.dist_m; f.air = p.air; f.key = p.key; f.skipped = p.skipped;
        f.shown_us = p.shown_us; f.cap_us = p.cap_us;
        frames_.push_back(f);
    }
    win_resends_.clear();
    for (auto it = std::lower_bound(resends_.begin(), resends_.end(), t0,
                                    [](const StatsResend& x, uint64_t t) { return x.t_us < t; });
         it != resends_.end(); ++it)
        win_resends_.push_back(*it);

    const auto lock = screen.screen_lock();
    const double period = lock.refresh_us > 0 ? lock.refresh_us : 0;
    auto v = std::make_shared<StatsView>();
    // Each picture is timed to its own vblank here, so the spacing is real
    // (the VRX Pro's "pacing": vsync on, pictures timed).
    // Without the pictures' captures on our clock (a radio that does not give
    // its clock: BB_GET_AP_TIME unsupported), the spacing goes by the camera's
    // rate as its headers give it.
    const int fps = g_camera_fps.load(std::memory_order_acquire);
    build_stats(frames_.data(), frames_.size(), nullptr, 0, now, ws, true, *v, period, win_resends_.data(), win_resends_.size(),
                fps >= 10 && fps <= 500 ? 1000.0f / float(fps) : 0.0f);
    // Let go of the window's copy: minutes of pictures are megabytes on a
    // receiver with little memory to spare.
    std::vector<StatsFrame>().swap(frames_);
    const gnd::LinkStats& a = link.link;
    const bool linked = a.state == gnd::kLinkUp;
    v->resend_known = resend_known;
    v->freq_mhz = linked ? a.tx_freq : 0;
    v->bw_idx = linked ? a.bw_step : -1;
    v->frame_us = linked ? a.frame_us : 0;
    v->vtx_temp_c = linked ? vtx_temp_c : -1;
    v->vrx_temp_c = vrx_temp_c;
    v->screen_hz = period > 0 ? float(1e6 / period) : 0.0f;
    v->screen_w = screen_w_;
    v->screen_h = screen_h_;
    v->screen_mode_hz = screen_mode_hz_;
    // DISPLAY > Refresh Sync, as the VRX Pro's page says it: what runs, in step or why not.
    const display::RefreshSync rs = screen.sync_status();
    v->sync_mode = rs.mode;
    v->sync_name = screen::refresh_sync_label(rs.mode);
    v->sync_holding = rs.holding;
    v->sync_why = rs.why;
    return v;
}

}  // namespace ascent
