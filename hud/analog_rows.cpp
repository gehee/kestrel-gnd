#include "hud/analog_rows.hpp"

#include <algorithm>
#include <cstdio>

namespace hud {

namespace {
const char* const kRx[] = {"HD", "ANALOG"};
const char* const kAnt[] = {"AUTO", "A", "B"};
const char* const kStd[] = {"AUTO", "NTSC", "PAL"};
const char* const kSharp[] = {"SOFT", "MEDIUM", "SHARP", "CRISP"};
}  // namespace

void AnalogRows::seed(const gnd::AnalogState& s) {
    rx = s.mode == gnd::ANALOG_ON ? 1 : 0;
    ant = s.ant_mode;
    standard = s.standard;
    sharp = s.sharpness;
    nr = s.noise_reduction ? 1 : 0;
    colour = s.colour ? 1 : 0;
    follow(s);
}

void AnalogRows::follow(const gnd::AnalogState& s) {
    sharp = s.sharpness;
    nr = s.noise_reduction ? 1 : 0;
    colour = s.colour ? 1 : 0;
    if (s.freq_mhz > 0) freq = s.freq_mhz;
    for (int i = 0; i < gnd::kAnalogOptCount; i++) opt[i] = s.opt[i];
}

bool AnalogRows::change(int id, int dir, const std::function<int(int, int, int)>& step, bool apply, gnd::Analog* a) {
    const bool tell = apply && a;
    switch (id) {
    case kReceiver: rx = step(rx, dir, 2); return true;
    case kAntenna: ant = step(ant, dir, 3); if (tell) a->set_antenna(ant); return true;
    case kStandard: standard = step(standard, dir, 3); if (tell) a->set_standard(standard); return true;
    case kSharpness: sharp = step(sharp, dir, 4); if (tell) a->set_sharpness(sharp); return true;
    case kNoiseReduction: nr = step(nr, dir, 2); if (tell) a->set_noise_reduction(nr != 0); return true;
    case kColour: colour = step(colour, dir, 2); if (tell) a->set_colour(colour != 0); return true;
    case kFrequency:
        freq = kFreqMin + step(std::clamp(freq, kFreqMin, kFreqMax) - kFreqMin, dir, kFreqMax - kFreqMin + 1);
        if (tell) a->tune(freq);
        return true;
    default: break;
    }
    if (!is_option(id)) return false;
    const int i = id - kOptBase;
    const gnd::AnalogOptInfo& o = gnd::kAnalogOpts[i];
    const int n = (o.max - o.min) / o.step + 1;
    const int at = (std::clamp(opt[i], o.min, o.max) - o.min) / o.step;
    opt[i] = o.min + step(at, dir, n) * o.step;
    if (tell) a->set_option(i, opt[i]);
    return true;
}

bool AnalogRows::value(int id, char* buf, size_t cap) const {
    const char* v;
    switch (id) {
    case kReceiver: v = kRx[rx ? 1 : 0]; break;
    case kAntenna: v = kAnt[std::clamp(ant, 0, 2)]; break;
    case kStandard: v = kStd[std::clamp(standard, 0, 2)]; break;
    case kSharpness: v = kSharp[std::clamp(sharp, 0, 3)]; break;
    case kNoiseReduction: v = nr ? "ON" : "OFF"; break;
    case kColour: v = colour ? "ON" : "OFF"; break;
    case kFrequency: snprintf(buf, cap, "< %d MHz >", freq); return true;
    default:
        if (!is_option(id)) return false;
        gnd::analog_opt_text(id - kOptBase, opt[id - kOptBase], buf, cap);
        return true;
    }
    snprintf(buf, cap, "< %s >", v);
    return true;
}

}  // namespace hud
