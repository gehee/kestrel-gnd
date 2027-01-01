#pragma once
// How a world comes up (Floating Island, Sky Canyon, Bando): as one soft front that goes slowly over
// it. Ahead of it there is nothing; at it the edges light up in the theme's accent and the faces rise and
// fill in; behind it the world stands as it is. It goes from the left of the picture to the right, away
// from the pilot and up, and is fixed to the world once it has started: turning does not move it.
//
// It waits for the world to be mostly in the picture and near enough. A world the pilot is in, or right by,
// or never turns to, comes up all the same after a time, and what is near the quad fills in slowly: nothing
// is there all at once in front of it. What is not all there is not hit, passed or counted (there()).
//
// The worlds only tell it where they are (put) and draw with its pen (pen); the drawing asks the front
// itself (ar/draw's Front, solid::Paint, Pen::line). Once it is over none of it costs anything.
#include <algorithm>

#include "ar/draw.hpp"
#include "ar/lens.hpp"
#include "ar/pose.hpp"

namespace ar {

struct SceneState;

class Wave {
public:
    // The world's nearest side: this near it may start (0.9 of its own radius, but these at the least and the most),
    // and farther than kAway times that it waits anew.
    static constexpr double kNearLeastM = 30, kNearMostM = 60, kAway = 1.3;
    double near_m() const { return std::clamp(0.9 * r_, kNearLeastM, kNearMostM); }
    static constexpr double kInView = 0.6, kOutOfView = 0.45;   // so much of it in the picture, and less than this waits anew
    static constexpr double kHoldS = 0.4;                 // for so long
    static constexpr double kCloseM = 6, kCloseHoldS = 1.0;   // in it, or this near to its side: it cannot be mostly in the picture, and starts after this
    static constexpr double kMostWaitS = 20;              // never turned to: it starts by itself
    static constexpr double kLastsS = 7.0;                // from its first edge to its last
    static constexpr double kByQuadM = 8, kFreeM = 25;    // nearer to the quad than the first it takes kFillS to fill in, farther than the second a moment
    static constexpr double kFillS = 2.5;

    // A world was put up: all of it within r of c along the ground, from high_z (NED) down to low_z.
    void put(double t, const Vec3& c, double r, double low_z, double high_z);
    void none() { state_ = kNone; }                       // it is gone
    void step(double t, const Pose& p, const Lens& lens); // each picture
    // From now on worlds are there at once (for tests).
    void at_once() { at_once_ = true; if (state_ != kNone) state_ = kDone; }

    bool waiting() const { return state_ == kWaiting; }
    bool near() const { return near_; }                   // near enough: it waits to be looked at
    bool running() const { return state_ == kRunning; }
    const Vec3& middle() const { return c_; }
    bool over() const { return state_ == kDone; }
    double started() const { return t0_; }
    // The world is all there where the quad is, at w: it may be hit, and flown through.
    bool there(const Vec3& w) const { return state_ != kWaiting && (state_ != kRunning || front(t_).seen(w) >= 1); }
    bool there_at(const Vec3& w, const Vec3& quad) const;
    // The pen to draw it with at t: the same one, but for what the front has not reached.
    Pen pen(const Pen& p, double t, const SceneState& st) const;
    // While it waits: a small sign where the world will be, or an arrow to it.
    void marker(const Pen& p, double t, const SceneState& st) const;
    // How much of the world is in the picture, 0..1.
    double in_view(const Pose& p, const Lens& lens) const;
    Front front(double t) const;

private:
    enum State { kNone, kWaiting, kRunning, kDone };
    void start(double t, const Pose& p, bool inside);
    State state_ = kNone;
    bool at_once_ = false, near_ = false;
    Vec3 c_, n_{ 1, 0, 0 }, quad_;
    double r_ = 0, low_z_ = 0, high_z_ = 0;
    double put_t_ = 0, t_ = 0, t0_ = 0, since_ = -1, close_since_ = -1, speed_ = 20, soft_ = 8;
};

namespace solid {
// A flat shape while the front goes over it. False: all of it is there, and drawn as ever.
bool wave_shape(const Pen& pen, const Rgb& c, float a, const Vec3* v, int n, const float* k);
}  // namespace solid

}  // namespace ar
