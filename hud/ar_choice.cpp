// See hud/ar_choice.hpp and hud/ar_view.hpp.
#include "hud/ar_choice.hpp"

#include "ar/calib.hpp"
#include "ar/ceiling.hpp"
#include "ar/session.hpp"
#include "region/zones.hpp"
#include "ui/hud_theme.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>

namespace ar_choice {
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
}  // namespace ar_choice
using namespace ar_choice;

namespace {
std::string upper(std::string s) {
    for (char& c : s) c = (char)std::toupper((unsigned char)c);
    return s;
}
ar::Rgb rgb(const float c[3]) { return { c[0], c[1], c[2] }; }
}  // namespace

// Room Size: all of them to choose from at once (ArCursor::Pick). A size of the Companion's in between is one more.
static void room_picks(ArLauncher::Tile* t, int now, bool gps) {
    t->picks = { { -1, "OUTDOORS", "Outside. What the games put up is larger and farther away. A quad with a GPS is set to this by itself." } };
    if (!gps) t->picks.push_back({ 0, "NOT SET", "In a room, its size not known. What the games put up is close ahead of you, walls or not." });
    std::vector<int> sizes = { 4, 5, 6, 7, 8, 9, 10, 12, 15, 20, 25, 30 };
    if (now > 0 && std::find(sizes.begin(), sizes.end(), now) == sizes.end()) sizes.insert(std::upper_bound(sizes.begin(), sizes.end(), now), now);
    for (const int m : sizes)
        t->picks.push_back({ m, std::to_string(m) + " M", "The clear floor, a square. Take off in the middle of one side, the nose to the other: what the games put up stays inside." });
    t->now = now;
    t->value = "NOT SET";
    for (const auto& p : t->picks) if (p.value == now) t->value = p.name;
    t->on = now != 0;
}

int ar_card_game(int card) { return kGameOf[card]; }

void ar_choice_tile(ArLauncher::Tile* t, const ArChoice& c) {
    const std::string& id = t->id;
    if (id == "ar_room_m") {
        room_picks(t, c.room_m, c.gps);
    } else if (id == "ar_ceiling_m") {
        const int cc = zones::selected_country();
        const zones::HeightLimit* limit = cc >= 0 ? zones::height_limit(cc) : nullptr;
        const std::string by_country = cc < 0 ? "NO COUNTRY SET" : limit && limit->metres > 0 ? "BY COUNTRY: " + std::to_string(limit->metres) + " M" : "COUNTRY NOT KNOWN";
        steps(t, c.ceiling_m, { { 0, by_country }, { 30, "30 M" }, { 40, "40 M" }, { 50, "50 M" }, { 60, "60 M" }, { 80, "80 M" },
                                { 90, "90 M" }, { 100, "100 M" }, { 120, "120 M" }, { 150, "150 M" } });
        t->on = false;
        t->off = !c.ceiling;
    } else if (id == "ar_signal") on_off(t, c.signal);
    else if (id == "ar_home") on_off(t, c.home);
    else if (id == "ar_map") on_off(t, c.map);
    else if (id == "ar_ceiling") {
        on_off(t, c.ceiling);
        const int cc = zones::selected_country();
        const zones::HeightLimit* limit = cc >= 0 ? zones::height_limit(cc) : nullptr;
        if (!c.ceiling_m && !(limit && limit->metres > 0)) t->note = "NO HEIGHT KNOWN";
    }
}

// A mod's picture, of its options as they are chosen.
static void ar_choice_cover(ArLauncher::Card* card, const armod::Mod* m, const ArChoice& c) {
    const std::string f = m->pkg->cover([&](const armod::Manifest::Setting& s) { return c.option(m->id.c_str(), s.id.c_str()); });
    card->cover = f.empty() ? "" : m->id + "/" + f;
}

