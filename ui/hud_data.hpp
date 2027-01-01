#pragma once
#include "ui/arena.hpp"
#include "ui/canopy_slots.hpp"
#include "ui/hud_place.hpp"
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace kestrel_ui {
// Display-ready input for a passive HUD. No stock packets, timestamps to
// reinterpret, user actions, framebuffer handles, LVGL objects or GL resources.
struct HudPanelData {
    bool visible = false, picked = false, fresh = false, armed = false;
    float shade = 0, rule = 0, block = 0, dim = 1, rail_dim = 1;
    float state_opacity = 0;
    // The arm wipe (ui/canopy.hpp): the rules are the accent where x <
    // arm_front, in design units; and, while it runs, the left word the
    // front is taking over (state is the new one).
    float arm_front = -60.0f;
    std::string state_old;
    std::string state;
    // What each spot shows (ui/canopy_slots.hpp), as the layout picked it.
    canopy::PanelContent content;
    // REC on the ARM line, before the state (the left panel): shown while
    // recording, its dot lit half of each second (rec_dot) - hollow while the
    // air unit's stream is recorded as it comes (rec_direct); or why a
    // recording went off, for 5 s.
    bool recording = false, rec_dot = false, rec_direct = false;
    // Beside REC, outboard: the WiFi AP on, and Debug on (logs to the card),
    // as icons (ui/status_icons.hpp).
    bool wifi = false, debug = false;
    bool out_of_step = false;   // the camera and the screen, and need not be (screen::best::StepSign)
    std::string rec_failed;
    int state_alert = 0;            // 0 normal, 1 warn, 2 crit: LOW BATT / LAND NOW
    bool primary_blink_dim = false; // the pack's critical blink, this frame (the state word dims with it)
};
enum class HudMetricId : uint16_t {
    Voltage = 1, Current, Rc, Mcs, FrequencyRaw, ReceiverVoltage, CpuTemperature,
    RfTemperatureRaw, FlightState, FlightMode, FlightTimer, Speed, Altitude,
    FcVariant, FcFirmware, MspFeed, RfState, QualityRaw, DistanceRaw, UiCadence
};
struct HudMetric {
    HudMetricId id = HudMetricId::Voltage;
    bool valid = false, metered = false;
    float level = 0;
    std::string label, value = "--", unit;
    std::vector<std::string> scale; // Display-ready labels, low to high.
};
// The analog receiver's HUD (RADIO > Receiver ANALOG), in place of the
// aircraft's: the signal on the left, the channel on the right, as the VRX Pro
// draws them (hud/hud_canopy.cpp's draw_analog_canopy, hud/hud_analog.cpp).
// The flight's figures are in the picture, Betaflight's OSD drawn by the camera.
struct AnalogHud {
    enum Style { Off = 0, Canopy = 1, Wings = 2 };   // HUD > HUD Style in ANALOG (hud_analog)
    enum class Tone : uint8_t { Quiet, Accent, Amber };
    static constexpr int kCanopySegments = 20, kWingSegments = 12;
    int style = Off;        // Off: no analog HUD (HD, or its HUD Style OFF)
    bool shown = false;     // drawn now (HudData::enabled says so to the renderer)
    bool locked = false;    // a picture is locked: LOCKED, else NO SIGNAL
    bool bars = false;      // WINGS: black bars beside a 4:3 picture, no shade needed
    Tone lock_tone = Tone::Quiet, signal_tone = Tone::Quiet;
    int lock_segments = 0, signal_segments = 0;   // lit, of the style's
    int temperature_alert = 0, supply_alert = 0;  // 0..2, as the canopy's rows
    std::string cn;         // carrier to noise, dB: "23", or "--"
    std::string antenna;    // "ANT A   A 52  B 48" (WINGS "ANT A  52/48")
    std::string temperature, supply;   // "45C", "12.1V"; empty: no reading
    std::string channel, band;         // "R1", "RACEBAND"; channel empty: none by that name
    std::string frequency;             // "5658 MHz"
    bool operator==(const AnalogHud& o) const {
        return style == o.style && locked == o.locked && bars == o.bars && lock_tone == o.lock_tone &&
               signal_tone == o.signal_tone && lock_segments == o.lock_segments && signal_segments == o.signal_segments &&
               temperature_alert == o.temperature_alert && supply_alert == o.supply_alert && cn == o.cn && antenna == o.antenna &&
               temperature == o.temperature && supply == o.supply && channel == o.channel && band == o.band && frequency == o.frequency;
    }
};
// What a renderer is laid out for, for its life (its regions, what it bakes).
enum class HudPanels : int { Canopy = 0, Arena = 1, Wings = 2 };
struct HudData {
    bool enabled = true, show_status = true;
    int theme = 0;
    int text_scale = 10; // UI Scaling, tenths, 5..20: the HUD's type and geometry alike
    // Where the HUD sits (ui/hud_place.hpp). Not on the wire (hud_protocol,
    // which recordings and the configurator's HUD export read too): like
    // text_scale it is the renderer's for its life, given when one starts
    // (HudClient's --inset/--lift, InlineHud), and a new one is a new renderer.
    hud_place::Placement placement;
    std::string status;
    std::array<HudPanelData, 2> panels;
    bool simulated = false;
    std::vector<HudMetric> metrics;
    // HUD Style ARENA (1) or ARENA FULL (2) in place of the canopy (0): its
    // panels as every receiver words them (ui/arena.hpp), the bars' parts
    // whole segments of arena::bar_segments(text_scale / 10).
    int arena_style = 0;
    std::array<kestrel_ui::arena::Panel, 2> arena_panels;
    AnalogHud analog;
    HudPanels layout() const {
        return analog.style == AnalogHud::Wings ? HudPanels::Wings : arena_style ? HudPanels::Arena : HudPanels::Canopy;
    }
    const HudMetric* metric(HudMetricId id) const {
        for (const auto& item : metrics) if (item.id == id) return &item;
        return nullptr;
    }
};
} // namespace kestrel_ui
