#pragma once
// The sounds that play now, added up: a fixed number of them, no allocation, no lock. Each has its own
// loudness, place and pitch, eased so that no change clicks. One thread's (sound/game_sound's output).
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

#include "base/sound_cmd.hpp"
#include "synth/sound_set.hpp"

namespace sound {

class Voices {
public:
    static constexpr int kMost = 24;              // heard at once; one more takes the place of the one that matters least
    static constexpr int kMostSame = 6;           // of one sound
    static constexpr int kSpare = 8;              // and those on their way out
    static constexpr int kSameFrames = 480;       // the same sound again within 10 ms is heard once, the louder
    static constexpr int kEaseFrames = 240;       // a change takes 5 ms

    // Another mod's sounds: what plays dies away first. The one before is given back by old() once it is let go of.
    // backup: for a name the first has not. (Until it comes, after SoundCmd::kNew, what is to go round is remembered.)
    void bank(std::shared_ptr<const SoundBank> b, std::shared_ptr<const SoundBank> backup);
    bool knows(const char* name) const { return !next_wait_ && ((bank_ && bank_->find(name)) || (backup_ && backup_->find(name))); }
    bool changing() const { return next_wait_; }
    bool has_old() const { return old_ != nullptr || old_backup_ != nullptr; }
    void take_old(std::shared_ptr<const SoundBank>* a, std::shared_ptr<const SoundBank>* b) { *a = std::move(old_); *b = std::move(old_backup_); }

    void run(const base::SoundCmd& c);
    void stop_all(float seconds);
    void drop_once() { for (Voice& v : v_) if (v.pcm && !v.loop) v.pcm = nullptr; }   // (not heard: at once)
    // Added to left and right (1.0: all there is). False: nothing plays.
    bool mix(float* lr, size_t frames);
    int playing() const;

private:
    struct Voice {
        const Pcm* pcm = nullptr;
        double at = 0;
        double step = 1, step_to = 1;
        float l = 0, r = 0, l_to = 0, r_to = 0;   // loudness each side now, and where it is going
        float out = 1, out_step = 0;              // dying away: so much a frame
        uint32_t id = 0, born = 0;
        bool loop = false;
        bool fresh = false;                       // its first frames: up over half a millisecond
    };
    static void place(Voice* v, const base::SoundCmd& c);
    void begin(const Pcm* p, const base::SoundCmd& c);
    void change(std::shared_ptr<const SoundBank> b, std::shared_ptr<const SoundBank> backup, bool ready);
    void end(Voice* v, float seconds);
    bool one(Voice* v, float* lr, size_t frames);

    std::array<Voice, kMost + kSpare> v_;
    std::shared_ptr<const SoundBank> bank_, backup_, next_, next_backup_, old_, old_backup_;
    bool next_wait_ = false, next_ready_ = false, ready_ = false;
    uint32_t births_ = 0;
    // What was asked to go round while the bank was not there yet.
    std::array<base::SoundCmd, 8> wait_;
    int n_wait_ = 0;
};

}  // namespace sound
