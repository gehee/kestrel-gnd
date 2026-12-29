#pragma once
// The UI simulator's Best Settings panels (ui/sim_scenes.hpp's Scene::best),
// the same for both engines: the flow itself (screen/best_flow.hpp) on an
// Ascent Lite+ and a screen of 1080p and 720p, taken to a step of it.
#include "screen/best_flow.hpp"

namespace best_scene {

inline kestrel_ui::CardMenu menu(int side) {
    kestrel_ui::CardMenu m;
    m.side = side;
    if (side) {
        m.rows = {{"Video Mode", "1080p 120 fps"}, {"Aspect Ratio", "16:9"}, {"Strips", "2"}, {"Max Exposure", "OFF"}, {"Anti-Flicker", "OFF"},
                  {"Rotate", "OFF"}, {"Scene", "Auto"}, {"EV", "0 EV"}, {"White Balance", "Auto"}, {"Saturation", "Auto"}, {"Contrast", "Auto"}};
        m.tabs = {"VIDEO", "RADIO", "INFO", "SERIAL"}; m.tab = 0;
    } else {
        m.rows = {{"Screen Mode", "1080p 120 Hz"}, {"Theme", "KESTREL"}, {"Background Video", "OFF"}, {"Picture Size", "100%"}, {"UI Scaling", "1.0x"},
                  {"HUD Height", "0%"}, {"HUD Inset", "OFF"}, {"No Signal", "IDLE SCREEN"}, {"ADVANCED", "", true}, {"Calibrate Screen", "DONE"},
                  {"Refresh Sync", "AUTO"}, {"Sync Margin", "0 MS"}, {"Frame Mode", "FULL FRAME"}};
        m.tabs = {"HUD", "DISPLAY", "DVR", "ALERTS", "SYSTEM"}; m.tab = 1;
    }
    return m;
}

// The flow's words with the card settled, or some ms after it opened from the
// menu of a side; next: some ms after it changed to that.
inline kestrel_ui::Prompt settled(kestrel_ui::Prompt p, int menu_ms = 0, int side = 0, const kestrel_ui::Prompt* next = nullptr, int next_ms = 0) {
    kestrel_ui::CardPrompt c;
    if (menu_ms) c.motion.from_menu(menu(side));
    const int end = menu_ms ? menu_ms : 10000;
    for (int ms = 0; ms < end; ms += 20) c.frame(p, 1000000 + uint64_t(ms) * 1000);
    if (next) {
        for (int ms = 0; ms < next_ms; ms += 20) c.frame(*next, 1000000 + uint64_t(end + ms) * 1000);
        return c.frame(*next, 1000000 + uint64_t(end + next_ms) * 1000);
    }
    return c.frame(p, 1000000 + uint64_t(end) * 1000);
}

// 1: opened from VIDEO, in step. 2: low latency, the link weak. 3: put on,
// kept or not. 4: measured. 5: the camera's rates. 6: Radio Priority. 7: Max
// Bitrate, further down its list. 8: free, out of step. 9: on its way from the
// ground's menu. 10: the settings changing. 11: on its way from the air's.
// 12: the screen's rate changed, the camera following. 13: no air unit. 14: a
// 720p screen, the camera's sizes. 15: changed, on APPLY.
constexpr int kSteps = 15;

inline kestrel_ui::Prompt prompt(int step) {
    using namespace screen::best;
    using F = kestrel_ui::Fusion::Part;
    using K = Flow::Key;
    if (!step) return {};
    Facts f;
    f.cameras = {{0, 720, 50, 100}, {1, 720, 60, 100}, {3, 720, 100, 78}, {4, 864, 120, 90}, {6, 1080, 50, 97}, {7, 1080, 60, 97}, {8, 1080, 100, 84}, {9, 1080, 120, 84}};
    const auto add = [&](int h, int hz) { f.screens.push_back({std::to_string(h * 16 / 9) + "x" + std::to_string(h) + "@" + std::to_string(hz), h * 16 / 9, h, hz, true}); };
    for (int hz : {60, 100, 120}) { if (step != 14) add(1080, hz); add(720, hz); }
    f.camera_now = 9; f.screen_now = step == 14 ? "1280x720@120" : "1920x1080@120";
    f.can_sync = f.calibrated = true;
    f.link_now = kLinkBalanced; f.frame_now = kWhole; f.early = true; f.kbps_now = 0;
    f.latency_ms = 22; f.unit = "Ascent Lite+";
    Live l;
    l.linked = l.pictures = l.holding = true;
    l.camera = 9; l.link = kLinkBalanced; l.kbps = 0; l.camera_fps = 120; l.hz = 120;
    if (step == 13) { f.cameras.clear(); f.camera_now = -1; f.unit.clear(); f.latency_ms = 0; l = {}; l.hz = 120; }
    Flow x;
    x.port.camera = [&](int i) { f.camera_now = l.camera = i; l.camera_fps = float(camera_of(f, i)->fps); };
    x.port.link = [&](int v) { f.link_now = l.link = v; };
    x.port.kbps = [&](int v) { f.kbps_now = l.kbps = v; };
    x.port.frame = [&](int v) { f.frame_now = v; };
    x.port.sync_auto = [] {};
    x.port.screen = [](const std::string&) { return false; };
    x.port.restore = [] { return false; };
    x.port.keep = [](int, const Pick&, bool) {};
    x.port.measured = [](const std::vector<Result>&) {};
    x.port.unit = [] {};
    x.port.record = [](const std::string&) {};
    x.port.measure = [](uint64_t) { return Measured{21.7f, 33.4f, 0, 3600}; };
    uint64_t t = 1000000;
    const auto pass = [&](uint64_t us) { x.facts(f); x.tick(l, t += us); };
    const auto keys = [&](std::initializer_list<K> v) { for (K k : v) x.key(k, t); };
    const auto to = [&](F part) {   // along the upper boxes
        for (K k : {K::Left, K::Right}) for (int i = 0; i < 5 && x.at() != part; i++) x.key(k, t);
    };
    x.open(f, t, false, step == 9 || step == 12 || step == 13 ? 0 : 1);
    pass(1000000);
    switch (step) {
    case 2:
        l.link_weak = true; f.max_mcs = 6;
        keys({K::Up, K::Left}); pass(100000);
        break;
    case 3: case 4: case 10:
        keys({K::Up, K::Left, K::Enter});
        for (int i = 0; i < (step == 10 ? 1 : 3); i++) pass(600000);
        if (step == 4) {   // kept, and asked to measure
            keys({K::Enter});
            for (int i = 0; i < 3; i++) pass(1000000);
            f.goal_saved = kLowLatency;
            x.open(f, t);
            pass(1000000);
            keys({K::Up, K::Enter});
            for (int i = 0; i < 35; i++) pass(1000000);
        }
        break;
    case 5: keys({K::Enter, K::Down}); break;
    case 6: to(F::CameraSize); keys({K::Down, K::Enter}); break;
    case 7: keys({K::Down, K::Enter, K::Down, K::Down, K::Down, K::Down, K::Down}); break;
    case 8:
        to(F::Lock); keys({K::Enter});
        to(F::ScreenRate); keys({K::Enter, K::Down, K::Enter});
        break;
    case 9: return settled(x.view(t), 300, 0);
    case 11: return settled(x.view(t), 300, 1);
    case 12: {
        const kestrel_ui::Prompt was = x.view(t);
        keys({K::Enter, K::Down, K::Down, K::Enter});
        const kestrel_ui::Prompt is = x.view(t);
        return settled(was, 0, 0, &is, 300);
    }
    case 14: to(F::CameraSize); keys({K::Enter}); break;
    case 15: keys({K::Down, K::Enter, K::Down, K::Down, K::Enter, K::Down}); break;
    default: break;
    }
    return settled(x.view(t));
}

}  // namespace best_scene
