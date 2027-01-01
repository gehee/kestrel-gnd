#pragma once
// What a game wants heard: a sound of its mod's by name, once or round and round, and what changes in
// one that plays. A game says it as it happens (ar::Game, sound.play in a mod's script), the session
// gathers it, and sound/game_sound plays it over HDMI. Nothing here allocates.
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace base {

struct SoundCmd {
    // kStop with no id: all that goes round. kNew: another game's sounds are coming, and these end.
    enum Op : uint8_t { kPlay, kSet, kStop, kNew };
    static constexpr int kMostName = 24;     // letters
    Op op = kPlay;
    bool loop = false;                       // round and round until it is stopped
    uint32_t id = 0;                         // which one it is, to change it later; 0: nobody will
    char name[kMostName + 1] = "";
    float volume = 1, pan = 0, pitch = 0;    // 0 to 1; -1 left to 1 right; semitones
    float seconds = 0;                       // kStop: dies away over
    void call(const char* n) { std::strncpy(name, n, kMostName); name[kMostName] = 0; }
};

// Those of one picture, in order. A change to a sound that is in it already is made there, and with it
// full, one more that is played once is left out.
class SoundList {
public:
    static constexpr int kMost = 48;
    void add(const SoundCmd& c) {
        if (c.op != SoundCmd::kPlay)
            for (int i = n_ - 1; i >= 0; i--) {
                SoundCmd& e = at_[(size_t)i];
                if (e.op == SoundCmd::kNew || (e.op == SoundCmd::kStop && !e.id)) break;
                if (e.id != c.id || !c.id) continue;
                if (e.op == SoundCmd::kStop) return;                       // (it is over)
                if (c.op == SoundCmd::kStop) break;
                e.volume = c.volume; e.pan = c.pan; e.pitch = c.pitch;
                return;
            }
        if (n_ == kMost && (c.loop || c.op >= SoundCmd::kStop)) settle();  // (one of these has to be heard of)
        if (n_ < kMost) at_[(size_t)n_++] = c;
    }
    void play(const char* name) { SoundCmd c; c.call(name); add(c); }
    // Another's after these, and that one empty.
    void take(SoundList* o) { for (const SoundCmd& c : *o) add(c); o->clear(); }
    // Of what was not heard (a flight run through faster than it was flown): what still goes round, and
    // the ends of what may have been begun before.
    void settle() {
        int k = 0;
        for (int i = 0; i < n_; i++) {
            const SoundCmd c = at_[(size_t)i];
            if (c.op == SoundCmd::kPlay && !c.loop) continue;
            if (c.op == SoundCmd::kNew || (c.op == SoundCmd::kStop && !c.id)) k = 0;   // (nothing before it counts)
            if (c.op == SoundCmd::kStop && c.id) {
                bool here = false;
                for (int j = 0; j < k && !here; j++)
                    if (at_[(size_t)j].id == c.id && at_[(size_t)j].op == SoundCmd::kPlay) {
                        for (int m = j + 1; m < k; m++) at_[(size_t)m - 1] = at_[(size_t)m];
                        k--;
                        here = true;
                    }
                if (here) continue;
            }
            at_[(size_t)k++] = c;
        }
        n_ = k;
    }
    void clear() { n_ = 0; }
    int size() const { return n_; }
    const SoundCmd* begin() const { return at_.data(); }
    const SoundCmd* end() const { return at_.data() + n_; }

private:
    std::array<SoundCmd, kMost> at_;
    int n_ = 0;
};

}  // namespace base
