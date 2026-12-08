#pragma once
// The menu's VIDEO, RADIO, HUD, DISPLAY, DVR and SYSTEM tabs, once for every receiver: their rows in
// order, their names, help and choices, and what each choice sets in the UI's
// preferences. A receiver says what it can offer (VideoCaps, RadioCaps,
// HudCaps, DisplayCaps, DvrCaps, SystemCaps); the rows it makes itself (the air unit's
// and the radio's controls, the trick score and library, the screen's own,
// the build and the region's) are listed here only for their place, name
// and help.
#include "ui/model.hpp"
#include "ui/menu_caps.hpp"
#include <string>
#include <vector>

namespace kestrel_ui {

// The styles each HUD has.
std::vector<HudStyleChoice> canopy_styles();         // OFF, CANOPY, CANOPY+WARNINGS (the AR9311s)
std::vector<HudStyleChoice> vector_styles();         // OFF, VECTOR
std::vector<HudStyleChoice> canopy_arena_styles();   // OFF, CANOPY, CANOPY+WARNINGS, ARENA, ARENA FULL (the VRX Pro)

// The tab's rows for these preferences. Each row of ours has its choices and
// value; an external one (trick_mode, trick_library) only its place.
std::vector<MenuRow> hud_rows(const UiPreferences& p, const HudCaps& caps);
// The choice a row of ours is on (-1: not ours).
int hud_choice(const UiPreferences& p, const std::string& id, const HudCaps& caps);
// Puts a row of ours on a choice (false: not ours, or no such choice).
bool set_hud_choice(UiPreferences& p, const std::string& id, int choice, const HudCaps& caps);

// The DISPLAY tab's rows: Theme and UI Scaling are ours (the UI's
// preferences); Background Video, Picture Size, Brightness, No Signal, Screen
// Mode, Refresh Sync, Sync Margin and Frame Mode are the screen's, made by the
// receiver (external). ADVANCED is a heading.
std::vector<MenuRow> display_rows(const UiPreferences& p, const DisplayCaps& caps);
int display_choice(const UiPreferences& p, const std::string& id);
bool set_display_choice(UiPreferences& p, const std::string& id, int choice);

// The SYSTEM tab's rows, for the zone the menu shows (-1: none chosen): Build,
// Version, Decoder, WiFi AP, then WHERE YOU FLY (a heading) with Amateur
// Licence, Area, Country, and Timezone where the country has more than one
// zone (region_timezone_listed). All external: the receiver gives the values,
// the region's from region_choices (ui/region_controls.hpp).
std::vector<MenuRow> system_rows(int zone, const SystemCaps& caps);

// VIDEO: Video Mode, Max Bitrate, [Strips, Max Exposure, Anti-Flicker], then
// the camera's: Rotate, [Scene], EV, White Balance, Saturation, Contrast,
// Sharpness, 3D DNR, Focus Mode. All external; their ids are their names.
std::vector<MenuRow> video_rows(const VideoCaps& caps);

// RADIO: [Analog Receiver]; unlinked Bind, VRX Radio Firmware; linked
// Channel, TX Power Mode, TX Power, [Max MCS], [Max Bandwidth], VRX Radio
// Firmware, [Link Profile], Auto Standby. All external.
std::vector<MenuRow> radio_rows(const RadioCaps& caps);

// DVR: Source, [Recording], [Gallery], Folder, Space Left, then Format SD
// Card or Format DVR. All external: the recorder gives the values. Source is
// editable only with screen_source.
std::vector<MenuRow> dvr_rows(const DvrCaps& caps);

} // namespace kestrel_ui
