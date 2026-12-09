#include "ui/menu_rows.hpp"
#include "ui/hud_theme.hpp"
#include "ui/region_controls.hpp"
#include <algorithm>
#include <cstdio>

namespace kestrel_ui {
namespace {
MenuRow choice(const char* id, const char* name, int at, std::vector<std::string> options, std::string help) {
    MenuRow row;
    row.id = id; row.name = name; row.help = std::move(help);
    row.value = at >= 0 && at < int(options.size()) ? options[size_t(at)] : "--";
    row.options = std::move(options);
    row.editable = row.options.size() > 1;
    return row;
}
MenuRow external(const char* id, const char* name, const char* help) {
    MenuRow row;
    row.id = id; row.name = name; row.help = help; row.external = true;
    return row;
}
const char* const kOffOn[] = {"OFF", "ON"};
std::vector<std::string> off_on() { return {kOffOn[0], kOffOn[1]}; }

// Voltage Offset: -1.00 V .. +1.50 V in 50 mV, each with the reading it gives
// when there is one.
std::vector<std::string> offsets(int supply_mv) {
    std::vector<std::string> out;
    out.reserve(51);
    for (int mv = -1000; mv <= 1500; mv += 50) {
        char buf[32];
        const char sign = mv < 0 ? '-' : mv > 0 ? '+' : ' ';
        const int a = mv < 0 ? -mv : mv;
        if (supply_mv > 0) {
            const float shown = std::max(0, supply_mv + mv) / 1000.0f;
            if (mv) std::snprintf(buf, sizeof(buf), "%c%d.%02d (%.2fV)", sign, a / 1000, (a % 1000) / 10, shown);
            else std::snprintf(buf, sizeof(buf), "0.00 (%.2fV)", shown);
        } else {
            if (mv) std::snprintf(buf, sizeof(buf), "%c%d.%02dV", sign, a / 1000, (a % 1000) / 10);
            else std::snprintf(buf, sizeof(buf), "0.00V");
        }
        out.emplace_back(buf);
    }
    return out;
}

int style_at(const UiPreferences& p, const HudCaps& caps) {
    const auto& s = caps.styles;
    for (size_t i = 0; i < s.size(); ++i)
        if (s[i].hud == p.hud && s[i].warnings == (p.hud_warnings && p.hud != 0)) return int(i);
    for (size_t i = 0; i < s.size(); ++i)
        if (s[i].hud == p.hud) return int(i);
    // An overlay this receiver has not (ARENA where there is none): the HUD on.
    for (size_t i = 0; i < s.size(); ++i)
        if ((s[i].hud != 0) == (p.hud != 0)) return int(i);
    return 0;
}
} // namespace

std::vector<HudStyleChoice> canopy_styles() {
    return {{"OFF", 0, false, false}, {"CANOPY", 1, false, true}, {"CANOPY+WARNINGS", 1, true, true}};
}
std::vector<HudStyleChoice> vector_styles() { return {{"OFF", 0, false, false}, {"VECTOR", 1, false, false}}; }
std::vector<HudStyleChoice> canopy_arena_styles() {
    return {{"OFF", 0, false, false}, {"CANOPY", 1, false, true}, {"CANOPY+WARNINGS", 1, true, true},
            {"ARENA", 2, false, false}, {"ARENA FULL", 3, false, false}};
}

int hud_choice(const UiPreferences& p, const std::string& id, const HudCaps& caps) {
    if (id == "hud") return style_at(p, caps);
    if (id == "bf_osd") return p.bf_osd;
    if (id == "per_cell") return p.per_cell ? 0 : 1;
    if (id == "battery") return p.battery;
    if (id == "battery_cells") return p.battery_cells;
    if (id == "voltage_offset") return (p.voltage_offset_mv + 1000) / 50;
    if (id == "clock") return p.clock;
    if (id == "dynamic") return p.dynamic;
    if (id == "debug") return p.debug;
    if (id == "link_edge_warning") return p.link_edge_warning;
    if (id == "fps_counter") return p.fps_counter;
    return -1;
}

bool set_hud_choice(UiPreferences& p, const std::string& id, int v, const HudCaps& caps) {
    auto in = [&](int n) { return v >= 0 && v < n; };
    if (id == "hud") {
        if (!in(int(caps.styles.size()))) return false;
        p.hud = caps.styles[size_t(v)].hud;
        p.hud_warnings = caps.styles[size_t(v)].warnings;
    } else if (id == "bf_osd" && in(2)) p.bf_osd = v;
    else if (id == "per_cell" && in(2)) p.per_cell = v == 0;
    else if (id == "battery" && in(2)) p.battery = v;
    else if (id == "battery_cells" && in(7)) p.battery_cells = v;
    else if (id == "voltage_offset" && in(51)) p.voltage_offset_mv = v * 50 - 1000;
    else if (id == "clock" && in(5)) p.clock = v;
    else if (id == "dynamic" && in(4)) p.dynamic = v;
    else if (id == "debug" && in(2)) p.debug = v;
    else if (id == "link_edge_warning" && in(2)) p.link_edge_warning = v;
    else if (id == "fps_counter" && in(2)) p.fps_counter = v;
    else return false;
    return true;
}

std::vector<MenuRow> hud_rows(const UiPreferences& p, const HudCaps& caps) {
    std::vector<MenuRow> rows;
    auto at = [&](const char* id) { return hud_choice(p, id, caps); };
    std::vector<std::string> styles;
    bool warnings = false;
    for (const auto& s : caps.styles) { styles.push_back(s.label); warnings |= s.warnings; }
    const int style = style_at(p, caps);
    // On a canopy: what it reads and where from, said where the style is chosen.
    const bool canopy = style >= 0 && style < int(caps.styles.size()) && caps.styles[size_t(style)].canopy;
    rows.push_back(choice("hud", "HUD Style", style, std::move(styles), canopy
        ? std::string("Battery, flight mode and GPS come from the flight controller (polled over MSP) and the "
                      "HUD's movement from the camera's IMU.\nLink quality is still read off Betaflight's OSD: "
                      "enable that element there.")
        : std::string("Which overlay is drawn over the video.") +
          (warnings ? " CANOPY+WARNINGS adds Betaflight-driven low-battery alerts." : "")));
    if (caps.betaflight_assets)
        rows.push_back(choice("bf_osd", "Betaflight OSD", at("bf_osd"), off_on(), "Draw Betaflight's own OSD across the screen."));
    else {
        MenuRow row; row.id = "bf_osd"; row.name = "Betaflight OSD"; row.value = "ASSETS MISSING";
        row.help = "Install the generated Betaflight glyph atlas.";
        rows.push_back(row);
    }
    if (p.hud != 0 && style < int(caps.styles.size()) && caps.styles[size_t(style)].canopy)
        rows.push_back(choice("per_cell", "Canopy Voltage", at("per_cell"), {"PER CELL", "PACK"},
            "The canopy's headline voltage: per cell reads the same on any pack size."));
    if (caps.receiver_battery) {
        rows.push_back(choice("battery", "Battery Type", at("battery"), {"LIPO", "LI-ION"},
            "This receiver's own pack, for its low-supply warning: LiPo amber at 3.5 V a cell, red at 3.3 V; "
            "Li-ion amber at 3.3 V, red at 3.1 V."));
        rows.push_back(choice("battery_cells", "Battery Cells", at("battery_cells"), {"AUTO", "1S", "2S", "3S", "4S", "5S", "6S"},
            "Cells in this receiver's pack. AUTO guesses from the voltage, which a low Li-ion pack can fool "
            "(a flat 4S reads as a healthy 3S): set it for Li-ion."));
        std::string help = "Offset added to the receiver's supply voltage reading to match a multimeter.";
        if (caps.supply_mv > 0) {
            char h[80];
            std::snprintf(h, sizeof(h), "Supply calibration offset (raw %.2fV -> %.2fV).", caps.supply_mv / 1000.0f,
                          std::max(0, caps.supply_mv + p.voltage_offset_mv) / 1000.0f);
            help = h;
        }
        rows.push_back(choice("voltage_offset", "Voltage Offset", at("voltage_offset"), offsets(caps.supply_mv), help));
    }
    rows.push_back(choice("clock", "Clock", at("clock"), {"OFF", "IDLE ONLY 12H", "IDLE ONLY 24H", "ON 12H", "ON 24H"},
        "When the time is shown at the top of the screen, and how it is written."));
    rows.push_back(choice("dynamic", "Dynamic HUD", at("dynamic"), {"OFF", "SMALL", "MEDIUM", "EXTREME"},
        "Move the panels horizontally and vertically with the aircraft's camera IMU or flight-controller "
        "attitude, while keeping them level."));
    rows.push_back(external("trick_mode", "Trick Score",
        "Flips, rolls, spins and loops, read from the camera's IMU or the flight controller's, scored over the "
        "picture: tricks within 2.5 s of each other make a combo. AUTO scores only while armed; ON scores "
        "disarmed too, for the bench."));
    rows.push_back(external("trick_library", "Trick Library",
        "Every trick the score reads: a quad flying it, how it is flown, its points, and how often you have "
        "landed it."));
    rows.push_back(choice("debug", "Debug", at("debug"), off_on(),
        caps.card_logs
            ? "The radio's current frame and bandwidth under the right panel, and the logs kept on the card beside "
              "the recordings: this receiver's, the radio's frame by frame, and the air unit's flight logs."
            : "Show the radio's current frame and bandwidth under the right panel."));
    if (caps.link_edge_warning)
        rows.push_back(choice("link_edge_warning", "Link Edge Warning", at("link_edge_warning"), off_on(),
            "Amber for a weak link, red for a very weak link or stalled video."));
    if (caps.fps_counter)
        rows.push_back(choice("fps_counter", "FPS Counter", at("fps_counter"), off_on(),
            "Show the screen's frame rate and its slowest frame of the last second in the top right corner, "
            "menu open or not."));
    return rows;
}

int display_choice(const UiPreferences& p, const std::string& id) {
    if (id == "theme") return p.theme;
    if (id == "ui_scale") return p.ui_scale - 5;
    return -1;
}

bool set_display_choice(UiPreferences& p, const std::string& id, int v) {
    if (id == "theme" && v >= 0 && v < hud_theme_count()) p.theme = v;
    else if (id == "ui_scale" && v >= 0 && v <= 15) p.ui_scale = v + 5;
    else return false;
    return true;
}

std::vector<MenuRow> display_rows(const UiPreferences& p, const DisplayCaps& caps) {
    std::vector<MenuRow> rows;
    std::vector<std::string> themes, scales;
    for (int i = 0; i < hud_theme_count(); ++i) themes.push_back(hud_theme_at(i).name);
    for (int i = 5; i <= 20; ++i) scales.push_back(std::to_string(i / 10) + "." + std::to_string(i % 10) + "x");
    rows.push_back(choice("theme", "Theme", display_choice(p, "theme"), std::move(themes), "Which hues carry which meaning."));
    rows.push_back(external("bg_video", "Background Video", "Play the idle scene when nothing is linked."));
    rows.push_back(external("picture_size", "Picture Size", "Shrink the whole picture if your optics clip the edges."));
    rows.push_back(choice("ui_scale", "UI Scaling", display_choice(p, "ui_scale"), std::move(scales),
        "Size of the HUD's type and the menu's contents. The panels stay put."));
    if (caps.no_signal) rows.push_back(external("no_signal", "No Signal", "What the screen shows when the video stops."));
    MenuRow advanced; advanced.id = advanced.name = "ADVANCED"; advanced.heading = true;
    rows.push_back(advanced);
    rows.push_back(external("screen_mode", "Screen Mode", "The screen's resolution and refresh rate."));
    if (caps.refresh_sync) rows.push_back(external("refresh_sync", "Refresh Sync", "The screen's refresh timed to the camera's pictures."));
    if (caps.refresh_sync && caps.sync_margin)
        rows.push_back(external("sync_margin", "Sync Margin", "Refresh Sync's refresh this much later."));
    rows.push_back(external("frame_mode", "Frame Mode", "How pictures go from the radio to the screen."));
    return rows;
}

std::vector<MenuRow> system_rows(int zone, const SystemCaps& caps) {
    std::vector<MenuRow> rows;
    rows.push_back(external("build", "Build", "When this receiver application was built."));
    rows.push_back(external("version", "Version", "The receiver application version and source revision."));
    rows.push_back(external("decoder", "Decoder", "The hardware video decoder."));
    rows.push_back(external("wifi", "WiFi AP", "The VRX's own WiFi access point, for the phone view."));
    MenuRow where; where.id = where.name = "WHERE YOU FLY"; where.heading = true;
    rows.push_back(where);
    rows.push_back(external("licence", "Amateur Licence",
        "Whether you hold an amateur radio licence. With it, the amateur band of your country's ITU region "
        "reads OK on the channel page; your licence sets the power."));
    MenuRow area = external("area", "Area",
        "Where you fly, starting with the part of the world. Sets the clock and which channels the channel "
        "page allows.");
    if (caps.web_region) area.help += " Or set it from a phone, on the VRX's web page.";
    rows.push_back(area);
    rows.push_back(external("country", "Country", "The country you fly in: its rules for the radio's channels."));
    // Last, so hiding it moves no other row.
    if (region_timezone_listed(zone))
        rows.push_back(external("timezone", "Timezone",
            "Which of the country's time zones the clock shows. The channel rules are the country's either way."));
    return rows;
}

std::vector<MenuRow> video_rows(const VideoCaps& caps) {
    std::vector<MenuRow> rows;
    rows.push_back(external("Video Mode", "Video Mode", "The picture the air unit sends: its size and rate."));
    rows.push_back(external("Max Bitrate", "Max Bitrate",
        "Cap on the video bitrate. AUTO follows the link. A cap below it gives a steadier picture and less time "
        "on the air per frame. fpvOS air units only."));
    if (caps.strips)
        rows.push_back(external("Strips", "Strips",
            "Each picture sent as strips of rows, the top one out of the air unit's encoder sooner: lower latency. "
            "More strips: lower still, but less detail in each and more joins where they meet. OFF: whole pictures."));
    if (caps.max_exposure)
        rows.push_back(external("Max Exposure", "Max Exposure",
            "Longest exposure the camera's auto exposure may use. Shorter: less motion blur and a fresher picture, "
            "the gain making up the light, so more grain when dark. OFF: the camera's own (the P1 Air: 10 ms indoors)."));
    if (caps.anti_flicker)
        rows.push_back(external("Anti-Flicker", "Anti-Flicker",
            "Stops mains lighting from flickering or banding in the picture by holding the camera's exposure at "
            "whole mains half-cycles. Pick your mains frequency (50 Hz: Europe, most of Asia; 60 Hz: the Americas). "
            "Latency: none on the P1 Air and AIO, which only shorten the exposure; the Ascent Lite lengthens a short "
            "one to a half-cycle indoors: up to 4 ms more at 60 Hz, 5 ms at 50 Hz, and more motion blur. No effect "
            "in bright light, or with Max Exposure under 10 ms (50 Hz) or 8 ms (60 Hz)."));
    for (const char* name : {"Rotate", "Scene", "EV", "White Balance", "Saturation", "Contrast", "Sharpness",
                             "3D DNR", "Focus Mode"})
        if (caps.scene || std::string(name) != "Scene")
            rows.push_back(external(name, name, "Changes the air unit's camera."));
    return rows;
}

std::vector<MenuRow> radio_rows(const RadioCaps& caps) {
    std::vector<MenuRow> rows;
    if (caps.analog)
        rows.push_back(external("analog", "Analog Receiver",
            "Turns this VRX into an analog 5.8 GHz receiver (AnalogAscention). Back to HD in its menu returns here, "
            "and so does a restart unless its Start-up is REMEMBER. The radio's firmware is not changed: the analog "
            "one runs from RAM."));
    const MenuRow firmware = external("radio_firmware", "VRX Radio Firmware", caps.firmware_switch
        ? "This VRX's own radio firmware: STOCK, or OPEN8030 (open source) when it is installed. The air unit's is "
          "not changed. Enter applies it: the radio restarts, the picture is back in ~10 s."
        : "This VRX's own radio firmware. The air unit's is not changed.");
    if (!caps.linked) {
        // Binding is how an air unit becomes associated in the first place;
        // a firmware that does not link is the time to switch.
        rows.push_back(external("bind", "Bind",
            "Pairs this VRX with an air unit. Put the air unit in its pairing mode first: hold its bind button "
            "until the LED turns red."));
        rows.push_back(firmware);
        return rows;
    }
    if (caps.channel)
        rows.push_back(external("channel", "Channel",
            "Where the link sits, what is on every channel and what your country allows. With SYSTEM > Time Zone "
            "set: AUTO takes the quietest allowed channel when the link connects."));
    if (caps.channel)
        rows.push_back(external("channel_hop", "Channel Hop",
            "ON: the air unit hops by itself on the channels your country allows (SYSTEM > Time Zone). Picking a "
            "channel on RADIO > Channel turns it off."));
    if (caps.power) {
        rows.push_back(external("power_mode", "TX Power Mode",
            "FIXED holds the TX Power level. AUTO lets the link ask the air unit for what it needs, up to that level."));
        rows.push_back(external("power", "TX Power",
            "Radio output. More reaches further and runs hotter. In AUTO, the most it may use: the air unit asks "
            "for no more than this."));
    }
    if (caps.max_mcs)
        rows.push_back(external("max_mcs", "Max MCS", "The highest receive MCS allowed by Open8030."));
    if (caps.max_bw)
        rows.push_back(external("max_bw", "Max Bandwidth", caps.open8030
            ? "How wide the video link may go; below it the link picks its width from the signal. 40 on a strong "
              "link: more bitrate, a shorter radio frame, less range. Narrower reaches further. Enter applies it, "
              "no restart."
            : "How wide the video link may go. 40 widens it on a strong link: more bitrate, a shorter radio frame, "
              "less range. 20 reaches further. Enter applies it: the radio restarts, the picture is back in ~10 s."));
    rows.push_back(firmware);
    if (caps.link_profile)
        rows.push_back(external("link_profile", "Link Profile",
            "LOW LATENCY drops the rate at the first errored frames: steady latency, a softer picture indoors. "
            "QUALITY follows the signal and lets resends repair what is lost: the most picture, latency varies "
            "more. BALANCED, the default: as QUALITY, at most MCS 8 at 40 MHz. Applied at once, no restart."));
    rows.push_back(external("standby", "Auto Standby", "Force the air unit's low-power standby on or off for now."));
    return rows;
}

std::vector<MenuRow> dvr_rows(const DvrCaps& caps) {
    std::vector<MenuRow> rows;
    MenuRow source = external("dvr_source", "Source", caps.screen_source
        ? "What REC captures: the FPV stream, or the screen."
        : "Records the FPV stream as the air unit sends it: full quality, no HUD.");
    source.editable = caps.screen_source;
    rows.push_back(source);
    if (caps.record)
        rows.push_back(external("record", "Recording", "Start or stop recording; the REC button does the same."));
    if (caps.gallery)
        rows.push_back(external("gallery", "Gallery", "Browse and play recordings."));
    rows.push_back(external("folder", "Folder", "Where recordings are written."));
    rows.push_back(external("space", "Space Left", "Room remaining on the recordings partition."));
    rows.push_back(caps.whole_card
        ? external("format_card", "Format SD Card", "Erases the whole SD card and makes it one exFAT partition for recordings. Settings and pairing "
                                                        "are kept. Enter, then Enter again within 5 s.")
        : external("format_card", "Format DVR",
              "Erases the recordings partition and formats it again (exFAT). The system, settings and pairing on "
              "the card are not touched. Enter, then Enter again within 5 s. The VRX restarts when it is done."));
    return rows;
}

} // namespace kestrel_ui