void ar_choice_cards(ArLauncher* a, const ArChoice& c) {
    a->cards.resize(ArLauncher::kCards);
    if (!c.mods) return;
    for (int i = 0; i < ArLauncher::kCards; i++)
        if (const armod::Mod* m = kGameOf[i] < 0 ? nullptr : c.mods->slot(kGameOf[i]); m && m->pkg) {
            auto& card = a->cards[size_t(i)];
            card.by = m->pkg->m.author;
            card.version = m->pkg->m.version;
            ar_choice_cover(&card, m, c);
        }
    for (const armod::Mod* m : c.mods->installed()) {
        if (m->pkg && !m->game()) continue;   // (a mod of another kind is no game: the list of them has it)
        if ((int)a->cards.size() >= ArLauncher::kMostCards) break;
        ArLauncher::Card card;
        card.id = "mod:" + m->id;
        card.name = m->name;
        card.help = m->pkg && !m->pkg->m.help.empty() ? m->pkg->m.help : "A game put on with the fpvOS Companion. It cannot see trees, wires or people.";
        card.sign = -1;
        card.third = true;
        if (m->pkg) {
            card.by = m->pkg->m.author;
            card.version = m->pkg->m.version;
            ar_choice_cover(&card, m, c);
        }
        if (!m->ok()) {   // (still listed, with why, so that nobody wonders where it went)
            card.pill = m->problem;
            card.state = State::Missing;
            card.off = card.dead = true;
        }
        if (c.game == armod::Library::kModSlot && m->id == c.mod) a->chosen = (int)a->cards.size();
        a->cards.push_back(std::move(card));
    }
}

void ar_choice_world(ArLauncher* a, const ArChoice& c) {
    for (int i = 0; i < ArLauncher::kCards; i++) {
        if (kGameOf[i] != kWorlds) continue;
        auto& card = a->cards[size_t(i)];
        const armod::Mod* m = c.mods ? c.mods->slot(kWorlds) : nullptr;
        const armod::Manifest::Setting* o = m && m->pkg ? m->pkg->m.setting("world") : nullptr;
        const int w = c.option("worlds", "world");
        const std::string says = o ? o->says(w) : std::string();
        card.name = std::string(m ? m->name : "WORLDS") + (says.empty() ? "" : w == kWorldSurprise ? ": SURPRISE" : ": " + says);
        card.sign = w == 1 ? ArLauncher::kSignCanyon : w == kWorldSurprise ? ArLauncher::kSignSurprise : ArLauncher::kSignIsland;
    }
}

