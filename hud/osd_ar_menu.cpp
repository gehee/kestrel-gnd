// What AR's panel sets (ui/ar_launcher.hpp, hud/osd_ar_launcher.cpp), and what setting it does. AR Gates and the games (ar/games) are one at a time - each puts up what the quad is to
// fly to - and the others go with any of them, or alone. What they draw: hud/osd_ar.cpp.
#include "ar/games.hpp"
#include "ar/ghost_lines.hpp"
#include "hud/osd_detail.hpp"
#include "hud/settings.hpp"
#include "motion/tricks.hpp"

namespace {
const Setting<bool>* const kGames[] = { &hud::setting::ar_gates, &hud::setting::ar_popup, &hud::setting::ar_runner,
                                        &hud::setting::ar_coins, &hud::setting::ar_tower, &hud::setting::ar_air_race, &hud::setting::ar_bando,
                                        &hud::setting::ar_snake, &hud::setting::ar_sky_rock };
static_assert((int)ar::GameId::kPopup == 1 && (int)ar::GameId::kRunner == 2 && (int)ar::GameId::kCoins == 3 && (int)ar::GameId::kTower == 4 && (int)ar::GameId::kAirRace == 5 &&
              (int)ar::GameId::kBando == 6 && (int)ar::GameId::kSnake == 7 && (int)ar::GameId::kSkyRock == 8);
constexpr int kPlay = 9;
constexpr int kPlayground = (int)ar::GameId::kTower;   // its trick box has the tricks read, whatever HUD > Trick Score says
}  // namespace

void OSD::ar_load() {
    ar_gates_ = settings_.get(hud::setting::ar_gates);
    ar_game_ = 0;
    ar_power_ = settings_.get(hud::setting::ar_on);
    for (int i = 1; i < kPlay && !ar_gates_ && !ar_game_; i++)   // (more than one, by hand in the file: the first)
        if (settings_.get(*kGames[i])) ar_game_ = i;
    ar_signal_ = settings_.get(hud::setting::ar_signal);
    ar_home_ = settings_.get(hud::setting::ar_home);
    ar_ghost_ = settings_.get(hud::setting::ar_ghost);
    ar_rabbit_ = std::clamp(settings_.get(hud::setting::ar_rabbit), 0, 25);
    ar_lines_ = std::clamp(settings_.get(hud::setting::ar_lines), 0, ar::GhostLines::kFlights);
    ar_map_ = settings_.get(hud::setting::ar_map);
    ar_ceiling_ = settings_.get(hud::setting::ar_ceiling);
    ar_ceiling_m_ = std::clamp(settings_.get(hud::setting::ar_ceiling_m), 0, 500);
    ar_race_level_ = std::clamp(settings_.get(hud::setting::ar_air_race_level), 0, 2);
    ar_gyro_ = std::clamp(settings_.get(hud::setting::ar_gyro), 0, 2);
    ar_style_ = std::clamp(settings_.get(hud::setting::ar_style), 0, 1);
    ar_indoor_ = false;   // Indoor Mode is not offered yet (it drifts by metres): a setting kept from a test build counts for nothing
    ar_room_m_ = std::clamp(settings_.get(hud::setting::ar_room_m), 0, 100);
    if (ar_power_) { motion::Tricks::get().set_wanted(ar_game_ == kPlayground); return; }
    motion::Tricks::get().set_wanted(false);
    ar_gates_ = ar_signal_ = ar_home_ = ar_ghost_ = ar_map_ = ar_ceiling_ = ar_indoor_ = false;
    ar_game_ = ar_rabbit_ = ar_lines_ = 0;
}

// Up and Down on the live picture: all of it, as it was last chosen.
void OSD::ar_switch(bool on) {
    ar_strip_.asked(get_time_us());
    if (on == ar_power_) return;   // (Up with the strip out of the picture: only shown)
    if (settings_.get(hud::setting::ar_on) != on) settings_.set(hud::setting::ar_on, on);
    ar_load();
    arl_open_us_ = get_time_us();   // (the flight controller is only now being asked)
    printf("ar: %s\n", on ? "on" : "off");
}

