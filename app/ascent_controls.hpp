#pragma once
// The AR9311s' menu controls: every row of the receiver's own that the
// menu shows (DISPLAY's screen rows, DVR's, HUD > Stats and the tricks', the
// region's and the channel page's, VIDEO and RADIO's shared receiver
// controls), made from what the receiver is doing (ControlFacts). The app
// (app/ascent_main.cpp) gathers the facts from its screen, recorder and
// player each frame; the UI simulator (ui_lvgl/ui_shot.cpp) hands in a
// scene's, so the menus it draws are the app's. What a row does when
// changed stays in the app (it moves the screen, the recorder, the card).
#include "screen/best_flow.hpp"
#include "screen/refresh_sync_menu.hpp"
#include "system/gnd/analog.hpp"
#include "ui/channel_controls.hpp"
#include "ui/model.hpp"
#include "ui/receiver_controls.hpp"
#include "ui/region_controls.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace ascent {

struct ControlFacts {
    // DISPLAY > Screen Mode and VIDEO > Video Mode; a screen mode on trial.
    const screen::best::Flow* best = nullptr;
    bool mode_pending = false;
    // DISPLAY > Calibrate Screen and Refresh Sync.
    bool calibrating = false;
    bool calibrated = false;
    bool screen_has_id = true;   // the screen sends an EDID ID
    screen::SyncFacts sync;
    // DISPLAY > Picture Size; full_size: the video cannot be scaled under it.
    int no_signal = 1;   // base::NoSignal
    int picture_scale = 100;
    bool picture_full_size = false;
    // DVR.
    size_t recordings = 0;
    bool recording = false, finishing = false, storage_ready = false;
    bool playback_busy = false, video_fresh = false;
    int64_t free_bytes = 0;
    std::string recordings_dir, recording_error;
    // HUD > Trick Score.
    int trick_mode = 0, trick_best = 0;
    gnd::Analog* analog = nullptr;   // the analog receiver, where it is installed
    int analog_hud = 1;              // its HUD Style (hud::setting::hud_analog)
};

class Controls {
public:
    Controls(air::Camera& c, air::Encoder& e, air::Radio& a, air::Unit& u, gnd::Radio& g,
             std::vector<kestrel_ui::ReceiverControls::VideoMode> video_modes)
        : receiver(c, e, a, u, g, std::move(video_modes)), region(g), channel(g) {}

    // What the receiver's menu offers, once at start. sound: this build can encode the air unit's microphone
    // into a recording (dvr::AudioEncoder::available(): built with libopus); without it DVR has no
    // Audio Record and no Wind Filter row, as on the VRX Pro.
    static void menu_caps(kestrel_ui::Model& model, bool beeper, bool sound);
    // Every row of its own, each frame.
    void update(kestrel_ui::Model& model, const ControlFacts& f, uint64_t now);
    // A change to a shared row: the region's, the channel page's, else
    // VIDEO's and RADIO's (the receiver controls').
    std::string apply(const std::string& id, int value, kestrel_ui::Model& model, uint64_t now);

    kestrel_ui::ReceiverControls receiver;
    kestrel_ui::RegionControls region;
    kestrel_ui::ChannelControls channel;

private:
    void analog_rows(kestrel_ui::Model& model, uint64_t now);
    void analog_readings(kestrel_ui::AnalogDetails& d, const gnd::AnalogState& s, uint64_t now);
    uint64_t analog_read_us_ = 0;
    gnd::Analog* analog_ = nullptr;
    // What the analog rows were last made from, and when (analog_rows; 0: to be
    // made again at once).
    uint64_t analog_made_us_ = 0;
    int analog_mode_ = -1, analog_hud_ = 1;
    bool analog_open_ = false, analog_told_ = false;   // (analog_told_: the receiver knows the menu is open)
};

}  // namespace ascent
