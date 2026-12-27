#pragma once
// Flying the course: passes, laps, the best lap, and its ghost.
//
// A pass is the aircraft's path crossing the next gate's plane, either way, inside its
// square plus a margin (1.5 m: GPS is not exact). Gate 1 starts a lap; then the others in
// order, and back through gate 1 ends it and starts the next. With one gate, each pass is
// a lap, once the aircraft has been out of reach of the gate since the last: hovering in
// it, its place wandering back and forth over the plane, is not lap after lap. No lap is
// shorter than kMinLapS. Gates other than the next one are not counted.
#include <vector>

#include "ar/course.hpp"

namespace ar {

struct RaceEvent {
    enum Kind { kPass, kLapStart, kLap } kind = kPass;
    int gate = 0;            // 0-based
    double t = 0;            // when the plane was crossed
    double lap_s = 0;        // kLap: its time
    bool best = false;       // kLap: a new best
};

class Race {
public:
    static constexpr double kMarginM = 1.5;
    static constexpr double kMinLapS = 2.0;

    // New gates: the race starts over (the best lap with them).
    void set_gates(const std::vector<GateNed>& gates);
    // One of them is this high from here on (NED z); nothing starts over.
    void seat(int i, double z) { if (i >= 0 && i < (int)gates_.size()) gates_[i].c.z = z; }
    // Back to before gate 1; the best lap is kept.
    void restart();

    // The aircraft at time t. Events, oldest first, are appended to ev.
    void step(double t, const Vec3& p, std::vector<RaceEvent>* ev);

    int next_gate() const { return next_; }                // the one to fly through
    bool in_lap() const { return in_lap_; }
    double lap_time(double t) const { return in_lap_ ? t - lap_t0_ : 0; }
    bool has_best() const { return best_s_ > 0; }
    double best() const { return best_s_; }
    double last() const { return last_s_; }
    int laps() const { return laps_; }
    // The lap being flown, from 1 (0: none).
    int lap_number() const { return in_lap_ ? laps_ + 1 : 0; }
    // This lap against the best, seconds (negative: ahead): at the last gate passed, the
    // time into the lap there less the best lap's; at the line, the lap less the best
    // before it. False with no best lap yet, or no gate passed since the lap began.
    bool delta(double* s) const { if (have_delta_) *s = delta_; return have_delta_; }

    // Where the best lap was at this lap's time; false with no best lap or not in one.
    bool ghost_at(double t, Vec3* p) const;

    // The best lap flown again beside this one: as it was (faster 0: the ghost), or that much
    // faster (0.03: the rabbit, 3 %). p, v and a are its place and how it moved.
    struct Mate { Vec3 p, v, a; };
    // Where it is at t; false: no best lap, not in one, or it is over the line already.
    bool mate_at(double t, double faster, Mate* m) const;
    // Whether the gap to it is wanted: where along the best lap the quad is, found each step.
    void follow(bool on) { follow_ = on; if (!on) along_ = -1; }
    // This lap against it, here, seconds (negative: ahead of it). False: far from its line.
    bool gap(double t, double faster, double* s) const {
        if (!in_lap_ || along_ < 0) return false;
        *s = t - lap_t0_ - along_ / (1 + faster);
        return true;
    }
    static constexpr double kNearLineM = 25.0;

private:
    bool best_at(double lap_t, Vec3* p) const;
    void find_along(const Vec3& p);

    struct Sample { double t; Vec3 p; };
    std::vector<GateNed> gates_;
    int next_ = 0;
    bool in_lap_ = false;
    double lap_t0_ = 0, best_s_ = 0, last_s_ = 0;
    int laps_ = 0;
    bool away_ = true;       // one gate: out of its reach since the last pass
    bool have_prev_ = false;
    double prev_t_ = 0;
    Vec3 prev_;
    std::vector<Sample> path_, best_path_;
    std::vector<double> split_, best_split_;   // seconds into the lap at each gate (-1: not passed)
    double delta_ = 0;
    bool have_delta_ = false;
    bool follow_ = false;
    double along_ = -1;      // the best lap's time where it is nearest to the quad (-1: not known)
    size_t near_ = 0;        // and the piece of its path that is
};

}  // namespace ar
