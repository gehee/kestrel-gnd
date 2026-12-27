#pragma once
// Air Race (AR panel > Air Race): twelve of AR Gates' gates, each to be flown through as the drawing
// in it shows - level, banked 45 or 90 degrees, upside down or backward - for as many points
// as stand over it, fewer the farther off the quad was as it went through. They hang well up in the
// air (kLowM): it is the attitude that is asked for, not flying low.
//
// Three levels (AR panel > Race Level), a best for each: EASY has level gates and 45 degrees, MEDIUM
// 90 degrees too, HARD upside down and backward as well.
//
// The gates are put up as it goes, up to three ahead, along a line that turns after each gate to the side
// the gate has the quad banked to: a bank is the way into the next turn, not a trick on a straight.
// They are so many seconds of flying apart (gap), along that line, not metres: time to see what the
// next one asks for, and to come back from the last. Where a play area has no room for that ahead the
// line turns round in it, and rather than close together there are only two up, or one.
//
// How the quad was held is its own attitude, not the camera's (Field::body_from_cam), at the moment it
// crossed the gate's plane, and against the way it was flying (held).
#include <algorithm>
#include "ar/games.hpp"

namespace ar {

// How far a quad is banked, degrees, -180..180, right side down more than 0: its attitude's twist
// about a direction along the ground. With its nose that way it is the roll, however far the nose
// is up or down; leaned forward and then rolled about the way it flies, it is what it was rolled
// by; and it is as good at 90 degrees as at none. False: it flies about backwards, and there is none.
bool bank_about(const Quat& world_from_body, const Vec3& along, double* deg);

class AirRace : public Game {
public:
    static constexpr int kGates = 12, kAhead = 3;
    static constexpr double kRadiusM = 3.0;                // as AR Gates' are, and passed as they are
    static constexpr double kLowM = 10.0;                  // the least under a gate, where the ceiling leaves room for that
    static constexpr double kLow90M = 5.0;                 // and with less than this none asks for 90 degrees: nothing holds the quad up
    static constexpr double kLowOverM = 15.0;              // under one flown upside down: rolled at 400 degrees a second that costs 12 m
    static constexpr double kFullDeg = 10.0;               // this near to the angle asked for: all the points,
    static constexpr double kNoneDeg = 45.0;               // and this far off none, evenly fewer in between
    static constexpr double kFullSpunDeg = 20.0, kNoneSpunDeg = 60.0;   // the same backward: the gate is out of sight by then,
    static constexpr double kSpunMarginM = 3.0;            // so it is wider to hit (kMarginM for the rest)
    static constexpr double kUprightDeg = 55.0;            // and leaned over farther than this it is not flying, but flipping, through
    static constexpr double kHomeM = 15.0;                 // from the take-off
    static constexpr double kEdgeM = kRadiusM + Area::kFenceM, kTightM = 8.0;   // in a play area, as SkyRunner's
    static constexpr double kFirstM = 45.0;
    static constexpr double kSlowMs = 8.0, kFastMs = 14.0; // the speeds a gap is reckoned with: slower, it is no shorter; faster, no longer
    static constexpr double kLiftM = 25.0;                 // nearer than this a gate stays where it is
    static constexpr double kLateS = 30.0;                 // not flown to for so long: missed, and the rest put up from where the quad is

    enum Move { kLevel, kBank45, kBank90, kUpsideDown, kBackward, kMoves };
    struct Gate {
        Vec3 c;
        double heading = 0;      // the way it is flown, radians
        Move move = kLevel;
        int side = 0;            // 1 right, -1 left; 0 where there is none: level, upside down, backward
        int most = 0;            // its points
        Vec3 on[4];              // places along the way to it from the one before
        bool spun() const { return move == kBackward; }   // it asks where the nose is, not for a bank
        // Degrees asked for: of bank, or of the nose from the way it flies. Right is more than 0.
        double ask() const { return move == kLevel ? 0 : move == kBank45 ? 45 * side : move == kBank90 ? 90 * side : 180; }
        double full() const { return spun() ? kFullSpunDeg : kFullDeg; }
        double none() const { return spun() ? kNoneSpunDeg : kNoneDeg; }
        Vec3 normal() const { return { std::cos(heading), std::sin(heading), 0 }; }
        Vec3 right() const { return { -std::sin(heading), std::cos(heading), 0 }; }
    };
    enum Level { kEasy, kMedium, kHard, kLevels };
    enum State { kReady, kRun, kOver };
    struct Done { int got = 0, most = 0; bool missed = false; };

