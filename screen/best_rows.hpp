#pragma once
// The two rows that open Best Settings' card, the same on every receiver:
// DISPLAY > Screen Mode and VIDEO > Video Mode, each reading its own half.
#include "screen/best_flow.hpp"
#include "ui/backend_state.hpp"

namespace screen::best {

// After the receiver controls' own, whose Video Mode this takes the place of.
// ready: false while something else has the screen (a calibration, a trial).
inline void best_rows(kestrel_ui::BackendState& b, const Flow& flow, bool ready) {
    const auto open = [&](kestrel_ui::ReceiverControl& c, int side) {
        c = {};
        c.known = c.action = true;
        c.enabled = ready;
        c.text = flow.row_text(side);
        c.hint = "ENTER: OPEN";
        c.help = flow.row_help(side);
        if (flow.out_of_step()) c.warning = kOutOfStepWarning;
    };
    open(b.controls["screen_mode"], 0);
    if (b.controls["screen_mode"].text.empty()) b.controls["screen_mode"].text = "--";
    // Not until the air unit's modes are known: "--", as its other rows.
    if (const auto v = b.controls.find("Video Mode"); v != b.controls.end() && !flow.row_text(1).empty()) open(v->second, 1);
}

}  // namespace screen::best
