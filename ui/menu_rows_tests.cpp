// The HUD tab every receiver lists (ui/menu_rows.hpp): each receiver's rows in
// order, the VRX Pro's as its own menu had them (plus Link Edge Warning), and
// every choice of every row set and read back.
#include "ui/menu_rows.hpp"
#include "ui/region_controls.hpp"
#include "region/zones.hpp"
#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>
using namespace kestrel_ui;
namespace {
void check(bool ok, const std::string& why) {
    if (!ok) throw std::runtime_error(why);
    std::printf("ok: %s\n", why.c_str());
}
std::string names(const std::vector<MenuRow>& rows) {
    std::string out;
    for (const auto& r : rows) out += (out.empty() ? "" : ", ") + r.name;
    return out;
}
const MenuRow* find(const std::vector<MenuRow>& rows, const std::string& id) {
    for (const auto& r : rows) if (r.id == id) return &r;
    return nullptr;
}
// Every choice of every row of ours: set, then read back as that choice.
void walk(UiPreferences p, const HudCaps& caps, const char* who) {
    for (const auto& row : hud_rows(p, caps)) {
        if (row.external || !row.editable) continue;
        for (int c = 0; c < int(row.options.size()); ++c) {
            UiPreferences q = p;
            check(set_hud_choice(q, row.id, c, caps) && hud_choice(q, row.id, caps) == c,
                  std::string(who) + ": " + row.name + " = " + row.options[size_t(c)]);
            const MenuRow* again = find(hud_rows(q, caps), row.id);
            check(again && again->value == row.options[size_t(c)], std::string(who) + ": " + row.name + " reads it back");
        }
        check(!set_hud_choice(p, row.id, int(row.options.size()), caps), std::string(who) + ": " + row.name + " has no choice past its last");
    }
}
}  // namespace

