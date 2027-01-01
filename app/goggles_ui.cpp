// kestrel-gnd's UI as a library (app/goggles.h): what app/ascent_main.cpp does
// around the AR9311 receivers' UI each frame, with the radio, the pictures,
// the recorder and the buttons another program's. The radio is the real
// radio::Model behind a radio::Link that asks that program (GogglesLink), so
// the rows, their choices and their rules are the receivers' own.
#include "app/goggles.h"
#include "app/goggles_ar.hpp"

#include "app/ascent_controls.hpp"
#include "app/ascent_stats.hpp"
#include "base/frame_mode.hpp"
#include "base/no_signal.hpp"
#include "base/settings.hpp"
#include "display/plane_screen.hpp"
#include "display/screen_profile.hpp"
#include "kestrel_gnd_config.h"
#include "motion/imu_reader.hpp"
#include "motion/trick_moves.hpp"
#include "hud/ar_cover.hpp"
#include "hud/settings.hpp"
#include "msp/msp_osd.hpp"
#include "radio/ar8030_sky.hpp"
#include "radio/model.hpp"
#include "radio/start_code.hpp"
#include "region/zones.hpp"
#include "screen/best_facts.hpp"
#include "screen/best_flow.hpp"
#include "screen/best_store.hpp"
#include "system/air/power.hpp"
#include "ui/battery_alarm.hpp"
#include "ui/bind_guard.hpp"
#include "ui/card_menu.hpp"
#include "ui/controller.hpp"
#include "ui/frame_rate.hpp"
#include "ui/preferences.hpp"
#include "ui/receiver_rows.hpp"
#include "ui/remote_config.hpp"
#include "ui/resources.hpp"
#include "ui/settings.hpp"
#include "system/thumbnail.hpp"
#include "ui/stick_keys.hpp"
#include "ui/trick_score.hpp"
#include "ui_lvgl/display.hpp"
#include "ui_lvgl/view.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

static_assert(sizeof(kg_rect) == sizeof(base::Damage), "the same rectangle on both sides");

namespace {
using kestrel_ui::monotonic_us;

// DVR > Source, the one setting only the goggles have.
constexpr Setting<bool> goggles_rec_screen{"goggles_rec_screen", false};
// Best Settings are kept by the screen: these goggles have the one.
const std::string kScreen = "goggles3";

// kestrel-air's bits this file reads by itself (radio::Ar8030Link::kAirFeat*).
constexpr uint32_t kFeatPowerLevels = 0x80, kFeatPower400 = 0x800;

// A setting just asked for: shown as asked until the program says it has it,
// or for 4 s - it keeps them in another process, which takes a moment.
struct Asked {
    static constexpr uint64_t kHoldUs = 4000000;
    int value = 0;
    uint64_t until = 0;
    void ask(int v) { value = v; until = monotonic_us() + kHoldUs; }
    int shown(int held) {
        if (until && (held == value || monotonic_us() >= until)) until = 0;
        return until ? value : held;
    }
};

// The program's radio as radio::Model has one: its settings from the program,
// each change asked of it.
class GogglesLink final : public radio::Link {
public:
    explicit GogglesLink(const kg_goggles_config& c) : c_(c) {}
    void run() override {}   // the program's own

    void apply(const radio::Command& command) override {
        using namespace radio;
        if (auto* a = std::get_if<cmd::CameraSetting>(&command)) camera(*a);
        else if (auto* a = std::get_if<cmd::VideoMode>(&command)) {
            if (a->index < 0 || a->index >= sky::kFpvModeCount) return;
            const sky::VideoMode& m = sky::kFpvModes[a->index];
            c_.video_mode(c_.ctx, m.w, m.h, m.fps);
        }
        else if (auto* a = std::get_if<cmd::RfControl>(&command)) {
            if (a->field == RF_TX_POWER) { power.ask(a->value); c_.air(c_.ctx, 0x22, ar_pwr_wire(a->value)); }
            else if (a->field == RF_CHAN && a->fixed_mhz > 0) { channel.ask(a->fixed_mhz); ask(KG_ASK_CHANNEL, a->fixed_mhz); }
            else if (a->field == RF_HOP) ask(KG_ASK_SEARCH, 0);
        }
        else if (auto* a = std::get_if<cmd::ChannelHop>(&command)) { channel.ask(a->hop ? -1 : 0); ask(KG_ASK_CHANNEL, a->hop ? -1 : 0); }
        else if (auto* a = std::get_if<cmd::MaxBitrate>(&command)) { kbps.ask(a->kbps); c_.air(c_.ctx, 0x40, a->kbps); }
        else if (auto* a = std::get_if<cmd::MaxExposure>(&command)) { exposure.ask(a->us); c_.air(c_.ctx, 0x43, a->us); }
        else if (auto* a = std::get_if<cmd::AntiFlicker>(&command)) { flicker.ask(a->hz); c_.air(c_.ctx, 0x45, a->hz); }
        else if (auto* a = std::get_if<cmd::Strips>(&command)) { strips.ask(a->n); c_.air(c_.ctx, 0x44, a->n); }
        else if (auto* a = std::get_if<cmd::MaxBandwidth>(&command)) { bandwidth.ask(a->mhz); ask(KG_ASK_BANDWIDTH, a->mhz); }
        else if (auto* a = std::get_if<cmd::MaxMcs>(&command)) { mcs.ask(a->mcs); ask(KG_ASK_MAX_MCS, a->mcs); }
        else if (auto* a = std::get_if<cmd::LinkProfile>(&command)) { profile.ask(a->profile); ask(KG_ASK_LINK_PROFILE, a->profile); }
        else if (std::get_if<cmd::Bind>(&command)) ask(link.bind == gnd::BIND_RUNNING ? KG_ASK_BIND_CANCEL : KG_ASK_BIND, 0);
        // The rest has no place here: the firmware is one, its frame and
        // steady latency are the program's, the scan is always the same.
    }

    radio::State held() const override {
        radio::State s;
        s.radio_fw = 1;
        s.link_profile = profile.shown(now.link_profile);
        s.tx_power_mw = air_power_mw;
        s.tx_power_want_mw = power.shown(now.power_mw);
        s.max_mcs = mcs.shown(now.max_mcs);
        s.max_kbps = kbps.shown(now.max_kbps);
        s.max_exp_us = exposure.shown(now.max_exposure_us);
        s.antiflicker_hz = flicker.shown(now.antiflicker_hz);
        s.strips = strips.shown(now.strips);
        s.max_bw_mhz = bandwidth.shown(now.bandwidth_mhz);
        const int at = channel.shown(!link.channel_auto ? link.channel_mhz : link.channel_hop ? -1 : 0);
        s.chan_auto = at <= 0;
        s.chan_hop = at == -1;
        s.bind_state = link.bind;
        s.bind_secs_left = link.bind_seconds;
        s.bind_peer = s.peer = link.peer;
        return s;
    }

    void ask(int what, int value) const { c_.ask(c_.ctx, what, value); }

