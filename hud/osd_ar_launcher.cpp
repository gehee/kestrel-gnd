// AR's strip and panel (ui/ar_launcher.hpp) on this receiver: what they say - for each game what
// the quad still lacks, before it is chosen, the best so far, what is set, how the quad knows where
// it is - and both painted. They are laid out in ui/ar_launcher.cpp; their keys are the model's.
#include "ar/calib.hpp"
#include "ar/ceiling.hpp"
#include "ar/session.hpp"
#include "ar/status.hpp"
#include "hud/osd_detail.hpp"
#include "hud/settings.hpp"
#include "region/zones.hpp"
#include "ui/canopy.hpp"
#include "ui/hud_theme.hpp"

namespace {
using kestrel_ui::ArLauncher;
using State = ArLauncher::State;
constexpr int kGameOf[ArLauncher::kCards] = { 0, 2, 1, 3, 4, 5, 6, 7, 8, -1 };   // a card's game, as ar_play numbers them

struct Pill { std::string text; State state; };
Pill pill_of(ar::Need n, int sats) {
    switch (n) {
    case ar::Need::kAirUnit:    return { "UPDATE THE AIR UNIT", State::Missing };
    case ar::Need::kBetaflight: return { "NEEDS BETAFLIGHT", State::Missing };
    case ar::Need::kFc:         return { "NO FLIGHT CONTROLLER DATA", State::Missing };
    case ar::Need::kAcc:        return { "NEEDS AN ACCELEROMETER", State::Missing };
    case ar::Need::kGps:        return { "NEEDS GPS", State::Missing };
    case ar::Need::kBaro:       return { "NEEDS A BAROMETER", State::Missing };
    case ar::Need::kGpsSlow:    return { "GPS UNDER 5 HZ", State::Missing };
    case ar::Need::kSats:       return { "WAITING FOR GPS: " + std::to_string(sats), State::Soon };
    case ar::Need::kStill:      return { "LEAVE STILL 2 S, THEN ARM", State::Soon };
    case ar::Need::kLost:       return { "LOST TRACK: LAND, ARM AGAIN", State::Missing };
    default:                    return { "READY", State::Ready };
    }
}

struct Step { int value; std::string label; };
// A tile that OK steps on through these, round again after the last.
void steps(ArLauncher::Tile* t, int now, const std::vector<Step>& all) {
    t->value = std::to_string(now);   // (set by hand in the file)
    t->next = all[0].value;
    for (size_t i = 0; i < all.size(); i++)
        if (all[i].value == now) {
            t->value = all[i].label;
            t->next = all[(i + 1) % all.size()].value;
        }
    t->on = now != 0;
}
void on_off(ArLauncher::Tile* t, bool on) { steps(t, on ? 1 : 0, { { 0, "OFF" }, { 1, "ON" } }); t->on = on; }
}  // namespace

