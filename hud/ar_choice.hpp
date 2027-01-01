#pragma once
// What AR's panel says for what is chosen, shared by the receivers that have AR: the VRX Pro (hud/osd_ar_launcher.cpp)
// and the DJI Goggles 3 (app/goggles_ar.cpp). hud/ar_view.hpp has the choice itself and the rest of this file's functions.
#include "ar/status.hpp"
#include "hud/ar_view.hpp"

namespace ar_choice {
using kestrel_ui::ArLauncher;
using State = ArLauncher::State;
inline constexpr int kGameOf[ArLauncher::kCards] = { 0, 1, 3, 4, 5, 6, 7, kWorlds, 9, -1 };   // a card's game, as ar_play numbers them

struct Pill { std::string text; State state; };
Pill pill_of(ar::Need n, int sats);
struct Step { int value; std::string label; };
// A tile that OK steps on through these, round again after the last.
void steps(ArLauncher::Tile* t, int now, const std::vector<Step>& all);
void on_off(ArLauncher::Tile* t, bool on);
}  // namespace ar_choice
