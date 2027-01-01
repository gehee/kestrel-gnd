#pragma once
// What AR draws of a session and where, shared by the live picture (hud/osd_ar.cpp) and the
// recordings' simulation (hud/osd_ar_sim.cpp).
#include "armod/library.hpp"
#include <algorithm>
#include <string>

#include "ar/session.hpp"
#include "hud/ar_game_options.hpp"
#include "hud/ar_maps.hpp"
#include "ui/ar_launcher.hpp"

// A scene on its way to the screen: whose, over which part of the screen, and what is on.
struct ArView {
    const ar::Scene& scene;
    int lens_w, lens_h;                          // the picture's size: the scene is in its pixels
    int x = 0, y = 0, w = 0, h = 0;              // where the picture is on the screen, from the bottom left
    float map_x = 0, map_y = 0, map_size = 0;    // the mini-map, on the screen, from the picture's top left
    bool armed = false, by_picture = false, patches = false;
    bool making = false;                         // a play area is being made
    bool gates = false, signal = false, home = false;
    int game = 0, room_m = 0;
    std::string game_name;                       // the game's, as its mod has it
    bool said = false;                           // what is missing is said elsewhere (the strip)
    float plate = 0.62f;                         // how solid the panels' ground is
    void place_map(float scale) {
        const float u = (float)h / 1080.0f * scale;
        map_x = 48.0f * u;
        map_y = 120.0f * u;
        map_size = 230.0f * u;
    }
    void box(ar::Session* s) const {
        const float k = (float)lens_h / (float)h;   // (a picture is not stretched by more than a hair)
        s->set_map_box(map_x * (float)lens_w / (float)w, map_y * k, map_size * k);
    }
};

// Worlds is one mod and one card, in the place the island had (kWorlds, as ArChoice::game and ar_play have it):
// its option World says which of its two worlds comes up.
constexpr int kWorlds = (int)ar::GameId::kSkyRock;
constexpr int kWorldCanyon = 1, kWorldSurprise = 2;  // 0 ISLAND, 1 CANYON; 2 SURPRISE ME: one of them each flight (the mod draws it)

// Whether a row of the AR panel asks for something of the AR's own by this name (OSD::ar_apply): "ar_...", an option of
// the game that is on, one of the pilot's maps for it, one of the pilot's mods.
inline bool ar_asks(const std::string& id) {
    for (const char* of : { "ar_", "opt.", "map.", "mod:" }) if (id.rfind(of, 0) == 0) return true;
    return false;
}

// What is chosen in AR's panel.
struct ArChoice {
    bool gates = false, signal = false, home = false, map = false, ceiling = false;
    int game = 0;                                // ar::GameId; 0: none; kMod: the mod of the id `mod`
    std::string mod;
    std::shared_ptr<const armod::Library> mods;  // where a game that is a mod's script is made from
    int ceiling_m = 0, room_m = 0;
    bool gps = false;                            // the quad has one: Room Size is OUTDOORS by itself (ar::RoomSize)
    ArGameOptions::Values options;               // what is chosen on each game's own page
    std::shared_ptr<const ArMaps::All> maps;     // and the pilot's maps for it, with the one chosen (null: none are kept)
    bool any() const { return gates || signal || home || map || ceiling || game; }
    int which() const { return gates ? 0 : game ? game : -1; }
    std::string game_name() const;               // the game's name as the picture says it: a world's own
    bool courses() const;                        // it is flown over the pilot's course (AR Gates): the gates are up
    const armod::Mod* mod_on() const;            // the mod of the game that is on (null: none is)
    int option(const char* of, const char* id) const { return ArGameOptions::of(options, mods.get(), of, id); }
    // The art style (ar::Look) of the game that is on: its own option "art_style", where it has one; else neon.
    int style() const;
    // One set by its id in the panel ("opt.ID": an option of the game that is on); false: not one of these.
    bool set(const std::string& id, int value);
    void extras(ar::Extras* x) const;            // (but the ceiling's height)
};

ar::Ceiling ar_ceiling_of(int set_m);            // the height set, or the country's
// What a session's game wants heard, to the goggles' sound (sound/game_sound): once for each picture of it.
void ar_hear(ar::Session& s, const ArChoice& c);
// A session's colours and look.
void ar_dress(ar::Session& s, float add_alpha, float cover, int style);

// A card's game, as ArChoice::which has it (the last, NONE, -1); and a tile's value and what OK makes it.
int ar_card_game(int card);
void ar_choice_tile(kestrel_ui::ArLauncher::Tile* t, const ArChoice& c);
// The pilot's mods as cards after the others (one that cannot be played greyed, with why), and the one that is on;
// and the page of the game that is on: a row for each of its mod's "settings", as they are chosen.
void ar_choice_cards(kestrel_ui::ArLauncher* a, const ArChoice& c);
// Worlds' card: the name and the sign of the world chosen.
void ar_choice_world(kestrel_ui::ArLauncher* a, const ArChoice& c);
void ar_choice_options(kestrel_ui::ArLauncher* a, const ArChoice& c);
