#pragma once
// The games flown over the picture without a recorded course (AR panel > Pop-up Gates, Sky Runner,
// Coin Run, Freestyle Playground's dive tower; the rest of the playground is in ar/playground, Air Race in ar/air_race, Bando in ar/bando, Snake in ar/snake, Floating Island in ar/sky_rock): their rules, and what each puts in the scene. One is out at a time,
// and it is all there is in memory of them. Nothing here has a clock, a file or a screen:
// ar::Session steps the game with each picture's pose, and draws it.
//
// Each makes its targets where the quad is flying now, or where it has flown (ar/field), so
// what the GPS is off by from one day to the next does not matter to it. The coins alone are
// kept, by place (CoinFiles).
//
// With a play area (ar/area) all of it goes inside that, wherever in it there is room, and where
// there is none for a game it says so and puts nothing up.
//
// Indoors (ar::Room) Pop-up Gates and Sky Runner have gates a whoop flies through, a few metres
// ahead of where it looks, each put up when the one before it is done with: the place wanders.
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "ar/draw.hpp"
#include "ar/field.hpp"
#include "ar/pose.hpp"
#include "motion/tricks.hpp"

namespace ar {

struct Scene;
struct SceneState;
struct GameText;

enum class GameId { kNone = 0, kPopup, kRunner, kCoins, kTower, kAirRace, kBando, kSnake, kSkyRock };
const char* game_name(GameId g);   // "POP-UP GATES"

class Game {
public:
    static constexpr double kMarginM = 1.5;     // a pass's, past the ring: the GPS is not exact
    static constexpr double kAgainS = 8.0;      // a run over: the next starts by itself
    static constexpr double kSummaryS = 15.0;   // how it went, after landing
    static constexpr double kGapS = 0.3;        // steps farther apart are not one path flown

    virtual ~Game() = default;
    // The quad at p (all of its pose known, armed) at t.
    void step(double t, const Pose& p, const Field& f);
    // Landed, or disarmed: the run is over.
    void landed(double t);
    // The times are on another clock from now on: the flight starts over.
    void other_clock();
    // From the start again (Down, with the menu closed). Its bests stay.
    virtual void restart(double t) { begin(t); }
    // Everything put up anew, somewhere else (the pilot's button): the run over, its bests stay
    // but for the coins', which was those coins'.
    virtual void again(double t);
    // The play area is another, or there is none any more.
    virtual void moved(double t, const Field& f);
    // A trick was read (motion/tricks), at t.
    virtual void trick(double, const motion::Trick&) {}
    virtual void draw(double t, const Pen& pen, const SceneState& st) const = 0;
    // Words beside what it has up.
    virtual void labels(double, const Pen&, const SceneState&, Scene*) const {}
    // What it says; no field: where the take-off was is not known yet, and nothing is put up.
    void text(double t, bool field, GameText* out) const;
    // Where its targets are, the one to fly to first (the mini-map's).
    virtual int targets(Vec3* out, int max) const = 0;
    // The best so far, as it is read ("14 RINGS"); empty: none yet.
    virtual std::string best_text() const = 0;

protected:
    // One stretch of the way flown, from a to b, up to t.
    struct Step { double t, t0; Vec3 a, b, v; double height; Pose pose; };
    virtual void begin(double t) = 0;                        // a new flight, or from the start again
    virtual void fly(const Step& s, const Field& f) = 0;
    virtual void end(double t) = 0;                          // the flight is over
    virtual void say(double t, GameText* out) const = 0;     // title, sub, bar
    void flash(double t, bool good, const char* fmt, ...) __attribute__((format(printf, 4, 5)));

    bool summing(double t) const { return t >= landed_t_ && t < landed_t_ + kSummaryS; }
    // Where the quad is going, along the ground, radians: its way, or slow, where it looks.
    static double way_of(const Step& s);
    // Of places in the play area, how good one is to fly to next: so far away, ahead rather than
    // behind, where it has been flown, no edge on the way there, and not where the last one was.
    double worth(const Step& s, const Field& f, const Vec3& c, double near_m, double far_m, const Vec3& last);
    // What is wrong with where the quad is, or with the area; false: nothing.
    bool say_place(bool far, GameText* out) const;
    void say_flown_out(GameText* out) const;

