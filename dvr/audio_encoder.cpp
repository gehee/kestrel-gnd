#include "dvr/audio_encoder.hpp"

#include <cstdio>

#ifdef KESTREL_HAVE_OPUS
#include <opus/opus.h>
#endif

namespace dvr {

std::vector<uint8_t> AudioEncoder::config() const {
    return {0,
            uint8_t(kChannels),
            uint8_t(pre_skip_ >> 8), uint8_t(pre_skip_),
            uint8_t(uint32_t(kSampleRate) >> 24), uint8_t(kSampleRate >> 16), uint8_t(kSampleRate >> 8), uint8_t(kSampleRate),
            0, 0,
            0};
}

#ifdef KESTREL_HAVE_OPUS
bool AudioEncoder::available() { return true; }

AudioEncoder::AudioEncoder() {
    int err = 0;
    // AUDIO, not VOIP: a quad's microphone hears motors and wind more than
    // speech. Complexity 5: at 8 kHz mono it costs next to nothing, and the
    // AR9311 receivers have little to spare.
    OpusEncoder* e = opus_encoder_create(kSampleRate, kChannels, OPUS_APPLICATION_AUDIO, &err);
    if (!e || err != OPUS_OK) {
        printf("DVR: Opus encoder init failed (%d)\n", err);
        if (e) opus_encoder_destroy(e);
        return;
    }
    opus_int32 ahead = 0;
    if (opus_encoder_ctl(e, OPUS_SET_BITRATE(kBitrate)) != OPUS_OK || opus_encoder_ctl(e, OPUS_SET_COMPLEXITY(5)) != OPUS_OK ||
        opus_encoder_ctl(e, OPUS_GET_LOOKAHEAD(&ahead)) != OPUS_OK) {
        printf("DVR: Opus encoder parameters rejected (%d Hz %d ch %d bps)\n", kSampleRate, kChannels, kBitrate);
        opus_encoder_destroy(e);
        return;
    }
    pre_skip_ = int(ahead) * (kTrackTimescale / kSampleRate);
    handle_ = e;
}

AudioEncoder::~AudioEncoder() {
    if (handle_) opus_encoder_destroy(static_cast<OpusEncoder*>(handle_));
}

bool AudioEncoder::encode(const int16_t* pcm, std::vector<uint8_t>& out) {
    out.clear();
    if (!handle_) return false;
    uint8_t buf[1500];
    const opus_int32 n = opus_encode(static_cast<OpusEncoder*>(handle_), pcm, kFrameSamples, buf, sizeof buf);
    if (n <= 0) return false;
    out.assign(buf, buf + n);
    return true;
}
#else
// No libopus in this build: ok() stays false, recordings are video-only
// (audio_encoder.hpp).
bool AudioEncoder::available() { return false; }
AudioEncoder::AudioEncoder() = default;
AudioEncoder::~AudioEncoder() = default;
bool AudioEncoder::encode(const int16_t*, std::vector<uint8_t>& out) {
    out.clear();
    return false;
}
#endif

}  // namespace dvr
