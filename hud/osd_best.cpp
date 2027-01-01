// Best Settings (DISPLAY > Screen Mode, VIDEO > Video Mode) on the VRX Pro (screen/best_flow.hpp): what there is
// to pick from, how each part of a pick is put on, and its panel's keys. A
// screen mode of the size it is in goes on live, as Calibrate Screen's steps
// do; another size only at a start (display::setting::screen_mode_try), where
// the panel's question goes on (begin_screen_mode_confirm). docs/best-settings.md.
#include "hud/osd_detail.hpp"

#include <algorithm>
#include <vector>

#include "base/camera_lead.hpp"
#include "display/mode_key.h"
#include "display/sync_verified.hpp"
#include "screen/best_facts.hpp"
#include "screen/best_store.hpp"
#include "ui/card_menu.hpp"
#include "ui/settings.hpp"

namespace best = screen::best;

best::Facts OSD::best_facts() {
    best::Facts f;
    const bool linked = osd_vars.radio_link.state == 2 && !analog_on();
    best::air_facts(f, video_modes_, parts_.camera.state(), parts_.air_unit.state(), parts_.encoder.state(),
                    parts_.radio.state(), linked);
    best::stored_facts(f, settings_, screen_id_);
    f.frame_now = g_frame_mode.load();
    f.early = platform::caps().stream_decode;
    const display::ScreenProfile prof = profile();
    f.calibrated = prof.calibrated();
    // AUTO is LEAD, whatever FOLLOW's calibration step said.
    f.can_sync = platform::caps().phase_lock && g_camera_lead_mfps.load(std::memory_order_relaxed) != 0;
    if (dev && dev->has_output()) {
        const display::Mode now = dev->mode();
        const std::string saved = settings_.get(display::setting::screen_mode(screen_id_));
        for (const ScreenModeOpt& o : screen_modes()) {
            const bool same_size = o.w == now.w && o.h == now.h;
            // The HUD and the video are 16:9 at 1080p at most; another shape
            // or size only where the screen is in it.
            if (!same_size && (o.h > 1080 || std::abs(o.w * 9 - o.h * 16) > o.h)) continue;
            const std::string key = o.key();
            f.screens.push_back({key, o.w, o.h, o.hz, prof.native(key)});
            // Which one it is in: the one picked, else (Auto) the first of its rate.
            if (same_size && o.hz == now.hz && (f.screen_now.empty() || key == saved)) f.screen_now = key;
        }
    }
    const best::Measured m = best_measured(kestrel_ui::monotonic_us() - 5000000);
    if (m.pictures >= 30) f.latency_ms = m.latency_ms;
    return f;
}

// The latency ring's pictures since then: their median and p99, and how many were
// never shown. Under osd_mutex.
best::Measured OSD::best_measured(uint64_t since_us) {
    best::Measured m;
    std::vector<float> v;
    const LatencyRing& ring = osd_vars.latency_ring;
    for (size_t i = ring.size(); i-- > 0;) {
        const LatencyFrame& f = ring.at(i);
        if (f.t_us < since_us) break;
        const float ms = f.processing_ms + f.net_ms + f.dec_ms + f.disp_ms;
        if (!(ms > 0.1f)) continue;   // a gap's entry
        m.pictures++;
        m.skipped += f.skipped;
        if (f.air) v.push_back(ms);
    }
    best::set_latency(m, v);
    return m;
}

void OSD::best_wire() {
    best::Port& p = best_.port;
    p.camera = [this](int i) { parts_.camera.set_mode(i); };
    p.link = [this](int v) { parts_.radio.set_link_profile(v); };
    p.kbps = [this](int v) { parts_.encoder.set_max_bitrate(v); };
    p.frame = [](int v) { g_frame_mode = v; };
    p.frame_kept = [this](int v) { g_frame_mode = v; settings_.set(base::setting::frame_mode, v); };
    p.sync_auto = [this] {
        if (!dev) return;
        dev->set_sync_mode(display::sync_verified::effective(display::sync_verified::kAuto, profile().sync));
        dev->refollow();
    };
    p.screen = [this](const std::string& key) {
        struct kms_mode_key k;
        if (!dev || !kms_parse_mode_key(key.c_str(), &k)) return false;
        if ((int)k.w == dev->mode().w && (int)k.h == dev->mode().h) {
            dev->calibrate_end(key);
            return false;
        }
        settings_.set(display::setting::screen_mode_try, (screen_id_.empty() ? std::string("-") : screen_id_) + " " + key);
        settings_.flush();
        printf("best settings: screen mode %s - restarting to apply it\n", key.c_str());
        kestrel_request_restart();
        return true;
    };
    p.restore = [this] {
        g_frame_mode = settings_.get(base::setting::frame_mode);
        settings_.remove(display::setting::screen_mode_try);
        if (best_trial_run_) {   // this run started in the mode on trial: the saved one needs another
            printf("best settings: restarting in the screen mode it was in\n");
            settings_.flush();
            kestrel_request_restart();
            return true;
        }
        if (dev) {
            const std::string saved = settings_.get(display::setting::screen_mode(screen_id_));
            dev->calibrate_end(profile().usable(saved) ? saved : std::string());
            dev->set_sync_mode(screen_id_.empty() ? 0 : display::sync_verified::start_mode(
                settings_.get(display::setting::display_lock(screen_id_)), profile().sync));
            dev->refollow();
        }
        return false;
    };
    p.keep = [this](int goal, const best::Pick& t, bool screen_changed) {
        best::store_kept(settings_, parts_.radio.state().peer, screen_id_, goal, t);
        if (t.frame != best::kLeave) settings_.set(base::setting::frame_mode, t.frame);
        if (screen_changed) settings_.set(display::setting::screen_mode(screen_id_), t.screen.key);
        settings_.set(display::setting::display_lock(screen_id_), display::sync_verified::kAuto);
        settings_.flush();
        best_trial_run_ = false;
        printf("best settings: %s kept for %s\n", best::goal_label(goal), screen_id_.empty() ? "this screen" : screen_id_.c_str());
    };
    p.record = [this](const std::string& r) {
        if (r.empty()) settings_.remove(hud::setting::best_try);
        else settings_.set(hud::setting::best_try, r);
        settings_.flush();
    };
    p.measure = [this](uint64_t since) { return best_measured(since); };
    p.measured = [this](const std::vector<best::Result>& v) { best::store_measured(settings_, parts_.radio.state().peer, v); };
    p.unit = [this] { best::store_unit(settings_, parts_.radio.state().peer); };
}