    bool flying_ = false;       // since arming, it has been up
    double landed_t_ = -1e9;    // when it came down, if it flew
    double pass_t_ = -1e9;      // the last target reached
    // Indoors: somewhere for a gate, near_m to far_m from a place, ahead or else to any side.
    bool spot(const Field& f, const Vec3& from, double ahead, double near_m, double far_m, double spread, Vec3* at, double* facing);
    double margin() const { return indoor_ ? Room::kMarginM : kMarginM; }
    double thin() const { return indoor_ ? Room::kThin : 1; }
    bool indoor_ = false;
    bool bounded_ = false;      // there is a play area,
    bool no_room_ = false;      // and nowhere in it for this: looked for again now and then
    double look_t_ = -1e9;
    static constexpr double kLookS = 2.0;
    Rng rng_;

private:
    friend class Games;
    bool have_ = false;
    double prev_t_ = 0;
    Vec3 prev_;
    char flash_[48] = "";
    bool good_ = false;
    double flash_until_ = -1e9;
};

// One gate at a time, somewhere ahead, for so long. Through it, the next.
class PopupGates : public Game {
public:
    static constexpr double kNearM = 40, kFarM = 80, kRadiusM = 3.0;
    static constexpr double kHomeM = 15.0;       // from the take-off
    static constexpr double kLeastM = 15.0;      // in a play area, from the quad: it may be a small one
    void draw(double t, const Pen& pen, const SceneState& st) const override;
    int targets(Vec3* out, int max) const override;
    std::string best_text() const override;

    bool up() const { return up_; }
    const Hoop& gate() const { return gate_; }
    double left(double t) const { return until_ - t; }
    int score() const { return score_; }      // a gate: as many points as there are in a row, 5 at most
    int streak() const { return streak_; }
    int best_streak() const { return best_streak_; }
    int missed() const { return missed_; }

protected:
    void begin(double t) override;
    void fly(const Step& s, const Field& f) override;
    void end(double t) override;
    void say(double t, GameText* out) const override;

private:
    bool put(const Step& s, const Field& f);
    void raise(const Step& s, const Vec3& at, double facing);
    bool up_ = false, far_ = false;
    Hoop gate_, last_;
    double since_ = 0, until_ = 0, next_t_ = -1e9, dist_ = 0;
    int score_ = 0, best_ = 0, passed_ = 0, streak_ = 0, best_streak_ = 0, missed_ = 0;
};

// Rings ahead without end, along a line that curves gently and turns back before the edge of
// the field. Three missed and the run is over.
class SkyRunner : public Game {
public:
    static constexpr int kRings = 6, kMisses = 3, kIndoorRings = 2;
    static constexpr double kRadiusM = 3.0, kFirstM = 35.0;
    void draw(double t, const Pen& pen, const SceneState& st) const override;
    int targets(Vec3* out, int max) const override;
    std::string best_text() const override;

    enum State { kReady, kRun, kOver };
    State state() const { return state_; }
    int count() const { return n_; }
    const Hoop& ring(int i) const { return ring_[i]; }
    int passed() const { return passed_; }
    int misses() const { return misses_; }
    int best() const { return best_; }
    // The tightest the line turns, m, in a field so wide.
    static double turn_radius(double field_radius) { return std::min(35.0, (field_radius - 10) / 2.5); }
    static double turn_radius(const Field& f);
    // In a play area: from an edge to the line, and the tightest turn there may be. So somewhere
    // it has to be twice the two wide.
    static constexpr double kEdgeM = kRadiusM + Area::kFenceM, kTightM = 7.0;
    static constexpr double kHomeM = 12.0;       // from the take-off
    static constexpr int kLeastRings = 3;        // fewer than kRings ahead where there is no room for them

protected:
    void begin(double t) override;
    void fly(const Step& s, const Field& f) override;
    void end(double t) override;
    void say(double t, GameText* out) const override;

private:
    struct Way { Vec3 p; double heading = 0; };   // along the line, radians
    bool lay(const Step& s, const Field& f);      // the string anew, from the quad
    bool lay_inside(const Step& s, const Field& f);   // in the play area
    bool grow(const Field& f);                    // one ring more; false: no room for one now
    bool grow_inside(const Field& f, double gap);
    bool grow_indoors(const Field& f);
    int rings() const { return indoor_ ? kIndoorRings : kRings; }
    void add_ring(const Field& f, double gap);
    void drop(int n, const Field& f);             // the first n are behind: as many more ahead
    bool missed(double t, int n);                 // true: the run is over
    static void on(const Field& f, double r, Way* end, double* bend, double m);   // the line, m farther
    State state_ = kReady;
    bool far_ = false;
    Hoop ring_[kRings];
    int n_ = 0, passed_ = 0, misses_ = 0, best_ = 0;
    Way end_;                    // where the line is up to
    double bend_ = 0, speed_ = 8, due_ = 0, over_t_ = -1e9;
};

// Twenty coins about the field, taken in any order against the clock. They hang where the quad
// has flown: the first time at a place, flying round it sets them. In a play area they are spread
// over it at once. Then they are kept, with the best time, for the next time there.
class CoinRun : public Game {
public:
    static constexpr int kCoins = 20, kBright = 5;
    static constexpr double kTakeM = 3.0;        // this near takes one
    static constexpr double kApartM = 10.0, kCloserM = 6.0;   // from each other; and after kCloserS setting them
    static constexpr double kCloserS = 90.0;
    static constexpr double kHomeM = 10.0;       // and from the take-off, where the pilot is
    static constexpr double kReadyS = 3.0;       // all set: the clock can start this much later
    static constexpr double kNewS = 4.0;         // Down twice within this: new coins
    static constexpr double kEdgeM = 1.0;        // half a coin's width, and in a play area
    static constexpr double kLowM = 4.0, kHighM = 14.0;   // their heights where it has not been flown,
    static constexpr double kLeastApartM = 6.0;  // and the least from one to another, up and down as well
    struct Kept {                                // as the file has them
        double lat = 0, lon = 0;                 // where they are counted from
        std::vector<Vec3> coins;                 // NED metres from there
        double best_s = 0;
    };
    void draw(double t, const Pen& pen, const SceneState& st) const override;
    int targets(Vec3* out, int max) const override;
    std::string best_text() const override;
    // The run from the start; again soon after, the coins set anew.
    void restart(double t) override;
    void again(double t) override;
    void moved(double t, const Field& f) override;

