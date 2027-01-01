#pragma once
// The one owner of the HDMI sound device. What is to be heard comes to it from two sides and is added
// up here: the games' sounds (sound/voices, by the commands of the HUD's thread) and a stream somebody
// else keeps filled (Input: the air unit's microphone, live). It keeps the device as short of sound as
// it can, so that what a game asks for is heard at once.
//
// Stepped by tick(), every 2 ms (GameSound's thread; a test has its own device and clock).
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

#include "base/sound_cmd.hpp"
#include "sound/pcm_out.hpp"
#include "sound/voices.hpp"

namespace sound {

class Output {
public:
    static constexpr int kQueueMs = 8, kMostQueueMs = 24;   // written ahead; longer by 2 each time that was too short
    static constexpr int kDuckMs = 10, kBackMs = 250;       // an alarm: gone in, and back after it in
    static constexpr int kStillMs = 1000;                   // no picture of the game for so long: quiet,
    static constexpr int kLeaveMs = 10000;                  // and the device let go of
    static constexpr int kWakeMs = 600;                     // a screen says nothing for a moment after the device opened

    // A stream to be heard with the games: a PcmSink to who fills it. One writer.
    class Input : public PcmSink {
    public:
        explicit Input(Output& o) : o_(o), ring_(kRing * 2) {}
        bool open() override;                               // (it is there a moment later: ask again)
        void close() override { wanted_ = false; }
        bool is_open() const override { return wanted_ && o_.open_; }
        long delay() override;                              // what waits here (the device's own queue is not counted)
        bool restart() override { return is_open(); }
        long write(const int16_t* frames, size_t n) override;
        long buffer_frames() const override { return kRing; }
        std::string error() const { return o_.error(); }

    private:
        friend class Output;
        static constexpr uint32_t kRing = 16384;
        // The output's side: added to lr (or put there, exact). What is missing dies away and is silence.
        bool mix(float* lr, int16_t* exact, size_t frames);
        void drop() { tail_.store(head_.load(std::memory_order_acquire), std::memory_order_release); }
        Output& o_;
        std::vector<int16_t> ring_;
        std::atomic<uint32_t> head_{ 0 }, tail_{ 0 };
        std::atomic<bool> wanted_{ false };
        float last_[2] = { 0, 0 };
    };

    explicit Output(PcmSink& device) : dev_(device), live_(*this) {}
    Input& live() { return live_; }

    // ---- the HUD's thread
    // A picture of the game was drawn, with this to be heard. False: some of it found no room.
    bool post(const base::SoundList& l, uint64_t now_us);
    void still_there(uint64_t now_us) { alive_us_ = now_us; }
    // ---- any thread
    void volume(float v) { volume_ = v; }                   // of the games; 0: off
    void hush(uint64_t until_us);                           // an alarm: the games are not heard until then
    void sample() { sample_ = true; }                       // one sound, to hear how loud: once it is made and the screen is awake
    // The sounds of the game that is on, made; null: none yet. backup: for the names it has not.
    void bank(std::shared_ptr<const SoundBank> b, std::shared_ptr<const SoundBank> backup);
    // What was let go of, to be freed by the caller and not by who plays.
    void free_old();
    bool open() const { return open_; }
    // Why the device does not open, as who has it says ("": it does).
    std::string error() const { std::lock_guard<std::mutex> l(slot_mu_); return error_; }
    void error(const std::string& s) { std::lock_guard<std::mutex> l(slot_mu_); error_ = s; }

    // ---- who plays
    // False: nobody wants anything played (it need not be called soon).
    bool tick(uint64_t now_us);
    void close();
    struct Stats { uint64_t dry = 0, blocks = 0; int queue_ms = kQueueMs, voices = 0; float limited = 1; };
    Stats stats() const { return stats_; }

private:
    void shut();
    void block(uint64_t now_us, size_t frames);
    void run_all();
    void settle_all();

    PcmSink& dev_;
    Voices voices_;
    Input live_;
    std::atomic<bool> open_{ false }, sample_{ false };
    std::atomic<float> volume_{ 0 };
    std::atomic<uint64_t> alive_us_{ 0 }, hush_us_{ 0 };
    // From the HUD's thread: one writer, one reader.
    static constexpr uint32_t kCmds = 256;
    std::array<base::SoundCmd, kCmds> cmd_;
    std::atomic<uint32_t> cmd_head_{ 0 }, cmd_tail_{ 0 };
    // Another bank, and what is let go of: a slot each, never waited for by who plays.
    mutable std::mutex slot_mu_;
    bool slot_full_ = false;
    std::shared_ptr<const SoundBank> slot_[2], gone_[2];
    std::string error_;
    // Who plays, alone.
    static constexpr size_t kBlock = 96;                    // 2 ms
    float mix_[kBlock * 2];
    int16_t out_[kBlock * 2];
    float gain_ = 0, duck_ = 1, limit_ = 1;
    long queue_ = kQueueMs * PcmSink::kRate / 1000;
    uint64_t retry_us_ = 0, opened_us_ = 0, loud_us_ = 0, sample_us_ = 0;
    bool wrote_ = false;
    Stats stats_;
};

}  // namespace sound