    kg_goggles_held now{};
    kg_goggles_link link{};
    int air_power_mw = 0;
    mutable Asked power, mcs, kbps, exposure, flicker, strips, bandwidth, profile, channel;

private:
    void camera(const radio::cmd::CameraSetting& s) const {
        // The sky command of each (radio/ar8030_sky.hpp).
        static const struct { int field; uint8_t command; } k[] = {
            {radio::CAM_SCENE, 0x01}, {radio::CAM_EV, 0x02}, {radio::CAM_SAT, 0x03}, {radio::CAM_SHARPNESS, 0x04},
            {radio::CAM_AWB, 0x05}, {radio::CAM_ANGLE, 0x06}, {radio::CAM_FOCUS, 0x0e}, {radio::CAM_3DNR, 0x1b},
            {radio::CAM_STANDBY, 0x23}, {radio::CAM_CONTRAST, 0x27},
        };
        for (const auto& e : k) if (e.field == s.field) { c_.air(c_.ctx, e.command, s.value); return; }
    }
    const kg_goggles_config& c_;
};

// The program's screen, as the stats page asks one (app/ascent_stats.hpp).
class ShownPictures final : public display::PlaneScreen {
public:
    void run() override {}
    void queue_frame(std::shared_ptr<DecodedUnit>) override {}
    void request_flush() override {}
    uint64_t presented() const override { return 0; }
    bool failed() const override { return false; }
    void overlay(const uint32_t*, unsigned, unsigned) override {}
    void take_shown(std::vector<ShownPicture>& out) override {
        out.insert(out.end(), list.begin(), list.end());
        list.clear();
    }
    ScreenLock screen_lock() const override {
        ScreenLock l;
        l.refresh_us = screen_hz > 0 ? 1e6f / screen_hz : 0;
        return l;
    }
    display::RefreshSync sync_status() const override {
        display::RefreshSync s;
        s.mode = lead ? 3 : 0; s.mode_hz = mode_hz; s.camera_fps = camera_fps; s.holding = lead && holds;
        return s;
    }
    std::vector<ShownPicture> list;
    float screen_hz = 0, camera_fps = 0;
    int mode_hz = 0;
    bool lead = false, holds = false;
};

struct Message { uint16_t function; std::vector<uint8_t> payload; };

std::shared_ptr<const std::vector<kestrel_ui::TrickLibraryMove>> fly_library() {
    auto lib = std::make_shared<std::vector<kestrel_ui::TrickLibraryMove>>();
    for (const auto& m : motion::trick_moves()) {
        kestrel_ui::TrickLibraryMove e;
        char name[48];
        motion::trick_move_name(m, name, sizeof name);
        e.name = name; e.how = m.how; e.reads = m.reads; e.multi = m.multi; e.level = motion::trick_move_level(m);
        for (int k = 0; k < 3; k++) e.points[k] = motion::trick_move_points(m, k + 1);
        for (const auto& q : motion::fly_move(m, 60)) {
            e.poses.insert(e.poses.end(), q.R, q.R + 9);
            e.poses.insert(e.poses.end(), q.p, q.p + 3);
            e.poses.insert(e.poses.end(), {q.pitch, q.yaw, q.roll, q.thrust});
        }
        lib->push_back(std::move(e));
    }
    return lib;
}

struct Lvgl {
    Lvgl() { lv_init(); lv_tick_set_cb([] { return uint32_t(monotonic_us() / 1000); }); }
    ~Lvgl() { lv_deinit(); }
};
struct LoadedSettings : Settings {
    explicit LoadedSettings(const std::string& path) { load(path); zones::load(*this); kestrel_ui::trick_score::load(*this); }
};
}  // namespace

struct kg_goggles {
    explicit kg_goggles(const kg_goggles_config& c);

    kg_goggles_config c;
    std::string assets, settings_path, recordings;
    std::vector<int> channels, mcs;
    LoadedSettings settings;
    radio::Model radio_model;
    GogglesLink link;
    motion::ImuReader imu_reader;
    MspOsd flight_controller;
    ShownPictures shown;
    ascent::Stats stats;
    Lvgl lvgl;
    kestrel_ui::Display display;
    kestrel_ui::Model model;
    kestrel_ui::Controller controller;
    ascent::Controls controls;
    kestrel_ui::View view;
    // HUD > AR Games: made when that is on. Gone before all it uses.
    std::unique_ptr<GogglesAr> ar;
    uint64_t ar_filled = 0, ar_told_us = 0;
    int ar_told = -1, ar_soon = 0;
    void ar_make(bool on);
    void ar_step(uint64_t now);
    std::shared_ptr<const std::vector<kestrel_ui::TrickLibraryMove>> trick_library;
    kestrel_ui::SerialRate serial_rate;
    kestrel_ui::BatteryAlarms battery_alarms;
    kestrel_ui::StickKeys stick_keys;
    kestrel_ui::FrameRate frame_rate;
    std::atomic<long long> decoded{0}, dropped{0};
    kestrel_ui::ResourceMonitor resources;
    std::unique_ptr<kestrel_ui::remote_config::Watcher> configurator;   // the fpvOS Companion's changes

    std::mutex mu;                    // messages
    std::vector<Message> messages, taken;

    kg_goggles_air air{};             // its texts are the next three
    std::string air_info, air_modes, air_fov;
    std::string air_seen;             // what the unit's state was last made from
    kg_goggles_self self{-1, -100, -1};
    bool rec_on = false, rec_source_screen = false;
    std::string rec_failure;
    Asked sync, fcc, picture;
    int no_signal = 0;
    bool shared = false, show_hud = true;
    bool started = false;
    int previous_bind = gnd::BIND_IDLE;
    int link_was_up = 0;
    static constexpr uint64_t kRowsUs = 100000;
    uint64_t rows_at = 0, place_at = 0;
    bool radio_estimated = false;
    int rows_soon = 0;   // steps that make the rows whatever their age
    uint64_t start = 0, deadline = 0, drawn = 0, fc_last_frames = 0, tone_at = 0, scan_at = 0, resources_seen = 0, last_video = 0;
    uint32_t bf_version = ~uint32_t(0);

    bool sounds(int kind) const { return kestrel_ui::beep_on(model.beeps, kind); }
    void tone(int kind, int t) { if (sounds(kind)) c.tone(c.ctx, t); }
    // DISPLAY > Screen Mode's and VIDEO > Video Mode's card (screen/best_flow.hpp),
    // for a screen that has one mode.
    screen::best::Flow best;
    screen::best::Facts best_now;
    screen::best::StepSign step_sign;
    kestrel_ui::CardPrompt best_card;
    const std::vector<air::VideoMode> video_modes = sky::menu_modes();
    uint64_t best_next = 0;
    bool linked() const { return link.link.up != 0; }
    bool strip_open() const { return model.scene == kestrel_ui::SceneMode::GalleryBrowse && !model.stats_open; }
    screen::best::Facts best_facts();
    void best_setup();
    void best_open(int side);
    void best_step(uint64_t now);
    void back_to_menu();

    std::string apply(const std::string& id, int value);
    void rows(uint64_t now);
    void unit_state();
    int step();
    // The page's figures, marked where the goggles only estimate them.
    std::shared_ptr<const StatsView> as_told(const StatsView& v) const {
        auto told = std::make_shared<StatsView>(v);
        told->rf_estimated = radio_estimated;
        return told;
    }
};

