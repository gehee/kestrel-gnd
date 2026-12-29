#include "ui/sim_scenes.hpp"

#include <cstring>
#include <cstdlib>
#include <algorithm>
#include <cstdio>
#include <deque>
#include <string>

#include "ui/hud_theme.hpp"

namespace kestrel_ui {
namespace sim {

int Scene::bw_step() const {
    switch (bw_mhz) {
    case 2: return 1;
    case 5: return 2;
    case 10: return 3;
    case 20: return 4;
    case 40: return 5;
    default: return 0;
    }
}

UiPreferences Scene::prefs() const {
    UiPreferences p;
    p.clock = 0;
    p.hud_warnings = true;
    p.theme = theme;
    p.hud = hud;
    p.bf_osd = bf_osd;
    p.debug = debug;
    p.fps_counter = resources;
    p.hud_height = hud_height;
    p.hud_inset = hud_inset;
    return p;
}

Scene Scene::at(int ms) const {
    Scene s = *this;
    for (const auto& st : steps)
        if (st.at_ms <= ms) st.change(s);
    return s;
}

size_t Scene::steps_by(int ms) const {
    size_t n = 0;
    for (const auto& st : steps) n += st.at_ms <= ms;
    return n;
}

std::string Scene::shot_name(size_t i) const {
    const auto t = shot_times();
    if (t.size() <= 1) return name;
    char b[16];
    snprintf(b, sizeof(b), "_t%04d", t[i]);
    return name + std::string(b);
}

namespace {

// A linked scene's figures: MCS 8 on 20 MHz, disarmed, nothing else on.
Scene linked(const char* name, const char* title) {
    Scene s{name, title};
    s.link = Link::Up;
    s.arm = 0;
    s.cell_v = 4.05f;
    s.amps = 1.2f;
    return s;
}

std::vector<Scene> make() {
    std::vector<Scene> v;
    v.push_back(Scene{"idle", "No air unit: the idle screen"});
    {
        Scene s = linked("disarmed", "Linked, disarmed: MCS 8 at 20 MHz, 42 m");
        v.push_back(s);
    }
    {
        Scene s = linked("armed_timer", "Armed, flight timer 1'15\"");
        s.arm = 1; s.timer_s = 75; s.cell_v = 3.92f; s.amps = 12.4f;
        v.push_back(s);
    }
    {
        Scene s = linked("recording", "Armed and recording: REC and its dot");
        s.arm = 1; s.timer_s = 75; s.cell_v = 3.92f; s.amps = 12.4f; s.recording = true;
        v.push_back(s);
    }
    {
        Scene s = linked("recording_direct", "Armed and recording the stream as it comes: a hollow dot");
        s.arm = 1; s.timer_s = 75; s.cell_v = 3.92f; s.amps = 12.4f; s.recording = true; s.rec_direct = true;
        v.push_back(s);
    }
    {
        Scene s = linked("status_icons", "Recording with the WiFi and Debug icons");
        s.recording = true; s.wifi = true; s.debug = true;
        v.push_back(s);
    }
    {
        Scene s = linked("icons_no_rec", "WiFi and Debug icons, not recording");
        s.wifi = true; s.debug = true;
        v.push_back(s);
    }
    {
        Scene s = linked("mcs10_40", "Strong link: MCS 10 at 40 MHz, SNR 31 dB, 18 m");
        s.mcs = 10; s.bw_mhz = 40; s.snr_db = 31.0f; s.dist_m = 18;
        s.video_mbps = 32.0f; s.link_mbps = 48.0f;
        v.push_back(s);
    }
    {
        Scene s = linked("mcs3_5", "Weak link: MCS 3 at 5 MHz, SNR 6 dB, 1.24 km");
        s.mcs = 3; s.bw_mhz = 5; s.snr_db = 6.0f; s.dist_m = 1240;
        s.video_mbps = 2.1f; s.link_mbps = 3.0f;
        v.push_back(s);
    }
    {
        Scene s = linked("link_lost", "Link lost: no link, no picture");
        s.link = Link::Lost;
        v.push_back(s);
    }
    {
        Scene s = linked("snr_dist", "SNR 18 dB, 312 m");
        s.snr_db = 18.0f; s.dist_m = 312;
        v.push_back(s);
    }
    {
        Scene s = linked("strip_latency", "Latency strip by strip: 25|23ms");
        s.strips = 2; s.strip_ms[0] = 25.0f; s.strip_ms[1] = 23.0f; s.latency_ms = 24.0f;
        v.push_back(s);
    }
    {
        Scene s = linked("battery_warning", "Battery warning: 3.42 V a cell, the FC's warning");
        s.arm = 1; s.timer_s = 192; s.cell_v = 3.42f; s.amps = 18.0f; s.batt_alert = 1;
        v.push_back(s);
    }
    {
        Scene s = linked("battery_critical", "Battery critical: 3.21 V a cell");
        s.arm = 1; s.timer_s = 241; s.cell_v = 3.21f; s.amps = 21.0f; s.batt_alert = 2;
        v.push_back(s);
    }
    // SYSTEM > Debug's figures, top left, with fixed figures (both engines take
    // them as given, not measured): a CPU core red while
    // recording; amber CPU and memory over the menu; CPU and memory alone, with no
    // decoder or encoder counts, as the VRX Pro reads.
    {
        Scene s = linked("resources", "Resources, recording: one core at 96% red, decoder and encoder rates");
        s.arm = 1; s.timer_s = 75; s.cell_v = 3.92f; s.amps = 12.4f; s.recording = true;
        s.resources = true;
        s.res.cpu_pct = 62; s.res.core_pct = {96, 28}; s.res.mem_used_mb = 98; s.res.mem_total_mb = 137;
        s.res.decoded_ps = 60; s.res.dropped_ps = 0; s.res.encoded_ps = 60;
        v.push_back(s);
    }
    {
        Scene s = linked("menu_system_resources", "Resources over GOGGLE > SYSTEM: a core at 81% and MEM 82% amber, 2 drops a second");
        s.menu_tab = 5;
        s.resources = true; s.ui_rate = "58 FPS  MAX 21.4 MS";
        s.res.cpu_pct = 48; s.res.core_pct = {81, 15}; s.res.mem_used_mb = 112; s.res.mem_total_mb = 137;
        s.res.decoded_ps = 58; s.res.dropped_ps = 2;
        v.push_back(s);
    }
    {
        Scene s = linked("resources_cpu_mem", "Resources with CPU and memory only (no decoder or encoder counts, as the VRX Pro)");
        s.resources = true; s.ui_rate = "30 FPS  MAX 6.1 MS";
        s.res.cpu_pct = 12; s.res.core_pct = {20, 9, 12, 7}; s.res.mem_used_mb = 412; s.res.mem_total_mb = 1983;
        v.push_back(s);
    }
    static const struct { int tab; const char* name; const char* title; } tabs[] = {
        {0, "menu_video", "Menu: AIR UNIT > VIDEO"},
        {1, "menu_radio", "Menu: AIR UNIT > RADIO"},
        {7, "menu_serial", "Menu: AIR UNIT > SERIAL"},
        {6, "menu_info", "Menu: AIR UNIT > INFO"},
        {2, "menu_hud", "Menu: GOGGLE > HUD"},
        {3, "menu_display", "Menu: GOGGLE > DISPLAY"},
        {4, "menu_dvr", "Menu: GOGGLE > DVR"},
        {8, "menu_alerts", "Menu: GOGGLE > ALERTS"},
        {5, "menu_system", "Menu: GOGGLE > SYSTEM"},
    };
    for (const auto& t : tabs) {
        Scene s = linked(t.name, t.title);
        s.menu_tab = t.tab;
        v.push_back(s);
    }
    {
        // A P1 Air in 720p100, saying each mode's field of view (fov=):
        // Video Mode, the tab's first row, reads "720p 100 fps" (its field of view is on the card).
        Scene s = linked("menu_video_fov", "Menu: AIR UNIT > VIDEO, a P1 Air in 720p100");
        s.menu_tab = 0;
        s.p1_fov = true;
        v.push_back(s);
    }
    {
        Scene s = linked("menu_video_1080p120", "Menu: AIR UNIT > VIDEO, an Ascent Lite+ in 1080p120");
        s.menu_tab = 0;
        s.lite_1080p120 = true;
        v.push_back(s);
    }
    {
        Scene s = linked("menu_video_1080p50", "Menu: AIR UNIT > VIDEO, an Ascent Lite+ in 1080p50");
        s.menu_tab = 0;
        s.lite_1080p50 = true;
        v.push_back(s);
    }
    {
        // The same in 4:3: Aspect Ratio under Video Mode.
        Scene s = linked("menu_video_4x3", "Menu: AIR UNIT > VIDEO, an Ascent Lite+ in 4:3 at 120, on Aspect Ratio");
        s.menu_tab = 0;
        s.menu_row = 1;
        s.aspect_4x3 = true;
        v.push_back(s);
    }
    // VIDEO > Image on a Lite+: opened, as it was, a value changed, and White
    // Balance's long list; and another theme. In this order: it opens on the
    // setting it was left on (Brightness, Brightness, Saturation).
    for (const auto& [name, title, keys, theme] : {
             std::tuple{"image_open", "VIDEO > Image: opened, nothing changed", std::vector<Key>{}, 0},
             {"image_before", "VIDEO > Image: the picture as it was", std::vector<Key>{Key::Right, Key::Enter}, 0},
             {"image_changed", "VIDEO > Image: Saturation changed", std::vector<Key>{Key::Down, Key::Down, Key::Right, Key::Right, Key::Right}, 0},
             {"image_white_balance", "VIDEO > Image: White Balance, in the middle of its list",
              std::vector<Key>{Key::Up, Key::Right, Key::Right, Key::Right, Key::Right, Key::Right, Key::Right, Key::Right, Key::Right, Key::Right}, 3}}) {
        Scene s = linked(name, title);
        s.menu_tab = 0; s.menu_row = 2; s.lite_1080p120 = s.camera_said = true; s.theme = theme;
        s.keys = {Key::Enter};
        s.keys.insert(s.keys.end(), keys.begin(), keys.end());
        s.settle_ms = 3000;
        v.push_back(s);
    }
    {
        // A GT Pro 4W: its levels go on to 4 W, in watts from 1 W.
        Scene s = linked("menu_radio_gt_pro", "Menu: AIR UNIT > RADIO, a GT Pro 4W on 4 W AUTO");
        s.menu_tab = 1;
        s.gt_pro_mw = 4001;
        v.push_back(s);
    }
    {
        Scene s = linked("gt_pro_2w5", "Armed, a GT Pro 4W on 2.5 W");
        s.arm = 1; s.timer_s = 75;
        s.gt_pro_mw = 2000;
        v.push_back(s);
    }
    {
        // The picker, before a tab: the picked blade's name in the accent.
        Scene s = linked("menu_pick_ground", "Menu: the picker, GOGGLE picked");
        s.menu_pick = 0;
        v.push_back(s);
    }
    {
        // BACK on the picker: its names fade out with the canopy's wake, seen
        // through as they go (the VRX Pro's set_fade), never darkened.
        Scene s = linked("menu_pick_close", "Scenario: the picker, BACK at 0.6 s, its names fading out");
        s.menu_pick = 0;
        s.steps = {{600, [](Scene& x) { x.menu_pick = -1; }}};
        s.shots_ms = {500, 700, 800, 1000};
        v.push_back(s);
    }
    {
        Scene s = linked("standby", "Air unit in standby: STANDBY on the right blade");
        s.standby = true;
        v.push_back(s);
    }
    {
        // The air unit's heat protection (ui/canopy.hpp vtx_heat_warning):
        // the words turn every 1.2 s from the warning's start, VTX HOT first.
        Scene s = linked("vtx_hot", "Scenario: VTX at 92 C, disarmed: VTX HOT, then CAM OFF SOON");
        s.arm = 0; s.vtx_c = 92.0f;
        s.shots_ms = {600, 1800};
        v.push_back(s);
    }
    {
        Scene s = linked("vtx_hot_armed", "VTX at 92 C, armed: VTX HOT alone (no camera cut while armed)");
        s.arm = 1; s.timer_s = 75; s.vtx_c = 92.0f;
        v.push_back(s);
    }
    {
        // Past the idle screen's coming in (no picture from the start): CAM
        // OFF's turn at 3 s, VTX HOT's at 4.2 s.
        Scene s = linked("vtx_camera_off", "Scenario: the camera off for heat, no picture: CAM OFF, then VTX HOT");
        s.arm = 0; s.vtx_c = 96.0f; s.camera_hot = true;
        s.shots_ms = {3000, 4200};
        v.push_back(s);
    }
    // Every theme over the armed HUD.
    for (int th = 1; th < hud_theme_count(); th++) {
        static char names[8][24], titles[8][48];
        if (th >= 8) break;
        snprintf(names[th], sizeof(names[th]), "theme_%d", th);
        snprintf(titles[th], sizeof(titles[th]), "Theme %d (%s), armed and recording", th, hud_theme_at(th).name);
        Scene s = linked(names[th], titles[th]);
        s.arm = 1; s.timer_s = 75; s.cell_v = 3.92f; s.amps = 12.4f; s.recording = true;
        s.theme = th;
        v.push_back(s);
    }
    {
        Scene s = linked("arena", "HUD Style ARENA");
        s.hud = 2; s.arm = 1; s.timer_s = 75; s.cell_v = 3.92f; s.amps = 12.4f;
        v.push_back(s);
    }
    {
        Scene s = linked("arena_full", "HUD Style ARENA FULL");
        s.hud = 3; s.arm = 1; s.timer_s = 75; s.cell_v = 3.92f; s.amps = 12.4f;
        v.push_back(s);
    }
    {
        Scene s = linked("arena_full_lost", "HUD Style ARENA FULL, link lost");
        s.hud = 3; s.link = Link::Lost;
        v.push_back(s);
    }
    {
        Scene s = linked("hud_off", "HUD style OFF, recording");
        s.hud = 0; s.recording = true;
        v.push_back(s);
    }
    // DISPLAY > HUD Height and HUD Inset (ui/hud_place.hpp): the canopy's
    // blades moved with them, and nothing else, on both engines.
    {
        Scene s = linked("place_up", "HUD Height UP 10%: the blades raised, armed and recording");
        s.arm = 1; s.timer_s = 75; s.cell_v = 3.92f; s.amps = 12.4f; s.recording = true; s.wifi = true;
        s.hud_height = 10;
        v.push_back(s);
    }
    {
        Scene s = linked("place_inset", "HUD Inset 10%: the blades in from the edges, Resources where they were");
        s.arm = 1; s.timer_s = 75; s.cell_v = 3.92f; s.amps = 12.4f; s.recording = true;
        s.resources = true;
        s.res.cpu_pct = 62; s.res.core_pct = {71, 53}; s.res.mem_used_mb = 98; s.res.mem_total_mb = 137;
        s.res.decoded_ps = 60; s.res.dropped_ps = 0; s.res.encoded_ps = 60;
        s.hud_inset = 10;
        v.push_back(s);
    }
    {
        Scene s = linked("place_down_weak", "HUD Height DOWN 8%, inset 4%: weak link, the edge's warning on the screen's edges");
        s.mcs = 3; s.bw_mhz = 5; s.snr_db = 6.0f; s.dist_m = 1240;
        s.video_mbps = 2.1f; s.link_mbps = 3.0f;
        s.resources = true; s.ui_rate = "30 FPS  MAX 6.1 MS";
        s.res.cpu_pct = 12; s.res.core_pct = {20, 9, 12, 7}; s.res.mem_used_mb = 412; s.res.mem_total_mb = 1983;
        s.hud_height = -8; s.hud_inset = 4;
        v.push_back(s);
    }
    {
        Scene s = linked("place_arena", "HUD Style ARENA, HUD Inset 8% and Height UP 6%");
        s.hud = 2; s.arm = 1; s.timer_s = 75; s.cell_v = 3.92f; s.amps = 12.4f;
        s.hud_inset = 8; s.hud_height = 6;
        v.push_back(s);
    }
    {
        Scene s = linked("place_pick", "The picker over blades at the most: Inset 20%, Height UP 20%");
        s.menu_pick = 0;
        s.hud_inset = 20; s.hud_height = 20;
        v.push_back(s);
    }
    {
        Scene s = linked("place_betaflight", "HUD Inset 10%, Height UP 10%: the Betaflight OSD where it was");
        s.hud_inset = 10; s.hud_height = 10;
        s.bf_osd = true;
        s.bf_text = {{{1, 24}, "ACRO"}, {{1, 46}, "16.4V"}, {{9, 21}, "LOW BATTERY"},
                     {{17, 1}, "WWW MMM 0123456789"}, {{18, 22}, "DISARMED"}, {{18, 46}, "02:37"}};
        v.push_back(s);
    }
    {
        Scene s = linked("betaflight_osd", "HUD > Betaflight OSD: the flight controller's text");
        s.bf_osd = true;
        s.bf_text = {{{1, 24}, "ACRO"}, {{1, 46}, "16.4V"}, {{9, 21}, "LOW BATTERY"},
                     {{17, 1}, "WWW MMM 0123456789"}, {{18, 22}, "DISARMED"}, {{18, 46}, "02:37"}};
        v.push_back(s);
    }
    // Scenarios: the state changing as the pilot would see it.
    {
        // The idle screen, then the air unit heard: the HUD comes in.
        // From the scene before (linked), the aircraft is let go after 3 s
        // without the radio and 1.5 s of hold (canopy::AircraftPresence):
        // idle by 5 s, then the link and the rebuild sweep.
        Scene s{"link_up", "Scenario: no air unit, the panels idle, then the link comes up at 6 s"};
        s.arm = 0; s.cell_v = 4.05f; s.amps = 1.2f;
        s.steps = {{6000, [](Scene& x) { x.link = Link::Up; }}};
        s.shots_ms = {5800, 6200, 7500};
        v.push_back(s);
    }
    {
        // Held 3 s + 1.5 s after the loss (canopy::AircraftPresence), then
        // IDLE; back at 7 s with the rebuild sweep.
        Scene s = linked("link_drop", "Scenario: linked, the link lost at 1 s (idle by 5.5 s), back at 7 s");
        s.steps = {{1000, [](Scene& x) { x.link = Link::Lost; }},
                   {7000, [](Scene& x) { x.link = Link::Up; }}};
        s.shots_ms = {800, 1400, 3000, 6400, 7200, 8500};
        v.push_back(s);
    }
    {
        // Flying away: the SNR and the MCS fall, the range grows.
        Scene s = linked("signal_fade", "Scenario: the signal fades - SNR 24, 14, then 5 dB; MCS 8, 5, 1");
        s.arm = 1; s.timer_s = 40; s.cell_v = 3.9f; s.amps = 14.0f;
        s.steps = {{800, [](Scene& x) { x.snr_db = 14; x.mcs = 5; x.dist_m = 420; x.video_mbps = 9; x.link_mbps = 12; }},
                   {1800, [](Scene& x) { x.snr_db = 5; x.mcs = 1; x.dist_m = 1480; x.video_mbps = 2.4f; x.link_mbps = 3.2f; x.fec_error = 0.3f; }}};
        s.shots_ms = {600, 1500, 2600};
        v.push_back(s);
    }
    {
        // A punch-out sags the pack under the warning, then it recovers.
        Scene s = linked("battery_dip", "Scenario: battery dips to 3.38 V a cell at 0.8 s, back to 3.82 V at 1.6 s");
        s.arm = 1; s.timer_s = 120; s.cell_v = 3.85f; s.amps = 15.0f;
        s.steps = {{800, [](Scene& x) { x.cell_v = 3.38f; x.amps = 62.0f; x.batt_alert = 1; }},
                   {1600, [](Scene& x) { x.cell_v = 3.82f; x.amps = 14.0f; x.batt_alert = 0; }}};
        s.shots_ms = {600, 1200, 1900, 3200};
        v.push_back(s);
    }
    {
        Scene s = linked("arm_disarm", "Scenario: armed at 0.5 s, the timer runs, disarmed at 3.5 s");
        s.steps = {{500, [](Scene& x) { x.arm = 1; x.timer_s = 0; x.amps = 9.0f; }},
                   {2500, [](Scene& x) { x.timer_s = 2; }},
                   {3500, [](Scene& x) { x.arm = 0; x.amps = 1.2f; }}};
        s.shots_ms = {300, 1000, 3000, 4000, 5800};
        v.push_back(s);
    }
    {
        // The REC dot from its start: lit for 0-0.5 s of each second.
        Scene s = linked("recording_start", "Scenario: recording starts at 1 s, stops at 3.5 s");
        s.arm = 1; s.timer_s = 30; s.cell_v = 3.95f; s.amps = 10.0f;
        s.steps = {{1000, [](Scene& x) { x.recording = true; }},
                   {3500, [](Scene& x) { x.recording = false; }}};
        s.shots_ms = {800, 1250, 1750, 2250, 4200};
        v.push_back(s);
    }
    {
        // DVR > USB Storage on: its panel over the picture.
        Scene s = linked("usb_storage", "DVR > USB Storage on: the card on the computer");
        s.usb_storage = true;
        v.push_back(s);
    }
    {
        // Best Settings (Screen Mode, Video Mode), step by step.
        const std::pair<const char*, const char*> steps[] = {
            {"best_choose", "Best Settings: opened from VIDEO > Video Mode, in step"},
            {"best_low_latency", "Best Settings: low latency, on a weak link with Max MCS set"},
            {"best_keep", "Best Settings: put on, in step, kept or not"},
            {"best_done", "Best Settings: measured"},
            {"best_list_rate", "Best Settings: the camera's rates, the screen following"},
            {"best_list_priority", "Best Settings: Radio Priority"},
            {"best_list_bitrate", "Best Settings: Max Bitrate, further down its list"},
            {"best_free", "Best Settings: the rates free, out of step"},
            {"best_opening", "Best Settings: on its way from the ground unit's menu to the card"},
            {"best_changing", "Best Settings: the camera and the link changing"},
            {"best_opening_air", "Best Settings: on its way from the air unit's menu to the card"},
            {"best_follow", "Best Settings: the screen's rate changed, the camera following"},
            {"best_no_air", "Best Settings: no air unit, the screen alone"},
            {"best_720p_screen", "Best Settings: a 720p screen, the camera's sizes"},
            {"best_apply", "Best Settings: a Max Bitrate set, CUSTOM, on APPLY"}};
        int step = 0;
        for (const auto& [name, title] : steps) {
            Scene s = linked(name, title);
            s.best = ++step;
            v.push_back(s);
        }
        // Calibrate Screen's steps, the bar on its way across.
        step = 0;
        for (const auto& [name, title] : {std::pair{"calibrate_step", "Calibrate Screen: a mode on trial, the bar on its way"},
                                          {"calibrate_check", "Calibrate Screen: is the picture back, the bar at the right edge"},
                                          {"calibrate_follow", "Calibrate Screen: Refresh Sync FOLLOW, the bar at the left edge"}}) {
            Scene s = linked(name, title);
            s.calibrate = ++step;
            v.push_back(s);
        }
        Scene s = linked("out_of_step", "The out-of-step sign beside WiFi and Debug, disarmed");
        s.arm = 0; s.out_of_step = s.wifi = s.debug = true;
        v.push_back(s);
    }
    {
        Scene s = linked("latency_spike", "Scenario: latency 25 ms, 48 ms at 0.8 s, back at 1.8 s");
        s.steps = {{800, [](Scene& x) { x.latency_ms = 48; }},
                   {1800, [](Scene& x) { x.latency_ms = 25; }}};
        s.shots_ms = {600, 1500, 3000};
        v.push_back(s);
    }
#ifdef KESTREL_AR
    // AR's strip and panel, the VRX Pro's.
    {
        auto pills = [](ArLauncher& a, const char* text, ArLauncher::State st) {
            for (int i = 0; i < ArLauncher::kNone; i++) { a.cards[size_t(i)].pill = text; a.cards[size_t(i)].state = st; }
        };
        auto tile = [](ArLauncher& a, const char* id, const char* value, bool on, const char* note = "", bool off = false) {
            for (auto& t : a.tiles) if (t.id == id) { t.value = value; t.on = on; t.note = note; t.off = off; }
        };
        auto rest = [tile](ArLauncher& a) {
            tile(a, "ar_room_m", "NOT SET", false);
            tile(a, "ar_courses", "NONE CHOSEN", false); tile(a, "ar_area", "NONE HERE", false);
            tile(a, "ar_area_delete", "NONE HERE", false, "", true); tile(a, "ar_ceiling_m", "BY COUNTRY: 120 M", false, "", true);
            tile(a, "ar_air_race_level", "EASY", false, "", true);
            tile(a, "ar_gyro", "AUTO: CAMERA", false);
            tile(a, "ar_style", "NEON", false);
            tile(a, "ar_ghost", "OFF", false, "NEEDS A COURSE"); tile(a, "ar_rabbit", "OFF", false, "NEEDS A COURSE");
            tile(a, "ar_lines", "OFF", false, "FLY FIRST");
            for (const char* id : {"ar_signal", "ar_home", "ar_map", "ar_ceiling"}) tile(a, id, "OFF", false);
        };
        auto page = [&](const char* name, const char* title, int focus, std::function<void(ArLauncher&)> fill) {
            Scene s = linked(name, title);
            s.arm = 0;
            s.launcher = [fill = std::move(fill)](ArLauncher& a) {
                a.on = a.strip = true;
                fill(a);
                if (a.chosen == ArLauncher::kNone || !a.need.empty()) return;
                a.need = a.cards[size_t(a.chosen)].pill;
                a.need_state = a.cards[size_t(a.chosen)].state;
            };
            s.launcher_focus = focus;
            v.push_back(s);
        };
        page("ar_panel", "AR panel: Sky Runner on, a quad with a GPS", 2, [=](ArLauncher& a) {
            rest(a); pills(a, "READY", ArLauncher::State::Ready);
            a.chosen = 1; a.cards[1].best = "14 RINGS"; a.quad = "ASCENT LITE   \xE2\x80\xA2   14 SATELLITES"; a.place = "GPS 14 SATS";
            a.cards[0].pill = "NEEDS A COURSE"; a.cards[0].state = ArLauncher::State::Missing;
            tile(a, "ar_lines", "LAST ONE", true);
            tile(a, "ar_home", "ON", true); tile(a, "ar_map", "ON", true); tile(a, "ar_ceiling", "ON", true);
            tile(a, "ar_ceiling_m", "BY COUNTRY: 120 M", false);
        });
        page("ar_panel_indoor", "AR panel: a quad without a GPS, Pop-up Gates in a room, with a best", ArLauncher::kCards, [=](ArLauncher& a) {
            rest(a); pills(a, "NEEDS GPS", ArLauncher::State::Missing);
            a.chosen = 2; a.cards[2].best = "14 POINTS"; a.quad = "P1 AIR   \xE2\x80\xA2   NO GPS"; a.place = "VISION ONLY";
            for (int i : {1, 2}) { a.cards[size_t(i)].pill = "READY"; a.cards[size_t(i)].state = ArLauncher::State::Ready; }
            for (int i = 0; i < ArLauncher::kNone; i++) a.cards[size_t(i)].off = a.cards[size_t(i)].state == ArLauncher::State::Missing;
            tile(a, "ar_room_m", "6 M", true);
            for (const char* id : {"ar_courses", "ar_area", "ar_ghost", "ar_rabbit", "ar_lines", "ar_signal", "ar_home", "ar_map", "ar_ceiling"}) tile(a, id, id[3] == 'c' && id[4] == 'o' ? "NONE CHOSEN" : id[3] == 'a' ? "NONE HERE" : "OFF", false, "NEEDS GPS", true);
        });
        page("ar_panel_gyro", "AR panel: the view turned by Betaflight's gyro", ArLauncher::kCards + ArLauncher::kPlaceTiles - 2, [=](ArLauncher& a) {
            rest(a); pills(a, "READY", ArLauncher::State::Ready);
            a.chosen = 2; a.quad = "ASCENT LITE   \xE2\x80\xA2   17 SATELLITES"; a.place = "GPS 17 SATS";
            tile(a, "ar_gyro", "BETAFLIGHT", true);
        });
        page("ar_panel_no_data", "AR panel: linked, nothing from the flight controller", ArLauncher::kNone, [=](ArLauncher& a) {
            rest(a); pills(a, "NO FLIGHT CONTROLLER DATA", ArLauncher::State::Missing); a.quad = "P1 AIR";
        });
        page("ar_panel_gates", "AR panel: AR Gates on, still waiting for the GPS", ArLauncher::kCards + ArLauncher::kPlaceTiles, [=](ArLauncher& a) {
            rest(a); pills(a, "WAITING FOR GPS: 4", ArLauncher::State::Soon);
            a.chosen = 0; a.cards[0].best = "0:42.18"; a.quad = "ASCENT LITE   \xE2\x80\xA2   4 SATELLITES"; a.place = "GPS 4 SATS";
            tile(a, "ar_courses", "THE BIG OAK", true); tile(a, "ar_area", "MADE HERE", true); tile(a, "ar_area_delete", "OK TWICE", false);
            tile(a, "ar_ghost", "ON", true, "FLY A LAP FIRST"); tile(a, "ar_rabbit", "5 %", true, "FLY A LAP FIRST");
        });
        v.back().theme = 3;
        page("ar_panel_playground", "AR panel: Freestyle Playground on, with a best", 4, [=](ArLauncher& a) {
            rest(a); pills(a, "READY", ArLauncher::State::Ready);
            a.chosen = 4; a.cards[4].best = "310 POINTS"; a.quad = "ASCENT LITE   \xE2\x80\xA2   17 SATELLITES"; a.place = "GPS 17 SATS";
        });
        page("ar_panel_air_race", "AR panel: Air Race on, with a best", 5, [=](ArLauncher& a) {
            rest(a); pills(a, "READY", ArLauncher::State::Ready);
            a.chosen = 5; a.cards[5].best = "1840 POINTS"; a.quad = "ASCENT LITE   \xE2\x80\xA2   17 SATELLITES"; a.place = "GPS 17 SATS";
            tile(a, "ar_air_race_level", "MEDIUM", true);
        });
        page("ar_panel_race_level", "AR panel: Air Race's level, and a Play Area made", ArLauncher::kCards + ArLauncher::kPlaceTiles - 3, [=](ArLauncher& a) {
            rest(a); pills(a, "READY", ArLauncher::State::Ready);
            a.chosen = 5; a.cards[5].best = "710 POINTS"; a.quad = "ASCENT LITE   \xE2\x80\xA2   17 SATELLITES"; a.place = "GPS 17 SATS";
            tile(a, "ar_area", "MADE HERE", true); tile(a, "ar_area_delete", "OK TWICE", false);
            tile(a, "ar_gyro", "AUTO: BETAFLIGHT", false);
            tile(a, "ar_air_race_level", "HARD", true);
        });
        page("ar_panel_bando", "AR panel: Bando on, with a best", 6, [=](ArLauncher& a) {
            rest(a); pills(a, "READY", ArLauncher::State::Ready);
            a.chosen = 6; a.cards[6].best = "2350 POINTS"; a.quad = "ASCENT LITE   \xE2\x80\xA2   17 SATELLITES"; a.place = "GPS 17 SATS";
        });
        page("ar_panel_snake", "AR panel: Snake on, with a best", 7, [=](ArLauncher& a) {
            rest(a); pills(a, "READY", ArLauncher::State::Ready);
            a.chosen = 7; a.cards[7].best = "23 PELLETS"; a.quad = "ASCENT LITE   \xE2\x80\xA2   17 SATELLITES"; a.place = "GPS 17 SATS";
        });
        page("ar_panel_sky_rock", "AR panel: Floating Island on, with a best", 8, [=](ArLauncher& a) {
            rest(a); pills(a, "READY", ArLauncher::State::Ready);
            a.chosen = 8; a.cards[8].best = "1850 POINTS"; a.quad = "ASCENT LITE   \xE2\x80\xA2   17 SATELLITES"; a.place = "GPS 17 SATS";
        });
        page("ar_panel_style", "AR panel: the art style, low poly", ArLauncher::kCards + ArLauncher::kPlaceTiles - 1, [=](ArLauncher& a) {
            rest(a); pills(a, "READY", ArLauncher::State::Ready);
            a.chosen = 8; a.quad = "ASCENT LITE   \xE2\x80\xA2   17 SATELLITES"; a.place = "GPS 17 SATS";
            tile(a, "ar_style", "LOW POLY", true);
        });
        page("ar_strip", "AR's strip: Sky Runner and two extras, ready", -1, [=](ArLauncher& a) {
            rest(a); pills(a, "READY", ArLauncher::State::Ready); a.chosen = 1; a.place = "GPS 17 SATS"; a.hints = true;
            tile(a, "ar_ghost", "ON", true); tile(a, "ar_home", "ON", true);
        });
        page("ar_strip_vision", "AR's strip: by the picture alone, not stood still yet", -1, [=](ArLauncher& a) {
            rest(a); a.chosen = 2; a.place = "VISION ONLY"; a.need = "LEAVE STILL 2 S, THEN ARM"; a.need_state = ArLauncher::State::Soon;
            tile(a, "ar_map", "ON", true);
        });
        page("ar_strip_no_data", "AR's strip: everything on, nothing from the flight controller", -1, [=](ArLauncher& a) {
            rest(a); pills(a, "NO FLIGHT CONTROLLER DATA", ArLauncher::State::Missing); a.chosen = 4;
            for (auto& t : a.tiles) t.on = t.extra;
        });
        page("ar_strip_none", "AR's strip: on, nothing chosen yet", -1, [=](ArLauncher& a) { rest(a); a.place = "GPS 12 SATS"; });
    }
#endif
    // Each tab's rows, the cursor walked down them (the help text follows it).
    static const struct { int tab; const char* tname; int rows; } walk[] = {
        {0, "video", 5}, {1, "radio", 8}, {7, "serial", 6}, {6, "info", 6},
        {2, "hud", 14}, {3, "display", 10}, {4, "dvr", 8}, {8, "alerts", 14}, {5, "system", 12},
    };
    static std::deque<std::pair<std::string, std::string>> labels;   // names and titles live here (a deque: they never move)
    for (const auto& w : walk)
        for (int row = 1; row < w.rows; row++) {
            labels.push_back({std::string("row_") + w.tname + "_" + (row < 10 ? "0" : "") + std::to_string(row),
                              std::string("Menu ") + Model::tab_name(w.tab) + ", row " + std::to_string(row + 1)});
            Scene s = linked(labels.back().first.c_str(), labels.back().second.c_str());
            s.menu_tab = w.tab;
            s.menu_row = row;
            s.settle_ms = 1200;
            v.push_back(s);
        }
    return v;
}

}  // namespace

const std::vector<Scene>& scenes() {
    // UI_SIM_ONLY: the scenes whose names start with it, for a quick look at one page.
    static const std::vector<Scene> v = [] {
        std::vector<Scene> all = make();
        if (const char* only = std::getenv("UI_SIM_ONLY"))
            all.erase(std::remove_if(all.begin(), all.end(), [&](const Scene& s) { return std::strncmp(s.name, only, std::strlen(only)) != 0; }), all.end());
        return all;
    }();
    return v;
}

const std::vector<Picture>& pictures() {
    static const std::vector<Picture> v = [] {
        std::vector<Picture> p;
        for (const auto& sc : scenes()) {
            const auto t = sc.shot_times();
            for (size_t i = 0; i < t.size(); i++) {
                std::string title = sc.title;
                if (t.size() > 1) {
                    char b[32];
                    snprintf(b, sizeof(b), " - at %d ms", t[i]);
                    title += b;
                }
                p.push_back({sc.shot_name(i), title});
            }
        }
        return p;
    }();
    return v;
}

}  // namespace sim
}  // namespace kestrel_ui
