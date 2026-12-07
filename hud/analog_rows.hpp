#pragma once
// RADIO's analog rows as the menu holds them: Receiver (HD or ANALOG, applied
// on Enter) and, while ANALOG, the receiver's own settings (applied as they
// change, saved by the receiver).
//
// The values are the menu's, taken from the receiver once it has switched
// (seed). A change goes to the receiver only when it is a real one: the menu
// also steps a row to list its values (OSD::menu_options walks it from end to
// end), and that walk must not retune the receiver through all of them - it
// lost the picture and listed values the receiver had moved on from.
#include <cstddef>
#include <functional>

#include "system/gnd/analog.hpp"

namespace hud {

struct AnalogRows {
    // The rows' ids in RADIO's list (ar_rf_items).
    static constexpr int kReceiver = 18, kChannel = 21, kAntenna = 22, kStandard = 23, kSharpness = 24,
                         kNoiseReduction = 25, kColour = 26;
    // Frequency in 1 MHz steps; each option of system/gnd/analog_options.hpp
    // at kOptBase + its AnalogOpt.
    static constexpr int kFrequency = 30, kOptBase = 40;
    static constexpr int kFreqMin = 4990, kFreqMax = 6000;   // the band table's lowest channel to the top of 5.8
    static bool is_option(int id) { return id >= kOptBase && id < kOptBase + gnd::kAnalogOptCount; }

    int rx = 0;       // Receiver as shown: 0 HD, 1 ANALOG
    int ant = 0;      // 0 auto, 1 A, 2 B
    int standard = 0; // 0 auto, 1 NTSC, 2 PAL
    int sharp = 2;    // 0 soft .. 3 crisp
    int nr = 1, colour = 1;
    int freq = 5740;  // Frequency, MHz
    int opt[gnd::kAnalogOptCount];

    AnalogRows() { for (int i = 0; i < gnd::kAnalogOptCount; i++) opt[i] = gnd::kAnalogOpts[i].def; }

    // The receiver's values, once it is ON or OFF.
    void seed(const gnd::AnalogState& s);
    // Its settings changed by the receiver itself (a preset loaded, the
    // picture reset, the channel page's tuning): the rows follow.
    void follow(const gnd::AnalogState& s);
    // One press on row id. step(v, dir, n) is the menu's own (wrapping, or
    // stopping at the ends while it walks a row); apply: a real change, told
    // to the receiver (false while the menu walks). Receiver is never told:
    // Enter switches (OSD::analog_switch). False: not one of these rows.
    bool change(int id, int dir, const std::function<int(int, int, int)>& step, bool apply, gnd::Analog* a);
    // The row's value as the menu shows it ("< ANALOG >"). False: not one of these rows.
    bool value(int id, char* buf, size_t cap) const;
};

}  // namespace hud