kg_goggles::kg_goggles(const kg_goggles_config& config)
    : c(config), assets(config.assets), settings_path(config.settings), recordings(config.recordings ? config.recordings : ""),
      channels(config.channels, config.channels + (config.channels ? std::clamp(config.channel_count, 0, 64) : 0)),
      mcs(config.mcs, config.mcs + (config.mcs ? std::max(config.mcs_count, 0) : 0)),
      settings(settings_path), radio_model(settings), link(c), imu_reader(radio_model.imu()),
      display(config.width, config.height, "", 0, 2), controller(model),
      controls(radio_model.camera(), radio_model.encoder(), radio_model.air_radio(), radio_model.air_unit(), radio_model.radio(),
               sky::menu_modes()),
      view(controller, config.width, config.height, assets), trick_library(fly_library()),
      resources([this] { return kestrel_ui::VideoCounts{decoded.load(), dropped.load(), -1}; }) {
    using namespace kestrel_ui;
    model.build = kestrel_gnd_build_time;
    model.version = std::string(kestrel_gnd_version) + " (" + kestrel_gnd_git_hash + ")";
    model.decoder = "DJI / H.265";
    model.screen_mode = "1080p" + std::to_string(c.screen_hz);
    model.bind_cancel = "BACK to cancel";
    model.no_recordings = "RECORDINGS ARE NOT SHOWN HERE YET";
    model.backend.media.video_monitored = true;
    model.backend.service.adapter = "fpvOS DJI Goggles 3";
    model.backend.service.hardware_delegated = false;
    model.backend.vrx.freshness_us = 2000000;
    try { model.set_preferences(load_preferences(settings)); }
    catch (const std::exception& e) { fprintf(stderr, "preferences: %s; starting with defaults\n", e.what()); }
    show_hud = model.show_hud;
    no_signal = settings.get(base::setting::no_signal);
    rec_source_screen = settings.get(goggles_rec_screen);
    controller.apply_receiver = [this](const std::string& id, int value) { return apply(id, value); };
    controller.save_preferences = [this](const UiPreferences& p) {
        store_preferences(settings, p); show_hud = model.show_hud;
        if (configurator) configurator->publish(p);
    };
    if (c.configurator && *c.configurator) {
        configurator = std::make_unique<remote_config::Watcher>(settings, c.configurator);
        configurator->publish(model.preferences());
    }

    ascent::Controls::menu_caps(model, true, false);
    // SYSTEM > Debug is there for its figures alone.
    model.menu.hud.fps_counter = true;
    // What the goggles are not: no HDMI screen to calibrate, no logs, WiFi or
    // card of ours, so no DVR > Gallery row either; the pack says its charge.
    model.menu.display.calibrate_screen = false;
    model.menu.hud.card_logs = false;
    model.menu.hud.receiver_battery = model.menu.hud.receiver_charge = true;
    model.menu.system.exit = true;
    model.menu.system.wifi = false;
    model.menu.radio.fcc_power = true;
    model.menu.dvr.gallery = false;
    model.menu.dvr.own_card = false;
    model.menu.dvr.screen_source = true;
    model.backend.bf_available = view.betaflight_available();
    model.backend.trick_library = trick_library;
    flight_controller.set_cell_size(1, 1);
    stats.screen_mode(1920, 1080, float(c.screen_hz));
    shown.mode_hz = c.screen_hz;
    radio_model.update_ground([](gnd::RadioState& r) {
        r.rf_caps = gnd::RF_CAP_POWER | gnd::RF_CAP_MCS | gnd::RF_CAP_BW | gnd::RF_CAP_CHAN;
    });
    model.menu.hud.ar_row = c.layer_begin && c.layer_show;
    view.ar_cover = [this](const std::string& name, bool small) -> std::function<std::vector<uint32_t>(int*, int*)> {
        const auto mods = ar ? ar->mods() : nullptr;
        const std::string* jpeg = mods ? ar_cover::bytes(*mods, name) : nullptr;
        if (!jpeg) return nullptr;
        return [mods, jpeg, small](int* w, int* h) { return ar_cover::unpack(*jpeg, small, w, h); };
    };
    ar_make(settings.get(goggles_ar_setting));
    link.now.max_mcs = -1; link.now.link_profile = 1; link.now.strips = 1;
    start = deadline = monotonic_us();
    best_setup();
}

void kg_goggles::ar_make(bool on) {
    if (!model.menu.hud.ar_row) return;
    model.menu.hud.ar_gates = on;
    model.backend.ar = kestrel_ui::ar_launcher_base();
    ar_filled = 0;
    if (on == bool(ar)) return;
    if (!on) { ar.reset(); return; }
    const size_t cut = settings_path.rfind('/');
    ar = std::make_unique<GogglesAr>(c, settings, flight_controller, assets, (cut == std::string::npos ? std::string(".") : settings_path.substr(0, cut)) + "/ar");
}

// What the AR is told each turn, and the strip's words some times a second.
void kg_goggles::ar_step(uint64_t now) {
    const bool up = linked();
    const auto unit = radio_model.air_unit().state();
    const int want = ar && up && unit.takes_ar && ar->wanted();
    if (!up || !unit.takes_ar) ar_told = -1;
    else if (want != ar_told && !(want == 0 && ar_told < 0)) {   // (an air unit starts with it off)
        ar_told = want;
        c.air(c.ctx, 0x47, want);
    }
    // (on the main screen, live or idle)
    model.ar_main = !shared && model.scene == kestrel_ui::SceneMode::Live && !model.stats_open && !model.library_open && !model.channel_open && model.prompt.empty();
    if (!ar) return;
    GogglesAr::Now n;
    const auto cam = radio_model.camera().state();
    n.linked = up;
    n.peer = link.link.peer;
    n.link = radio_model.radio().state().link;
    n.live_dbm = radio_model.air_radio().state().live_dbm;
    n.warning = controller.link_warning();
    n.share = cam.video_mode >= 0 && cam.video_mode < 32 ? unit.mode_fov[cam.video_mode] : 0;
    n.arm = controller.arm_state(now);
    n.ui_scale = float(model.ui_scale) / 10;
    const bool wide = link.link.video_width * 9 > link.link.video_height * 15;   // (a 4:3 picture is not where the lens says)
    n.may_draw = model.ar_main && !model.menu_open && !view.page_up() && !model.image.showing() && c.picture_size == 100 && wide && model.reveal.state() != kestrel_ui::VideoReveal::State::Background;
    n.stats_page = flight_controller.stats_page();
    n.tricks_card = motion::Tricks::get().mode() != motion::Tricks::kOff && model.backend.tricks.on && model.backend.tricks.summary;
    n.unit = &unit;
    ar->tick(n, now);
    if (ar_soon > 0 || now - ar_filled >= 200000) { ar->fill(&model.backend.ar, now); ar_filled = now; ar_soon -= ar_soon > 0; kestrel_ui::ar_cursor_fit(model.backend.ar, &model.launcher_at); }
}

screen::best::Facts kg_goggles::best_facts() {
    screen::best::Facts f;
    const auto g = radio_model.radio().state();
    screen::best::air_facts(f, video_modes, radio_model.camera().state(), radio_model.air_unit().state(), radio_model.encoder().state(), g, linked());
    screen::best::stored_facts(f, settings, kScreen);
    f.calibrated = true;   // one screen, known
    f.can_sync = air.camera_lead;
    f.screens.push_back({model.screen_mode, 1920, 1080, c.screen_hz, true});
    f.screen_now = model.screen_mode;
    const uint64_t t = monotonic_us();
    const auto m = stats.measured(t - std::min<uint64_t>(t, 5000000));
    if (m.pictures >= 30) f.latency_ms = m.latency_ms;
    return f;
}

void kg_goggles::best_setup() {
    auto unit = [this] { return radio_model.radio().state().peer; };
    best.port.camera = [this](int i) { radio_model.camera().set_mode(i); };
    best.port.link = [this](int v) { radio_model.radio().set_link_profile(v); };
    best.port.kbps = [this](int v) { radio_model.encoder().set_max_bitrate(v); };
    best.port.frame = [](int) {};
    best.port.sync_auto = [this] { sync.ask(1); link.ask(KG_ASK_REFRESH_SYNC, 1); };
    best.port.screen = [](const std::string&) { return false; };
    best.port.restore = [] { return false; };
    best.port.keep = [this, unit](int goal, const screen::best::Pick& t, bool) {
        screen::best::store_kept(settings, unit(), kScreen, goal, t);
        settings.flush();
    };
    best.port.record = [this](const std::string& r) {
        if (r.empty()) settings.remove(hud::setting::best_try); else settings.set(hud::setting::best_try, r);
        settings.flush();
    };
    best.port.measure = [this](uint64_t since) { return stats.measured(since); };
    best.port.measured = [this, unit](const std::vector<screen::best::Result>& v) { screen::best::store_measured(settings, unit(), v); };
    best.port.unit = [this, unit] { screen::best::store_unit(settings, unit()); };
    best.resume(settings.get(hud::setting::best_try), "", best_facts(), monotonic_us());
}