int main() {
    try {
        HudCaps vrx;
        vrx.styles = canopy_arena_styles();
        vrx.link_edge_warning = vrx.receiver_battery = true;
        UiPreferences p;
        p.hud = 1;
        auto rows = hud_rows(p, vrx);
        check(names(rows) == "HUD Style, Betaflight OSD, Canopy Voltage, Battery Type, Battery Cells, Voltage Offset, "
                             "Clock, Dynamic HUD, Trick Score, Trick Library, Debug Info, Link Edge Warning",
              "The VRX Pro's HUD tab, in its order: " + names(rows));
        check(find(rows, "hud")->options == std::vector<std::string>{"OFF", "CANOPY", "CANOPY+WARNINGS", "ARENA", "ARENA FULL"},
              "The VRX Pro's styles");
        check(find(rows, "trick_mode")->external && find(rows, "trick_library")->external,
              "The trick rows are the receiver's own");
        p.hud = 2;
        check(!find(hud_rows(p, vrx), "per_cell"), "Canopy Voltage only with the canopy up");
        check(find(hud_rows(p, vrx), "hud")->value == "ARENA", "ARENA reads as ARENA");
        p.hud = 1;
        walk(p, vrx, "VRX Pro");

        HudCaps ar;
        ar.styles = canopy_styles();
        ar.receiver_battery = ar.link_edge_warning = ar.fps_counter = true;
        ar.supply_mv = 12000;
        rows = hud_rows(p, ar);
        check(names(rows) == "HUD Style, Betaflight OSD, Canopy Voltage, Battery Type, Battery Cells, Voltage Offset, "
                             "Clock, Dynamic HUD, Trick Score, Trick Library, Debug Info, Link Edge Warning, FPS Counter",
              "The AR9311s' HUD tab, in its order: " + names(rows));
        check(find(rows, "voltage_offset")->value == "0.00 (12.00V)", "Voltage Offset shows the reading it gives");
        UiPreferences w = p;
        check(set_hud_choice(w, "hud", 2, ar) && w.hud == 1 && w.hud_warnings, "CANOPY+WARNINGS: the canopy, warnings on");
        check(hud_choice(w, "hud", vrx) == 2, "The VRX Pro has CANOPY+WARNINGS too");
        HudCaps plain;
        plain.styles = {{"OFF", 0, false, false}, {"CANOPY", 1, false, true}};
        check(hud_choice(w, "hud", plain) == 1, "Where there are no warnings to choose, it is the canopy");
        walk(p, ar, "AR9311");

        HudCaps vec = ar;
        vec.styles = vector_styles();
        check(!find(hud_rows(p, vec), "per_cell") && find(hud_rows(p, vec), "hud")->value == "VECTOR",
              "The vector HUD: no canopy voltage");
        vec.betaflight_assets = false;
        const MenuRow* bf = find(hud_rows(p, vec), "bf_osd");
        check(bf && !bf->editable && bf->value == "ASSETS MISSING", "Betaflight OSD without its glyphs");

        UiPreferences arena = p;
        arena.hud = 3;
        check(hud_choice(arena, "hud", ar) == 1, "ARENA where there is none: the HUD on");
        // DISPLAY: the VRX Pro's rows as its menu had them, the AR9311s' as theirs.
        DisplayCaps vrx_screen{true, true, true};
        check(names(display_rows(p, vrx_screen)) == "Theme, Background Video, Picture Size, UI Scaling, Brightness, "
                                                    "No Signal, ADVANCED, Screen Mode, Refresh Sync, Sync Margin, Frame Mode",
              "The VRX Pro's DISPLAY tab, in its order");
        vrx_screen.sync_margin = false;
        check(!find(display_rows(p, vrx_screen), "sync_margin"), "Sync Margin only with Refresh Sync on");
        const auto screen = display_rows(p, DisplayCaps{});
        check(names(screen) == "Theme, Background Video, Picture Size, UI Scaling, Brightness, ADVANCED, Screen Mode, Frame Mode",
              "The AR9311s' DISPLAY tab, in its order");
        check(find(screen, "ADVANCED")->heading && find(screen, "screen_mode")->external, "A heading, and the screen's own rows");
        check(find(screen, "ui_scale")->value == "1.0x" && find(screen, "ui_scale")->options.size() == 16, "UI Scaling 0.5x .. 2.0x");
        for (const char* id : {"theme", "ui_scale"}) {
            const MenuRow* row = find(screen, id);
            for (int c = 0; c < int(row->options.size()); ++c) {
                UiPreferences q = p;
                check(set_display_choice(q, id, c) && find(display_rows(q, DisplayCaps{}), id)->value == row->options[size_t(c)],
                      row->name + " = " + row->options[size_t(c)]);
            }
            check(!set_display_choice(p, id, int(row->options.size())), row->name + " has no choice past its last");
        }
        // SYSTEM: the same rows on both, Timezone only where the country has more than one.
        check(names(system_rows(-1, SystemCaps{})) == "Build, Version, Decoder, WiFi AP, WHERE YOU FLY, Amateur Licence, "
                                                      "Area, Country",
              "SYSTEM with no area chosen: no Timezone");
        const int toronto = zones::find("America/Toronto");
        check(toronto >= 0 && find(system_rows(toronto, SystemCaps{}), "timezone"), "Canada: Timezone listed");
        int single = -1;
        for (int z = 0; z < zones::zone_count() && single < 0; ++z) if (!region_timezone_listed(z)) single = z;
        check(single >= 0 && !find(system_rows(single, SystemCaps{}), "timezone"), "A country of one zone: no Timezone");
        SystemCaps web; web.web_region = true;
        check(find(system_rows(-1, web), "area")->help.find("web page") != std::string::npos, "The VRX Pro's web page in Area's help");
        // The region's steps, as the VRX Pro's menu took them.
        const auto at = region_choices(-1, false);
        check(!at.at("country").enabled && at.at("area").choices.front().label == "NOT SET", "No area: Country waits for one");
        const int area = zones::zone(toronto).area, canada = zones::zone(toronto).country;
        const int first = region_pick("area", area, -1);
        check(first >= 0 && zones::zone(first).area == area, "A new area lands on its first country's first zone");
        check(region_pick("area", area, toronto) == toronto, "The same area keeps the zone");
        const int in_canada = region_pick("country", canada, first);
        check(zones::zone(in_canada).country == canada && zones::zones_in(area, canada).front() == in_canada,
              "A new country lands on its first zone");
        check(region_pick("area", -1, toronto) == -1, "NOT SET clears it");
        bool refused = false;
        try { region_pick("country", canada, -1); } catch (const std::exception&) { refused = true; }
        check(refused, "No country without an area");
        // VIDEO: the format block, then the camera's rows; Scene only where the camera has scenes.
        VideoCaps all_video{true, true, true, true};
        check(names(video_rows(all_video)) == "Video Mode, Max Bitrate, Strips, Max Exposure, Anti-Flicker, Rotate, Scene, EV, "
                                             "White Balance, Saturation, Contrast, Sharpness, 3D DNR, Focus Mode",
              "VIDEO with everything an air unit can have");
        check(names(video_rows(VideoCaps{false, true, false, false})) == "Video Mode, Max Bitrate, Max Exposure, Rotate, EV, "
              "White Balance, Saturation, Contrast, Sharpness, 3D DNR, Focus Mode", "VIDEO on a P1 Air without strips: no Scene");
        // RADIO: the VRX Pro's order on both.
        RadioCaps radio;
        check(names(radio_rows(radio)) == "Bind, VRX Radio Firmware", "RADIO unlinked: Bind and the firmware");
        radio.analog = true;
        check(names(radio_rows(radio)) == "Analog Receiver, Bind, VRX Radio Firmware", "Analog Receiver first, linked or not");
        radio.analog = false; radio.linked = true; radio.max_mcs = radio.link_profile = radio.open8030 = true;
        check(names(radio_rows(radio)) == "Channel, Channel Hop, TX Power Mode, TX Power, Max MCS, Max Bandwidth, VRX Radio Firmware, "
                                          "Link Profile, Auto Standby", "RADIO linked on Open8030");
        check(find(radio_rows(radio), "max_bw")->help.find("no restart") != std::string::npos, "Max Bandwidth's help on Open8030");
        radio.max_mcs = radio.link_profile = radio.open8030 = false; radio.channel = false;
        check(names(radio_rows(radio)) == "TX Power Mode, TX Power, Max Bandwidth, VRX Radio Firmware, Auto Standby",
              "RADIO linked on stock firmware, no channel choice");
        // DVR: the VRX Pro's four rows; the AR9311s add Recording and Gallery
        // and format the whole card.
        DvrCaps dvr;
        check(names(dvr_rows(dvr)) == "Source, Folder, Space Left, Format DVR", "DVR on a VRX Pro without a screen encoder");
        check(!find(dvr_rows(dvr), "dvr_source")->editable, "Source a reading without the screen");
        dvr.screen_source = true;
        check(find(dvr_rows(dvr), "dvr_source")->editable, "Source a choice with the screen");
        DvrCaps ascent{false, true, true, true};
        check(names(dvr_rows(ascent)) == "Source, Recording, Gallery, Folder, Space Left, Format SD Card", "DVR on the AR9311s");
        std::puts("PASS: every receiver's VIDEO, RADIO, HUD, DISPLAY, DVR and SYSTEM tabs from one list");
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
}