    int set() const { return n_; }               // how many there are, kCoins when they are all out
    const Vec3& coin(int i) const { return coin_[i]; }
    bool taken(int i) const { return taken_ >> i & 1; }
    int left() const;
    bool running() const { return run_; }
    double best() const { return best_; }
    // From the files: only while none are out.
    void give(const Vec3* coins, int n, double best_s);
    // The coins or the best are new: to be kept. True once.
    bool take_change() { const bool c = changed_ && n_ == kCoins; if (c) changed_ = false; return c; }

protected:
    void begin(double t) override;
    void fly(const Step& s, const Field& f) override;
    void end(double t) override;
    void say(double t, GameText* out) const override;

private:
    Vec3 coin_[kCoins];
    bool spread(const Step& s, const Field& f);
    void renew();
    int n_ = 0;
    uint32_t taken_ = 0;
    bool run_ = false, changed_ = false;
    bool fresh_ = false;                         // spread, not flown yet: the ones before are still what is kept
    double t0_ = 0, setting_t_ = -1, ready_t_ = -1e9, last_ = 0, best_ = 0, done_t_ = -1e9, again_t_ = -1e9;
    Vec3 eye_;                                   // where the quad was last: the nearest are bright
};

// Three rings lying flat in the sky, one over the other, dived through from the top, and a
// floor to pull out above: 20 m high, and its floor 3 m off the ground.
class DiveTower : public Game {
public:
    static constexpr int kRings = 3;
    static constexpr double kRadiusM = 3.0;
    static constexpr double kTopM = 20, kMidM = 14, kLowM = 8, kFloorM = 3;
    static constexpr double kHomeM = 30;         // this far from the take-off, where the pilot is
    static constexpr double kFootM = 6;          // the floor's ring: the widest of it
    void draw(double t, const Pen& pen, const SceneState& st) const override;
    int targets(Vec3* out, int max) const override;
    std::string best_text() const override;

    bool up() const { return up_; }
    const Hoop& ring(int i) const { return ring_[i]; }
    int next() const { return next_; }
    int dives() const { return dives_; }
    int best() const { return best_; }
    int last() const { return last_; }

protected:
    void begin(double t) override;
    void fly(const Step& s, const Field& f) override;
    void end(double t) override;
    void say(double t, GameText* out) const override;

protected:   // (ar/playground has more about it)
    bool put(const Step& s, const Field& f);
    bool up_ = false, low_field_ = false, far_ = false, pulling_ = false, narrow_ = false;
    bool alone_ = true;          // the one thing to fly to: pointed at when it is out of the picture
    Vec3 last_at_{ 1e9, 1e9, 0 };
    Hoop ring_[kRings];
    int next_ = 0, dives_ = 0, best_ = 0, last_ = 0;
    double t0_ = 0, off_ = 0, pull_t_ = -1e9;
    double rise_ = 0;            // how much higher than the take-off the ground under it is
    int points_ = 0;             // this dive's, once it is pulled out of
};

// The one that is out.
class Games {
public:
    GameId id() const { return id_; }
    // Another: the one before is gone, its bests with it. False: it is out already.
    bool set(GameId g, uint32_t seed);
    Game* game() { return g_.get(); }
    const Game* game() const { return g_.get(); }
    CoinRun* coins() { return id_ == GameId::kCoins ? static_cast<CoinRun*>(g_.get()) : nullptr; }

private:
    GameId id_ = GameId::kNone;
    std::unique_ptr<Game> g_;
};

// The coins kept, a file for each place: "<unix seconds>.txt", as the signal maps are.
class CoinFiles {
public:
    static constexpr double kSamePlaceM = 20.0;
    static constexpr int kKeep = 20;     // files; the oldest go
    explicit CoinFiles(std::string dir) : dir_(std::move(dir)) {}
    // The ones set from about here; false: none.
    bool load(double lat, double lon, CoinRun::Kept* k) const;
    // Written over the ones from the same place, else a new file.
    bool save(const CoinRun::Kept& k, int64_t now_s) const;

private:
    std::string find(double lat, double lon) const;
    std::string dir_;
};

}  // namespace ar
