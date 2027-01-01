// See hud/ar_panel.hpp.
#include "hud/ar_panel.hpp"

#include <algorithm>
#include <cstring>

#include "hud/ar_choice.hpp"
#include "hud/ar_words.hpp"

using namespace ar_choice;
using kestrel_ui::ArLauncher;

void ar_fc_facts(const MspTelemState& m, const uint64_t* us, uint64_t now, uint64_t sei, bool baro, ar::Facts* k) {
    std::memcpy(k->variant, m.variant, sizeof(k->variant));
    k->fc_alive = sei && now - sei < 3000000;
    for (int i = 0; i < MspOsd::kTelemGroups; i++) k->fc_alive |= us[i] && now - us[i] < 3000000;
    k->have_sensors = m.have_sensors;
    k->sensors = m.sensors | (baro ? 0 : 2);   // (not used: not missed)
    k->have_gps = m.have_gps;
    k->fix = m.fix != 0;
    k->sats = m.sats;
}

ArLauncher ar_panel_fill(const ArPanelFacts& f) {
    ArLauncher a = kestrel_ui::ar_launcher_base();
    const std::shared_ptr<const armod::Library>& mods = f.mods;
    const ArChoice& chosen = f.chosen;
    const int which = chosen.which();
    for (int i = 0; i < ArLauncher::kCards; i++) if (kGameOf[i] == which) a.chosen = i;
    ar_choice_cards(&a, chosen);   // (the pilot's own, after them)
    // Each card is a mod that came with the goggles: its name and what it says of itself are the mod's.
    for (int i = 0; i < ArLauncher::kCards; i++)
        if (const armod::Mod* m = mods->slot(kGameOf[i])) {
            a.cards[size_t(i)].name = m->name;
            if (!m->pkg->m.help.empty()) a.cards[size_t(i)].help = m->pkg->m.help;
        }
    ar_choice_world(&a, chosen);
    a.on = f.power;
    a.armed = f.armed;
    a.making = f.power && f.area == 2;

    const uint64_t now = f.now;
    const bool linked = f.linked;
    const ArNow& s = f.session;

    // What is known of the quad, as draw_ar has it (hud/osd_ar.cpp).
    const uint64_t* us = f.msp_us;
    const MspTelemState& m = f.msp;
    const air::UnitState& u = *f.unit;
    const std::string model = u.info.get("model");
    ar::Facts k;
    k.unit_takes_ar = u.takes_ar;
    k.unit_known = u.takes_ar || ((u.info.kestrel || u.stock) && linked && now - f.link_us > 5000000);   // (it says so a moment after the link)
    ar_fc_facts(m, us, now, f.sei_us, f.baro, &k);
    k.gps_period_s = s.quad.gps ? s.quad.gps_period_s : 0;
    const int no_gps = f.no_gps, fov = f.fov;
    const bool lens = s.quad.lens || (fov >= 60 && fov <= 200) || ar::known_lens(model, u.info.get("sensor")) > 0;
    // Just opened, or just linked: the flight controller is only now being asked.
    const bool asking = now - std::max(f.open_us, f.link_us) < 4000000;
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
        if (f.analog) p = { "NOT ON ANALOG", State::Missing };
        else if (!linked) p = { "NO QUAD LINKED", State::Missing };
        else {
            ar::Facts g = k;
            const bool plays = f.by_picture(game) && f.area != 2;
            g.by_picture = plays && ar::PlaceBy::picture(g, no_gps, plays, f.chosen.room_m > 0, f.gps_fixed);
            g.word = g.by_picture && game == which ? f.word : 0;
            const ar::Need n = ar::need_of(g);
            if (game == which) { need = n; by_picture = g.by_picture; }
            c.off = n == ar::Need::kGps || n == ar::Need::kBaro;   // (not on this quad)
            p = n == ar::Need::kFc && asking ? Pill{ "CHECKING", State::Soon } : pill_of(n, m.sats);
            const bool learned = s.quad.acc_1g > 0 && lens && (g.by_picture || (s.quad.mount && s.quad.gps));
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
        if (f.analog) p = { "NOT ON ANALOG", State::Missing };
        else if (!linked) p = { "NO QUAD LINKED", State::Missing };
        else {
            ar::Facts g = k;
            const bool plays = mod && mod->source && mod->source->by_picture && f.area != 2;
            g.by_picture = plays && ar::PlaceBy::picture(g, no_gps, plays, f.chosen.room_m > 0, f.gps_fixed);
            g.word = g.by_picture && on ? f.word : 0;
            const ar::Need n = ar::need_of(g);
            if (on) { need = n; by_picture = g.by_picture; }
            c.off = n == ar::Need::kGps || n == ar::Need::kBaro;   // (not on this quad)
            p = n == ar::Need::kFc && asking ? Pill{ "CHECKING", State::Soon } : pill_of(n, m.sats);
            const bool learned = s.quad.acc_1g > 0 && lens && (g.by_picture || (s.quad.mount && s.quad.gps));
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
    const bool gps_extras = chosen.signal || chosen.home || chosen.map || chosen.ceiling;
    const ar::Need lacks = which >= 0 || gps_extras ? need : ar::Need::kNone;
    if (which < 0 && gps_extras) {
        const Pill p = !linked ? Pill{ "NO QUAD LINKED", State::Missing } : need == ar::Need::kFc && asking ? Pill{ "CHECKING", State::Soon } : pill_of(need, m.sats);
        a.need = p.text;
        a.need_state = p.state;
    }
    if (linked && !asking) trouble = (int)lacks;
    if (!linked || !k.have_sensors) a.place.clear();
    else if (by_picture) a.place = "VISION ONLY";
    else if (ar::no_gps(k)) a.place = (which < 0 ? f.eye : f.by_picture(which)) ? "VISION ONLY" : "NO GPS";
    else a.place = "GPS " + std::to_string(m.sats) + (m.sats == 1 ? " SAT" : " SATS");
    if (a.making) { a.need = "MAKING A PLAY AREA"; a.need_state = State::Soon; }
    a.strip = f.strip->update(now, f.power && !f.analog, linked, a.armed, trouble);
    a.hints = a.making || f.strip->hints(now);   // (making one, the buttons are what it is about)
    const bool no_fc = k.variant[0] == 0 && !k.fc_alive;
    a.quad = f.analog ? "ANALOG RECEIVER" : !linked ? "NO QUAD LINKED"
           : (model.empty() ? std::string("QUAD LINKED") : ar_words::upper(model)) +
             (no_fc ? "" : !k.have_sensors ? "" : ar::no_gps(k) ? "   \xE2\x80\xA2   NO GPS" : "   \xE2\x80\xA2   " + std::to_string(m.sats) + " SATELLITES");

    if (!f.analog) {   // Quad Check
        ar::QuadFacts q;
        q.f = k;
        q.f.sensors = m.sensors;   // (the barometer as it is, whatever is made of it)
        q.linked = linked;
        q.asking = asking;
        q.answers_hz = f.answers_hz;
        q.gps_measured = s.quad.gps;
        q.have_modes = modes;
        q.user1 = m.have_user;
        q.user1_on = m.user1;
        q.user1_switch = m.user1_switch;
        for (auto& i : ar::quad_check(q))
            a.checks.push_back({ i.name, i.value, i.help, i.command, i.state == ar::QuadItem::kOk ? State::Ready : i.state == ar::QuadItem::kFix ? State::Missing : State::Soon });
    }

    const int area = f.area;
    const bool asked = f.area_ask_us && now - f.area_ask_us < 4000000;
    const bool gps_gone = linked && !f.analog && ar::no_gps(k);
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
            if (chosen.gps && chosen.room_m > 0 && f.gps_fixed) t.note = "FLIES BY GPS";   // (it has a fix here)
        } else if (t.id == "ar_sounds") {
            steps(&t, f.sounds, { { 0, "OFF" }, { 1, "LOW" }, { 2, "MEDIUM" }, { 3, "HIGH" } });
            if (t.on) t.note = f.sound_note;
        } else if (t.id == "ar_gyro") {
            steps(&t, f.gyro, { { 0, "AUTO" }, { 1, "CAMERA" }, { 2, "BETAFLIGHT" } });
            const int by = linked && !f.analog ? s.turns_by : 0;   // (while AR draws)
            if (f.gyro == 0 && by) t.value = by == 2 ? "AUTO: BETAFLIGHT" : "AUTO: CAMERA";
            else if (f.gyro == 1 && by == 2) t.note = "HAS NONE";
            else if (f.gyro == 2 && by == 1) t.note = "NOT SENT";
        } else if (t.id == "ar_baro") {
            on_off(&t, f.baro);
            if (t.on && linked && !f.analog && k.have_sensors && !(m.sensors & 2)) t.note = "HAS NONE";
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
                o.value = s.recording ? "RECORDING" : s.course.empty() ? "NONE CHOSEN" : ar_words::upper(s.course);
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
    if (f.said_us && now - f.said_us < 6000000) a.said = f.said;
    return a;
}
