// What AR's panel sets (ui/ar_launcher.hpp, hud/osd_ar_launcher.cpp), and what setting it does. AR Gates and the games (ar/games) are one at a time - each puts up what the quad is to
// fly to - and the others go with any of them, or alone. What they draw: hud/osd_ar.cpp.
#include "ar/games.hpp"
#include "ar/ghost_lines.hpp"
#include "ar/session.hpp"
#include "armod/saves.hpp"
#include "dvr/dvr_library.hpp"
#include "dvr/usb_storage.hpp"
#include "hud/ar_view.hpp"
#include "hud/osd_detail.hpp"
#include "hud/settings.hpp"
#include "sound/game_sound.hpp"
#include "motion/tricks.hpp"

namespace {
const Setting<bool>* const kGames[] = { &hud::setting::ar_gates, &hud::setting::ar_popup, nullptr,   // (2 was a game that is gone)
                                        &hud::setting::ar_coins, &hud::setting::ar_tower, &hud::setting::ar_air_race, &hud::setting::ar_bando,
                                        &hud::setting::ar_snake, &hud::setting::ar_sky_rock, &hud::setting::ar_lockdown };
static_assert((int)ar::GameId::kPopup == 1 && (int)ar::GameId::kCoins == 3 && (int)ar::GameId::kTower == 4 && (int)ar::GameId::kAirRace == 5 &&
              (int)ar::GameId::kBando == 6 && (int)ar::GameId::kSnake == 7 && (int)ar::GameId::kSkyRock == 8 && (int)ar::GameId::kLockdown == 9);
constexpr int kPlay = 10;   // AR Gates and the games, Worlds as one of them: each a setting of its own
constexpr int kModSlot = armod::Library::kModSlot;   // a mod the pilot put on: by its id (ar_mod)
constexpr int kPlayground = (int)ar::GameId::kTower;   // its trick box has the tricks read, whatever HUD > Trick Score says
}  // namespace

std::string OSD::ar_card_mods_dir() const {
    const std::string dir = dvr_lib::dir();
    return dvr_lib::mounted(dir) && !dvr::usb_storage::card_away() ? dir + "/" + hud::setting::kModsOnCard : std::string();
}

// The mods that came with the goggles, and the pilot's: in fpvos/mods on the SD card, where they are
// kept, and in the goggles' own memory (mods_dir), where one is put only while there is no card
// to write on. Those are moved to the card as soon as there is one: what is in the goggles' memory
// goes with an update of fpvOS. The ones an older fpvOS kept (ar-mods on the card, ar_mods in the
// goggles) are taken over first; until that can be done (no card to write on) they are read where they are.
void OSD::ar_mods_load() {
    const std::string own = settings_.get(hud::setting::mods_dir), card = ar_card_mods_dir();
    const std::string card_before = dvr_lib::dir() + "/" + hud::setting::kModsOnCardBefore;
    if (msp_osd.get_telem().arm != 1) {
        int taken = armod::adopt_mods(hud::setting::kModsDirBefore, own);
        if (!card.empty()) taken += armod::adopt_mods(card_before, card);
        if (taken) printf("mods: %d taken over from where an older fpvOS kept them\n", taken);
    }
    if (!card.empty() && msp_osd.get_telem().arm != 1) {
        const int moved = armod::move_mods(own, card);
        if (moved) printf("mods: %d moved to the SD card (%s)\n", moved, card.c_str());
    }
    // (first: a game's source says which place its saves are from. In flight they stay where they are, or the game that
    // is flown would begin again)
    if (msp_osd.get_telem().arm != 1 || !armod::Saves::instance().place())
        armod::Saves::instance().keep_in(card.empty() ? hud::setting::kModSavesDir : dvr_lib::dir() + "/" + hud::setting::kModSavesOnCard);
    auto all = std::make_shared<armod::Library>();
    all->load_builtin();
    all->read_programs(own + "/.programs");
    sound::GameSound::instance().defaults(armod::default_sounds());
    all->scan(dvr_lib::dir() + "/" + hud::setting::kModsOnCard);
    all->scan(own);
    all->scan(card_before, armod::VmLimits(), true);
    all->scan(hud::setting::kModsDirBefore, armod::VmLimits(), true);
    for (const armod::Mod& m : all->mods()) if (m.ok() && m.game()) armod::Saves::instance().load(m.id);
    int n = 0, bad = 0;
    for (const armod::Mod& m : all->mods()) {
        n++;
        if (m.ok()) continue;
        bad++;
        printf("mods: %s: %s (%s)\n", m.id.c_str(), m.problem.c_str(), m.detail.c_str());
    }
    printf("mods: %d, %d of them not for use\n", n, bad);
    {
        std::lock_guard<std::mutex> l(ar_mods_mu_);
        ar_mods_ = std::move(all);
    }
    ar_options_take();   // (another mod, other options)
}

