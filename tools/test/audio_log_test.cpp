// Host test of radio/audio_log.hpp: the log's line for one of a link's first audio packets has the
// 8 bytes of its header and none of the sound after them.
#include <cstdio>
#include <string>

#include "radio/audio_log.hpp"

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

int main() {
    // A made-up packet: a header of 8 bytes, then "sound" that no header byte looks like.
    uint8_t packet[200];
    for (size_t k = 0; k < sizeof packet; k++) packet[k] = k < 8 ? (uint8_t)(k + 1) : (uint8_t)(0xa0 + k % 16);
    const std::string all = radio::audio_head_hex(packet, sizeof packet);
    CHECK(all == " 01 02 03 04 05 06 07 08");
    CHECK(all.find('a') == std::string::npos);                       // nothing of the sound
    CHECK(radio::audio_head_hex(packet, 32) == all && radio::audio_head_hex(packet, 9) == all && radio::audio_head_hex(packet, 8) == all);
    CHECK(radio::audio_head_hex(packet, 3) == " 01 02 03");          // one cut short: what there is of its header
    CHECK(radio::audio_head_hex(packet, 0).empty() && radio::audio_head_hex(nullptr, 0).empty());
    CHECK(radio::kAudioHeaderBytes == 8);
    std::printf(fails ? "audio_log_test: %d FAILED\n" : "audio_log_test: ok\n", fails);
    return fails ? 1 : 0;
}