void ar_choice_options(ArLauncher* a, const ArChoice& c) {
    a->options.clear();
    const armod::Mod* m = c.mod_on();
    if (!m || !m->pkg || !m->ok()) return;
    using Kind = armod::Manifest::Setting;
    const auto now = [&](const Kind& s) { return c.option(m->id.c_str(), s.id.c_str()); };
    for (const Kind& s : m->pkg->m.settings) {
        if (!m->pkg->m.shown(s, now)) continue;
        ArLauncher::Option o;
        o.id = s.id;
        o.name = s.name;
        o.help = s.help;
        if (s.kind == Kind::kPage) {
            // A page of the goggles' own: the ones there are.
            o.open = true;
            o.ok = 1;
            if (m->pkg->m.page(s)) o.set = "ar_courses";
            o.off = o.set.empty();
        } else {
            o.set = "opt." + s.id;
            o.now = c.option(m->id.c_str(), s.id.c_str());
            o.value = s.says(o.now);
            o.less = s.stepped(o.now, -1, false);
            o.more = s.stepped(o.now, 1, false);
            o.ok = s.stepped(o.now, 1, true);
            o.changed = o.now != s.def;
        }
        a->options.push_back(std::move(o));
    }
    // The pilot's maps for it, a row for each kind it takes: the ones that can be played, round, and none.
    if (m->pkg->m.engine != "program")
        for (const armod::ContentMap& map : m->pkg->m.content) {
            const ArMaps::Kind* k = ArMaps::of(c.maps.get(), m->id, map.id);
            const int n = k ? (int)k->maps.size() : 0;
            const auto next = [&](int from, int dir, bool round) {
                for (int i = 1; i <= n + 1; i++) {
                    int to = from + dir * i;
                    if (!round && (to < 0 || to > n)) return from;
                    to = (to % (n + 1) + n + 1) % (n + 1);
                    if (!to || k->maps[(size_t)to - 1].map) return to;
                }
                return from;
            };
            ArLauncher::Option o;
            o.id = "map:" + map.id;
            o.name = map.name;
            o.help = n ? "The map it is played on. Made in the Companion's Map Editor." : "None yet: make one in the Companion's Map Editor.";
            o.set = "map." + map.id;
            o.now = k ? k->at() : 0;
            const ArMaps::One* on = o.now ? &k->maps[(size_t)o.now - 1] : nullptr;
            o.value = !on ? "NONE" : upper(on->name);
            if (on && on->map && on->map->placed && !c.gps) o.note = "NEEDS GPS";
            o.less = next(o.now, -1, false);
            o.more = next(o.now, 1, false);
            o.ok = next(o.now, 1, true);
            o.off = !n;
            a->options.push_back(std::move(o));
        }
    if (m->slot < 0 || !m->included.empty()) {   // not the goggles' own, or an update of one: it can be taken off, in the list of them
        ArLauncher::Option o;
        o.id = "remove";
        o.name = m->included.empty() ? "REMOVE THIS MOD" : "REMOVE THE UPDATE";
        o.help = m->included.empty() ? "Takes it off the goggles: OK opens the list of the mods put on, the cursor on this one. Asked twice."
                                     : "The game as it came with fpvOS (" + m->included + ") is back then: OK opens the list of what was put on, the cursor on this one. Asked twice.";
        o.set = "ar_mods";
        o.open = true;
        o.ok = 1;
        a->options.push_back(std::move(o));
    }
}

bool ArChoice::set(const std::string& id, int value) {
    const bool on = value != 0;
    if (id.rfind("mod:", 0) == 0) {   // one of the pilot's own, by its id
        const armod::Mod* m = mods ? mods->find(id.substr(4)) : nullptr;
        gates = false;
        game = 0;
        mod.clear();
        if (on && m && m->ok() && m->source && m->slot < 0) { game = armod::Library::kModSlot; mod = m->id; }
        return true;
    }
    // An option of the game that is on: one of its values, or it stays as it is.
    if (id.rfind("opt.", 0) == 0) {
        const armod::Mod* m = mod_on();
        if (!m || !m->pkg) return true;
        for (const auto& s : m->pkg->m.settings) {
            if (s.kind == armod::Manifest::Setting::kPage) continue;
            if (id == "opt.defaults") options[m->id + "." + s.id] = s.def;
            else if (id == "opt." + s.id && s.takes(value)) options[m->id + "." + s.id] = value;
        }
        return true;
    }
    for (int i = 0; i < ArLauncher::kCards; i++) {
        static const ArLauncher base = kestrel_ui::ar_launcher_base();
        if (base.cards[size_t(i)].id != id) continue;
        const int g = ar_card_game(i);
        gates = g == 0 && on;
        game = g > 0 && on ? g : 0;
        mod.clear();
        return true;
    }
    struct Flag { const char* id; bool* to; };
    for (const Flag& f : { Flag{ "ar_signal", &signal }, { "ar_home", &home }, { "ar_map", &map }, { "ar_ceiling", &ceiling } })
        if (id == f.id) { *f.to = on; return true; }
    struct Figure { const char* id; int* to; };
    for (const Figure& f : { Figure{ "ar_ceiling_m", &ceiling_m }, { "ar_room_m", &room_m } })
        if (id == f.id) { *f.to = value; return true; }
    return false;
}

std::string ArChoice::game_name() const {
    if (game == kWorlds)
        if (const int w = option("worlds", "world"); w != kWorldSurprise) return ar::game_name(w == kWorldCanyon ? ar::GameId::kCanyon : ar::GameId::kSkyRock);
    const armod::Mod* m = mod_on();
    return m ? m->name : game == armod::Library::kModSlot ? "MOD" : ar::game_name((ar::GameId)game);
}

