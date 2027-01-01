#pragma once
// The air unit's sound that came in the video (kestrel-air-AUD1 messages,
// dvr/rec_tracks.hpp), onto a recording's timeline.
//
// SoundPlacer says where each message's samples go: every message tells when
// its first sample was captured against the picture it rode with, both on the
// air unit's one clock, so given that picture's time in the file the sound's
// place is known outright - no clocks compared. Sound the link lost is a jump
// in the sample numbers, filled with silence; sound out of place by more than
// the caller's slack is put back (silence, or samples dropped); and what the
// encoder delays a sound by, where it does (AudioEncoder::kDelaySamples), is
// taken off.
//
// PictureSound is a file's whole audio from it: placed, encoded to Opus and
// written to its CameraTrack - the VRX Pro's recordings (dvr/dvr.cpp). A
// recording of the camera's stream gets each message from the picture it
// rode with (the track hands it over, with that picture's time); a recording
// of the screen has none of those pictures, and takes the messages with when
// they arrived. The AR9311s' StreamRecorder uses the placer alone, beside
// its own path for stock's packets.
#include "dvr/audio_encoder.hpp"
#include "dvr/g726.hpp"
#include "dvr/rec_tracks.hpp"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <vector>

namespace dvr {

class CameraTrack;

struct SoundPlacer {
    G726Decoder24k g726;
    int64_t placed = 0;         // samples on the file's timeline so far, silence and all
    uint32_t next_sample = 0;   // the air unit's number for the sample after the last it sent
    bool numbered = false;
    bool started = false;       // the file has its first sound
    int64_t first_ms = 0;       // where that went, ms into the file
    // Counts, over the recorder's life: messages, samples, samples the link
    // lost, times the sound was put back in place, messages of another codec.
    uint64_t msgs = 0, samples = 0, lost = 0, moved = 0, other_codec = 0;
    std::vector<int16_t> pcm;
    // The most silence one message puts on the timeline, whatever it says: 30 s.
    static constexpr int64_t kMostPad = 30 * AudioEncoder::kSampleRate;

    // A new file: its timeline from 0.
    void reset() {
        g726.reset();
        placed = 0;
        numbered = started = false;
    }

    // One message, `at` the file's time (90 kHz) of the picture it rode with:
    // push(sample) for each sample that goes on the timeline, silence
    // included, in order. slack: how many samples out of place it may be
    // before it is put back. False: nothing of it was used.
    template <class Push>
    bool place(const rec::AudioMsg& m, uint64_t at, int slack, Push&& push) {
        if (m.codec != 3) { ++other_codec; return false; }
        ++msgs;
        // A number that goes back is a new capture on the air unit: its
        // encoder started again, so this decoder does.
        const int32_t gap = numbered ? int32_t(m.first - next_sample) : 0;
        if (gap < 0) g726.reset();
        pcm.resize(m.samples);
        const size_t n = g726.decode(m.codes.data(), m.codes.size(), pcm.data());
        next_sample = m.first + uint32_t(n);
        numbered = true;
        samples += n;
        // Where its first sample belongs, in samples from the file's start.
        const int64_t want = int64_t(at) * AudioEncoder::kSampleRate / 90000 +
                             int64_t(m.dt_us) * AudioEncoder::kSampleRate / 1000000 - AudioEncoder::kDelaySamples;
        int64_t pad = 0;
        size_t skip = 0;
        if (!started) {
            // The file's first sound: exactly there. What is from before
            // its first picture has no place in it.
            if (want + int64_t(n) <= 0) return false;
            // No more silence from one message than from any later one:
            // the next ones put the rest, a sound late into the file still
            // lands in its place.
            if (want < 0) skip = size_t(-want); else pad = std::min<int64_t>(want, kMostPad);
            started = true;
            first_ms = (want + AudioEncoder::kDelaySamples) * 1000 / AudioEncoder::kSampleRate;
        } else {
            // Then one sample after another. Out of place by more than the
            // slack (pictures lost, or the microphone's clock and the
            // camera's drifting apart over a long recording): back in place.
            // A smaller loss: its own length of silence.
            const int64_t off = want - placed;
            if (off > slack || off < -slack) {
                if (off > 0) pad = std::min<int64_t>(off, kMostPad);
                else skip = std::min<size_t>(n, size_t(-off));
                if (gap <= 0) ++moved;
            } else if (gap > 0) {
                pad = std::min<int64_t>(gap, slack);
            }
            if (gap > 0) lost += uint64_t(gap);
        }
        for (int64_t i = 0; i < pad; i++) push(int16_t(0));
        for (size_t i = skip; i < n; i++) push(pcm[i]);
        placed += pad + int64_t(n - skip);
        return true;
    }
};

class PictureSound {
public:
    // How far out of place a sound may be before it is put back: 60 ms where
    // its picture's own time is known, 120 ms where only its arrival is.
    static constexpr int kSlack = 480, kArrivalSlack = 960;

    // Before the track's open(), for each file. on, and the encoder in
    // this build: the file gets an audio track, and the track hands over the
    // sound of the pictures written to it and says when it closes. Otherwise
    // no audio track, and the sound the pictures came with is dropped (the
    // track cuts it off them either way).
    void attach(CameraTrack& track, bool on);
    // A screen recording's: one message and when it arrived (rec_now_us()),
    // from the thread that writes the track's pictures.
    void arrived(const rec::AudioMsg& m, uint64_t mono_us);
    bool on() const { return enc_ != nullptr; }
    uint64_t frames() const { return frames_; }   // Opus packets written, all files

private:
    void take(const rec::AudioMsg& m, uint64_t at, int slack);
    void encode(bool flush);
    void finish();

    CameraTrack* track_ = nullptr;
    std::unique_ptr<AudioEncoder> enc_;
    SoundPlacer placer_;
    std::vector<int16_t> pcm_;      // placed, waiting for a whole packet
    std::vector<uint8_t> frame_;
    uint64_t frames_ = 0, file_frames_ = 0;
    bool refused_ = false;          // the muxer refused a frame: said once, no more written to this file
    bool said_ = false;
};

}  // namespace dvr
