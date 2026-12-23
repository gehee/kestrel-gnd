#pragma once
// The gates held to the ground by the picture.
//
// The pose (ar/pose) is the gyro's turn and the GPS's place: right on average, but the place
// wanders by decimetres to a metre, and the gates with it. The picture says how the camera
// really moved past the ground. So corners of the picture are followed, where each stands in
// the world is worked out as the camera passes it, and from those comes how far the pose is
// off now - a small move and a small turn, the correction - which changes slowly and is
// added to every pose drawn until the next one.
//
// Everything is about that correction, not about the camera's place: over the last few key
// pictures, each one's own correction, and each corner's distance, are solved together
// (Gauss-Newton, the corners eliminated first) from
//   where each corner was seen in each key picture;
//   the pose's own motion between two of them, good over a second (the gyro, the GPS's
//     velocity): the correction can only walk so fast. This is also what gives the
//     distances their scale, which a picture alone cannot;
//   the GPS being right in the long run: the correction fades over pull_s;
//   and a marker (ar/marker) whose place is known, when one is seen: that says how far off the
//     GPS is, and it is to that the correction fades from then on.
// Nothing seen, or nothing that fits: it fades, and the gates are where they were without it.
//
// No thread, no clock, no picture kept but the last and the last key one.
#include <cstdint>
#include <vector>

#include "ar/geom.hpp"
#include "ar/lens.hpp"

namespace ar {

// What to add to a pose of the filter's: the place moved by p, the camera's turn (world from
// camera) turned by r, a small turn about the world's north, east and down.
struct Correction {
    double t = -1e18;     // the picture it was found in
    Vec3 p, r;
    bool ok = false;
    Vec3 place(const Vec3& at) const { return at + p; }
    Quat turn(const Quat& q) const {
        const double w[3] = { r.x, r.y, r.z };
        return motion::qnorm(motion::qmul(motion::qexp(w), q));
    }
};

// Something whose place in the world is known, seen in a picture.
struct Known {
    Vec3 x;            // where it is (NED),
    double sd = 0.1;   // that well (m)
    Vec3 ray;          // and where it was seen: camera axes, unit
};

struct GroundConfig {
    double px = 0.5;                // how well a corner is found, pixels of the tracked picture
    // How fast the pose goes wrong: its place sideways and its height, m per root second; its
    // north and its level, or with the gyro's own orientation given, that one's, degrees per root
    // second. Sideways the GPS is held to: let go further, the picture's own scale and drift did
    // worse than the GPS on both flights measured (also when let go only across the way flown).
    // The height, from a barometer in the propellers' wind, is where the picture does better.
    double walk_p = 0.05;
    double walk_z = 0.5;
    double walk_yaw_deg = 0.05;
    double walk_level_deg = 0.03;
    // The correction fades this slowly - the pose is right in the end: the place's sideways, the
    // height's (sooner: half a degree of level wrong, at 10 m/s, looks like a climb of 9 cm/s),
    // and the turn's.
    double pull_s = 20.0;
    double pull_z_s = 5.0;
    double pull_turn_s = 20.0;
    double hold_p = 0.05;           // the oldest key picture is held to where it was, this well (m),
    double hold_deg = 0.1;          // and its turn
    double key_px = 8.0;            // a new key picture once the corners have moved this far,
    double key_max_s = 0.5;         // or this long after the last
    double max_p = 6.0;             // a correction past this is not one: start over
    double max_deg = 12.0;
    // A marker says how far off the pose is there and then. Part of that is the GPS of the day,
    // and stays; the rest is another one a few seconds later (two flights: a metre sideways and
    // one and a half up, gone in 2 to 4 s). So the correction it gives fades in mark_s to what the
    // markers have said on average: how much one pass counts for that is weighed from how far off
    // the day may be (known()), and swing_m, for swing_s of looking at it.
    double mark_s = 3.0;
    double swing_m = 1.0;
    double swing_s = 2.0;
    // Corners on the ground near by tell how the camera moves; the tree line has better ones, but
    // they tell only how it turns. So these many are for what lies near_deg or more below level,
    // and weaker ones will do there.
    int near_points = 80;
    double near_deg = 6.0;
    double near_least = 300;        // the least a corner there must be (far: 3000)
    double known_share = 0.3;       // of what a marker says, taken from each picture of it
    double known_far = 0.5;         // off by more than this (m): at once, when two pictures say the same
    int min_points = 12;            // corners that must agree
};

class GroundTracker {
public:
    static constexpr int kPoints = 96;
    static constexpr int kKeys = 7;

