#pragma once
// Snake (AR panel > Snake): pellets hang in the air to be taken, and the way the quad has flown
// stays behind it as the body of a snake, longer with each pellet. Flown into, it ends the run. The
// score is the pellets taken in one run.
//
// The tail is the way flown, a point every kPointM, as much of it as it is long now. It is hit in
// three dimensions: flown over or under by more than kHitM it is nothing. The newest kSafeM of it
// cannot be hit, and is drawn fading in from nothing: what is whole is what counts. Where the way
// on for the next kLookS comes near it, it is amber.
//
// Pellets are put where there is room (ar/field), kPellets at a time, each away from the others,
// from the take-off and from the tail as it lies then. Nothing of it is lower than Field::kClearM.
#include "ar/games.hpp"

namespace ar {

class Snake : public Game {
public:
    static constexpr int kPellets = 3;                 // up at once
    static constexpr double kTakeM = 3.0;              // this near takes one, as a coin
    static constexpr double kPelletM = 1.2;            // from its middle to its top and bottom
    static constexpr double kNearM = 30, kFarM = 70;   // a new one, from the quad,
    static constexpr double kApartM = 15;              // from the others and from where the last was taken,
    static constexpr double kHomeM = 12;               // from the take-off,
    static constexpr double kOffTailM = 8;             // and from the tail as it lies then
    static constexpr double kStartM = 30;              // the tail at first,
    static constexpr double kGrowM = 15;               // longer by this with each pellet,
    static constexpr double kMostM = 600;              // and never longer: 38 pellets
    static constexpr double kHitM = 2.0;               // nearer to its middle than this is a hit, from any side
    static constexpr double kSafeM = 20;               // this much of it, behind the quad, cannot be hit
    static constexpr double kPointM = 2.0;             // from one point kept to the next
    static constexpr int kPoints = 320;                // (kMostM of them, and some to spare)
    static constexpr double kJumpM = 15;               // farther than this in one step: not flown, and no tail across it
    static constexpr double kHalfM = 1.0;              // its body: a tube of kSides flat sides, this far out from the way flown
    static constexpr int kSides = 6;
    static constexpr double kLookS = 1.5;              // the way on for so long,
    static constexpr double kWarnM = 5.0;              // and tail this near to it: amber
    static constexpr double kFadeS = 1.2;              // hit, the tail is gone in this time
    static constexpr double kReachM = 150;             // how far off it is drawn
    static constexpr int kMostDrawn = 300;             // points of it in one picture,
    static constexpr int kEdged = 90;                  // and the nearest stretches of it with their edges lit

    void draw(double t, const Pen& pen, const SceneState& st) const override;
    int targets(Vec3* out, int max) const override;
    std::string best_text() const override;

    enum State { kRun, kOver };
    State state() const { return state_; }
    int score() const { return state_ == kRun ? score_ : last_; }   // this run's, or the one just over
    int best() const { return best_; }
    int pellets() const { return n_; }
    const Vec3& pellet(int i) const { return pellet_[i]; }
    double length() const { return length_; }          // as long as the tail may be now,
    double tail() const { return stored_; }            // and as much of it as there is
    int points() const { return count_; }
    Vec3 point(int back) const { const P& p = at(back); return { p.x, p.y, p.z }; }   // 0: the newest
    // How near the way a->b comes to the tail that can be hit, with the quad at head; farther
    // than within, or none of it: 1e9.
    double off_tail(const Vec3& head, const Vec3& a, const Vec3& b, double within = 1e9) const;
    // The way on comes within kWarnM of it.
    bool tail_ahead() const { return state_ == kRun && ahead_ < kWarnM; }

protected:
    void begin(double t) override;
    void fly(const Step& s, const Field& f) override;
    void end(double t) override;
    void say(double t, GameText* out) const override;

private:
    struct P { float x, y, z, d; };                    // d: from the one before it
    // The body at one point of it, as drawn: its corners in the picture, and what its sides need.
    struct Ring {
        float x[kSides], y[kSides];
        Vec3 c, up, out;                               // its middle, and two ways across it
        Rgb col;
        float r, see, k, hot, d;                       // its radius, how solid, how bright, how much in the way, how far off
        bool joined, band;                             // to the one before it; one of the darker ones
    };
    const P& at(int back) const { return p_[(first_ + count_ - 1 - back + 2 * kPoints) % kPoints]; }
    void run(double t);                                // a run from nothing
    void add(const Vec3& p);
    void trim();
    bool put(const Step& s, const Field& f);           // one pellet more; false: no place for one now
    bool clear_of_tail(const Vec3& c, double m) const;
    void draw_tail(double t, const Pen& pen, const SceneState& st) const;
    void draw_pellets(double t, const Pen& pen, const SceneState& st) const;

    State state_ = kRun;
    bool far_ = false;
    P p_[kPoints];                                     // a ring: the tail, the oldest at first_
    int first_ = 0, count_ = 0;
    unsigned serial_ = 0;                              // points taken this run: the newest's number
    double stored_ = 0, length_ = kStartM;
    double flown_ = 0;                                 // this run, m: up to the newest point
    Vec3 head_, look_;                                 // the quad at the last step, and where it is in kLookS
    double ahead_ = 1e9;                               // how near the way on comes to the tail
    Vec3 pellet_[kPellets], taken_at_{ 1e9, 1e9, 0 };
    double born_[kPellets] = {};
    int n_ = 0, score_ = 0, last_ = 0, best_ = 0, before_ = 0;
    double over_t_ = -1e9;
    mutable Ring ring_[kMostDrawn];                    // (kept: too much for the stack)
};

}  // namespace ar
