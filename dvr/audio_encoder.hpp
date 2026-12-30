#pragma once
// The encoder of a recording's audio track: Opus, through libopus (BSD,
// royalty-free; Buildroot's package opus - CMake finds it and defines
// KESTREL_HAVE_OPUS). One packet out for each 20 ms in; the MP4 muxer
// carries the track as an 'Opus' sample entry with its OpusSpecificBox
// (config(), the track's DSI).
//
// The sound goes in at 8 kHz mono because that is what the air unit sends
// (G.726 at 8 kHz mono, dvr/g726.hpp). In an MP4 an Opus track is always
// timed at 48 kHz, whatever went in: its timescale is kTrackTimescale and a
// packet lasts kFrameTicks of it.
//
// The encoder looks a little ahead (6.5 ms here), so what a decoder gives
// starts that much before the first sample: the OpusSpecificBox says how
// much to skip (PreSkip), and players do - a sound plays where its samples
// were put, with nothing to take off (kDelaySamples).
//
// Built without libopus, ok() is false and the recorder writes a
// video-only file exactly as before audio existed.
#include <cstddef>
#include <cstdint>
#include <vector>

namespace dvr {

class AudioEncoder {
public:
    static constexpr int kSampleRate = 8000;
    static constexpr int kChannels = 1;
    static constexpr int kBitrate = 24000;
    static constexpr int kFrameSamples = 160;        // 20 ms a packet
    static constexpr int kTrackTimescale = 48000;    // an Opus track's, always
    static constexpr int kFrameTicks = kFrameSamples * (kTrackTimescale / kSampleRate);
    // How far behind its place a sound plays unless the recorder puts it
    // earlier: nothing, the player skips the encoder's look-ahead itself.
    static constexpr int kDelaySamples = 0;

    AudioEncoder();
    ~AudioEncoder();
    AudioEncoder(const AudioEncoder&) = delete;
    AudioEncoder& operator=(const AudioEncoder&) = delete;

    bool ok() const { return handle_ != nullptr; }
    // This build has the encoder (libopus was there when it was made).
    static bool available();
    // Encode exactly kFrameSamples mono samples; one Opus packet into
    // `out` (cleared first). False on encoder failure.
    bool encode(const int16_t* pcm, std::vector<uint8_t>& out);
    // The OpusSpecificBox's contents for the MP4 track ('dOps', 11 bytes):
    // version 0, the channels, PreSkip (48 kHz samples), the input rate,
    // no gain, channel mapping family 0. Big-endian, as the box has them.
    std::vector<uint8_t> config() const;

private:
    void* handle_ = nullptr;
    int pre_skip_ = 0;   // 48 kHz samples
};

}  // namespace dvr
