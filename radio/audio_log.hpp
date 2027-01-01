#pragma once
// What the log says of one of the first audio packets of a link (Ar8030Link::emit_audio): the bytes of
// its 8-byte header, so that a first test with an air unit can check the header against the stock
// format. None of what follows them: that is the microphone's sound, and the log is served over HTTP
// and passed around.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>

namespace radio {

constexpr size_t kAudioHeaderBytes = 8;

inline std::string audio_head_hex(const uint8_t* data, size_t len) {
    std::string out;
    char b[4];
    for (size_t k = 0; k < len && k < kAudioHeaderBytes; k++) {
        std::snprintf(b, sizeof b, " %02x", data[k]);
        out += b;
    }
    return out;
}

}  // namespace radio