void ArChoice::extras(ar::Extras* x) const {
    // (AR Gates has no number among the games: slot 0, and its mod's script like any other)
    x->game = gates ? ar::GameId::kMod : (ar::GameId)game;
    x->mod = mods && (gates || game) ? mods->source(gates ? 0 : game, mod) : nullptr;
    if (x->game == ar::GameId::kMod && !x->mod) x->game = ar::GameId::kNone;   // (it is not there any more)
    // What is chosen on the games' own pages. The built-in games' are theirs by name; a mod's script is
    // given all of its own by id.
    x->race_level = option("air-race", "race_level");
    x->canyon = option("worlds", "canyon");
    x->lockdown_fire = option("lockdown", "fire");
    x->lockdown_aim = option("lockdown", "aim");
    const int gap = option("air-race", "race_gap");
    x->race_gap = gap > 0 ? gap / 100.0 : 1.0;
    x->options.clear();
    if (const armod::Mod* m = mod_on(); m && m->pkg)
        for (const auto& s : m->pkg->m.settings)
            if (s.kind != armod::Manifest::Setting::kPage) x->options.push_back({ s.id, (double)option(m->id.c_str(), s.id.c_str()) });
    x->maps.clear();
    if (const armod::Mod* m = mod_on(); m && m->pkg) x->maps = ArMaps::chosen(maps.get(), m->pkg->m);
    x->ceiling_on = ceiling;
    x->map = map;
    x->indoor = room_m >= 0;            // (by the picture alone: Session::set_extras)
    x->room_m = std::max(0, room_m);
}

const armod::Mod* ArChoice::mod_on() const {
    if (!mods) return nullptr;
    if (gates) return mods->slot(0);
    if (game == armod::Library::kModSlot) return mods->find(mod);
    return game > 0 ? mods->slot(game) : nullptr;
}

bool ArChoice::courses() const {
    const armod::Mod* m = mod_on();
    return m && m->ok() && m->pkg && m->pkg->m.wants("courses");
}

int ArChoice::style() const {
    const armod::Mod* m = mod_on();
    return m && m->pkg && m->pkg->m.setting("art_style") ? std::clamp(option(m->id.c_str(), "art_style"), 0, 1) : 0;
}

// The ceiling: the pilot's, or the country's where one is known - or why there is none.
ar::Ceiling ar_ceiling_of(int set_m) {
    ar::Ceiling c;
    const int cc = zones::selected_country();
    const zones::HeightLimit* l = cc >= 0 ? zones::height_limit(cc) : nullptr;
    const std::string name = cc >= 0 ? upper(zones::country(cc).name) : std::string();
    if (set_m > 0) {
        c.metres = set_m;
        std::snprintf(c.from, sizeof(c.from), "SET BY YOU");
    } else if (cc < 0) std::snprintf(c.from, sizeof(c.from), "NO COUNTRY SET");
    else if (!l) std::snprintf(c.from, sizeof(c.from), "NO LIMIT KNOWN FOR %s", name.c_str());
    else if (l->metres > 0) {
        c.metres = l->metres;
        std::snprintf(c.from, sizeof(c.from), "%s", name.c_str());
    } else std::snprintf(c.from, sizeof(c.from), "%s: %s", name.c_str(), l->why);
    return c;
}

void ar_dress(ar::Session& s, float add_alpha, float cover, int style) {
    const HudTheme& th = hud_theme_current();
    ar::Palette pal;
    pal.next = rgb(th.accent);
    pal.after = rgb(th.data);
    pal.other = rgb(th.quiet);
    pal.ground = rgb(th.ground);
    pal.text = rgb(th.text);
    s.set_look(pal, true, true, true);
    s.set_add_alpha(add_alpha);
    s.set_cover(cover);
    s.set_style((ar::Look)style);
}