// main()'s, before the HUD runs: a screen mode this run is trying. True: it is
// Best Settings', whose panel asks about it.
bool OSD::best_resume(const std::string& trial) {
    const std::string r = settings_.get(hud::setting::best_try);
    if (!best_.port.keep) best_wire();
    if (r.empty()) return false;
    best_.resume(r, trial, best_facts_, kestrel_ui::monotonic_us());
    best_trial_run_ = best_.showing();
    return best_trial_run_;
}

void OSD::open_best(bool calibrated, int side) {
    if (best_.showing() || cal_run_ || cal_intro_) return;
    if (!best_.port.keep) best_wire();
    best_facts_ = best_facts();
    best_.menu_was_open = !calibrated && (menu_open || ui_.menu_open);
    best_.open(best_facts_, kestrel_ui::monotonic_us(), calibrated, side);
    best_facts_us_ = 0;
    kestrel_ui::CardMenu from;
    if (kestrel_ui::card_menu(ui_, kestrel_ui::monotonic_us(), osd_vars.ui_scale, from)) {
        best_card_.motion.from_menu(std::move(from));
        best_from_menu_ = true;
    }
    menu_open = false;
    ui_.menu_open = false;   // as open_cal_intro
    render_requested = true;
    hud_wake_.poke();
}

// frame_timers, under osd_mutex.
void OSD::best_tick(int arm) {
    const uint64_t now = kestrel_ui::monotonic_us();
    if (!best_checked_) {   // once a run: what the last one left
        best_checked_ = true;
        if (!best_.showing()) best_resume("");
    }
    const bool busy = best_.showing() || best_.recovering();
    if (now - best_facts_us_ >= (busy ? 200000u : 1000000u)) {
        best_facts_us_ = now;
        best_facts_ = best_facts();
        best_.facts(best_facts_);
    }
    best::Live l;
    const gnd::RadioState g = parts_.radio.state();
    best::air_live(l, best_facts_, g, osd_vars.radio_link.state == 2 && !analog_on());
    l.armed = arm == 1;
    const uint64_t frame = last_fpv_frame_us_;
    l.pictures = l.linked && reveal_.state() == VideoState::Live && frame && now - std::min(now, frame) < 1500000;
    l.camera_fps = (float)g_camera_fps.load(std::memory_order_relaxed);
    if (dev && dev->has_output()) l.hz = (float)dev->mode().hz;
    l.holding = refresh_sync().holding;
    l.busy = DvrRecorder::instance().is_recording() ? "Stop recording first." : format_card_.formatting() ? "Wait for the format to finish." : "";
    l.free = !menu_open && !ui_.menu_open && !ui_.image.showing() && !gallery_.active() && !cal_run_ && !cal_intro_ && cal_result_.empty() && !screen_confirm_ &&
             !sync_confirm_ && !usb_storage_.showing();
    const bool was = best_.showing();
    best_.tick(l, now);
    if (was && !best_.showing()) best_closed(arm != 1);
    if (best_.showing() && now - best_drawn_us_ >= 200000) {
        best_drawn_us_ = now;
        kestrel_ui::Prompt p = best_.view(now);
        if (p != best_view_) { best_view_ = std::move(p); render_requested = true; }
    }
    const bool sign = best_sign_.on();
    const bool quiet = best_.showing() || best_.recovering() || cal_run_ || screen_confirm_ || sync_confirm_;
    if (best_sign_.update(best_.out_of_step(), l, quiet, now) != sign) {
        if (!sign) printf("best settings: the camera and the screen are out of step, and need not be\n");
        render_requested = true;
    }
}

void OSD::best_closed(bool menu) {
    if (menu && best_.menu_was_open) {
        menu_open = true;
        best_card_.motion.to_menu();
    }
    best_.menu_was_open = false;
    best_view_ = {};
    render_requested = true;
}

// Under osd_mutex: every key while its panel shows.
void OSD::best_key(int key) {
    using K = best::Flow::Key;
    const K k = key == 13 || key == '\n' ? K::Enter : key == kKeyBack || key == 27 ? K::Back
              : key == 'a' || key == 'A' || key == KEY_LEFT ? K::Left
              : key == 'd' || key == 'D' || key == KEY_RIGHT ? K::Right
              : key == 'w' || key == 'W' || key == KEY_UP || key == 0x101 ? K::Up
              : key == 's' || key == 'S' || key == KEY_DOWN || key == 0x102 ? K::Down : K::Other;
    best_.key(k, kestrel_ui::monotonic_us());
    if (!best_.showing()) best_closed(true);
    best_drawn_us_ = 0;
    render_requested = true;
}