void OSD::ar_options_home() {
    const std::string dir = dvr_lib::dir();
    const auto mods = ar_mods();
    if (mods) ar_options_.keep_in(ar_card_mods_dir().empty() ? std::string() : dir + "/" + hud::setting::kModSettingsOnCard, *mods);
    ar_maps_.keep_in(ar_card_mods_dir().empty() ? std::string() : dir + "/" + hud::setting::kModContentOnCard, mods);
}

// What is chosen on the games' own pages, as the settings have it now; and whether the game that is on flies
// over the pilot's course.
void OSD::ar_options_take() {
    ar_options_home();
    const auto mods = ar_mods();
    // Read here, and put in the place of the ones before under the lock the HUD's thread copies them
    // under (ar_choice): that thread never walks a list this one is letting go of. The ones before
    // are let go of after the lock, at the end of this.
    ArGameOptions::Values now = mods ? ar_options_.all(*mods) : ArGameOptions::Values();
    {
        std::lock_guard<std::mutex> l(ar_mods_mu_);
        ar_opts_.swap(now);
    }
    const ArChoice c = ar_choice();
    ar_style_ = c.style();
    ar_courses_on_ = c.courses();
}

// An option of the game that is on, from its page: kept at once. Not in the air, where the game
// would start over under the pilot (the panel is closed then: this is for whatever else asks).
bool OSD::ar_option_apply(const std::string& id, int value) {
    if (arm_seen_ == 1) return true;
    const ArChoice c = ar_choice();
    const armod::Mod* m = c.mod_on();
    if (!m || !m->pkg) return true;
    ar_options_home();
    if (id.compare(0, 4, "map.") == 0) {   // one of the pilot's maps for it, from 1; 0: none
        const auto all = ar_maps_.all();
        const ArMaps::Kind* k = ArMaps::of(all.get(), m->id, id.substr(4));
        if (!k || value < 0 || value > (int)k->maps.size()) return true;
        const std::string why = ar_maps_.choose(m->id, id.substr(4), value ? k->maps[(size_t)value - 1].id : std::string());
        printf("ar: %s: %s map %d%s%s\n", m->id.c_str(), id.c_str() + 4, value, why.empty() ? "" : ": ", why.c_str());
        return true;
    }
    if (id == "opt.defaults") {
        if (ar_options_.defaults(m->pkg->m)) printf("ar: %s: its options as it came\n", m->id.c_str());
    } else if (const armod::Manifest::Setting* s = m->pkg->m.setting(id.substr(4))) {
        if (ar_options_.set(m->id, *s, value)) printf("ar: %s: %s %s\n", m->id.c_str(), s->id.c_str(), s->says(value).c_str());
    }
    ar_options_take();
    return true;
}

bool OSD::ar_by_picture(int game) const {
    if (game != kModSlot) return ar::Session::plays_by_picture((ar::GameId)game);
    const auto src = ar_mods()->source(kModSlot, ar_mod());
    return src && src->by_picture;
}

namespace {
// The trick box's moves are read for the playground, and for a mod that asks for them ("uses": ["tricks"]).
bool wants_tricks(const armod::Library& mods, int game, const std::string& mod) {
    if (game == kPlayground) return true;
    const armod::Mod* m = game == kModSlot ? mods.find(mod) : mods.slot(game);
    return m && m->source && m->pkg->m.wants("tricks");
}
}  // namespace