    void configure(const GroundConfig& c) { cfg_ = c; }
    // One picture: 8-bit grey, w x h, through `lens` (of that size); mask as FlowTracker's (or
    // null); t its time, q and p the filter's pose then (world from camera; NED metres).
    // gyro (or null): the camera's own gyro then, from any start: q turns with it, but is also
    // turned now and then as the filter finds level and north, and those turns are not the camera's.
    // False: nothing to say about it (too little seen, or it does not fit).
    bool step(const uint8_t* grey, const uint8_t* mask, int w, int h, const Lens& lens, double t, const Quat& q, const Vec3& p,
              const Quat* gyro = nullptr);
    // The newest correction. ok is false until there is one.
    const Correction& correction() const { return out_; }
    // Seen in the picture given next: things whose places are known, a marker's corners.
    // day_m: how far off this flight's GPS may be from the one their places are from.
    void known(const std::vector<Known>& k, double day_m) { next_ = k; day_m_ = day_m; }
    int marked() const { return marked_; }     // pictures in which that set it right
    void reset();                  // all of it forgotten
    // Only part of it: the pose's turn started over (samples of the gyro lost), or its height did
    // (the barometer's zero); the place is still off by as much.
    void lost(bool turn, bool height);

    int followed() const { return followed_; }
    int agreeing() const { return agreeing_; }
    double rms_px() const { return rms_; }

private:
    struct Point {
        bool live = false;
        float u = 0, v = 0;       // where it is in the last picture,
        float ku = 0, kv = 0;     // and in the last key picture
        int anchor = -1;          // the key picture its distance is counted from (index into keys_)
        double rho = 0;           // 1 / distance from there
        double info = 0;          // how sure, of 1 / distance: 1 / variance, from pictures gone
        double rho0 = 0;          // and what they said
        double sd = 1;            // and now, with the ones still here, as a share of the distance
        int seen = 0, bad = 0;
        uint8_t in = 0;           // bit k: seen in keys_[k]
        Vec3 ray[kKeys];          // where, camera axes, unit
    };
    struct Key {
        double t = 0;
        Quat q;                   // the filter's pose then
        Vec3 p;
        double c[6] = {};         // the correction: place, turn
        double turned[3] = {};    // how far the filter had turned the gyro's world since the start
    };
    struct Img { int w = 0, h = 0; std::vector<uint8_t> px; };
    using Pyr = Img[3];

    void build(const uint8_t* grey, int w, int h, Pyr& out);
    bool follow(const Pyr& a, const Pyr& b, int top, float u, float v, float* gu, float* gv) const;
    void corners(const uint8_t* mask);
    double walk(int i) const;     // of the correction's i-th number, per root second
    double keep(int i, double dt) const;   // what is left of it after dt
    bool solve_now(double t, const Quat& q, const Vec3& p, double c[6]);
    void add_key(double t, const Quat& q, const Vec3& p, const double c[6]);
    void drop_oldest();
    void take_known(double t, const Quat& q, const Vec3& p);
    void refine();
    double guess_rho(const Vec3& at, const Vec3& dir) const;
    static void corrected(const Quat& q, const Vec3& p, const double c[6], double R[9], Vec3* at);

    GroundConfig cfg_;
    Lens lens_;
    Pyr last_, key_, now_;
    bool have_ = false;
    double last_t_ = -1e18;
    Quat last_q_;
    Vec3 last_p_;
    double c_[6] = {};            // the newest picture's correction
    double last_c_[6] = {};       // and the one before it's, as last_q_
    double turned_[3] = {};       // Key::turned, now
    Quat world_;                  // the filter's world from the gyro's, at the last picture
    bool world_ok_ = false;
    Point pt_[kPoints];
    std::vector<Key> keys_;
    double hold_[6] = {};         // the oldest key picture's correction as it is held
    std::vector<Known> next_;
    double base_[6] = {};         // what the correction fades to: how far off the markers say the day is (place only)
    double base_var_ = -1;        // how sure, m^2 (below 0: no marker yet)
    double day_m_ = 1, mark_t_ = -1e18;
    int marked_ = 0;
    Vec3 doubt_;
    double doubt_t_ = -1e18;        // a marker's word too far off to take at once
    Correction out_;
    int followed_ = 0, agreeing_ = 0, misses_ = 0;
    double rms_ = 0;
};

}  // namespace ar