// Under osd_mutex, five times a second while AR is on, and at each key.
void OSD::ar_launcher_fill(ArLauncher* out) {
    if (test_launcher_) { *out = *test_launcher_; return; }
    ArLauncher a = kestrel_ui::ar_launcher_base();
    const int which = ar_gates_ ? 0 : ar_game_ ? ar_game_ : -1;
    for (int i = 0; i < ArLauncher::kCards; i++) if (kGameOf[i] == which) a.chosen = i;
    a.on = ar_power_;
    a.armed = arm_seen_ == 1;
    a.making = ar_power_ && ar_area_ == 2;

    const uint64_t now = get_time_us();
    const bool linked = osd_vars.radio_link.state == gnd::kLinkUp;
    if (!linked) arl_link_us_ = 0;
    else if (!arl_link_us_) arl_link_us_ = now;
    const ArNow s = ar_now(osd_vars.radio_link.peer_mac);

    // What is known of the quad, as draw_ar has it (hud/osd_ar.cpp).
    uint64_t us[MspOsd::kTelemGroups];
    const MspTelemState m = msp_osd.polled(us);
    const air::UnitState& u = air_unit_;
    const std::string model = u.info.get("model");
    ar::Facts k;
    k.unit_takes_ar = u.takes_ar;
    k.unit_known = u.takes_ar || ((u.info.kestrel || u.stock) && linked && now - arl_link_us_ > 5000000);   // (it says so a moment after the link)
    ar_fc_facts(m, us, now, &k);
    k.gps_period_s = s.quad.gps ? s.quad.gps_period_s : 0;
    const int no_gps = settings_.get(hud::setting::ar_no_gps);
    const int fov = settings_.get(hud::setting::ar_fov_deg);
    const bool lens = s.quad.lens || (fov >= 60 && fov <= 200) || ar::known_lens(model) > 0;
    // Just opened, or just linked: the flight controller is only now being asked.
    const bool asking = now - std::max(arl_open_us_, arl_link_us_) < 4000000;
    int trouble = 0;   // what is wrong with what is on (ArStrip)
    bool by_picture = false;
    ar::Need need = ar::need_of(k);   // (of the game that is on, below)

    for (int i = 0; i < ArLauncher::kCards; i++) {
        auto& c = a.cards[size_t(i)];
        const int game = kGameOf[i];
        if (game < 0) continue;
        if (game == which) c.best = s.best;
        Pill p;
        if (analog_on()) p = { "NOT ON ANALOG", State::Missing };
        else if (!linked) p = { "NO QUAD LINKED", State::Missing };
        else {
            ar::Facts f = k;
            const bool plays = ar::Session::plays_by_picture((ar::GameId)game) && ar_area_ != 2;
            f.by_picture = plays && ar::PlaceBy::picture(f, no_gps, plays, ar_room_m_ > 0, ar_gps_fixed_);
            f.word = f.by_picture && game == which ? ar_word_.load() : 0;
            const ar::Need n = ar::need_of(f);
            if (game == which) { need = n; by_picture = f.by_picture; }
            c.off = n == ar::Need::kGps || n == ar::Need::kBaro;   // (not on this quad)
            p = n == ar::Need::kFc && asking ? Pill{ "CHECKING", State::Soon } : pill_of(n, m.sats);
            const bool learned = s.quad.acc_1g > 0 && lens && (f.by_picture || (s.quad.mount && s.quad.gps));
            if (n == ar::Need::kNone && game == 0 && s.recording) p = { "RECORDING A COURSE", State::Soon };
            else if (n == ar::Need::kNone && game == 0 && s.course.empty()) p = { "NEEDS A COURSE", State::Missing };
            else if (n == ar::Need::kNone && !learned) p = { "LEARNS THE QUAD FIRST", State::Soon };
        }
        c.pill = p.text;
        c.state = p.state;
        if (game == which) {
            a.need = p.text == "LEARNS THE QUAD FIRST" ? "LEARNS THE QUAD: FLY AND TURN FOR A MINUTE" : p.text;
            a.need_state = p.state;
        }
    }
    // The strip: for the game that is on, or for the extras alone (they go by the GPS).
    const bool gps_extras = ar_signal_ || ar_home_ || ar_map_ || ar_ceiling_ || ar_ghost_ || ar_rabbit_ || ar_lines_;
    const ar::Need lacks = which >= 0 || gps_extras ? need : ar::Need::kNone;
    if (which < 0 && gps_extras) {
        const Pill p = !linked ? Pill{ "NO QUAD LINKED", State::Missing } : need == ar::Need::kFc && asking ? Pill{ "CHECKING", State::Soon } : pill_of(need, m.sats);
        a.need = p.text;
        a.need_state = p.state;
    }
    if (linked && !asking) trouble = (int)lacks;
    if (!linked || !k.have_sensors) a.place.clear();
    else if (by_picture) a.place = "VISION ONLY";
    else if (ar::no_gps(k)) a.place = which < 0 || ar::Session::plays_by_picture((ar::GameId)which) ? "VISION ONLY" : "NO GPS";
    else a.place = "GPS " + std::to_string(m.sats) + (m.sats == 1 ? " SAT" : " SATS");
    if (a.making) { a.need = "MAKING A PLAY AREA"; a.need_state = State::Soon; }
    a.strip = ar_strip_.update(now, ar_power_ && !analog_on(), linked, a.armed, trouble);
    a.hints = a.making || ar_strip_.hints(now);   // (making one, the buttons are what it is about)
    const bool no_fc = k.variant[0] == 0 && !k.fc_alive;
    a.quad = analog_on() ? "ANALOG RECEIVER" : !linked ? "NO QUAD LINKED"
           : (model.empty() ? std::string("QUAD LINKED") : upper(model)) +
             (no_fc ? "" : !k.have_sensors ? "" : ar::no_gps(k) ? "   \xE2\x80\xA2   NO GPS" : "   \xE2\x80\xA2   " + std::to_string(m.sats) + " SATELLITES");

    const int area = ar_area_;
    const bool asked = ar_area_ask_us_ && now - ar_area_ask_us_ < 4000000;
    const int cc = zones::selected_country();
    const zones::HeightLimit* limit = cc >= 0 ? zones::height_limit(cc) : nullptr;
    const std::string by_country = cc < 0 ? "NO COUNTRY SET" : limit && limit->metres > 0 ? "BY COUNTRY: " + std::to_string(limit->metres) + " M" : "COUNTRY NOT KNOWN";
    const bool gps_gone = linked && !analog_on() && ar::no_gps(k);
    for (auto& t : a.tiles) {
        if (t.id == "ar_room_m") {
            steps(&t, ar_room_m_, { { 0, "NOT SET" }, { 4, "4 M" }, { 5, "5 M" }, { 6, "6 M" }, { 8, "8 M" }, { 10, "10 M" }, { 15, "15 M" }, { 20, "20 M" }, { 30, "30 M" }, { -1, "OUTDOORS" } });
        } else if (t.id == "ar_courses") {
            t.value = s.recording ? "RECORDING" : s.course.empty() ? "NONE CHOSEN" : upper(s.course);
            t.on = s.recording || !s.course.empty();
        } else if (t.id == "ar_area") {
            t.value = area == 2 ? "OK: FINISH IT" : area ? "MADE HERE" : "NONE HERE";
            t.on = area != 0;
            if (gps_gone && !area) t.note = "NEEDS GPS";
        } else if (t.id == "ar_area_delete") {
            t.value = area == 2 ? "OK: CANCEL IT" : !area ? "NONE HERE" : asked ? "" : "OK TWICE";
            if (asked && area && area != 2) t.note = "OK AGAIN: GONE";
            t.off = area == 0;
        } else if (t.id == "ar_ceiling_m") {
            steps(&t, ar_ceiling_m_, { { 0, by_country }, { 30, "30 M" }, { 40, "40 M" }, { 50, "50 M" }, { 60, "60 M" }, { 80, "80 M" },
                                       { 90, "90 M" }, { 100, "100 M" }, { 120, "120 M" }, { 150, "150 M" } });
            t.on = false;
            t.off = !ar_ceiling_;
        } else if (t.id == "ar_air_race_level") {
            steps(&t, ar_race_level_, { { 0, "EASY" }, { 1, "MEDIUM" }, { 2, "HARD" } });
            t.off = which != (int)ar::GameId::kAirRace;
            t.on = !t.off;
        } else if (t.id == "ar_gyro") {
            steps(&t, ar_gyro_, { { 0, "AUTO" }, { 1, "CAMERA" }, { 2, "BETAFLIGHT" } });
            const int by = linked && !analog_on() ? s.turns_by : 0;   // (while AR draws)
            if (ar_gyro_ == 0 && by) t.value = by == 2 ? "AUTO: BETAFLIGHT" : "AUTO: CAMERA";
            else if (ar_gyro_ == 1 && by == 2) t.note = "HAS NONE";
            else if (ar_gyro_ == 2 && by == 1) t.note = "NOT SENT";
        } else if (t.id == "ar_style") {
            steps(&t, ar_style_, { { 0, "NEON" }, { 1, "LOW POLY" } });
        } else if (t.id == "ar_ghost") {
            on_off(&t, ar_ghost_);
            if (s.course.empty()) t.note = "NEEDS A COURSE"; else if (!s.lap) t.note = "FLY A LAP FIRST";
        } else if (t.id == "ar_rabbit") {
            steps(&t, ar_rabbit_, { { 0, "OFF" }, { 1, "1 %" }, { 2, "2 %" }, { 3, "3 %" }, { 5, "5 %" }, { 10, "10 %" } });
            if (s.course.empty()) t.note = "NEEDS A COURSE"; else if (!s.lap) t.note = "FLY A LAP FIRST";
        } else if (t.id == "ar_lines") {
            steps(&t, ar_lines_, { { 0, "OFF" }, { 1, "LAST ONE" }, { 3, "LAST 3" } });
            if (gps_gone) t.note = "NEEDS GPS"; else if (!s.flown) t.note = "FLY FIRST";
        } else if (t.id == "ar_signal") { on_off(&t, ar_signal_); if (gps_gone) t.note = "NEEDS GPS"; }
        else if (t.id == "ar_home") { on_off(&t, ar_home_); if (gps_gone) t.note = "NEEDS GPS"; }
        else if (t.id == "ar_map") on_off(&t, ar_map_);
        else if (t.id == "ar_ceiling") {
            on_off(&t, ar_ceiling_);
            if (!ar_ceiling_m_ && !(limit && limit->metres > 0)) t.note = "NO HEIGHT KNOWN";
        }
    }
    // Of no use on a quad without a GPS; one that is on can still be turned off.
    if (gps_gone)
        for (auto& t : a.tiles)
            for (const char* id : { "ar_courses", "ar_area", "ar_ghost", "ar_rabbit", "ar_lines", "ar_signal", "ar_home", "ar_map", "ar_ceiling" })
                if (t.id == id) { t.note = "NEEDS GPS"; t.off = !t.on; }
    if (arl_said_us_ && now - arl_said_us_ < 6000000) a.said = arl_said_;
    *out = std::move(a);
}

