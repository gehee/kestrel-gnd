// AR's strip and panel (ui/ar_launcher.hpp) on this receiver: what they say - for each game what
// the quad still lacks, before it is chosen, the best so far, what is set, how the quad knows where
// it is - and both painted. They are laid out in ui/ar_launcher.cpp; their keys are the model's.
#include "ar/calib.hpp"
#include "ar/ceiling.hpp"
#include "ar/session.hpp"
#include "ar/status.hpp"
#include "hud/ar_covers.hpp"
#include "hud/ar_view.hpp"
#include "hud/osd_detail.hpp"
#include "hud/settings.hpp"
#include "sound/game_sound.hpp"
#include "region/zones.hpp"
#include "ui/canopy.hpp"
#include "ui/hud_theme.hpp"

namespace {
using kestrel_ui::ArLauncher;
using State = ArLauncher::State;
constexpr int kGameOf[ArLauncher::kCards] = { 0, 1, 3, 4, 5, 6, 7, kWorlds, 9, -1 };   // a card's game, as ar_play numbers them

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

bool OSD::ar_main() const {
    return test_launcher_ || !gallery_.active();
}

// Under osd_mutex, five times a second while AR is on, and at each key.
void OSD::ar_launcher_fill(ArLauncher* out) {
    if (test_launcher_) { *out = *test_launcher_; return; }
    ArLauncher a = kestrel_ui::ar_launcher_base();
    const std::shared_ptr<const armod::Library> mods = ar_mods();
    const int which = ar_gates_ ? 0 : ar_game_ ? ar_game_ : -1;
    const ArChoice chosen = ar_choice();
    for (int i = 0; i < ArLauncher::kCards; i++) if (kGameOf[i] == which) a.chosen = i;
    ar_choice_cards(&a, chosen);   // (the pilot's own, after them)
    // Each card is a mod that came with the goggles: its name and what it says of itself are the mod's.
    for (int i = 0; i < ArLauncher::kCards; i++)
        if (const armod::Mod* m = mods->slot(kGameOf[i])) {
            a.cards[size_t(i)].name = m->name;
            if (!m->pkg->m.help.empty()) a.cards[size_t(i)].help = m->pkg->m.help;
        }
    ar_choice_world(&a, chosen);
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
    const bool lens = s.quad.lens || (fov >= 60 && fov <= 200) || ar::known_lens(model, u.info.get("sensor")) > 0;
    // Just opened, or just linked: the flight controller is only now being asked.
    const bool asking = now - std::max(arl_open_us_, arl_link_us_) < 4000000;
    const uint64_t modes_us = us[__builtin_ctz((unsigned)MspTelem::G_MODES)];
    const bool modes = linked && m.have_modes && modes_us && now - modes_us < 2000000;
    // Lockdown fired with USER1, and no such button: it can be chosen, and nothing would be shot.
    const bool no_button = modes && (!m.have_user || m.user1_switch == 0) && chosen.option("lockdown", "fire");
    int trouble = 0;   // what is wrong with what is on (ArStrip)
    bool by_picture = false;
    const bool made_course = chosen.option("ar-gates", "course") > 0;   // (AR Gates makes its own: none of the pilot's is needed)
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
            const bool plays = ar_by_picture(game) && ar_area_ != 2;
            f.by_picture = plays && ar::PlaceBy::picture(f, no_gps, plays, ar_room_.now() > 0, ar_gps_fixed_);
            f.word = f.by_picture && game == which ? ar_word_.load() : 0;
            const ar::Need n = ar::need_of(f);
            if (game == which) { need = n; by_picture = f.by_picture; }
            c.off = n == ar::Need::kGps || n == ar::Need::kBaro;   // (not on this quad)
            p = n == ar::Need::kFc && asking ? Pill{ "CHECKING", State::Soon } : pill_of(n, m.sats);
            const bool learned = s.quad.acc_1g > 0 && lens && (f.by_picture || (s.quad.mount && s.quad.gps));
            if (n == ar::Need::kNone && game == 0 && s.recording) p = { "RECORDING A COURSE", State::Soon };
            else if (n == ar::Need::kNone && game == 0 && s.course.empty() && !made_course) p = { "NEEDS A COURSE", State::Missing };
            else if (n == ar::Need::kNone && no_button && mods->slot(game) && mods->slot(game)->id == "lockdown") p = { "SET UP USER1 TO FIRE", State::Missing };
            else if (n == ar::Need::kNone && !learned) p = { "LEARNS THE QUAD FIRST", State::Soon };
        }
        if (const armod::Mod* m = mods->slot(game); !m || !m->ok()) {   // (a build without it, or its files are not right)
            p = { m ? m->problem : "NOT IN THIS BUILD", State::Missing };
            c.off = true;
        }
        c.pill = p.text;
        c.state = p.state;
        if (game == which) {
            a.need = p.text == "LEARNS THE QUAD FIRST" ? "LEARNS THE QUAD: FLY AND TURN FOR A MINUTE" : p.text;
            a.need_state = p.state;
        }
    }
    // The pilot's own: what the quad lacks for each, as for the others.
    for (size_t i = ArLauncher::kCards; i < a.cards.size(); i++) {
        auto& c = a.cards[i];
        if (c.off) continue;   // (it cannot be played here: why is on it)
        const armod::Mod* mod = mods->find(c.id.substr(4));
        const bool on = which == armod::Library::kModSlot && (int)i == a.chosen;
        Pill p;
        if (analog_on()) p = { "NOT ON ANALOG", State::Missing };
        else if (!linked) p = { "NO QUAD LINKED", State::Missing };
        else {
            ar::Facts f = k;
            const bool plays = mod && mod->source && mod->source->by_picture && ar_area_ != 2;
            f.by_picture = plays && ar::PlaceBy::picture(f, no_gps, plays, ar_room_.now() > 0, ar_gps_fixed_);
            f.word = f.by_picture && on ? ar_word_.load() : 0;
            const ar::Need n = ar::need_of(f);
            if (on) { need = n; by_picture = f.by_picture; }
            c.off = n == ar::Need::kGps || n == ar::Need::kBaro;   // (not on this quad)
            p = n == ar::Need::kFc && asking ? Pill{ "CHECKING", State::Soon } : pill_of(n, m.sats);
            const bool learned = s.quad.acc_1g > 0 && lens && (f.by_picture || (s.quad.mount && s.quad.gps));
            if (n == ar::Need::kNone && !learned) p = { "LEARNS THE QUAD FIRST", State::Soon };
        }
        c.pill = p.text;
        c.state = p.state;
        if (on) {
            c.best = s.best;
            a.need = p.text == "LEARNS THE QUAD FIRST" ? "LEARNS THE QUAD: FLY AND TURN FOR A MINUTE" : p.text;
            a.need_state = p.state;
        }
    }
    // The strip: for the game that is on, or for the extras alone (they go by the GPS).
    const bool gps_extras = ar_signal_ || ar_home_ || ar_map_ || ar_ceiling_;
    const ar::Need lacks = which >= 0 || gps_extras ? need : ar::Need::kNone;
    if (which < 0 && gps_extras) {
        const Pill p = !linked ? Pill{ "NO QUAD LINKED", State::Missing } : need == ar::Need::kFc && asking ? Pill{ "CHECKING", State::Soon } : pill_of(need, m.sats);
        a.need = p.text;
        a.need_state = p.state;
    }
    if (linked && !asking) trouble = (int)lacks;
    if (!linked || !k.have_sensors) a.place.clear();
    else if (by_picture) a.place = "VISION ONLY";
    else if (ar::no_gps(k)) a.place = which < 0 || ar_by_picture(which) ? "VISION ONLY" : "NO GPS";
    else a.place = "GPS " + std::to_string(m.sats) + (m.sats == 1 ? " SAT" : " SATS");
    if (a.making) { a.need = "MAKING A PLAY AREA"; a.need_state = State::Soon; }
    a.strip = ar_strip_.update(now, ar_power_ && !analog_on(), linked, a.armed, trouble);
    a.hints = a.making || ar_strip_.hints(now);   // (making one, the buttons are what it is about)
    const bool no_fc = k.variant[0] == 0 && !k.fc_alive;
    a.quad = analog_on() ? "ANALOG RECEIVER" : !linked ? "NO QUAD LINKED"
           : (model.empty() ? std::string("QUAD LINKED") : upper(model)) +
             (no_fc ? "" : !k.have_sensors ? "" : ar::no_gps(k) ? "   \xE2\x80\xA2   NO GPS" : "   \xE2\x80\xA2   " + std::to_string(m.sats) + " SATELLITES");

    if (!analog_on()) {   // Quad Check
        ar::QuadFacts q;
        q.f = k;
        q.f.sensors = m.sensors;   // (the barometer as it is, whatever is made of it)
        q.linked = linked;
        q.asking = asking;
        q.answers_hz = ar_answers_hz_;
        q.gps_measured = s.quad.gps;
        q.have_modes = modes;
        q.user1 = m.have_user;
        q.user1_on = m.user1;
        q.user1_switch = m.user1_switch;
        for (auto& i : ar::quad_check(q))
            a.checks.push_back({ i.name, i.value, i.help, i.command, i.state == ar::QuadItem::kOk ? State::Ready : i.state == ar::QuadItem::kFix ? State::Missing : State::Soon });
    }

    const int area = ar_area_;
    const bool asked = ar_area_ask_us_ && now - ar_area_ask_us_ < 4000000;
    const bool gps_gone = linked && !analog_on() && ar::no_gps(k);
    for (auto& t : a.tiles) {
        ar_choice_tile(&t, chosen);
        if (t.id == "ar_area") {
            // None here is said only once it has been looked up, which takes a fix, and something of AR on.
            t.unset = !area && linked && s.area_known;
            t.value = area == 2 ? "OK: FINISH IT" : area ? "SET" : !linked || t.unset ? "" : !m.fix ? "WAITING FOR GPS" : which >= 0 || gps_extras ? "CHECKING" : "";
            if (t.unset) t.note = "NOT SET";
            t.on = area != 0;
            if (gps_gone && !area) t.note = "NEEDS GPS";
        } else if (t.id == "ar_area_delete") {
            t.value = area == 2 ? "OK: CANCEL IT" : !area ? "NONE HERE" : asked ? "" : "OK TWICE";
            if (asked && area && area != 2) t.note = "OK AGAIN: GONE";
            t.off = area == 0;
        } else if (t.id == "ar_check") {
            const int fix = a.to_fix();
            const bool waits = std::any_of(a.checks.begin(), a.checks.end(), [](const ArLauncher::Check& c) { return c.state == State::Soon; });
            t.off = a.checks.empty();
            t.on = !fix && !waits && !t.off;
            t.value = t.off ? "NOT ON ANALOG" : !linked ? "NOT LINKED" : fix ? "" : gps_gone ? "NO GPS" : !waits ? "READY" : a.checks.size() > 2 ? "READY SO FAR" : "CHECKING";   // (two: the flight controller not heard yet)
            if (fix) t.note = std::to_string(fix) + " TO FIX";
        } else if (t.id == "ar_room_m") {
            if (chosen.gps && chosen.room_m > 0 && ar_gps_fixed_) t.note = "FLIES BY GPS";   // (it has a fix here)
        } else if (t.id == "ar_sounds") {
            steps(&t, ar_sounds_.load(), { { 0, "OFF" }, { 1, "LOW" }, { 2, "MEDIUM" }, { 3, "HIGH" } });
            if (ar_sounds_ > 0) sound::GameSound::instance().warm();
            if (t.on) t.note = sound::GameSound::instance().trouble();   // (with a screen that takes none, the games are silent)
        } else if (t.id == "ar_gyro") {
            steps(&t, ar_gyro_, { { 0, "AUTO" }, { 1, "CAMERA" }, { 2, "BETAFLIGHT" } });
            const int by = linked && !analog_on() ? s.turns_by : 0;   // (while AR draws)
            if (ar_gyro_ == 0 && by) t.value = by == 2 ? "AUTO: BETAFLIGHT" : "AUTO: CAMERA";
            else if (ar_gyro_ == 1 && by == 2) t.note = "HAS NONE";
            else if (ar_gyro_ == 2 && by == 1) t.note = "NOT SENT";
        } else if (t.id == "ar_baro") {
            on_off(&t, settings_.get(hud::setting::ar_baro));
            if (t.on && linked && !analog_on() && k.have_sensors && !(m.sensors & 2)) t.note = "HAS NONE";
        } else if ((t.id == "ar_signal" || t.id == "ar_home") && gps_gone) t.note = "NEEDS GPS";
    }
    // The page of the game that is on: its mod's options as they are chosen, and of the built-in games'
    // own what only this knows - the course, what the ghost still lacks, the canyon flown last.
    ar_choice_options(&a, chosen);
    const auto offered = [&](const std::string& id) { const auto f = s.offers.find(id); return f == s.offers.end() ? 0 : f->second; };
    // (a mod's number: OK takes what its script offers for it, hud.offer)
    if (const armod::Mod* mod = chosen.mod_on(); mod && mod->pkg)
        for (auto& o : a.options)
            if (const armod::Manifest::Setting* set = mod->pkg->m.setting(o.id); set && s.offers.count(o.id) && !o.changed && offered(o.id) != o.now) {
                o.ok = offered(o.id);
                o.value = "OK: " + set->says(o.ok);
            }
    if (chosen.courses())
        for (auto& o : a.options) {
            if (o.id == "courses") {
                o.value = s.recording ? "RECORDING" : s.course.empty() ? "NONE CHOSEN" : upper(s.course);
                if (gps_gone) { o.note = "NEEDS GPS"; o.off = true; }
            } else if ((o.id == "ghost" || o.id == "rabbit")) {
                if (gps_gone) { o.note = "NEEDS GPS"; o.off = o.now == 0; }
                else if (made_course && chosen.gates) continue;   // (its best laps are the game's to know)
                else if (s.course.empty()) o.note = "NEEDS A COURSE";
                else if (!s.lap) o.note = "FLY A LAP FIRST";
            } else if (o.id == "lines") {   // (no course needed: the ways flown)
                if (gps_gone) { o.note = "NEEDS GPS"; o.off = o.now == 0; }
                else if (!s.flown) o.note = "FLY FIRST";
            }
        }
    if (const armod::Mod* mod = chosen.mod_on(); mod && mod->slot >= 0)
        for (auto& o : a.options) {
            if (mod->id == "lockdown" && o.id == "fire") {
                if (o.now && no_button) o.note = m.have_user ? "ON NO SWITCH" : "NOT IN BETAFLIGHT";
            } else if (mod->id == "worlds" && o.id == "canyon") {
                // Another each flight, or one kept: OK keeps the one flown in last, and OK again lets it go.
                const int flown = offered(o.id);
                o.value = o.now ? "KEEP NO. " + std::to_string(o.now) : flown ? "OK: KEEP NO. " + std::to_string(flown) : "NEW EACH FLIGHT";
                o.ok = o.now ? 0 : flown;
            }
        }
    // Of no use on a quad without a GPS; one that is on can still be turned off.
    if (gps_gone)
        for (auto& t : a.tiles)
            for (const char* id : { "ar_area", "ar_signal", "ar_home", "ar_map", "ar_ceiling" })
                if (t.id == id) { t.note = "NEEDS GPS"; t.off = !t.on; }
    if (arl_said_us_ && now - arl_said_us_ < 6000000) a.said = arl_said_;
    *out = std::move(a);
    // (a mod taken off, the game stopped with its page open: the cursor where there is something)
    if (out == &ui_.backend.ar) kestrel_ui::ar_cursor_fit(*out, &ui_.launcher_at);
}

