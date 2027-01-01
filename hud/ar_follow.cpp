// See hud/ar_follow.hpp.
#include "hud/ar_follow.hpp"

#include <cctype>
#include <cstdio>
#include <ctime>
#include <sys/stat.h>

#include "armod/saves.hpp"
#include "system/gnd/link_range.hpp"

// The air unit's address as a file's name ("" for none, or all zeros).
std::string quad_file(const char* mac) {
    std::string s;
    bool any = false;
    for (const char* p = mac; *p; p++) {
        if (!std::isxdigit((unsigned char)*p)) continue;
        s += (char)std::toupper((unsigned char)*p);
        any |= *p != '0';
    }
    return any ? s : std::string();
}

// The quad linked now: what its file says of it, the lens of its air unit's camera where that is
// known, and the file again when more is learned.
void follow_quad(ArFollow& a, const char* mac, const std::string& model, const std::string& sensor, double t) {
    const std::string id = quad_file(mac);
    // The model comes a moment after the link, and could still be the last unit's then: another
    // quad's lens is not left in what is known of this one.
    double lens = model.empty() ? a.lens_known : ar::known_lens(model, sensor);
    if (lens <= 0 && !model.empty()) lens = a.lens_else;
    const bool other = !id.empty() && id != a.quad_id;
    // Its files changed from outside: read again as if it had just come, but not in the air.
    const bool again = !other && a.quad_again && !a.quad_id.empty() && a.s.armed() != 1;
    if (other || again) {
        a.quad_again = false;
        a.files.wait();   // (its file could be on its way)
        const bool had = a.own.lens_deg > 0;
        a.own = ar::load_own(a.quads_dir + "/" + (other ? id : a.quad_id) + ".own");
        if (a.own.lens_deg > 0) a.s.fix_lens(t, a.own.lens_deg);
        else if (had) a.s.fix_lens(t, a.fov);
        a.lens_set = a.own.lens_deg > 0 || a.fov > 0;
        a.s.set_gps_delay(t, a.own.gps_delay_s());
        a.s.set_fc_delay(t, a.own.fc_delay_s());
        a.s.give(t, a.own.given());
        if (a.own.set()) printf("ar: set for this quad: %s\n", a.own.text().c_str());
    }
    if (!again && !a.lens_set && !a.quad_id.empty() && !other && lens != a.lens_known && lens > 0) {
        a.s.fix_lens(t, a.lens_known = lens);
        printf("ar: the lens of the %s%s%s: %.0f degrees\n", model.c_str(), sensor.empty() ? "" : ", camera ", sensor.c_str(), lens);
    } else if (other || again || (!a.lens_set && lens != a.lens_known && !a.quad_id.empty())) {
        if (other) { a.quad_id = id; a.model.clear(); }
        if (!a.lens_set) a.s.fix_lens(t, a.lens_known = 0);
        a.files.wait();   // (its file could be on its way)
        ar::Learned l;
        const bool known = ar::load_quad(a.quads_dir + "/" + a.quad_id + ".txt", &l);
        a.kept = l;
        a.s.set_quad(t, l);
        if (!again) {
            a.s.clear_signal();   // (another quad's antennas and power: its own map)
            a.loading.reset();
        }
        printf("ar: quad %s: %s\n", a.nameless ? "linked" : a.quad_id.c_str(), known ? l.text().c_str() : "not flown with the gates before, to be learned");
    }
    // Whose files these are, for the Companion to name them (a wrong one just after the link is put right the same way).
    if (!model.empty() && !a.quad_id.empty() && model != a.model) {
        a.model = model;
        if (model != a.own.model) {
            a.own.model = model;
            a.files.run([dir = a.quads_dir, path = a.quads_dir + "/" + a.quad_id + ".own", model] {
                mkdir(dir.c_str(), 0755);
                ar::change_own(path, [&](ar::QuadOwn& o) { o.model = model; });
            });
        }
    }
    ar::Learned l;
    if (a.quad_id.empty() || a.quad_again || !a.s.take_quad(&l)) return;
    if (a.own.lens_deg > 0) {   // (set, not learned: the file keeps what was)
        l.lens = a.kept.lens;
        l.hfov_deg = a.kept.hfov_deg;
    }
    printf("ar: quad %s learned: %s\n", a.nameless ? "linked" : a.quad_id.c_str(), l.text().c_str());
    a.files.run([dir = a.quads_dir, path = a.quads_dir + "/" + a.quad_id + ".txt", l] {
        mkdir(dir.c_str(), 0755);
        if (!ar::save_quad(path, l)) printf("ar: the quad's file is not written in %s\n", dir.c_str());
    });
}

