#pragma once
// The trick library (HUD > Trick Score > Trick Library): each trick the detector reads, how it is
// flown, and a script of the turn rates and thrust that flies it. The same script animates the
// library's quad (fly_move) and is flown through the detector by tools/test/tricks_test.cpp, so
// what the library shows is what the detector reads, by test.
#include <cstddef>
#include <vector>

#include "motion/tricks.hpp"

namespace motion {

// A stretch of a move: this long, turning at these rates - pitch (+ nose up), yaw (+ to the
// right), roll (+ right side down), deg/s, each ramped in and out over 40 ms - with this thrust
// (g, along the aircraft's up).
struct MoveSeg {
    int ms;
    float pitch, yaw, roll;
    float thrust;
};

struct TrickMove {
    const char* id;          // settings keys: trick_landed_<id>, trick_turns_<id>
    TrickKind kind;
    int dir;                 // the way round the name says (BACKFLIP +1, FRONT FLIP -1), else 1
    bool multi;              // doubles and triples are tricks too
    float fwd;               // m/s along the nose for a move that goes somewhere; 0: in place
    const char* how;         // how to fly it
    const char* reads;       // what the detector looks for
    std::vector<MoveSeg> segs;
};

// The library, in the menu's order.
const std::vector<TrickMove>& trick_moves();
// Which entry a trick landed is (any number of turns); -1 if none.
int trick_move_index(TrickKind kind, int dir);
// Its name and points as one turn.
void trick_move_name(const TrickMove& m, char* out, size_t cap);
int trick_move_points(const TrickMove& m, int turns = 1);
// How hard it is to learn: 0 beginner, 1 intermediate, 2 advanced.
int trick_move_level(const TrickMove& m);
// The next count to aim for after `landed`: 1, 5, 10, 25, 50, 100, 250, then each 250 more.
int trick_move_goal(int landed);

// One moment of the animation: attitude (world from body, row-major; body and world x right,
// y up, z ahead), position (m), and the sticks' rates and thrust then (for the stick diagrams).
struct MovePose {
    float R[9];
    float p[3];
    float pitch, yaw, roll, thrust;
};
// The move flown at hz poses a second. A move that goes somewhere follows its nose (a pitch turn
// is a loop); one in place stays put but for a small hop from its thrust.
std::vector<MovePose> fly_move(const TrickMove& m, int hz);

}  // namespace motion