    static const char* level_name(Level l);              // "EASY"
    // Seconds of flying from a gate to the next; more to or from one that asks for more than 45 degrees.
    static double gap_s(Level l, Move from, Move to);
    static int points_for(Move m);
    // The points of a gate passed so far off, degrees: in fives.
    static int score_of(int most, double off_deg, double full = kFullDeg, double none = kNoneDeg);
    // How a quad flying along dir is held, for what a gate asks: the angle that is asked about, and how
    // far off it is, short of it less than 0. False: there is no such angle, and it is not held so at all.
    static bool held(const Gate& g, const Quat& world_from_body, const Vec3& dir, double* deg, double* off);

    void draw(double t, const Pen& pen, const SceneState& st) const override;
    void labels(double t, const Pen& pen, const SceneState& st, Scene* out) const override;
    int targets(Vec3* out, int max) const override;
    std::string best_text() const override;

    void set_level(double t, Level l);                   // another than now: a race of it, from the start
    // How far apart the gates are, times the level's own: for those put up from now on.
    void set_spread(double k) { spread_ = std::min(2.0, std::max(0.5, k)); }
    Level level() const { return level_; }
    State state() const { return state_; }
    int count() const { return n_; }
    const Gate& gate(int i) const { return gate_[i]; }
    int done() const { return done_; }
    const Done& result(int i) const { return result_[i]; }
    int score() const { return score_; }
    int most() const;             // what all the gates done with could have given
    int best() const { return best_[level_]; }
    const char* said() const { return said_; }   // of the last pass: "FULL POINTS", "17° SHORT"
    double off() const { return off_; }     // the last pass's, degrees; more than asked for, more than 0

protected:
    void begin(double t) override;
    void fly(const Step& s, const Field& f) override;
    void end(double t) override;
    void say(double t, GameText* out) const override;

private:
    static double turn_radius(const Field& f);
    static double lowest(const Vec3& c, const Field& f, Move m = kLevel);   // under a gate at c, over the ground there (the take-off, where that is higher or none is known)
    static bool turn_fits(const Vec3& p, double h, int side, const Field& f);
    bool lay(const Step& s, const Field& f);         // the next few, from the quad
    bool grow(const Field& f);                       // one more; false: no room for one now
    bool raise(Vec3 c, double heading, double gap, const Vec3* on, const Field& f);
    void fit(Gate* g, bool right, bool left, const Field& f);   // its move, to what can be flown there
    void lift(const Vec3& quad, const Field& f);     // those over ground that is only now known to be high
    double gap_to(Move to, const Field& f) const;    // metres, from the last put up
    bool apart(const Vec3& c, double gap) const;     // clear of those up, and of the way through them
    void passed(const Step& s, const Field& f, double at);
    void missed(double t);
    void drop(double t);                             // the first is done with
    void over(double t);

    Level level_ = kEasy;
    double spread_ = 1;
    State state_ = kReady;
    bool far_ = false;
    Move plan_[kGates] = {};     // this race's moves, in order
    Gate gate_[kAhead], from_;   // from_: the last put up, where the line goes on from
    int n_ = 0, done_ = 0;
    Done result_[kGates];
    int score_ = 0, best_[kLevels] = {}, before_ = 0;
    double speed_ = 10, due_ = 0, over_t_ = -1e9, t0_ = -1, t1_ = -1;
    double off_ = 0, flown_ = 0;         // the last pass,
    Gate was_;                           // and the gate it was through
    char said_[24] = "";
    double now_ = 0, now_off_ = 0;       // how the quad is held now, for the next gate
    bool now_known_ = false;
    Vec3 at_;                    // the quad
    Quat body_;                  // and its attitude at the last step
    double body_t_ = -1e9;
};

}  // namespace ar
