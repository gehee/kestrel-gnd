// The menu's rows this receiver has of its own (its screen, its DVR, its
// trick score, its build, the air unit as it reads it), each as a control on
// the model every receiver shares (ui/): its value, its choices, its help,
// and what a change to it does. What each tab offers (the caps) and the
// HUD's preferences to and from what it draws are here too.
#include "hud/osd_detail.hpp"
#include "ui/receiver_rows.hpp"
#include "ui/channel_controls.hpp"

#include <algorithm>
#include <cstdarg>
#include <cstring>

// The RADIO tab's rows (ui/menu_rows.hpp), each with the item id every
// consumer switches on (.second), so the list's order is free to change.
// Radio Frame (12) and Steady Latency (15) are not listed: their settings
// (ar8030_frame_mode, ar8030_steady) still apply from the yaml, and their
// handlers stay. MCS, Bandwidth and LNA Mode were removed rather than left
// visible: the video MCS is the air unit's choice, BB_SET_BANDWIDTH is not
// how this firmware sets bandwidth, and LNA only trims our own front end.
// Auto Standby is the air unit's setting (sky command 0x23), offered while
// the link is up - not whether it is in standby now, which the canopy's
// STANDBY label shows.
kestrel_ui::RadioCaps OSD::radio_caps() const {
    kestrel_ui::RadioCaps caps;
    caps.analog = analog_installed();
    caps.linked = osd_vars.radio_link.state == 2;
    caps.channel = rf_caps & 16;     // RF_CHAN, RF_HOP
    caps.power = rf_caps & 1;        // RF_TX_POWER
    caps.max_mcs = caps.link_profile = caps.open8030 = link_->radio_fw == 1;
    caps.max_bw = true;
    caps.firmware_switch = true;
    return caps;
}

// DISPLAY > Screen Mode's choices: the modes the connector in use advertises,
// progressive only (interlaced ones do not composite here), each size and
// rate once, largest and fastest first. Read without probing the connector -
// a probe re-reads the EDID - and made at the first frame after a menu open
// (frame_take, under osd_mutex): made here, lazily, it was filled on the HUD's
// thread while drawing, unlocked, as the keys' thread cleared it.
const std::vector<OSD::ScreenModeOpt>& OSD::screen_modes() { return screen_modes_; }

void OSD::refill_screen_modes() {
    if (!dev || !dev->has_output()) return;      // no connector yet: asked again next frame
    screen_modes_stale_ = false;
    screen_modes_.clear();
    for (const display::Mode& m : dev->modes()) {
        const ScreenModeOpt o{m.w, m.h, m.hz};
        if (std::none_of(screen_modes_.begin(), screen_modes_.end(), [&](const ScreenModeOpt& x) {
                return x.w == o.w && x.h == o.h && x.hz == o.hz; }))
            screen_modes_.push_back(o);
    }
    std::sort(screen_modes_.begin(), screen_modes_.end(), [](const ScreenModeOpt& a, const ScreenModeOpt& b) {
        return a.w * a.h != b.w * b.h ? a.w * a.h > b.w * b.h : a.hz > b.hz; });
}

// screen_mode as a menu index: 0 when unset (Auto). A mode the screen does not
// advertise - set by hand, or from another display - reads as the mode the
// display was actually given, which is what kestrel fell back to.
int OSD::screen_mode_saved() {
    const std::vector<ScreenModeOpt>& modes = screen_modes();
    unsigned w, h, hz;
    const std::string s = screen_confirm_
        ? (screen_confirm_mode_ == "auto" ? std::string() : screen_confirm_mode_)
        : settings_.get(display::setting::screen_mode(screen_id_));
    if (sscanf(s.c_str(), "%ux%u@%u", &w, &h, &hz) != 3) return 0;
    for (size_t i = 0; i < modes.size(); i++)
        if (modes[i].w == (int)w && modes[i].h == (int)h && modes[i].hz == (int)hz) return (int)i + 1;
    if (dev && dev->has_output())
        for (size_t i = 0; i < modes.size(); i++)
            if (modes[i].w == dev->mode().w && modes[i].h == dev->mode().h &&
                modes[i].hz == (int)dev->mode().hz)
                return (int)i + 1;
    return 0;
}