void kg_goggles::best_open(int side) {
    const uint64_t now = monotonic_us();
    best_now = best_facts();
    best.menu_was_open = model.menu_open;
    best.open(best_now, now, false, side);
    kestrel_ui::CardMenu from;
    if (kestrel_ui::card_menu(model, now, float(model.ui_scale) / 10, from)) best_card.motion.from_menu(std::move(from));
    model.menu_open = false;
}

void kg_goggles::back_to_menu() {
    best_card.motion.to_menu();
    model.menu_open = true;
    model.scene = kestrel_ui::SceneMode::Live;
    ++model.menu_version;
}

void kg_goggles::best_step(uint64_t now) {
    using namespace kestrel_ui;
    // What was answered since the last frame.
    if (model.prompt_answered) {
        model.prompt_answered = false;
        if (best.showing()) {
            using K = screen::best::Flow::Key;
            const Key k = model.prompt_answer;
            best.key(k == Key::Enter ? K::Enter : k == Key::Back ? K::Back : k == Key::Left ? K::Left : k == Key::Right ? K::Right
                     : k == Key::Up ? K::Up : k == Key::Down ? K::Down : K::Other, now);
            if (!best.showing() && best.menu_was_open) back_to_menu();
        }
    }
    if (now >= best_next) {
        best_next = now + (best.showing() || best.recovering() ? 250000 : 1000000);
        best_now = best_facts();
        best.facts(best_now);
    }
    screen::best::Live l;
    screen::best::air_live(l, best_now, radio_model.radio().state(), linked());
    l.armed = controller.armed(now);
    l.pictures = l.linked && model.backend.media.video_fresh(now);
    l.camera_fps = link.link.camera_fps;
    l.hz = float(c.screen_hz);
    l.holding = link.link.sync_holds != 0;
    l.busy = rec_on ? "Stop recording first." : "";
    l.free = !model.menu_open && !model.image.showing() && !model.stats_open && !shared;
    const bool was = best.showing();
    best.tick(l, now);
    if (was && !best.showing() && best.menu_was_open && !l.armed && !shared) back_to_menu();
    model.backend.out_of_step = step_sign.update(best.out_of_step(), l, best.showing() || best.recovering(), now);
}

std::string kg_goggles::apply(const std::string& id, int value) {
    rows_soon = 2;
    const uint64_t now = monotonic_us();
    const bool armed = controller.armed(now);
    if (id == "bind" && kestrel_ui::bind_refused(model.backend.flight, now, link.link.bind == gnd::BIND_RUNNING))
        throw std::runtime_error(kestrel_ui::kBindRefusal);
    if (id == "goggles_ar") {
        if (armed) throw std::runtime_error("Disarm before changing AR Games");
        settings.set(goggles_ar_setting, value != 0);
        ar_make(value != 0);
        return value ? "UP on the live picture opens them" : std::string();
    }
    if (ar && ar->apply(id, value)) {
        ar_soon = 2;
        ar->fill(&model.backend.ar, now);
        if (ar->take_leave()) { model.launcher_open = false; model.launcher_at.where = kestrel_ui::ArCursor::Games; model.menu_open = false; model.stage = kestrel_ui::MenuStage::Pick; }
        return std::string();
    }
    if (id == "screen_mode" || id == "Video Mode") {
        if (!best.showing()) best_open(id == "Video Mode");
        return std::string();
    }
    if (id == "exit") {
        if (armed) throw std::runtime_error("Disarm first");
        link.ask(KG_ASK_EXIT, 0);
        return "Back to DJI...";
    }
    if (id == "refresh_sync") {
        sync.ask(value ? 1 : 0); link.ask(KG_ASK_REFRESH_SYNC, value ? 1 : 0);
        return std::string();
    }
    if (id == "fcc_power") {
        if (armed) throw std::runtime_error("Disarm before changing FCC Power");
        fcc.ask(value ? 1 : 0); link.ask(KG_ASK_FCC_POWER, value ? 1 : 0);
        return "The radio takes it once the menu is closed";
    }
    if (id == "picture_size") {
        if (value < 60 || value > 100 || value % 5) throw std::runtime_error("Picture Size is 60% to 100%");
        if (armed) throw std::runtime_error("Disarm before changing Picture Size");
        if (rec_on) throw std::runtime_error("Stop recording first");
        settings.set(hud::setting::picture_scale, value); settings.flush();
        link.ask(KG_ASK_PICTURE_SIZE, value);
        return "Picture Size " + std::to_string(value) + "%: once the menu is closed";
    }
    if (id == "no_signal") {
        if (value != base::kNoSignalIdle && value != base::kNoSignalLast) throw std::runtime_error("No Signal is IDLE SCREEN or LAST PICTURE");
        no_signal = value; settings.set(base::setting::no_signal, value); settings.flush();
        return value == base::kNoSignalIdle ? "No Signal: idle screen" : "No Signal: last picture";
    }
    if (id == "dvr_source") {
        if (rec_on) throw std::runtime_error("Stop recording first");
        rec_source_screen = value != 0; settings.set(goggles_rec_screen, rec_source_screen); settings.flush();
        return rec_source_screen ? "Source: the screen" : "Source: the FPV stream";
    }
    if (id == "record") {
        if (!rec_on && (self.card_free < 0 || !model.backend.media.video_fresh(now)))
            throw std::runtime_error("Recording needs live video and a card");
        link.ask(KG_ASK_RECORD, 0);
        return "Recording change requested";
    }
    if (id == "trick_mode") return kestrel_ui::trick_score::apply(settings, value);
    return controls.apply(id, value, model, now);
}

