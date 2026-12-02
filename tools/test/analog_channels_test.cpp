// Unit test of system/gnd/analog_channels.hpp, the analog 5.8 GHz channel
// plan: 11 bands of 8, letters in the menu's order, the six common bands
// first; the frequencies every VTX uses (spot checks of each band's ends);
// every channel found again from its exact frequency, the first band that has
// it when two share one (and not a neighbour 1 MHz away: R3 5732 is not B1
// 5733); within 1 MHz when none is exact; nothing found off the plan.
//   cmake -DKESTREL_TESTS=ON ... && ctest
#include <cstdio>
#include <cstring>

#include "system/gnd/analog_channels.hpp"

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

int main() {
    using namespace gnd;
    CHECK(kAnalogBandCount == 11 && kAnalogCommonBands == 6);
    char letters[kAnalogBandCount + 1] = {0};
    for (int b = 0; b < kAnalogBandCount; b++) letters[b] = kAnalogBands[b].letter;
    CHECK(!strcmp(letters, "ABEFRLDUOHX"));

    // Each band's ends, as VTX tables have them.
    struct { int band, ch, mhz; } spots[] = {
        {0, 0, 5865}, {0, 7, 5725},    // A1 A8
        {1, 0, 5733}, {1, 7, 5866},    // B1 B8
        {2, 0, 5705}, {2, 7, 5945},    // E1 E8
        {3, 0, 5740}, {3, 7, 5880},    // F1 F8
        {4, 0, 5658}, {4, 7, 5917},    // R1 R8
        {5, 0, 5362}, {5, 7, 5621},    // L1 L8
        {10, 0, 4990}, {10, 7, 5200},  // X1 X8
    };
    for (auto& s : spots) CHECK(analog_channel_mhz(s.band, s.ch) == s.mhz);
    CHECK(analog_channel_mhz(-1, 0) == 0 && analog_channel_mhz(11, 0) == 0);
    CHECK(analog_channel_mhz(0, -1) == 0 && analog_channel_mhz(0, 8) == 0);

    // Every channel back from its frequency: itself, or an earlier band's
    // channel on the same frequency (F8 and R7 are both 5880: F8 is found).
    for (int b = 0; b < kAnalogBandCount; b++)
        for (int c = 0; c < 8; c++) {
            const int mhz = analog_channel_mhz(b, c);
            int fb = -1, fc = -1;
            CHECK(find_analog_channel(mhz, fb, fc));
            CHECK(fb <= b && analog_channel_mhz(fb, fc) == mhz);
            for (int e = 0; e < fb; e++)
                for (int k = 0; k < 8; k++) CHECK(analog_channel_mhz(e, k) != mhz);
        }
    int fb = -1, fc = -1;
    CHECK(find_analog_channel(5880, fb, fc) && fb == 3 && fc == 7);   // F8, not R7
    CHECK(find_analog_channel(5732, fb, fc) && fb == 4 && fc == 2);   // R3, not B1 (5733)
    CHECK(find_analog_channel(5733, fb, fc) && fb == 1 && fc == 0);   // B1
    CHECK(find_analog_channel(5726, fb, fc) && fb == 0 && fc == 7);   // A8 within 1 MHz
    CHECK(!find_analog_channel(5000, fb, fc));                        // off the plan
    CHECK(!find_analog_channel(0, fb, fc));

    if (fails) { std::printf("%d failure(s)\n", fails); return 1; }
    std::printf("analog_channels_test: ok\n");
    return 0;
}