void OSD::begin_screen_mode_confirm(const std::string& mode) {
    pthread_mutex_lock(&osd_mutex);
    screen_confirm_ = true;
    screen_confirm_mode_ = mode;
    // Long enough to find the button once the picture is back; short enough
    // that a black screen is not a long wait.
    screen_confirm_deadline_ms_ = (uint64_t)(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count()) + 15000;
    menu_open_at_start = true;
    render_requested = true;
    hud_wake_.poke();
    pthread_mutex_unlock(&osd_mutex);
}

int OSD::sync_confirm_left_s() {
    const uint64_t now = (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    return now >= sync_confirm_deadline_ms_ ? 0 : (int)((sync_confirm_deadline_ms_ - now + 999) / 1000);
}

int OSD::screen_confirm_left_s() {
    const uint64_t now = (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    return now >= screen_confirm_deadline_ms_ ? 0 : (int)((screen_confirm_deadline_ms_ - now + 999) / 1000);
}

std::string OSD::screen_mode_label(int idx) {
    const std::vector<ScreenModeOpt>& modes = screen_modes();
    if (idx <= 0 || idx > (int)modes.size()) return "Auto";
    char b[32];
    snprintf(b, sizeof(b), "%dx%d @ %d Hz", modes[idx - 1].w, modes[idx - 1].h, modes[idx - 1].hz);
    return b;
}

// The HUD tab (ui/menu_rows.hpp): what this VRX Pro's offers, its defaults,
// and the HUD's preferences to and from what it draws.
kestrel_ui::HudCaps OSD::hud_caps() const {
    kestrel_ui::HudCaps caps;
    caps.styles = kestrel_ui::canopy_arena_styles();
    caps.link_edge_warning = true;
    // Battery Type and Cells, Voltage Offset: the goggle's own supply warning,
    // its reading handed in as every receiver's is (ui_update). FPS Counter:
    // not here yet.
    caps.receiver_battery = true;
    return caps;
}

kestrel_ui::UiPreferences OSD::hud_defaults() {
    kestrel_ui::UiPreferences p;
    p.hud = kHudCanopy; p.bf_osd = true; p.per_cell = true;
    p.clock = 2;      // IDLE ONLY 24H
    p.dynamic = 2;    // MEDIUM
    p.debug = false; p.link_edge_warning = true;
    return p;
}

kestrel_ui::UiPreferences OSD::hud_live() const {
    kestrel_ui::UiPreferences p = hud_defaults();
    p.theme = hud_theme_idx;
    p.ui_scale = std::clamp((int)std::lround(osd_vars.ui_scale * 10), 5, 20);
    p.hud = hud_style; p.hud_warnings = hud_warnings_; p.bf_osd = bf_osd; p.per_cell = volt_mode == 0;
    p.clock = clock_show <= 0 ? 0 : 1 + (clock_show == 2 ? 2 : 0) + (clock_mode == 2 ? 1 : 0);
    p.dynamic = hud_reactivity; p.debug = hud_debug; p.link_edge_warning = link_edge_on_;
    p.battery = supply_battery_; p.battery_cells = supply_cells_; p.voltage_offset_mv = supply_offset_mv_;
    return p;
}

void OSD::hud_take(const kestrel_ui::UiPreferences& p) {
    hud_style = (p.hud >= 0 && p.hud < kHudStyleCount) ? p.hud : kHudCanopy;
    hud_warnings_ = p.hud_warnings && hud_style == kHudCanopy;
    bf_osd = p.bf_osd;
    volt_mode = p.per_cell ? 0 : 1;
    if (p.clock <= 0) clock_show = 0;
    else { clock_show = p.clock <= 2 ? 1 : 2; clock_mode = (p.clock % 2) ? 1 : 2; }
    hud_reactivity = p.dynamic;
    hud_debug = p.debug;
    link_edge_on_ = p.link_edge_warning;
    supply_battery_ = p.battery;
    supply_cells_ = p.battery_cells;
    supply_offset_mv_ = p.voltage_offset_mv;
}

// The HUD's rows into the settings file, with the rest of the UI's as it holds them.
void OSD::hud_save() {
    kestrel_ui::UiPreferences all = kestrel_ui::load_preferences(settings_, hud_defaults());
    const kestrel_ui::UiPreferences& h = menu_hud_;
    all.hud = h.hud; all.hud_warnings = h.hud_warnings; all.bf_osd = h.bf_osd; all.per_cell = h.per_cell;
    all.clock = h.clock; all.dynamic = h.dynamic; all.debug = h.debug; all.link_edge_warning = h.link_edge_warning;
    all.battery = h.battery; all.battery_cells = h.battery_cells; all.voltage_offset_mv = h.voltage_offset_mv;
    kestrel_ui::store_preferences(settings_, all, hud_defaults());
}

// The VIDEO tab's rows (ui/menu_rows.hpp): each where both ends can have it,
// Scene not where the air unit does not apply it (the P1 Air).
kestrel_ui::VideoCaps OSD::video_caps() const {
    const uint16_t feat = air_feat_.load();
    kestrel_ui::VideoCaps caps;
    caps.strips = feat & kAirStripsFeat;
    caps.max_exposure = feat & kAirMaxExpFeat;
    caps.anti_flicker = feat & kAirAntiFlickerFeat;
    caps.scene = cam_row_ok(2);
    return caps;
}

kestrel_ui::DisplayCaps OSD::disp_caps() const {
    kestrel_ui::DisplayCaps caps;
    caps.no_signal = true;
    caps.refresh_sync = platform::caps().phase_lock;
    caps.sync_margin = refresh_sync().mode != 0;   // with it OFF the margin does nothing
    return caps;
}

kestrel_ui::DvrCaps OSD::dvr_caps() const {
    kestrel_ui::DvrCaps caps;
    // A reading where the screen cannot be recorded: FPV is all there is.
    caps.screen_source = platform::caps().screen_enc;
    // REC starts and stops; the gallery has its own side of the menu.
    return caps;
}

// The room left where recordings are written: statvfs, held for a couple of
// seconds (the menu asks four times a second; free space moves slower).
static int64_t dvr_free_bytes(const char* dir) {
    static int64_t bytes = -1;
    static uint64_t last_us = 0;
    const uint64_t now = get_time_us();
    if (last_us == 0 || now - last_us > 2000000) {
        last_us = now;
        struct statvfs st;
        bytes = statvfs(dir, &st) == 0 ? int64_t(st.f_bavail) * int64_t(st.f_frsize) : -1;   // -1: not mounted
    }
    return bytes;
}

// The sections each blade holds, as menu_tab numbers, in the order its tabs
// are listed. VIDEO is the air unit's camera and needs a link to reach.
std::vector<int> OSD::ui_side_tabs(int side) const {
    if (side == 0) return { 2, 3, kTabDvr, kTabSystem };
    std::vector<int> v;
    if (osd_vars.radio_link.state == 2) v.push_back(0);
    v.push_back(1);
    v.push_back(+kTabAirSerial);   // by value: a static const int has no definition to bind to
    v.push_back(+kTabAirInfo);
    return v;
}

// Where a folded blade is, in pixels from the top left: its side of the
// picture, from the canopy's top rail (canopy_top_y_, frustum units) down.
void OSD::ui_blade_rect(int side, int W, int H, float fh, float& x, float& y, float& w, float& h) {
    int px, py, pw, ph;
    dev->picture_rect(W, H, px, py, pw, ph);
    const float top = py + (fh - canopy_top_y_) / (2.0f * fh) * ph;
    w = 0.31f * pw;
    x = side == 0 ? (float)px : px + pw - w;
    y = top;
    h = py + ph - top;
}

namespace {
using Choices = std::vector<kestrel_ui::ReceiverChoice>;
std::string text(const char* f, ...) __attribute__((format(printf, 1, 2)));
std::string text(const char* f, ...) {
    char b[256];
    va_list ap;
    va_start(ap, f);
    vsnprintf(b, sizeof(b), f, ap);
    va_end(ap);
    return b;
}
}  // namespace

// DISPLAY > Refresh Sync's help for value `mode`: with the screen's refresh
// and the camera's rate known (the display lock's, measured), what it does to
// this screen in this video mode and, the one running, whether it holds now.
std::string OSD::refresh_sync_help(int mode) {
    const display::RefreshSync rs = refresh_sync();
    const float hz = rs.mode_hz, fps = rs.camera_fps;
    if (hz > 0 && fps > 0) {
        std::string now;
        if (mode == rs.mode && mode) {
            if (rs.holding) now = " Holding now.";
            else if (rs.why) now = text(" Now: %s.", rs.why);
        }
        switch (mode) {
        case 1: {
            const float k = std::round(hz / fps);
            if (k >= 1 && std::fabs(hz - k * fps) <= 0.01f * hz)
                return text("Holds this screen's %.2f Hz just after each picture, %.0f refresh%s a\n"
                            "camera frame (%.2f fps). Off if the screen blanks.%s", hz, k, k > 1 ? "es" : "", fps, now.c_str());
            return text("Cannot hold here: %.2f Hz is not a whole multiple of the camera's\n"
                        "%.2f fps. Screen Mode Auto picks one that is, or use FOLLOW.", hz, fps);
        }
        case 2: {
            if (fps > hz / 0.995f)
                return text("Cannot hold this screen: the camera (%.2f fps) is more than 0.5%% faster\n"
                            "than its %.2f Hz. Pick a faster screen mode.", fps, hz);
            const float k = std::max(1.0f, std::floor(hz / fps + 1e-6f));
            const std::string per = k > 1 ? text("%.0f refreshes a camera frame", k) : "a refresh a camera frame";
            return text("Moves this screen from %.2f Hz to %.2f Hz in this video mode, %s.\n"
                        "Only for screens that take any frame length.%s", hz, k * fps, per.c_str(), now.c_str());
        }
        default:
            return text("The screen refreshes on its own timing: %.2f Hz, the camera %.2f fps.\n"
                        "NUDGE or FOLLOW hold it in step with the pictures.", hz, fps);
        }
    }
    switch (mode) {
    case 1:  return "Nudges the refresh a line at a time to just after each picture: for screens that\n"
                    "blank when the timing changes. Needs a refresh in step with the camera.";
    case 2:  return "The screen follows the camera, each frame as long as the camera's: for screens that\n"
                    "show their refresh change (118, 100 Hz...) without blanking. Lowest latency.";
    default: return "The screen refreshes on its own timing. NUDGE or FOLLOW hold it in step with\n"
                    "the pictures - FOLLOW only for a screen that takes any frame length.";
    }
}

void OSD::ui_own_controls(kestrel_ui::BackendState& b) {
    using kestrel_ui::ReceiverControl;
    auto reading = [&](const char* id, std::string value, std::string help = "") -> ReceiverControl& {
        ReceiverControl& c = b.controls[id];
        c = {};
        c.known = c.enabled = true;
        c.text = std::move(value);
        c.help = std::move(help);
        return c;
    };
    auto setting = [&](const char* id, int value, Choices choices, bool live) -> ReceiverControl& {
        ReceiverControl& c = b.controls[id];
        c = {};
        c.known = c.enabled = true;
        c.value = value;
        c.live = live;
        c.choices = std::move(choices);
        for (const auto& x : c.choices) if (x.value == value) c.text = x.label;
        return c;
    };
    auto action = [&](const char* id, std::string hint, std::string status) -> ReceiverControl& {
        ReceiverControl& c = b.controls[id];
        c = {};
        c.known = c.enabled = c.action = true;
        c.hint = std::move(hint);
        c.reason = std::move(status);
        return c;
    };
    const bool linked = osd_vars.radio_link.state == 2;

    // RADIO: Analog Receiver, Channel (where the link is; OK opens the channel
    // page), Channel Hop, the VRX's own radio firmware.
    action("analog", "ENTER: START", analog_result_);
    {
        // The page's state as every receiver's (ui/channel_controls.hpp): the
        // scan with each channel's 30 s peak, judged by the region's rules.
        const gnd::ScanSample& cs = osd_vars.chan_scan;
        const uint64_t now_ms = kestrel_ui::monotonic_us() / 1000;
        const bool fresh = cs.last_update_ms && now_ms >= cs.last_update_ms && now_ms - cs.last_update_ms < 6000;
        kestrel_ui::fill_channels(b.channels, cs, scan_peak_dbm, fresh,
                                  kestrel_ui::channel_link_mhz(cs, osd_vars.radio_link.tx_freq),
                                  link_view().chan_hop, chan_bw_mhz());
        action("channel", "ENTER: OPEN", "").text = kestrel_ui::channel_row_text(b.channels.current_mhz, b.channels.mode);
        kestrel_ui::channel_hop_control(b, linked, "Connect an air unit.");
    }
    {
        Choices fw;
        for (int i = 0; i < kArFwCount; i++) fw.push_back({i, kArFwLabels[i]});
        setting("radio_firmware", link_->radio_fw, fw, false);
    }

    // HUD: Trick Score and Trick Library, as every receiver makes them.
    kestrel_ui::trick_controls(b, trick_mode_, motion::Tricks::get().best());

    // DISPLAY: the screen's.
    setting("bg_video", bg_video_enabled ? 1 : 0, {{0, "OFF"}, {1, "ON"}}, false);
    {
        Choices sizes;
        for (int v = 60; v <= 100; v += 5) sizes.push_back({v, v >= 100 ? std::string("FULL") : text("%d%%", v)});
        setting("picture_size", std::min(100, std::max(60, dev ? dev->picture_scale() / 5 * 5 : 100)), sizes, true);
        Choices levels;
        for (int v = 0; v <= 100; v += 5) levels.push_back({v, std::to_string(v)});
        setting("brightness", brightness_ / 5 * 5, levels, true);
    }
    setting("no_signal", no_signal_.load(),
            {{base::kNoSignalIdle, "IDLE SCREEN"}, {base::kNoSignalLast, "LAST PICTURE"}}, true)
        .choice_help = {"While no picture comes: back to the idle screen after 1.5 s, and into the picture again "
                        "with the first one.",
                        "While no picture comes: the last picture stays on the screen."};
    {
        const std::vector<ScreenModeOpt>& modes = screen_modes();
        const std::string showing = dev && dev->has_output()
            ? text("%dx%d @ %d Hz", dev->mode().w, dev->mode().h, (int)dev->mode().hz) : std::string("--");
        const std::string help = "Showing " + showing + ". Auto: the fastest 1080p above 60 Hz, else 720p above\n"
                                 "60 Hz, else 1080p60, else 720p60; then in step with the camera. OK tries it: "
                                 "the app restarts, then asks whether to keep it.";
        if (modes.empty()) reading("screen_mode", "--", help);
        else {
            Choices c{{0, "Auto"}};
            for (size_t i = 0; i < modes.size(); i++) c.push_back({(int)i + 1, screen_mode_label((int)i + 1)});
            ReceiverControl& sm = setting("screen_mode", screen_mode_saved(), c, false);
            sm.help = help;
            if (screen_confirm_) {
                sm.help.clear();
                sm.warning = text("Keep this mode? Enter keeps it, Back goes back - by itself in %d s.",
                                  screen_confirm_left_s());
            }
        }
    }
    {
        const display::RefreshSync rs = refresh_sync();
        ReceiverControl& sync = setting("refresh_sync", rs.mode,
            {{0, refresh_sync_label(0)}, {1, refresh_sync_label(1)}, {2, refresh_sync_label(2)}}, true);
        for (int m = 0; m < 3; m++) sync.choice_help.push_back(refresh_sync_help(m));
        if (sync_confirm_)
            sync.warning = text("Keep it? Enter keeps it - back to %s in %d s.",
                                refresh_sync_label(sync_confirm_prev_), sync_confirm_left_s());
        Choices margins;
        for (int ms = 0; ms <= 4; ms++) margins.push_back({ms, text("%d MS", ms)});
        setting("sync_margin", rs.margin_us / 1000, margins, true).help =
            "Refresh Sync's refresh this much later. Fewer pictures miss their refresh (a hitch each), "
            "for that much latency: 2 MS, about a third fewer.";
    }
    {
        Choices modes;
        for (int m = 0; m < kFrameModeCount; m++) modes.push_back({m, frame_mode_label(m)});
        ReceiverControl& fm = setting("frame_mode", g_frame_mode.load(), modes, true);
        // Lowest latency first; what each one costs.
        fm.choice_help.resize(kFrameModeCount);
        for (int m = 0; m < kFrameModeCount; m++)
            fm.choice_help[m] = m == kFrameSplit
                ? "Lowest latency: the top of the picture goes up before the bottom.\n"
                  "May tear in the middle on fast motion. No gain on a screen that buffers frames."
                : m == kFrameWholeDecode
                ? "Highest latency, the most conservative: the decoder only gets\nwhole pictures."
                : "Low latency, whole pictures: slices are decoded as they land, and\n"
                  "only whole pictures go up. No tearing. The default.";
    }

    // DVR: what is recorded, where, the room left, and Format, as every
    // receiver makes them.
    kestrel_ui::dvr_source_control(b, dvr_caps().screen_source, dvr_screen);
    kestrel_ui::dvr_storage_controls(b, dvr_dir_, dvr_free_bytes(dvr_dir_.c_str()));
    {
        const bool dvr_tab = ui_.menu_open && ui_.side == 0 && ui_.tab == kTabDvr;
        format_card_.update(dvr_tab, dvr_tab && ui_selected_id() == "format_card", kestrel_ui::monotonic_us());
        format_card_.control(b, kestrel_ui::monotonic_us());
    }

    // SYSTEM: the build, and the WiFi AP (its name, password and channel the help).
    reading("build", KESTREL_GND_BUILD_TIME);
    reading("version", std::string("v") + KESTREL_GND_VERSION);
    reading("decoder", decoder_name);
    if (platform::caps().wifi_ap) {
        ReceiverControl& w = setting("wifi", wifi_ap_on() ? 1 : 0, {{0, "OFF"}, {1, "ON"}}, false);
        w.help = wifi_ap_describe();
        w.warning = "Warning: Before enabling, plug an external antenna to the wifi uFL connector.";
    } else reading("wifi", "N/A");

    // SERIAL: counted here from the telemetry stream the air unit relays,
    // rated while its tab is open (serial_rate_, serial_bps_).
    {
        const MspOsd::MspCounts g = msp_osd.msp_counts();
        b.serial.stamp_us = g.active ? kestrel_ui::monotonic_us() : 0;   // fresh: MSP coming in now
        b.serial.frames = g.frames;
        b.serial.frame_rate = serial_rate_;
        b.serial.byte_rate = serial_bps_;
    }
}

// A change to one of this receiver's own rows (false: not one of them).
bool OSD::ui_own_apply(const std::string& id, int value) {
    if (id == "analog") { analog_enter(); return true; }
    if (id == "channel" || id == "channel_hop") {
        // OK on the channel page (Controller::key: AUTO or a channel, not
        // what is in force already), or RADIO > Channel Hop. AUTO or AUTO HOP
        // is saved and its pick made now; from a picked channel the ground
        // searches again. A channel picked: both ends move (Ar8030Link::set_rf_channel),
        // FIXED and saved - after a start or a lost link the ground searches,
        // then moves the link back there (Ar8030Link::chan_fixed_mhz).
        if (id == "channel_hop" || value <= 0) {
            const bool hop = id == "channel_hop" && value != 0;
            printf("channel page: %s\n", hop ? "AUTO HOP" : "AUTO");
            asked_.hop = parts_.radio.set_channel_auto(hop);
            if (!osd_vars.chan_scan.auto_mode) parts_.radio.search_channels();
        } else {
            printf("channel page: moving the link to %d MHz\n", value);
            const Ticket t = parts_.radio.set_channel(value);   // Channel Hop off with it
            if (t.seq) asked_.hop = t;
        }
        return true;
    }
    if (id == "radio_firmware") { asked_.fw = parts_.radio.set_firmware(value); return true; }
    if (id == "trick_mode") {
        if (value < 0 || value > 2) throw std::runtime_error("Trick Score: no such mode");
        trick_mode_ = value;
        settings_.set(hud::setting::trick_mode, trick_mode_);
        motion::Tricks::get().set_mode(static_cast<motion::Tricks::Mode>(trick_mode_));
        return true;
    }
    if (id == "bg_video") {
        // Switching it starts or stops a player: after the lock is let go.
        bg_video_enabled = value != 0;
        settings_.set(hud::setting::bg_video_enabled, bg_video_enabled);
        // Only in idle (BACKGROUND): once FPV has come the frozen last frame stays.
        ui_player_start_ = bg_video_enabled && (video_state_ == VideoState::BACKGROUND);
        ui_player_stop_ = !bg_video_enabled;
        return true;
    }
    if (id == "picture_size") {
        // Video and HUD shrink together, black all round: for optics that clip the frame.
        if (dev) dev->set_picture_scale(value);
        settings_.set(hud::setting::picture_scale, value);
        return true;
    }
    if (id == "brightness") {
        // The HDMI connector's picture control: lifts the video and the OSD together.
        brightness_ = value;
        if (dev) dev->set_display_property("brightness", brightness_);
        settings_.set(hud::setting::brightness, brightness_);
        return true;
    }
    if (id == "no_signal") {
        no_signal_ = value;
        settings_.set(base::setting::no_signal, value);
        return true;
    }
    if (id == "screen_mode") {
        // Only a trial: main.cpp applies it at the restart and asks
        // (begin_screen_mode_confirm); the screen's screen_mode is written
        // once it is kept.
        if (value == screen_mode_saved()) return true;
        std::string v = "auto";
        if (value > 0 && value <= (int)screen_modes().size()) {
            const ScreenModeOpt& o = screen_modes()[value - 1];
            v = text("%dx%d@%d", o.w, o.h, o.hz);
        }
        settings_.set(display::setting::screen_mode_try, (screen_id_.empty() ? std::string("-") : screen_id_) + " " + v);
        printf("menu: screen mode %s on trial - restarting to apply it\n", v.c_str());
        kestrel_request_restart();
        return true;
    }
    if (id == "refresh_sync") {
        // The screen's own, like its mode. NUDGE and FOLLOW go on trial
        // (sync_confirm_): live at once, kept on Enter, the kept value back
        // after 10 s without it. OFF, or the kept value itself, is kept at once.
        const int was = refresh_sync().mode;
        if (!sync_confirm_) sync_confirm_prev_ = was;
        if (dev) {
            dev->set_sync_mode(value);
            dev->refollow();
        }
        if (value == 0 || value == sync_confirm_prev_) {
            settings_.set(display::setting::display_lock(screen_id_), value);
            sync_confirm_ = false;
            printf("menu: refresh sync %s\n", refresh_sync_label(value));
        } else {
            sync_confirm_ = true;
            sync_confirm_deadline_ms_ = (uint64_t)(std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count()) + 10000;
            printf("menu: refresh sync %s on trial - Enter keeps it\n", refresh_sync_label(value));
        }
        return true;
    }
    if (id == "sync_margin") {
        if (dev) dev->set_sync_margin_us(value * 1000);
        settings_.set(display::setting::display_lock_margin_ms, value);
        printf("menu: refresh sync margin %d ms\n", value);
        return true;
    }
    if (id == "frame_mode") {
        g_frame_mode = value;
        settings_.set(base::setting::frame_mode, value);
        printf("menu: frame mode %s\n", frame_mode_label(value));
        return true;
    }
    if (id == "dvr_source") {
        // A mode flag: the REC button starts and stops.
        dvr_screen = value > 0;
        settings_.set(dvr::setting::dvr_screen, dvr_screen);
        DvrRecorder::instance().set_screen_mode(dvr_screen);
        return true;
    }
    if (id == "format_card") {
        // Not while recording: that file would be cut off. Not in the air:
        // the format stops kestrel-gnd, and the picture with it (the flight
        // controller's last word; one gone quiet while armed still counts).
        const std::string said = format_card_.enter(kestrel_ui::monotonic_us(),
            DvrRecorder::instance().is_recording() ? "STOP RECORDING FIRST" : arm_seen_ == 1 ? "DISARM FIRST" : "");
        printf("menu: DVR > Format: %s\n", said.c_str());
        return true;
    }
    if (id == "wifi") { wifi_ap_set(value != 0); return true; }   // for this session only
    return false;
}