// Under osd_mutex, each frame.
void OSD::ar_strip_tick(uint64_t now) {
    ar_power_now_.store(ar_power_);
    if (test_launcher_) { ui_.backend.ar = *test_launcher_; return; }
    if (!ar_power_) { ui_.backend.ar.on = ui_.backend.ar.strip = false; return; }
    if (now - ar_strip_us_ < 200000) return;
    ar_strip_us_ = now;
    ar_launcher_fill(&ui_.backend.ar);
}

void OSD::paint_page(const std::vector<kestrel_ui::PageOp>& page) {
    if (!ar_covers_) ar_covers_ = std::make_unique<ArCovers>(*canvas_);
    ar_covers_->begin(ar_mods(), test_launcher_.has_value(), ui_arl_ > 0.003f && ui_arl_ < 0.97f);
    for (const auto& o : page) switch (o.kind) {
        case kestrel_ui::PageOp::Fill:  px_fill(o.x, o.y, o.w, o.h, o.rgb, o.alpha); break;
        case kestrel_ui::PageOp::Frame: px_frame(o.x, o.y, o.w, o.h, o.size, o.rgb, o.alpha); break;
        case kestrel_ui::PageOp::Slab: {
            const float q[8] = {o.x, o.y, o.x + o.w, o.y, o.x + o.w + o.size, o.y + o.h, o.x - o.size, o.y + o.h};
            px_quad(q, o.rgb, o.alpha);
            break;
        }
        case kestrel_ui::PageOp::Line:  px_line(o.x, o.y, o.w, o.h, o.size, o.rgb, o.alpha); break;
        case kestrel_ui::PageOp::Shade: {   // o.alpha at the left (top), o.size at the other side
            const float x1 = o.x + o.w, y1 = o.y + o.h, b = o.align ? o.alpha : o.size, c = o.align ? o.size : o.alpha;   // top right, foot left
            px_vertex(o.x, o.y, o.rgb, o.alpha); px_vertex(x1, o.y, o.rgb, b);  px_vertex(x1, y1, o.rgb, o.size);
            px_vertex(o.x, o.y, o.rgb, o.alpha); px_vertex(x1, y1, o.rgb, o.size); px_vertex(o.x, y1, o.rgb, c);
            break;
        }
        case kestrel_ui::PageOp::Image: {
            float iw = 0, ih = 0, there = 0;
            const render::ImageId im = ar_covers_->get(o.text, o.small, &iw, &ih, &there);
            if (there < 1) { signal_render(prof::kWakeAnim); if (o.alpha > 0.003f) arl_coming_ = true; }
            const float x0 = std::max(o.x, o.clip0), x1 = std::min(o.x + o.w, o.clip1), a = o.alpha * there;
            if (!im || a <= 0.003f || x1 <= x0 || o.h <= 0) break;
            px_flush();
            // As much of the picture as fills the box, the rest of it off both sides alike.
            const float k = std::max(o.w / iw, o.h / ih), uw = o.w / (iw * k), vh = o.h / (ih * k), u = (1 - uw) / 2, v = (1 - vh) / 2;
            const float u0 = u + uw * (x0 - o.x) / o.w, u1 = u + uw * (x1 - o.x) / o.w, H = (float)px_H_;
            const float q[20] = { x0, H - o.y - o.h, 0, u0, v + vh,  x1, H - o.y - o.h, 0, u1, v + vh,  x0, H - o.y, 0, u0, v,  x1, H - o.y, 0, u1, v };
            canvas_->image_quad(im, q, 1, 1, 1, a);
            break;
        }
        case kestrel_ui::PageOp::Whole: {   // (its rows of the screen, from its top edge there, moved down to y)
            px_flush();
            const float W = (float)px_W_, H = (float)px_H_, u0 = o.x / W, u1 = (o.x + o.w) / W, v1 = 1 - arl_kept_top_ / H, v0 = v1 - o.h / H;
            const float q[20] = { o.x, H - o.y - o.h, 0, u0, v0,  o.x + o.w, H - o.y - o.h, 0, u1, v0,  o.x, H - o.y, 0, u0, v1,  o.x + o.w, H - o.y, 0, u1, v1 };
            canvas_->copy_quad(arl_kept_tex_, q, px_mvp_, o.alpha);
            canvas_->set_transform(px_mvp_);
            break;
        }
        case kestrel_ui::PageOp::Text:  px_text(o.text.c_str(), o.x, o.y, o.size, o.align, o.rgb, o.alpha, o.size > 46); break;   // (a title: sharp)
    }
}

