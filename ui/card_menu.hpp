#pragma once
// The menu's open blade as Best Settings' card is drawn out of it (ui/best_card.hpp).
#include "ui/best_card.hpp"
#include "ui/model.hpp"

namespace kestrel_ui {

// The rows that open the card, each the first of its tab: DISPLAY's and VIDEO's.
inline const char* card_row(int side) { return side ? "Video Mode" : "screen_mode"; }

// scale: UI Scaling. False: it was not opened from such a row.
inline bool card_menu(const Model& m, uint64_t now, float scale, CardMenu& to) {
    if (!m.menu_open || m.stage == MenuStage::Pick) return false;
    const MenuView v = m.view(now);
    if (v.rows.empty() || v.rows[0].id != card_row(m.side) || v.selected != 0) return false;
    to = {};
    to.side = m.side;
    to.scale = scale;
    for (const MenuRow& r : v.rows) to.rows.push_back({r.name, r.value, r.heading});
    for (int t : m.side_tabs()) {
        if (t == m.tab) to.tab = int(to.tabs.size());
        to.tabs.push_back(Model::tab_name(t));
    }
    return true;
}

}  // namespace kestrel_ui
