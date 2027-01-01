// The recordings' AR simulation on this receiver. The gallery starts none now (12-30: AR is over the live picture
// alone): service_clip_player does not call ar_sim_begin, ar_sim_ stays empty, and the rest of this draws nothing
// and holds no video. As it was made: while the gallery plays a video, AR's panel is up
// over it, and what is chosen there is drawn over the flight the video was recorded in, by the session of
// hud/ar_sim. What is chosen is for the videos alone, until the gallery is closed.
#include "hud/ar_sim.hpp"

#include "ar/ceiling.hpp"
#include "dvr/dvr_library.hpp"
#include "hud/ar_view.hpp"
#include "hud/osd_detail.hpp"
#include "hud/settings.hpp"
#include "sound/game_sound.hpp"
#include "ui/hud_theme.hpp"

using kestrel_ui::ArLauncher;

struct ArSimHud {
    // Under osd_mutex.
    ArChoice choice;
    bool open = false;                  // the panel
    kestrel_ui::ArCursor at;            // the panel's cursor, and its page's
    ArLauncher panel;                   // as last filled
    // The HUD's thread's.
    std::shared_ptr<hud::ArSim> sim;    // of clip_playing_
    ar::Scene scene;
    hud::SimFlight::Shown shown;
    float glow_alpha = 0.5f, cover = 1;
    float up = 0;                       // the panel, eased
    kestrel_ui::ArEase ease;            // and its own movement
    uint64_t last_us = 0;
    double heard_s = -1;                // the video's time when its sounds were last played
    std::atomic<bool> hold{ false };
};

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