// The menu's rows of the receiver's own: the AR9311s' (app/ascent_controls),
// then the goggles' in place of what an HDMI screen and its own card have.
void kg_goggles::rows(uint64_t now) {
    ascent::ControlFacts f;
    f.best = &best;
    f.no_signal = no_signal == base::kNoSignalIdle ? base::kNoSignalIdle : base::kNoSignalLast;
    f.picture_scale = settings.get(hud::setting::picture_scale);
    f.recording = rec_on;
    f.storage_ready = self.card_free >= 64ll * 1024 * 1024;
    f.video_fresh = model.backend.media.video_fresh(now);
    f.free_bytes = self.card_free;
    f.recordings_dir = recordings;
    f.recording_error = rec_failure;
    f.trick_mode = kestrel_ui::trick_score::mode(); f.trick_best = motion::Tricks::get().best();
    controls.update(model, f, now);
    auto& b = model.backend.controls;
    b.erase("calibrate_screen");
    // Back opens it: the live tile and STATS. The card's recordings are not in it yet.
    { auto& gallery = b["gallery"]; gallery = {}; gallery.known = gallery.enabled = gallery.action = true; }
    kestrel_ui::dvr_source_control(model.backend, true, rec_source_screen);
    b["dvr_source"].enabled = !rec_on;
    b["dvr_source"].choice_help[1] = "Records the screen - video and HUD, as you see them - with the goggles' own recorder.";
    b["record"].reason = rec_failure.empty() ? "Starts or stops a recording of what Source says." : rec_failure;
    if (self.card_free < 0) b["space"].reason = "No card in the goggles.";
    if (auto fw = b.find("radio_firmware"); fw != b.end()) {
        // Not an AR8030 here: OpenOFDM's way on DJI's radio, speaking the AR8030's link.
        fw->second.text = "OpenOFDM(8030)";
        fw->second.reason = "OpenOFDM(8030) runs on the goggles' own radio while fpvOS is on. DJI's is not changed: it is back with Exit to DJI.";
    }
    if (auto at = b.find("standby"); at != b.end())   // one setting here, the mod's page has it
        at->second.help = "ON: the air unit drops to low power while disarmed. OFF keeps it at full power. Kept for every air unit.";
    if (auto at = b.find("max_mcs"); at != b.end()) at->second.help = "The highest receive MCS allowed by OpenOFDM(8030).";
    if (auto at = b.find("max_bw"); at != b.end()) {   // always a cap here: 40 MHz is all the radio has
        auto& list = at->second.choices;
        list.erase(std::remove_if(list.begin(), list.end(), [](const kestrel_ui::ReceiverChoice& x) { return x.value == 0; }), list.end());
    }
    if (auto at = b.find("max_mcs"); at != b.end() && !mcs.empty()) {
        auto& list = at->second.choices;
        list.erase(std::remove_if(list.begin(), list.end(), [&](const kestrel_ui::ReceiverChoice& x) {
            return std::find(mcs.begin(), mcs.end(), x.value) == mcs.end(); }), list.end());
    }
    {
        auto& s = b["refresh_sync"]; s = {};
        s.known = s.enabled = true;
        s.value = sync.shown(link.now.refresh_sync) ? 3 : 0;
        s.text = screen::refresh_sync_label(s.value);
        s.choices = {{0, "OFF"}, {3, "LEAD"}};
        std::string lead = "The air unit's camera is held in step with the goggles' screen: lower and steadier latency.";
        // As the other receivers' row: chosen, and why it cannot hold now. The rates are the measured ones: at 720p90 the screen goes along.
        const float hz = link.link.screen_hz > 0 ? link.link.screen_hz : float(c.screen_hz), fps = link.link.camera_fps;
        if (linked() && !air.camera_lead) {
            lead = "Cannot hold: this air unit does not hold its camera to a screen.";
            if (s.value) s.choices[1].label = "LEAD: NOT RUNNING";
        } else if (linked() && fps > 0 && !display::in_step(hz, fps)) {
            const std::string camera = std::to_string(int(std::lround(fps))), screen = std::to_string(int(std::lround(hz)));
            lead = "Cannot hold here: the goggles' screen runs at " + screen + " Hz, and the camera at " + camera +
                   " fps. It needs VIDEO > Video Mode at 100 fps, or at 50 where the air unit has it.";
            if (s.value) s.choices[1].label = "LEAD: NOT AT " + camera + " FPS";
        } else if (link.link.sync_holds) lead += " Holding now.";
        s.choice_help = {"The camera runs on its own clock: a picture waits up to a refresh for the screen.", lead};
    }
    {
        auto& s = b["fcc_power"]; s = {};
        s.known = s.enabled = true;
        s.value = fcc.shown(link.now.fcc_power);
        s.choices = {{0, "OFF"}, {1, "ON"}};
        s.text = s.choices[size_t(s.value != 0)].label;
    }
    if (model.menu.hud.ar_row) {
        auto& s = b["goggles_ar"]; s = {};
        s.known = s.enabled = true;
        s.value = bool(ar);
        s.choices = {{0, "OFF"}, {1, "ON"}};
        s.text = s.choices[size_t(s.value != 0)].label;
    }
    {
        auto& s = b["exit"]; s = {};
        s.known = s.enabled = s.action = true;
        s.text = "ENTER: EXIT";
    }
}

// The air unit's parts from what it said, when that changed.
void kg_goggles::unit_state() {
    const bool up = link.link.up != 0;
    // Everything the state below is made from, but the readings that move.
    std::string key(reinterpret_cast<const char*>(&up), sizeof up);
    kg_goggles_air a = air;
    const std::string &info = air_info, &modes = air_modes, &fov = air_fov;
    radio_model.update_air_radio([&](air::RadioState& r) {
        const float dbm = a.power_dbm > 0 ? a.power_dbm + float(ar_air_scale_db(a.project)) : 0;
        r.live_dbm = up ? int(dbm + 0.5f) : 0;
        r.prj = up ? a.project : 0;
        r.fine = !a.kestrel || !(a.features & kFeatPowerLevels) ? 0 : a.features & kFeatPower400 ? 2 : 1;
        r.levels_n = r.prj > 0;
    });
    link.air_power_mw = up ? a.power_mw : 0;
    a.power_dbm = 0;
    key.append(reinterpret_cast<const char*>(&a), sizeof a);
    key += info; key += '\n'; key += modes; key += '\n'; key += fov;
    if (key == air_seen) return;
    air_seen = key;
    radio_model.update_unit([&](air::UnitState& u) {
        const uint32_t standby_n = u.standby_n + 1;
        u = {};
        u.standby_n = up && a.standby_known ? standby_n : 0;
        if (!up) return;
        u.standby = a.standby;
        u.low_power = a.low_power;
        u.vtx_temp_valid = a.temperature_c > -100; u.vtx_cpu_c = float(a.temperature_c);
        u.vtx_camera_hot = a.camera_hot;
        u.features = a.features;
        u.stock = a.version && !a.kestrel;
        u.takes_ar = a.takes_ar;
        if (a.camera_listed) u.cam_settings = a.camera;
        air::Info& i = u.info;
        i.version = a.version; i.kestrel = a.kestrel;
        for (int k = 0; k < 3; k++) i.stock[k] = a.stock[k];
        i.hw = a.hardware; i.rf_hw = a.rf_hardware; i.chipid = a.chip;
        for (size_t at = 0; at < info.size() && i.kv_n < air::Info::kMaxKv;) {
            const size_t end = std::min(info.find('\n', at), info.size()), eq = info.find('=', at);
            if (eq < end) {
                auto& kv = i.kv[i.kv_n++];
                snprintf(kv.key, sizeof kv.key, "%s", info.substr(at, eq - at).c_str());
                snprintf(kv.value, sizeof kv.value, "%s", info.substr(eq + 1, end - eq - 1).c_str());
            }
            at = end + 1;
        }
        if (!modes.empty()) {
            uint32_t of43 = 0;
            for (int m = 0; m < sky::kFpvModeCount; m++) if (sky::kFpvModes[m].need & air::kFeat4x3) of43 |= 1u << m;
            u.video_modes = sky::modes_of(modes);
            u.modes_said = (u.video_modes & ~of43) != 0;   // a list of 4:3 ones alone adds to what its bits say
            if (u.video_modes & of43) u.features |= air::kFeat4x3;
        }
        const auto share = sky::fov_of(fov);
        for (size_t m = 0; m < share.size() && m < 32; m++) u.mode_fov[m] = share[m];
    });
    radio_model.update_camera([&](air::CameraState& s) {
        if (!up || !a.settings) { s = {}; return; }
        s.camera_n++; s.mode_n++;
        s.ev_x10 = a.ev_x10; s.sat = a.saturation; s.contrast = a.contrast; s.sharp = a.sharpness; s.scene = a.scene;
        s.awb = a.white_balance; s.angle = a.rotated ? 1 : 0; s.dnr3d = a.dnr; s.focus = a.focus;
        s.angle_n++; s.dnr_n++;
        s.video_mode = -1;
        for (int m = 0; m < sky::kFpvModeCount; m++)
            if (sky::kFpvModes[m].w == a.width && sky::kFpvModes[m].h == a.height && sky::kFpvModes[m].fps == a.fps) s.video_mode = m;
    });
    radio_model.imu().camera_angle(a.rotated ? 180 : 0);
}

