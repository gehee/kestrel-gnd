#pragma once
// Lockdown (AR panel > Lockdown): security machines come up about the quad in waves, hold their
// place, and are shot at by turning to face them. For a room first (ar::Room), and outdoors
// with a GPS, where all of it is kOutdoors times as large and as far off.
//
// What is asked of the pilot is a turn, and no more. Only the heading aims: nose up or down is
// flying forward or back, so the gun finds the height by itself, and it fires by itself once the
// sight is on a machine. Nothing is dodged either: a machine takes aim for a while before it
// fires, and a hit puts it off. So all of it can be played standing in the air. A machine come too
// near, or left behind, goes, and comes up elsewhere: there is nothing to be had by flying at one.
//
// Or the pilot fires (set_option "fire" 1): with Betaflight's USER1, a shot at once and
// more for as long as it is held, at a machine or not. A shot at nothing is spent like any other.
//
// Or the gun aims (set_option "aim" 1): it turns by itself to a machine in the picture, the one that
// takes aim first, and the pilot keeps them in it. It turns no faster than kSwingDeg a second, and
// its hits never count double: that stays with who turns to them.
//
// A hit goes by the heading alone, from where the quad is held to be to where the machine is
// drawn: a place that drifts moves the two together.
//
// The machines are flat pieces that cover the picture (ar/lockdown_art.cpp), the farthest first.
#include <cstring>

#include "ar/games.hpp"

namespace ar {

class Lockdown : public Game {
public:
    enum Kind { kScout, kWarden, kOverseer, kKinds };
    static constexpr int kMostUp = 4;                  // at once
    static constexpr double kOutdoors = 9.0;           // everything so many times as large and as far
    // Indoors, metres:
    static constexpr double kNearM = 2.4, kFarM = 4.2;   // a new one, from the quad,
    static constexpr double kHeavyM = 3.2;             // a heavy one no nearer than this: it is large,
    static constexpr double kWallM = 0.6;              // and from a wall, with a room's size given
    static constexpr double kApartM = 1.0;             // from each other,
    static constexpr double kApartDeg = 22;            // and as seen from the quad
    static constexpr double kTooNearM = 1.3, kLostM = 6.5;   // nearer, or farther: it goes, and comes up elsewhere
    static constexpr double kLevelS = 6, kFindS = 0.8;   // in a room they follow the quad's height, this slowly; with none up yet
    static constexpr double kHomeM = 14;               // outdoors, from the take-off: the pilot is there (metres as they are)
    static constexpr double kComeS = 1.1;              // coming up: put together out of its pieces,
    static constexpr double kGoneS = 0.9;              // and falling apart
    // Aiming, by the heading
    static constexpr double kOnDeg = 2.0;              // this much beside a machine is still on it,
    static constexpr double kCoreDeg = 1.6;            // and this near to its middle counts double
    static constexpr double kSteepDeg = 50;            // but it has to be about in the picture
    static constexpr double kSwingDeg = 150;           // the gun that aims by itself turns so far in a second
    static constexpr double kLockS = 0.12;             // on it for so long, and it fires
    static constexpr double kEveryS = 0.14;            // a shot,
    static constexpr int kShots = 20;                  // so many,
    static constexpr double kReloadS = 1.5;            // and then this; by itself too,
    static constexpr double kIdleS = 0.9;              // with nothing in the sight for so long
    static constexpr int kHealth = 100, kMend = 15;    // a wave done gives some back
    static constexpr double kPauseS = 3.5;             // from one wave to the next
    static constexpr double kFlyS = 0.4;               // a machine's shot, on its way

    struct Machine {
        Kind kind = kScout;
        Vec3 c;
        double up = 0;             // in a room: how far over the quad's own height, as that has been lately
        int hp = 1;
        double born = 0;           // when it came up
        double next = 0;           // when it takes aim,
        double aims = -1;          // since when it does (-1: it does not)
        double hit = -1e9;         // when it was hit last,
        double away = -1;          // and since when it is too near or too far
        float side = 1;            // which way it leans
    };

    void draw(double t, const Pen& pen, const SceneState& st) const override;
    void labels(double t, const Pen& pen, const SceneState& st, Scene* out) const override;