// Under osd_mutex, each frame.
void OSD::ar_strip_tick(uint64_t now) {
    if (test_launcher_) { ui_.backend.ar = *test_launcher_; return; }
    if (!ar_power_) { ui_.backend.ar.on = ui_.backend.ar.strip = false; return; }
    if (now - ar_strip_us_ < 200000) return;
    ar_strip_us_ = now;
    ar_launcher_fill(&ui_.backend.ar);
}

// Over the HUD and the menu: the strip, the panel, and AR Courses' page over that.
void OSD::draw_ar_panel(Frame& f) {
    // The strip's outline is the blades' rails' colour, and turns with them (hud/hud_canopy.cpp): the
    // same arm state, seen the same frame, over the same time. Going unknown and back is no change.
    const uint64_t now = get_time_us();
    const int arm = msp_osd.get_telem().arm;
    if (arm != arl_arm_) {
        if (arl_arm_ == -2) arl_arm_us_ = 0;
        else if ((arm == 1) != (arl_arm_ == 1)) arl_arm_us_ = now;
        arl_arm_ = arm;
    }
    if (ui_strip_ <= 0.003f && ui_arl_ <= 0.003f && ui_arp_ <= 0.003f) return;
    pthread_mutex_lock(&osd_mutex);
    const ArLauncher a = ui_.backend.ar;
    const int focus = ui_.launcher_focus;
    pthread_mutex_unlock(&osd_mutex);
    int x, y, w, h;
    dev->picture_rect(f.screen_w, f.screen_h, x, y, w, h);
    px_begin_xf(f.screen_w, f.screen_h, PxXf(), 1.0f);
    auto ease = [](float t) { return t * t * (3.0f - 2.0f * t); };
    const float turned = arl_arm_us_ ? std::min(1.0f, float(now - arl_arm_us_) / canopy::kArmWipeUs) : 1.0f;
    if (turned < 1.0f && ui_strip_ > 0.003f) signal_render(prof::kWakeAnim);
    kestrel_ui::ArRise rise;
    rise.strip = ease(ui_strip_);
    rise.hints = ease(ui_hints_);
    rise.panel = ease(ui_arl_);
    rise.armed = arm == 1 ? turned : 1.0f - turned;
    const auto page = kestrel_ui::ar_panel_page(a, focus, rise, (float)x, (float)y, (float)w, (float)h, osd_vars.ui_scale,
                                                kestrel_ui::ar_strip_end((float)w, (float)h, osd_vars.ui_scale, f.edges), hud_theme_current(),
                                                [this](const std::string& s, float px) { return px_text_w(s.c_str(), px); });
    for (const auto& o : page) switch (o.kind) {
        case kestrel_ui::PageOp::Fill:  px_fill(o.x, o.y, o.w, o.h, o.rgb, o.alpha); break;
        case kestrel_ui::PageOp::Frame: px_frame(o.x, o.y, o.w, o.h, o.size, o.rgb, o.alpha); break;
        case kestrel_ui::PageOp::Slab: {
            const float q[8] = {o.x, o.y, o.x + o.w, o.y, o.x + o.w + o.size, o.y + o.h, o.x - o.size, o.y + o.h};
            px_quad(q, o.rgb, o.alpha);
            break;
        }
        case kestrel_ui::PageOp::Line:  px_line(o.x, o.y, o.w, o.h, o.size, o.rgb, o.alpha); break;
        case kestrel_ui::PageOp::Text:  px_text(o.text.c_str(), o.x, o.y, o.size, o.align, o.rgb, o.alpha); break;
    }
    px_flush();
    if (ui_arp_ > 0.003f) draw_ar_page(f.screen_w, f.screen_h, (float)x, (float)y, (float)w, (float)h, ui_arp_);
}
