#pragma once
// The ghost lines (AR panel > Ghost Lines): the way the last flights went, as faint lines of light
// where they were flown, brighter spots running along them the way the quad went. Kept while the
// goggles are on, over a change of battery; a place is only taken with the heading known.
#include <vector>

#include "ar/draw.hpp"
#include "ar/pose.hpp"

namespace ar {

struct SceneState;

class GhostLines {
public:
    static constexpr int kFlights = 3;          // the last ones, besides the one in the air
    static constexpr int kPoints = 4096;        // of one flight; full, every second one goes
    static constexpr double kFirstGapM = 2.0;   // from one to the next
    static constexpr double kJumpM = 15.0;      // further than this between two pictures: not flown, no line
    static constexpr double kLeastM = 30.0;     // a flight shorter than this is not one to keep

    // The quad, all of its pose known, armed.
    void add(const Pose& p);
    // Armed, landed, or the clock started over: what was flown is the last flight now.
    void end();
    void clear();
    int flights() const { return n_; }
    // The flight `back` before the last one (0: the last).
    int points(int back) const { return back < n_ ? (int)of(back).at.size() : 0; }
    double gap(int back) const { return back < n_ ? of(back).gap : 0; }

    // The last `flights` of them, near the quad: the older the fainter.
    void draw(const Pen& pen, double t, int flights, const SceneState& st);

private:
    static constexpr int kBlock = 32;           // points looked at together: all too far off, none is
    struct P { float x, y, z; bool first; };    // first: no line to it from the one before
    struct Box { float lo[3], hi[3]; };
    struct Flight {
        std::vector<P> at;
        std::vector<Box> box;                   // of each block
        double gap = kFirstGapM, length = 0;
        void put(const P& p);
        void smooth();
        void clear() { at.clear(); box.clear(); gap = kFirstGapM; length = 0; }
    };
    const Flight& of(int back) const { return f_[(now_ - 1 - back + 2 * (kFlights + 1)) % (kFlights + 1)]; }

    Flight f_[kFlights + 1];                    // a ring; f_[now_] is being flown
    int now_ = 0, n_ = 0;
    bool seen_ = false;
    Vec3 last_;                                 // the place at the last picture
    bool broken_ = true;
    double reach_ = 80;                         // how far off they are drawn now: less where there are many
};

}  // namespace ar