void ar_hear(ar::Session& s, const ArChoice& c) {
    base::SoundList l;
    s.take_sounds(&l);
    s.take_cues();
    if (!c.gates && !c.game) return;
    const ar::Game* g = s.games().game();
    std::shared_ptr<const sound::SoundSet> set = g ? g->sound_set() : nullptr;
    if (!set)
        if (const armod::Mod* m = c.mod_on(); m && m->pkg) set = m->pkg->sounds;
    sound::GameSound::instance().picture(set, g ? g->serial() : 0, s.in_flight(), l);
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

ArChoice OSD::ar_choice() const {
    ArChoice c;
    c.gates = ar_gates_;
    c.signal = ar_signal_;
    c.home = ar_home_;
    c.map = ar_map_;
    c.ceiling = ar_ceiling_;
    c.game = ar_game_;
    {
        // The three the keys' thread puts others in the place of: under their one lock, taken once.
        std::lock_guard<std::mutex> l(ar_mods_mu_);
        c.mod = ar_mod_;
        c.mods = ar_mods_;
        c.options = ar_opts_;
    }
    c.maps = ar_maps_.all();
    c.ceiling_m = ar_ceiling_m_;
    c.room_m = ar_room_.now();
    c.gps = ar_room_.gps();
    return c;
}

// The keys of a video being played, with the panel up: they are the panel's. Nothing opens it (12-30: AR is over the
// live picture alone); tools/ar_sim_video still plays a game over a recording.
bool OSD::ar_sim_key(kestrel_ui::Key k) {
    using kestrel_ui::Key;
    if (gallery_.snapshot().mode != Gallery::Mode::Playing) return false;
    if (!ar_sim_) return false;
    if (!ar_sim_->open) return false;
    ArSimHud& a = *ar_sim_;
    kestrel_ui::ArKey key;
    switch (k) {
    case Key::Up:    key = kestrel_ui::ArKey::Up; break;
    case Key::Down:  key = kestrel_ui::ArKey::Down; break;
    case Key::Left:  key = kestrel_ui::ArKey::Left; break;
    case Key::Right: key = kestrel_ui::ArKey::Right; break;
    case Key::Enter: key = kestrel_ui::ArKey::Ok; break;
    case Key::Back:  key = kestrel_ui::ArKey::Back; break;
    default: a.open = false; a.at.where = kestrel_ui::ArCursor::Games; return true;
    }
    // The panel's own keys, and the page of the game that is on (ui/ar_launcher.hpp): what is chosen is this video's alone.
    const kestrel_ui::ArAsk ask = kestrel_ui::ar_panel_key(a.panel, &a.at, key, false);
    if (ask.what == kestrel_ui::ArAsk::kLeave) a.open = false;
    else if (ask.what == kestrel_ui::ArAsk::kSet && a.choice.set(ask.id, ask.value)) {
        ar_choice_options(&a.panel, a.choice);   // (shown at once: the next key is read against it)
    }
    return true;
}

bool OSD::ar_sim_hold() const { return ar_sim_ && ar_sim_->hold; }
bool OSD::ar_sim_panel_up() const { return ar_sim_ && ar_sim_->up > 0.003f; }

// A video is about to play. (The HUD's thread alone makes it and lets it go; the keys' looks under osd_mutex.)
void OSD::ar_sim_begin() {
    if (ar_sim_) return;
    auto a = std::make_shared<ArSimHud>();
    // As the live picture has it, but no game: that is what is about to be chosen.
    a->choice = ar_choice();
    a->choice.gates = false;
    a->choice.game = 0;
    a->panel = kestrel_ui::ar_launcher_base();
    pthread_mutex_lock(&osd_mutex);
    ar_sim_ = std::move(a);
    pthread_mutex_unlock(&osd_mutex);
}

void OSD::ar_sim_end(bool all) {
    std::shared_ptr<ArSimHud> gone;     // (its thread is waited for without the mutex)
    std::shared_ptr<hud::ArSim> sim;
    pthread_mutex_lock(&osd_mutex);
    if (ar_sim_) {
        ar_sim_->open = false;
        ar_sim_->hold = false;
        sim.swap(ar_sim_->sim);
        if (all) gone.swap(ar_sim_);
    }
    pthread_mutex_unlock(&osd_mutex);
}

// The scene, over the video's rectangle (its middle, y down).
void OSD::draw_ar_sim(int W, int H, const Gallery::Rect& clip, const std::string& name, float ui) {
    if (!ar_sim_) return;
    ArSimHud& a = *ar_sim_;
    pthread_mutex_lock(&osd_mutex);
    const ArChoice c = a.choice;
    const bool open = a.open;
    pthread_mutex_unlock(&osd_mutex);
    if (!a.sim && (open || c.any())) {
        ar::SessionConfig cfg;
        cfg.pose.ekf = settings_.get(hud::setting::ar_ekf);
        cfg.pose.ekf_accel = settings_.get(hud::setting::ar_ekf_accel);
        cfg.pose.tilt_deg = msp_osd.cam_tilt_deg();
        a.glow_alpha = std::clamp(settings_.get(hud::setting::ar_glow_alpha), 0, 100) / 100.0f;
        a.cover = std::clamp(settings_.get(hud::setting::ar_walls_pct), 50, 140) / 100.0f;
        a.sim = std::make_shared<hud::ArSim>(dvr_lib::dir() + "/" + name, dvr_lib::dir() + "/ar", cfg, [this] { signal_render(prof::kWakeOther); });
    }
    if (!a.sim) { a.hold = false; return; }

    using Sim = hud::ArSim;
    const Sim::State state = a.sim->state();
    bool drawn = false;
    if (state == Sim::State::Ready && c.any() && clip_at_s_ >= 0) {
        Sim::Play p;
        c.extras(&p.x);
        p.x.ceiling = ar_ceiling_of(c.ceiling_m);
        p.gates = c.courses();
        p.signal = c.signal;
        p.home = c.home;
        ArView v{ a.scene, 0, 0 };
        // The camera's picture in the video: all of it, or, of a screen of another shape, its middle.
        auto place = [&](const hud::SimFlight::Shown& s) {
            const float shape = (float)s.w / (float)s.h;
            const float w = std::min(clip.w, clip.h * shape), h = w / shape;
            v.lens_w = s.w;
            v.lens_h = s.h;
            v.w = (int)std::lround(w);
            v.h = (int)std::lround(h);
            v.x = (int)std::lround(clip.x - w * 0.5f);
            v.y = (int)std::lround((float)H - clip.y - h * 0.5f);
            v.place_map(osd_vars.ui_scale);
        };
        drawn = a.sim->frame(clip_at_s_, p, [&](ar::Session& s, const hud::SimFlight::Shown& shown) {
            place(shown);
            v.box(&s);
            ar_dress(s, a.glow_alpha, a.cover, c.style());
        }, &a.scene, &a.shown, [&](ar::Session& s) {
            // (a video that stands still says nothing, and what goes round dies away)
            if (clip_at_s_ != a.heard_s) ar_hear(s, c);
            a.heard_s = clip_at_s_;
        });
        if (drawn) {
            v.armed = a.sim->armed();
            v.by_picture = a.sim->by_picture();
            v.gates = c.courses();
            v.signal = c.signal;
            v.home = c.home;
            v.game = c.game;
            if (c.game || c.gates) v.game_name = c.game_name();
            v.room_m = c.room_m;
            if (a.sim->screen()) v.plate = 0.97f;   // (the words of the game flown then are under it)
            Frame f;
            f.screen_w = W;
            f.screen_h = H;
            f.s = osd_vars.ui_scale;
            paint_ar_scene(f, v);
        }
    }
    // The video waits while the flight is being read, and run through up to here.
    const bool coming = c.any() && !drawn && clip_at_s_ >= 0 && (state == Sim::State::Reading || (state == Sim::State::Ready && !a.sim->outside()));
    a.hold = coming;
    if (coming) signal_render(prof::kWakeAnim);
    std::string say;
    if (c.any() && !drawn) {
        if (state == Sim::State::Reading) say = "AR: READING THE FLIGHT";
        else if (state == Sim::State::None) say = a.sim->why();
        else if (a.sim->outside()) say = "NO AR DATA HERE: AR WAS OFF";
        else say = "AR: FLYING UP TO HERE  " + std::to_string(a.sim->percent()) + " %";
    }
    const bool stays = coming || c.which() >= 0;   // (a game that is on and not in the picture: why not)
    if (!say.empty() && (stays || ui > 0.003f)) {
        const HudTheme& th = hud_theme_current();
        static const float kAmber[3] = { 1.0f, 0.72f, 0.15f };
        const float u = (float)H / 1080.0f * std::clamp(osd_vars.ui_scale, 0.5f, 2.0f), al = stays ? 1.0f : ui;
        px_begin_xf(W, H, PxXf(), 1.0f);
        const float w = px_text_w(say.c_str(), 26 * u) + 48 * u, x = ((float)W - w) * 0.5f, y = 120 * u;
        px_fill(x, y, w, 50 * u, th.ground, 0.9f * al);
        px_text(say.c_str(), (float)W * 0.5f, y + 34 * u, 26 * u, 1, coming ? th.text : kAmber, al);
        px_flush();
    }
}

// The panel, over all of it.
void OSD::draw_ar_sim_panel(int W, int H) {
    if (!ar_sim_) return;
    ArSimHud& a = *ar_sim_;
    const uint64_t now = get_time_us();
    const float dt = a.last_us && now > a.last_us ? std::min(0.05f, (float)(now - a.last_us) * 1e-6f) : 0.016f;
    a.last_us = now;

    using State = ArLauncher::State;
    const hud::ArSim::State state = a.sim ? a.sim->state() : hud::ArSim::State::Reading;
    const bool ready = state == hud::ArSim::State::Ready, none = state == hud::ArSim::State::None;
    ArLauncher l = kestrel_ui::ar_launcher_base();
    pthread_mutex_lock(&osd_mutex);
    const bool open = a.open;
    const ArChoice c = a.choice;
    pthread_mutex_unlock(&osd_mutex);
    a.up += ((open ? 1.0f : 0.0f) - a.up) * (1.0f - std::exp(-dt / 0.09f));
    if (std::fabs((open ? 1.0f : 0.0f) - a.up) < 0.004f) a.up = open ? 1.0f : 0.0f;
    else signal_render(prof::kWakeAnim);

    l.on = true;
    l.quad = "RECORDING OF " + Gallery::stamp_label(clip_playing_);
    const bool by_picture = ready && a.sim->by_picture();
    for (int i = 0; i < ArLauncher::kCards; i++) {
        const int g = ar_card_game(i);
        if (g == c.which()) l.chosen = i;
        if (g < 0) continue;
        if (const armod::Mod* m = c.mods ? c.mods->slot(g) : nullptr) {
            l.cards[size_t(i)].name = m->name;
            if (!m->pkg->m.help.empty()) l.cards[size_t(i)].help = m->pkg->m.help;
        }
        auto& card = l.cards[size_t(i)];
        card.state = State::Missing;
        if (none) card.pill = "NO FLIGHT DATA";
        else if (!ready) { card.pill = "READING THE FLIGHT"; card.state = State::Soon; }
        else if (g == 0 && !a.sim->has_gates()) card.pill = "NO COURSE WAS OUT";
        else if (const armod::Mod* m = c.mods ? c.mods->slot(g) : nullptr; !m || !m->ok()) card.pill = m ? m->problem : "NOT IN THIS BUILD";
        else if (by_picture && !ar::Session::plays_by_picture((ar::GameId)g)) card.pill = "FLOWN WITHOUT GPS";
        else { card.pill = "READY"; card.state = State::Ready; }
        card.off = card.state == State::Missing;
    }
    // The pilot's mods after them, and the page of the game that is on.
    ar_choice_cards(&l, c);
    ar_choice_world(&l, c);
    for (size_t i = ArLauncher::kCards; i < l.cards.size(); i++) {
        auto& card = l.cards[i];
        const armod::Mod* m = c.mods ? c.mods->find(card.id.substr(4)) : nullptr;
        if (card.off) continue;   // (it cannot be played here: why is on it)
        card.state = State::Missing;
        if (none) card.pill = "NO FLIGHT DATA";
        else if (!ready) { card.pill = "READING THE FLIGHT"; card.state = State::Soon; }
        else if (by_picture && !(m && m->source && m->source->by_picture)) card.pill = "FLOWN WITHOUT GPS";
        else { card.pill = "READY"; card.state = State::Ready; }
        card.off = card.state == State::Missing;
    }
    ar_choice_options(&l, c);
    for (auto& o : l.options)
        if (o.open) { o.value = "AS IT WAS FLOWN"; o.off = true; }   // (a page of the live picture's)
    if (l.chosen >= 0 && l.chosen < (int)l.cards.size() && l.chosen != ArLauncher::kNone) {
        l.need = l.cards[size_t(l.chosen)].pill;
        l.need_state = l.cards[size_t(l.chosen)].state;
    }
    for (auto& t : l.tiles) {
        ar_choice_tile(&t, c);
        for (const char* id : { "ar_area", "ar_area_delete", "ar_gyro", "ar_baro" })
            if (t.id == id) { t.value = "AS IT WAS FLOWN"; t.off = true; }
    }
    if (ready) l.place = by_picture ? "VISION ONLY" : "WITH GPS";
    if (none) l.said = a.sim->why();
    else if (ready && a.sim->screen()) l.said = "THIS VIDEO HAS ITS HUD AND GAME IN THE PICTURE";
    pthread_mutex_lock(&osd_mutex);
    a.panel = l;
    kestrel_ui::ar_cursor_fit(l, &a.at);
    const kestrel_ui::ArCursor at = a.at;
    pthread_mutex_unlock(&osd_mutex);
    if (a.up <= 0.003f) a.ease.closed();
    else if (a.ease.step(l, at, dt)) signal_render(prof::kWakeAnim);
    if (a.up <= 0.003f) return;

    int x, y, w, h;
    dev->picture_rect(W, H, x, y, w, h);
    px_begin_xf(W, H, PxXf(), 1.0f);
    kestrel_ui::ArRise rise;
    rise.panel = a.up * a.up * (3.0f - 2.0f * a.up);
    a.ease.to(&rise);
    paint_page(kestrel_ui::ar_panel_page(l, at, rise, (float)x, (float)y, (float)w, (float)h, osd_vars.ui_scale,
                                         kestrel_ui::ar_strip_end((float)w, (float)h, osd_vars.ui_scale), hud_theme_current(),
                                         [this](const std::string& s, float px) { return px_text_w(s.c_str(), px); }));
    px_flush();
}