int kg_goggles::step() {
    using namespace kestrel_ui;
    const uint64_t now = monotonic_us();
    auto& b = model.backend;
    if (!started && !c.restarted && model.startup_beep) c.tone(c.ctx, KG_TONE_STARTUP);
    started = true;

    // ---- the Companion's changes: the canopy's spots, its place and its size (as app/ascent_main.cpp)
    if (configurator && configurator->poll(now)) {
        auto p = model.preferences();
        try {
            const auto set = load_preferences(settings);
            p.canopy_layout = set.canopy_layout; p.hud_height = set.hud_height; p.hud_inset = set.hud_inset;
            p.ui_scale = set.ui_scale;
            model.set_preferences(p);
        } catch (const std::exception& e) { fprintf(stderr, "configurator: %s\n", e.what()); }
        configurator->publish(model.preferences());
    }

    // ---- the flight controller
    const bool up = link.link.up != 0;
    if (up != (link_was_up != 0)) {
        link_was_up = up;
        flight_controller.reset_screen();   // another aircraft, or the same anew
        b.serial = {}; b.flight = {};
        fc_last_frames = flight_controller.msp_counts().frames;
    }
    taken.clear();
    { std::lock_guard<std::mutex> lock(mu); taken.swap(messages); }
    for (const auto& m : taken) flight_controller.handle_msp_frame(m.function, m.payload.data(), m.payload.size());
    const auto counts = flight_controller.msp_counts();
    b.serial.frames = counts.frames; b.serial.bytes = counts.bytes;
    if (counts.frames != fc_last_frames) b.serial.stamp_us = now;
    fc_last_frames = counts.frames;
    serial_rate.update(b.serial, now, model.menu_open && model.tab == 7);
    flight_controller.set_idle(model.reveal.state() == VideoReveal::State::Background);
    b.flight = flight_controller.get_telem();
    b.flight_version = flight_controller.content_version();
    if (bf_version != b.flight_version) {
        bf_version = b.flight_version; b.bf_grid.fill(0);
        flight_controller.draw_region(0, 0, 20, 53, 0, 0, [&](float x, float y, const std::vector<uint16_t>& span) {
            const int row = int(-y), col = int(x);
            if (row < 0 || row >= 20) return;
            for (size_t i = 0; i < span.size() && col + int(i) < 53; ++i) if (col + int(i) >= 0) b.bf_grid[row * 53 + col + i] = span[i];
        });
    }

    // ---- the link and the pictures
    radio_model.take_commands(link);
    const kg_goggles_link& l = link.link;
    unit_state();
    if (!channels.empty() && now - scan_at >= 1000000) {
        // The channels there are; the energy on each is not measured apart.
        scan_at = now;
        gnd::ScanSample s;
        s.chan_num = int(channels.size());
        s.auto_mode = l.channel_auto;
        s.work_chan = -1;
        for (int i = 0; i < s.chan_num; i++) {
            s.freq_mhz[i] = channels[size_t(i)]; s.usable[i] = 1;
            if (channels[size_t(i)] == l.channel_mhz) s.work_chan = i;
        }
        s.last_update_ms = now / 1000;
        radio_model.scan(s);
    }
    const auto state = radio_model.radio().state();
    b.media.video_stamp_us = l.video_us;
    if (l.video_us && l.video_us != last_video) {
        const int cap_kbps = link.kbps.shown(link.now.max_kbps);
        const auto edge = model.reveal.picture(now, true, float(l.video_kbps) / 1000.0f, cap_kbps);
        if (edge == VideoReveal::Edge::Started)
            printf("[UI] zoom into the picture after %.1f s: video %.1f Mbit/s%s\n", model.reveal.waited_us() / 1e6,
                   l.video_kbps / 1000.0, model.reveal.timed_out() ? " (timed out)" : "");
        last_video = l.video_us;
    }
    b.video = {};
    b.video.stamp_us = l.video_us;
    b.video.width = l.video_width; b.video.height = l.video_height; b.video.fps = l.video_fps;
    // The HUD names the mode the air unit's pictures say they are in, never the
    // goggles' screen's. A settings report can be of the mode before, and the
    // measured rate still counts pictures of it for a while.
    b.video.camera_lines = l.video_height;
    b.video.camera_fps = l.video_fps > 0 ? l.video_fps : int(l.camera_fps + 0.5f);
    b.video.latency_ms = float(l.latency_ms);
    stats.take(shown, state, radio_model.air_radio(), now);
    if (model.stats_open) {
        const auto& t = b.vrx;
        const float own = t.cpu_temperature_x100 != Telemetry::unavailable ? t.cpu_temperature_x100 / 100.0f : -1;
        if (auto v = stats.view(model.stats_window, now, shown, state, false, b.link.vtx_temperature_valid ? b.link.vtx_temperature_c : -1, own)) {
            b.stats = as_told(*v);
            ++b.stats_revision;
        }
    } else {
        if (b.stats) { b.stats.reset(); stats.closed(); }
        // The strip's STATS tile: one view as the strip opens, held still.
        if (model.scene != kestrel_ui::SceneMode::GalleryBrowse) b.stats_still.reset();
        else if (!b.stats_still) {
            const float own = b.vrx.cpu_temperature_x100 != Telemetry::unavailable ? b.vrx.cpu_temperature_x100 / 100.0f : -1;
            if (auto v = stats.view(model.stats_window, now, shown, state, false, b.link.vtx_temperature_valid ? b.link.vtx_temperature_c : -1, own)) {
                b.stats_still = as_told(*v);
                ++b.stats_still_revision;
                stats.closed();
            }
        }
    }
    // The live tile's picture: one as the strip opens, and a new one on the way back from the stats page.
    if (!strip_open()) b.live_picture.reset();
    auto& t = b.vrx;
    t.cpu_temperature_x100 = self.temperature_c > -100 ? self.temperature_c * 100 : Telemetry::unavailable;
    t.charge_pct = self.charge_pct;
    if (self.temperature_c > -100 || self.charge_pct >= 0) t.local_stamp_us = now;
    t.stamp_us = state.link.last_update_ms * 1000;
    t.connected = state.link.active && state.link.state == gnd::kLinkUp;
    t.mcs = t.connected ? state.link.rx_mcs_val : -1;
    t.frequency_mhz = state.link.tx_freq;
    flight_controller.set_motion_wanted(model.dynamic > 0 && t.link_valid(now));
    if (model.dynamic && t.link_valid(now) && b.media.video_fresh(now) && !model.menu_open) {
        constexpr float scale[] = {0, .5f, 1, 3}; bool moving = false;
        flight_controller.get_hud_offset(b.hud_dx, b.hud_dy, b.hud_bank, scale[model.dynamic], moving);
    } else { flight_controller.reset_hud_motion(); b.hud_dx = b.hud_dy = b.hud_bank = 0; }
    t.distance_raw = Telemetry::unavailable;
    b.service.connected = true;
    b.service.provider_connected = t.fresh(now);
    model.image.weak = controller.link_warning() > 0;
    best_step(now);
    if (best.showing() || best_card.visible()) model.prompt = best_card.frame(best.view(now), now);
    else model.prompt = model.image_prompt(now);
    {
        if (model.menu_open || model.library_open || b.trick_library_stats.empty()) trick_score::library_stats(b);
        const int64_t now_ms = int64_t(now / 1000);
        const motion::TrickView tv = motion::Tricks::get().view(now_ms);
        auto& ts = b.tricks;
        ts.on = tv.on; ts.flying = tv.flying; ts.have_last = tv.have_last; ts.summary = tv.summary;
        ts.new_best = tv.ended.new_best; ts.stats_page = flight_controller.stats_page();
        ts.score = tv.score; ts.best = tv.best; ts.tricks = tv.tricks;
        ts.combo_n = tv.combo_n; ts.combo_mult = motion::TrickScore::mult(std::max(1, tv.combo_n)); ts.combo_points = tv.combo_points;
        ts.last_points = tv.last.points; ts.last_name = tv.have_last ? tv.last.name : "";
        ts.banked_points = tv.banked_points; ts.banked_n = tv.banked_n; ts.banked_mult = motion::TrickScore::mult(std::max(1, tv.banked_n));
        ts.score_before = tv.score_before;
        ts.ended_score = tv.ended.score; ts.ended_tricks = tv.ended.tricks; ts.ended_best_combo = tv.ended.best_combo;
        ts.best_trick = tv.ended.best_trick;
        ts.now_ms = now_ms; ts.combo_until_ms = tv.combo_until_ms; ts.combo_ms = motion::TrickScore::kComboMs;
        ts.last_ms = tv.last_ms; ts.banked_ms = tv.banked_ms; ts.summary_ms = tv.summary_ms;
        ts.summary_for_ms = motion::Tricks::kSummaryMs;
        trick_score::save(settings);
    }
    b.media.playback_known = true;
    b.media.recording_known = true; b.media.recording = rec_on; b.media.recording_id = rec_on ? "goggles" : "";
    b.media.recording_direct = rec_on && !rec_source_screen;
    // Every row's words again: a tenth of a second old at most, and at once after a press or a setting.
    if (rows_soon > 0 || now - rows_at >= kRowsUs) { rows(now); rows_at = now; rows_soon -= rows_soon > 0; }

    // ---- sounds, the radio's sticks, pairing
    const int alarm = battery_alarms.update(now, 0, 0, false, b.flight, model.beeps & ~kBeepCraftBattery, self.charge_pct);
    if (alarm) tone(kBeepReceiverBattery, alarm >= 2 ? KG_TONE_CRITICAL_BATTERY : KG_TONE_LOW_BATTERY);
    {
        using What = StickKeys::What;
        const bool open = model.menu_open || !model.prompt.empty() || model.scene == SceneMode::GalleryBrowse;
        const auto act = stick_keys.update(flight_controller.sticks(), model.stick_menu && !shared, open, now / 1000);
        if (act.what == What::Press && (!act.repeat || model.key_repeat)) {
            controller.key(act.key, act.repeat);
            rows_soon = 2;
            if (!act.repeat) tone(kBeepKeys, KG_TONE_CLICK);
        } else if (act.what == What::ThrottleUp && model.menu_open) { model.feedback = kStickThrottleHint; ++model.menu_version; }
    }
    model.link_note = link.link.restarting ? "Restarting radio" : link.link.foreign && !link.link.up ? "Paired to another receiver" : "";
    model.bind_state = state.bind_state; model.bind_secs_left = state.bind_secs_left; model.bind_peer = state.bind_peer;
    if (state.bind_state != previous_bind) {
        previous_bind = state.bind_state; tone_at = 0;
        ++model.menu_version;
        if (state.bind_state == gnd::BIND_FAILED) tone(kBeepPairing, KG_TONE_FAILURE);
    }
    if (state.bind_state == gnd::BIND_RUNNING && now - tone_at >= 530000) { tone_at = now; tone(kBeepPairing, KG_TONE_PAIRING); }

    // ---- the picture
    const uint64_t ui_now = monotonic_us();
    model.reveal.tick(ui_now, no_signal == base::kNoSignalIdle);
    controller.tick(ui_now);
    if (now - place_at >= 1000000) { place_at = now; if (zones::take_location()) zones::apply_pending_tz(); }
    ar_step(ui_now);
    model.show_hud = show_hud && !shared;
    view.update(ui_now);
    model.show_hud = show_hud;
    const auto presented = display.presentations;
    lv_timer_handler();
    if (display.presentations == presented && !lv_timer_get_paused(lv_display_get_refr_timer(display.lv_display())))
        lv_refr_now(display.lv_display());
    if (display.presentations != drawn) {
        drawn = display.presentations;
        const auto damage = display.take_damage();
        const auto* changed = reinterpret_cast<const kg_rect*>(damage.data());
        if (ar) ar->present(display.pixels().data(), changed, int(damage.size()));
        else c.present(c.ctx, display.pixels().data(), changed, int(damage.size()));
    }
    const uint64_t rendered = monotonic_us();
    if (!model.fps_counter) { frame_rate.reset(); b.frame_rate.clear(); }
    else if (frame_rate.frame(rendered, rendered - now)) b.frame_rate = frame_rate.text();
    resources.set_enabled(model.fps_counter);
    if (resources.version() != resources_seen) { resources_seen = resources.version(); b.resources = resources.latest(); }
    // In whole refreshes of the screen, two of them at 100 Hz: at 60 a second one drawing would stay for one refresh and the next for two.
    const uint64_t refresh = 1000000 / uint64_t(std::max(1, c.screen_hz)), least = 1000000 / uint64_t(std::max(1, model.fps));
    deadline += (least + refresh - 1) / refresh * refresh;
    // Late: the next one at once. Waiting for the next turn makes a drawing of 17 ms one every 33.
    if (deadline < rendered) deadline = rendered;
    return int(deadline - rendered);
}

