#pragma once
// The air unit's microphone, live on the HDMI screen (DISPLAY > HDMI Sound).
//
// The sound comes with each picture (the "kestrel-air-AUD1" SEI,
// dvr/rec_tracks.hpp): 8 kHz mono G.726, captured in the 10 ms around its
// picture. It is decoded, brought to 48 kHz and written to the one owner of
// the HDMI sound device (sound/output.hpp) as it arrives, with a small cushion
// queued under it. An AR game's sounds are added up with it there.
//
// With the picture, as near as sound can be. A picture that comes late is
// shown late and no one hears it; sound has to go on without a gap, so it
// plays from a cushion as long as pictures come unevenly, and is heard that
// much after its picture is seen (less the few ms the picture takes to reach
// the screen). The cushion starts at kMinMs and finds its own length:
//  - it ran out while pictures were only late (sound again within
//    kJitterMs): kGrowMs longer, up to kMaxMs;
//  - ten seconds in which it never came near running out: 2 ms shorter;
//  - the microphone's clock and the screen's are not one clock: the
//    resampler's step is trimmed, at most half a percent, towards the target,
//    and the drift between the two is learnt;
//  - sound that comes in a burst after a stall would leave it long for
//    good: what is over the target by more than kSlackMs is dropped.
// With nothing to play the output is kept running on silence, so a screen
// that mutes a stopped stream does not swallow the next sound's start, and
// sound comes back in over a few ms, not with a click.
//
// A link too bad to carry it is not played in pieces: sound is muted when
// less than kMuteUnder % of a second's sound came, and back once a whole
// second came whole (kPlayOver %) - which is also how it starts.
//
// LivePlayer is all of that on a PcmSink (a test steps it with its own);
// LiveSound is the receiver's one player: its thread, its way into the output, and
// what the radio and the menu call.
#include <atomic>
#include <cstdint>
#include <memory>
#include <thread>
#include <vector>

#include "base/bus.hpp"
#include "dvr/g726.hpp"
#include "dvr/rec_tracks.hpp"
#include "sound/output.hpp"
#include "sound/pcm_out.hpp"
#include "sound/resampler.hpp"

namespace sound {

class LivePlayer {
public:
    static constexpr int kInRate = 8000;
    static constexpr int kMinMs = 20, kMaxMs = 80;   // the cushion's target: where it starts, how long it may get
    static constexpr int kGrowMs = 10;     // longer by this when it ran out on late pictures
    static constexpr int kJitterMs = 200;  // sound again within this: pictures were late, not gone
    static constexpr int kLowMs = 8;       // under this with nothing to play: it ran out, silence up to the target
    static constexpr int kSlackMs = 30;    // over the target by more: the excess is dropped
    static constexpr int kFadeMs = 5;      // sound comes back in over this
    static constexpr int kMuteUnder = 75, kPlayOver = 97;   // % of a second's sound that came
    static constexpr double kMaxTrim = 0.005;

    explicit LivePlayer(PcmSink& sink) : sink_(sink) {}

    // The radio's thread: one message of sound. Never waits.
    void push(const dvr::rec::AudioMsg& m);
    // The player's thread, every few ms: what came since goes out. on: the
    // setting; off closes the device. now_us: a steady clock.
    void tick(bool on, uint64_t now_us);

    struct Stats {
        uint64_t msgs = 0, samples = 0, lost = 0;       // in: messages, samples, samples the link lost
        uint64_t overflow = 0;                          // samples the player's thread was too late for
        uint64_t played = 0, dropped = 0;               // out, 48 kHz frames: written, dropped as excess
        uint64_t silence = 0;                           // frames of silence written under it
        uint64_t dry = 0;                               // times the cushion ran out while playing
        uint64_t mutes = 0;                             // times a bad link muted it
        bool muted = true;                              // not playing: no whole second of sound yet, or a bad link
        int came = 0;                                   // % of the last second's sound that came
        int target_ms = kMinMs;                         // the cushion's target now
        long low = -1;                                  // the least the cushion held before a write, since reviewed (frames)
        double trim = 0;                                // the resampler's trim now
        long delay = -1;                                // the cushion now, frames
    };
    Stats stats() const { return stats_; }

private:
    void silence(long frames);
    long out(const int16_t* mono, size_t n);

    PcmSink& sink_;
    // In, the radio's thread.
    dvr::G726Decoder24k g726_;
    uint32_t next_sample_ = 0;
    bool numbered_ = false;
    std::vector<int16_t> pcm_;
    // Between the two: one writer, one reader.
    static constexpr uint32_t kRing = 16384;   // 2 s
    int16_t ring_[kRing];
    std::atomic<uint32_t> head_{0}, tail_{0};
    std::atomic<uint64_t> in_msgs_{0}, in_samples_{0}, in_lost_{0}, in_overflow_{0};
    // Out, the player's thread.
    Resampler resampler_;
    std::vector<int16_t> in_, mono_, stereo_;
    uint64_t retry_us_ = 0;
    bool was_on_ = false, playing_ = false;
    double avg_delay_ = 0, trim_ = 0;
    double drift_ = 0;               // the trim that holds the cushion still: the two clocks' drift
    uint64_t ctl_us_ = 0;
    int target_ms_ = kMinMs;
    long fade_ = 0;                  // frames of the fade-in still to come
    uint64_t ran_out_us_ = 0;        // when the cushion last ran out while playing (0: it has not since sound came back)
    uint64_t review_us_ = 0;         // when the target was last looked at
    bool ran_out_since_ = false;     // ... and whether it ran out since
    long low_seen_ = -1;             // the least it held before a write since then
    // How much of each 100 ms of sound came: the last second's, whole slices only.
    static constexpr int kSlices = 11;
    uint32_t slice_[kSlices] = {};
    uint64_t slice_at_ = 0;
    bool muted_ = true;
    Stats stats_;
};

class LiveSound : public bus::VideoSink {
public:
    static LiveSound& instance();
    // This box has an HDMI sound output.
    static bool available();

    // The setting (sound::setting::hdmi_sound), from the settings file at
    // the start and from the menu.
    void set_on(bool on) { on_.store(on); }
    bool on() const { return on_.load(); }
    // The air unit's sound is wanted for it right now.
    bool wants_sound() const { return on() && running_.load(); }

    // Its thread: started with the radio's link, stopped with it.
    void start();
    void stop();

    // The radio's thread: every suffix SEI of the stream; the sound's are taken.
    void on_suffix_sei(const uint8_t* nal, size_t len, uint64_t pts) override;
    bool wants_pictures() const override { return false; }

private:
    LiveSound();
    void run();

    Output::Input& pcm_;
    LivePlayer player_{pcm_};
    std::vector<dvr::rec::AudioMsg> msgs_;   // the radio's thread
    std::atomic<bool> on_{false}, running_{false}, quit_{false};
    std::thread thread_;
};

}  // namespace sound
