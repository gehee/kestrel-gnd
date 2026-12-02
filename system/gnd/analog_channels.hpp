#pragma once
// The analog 5.8 GHz channel plan: 11 bands of 8 channels, the frequencies
// every analog VTX and receiver uses (bands A B E F R L are the common six).
#include <cstdint>

namespace gnd {

struct AnalogBand {
    char letter;
    const char* name;
    int16_t mhz[8];
};

inline constexpr int kAnalogBandCount = 11;
inline constexpr int kAnalogCommonBands = 6;   // A B E F R L: the first six
inline constexpr AnalogBand kAnalogBands[kAnalogBandCount] = {
    {'A', "BOSCAM A", {5865, 5845, 5825, 5805, 5785, 5765, 5745, 5725}},
    {'B', "BOSCAM B", {5733, 5752, 5771, 5790, 5809, 5828, 5847, 5866}},
    {'E', "BOSCAM E", {5705, 5685, 5665, 5645, 5885, 5905, 5925, 5945}},
    {'F', "FATSHARK", {5740, 5760, 5780, 5800, 5820, 5840, 5860, 5880}},
    {'R', "RACEBAND", {5658, 5695, 5732, 5769, 5806, 5843, 5880, 5917}},
    {'L', "LOWRACE",  {5362, 5399, 5436, 5473, 5510, 5547, 5584, 5621}},
    {'D', "LOW 2",    {5333, 5373, 5413, 5453, 5493, 5533, 5573, 5613}},
    {'U', "EXT U",    {5325, 5348, 5366, 5384, 5402, 5420, 5438, 5456}},
    {'O', "EXT O",    {5474, 5492, 5510, 5528, 5546, 5564, 5582, 5600}},
    {'H', "EXT H",    {5653, 5693, 5733, 5773, 5813, 5853, 5893, 5933}},
    {'X', "EXT X",    {4990, 5020, 5050, 5080, 5110, 5140, 5170, 5200}},
};

inline int analog_channel_mhz(int band, int ch) {
    return band >= 0 && band < kAnalogBandCount && ch >= 0 && ch < 8 ? kAnalogBands[band].mhz[ch] : 0;
}
// The first band and channel on this frequency, else the first within 1 MHz
// of it; false if none. (Exact first: some channels are 1 MHz apart - R3 5732
// and B1 5733 - and each must be found as itself.)
inline bool find_analog_channel(int mhz, int& band, int& ch) {
    for (int tol = 0; tol <= 1; tol++)
        for (int b = 0; b < kAnalogBandCount; b++)
            for (int c = 0; c < 8; c++)
                if (kAnalogBands[b].mhz[c] >= mhz - tol && kAnalogBands[b].mhz[c] <= mhz + tol) { band = b; ch = c; return true; }
    return false;
}

}  // namespace gnd