// The signal map: the link as it is now and the HUD's warning of it (link_warning_, the last frame's), and the map from and to its file.
void follow_signal(ArFollow& a, const gnd::LinkStats& link, int air_live_dbm, int warn, double t, bool stale, uint64_t now) {
    if (link.state == 2) {
        a.link_us = now;
        a.link_gone = false;
        if (!stale && link.rx_mcs_val >= 0 && link.snr > 0)
            a.s.signal(t, gnd::link_left_db(link.snr, link.fec_error, link.bw_step, link.air_pwr_mw, air_live_dbm), warn);
        else if (stale && warn == 2)
            a.s.signal_lost(t);   // (the picture froze: red where the quad was last seen)
    } else if (!a.link_gone && a.link_us && now - a.link_us > 600000) {   // (a status missed is not a loss)
        a.link_gone = true;
        a.s.signal_lost(t);
    }
    if (a.quad_id.empty()) return;
    double lat = 0, lon = 0;
    if (!a.loading && a.s.want_signal(&lat, &lon)) {
        a.loading = std::make_shared<ArFollow::Loaded>();
        a.files.run([to = a.loading, dir = a.signal_dir, id = a.quad_id, lat, lon] {
            to->found = ar::SignalFiles(dir).load(id, lat, lon, &to->map);
            to->done.store(true, std::memory_order_release);
        });
    }
    if (a.loading && a.loading->done.load(std::memory_order_acquire)) {
        if (a.loading->found) {
            a.s.give_signal(a.loading->map);
            printf("ar: the signal map of here: %d cells\n", (int)a.loading->map.cells.size());
        }
        a.loading.reset();
    }
    ar::SignalMap::Kept k;
    if (a.s.take_signal(&k))
        a.files.run([dir = a.signal_dir, id = a.quad_id, k = std::move(k)] {
            if (!ar::SignalFiles(dir).save(id, k, (int64_t)std::time(nullptr))) printf("ar: signal map not written to %s\n", dir.c_str());
        });
}

// What a mod keeps, to its file. (Also when nothing is drawn: a result of the last two seconds waits for its turn, and
// the quad may be unplugged by then.)
void keep_saves(ArFollow& a) {
    if (armod::Saves::instance().waiting() && !a.saving->exchange(true))
        a.files.run([on = a.saving] { armod::Saves::instance().write(); on->store(false); });
}

// The same; and the field's number, for a mod that is told where it is only so.
void follow_mod(ArFollow& a) {
    keep_saves(a);
    double lat = 0, lon = 0;
    if (!a.loading_place && a.s.want_place(&lat, &lon)) {
        a.loading_place = std::make_shared<ArFollow::LoadedPlace>();
        a.files.run([to = a.loading_place, file = a.places_file, lat, lon] {
            to->place = ar::Places(file).here(lat, lon);
            to->done.store(true, std::memory_order_release);
        });
    }
    if (a.loading_place && a.loading_place->done.load(std::memory_order_acquire)) {
        a.s.give_place(a.loading_place->place.id, a.loading_place->place.lat, a.loading_place->place.lon);
        a.loading_place.reset();
    }
}

// Coin Run's coins, from and to the file of this place.
void follow_coins(ArFollow& a) {
    if (!a.s.games().game() || a.s.games().id() != ar::GameId::kCoins) { a.loading_coins.reset(); return; }
    double lat = 0, lon = 0;
    if (!a.loading_coins && a.s.want_coins(&lat, &lon)) {
        a.loading_coins = std::make_shared<ArFollow::LoadedCoins>();
        a.files.run([to = a.loading_coins, dir = a.coins_dir, lat, lon] {
            to->found = ar::CoinFiles(dir).load(lat, lon, &to->coins);
            to->done.store(true, std::memory_order_release);
        });
    }
    if (a.loading_coins && a.loading_coins->done.load(std::memory_order_acquire)) {
        a.s.give_coins(a.loading_coins->found ? &a.loading_coins->coins : nullptr);
        a.loading_coins.reset();
    }
    ar::CoinRun::Kept k;
    if (a.s.take_coins(&k))
        a.files.run([dir = a.coins_dir, k = std::move(k)] {
            if (!ar::CoinFiles(dir).save(k, (int64_t)std::time(nullptr))) printf("ar: coins not written to %s\n", dir.c_str());
        });
}

// The play area as it is now, into the file of this field, or that file gone.
void keep_area(ArFollow& a) {
    ar::AreaFiles::Kept k, was;
    if (!a.s.take_area(&k, &was)) return;
    a.files.run([dir = a.areas_dir, k, was] {
        const ar::AreaFiles files(dir);
        if (!k.a.ok()) files.remove(was);
        else if (!files.save(k, was.a.ok() ? &was : nullptr, (int64_t)std::time(nullptr))) printf("ar: play area not written to %s\n", dir.c_str());
    });
}

void follow_area(ArFollow& a) {
    double lat = 0, lon = 0;
    if (!a.loading_area && a.s.want_area(&lat, &lon)) {
        a.loading_area = std::make_shared<ArFollow::LoadedArea>();
        a.files.run([to = a.loading_area, dir = a.areas_dir, lat, lon] {
            to->found = ar::AreaFiles(dir).load(lat, lon, &to->area);
            to->done.store(true, std::memory_order_release);
        });
    }
    if (a.loading_area && a.loading_area->done.load(std::memory_order_acquire)) {
        a.s.give_area(a.loading_area->found ? &a.loading_area->area : nullptr);
        if (a.loading_area->found) printf("ar: the play area of here: %d corners\n", a.loading_area->area.a.n);
        a.loading_area.reset();
    }
    keep_area(a);
}

// For the menu: 0 there is none, 1 there is one here, 2 one is being made, 3 just made and shown.
int area_state(const ArFollow& a) {
    return a.s.area_maker().on() ? 2 : a.s.area_showing() ? 3 : a.s.area().ok() ? 1 : 0;
}