// ---- C -----------------------------------------------------------------------
extern "C" {

int kg_goggles_picture_size(const char* settings) {
    try {
        Settings s;
        s.load(settings);
        return std::clamp(s.get(hud::setting::picture_scale) / 5 * 5, 60, 100);
    } catch (...) { return 100; }
}

kg_goggles* kg_goggles_open(const kg_goggles_config* config, char* why, size_t why_size) {
    try { return new kg_goggles(*config); }
    catch (const std::exception& e) { if (why && why_size) snprintf(why, why_size, "%s", e.what()); }
    catch (...) { if (why && why_size) snprintf(why, why_size, "unknown"); }
    return nullptr;
}

void kg_goggles_close(kg_goggles* g) {
    if (!g) return;
    try { g->settings.flush(); } catch (...) {}
    delete g;
}

void kg_goggles_msp(kg_goggles* g, uint16_t function, const uint8_t* payload, size_t size) {
    try {
        std::lock_guard<std::mutex> lock(g->mu);
        if (g->messages.size() < 2048) g->messages.push_back({function, {payload, payload + size}});   // (the UI stands still: enough of it)
    } catch (...) {}
}

void kg_goggles_picture(kg_goggles* g, const uint8_t* b, size_t n) {
    // The camera IMU's messages come after the picture's slices (radio/air_imu.hpp).
    try {
        for (size_t i = radio::next_start_code(b, 0, n); i + 3 < n;) {
            i += b[i + 2] == 1 ? 3 : 4;
            if (i >= n) break;
            const int type = b[i] >> 1 & 63;
            const size_t end = radio::next_start_code(b, i, n);
            if (type == 39 || type == 40) g->radio_model.imu().sei(b + i, (end + 3 < n ? end : n) - i);
            i = end;
        }
    } catch (...) {}
}

void kg_goggles_set_link(kg_goggles* g, const kg_goggles_link* l) {
    g->link.link = *l;
    gnd::LinkStats s;
    s.active = true;
    s.last_update_ms = monotonic_us() / 1000;
    s.state = l->up ? gnd::kLinkUp : 0;
    if (l->up) {
        s.rx_mcs_val = l->mcs > -99 ? l->mcs + 2 : 0;   // the radio's own index
        s.mcs = s.rx_mcs_val;
        s.bw_step = l->width_mhz == 40 ? 5 : l->width_mhz == 20 ? 4 : l->width_mhz == 10 ? 3 : l->width_mhz == 5 ? 2 : -1;
        s.tx_freq = s.rx_freq = l->channel_mhz;
        s.rx_data_rate_kbps = uint32_t(std::max(0, l->link_kbps));
        s.snr = std::max(0.0f, l->snr_db);
        s.air_pwr_mw = g->air.power_mw;
        s.pwr_auto = ar_pwr_is_auto(g->air.power_mw);
    }
    g->radio_model.link_stats(s);
    g->radio_model.video_bandwidth(l->up ? float(l->video_kbps) / 1000.0f : 0.0f, l->lost);
    g->shown.screen_hz = l->screen_hz; g->shown.camera_fps = l->camera_fps; g->shown.holds = l->sync_holds != 0;
    g->shown.lead = g->link.now.refresh_sync != 0;
    if (l->camera_fps > 0) g_camera_fps.store(int(l->camera_fps + 0.5f));
}

void kg_goggles_set_air(kg_goggles* g, const kg_goggles_air* a) {
    try {
        g->air_info = a->info ? a->info : ""; g->air_modes = a->modes ? a->modes : ""; g->air_fov = a->fov ? a->fov : "";
    } catch (...) { return; }
    g->air = *a;
    g->air.info = g->air.modes = g->air.fov = nullptr;
}
void kg_goggles_set_held(kg_goggles* g, const kg_goggles_held* h) { g->link.now = *h; }
void kg_goggles_set_self(kg_goggles* g, const kg_goggles_self* s) { g->self = *s; }

void kg_goggles_set_recording(kg_goggles* g, const kg_goggles_recording* r) {
    g->rec_on = r->recording != 0;
    if (g->rec_on) g->rec_failure.clear();
    if (r->failure && *r->failure) {
        g->rec_failure = r->failure;
        g->model.backend.media.recording_failure = r->failure;
        g->model.backend.media.recording_failure_us = monotonic_us();
        ++g->model.menu_version;
    }
}

void kg_goggles_shown_picture(kg_goggles* g, const kg_goggles_shown* s) {
    display::PlaneScreen::ShownPicture p;
    p.vblank_us = s->shown_us; p.cap_us = s->capture_us;
    p.enc_ms = s->air_ms; p.rf_ms = s->radio_ms; p.dec_ms = s->decode_ms; p.disp_ms = s->screen_ms;
    p.exp_ms = s->exposure_ms; p.read_ms = std::min(s->readout_ms, s->air_ms);
    g->radio_estimated = s->radio_estimated != 0;
    p.air = true; p.key = s->keyframe != 0; p.skipped = uint16_t(std::clamp(s->skipped, 0, 65535));
    if (g->ar) g->ar->shown(*s);
    g->decoded++; g->dropped += p.skipped;
    if (g->shown.list.size() < 4096) g->shown.list.push_back(p);
}

void kg_goggles_still(kg_goggles* g, const uint8_t* nv12, int w, int h, int stride) {
    if (!g->strip_open() || !nv12 || w < 2 || h < 2 || w > 640 || h > 360 || stride < w) return;
    try {
        auto p = std::make_shared<media::Thumbnail>();
        p->width = w; p->height = h; p->argb.resize(size_t(w) * size_t(h));
        // As dvr/thumbnails.cpp's: BT.709, limited range.
        const auto clamp = [](int v) { return uint32_t(std::clamp(v, 0, 255)); };
        const uint8_t* chroma = nv12 + size_t(stride) * size_t(h);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                const uint8_t* c = chroma + size_t(y / 2) * size_t(stride) + size_t(x & ~1);
                const int l = 298 * (nv12[size_t(y) * size_t(stride) + size_t(x)] - 16) + 128, u = c[0] - 128, v = c[1] - 128;
                p->argb[size_t(y) * size_t(w) + size_t(x)] =
                    0xff000000u | clamp((l + 459 * v) >> 8) << 16 | clamp((l - 55 * u - 136 * v) >> 8) << 8 | clamp((l + 541 * u) >> 8);
            }
        g->model.backend.live_picture = std::move(p);
        g->model.backend.live_picture_us = monotonic_us();
    } catch (...) {}
}

