#pragma once
// The mini-map (AR panel > Mini-map): from above, north up, home in the middle - the way flown,
// the gates or the game's targets, and the quad with its heading. Once the video is lost it
// stays, with the place the quad was last seen and how far that is from home.
#include <cstdint>

#include "ar/area.hpp"
#include "ar/draw.hpp"
#include "ar/pose.hpp"

namespace ar {

struct MapText;
struct SceneState;

class MiniMap {
public:
    static constexpr int kPoints = 192;       // of the way flown; full, every second one goes
    static constexpr double kFirstGapM = 2.0;

    // A flight begins.
    void clear() { n_ = 0; gap_ = kFirstGapM; seen_ = false; }
    // The quad, all of its pose known.
    void add(const Pose& p);
    bool seen() const { return seen_; }
    const Vec3& last() const { return p_; }
    int points() const { return n_; }

    // On the square at (x, y), size pixels a side. home: nullptr, not known (the middle is then
    // where the flight began). targets: the next one first. lost: the quad is where it was seen
    // last. area: the play area's edges; open: it is being made.
    void draw(const Pen& pen, float x, float y, float size, const Vec3* home, const Vec3* targets, int n_targets, int next,
              bool lost, const SceneState& st, MapText* out, const Area* area = nullptr, bool open = false) const;
    // "143 M NW OF HOME, 12 M UP"
    void where(const Vec3* home, char* out, int n) const;

private:
    struct P { float x, y; };
    P way_[kPoints];
    int n_ = 0;
    double gap_ = kFirstGapM;
    P lo_{}, hi_{};                           // the box it has all been in
    bool seen_ = false;
    Vec3 p_;
    float heading_ = 0;                       // radians
};

}  // namespace ar
