#include "app/ascent_controls.hpp"
#include "hud/analog_rows.hpp"
#include "system/gnd/analog_channels.hpp"
#include "ui/receiver_rows.hpp"
#include "ui/menu_rows.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>

namespace ascent {

void Controls::menu_caps(kestrel_ui::Model& model, bool beeper) {
    model.menu.beeper = beeper;   // ALERTS' sounds
    model.menu.display.calibrate_screen = true;
    model.menu.display.refresh_sync = true;
    // SYSTEM > Debug: the logs kept on the card (base/sd_log.hpp) and the
    // air unit's flight logs, as on the VRX Pro.
    model.menu.hud.card_logs = true;
    model.menu.display.no_signal = true;
    // DVR > Audio Record: the AR9311 recorder takes the air unit's
    // microphone (dvr/stream_recorder.cpp); the VRX Pro's does not.
    model.menu.dvr.audio_record = true;
}

void Controls::update(kestrel_ui::Model& model, const ControlFacts& f, uint64_t now) {
    auto& b = model.backend;
    receiver.update(b, now);
    {
        auto& c = b.controls["screen_mode"];
        c = {}; c.known = true; c.enabled = true;
        c.value = f.screen_mode_id;
        if (f.mode_pending) {
            c.action = true;
            c.text = "KEEP " + model.screen_mode;
            c.reason = "Press OK to keep. Reverting in " +
                       std::to_string((f.mode_deadline_us > now ? f.mode_deadline_us - now : 0) / 1000000 +
                                      (f.mode_deadline_us > now ? 1 : 0)) + " seconds.";
        } else {
            c.text = model.screen_mode;
            c.choices = f.screen_choices;
            if (c.choices.size() < 2) c.reason = "Additional modes require compatible firmware, monitor and compiled assets.";
        }
    }
    {
        auto& c = b.controls["calibrate_screen"];
        c = {}; c.known = true; c.action = true;
        c.enabled = !f.mode_pending && !f.calibrating;
        c.text = f.calibrated ? "DONE" : "NOT DONE";
        c.hint = "ENTER: START";
        if (!f.screen_has_id) c.warning = kestrel_ui::kNoScreenIdWarning;   // as the VRX Pro shows it
    }
    {
        const screen::SyncRow row = screen::sync_row(f.sync);
        auto& c = b.controls["refresh_sync"];
        c = {}; c.known = true; c.enabled = !f.calibrating;
        c.value = row.value;
        c.text = screen::refresh_sync_label(row.value);
        c.choices = row.choices;
        c.choice_help = row.helps;
    }
    {
        auto& c = b.controls["picture_size"];
        c = {}; c.known = true; c.enabled = true;
        c.value = f.picture_scale;
        c.text = std::to_string(f.picture_scale) + "%";
        for (int p = 100; p >= 60; p -= 5) c.choices.push_back({p, std::to_string(p) + "%"});
        if (f.picture_scale < 100 && f.picture_full_size)
            c.reason = "This video plays full size: at " + std::to_string(f.picture_scale) +
                       "% it cannot sit exactly under the HUD on this screen, or the decoder has no scaler.";
    }
    kestrel_ui::no_signal_control(b, f.no_signal);
    region.update(b);
    kestrel_ui::trick_controls(b, f.trick_mode, f.trick_best);
    channel.update(b, now, model.channel_open);
    {
        auto& c = b.controls["gallery"];
        c = {}; c.known = true; c.enabled = true; c.action = true;
        c.text = std::to_string(f.recordings) + " RECORDINGS";
    }
    {
        auto& c = b.controls["record"];
        c = {}; c.known = true; c.action = true;
        c.enabled = f.recording || (!f.playback_busy && f.storage_ready && f.video_fresh);
        c.text = f.recording ? "STOP" : f.finishing ? "SAVING" : "START";
        c.reason = f.recording_error.empty() ? "Records the received video without re-encoding." : f.recording_error;
    }
    kestrel_ui::dvr_source_control(b, false, false);
    kestrel_ui::dvr_storage_controls(b, f.recordings_dir, f.free_bytes,
                                     f.storage_ready ? "" : "Storage unavailable or less than 64 MiB free.");
    analog_ = f.analog;
    analog_hud_ = f.analog_hud;
    if (analog_) analog_rows(model, now);
}

// The analog HUD's readings. Each one that changes is a blade drawn, compared
// and blended again, and that memory traffic costs the radio's stream frames
// (measured on the VR04 HD): so they are taken once a second, and a reading
// that only wavers stays as it is.
void Controls::analog_readings(kestrel_ui::AnalogDetails& d, const gnd::AnalogState& s, uint64_t now) {
    const bool on = s.mode != gnd::ANALOG_OFF, receiving = s.mode == gnd::ANALOG_ON, bars = s.opt[gnd::kOptAspect] == 0;
    const bool set = d.on != on || d.receiving != receiving || d.hud_style != analog_hud_ || d.bars != bars || d.freq_mhz != s.freq_mhz;
    if (!set && now - analog_read_us_ < 1000000) return;
    analog_read_us_ = now;
    const bool fresh = set || d.locked != s.locked;
    d.on = on; d.receiving = receiving; d.hud_style = analog_hud_; d.bars = bars; d.freq_mhz = s.freq_mhz;
    d.locked = s.locked;
    if (fresh || std::fabs(s.cn_db - d.cn_db) >= 1.0f) { d.cn_db = s.cn_db; d.quality = s.quality; }
    if (fresh || std::abs(s.steady_pct - d.steady_pct) >= 5) d.steady_pct = s.steady_pct;
    // Which antenna the last frame came from changes with nearly every frame
    // where both are as good; its share of the last seconds says it, in fives.
    const int share = s.ant_a_pct < 0 ? -1 : (s.ant_a_pct + 2) / 5 * 5;
    if (fresh || share < 0 || d.ant_a_pct < 0 || std::abs(s.ant_a_pct - d.ant_a_pct) >= 5) d.ant_a_pct = share;
    if (fresh || d.ant_a_pct < 0) d.antenna = s.antenna;
    else if (d.ant_a_pct != 50) d.antenna = d.ant_a_pct < 50;
}

// RADIO > Receiver, and the analog receiver's tabs while it is on: the VRX
// Pro's rows (hud/analog_rows), its channel page here a list.
void Controls::analog_rows(kestrel_ui::Model& model, uint64_t now) {
    auto& b = model.backend;
    const gnd::AnalogState s = analog_->state();
    // Made again at every turn of the main loop the rows took 7 % of a core,
    // which the decoder needs. A changed setting, the receiver on or off and
    // the menu opened are seen at once, the readings 10 times a second in the
    // menu and twice with it closed. And at once where the rows are gone: any
    // change of the HD link makes all of the menu's controls anew without them.
    if (analog_made_us_ && b.controls.count("analog_rx") && s.mode == analog_mode_ && model.menu_open == analog_open_ &&
        now - analog_made_us_ < (model.menu_open ? 100000u : 500000u)) return;
    analog_made_us_ = now; analog_mode_ = s.mode; analog_open_ = model.menu_open;
    hud::analog_controls(b, s);
    auto& rx = b.controls["analog_rx"];
    if (s.mode == gnd::ANALOG_ENTERING || s.mode == gnd::ANALOG_LEAVING) {
        rx.enabled = false;
        rx.reason = "The radio restarts.";
    }
    rx.warning = s.error;
    const bool on = s.mode != gnd::ANALOG_OFF, was = model.menu.analog.on;
    model.menu.radio.analog = true;
    auto& caps = model.menu.analog;
    caps.on = model.menu.hud.analog = on;
    analog_readings(b.analog, s, now);
    caps.hold_antenna = s.can_hold_antenna;
    caps.diversity = caps.fusion = caps.low_delay = caps.channel_page = false;
    caps.hue = !(s.pal && s.locked);
    // The air unit's tabs become the receiver's own, and back: the menu stays
    // where it was asked from.
    if (on != was) {
        if (model.menu_open && model.side == 1) model.focus_row("analog_rx", now);
        else ++model.menu_version;
    }
    if (!on) return;
    {
        auto& c = b.controls["analog_channel"];
        c.action = false;
        c.hint.clear();
        int band = 0, ch = 0;
        const bool named = gnd::find_analog_channel(s.freq_mhz, band, ch);
        c.value = named ? band * 8 + ch : -1;
        c.choices.clear();
        if (!named) c.choices.push_back({-1, c.text});
        for (int i = 0; i < gnd::kAnalogBandCount * 8; i++) {
            char t[32];
            snprintf(t, sizeof t, "%c%d  %d MHz", gnd::kAnalogBands[i / 8].letter, i % 8 + 1, gnd::kAnalogBands[i / 8].mhz[i % 8]);
            c.choices.push_back({i, t});
        }
    }
    {
        // HUD Style in ANALOG, its own (HD's is the UI's preferences'), as the
        // VRX Pro's (hud/osd_menu_rows.cpp).
        auto& c = b.controls["analog_hud"];
        c = {}; c.known = c.enabled = c.live = true;
        c.value = analog_hud_;
        c.choices = {{0, "OFF"}, {1, "CANOPY"}, {2, "WINGS"}};
        c.text = c.choices[size_t(std::clamp(analog_hud_, 0, 2))].label;
    }
    auto action = [&](const char* id, const char* hint) -> kestrel_ui::ReceiverControl& {
        auto& c = b.controls[id];
        c = {}; c.known = c.enabled = c.action = true; c.hint = hint;
        return c;
    };
    action("analog_reset", "ENTER: RESET");
    const int preset = s.opt[gnd::kOptPreset];
    const bool saved = s.presets_saved & (1u << (preset - 1));
    action("analog_preset_save", "ENTER: SAVE").text = saved ? "REPLACE" : "";
    auto& load = action("analog_preset_load", "ENTER: LOAD");
    load.enabled = saved;
    if (!saved) load.text = "EMPTY";
}

std::string Controls::apply(const std::string& id, int value, kestrel_ui::Model& model, uint64_t now) {
    analog_made_us_ = 0;   // (the rows show it at the next turn)
    if (id == "analog_hud") return "HUD Style changed";   // (saved by the receiver's loop)
    if (analog_ && analog_->state().mode == gnd::ANALOG_ON) {
        if (id == "analog_channel") {
            if (value >= 0 && value < gnd::kAnalogBandCount * 8) analog_->tune(gnd::analog_channel_mhz(value / 8, value % 8));
            return "Analog channel tuned";
        }
        if (id == "analog_reset") { analog_->picture_reset(); return "Picture reset"; }
        const int preset = analog_->state().opt[gnd::kOptPreset];
        if (id == "analog_preset_save") { analog_->preset_save(preset); return "Preset " + std::to_string(preset) + " saved"; }
        if (id == "analog_preset_load") {
            if (!analog_->preset_load(preset)) throw std::runtime_error("This preset holds no picture");
            return "Preset " + std::to_string(preset) + " loaded";
        }
        if (hud::analog_apply(id, value, *analog_)) return "Analog setting changed";
    }
    if (region.owns(id)) return region.apply(id, value);
    if (id == "channel" || id == "channel_hop") return channel.apply(id, value, model.backend);
    return receiver.apply(id, value, now);
}

}  // namespace ascent
