#pragma once
// What AR's strip and panel say (ui/ar_launcher.hpp), worked out of what is known of the quad and the session: shared by
// the receivers that have AR, the VRX Pro (hud/osd_ar_launcher.cpp) and the DJI Goggles 3 (app/goggles_ar.cpp).
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>

#include "ar/calib.hpp"
#include "ar/quad_check.hpp"
#include "hud/ar_view.hpp"
#include "msp/msp_osd.hpp"
#include "system/air/unit.hpp"

struct ArNow {   // the session, as the launcher tells of it
    bool recording = false, lap = false, flown = false, area_known = false;
    int turns_by = 0;                    // 1 the camera's gyro, 2 the flight controller's, 0 neither yet
    std::map<std::string, int> offers;   // what the game offers for its options (Game::offers): the canyon flown in, to be kept
    std::string course, best;
    ar::Learned quad;
};

struct ArPanelFacts {
    std::shared_ptr<const armod::Library> mods;
    ArChoice chosen;
    bool eye = true;                 // this receiver follows the camera at all
    std::function<bool(int)> by_picture;     // can this game be played by the picture alone
    ArNow session;
    uint64_t now = 0;
    bool power = false, armed = false, analog = false, linked = false;
    int area = 0;                            // 2: one is being made; 1: there is one here
    uint64_t link_us = 0, open_us = 0;       // since when it is linked; when the flight controller was first asked
    MspTelemState msp;
    const uint64_t* msp_us = nullptr;        // when each group of it came
    const air::UnitState* unit = nullptr;
    uint64_t sei_us = 0;                     // the flight controller's last answer in the video
    double answers_hz = -1;                  // and how often its gyro comes so (ar::AnswerRate)
    bool baro = true;
    int no_gps = 1, fov = 0;                 // ar_no_gps, ar_fov_deg
    bool gps_fixed = false;
    int word = 0;                            // ar::VioFlight::Word
    int gyro = 0, sounds = 0;
    std::string sound_note;
    uint64_t area_ask_us = 0;                // DELETE was pressed once
    std::string said;
    uint64_t said_us = 0;
    kestrel_ui::ArStrip* strip = nullptr;
};
// What the flight controller says of itself, for ar::need_of.
void ar_fc_facts(const MspTelemState& m, const uint64_t* us, uint64_t now, uint64_t sei_us, bool baro, ar::Facts* k);
kestrel_ui::ArLauncher ar_panel_fill(const ArPanelFacts& f);
