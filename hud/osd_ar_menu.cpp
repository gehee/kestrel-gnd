// The AR rows of the HUD tab (ui/menu_rows.cpp): what each is set to, and what setting one
// does. AR Gates and the games (ar/games) are one at a time - each puts up what the quad is to
// fly to - and the others go with any of them, or alone. What they draw: hud/osd_ar.cpp.
#include "ar/ceiling.hpp"
#include "ar/games.hpp"
#include "hud/osd_detail.hpp"
#include "hud/settings.hpp"
#include "region/zones.hpp"

namespace {
const Setting<bool>* const kGames[] = { &hud::setting::ar_gates, &hud::setting::ar_popup, &hud::setting::ar_runner,
                                        &hud::setting::ar_coins, &hud::setting::ar_tower };
static_assert((int)ar::GameId::kPopup == 1 && (int)ar::GameId::kRunner == 2 && (int)ar::GameId::kCoins == 3 && (int)ar::GameId::kTower == 4);
constexpr int kPlay = 5;
}  // namespace

void OSD::ar_load() {
    ar_gates_ = settings_.get(hud::setting::ar_gates);
    ar_game_ = 0;
    for (int i = 1; i < kPlay && !ar_gates_ && !ar_game_; i++)   // (more than one, by hand in the file: the first)
        if (settings_.get(*kGames[i])) ar_game_ = i;
    ar_signal_ = settings_.get(hud::setting::ar_signal);
    ar_home_ = settings_.get(hud::setting::ar_home);
    ar_ghost_ = settings_.get(hud::setting::ar_ghost);
    ar_rabbit_ = std::clamp(settings_.get(hud::setting::ar_rabbit), 0, 25);
    ar_map_ = settings_.get(hud::setting::ar_map);
    ar_ceiling_ = settings_.get(hud::setting::ar_ceiling);
    ar_ceiling_m_ = std::clamp(settings_.get(hud::setting::ar_ceiling_m), 0, 500);
    ar_indoor_ = settings_.get(hud::setting::ar_indoor);
    ar_room_m_ = std::clamp(settings_.get(hud::setting::ar_room_m), 0, 100);
}

void OSD::ar_play(int which) {
    ar_gates_ = which == 0;
    ar_game_ = which;
    for (int i = 0; i < kPlay; i++)
        if (settings_.get(*kGames[i]) != (i == which)) settings_.set(*kGames[i], i == which);
}

void OSD::ar_stop(int which) {
    if (which == 0) ar_gates_ = false;
    else if (ar_game_ == which) ar_game_ = 0;
    settings_.set(*kGames[which], false);
}

void OSD::ar_controls(kestrel_ui::BackendState& b) {
    using kestrel_ui::ReceiverControl;
    struct Choice { int value; std::string label; };
    auto setting = [&](const char* id, int value, std::initializer_list<Choice> choices) {
        ReceiverControl& c = b.controls[id];
        c = {};
        c.known = c.enabled = c.live = true;
        c.value = value;
        for (const Choice& x : choices) {
            c.choices.push_back({ x.value, x.label });
            if (x.value == value) c.text = x.label;
        }
        if (c.text.empty()) {   // (set by hand in the file)
            c.text = std::to_string(value);
            c.choices.push_back({ value, c.text });
        }
    };
    auto on_off = [&](const char* id, bool on) { setting(id, on ? 1 : 0, {{0, "OFF"}, {1, "ON"}}); };
    on_off("ar_gates", ar_gates_);
    static const char* const kIds[] = { "ar_popup", "ar_runner", "ar_coins", "ar_tower" };
    for (int i = 0; i < 4; i++) on_off(kIds[i], ar_game_ == i + 1);
    on_off("ar_indoor", ar_indoor_);
    setting("ar_room_m", ar_room_m_, {{0, "NOT SET"}, {4, "4 M"}, {5, "5 M"}, {6, "6 M"}, {8, "8 M"}, {10, "10 M"}, {15, "15 M"}, {20, "20 M"}, {30, "30 M"}});
    on_off("ar_signal", ar_signal_);
    on_off("ar_home", ar_home_);
    on_off("ar_ghost", ar_ghost_);
    setting("ar_rabbit", ar_rabbit_, {{0, "OFF"}, {1, "1 % FASTER"}, {2, "2 % FASTER"}, {3, "3 % FASTER"}, {5, "5 % FASTER"}, {10, "10 % FASTER"}});
    on_off("ar_map", ar_map_);
    on_off("ar_ceiling", ar_ceiling_);
    const int c = zones::selected_country();
    const zones::HeightLimit* l = c >= 0 ? zones::height_limit(c) : nullptr;
    const std::string here = c < 0 ? "BY COUNTRY: NONE SET" : l && l->metres > 0 ? "BY COUNTRY: " + std::to_string(l->metres) + " M" : "BY COUNTRY: NOT KNOWN";
    setting("ar_ceiling_m", ar_ceiling_m_, {{0, here}, {30, "30 M"}, {40, "40 M"}, {50, "50 M"}, {60, "60 M"}, {80, "80 M"}, {90, "90 M"},
                                            {100, "100 M"}, {120, "120 M"}, {150, "150 M"}});
}

bool OSD::ar_apply(const std::string& id, int value) {
    if (id == "ar_area") {
        if (ar_area_ != 2) ar_leave_menu_ = ar_command("area new");
        else ar_leave_menu_ = ar_command("area done");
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
    auto game = [&](int which) { if (on) ar_play(which); else ar_stop(which); return true; };
    auto flag = [&](bool* now, const Setting<bool>& s) { *now = on; settings_.set(s, on); return true; };
    if (id == "ar_gates") return game(0);
    if (id == "ar_popup") return game(1);
    if (id == "ar_runner") return game(2);
    if (id == "ar_coins") return game(3);
    if (id == "ar_tower") return game(4);
    if (id == "ar_indoor") return flag(&ar_indoor_, hud::setting::ar_indoor);
    if (id == "ar_room_m") { ar_room_m_ = value; settings_.set(hud::setting::ar_room_m, value); return true; }
    if (id == "ar_signal") return flag(&ar_signal_, hud::setting::ar_signal);
    if (id == "ar_home") return flag(&ar_home_, hud::setting::ar_home);
    if (id == "ar_ghost") return flag(&ar_ghost_, hud::setting::ar_ghost);
    if (id == "ar_map") return flag(&ar_map_, hud::setting::ar_map);
    if (id == "ar_ceiling") return flag(&ar_ceiling_, hud::setting::ar_ceiling);
    if (id == "ar_rabbit") { ar_rabbit_ = value; settings_.set(hud::setting::ar_rabbit, value); return true; }
    if (id == "ar_ceiling_m") { ar_ceiling_m_ = value; settings_.set(hud::setting::ar_ceiling_m, value); return true; }
    return false;
}