void kg_goggles_key(kg_goggles* g, int key, int repeat) {
    using kestrel_ui::Key;
    static const Key k[] = {Key::Up, Key::Down, Key::Left, Key::Right, Key::Enter, Key::Back};
    if (key < KG_KEY_UP || key > KG_KEY_BACK || g->shared) return;
    try {
        g->rows_soon = 2;
        const kg_goggles_state s = kg_goggles_get_state(g);
        if (!s.takes_keys) {
            // Nothing open: Back shuts the pairing window, or opens the gallery;
            // OK opens the menu, and the rest are the goggles'.
            if ((key != KG_KEY_ENTER && key != KG_KEY_BACK && !(key == KG_KEY_UP && g->ar)) || repeat) return;
        }
        if (!s.takes_keys && key == KG_KEY_BACK && g->link.link.bind == gnd::BIND_RUNNING) g->link.ask(KG_ASK_BIND_CANCEL, 0);
        else if (g->ar && g->ar->making() && !g->model.menu_open && (key == KG_KEY_UP || key == KG_KEY_DOWN)) {
            if (!repeat) g->ar->corner(key == KG_KEY_DOWN);
        } else g->controller.key(k[key], repeat != 0);
        g->ar_soon = 2;
        if (!repeat) g->tone(kestrel_ui::kBeepKeys, KG_TONE_CLICK);
    } catch (const std::exception& e) { fprintf(stderr, "key: %s\n", e.what()); }
}

void kg_goggles_share(kg_goggles* g, int on) {
    if (g->shared == (on != 0)) return;
    g->shared = on != 0;
    if (!on) return;
    if (g->best.showing() && !g->best.changing()) { g->best.menu_was_open = false; g->best.close(); g->model.prompt = {}; }
    using kestrel_ui::Key;
    auto& m = g->model;
    try {
        for (int i = 0; i < 8 && kg_goggles_get_state(g).takes_keys; i++) g->controller.key(m.library_open ? Key::Back : Key::Menu);
    } catch (...) {}
}

int kg_goggles_step(kg_goggles* g) {
    try { return std::max(0, g->step()); }
    catch (const std::exception& e) { fprintf(stderr, "ui: %s\n", e.what()); }
    catch (...) { fprintf(stderr, "ui: unknown\n"); }
    return -1;
}

kg_goggles_state kg_goggles_get_state(const kg_goggles* g) {
    const auto& m = g->model;
    kg_goggles_state s{};
    s.menu_open = m.menu_open;
    s.takes_keys = m.menu_open || m.image.showing() || m.stats_open || m.library_open || m.channel_open || !m.prompt.empty() ||
                   m.scene == kestrel_ui::SceneMode::GalleryBrowse || (g->ar && g->ar->making());   // (Up and Down are its corners')
    if (m.stats_open) {
        const auto r = kestrel_ui::View::stats_picture(g->c.width, g->c.height);
        s.picture = {int(std::lround(r.x - r.w * 0.5f)), int(std::lround(r.y - r.h * 0.5f)), int(std::lround(r.w)), int(std::lround(r.h))};
    }
    s.wants_still = g->strip_open() && !m.backend.live_picture && m.backend.media.video_fresh(monotonic_us());
    s.armed = g->controller.arm_state(monotonic_us());
    s.hud_shown = g->show_hud && !g->shared;
    s.rec_source_screen = g->rec_source_screen;
    s.rec_on_arm = m.rec_on_arm;
    s.rec_indicator = m.rec_indicator;
    s.quiet_craft_battery = !g->sounds(kestrel_ui::kBeepCraftBattery);
    s.quiet_pairing = !g->sounds(kestrel_ui::kBeepPairing);
    s.quiet_recording = !g->sounds(kestrel_ui::kBeepRecording);
    return s;
}

const char* kg_goggles_version(void) {
    static const std::string v = std::string(kestrel_gnd_version) + " (" + kestrel_gnd_git_hash + ")";
    return v.c_str();
}

}  // extern "C"
