#pragma once
// Where home is in the world: the place Betaflight measures its distance to home from, and
// GPS Rescue flies back to.
//
// Betaflight takes it where the quad is armed (each time, or only the first: its
// gps_set_home_point_once), so the pose at arming is the first guess, to the fix's own
// accuracy. Its answers (MSP_COMP_GPS: whole metres, whole degrees, from the quad) say where
// it has it: when they go on saying it is somewhere else, it is where they say - home kept
// from an earlier arming, or the goggles turned on with the quad in the air. Then nearer
// answers, which say it better, move it.
#include "ar/geom.hpp"

namespace ar {

class Home {
public:
    void clear() { *this = Home(); }
    bool known() const { return known_; }
    // On the ground there: the height's zero is the ground it was armed on.
    const Vec3& at() const { return p_; }
    // Armed at p (NED).
    void armed(const Vec3& p);
    // Betaflight's answer with the quad at p, armed: home is dist_m away, towards dir_deg.
    void told(const Vec3& p, double dist_m, double dir_deg);
    // Betaflight has no home (armed with too few satellites, say): it goes on answering 0 with
    // the quad away from where it was armed. GPS Rescue has nowhere to go. Until it answers
    // with a distance, or the next arming.
    bool none_in_fc() const { return zeros_ >= kSure; }

private:
    static constexpr int kSure = 5;   // answers in a row that say it is elsewhere, or that there is none
    static constexpr double kAwayM = 10.0;   // this far from where it was armed, 0 is not a distance
    // How far off an answer may be: its rounding, the turn of a degree, the quad having moved.
    static double off_m(double dist_m) { return 3.0 + 0.03 * dist_m; }
    bool known_ = false, by_answers_ = false;
    Vec3 p_;
    double err_ = 0;
    int elsewhere_ = 0, zeros_ = 0;
    Vec3 last_;
};

}  // namespace ar