// The strip is up and the panel is not: what the panel will say first, as it opens on the game that is on
// (ui/controller.cpp), made ready. Its words and the pictures were all made in the first
// frames of its way up otherwise.
void OSD::ar_panel_warm(Frame& f, uint64_t now) {
    if (test_launcher_ || ui_strip_ < 1.0f || arl_arm_ == 1) return;   // (not while the strip moves)
    if (now - arl_warm_us_ > 250000) {
        arl_warm_us_ = now;
        arl_warm_at_ = 0;
        pthread_mutex_lock(&osd_mutex);
        const ArLauncher a = ui_.backend.ar;
        pthread_mutex_unlock(&osd_mutex);
        kestrel_ui::ArRise up;
        up.strip = up.panel = 1;
        int x, y, w, h;
        dev->picture_rect(f.screen_w, f.screen_h, x, y, w, h);
        arl_warm_ = kestrel_ui::ar_panel_page(a, kestrel_ui::ar_cursor_at(a, a.chosen == ArLauncher::kNone ? 0 : a.chosen), up, (float)x, (float)y, (float)w, (float)h, osd_vars.ui_scale,
                                              kestrel_ui::ar_strip_end((float)w, (float)h, osd_vars.ui_scale, f.edges), hud_theme_current(),
                                              [this](const std::string& s, float px) { return px_text_w(s.c_str(), px); });
    }
    if (!ar_covers_) ar_covers_ = std::make_unique<ArCovers>(*canvas_);
    ar_covers_->begin(ar_mods(), false);
    float iw, ih, there;
    for (const auto& o : arl_warm_) if (o.kind == kestrel_ui::PageOp::Image) ar_covers_->get(o.text, o.small, &iw, &ih, &there);
    for (int made = 0; arl_warm_at_ < arl_warm_.size() && made < 2; arl_warm_at_++) {
        const auto& o = arl_warm_[arl_warm_at_];
        if (o.kind == kestrel_ui::PageOp::Text && !o.text.empty()) made += canvas_->cache_text(o.text.c_str(), o.size > 46);
    }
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
    if (ui_arl_ <= 0) {
        arl_kept_ = Kept::No;
        if (arl_kept_tex_) { canvas_->free_image(arl_kept_tex_); arl_kept_tex_ = 0; }
    }
    if (ui_strip_ <= 0.003f && !ar_panel_up()) return;
    if (!ar_panel_up()) ar_panel_warm(f, now);
    pthread_mutex_lock(&osd_mutex);
    const ArLauncher a = ui_.backend.ar;
    const kestrel_ui::ArCursor at = ui_.launcher_at;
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
    ui_are_.to(&rise);
    if (test_arg_ >= 0) (at.where == kestrel_ui::ArCursor::Settings ? rise.settings : at.where == kestrel_ui::ArCursor::Pick ? rise.pick : at.where == kestrel_ui::ArCursor::Check ? rise.check : rise.page) = test_arg_;
    if (test_place_ >= 0) rise.place = test_place_;
    rise.armed = arm == 1 ? turned : 1.0f - turned;
    const auto page = [&](const kestrel_ui::ArRise& r) {
        return kestrel_ui::ar_panel_page(a, at, r, (float)x, (float)y, (float)w, (float)h, osd_vars.ui_scale,
                                         kestrel_ui::ar_strip_end((float)w, (float)h, osd_vars.ui_scale, f.edges), hud_theme_current(),
                                         [this](const std::string& s, float px) { return px_text_w(s.c_str(), px); });
    };
    // On its way, what is on it is drawn once, in its first picture - which has hardly moved, should it
    // be late - and that image moved after. Drawn anew each time a picture took 13 ms, and some were late.
    // Not with a cover still to come: it would be missing.
    const bool moving = ui_arl_ > 0 && ui_arl_ < 1 && !test_launcher_;
    if (!moving) arl_kept_ = Kept::No;
    else if (arl_kept_ == Kept::No) {
        kestrel_ui::ArRise up = rise;
        up.panel = 1;
        arl_kept_top_ = kestrel_ui::ar_panel_covers(up, (float)y, (float)h, osd_vars.ui_scale);
        arl_coming_ = false;
        canvas_->unclip();
        const bool ok = canvas_->begin_layer(arl_kept_tex_, f.screen_w, f.screen_h);
        if (ok) {
            clip_picture(f.screen_w, f.screen_h);
            canvas_->blend_over();
            paint_page(page(up));
            px_flush();
        }
        canvas_->end_layer(f.screen_w, f.screen_h);
        clip_picture(f.screen_w, f.screen_h);
        px_begin_xf(f.screen_w, f.screen_h, PxXf(), 1.0f);
        arl_kept_ = ok && !arl_coming_ ? Kept::Yes : Kept::Cannot;
    }
    rise.kept = arl_kept_ == Kept::Yes;
    paint_page(page(rise));
    px_flush();
    if (ui_arp_ > 0.003f) draw_ar_page(f.screen_w, f.screen_h, (float)x, (float)y, (float)w, (float)h, ui_arp_);
    // SYSTEM > Debug's figures stay in sight, over the panel's own words: no larger than there is room for.
    if (ar_panel_up()) draw_resources(f, std::min(1.0f, f.s));
}