void OSD::ar_play(int which) {
    ar_gates_ = which == 0;
    ar_game_ = which;
    motion::Tricks::get().set_wanted(which == kPlayground);   // (its trick box)
    for (int i = 0; i < kPlay; i++)
        if (settings_.get(*kGames[i]) != (i == which)) settings_.set(*kGames[i], i == which);
}

void OSD::ar_stop(int which) {
    if (which == 0) ar_gates_ = false;
    else if (ar_game_ == which) ar_game_ = 0;
    if (which == kPlayground) motion::Tricks::get().set_wanted(false);
    settings_.set(*kGames[which], false);
}

void OSD::ar_controls(kestrel_ui::BackendState& b) { ar_launcher_fill(&b.ar); }

bool OSD::ar_apply(const std::string& id, int value) {
    if (id == "ar_area") {
        ar_leave_menu_ = ar_command(ar_area_ != 2 ? "area new" : "area done");
        std::lock_guard<std::mutex> l(ar_mu_);
        arl_said_ = ar_reply_;
        arl_said_us_ = ar_leave_menu_ ? 0 : get_time_us();   // (the page stays, and says why)
        return true;
    }
    if (id == "ar_area_delete") {
        const uint64_t now = get_time_us();
        if (ar_area_ == 2) ar_leave_menu_ = ar_command("area cancel");
        else if (ar_area_ask_us_ && now - ar_area_ask_us_ < 4000000) {
            ar_area_ask_us_ = 0;
            ar_command("area delete");
        } else ar_area_ask_us_ = now;
        return true;
    }
    const bool on = value != 0;
    if (id == "ar_on") { ar_switch(on); return true; }
    auto game = [&](int which) { if (on) ar_play(which); else ar_stop(which); return true; };
    auto flag = [&](bool* now, const Setting<bool>& s) { *now = on; settings_.set(s, on); return true; };
    if (id == "ar_none") {   // no game
        if (ar_gates_) ar_stop(0);
        if (ar_game_) ar_stop(ar_game_);
        return true;
    }
    if (id == "ar_gates") return game(0);
    if (id == "ar_popup") return game(1);
    if (id == "ar_runner") return game(2);
    if (id == "ar_coins") return game(3);
    if (id == "ar_tower") return game(4);
    if (id == "ar_air_race") return game(5);
    if (id == "ar_bando") return game(6);
    if (id == "ar_snake") return game(7);
    if (id == "ar_sky_rock") return game(8);
    if (id == "ar_air_race_level") { ar_race_level_ = std::clamp(value, 0, 2); settings_.set(hud::setting::ar_air_race_level, ar_race_level_); return true; }
    if (id == "ar_gyro") { ar_gyro_ = value; settings_.set(hud::setting::ar_gyro, value); return true; }
    if (id == "ar_style") { ar_style_ = std::clamp(value, 0, 1); settings_.set(hud::setting::ar_style, ar_style_); return true; }
    if (id == "ar_signal") return flag(&ar_signal_, hud::setting::ar_signal);
    if (id == "ar_home") return flag(&ar_home_, hud::setting::ar_home);
    if (id == "ar_ghost") return flag(&ar_ghost_, hud::setting::ar_ghost);
    if (id == "ar_map") return flag(&ar_map_, hud::setting::ar_map);
    if (id == "ar_ceiling") return flag(&ar_ceiling_, hud::setting::ar_ceiling);
    if (id == "ar_rabbit") { ar_rabbit_ = value; settings_.set(hud::setting::ar_rabbit, value); return true; }
    if (id == "ar_lines") { ar_lines_ = value; settings_.set(hud::setting::ar_lines, value); return true; }
    if (id == "ar_ceiling_m") { ar_ceiling_m_ = value; settings_.set(hud::setting::ar_ceiling_m, value); return true; }
    return false;
}