void OSD::ar_load() {
    ar_options_home();
    // Sky Canyon was a game of its own: if that was on, Worlds is, with its canyon.
    if (settings_.get(hud::setting::ar_canyon)) {
        settings_.set(hud::setting::ar_canyon, false);
        const auto mods = ar_mods();
        const armod::Mod* m = mods->find("worlds");
        const armod::Manifest::Setting* o = m && m->pkg ? m->pkg->m.setting("world") : nullptr;
        bool other = false;   // (more than one, by hand in the file: the other)
        for (const Setting<bool>* g : kGames) other |= g && settings_.get(*g);
        if (o && !other) {
            ar_options_.set(m->id, *o, 1);
            settings_.set(hud::setting::ar_sky_rock, true);
            printf("ar: Sky Canyon is a world of Worlds now\n");
        }
    }
    ar_gates_ = settings_.get(hud::setting::ar_gates);
    ar_game_ = 0;
    ar_mod_set("");
    ar_power_ = settings_.get(hud::setting::ar_on);
    for (int i = 1; i < kPlay && !ar_gates_ && !ar_game_; i++)   // (more than one, by hand in the file: the first)
        if (kGames[i] && settings_.get(*kGames[i])) ar_game_ = i;
    if (!ar_gates_ && !ar_game_) {
        const std::string id = settings_.get(hud::setting::ar_mod);
        if (!id.empty() && ar_mods()->source(kModSlot, id)) { ar_game_ = kModSlot; ar_mod_set(id); }   // (one that is gone: none)
    }
    ar_signal_ = settings_.get(hud::setting::ar_signal);
    ar_home_ = settings_.get(hud::setting::ar_home);
    ar_map_ = settings_.get(hud::setting::ar_map);
    ar_ceiling_ = settings_.get(hud::setting::ar_ceiling);
    ar_ceiling_m_ = std::clamp(settings_.get(hud::setting::ar_ceiling_m), 0, 500);
    ar_sounds_ = std::clamp(settings_.get(hud::setting::ar_sounds), 0, 3);
    sound::GameSound::instance().loud(ar_sounds_);
    ar_gyro_ = std::clamp(settings_.get(hud::setting::ar_gyro), 0, 2);
    ar_room_.load(settings_.get(hud::setting::ar_room_m));
    ar_options_take();
    if (ar_power_) { motion::Tricks::get().set_wanted(wants_tricks(*ar_mods(), ar_game_, ar_mod_)); return; }
    motion::Tricks::get().set_wanted(false);
    ar_gates_ = ar_signal_ = ar_home_ = ar_map_ = ar_ceiling_ = ar_courses_on_ = false;
    ar_game_ = 0;
    ar_mod_set("");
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
    ar_mod_set("");
    motion::Tricks::get().set_wanted(wants_tricks(*ar_mods(), which, ar_mod_));   // (its trick box)
    for (int i = 0; i < kPlay; i++)
        if (kGames[i] && settings_.get(*kGames[i]) != (i == which)) settings_.set(*kGames[i], i == which);
    if (!settings_.get(hud::setting::ar_mod).empty()) settings_.set(hud::setting::ar_mod, std::string());
    ar_options_take();
}

// One of the pilot's own, by its id: the games that came with the goggles off.
void OSD::ar_play_mod(const std::string& id) {
    if (!ar_mods()->source(kModSlot, id)) return;
    ar_gates_ = false;
    ar_game_ = kModSlot;
    ar_mod_set(id);
    motion::Tricks::get().set_wanted(wants_tricks(*ar_mods(), kModSlot, id));
    for (int i = 0; i < kPlay; i++)
        if (kGames[i] && settings_.get(*kGames[i])) settings_.set(*kGames[i], false);
    settings_.set(hud::setting::ar_mod, id);
    ar_options_take();
}

void OSD::ar_stop(int which) {
    if (which == 0) ar_gates_ = false;
    else if (ar_game_ == which) ar_game_ = 0;
    if (ar_game_ == 0) motion::Tricks::get().set_wanted(false);
    if (which == kModSlot) {
        ar_mod_set("");
        settings_.set(hud::setting::ar_mod, std::string());
    } else settings_.set(*kGames[which], false);
    ar_options_take();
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
    if (id.compare(0, 4, "opt.") == 0 || id.compare(0, 4, "map.") == 0) return ar_option_apply(id, value);
    if (id.compare(0, 4, "mod:") == 0) {   // one of the pilot's own
        if (on) ar_play_mod(id.substr(4));
        else if (ar_game_ == kModSlot && ar_mod() == id.substr(4)) ar_stop(kModSlot);
        return true;
    }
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
    if (id == "ar_coins") return game(3);
    if (id == "ar_tower") return game(4);
    if (id == "ar_air_race") return game(5);
    if (id == "ar_bando") return game(6);
    if (id == "ar_snake") return game(7);
    if (id == "ar_worlds") return game(kWorlds);
    if (id == "ar_lockdown") return game(9);
    if (id == "ar_room_m") {
        if (ar_room_.choose(value, osd_vars.radio_link.state == gnd::kLinkUp)) settings_.set(hud::setting::ar_room_m, value);
        return true;
    }
    if (id == "ar_sounds") {   // (one of them is heard with it: that is how loud)
        ar_sounds_ = std::clamp(value, 0, 3);
        settings_.set(hud::setting::ar_sounds, ar_sounds_.load());
        sound::GameSound::instance().loud(ar_sounds_);
        if (ar_sounds_ > 0) sound::GameSound::instance().sample();
        return true;
    }
    if (id == "ar_gyro") { ar_gyro_ = value; settings_.set(hud::setting::ar_gyro, value); return true; }
    if (id == "ar_baro") { settings_.set(hud::setting::ar_baro, on); return true; }   // (taken up when not armed)
    if (id == "ar_signal") return flag(&ar_signal_, hud::setting::ar_signal);
    if (id == "ar_home") return flag(&ar_home_, hud::setting::ar_home);
    if (id == "ar_map") return flag(&ar_map_, hud::setting::ar_map);
    if (id == "ar_ceiling") return flag(&ar_ceiling_, hud::setting::ar_ceiling);
    if (id == "ar_ceiling_m") { ar_ceiling_m_ = value; settings_.set(hud::setting::ar_ceiling_m, value); return true; }
    return false;
}