    // What is drawn, in two parts, each from no more than it needs: the machines with what is left of others and
    // their shots, and the gun with its sight. So the kinds of thing made of this game (armod/kind_lockdown.cpp)
    // draw the very same.
    struct Wreck { Machine m; double t = -1e9; };
    struct Shot { Vec3 from; double t = 0; int harm = 0; };
    struct Squad {
        const Machine* m; int n;
        const Wreck* wreck; int wrecks;
        const Shot* shot; int coming;
        int aimed;                 // the one in the sight (-1: none)
        double scale, aim_s;
        int most_hp[kKinds];       // what each kind has when whole
    };
    struct Sight {
        double heading, rise;      // where the gun points
        double shot_t;             // its last shot,
        Vec3 hit_at;               // where that went,
        bool core;                 // and whether into the middle
        bool aimed, over;          // a machine is in it; the run is over (no gun, no sight)
        int health, shots, most;   // most: shots when full
        double reload_t, reload_s; // reloading until then (-1: it is not), which takes so long
        double hurt_t;             // hit last
        bool missed = false;       // the last shot went past them all
    };
    // Which way the gun points, for both as well: where the nose does, or (by_itself) at one of the machines m in the picture. With
    // none there it turns back to the nose.
    struct Swing {
        double nose = 0, turn = 0;                     // the quad's heading, and how far off it the gun is turned, radians
        double heading(const Machine* m, int n, const Step& s, bool by_itself);
    };
    // Machine m can be shot at: it is up, and about in the picture.
    static bool can_be_hit(const Machine& m, const Step& s);
    static void draw_squad(double t, const Pen& pen, const SceneState& st, const Squad& sq);
    static void draw_sight(double t, const Pen& pen, const SceneState& st, const Sight& sg);
    static void label_sight(const Pen& pen, const Sight& sg, Scene* out);
    int targets(Vec3* out, int max) const override;
    std::string best_text() const override;

    enum State { kPause, kWave, kOver };
    State state() const { return state_; }
    int machines() const { return n_; }
    const Machine& machine(int i) const { return m_[i]; }
    int aimed() const { return aimed_; }               // the one in the sight (-1: none)
    int left() const { return left_ + n_; }            // of this wave
    int wave() const { return wave_; }
    int health() const { return health_; }
    int shots() const { return shots_; }
    bool reloading() const { return reload_t_ > 0; }
    int downed() const { return downed_; }
    int hurt() const { return hurt_; }                 // how often it was hit
    int score() const { return score_; }
    int best() const { return best_; }
    int times() const { return 1 + std::min(4, chain_ / 3); }   // what a machine counts, for the ones downed since the last hit taken
    double scale() const { return indoor_ ? 1 : kOutdoors; }
    static double radius(Kind k) { return k == kScout ? 0.20 : k == kWarden ? 0.33 : 0.45; }   // of what can be hit
    static int most_hp(Kind k) { return k == kScout ? 6 : k == kWarden ? 24 : 60; }
    static int points(Kind k) { return k == kScout ? 100 : k == kWarden ? 300 : 1000; }
    static int harm(Kind k) { return k == kScout ? 8 : k == kWarden ? 14 : 20; }
    static int count_of(int wave) { return std::min(12, 2 + wave); }
    static int at_once(int wave) { return wave < 2 ? 2 : wave < 4 ? 3 : kMostUp; }
    bool takes_trigger() const override { return by_button_; }
    // "fire": 0, it fires by itself; 1, with the pilot's button. "aim": 0, where the nose points; 1, by itself.
    void set_option(double, const char* id, double value) override {
        if (!std::strcmp(id, "fire")) by_button_ = value >= 0.5;
        else if (!std::strcmp(id, "aim")) auto_aim_ = value >= 0.5;
    }
    double heading() const { return heading_; }        // where the gun points
    double aim_s() const { return std::max(1.8, 3.2 - 0.15 * wave_); }   // from taking aim to its shot

protected:
    void begin(double t) override;
    void fly(const Step& s, const Field& f) override;
    void end(double t) override;
    void say(double t, GameText* out) const override;

private:
    Squad squad() const;
    Sight sight() const;
    void run(double t);
    bool place(const Step& s, const Field& f, bool heavy, const Vec3* but, Vec3* at);
    void keep_level(const Step& s);
    bool raise(const Step& s, const Field& f);
    void shoot(const Step& s);
    void take(double t);                               // a machine's shot arrives
    double rest(double t) { return t + rng_.in(2.5, 5.5) * std::max(0.55, 1 - 0.05 * wave_); }

    State state_ = kPause;
    Machine m_[kMostUp];
    Wreck wreck_[kMostUp];
    Shot shot_[kMostUp];
    int n_ = 0, wrecks_ = 0, coming_ = 0;
    int wave_ = 0, left_ = 0, health_ = kHealth, shots_ = kShots;
    int score_ = 0, best_ = 0, downed_ = 0, chain_ = 0, hurt_ = 0;
    double next_t_ = 0, over_t_ = -1e9;                // the next wave, or the next machine
    double aim_t_ = 0;                                 // no machine takes aim before this: one after the other
    int aimed_ = -1;
    double on_t_ = -1, off_t_ = 0;                     // on a machine since; off any since
    double shot_t_ = -1e9, reload_t_ = -1, hurt_t_ = -1e9;
    bool core_ = false, missed_ = false;               // the last shot was in the middle; at nothing
    bool by_button_ = false, auto_aim_ = false;        // the pilot fires; the gun aims by itself
    int before_ = 0;                                   // the best when the run began,
    bool told_ = false;                                // and that it is beaten was said
    Vec3 hit_at_;                                      // where it went
    double heading_ = 0, rise_ = 0, level_ = 0;        // the sight: its heading, and how far over level, radians
    Swing swing_;
    bool far_ = false;
    double level_z_ = 0;                               // the quad's height lately, as z
    bool level_ok_ = false;
};

}  // namespace ar
