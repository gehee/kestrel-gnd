#pragma once
// What just happened in a game, for the ears: one word for each kind of thing, the same in every
// game. The game says it once, as it happens (ar::Game::cue, a mod's sound.play); the session
// gathers it (Session::take_cues) and whoever has something to play it on plays it (ar/sounds.hpp
// has what each sounds like). A set of them is a number, a bit each: nothing is allocated, and one
// said twice in a picture is heard once.
#include <cstdint>
#include <cstring>

namespace ar {

// The later in this list, the more it matters: of several at once, a beeper plays the last.
enum class Cue : uint8_t {
    kShot,       // the quad's gun fired
    kHit,        // and hit
    kCount,      // three, two, one
    kPass,       // through a gate, a ring, a gap
    kPoint,      // something taken, or worth points by itself
    kBonus,      // more than that: a chain, full points
    kAimed,      // something takes aim at the quad
    kWave,       // the next wave comes
    kDown,       // a machine is downed
    kGo,         // the run, or the lap, begins
    kLap,        // a lap is done
    kMiss,       // missed, or too late
    kHurt,       // the quad was hit
    kCrash,      // through a wall, into the rock
    kDone,       // the run is done
    kBest,       // better than ever before
    kOver,       // the run is over: lost
    kCues
};
using CueSet = uint32_t;
constexpr int kCueCount = (int)Cue::kCues;
static_assert(kCueCount <= 32, "a bit each");
constexpr CueSet cue_bit(Cue c) { return 1u << (int)c; }

// As a mod's script has them: sound.play("pass").
constexpr const char* const kCueNames[kCueCount] = { "shot", "hit", "count", "pass", "point", "bonus", "aimed", "wave", "down", "go", "lap", "miss",
                                                     "hurt", "crash", "done", "best", "over" };
inline int cue_named(const char* name) {   // -1: there is none
    for (int i = 0; i < kCueCount; i++)
        if (!std::strcmp(kCueNames[i], name)) return i;
    return -1;
}
// The one that matters most; -1: none.
constexpr int cue_first(CueSet s) {
    int top = -1;
    for (int i = 0; i < kCueCount; i++)
        if (s >> i & 1) top = i;
    return top;
}

}  // namespace ar
