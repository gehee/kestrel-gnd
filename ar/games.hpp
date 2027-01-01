#pragma once
// The games flown over the picture without a recorded course (AR panel > Pop-up Gates,
// Coin Run, Freestyle Playground's dive tower; the rest of the playground is in ar/playground, Air Race in ar/air_race, Bando in ar/bando, Snake in ar/snake, Floating Island in ar/sky_rock, Lockdown in ar/lockdown, Sky Canyon in ar/canyon): their rules, and what each puts in the scene. One is out at a time,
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
// Indoors (ar::Room) Lockdown is played too, and Pop-up Gates has gates a whoop flies through, a few metres
// ahead of where it looks, each put up when the one before it is done with: the place wanders.
#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "ar/game_map.hpp"
#include "ar/cue.hpp"
#include "ar/draw.hpp"
#include "ar/field.hpp"
#include "ar/pose.hpp"
#include "ar/wave.hpp"
#include "base/sound_cmd.hpp"
#include "motion/tricks.hpp"

namespace sound { struct SoundSet; }   // (synth/sound_set: handed through here, and not looked into)

namespace ar {

struct Scene;
struct SceneState;
struct GameText;

// (2 was a game that is gone: the others keep their numbers)
enum class GameId { kNone = 0, kPopup, kCoins = 3, kTower, kAirRace, kBando, kSnake, kSkyRock, kLockdown, kCanyon,
                    kMod };   // kMod: one that is not built in (GameSource)
const char* game_name(GameId g);   // "POP-UP GATES"

// What a game keeps by place from one day to the next (Coin Run's coins, with the best time
// there): the session reads and writes the files, the game never sees where on the earth it is.
struct Keeps {
    virtual ~Keeps() = default;
    virtual int kept_count() const = 0;                                    // so many, once they are all out
    virtual void give(const Vec3* at, int n, double best_s) = 0;           // from the files: only while none are out
    virtual bool take_change() = 0;                                        // they, or the best, are new: to be kept. True once.
    virtual Vec3 kept_at(int i) const = 0;
    virtual double kept_best() const = 0;
};

// One stretch of the way flown, from a to b, up to t.
struct Step { double t, t0; Vec3 a, b, v; double height; Pose pose; };

// A world to fly in (ar/bando's building, ar/sky_rock's island, ar/canyon's gorge) is apart from the rules of the
// game played in it: those are the game's - one of this folder's, or a mod's script. This is what
// a world needs of the game it stands in.
struct WorldHost {
    virtual ~WorldHost() = default;
    virtual Rng& dice() = 0;                                 // every draw is of the game's own dice
    virtual Wave& rise() = 0;                                // how it comes up: a game has one world at a time
    virtual double rate(const Step& s, const Field& f, const Vec3& c, double near_m, double far_m, const Vec3& last) = 0;   // Game::worth
};

// The pilot's course as a game is told of it (Game::course): the goggles' own to record, choose, keep, time and
// draw (ar/session); what a gate, a lap and a best lap are worth is the game's.
struct GateNed;
struct Palette;
struct CourseNow {
    const std::vector<GateNed>* at = nullptr;   // where its gates are, as they stand now
    std::string name;                // "": none out
    int gates = 0, next = 0;         // the one to fly through, from 1
    double dist = -1;                // to it; -1: not known
    bool recording = false;          // a new one is being recorded: nothing counts
    bool in_lap = false;
    int lap = 0, laps = 0;           // the lap being flown, from 1; how many this flight has done
    double lap_s = 0, last_s = 0, best_s = 0;   // 0: none yet; the best as kept with the course
    bool have_delta = false;
    double delta_s = 0;              // against the best lap (Race::delta)
};
struct CourseEvent {
    enum Kind { kGate, kLap, kLapStart } kind = kGate;
    int gate = 0;                    // from 1
    double t = 0;
    double lap_s = 0, before_s = 0;  // kLap: its time, and the best before it (0: there was none)
    bool best = false;               // kLap: better than any on this course; kLapStart: the first since gate 1 was waited for
};
// What flies along, as the game wants it: the best lap, the same so much faster (0.03: 3 %), the last flights' ways.
struct CourseMates { bool ghost = false; double rabbit = 0; int lines = 0; };

class Game {
public:
    static constexpr double kMarginM = 1.5;     // a pass's, past the ring: the GPS is not exact
    static constexpr double kAgainS = 8.0;      // a run over: the next starts by itself
    static constexpr double kSummaryS = 15.0;   // how it went, after landing
    static constexpr double kGapS = 0.3;        // steps farther apart are not one path flown

    // Where the quad is going, along the ground, radians: its way, or slow, where it looks.
    static double way_of(const ar::Step& s);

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
    // One of the panel's choices for it ("race_level": 0..2, "race_gap": 0.7..1.6, "canyon"). A game
    // that has no such choice does nothing.
    virtual void set_option(double t, const char* id, double value) { (void)t; (void)id; (void)value; }
    // One of its maps, made by the pilot (ar/game_map.hpp; m.map null: none is chosen any more), and its take-off as
    // seen from this flight's, as far as that is known: said on the ground when another is chosen, and once as a
    // flight begins, before begin().
    virtual void set_map(double t, const GameMap& m, MapPlace place, const Vec3& from_home, bool taking_off) { (void)t; (void)m; (void)place; (void)from_home; (void)taking_off; }
    // Where that map's places are counted from: this flight's take-off, or where the quad stands. Said before set_map.
    virtual void set_home(const Vec3&) {}
    // The HUD theme's colours.
    virtual void set_palette(const Palette&) {}
    // On the ground, in every picture its place is known in: before the flight and after it.
    virtual bool wants_ground() const { return false; }
    void rest(double t, const Pose& p, const Field& f);
    // The pilot's button (Betaflight's USER1) is this game's trigger now, held or let go, and does not put
    // its targets up anew.
    virtual bool takes_trigger() const { return false; }
    // The field's number, one for each place the pilot takes off from, and where that place is (ar/places): told once, soon after the take-off.
    virtual bool wants_place() const { return false; }
    virtual void set_place(double t, int id, const Vec3& at) { (void)t; (void)id; (void)at; }
    // It has put things of a mod's own into the picture (armod/scene): the pilot can take them away, and have them
    // back, by holding the button (Session::user1), and no mod can keep that from the pilot.
    virtual bool has_things() const { return false; }
    virtual void hide_things(double t) { (void)t; }
    void trigger(bool held) { pulled_ = pulled_ || (held && !trigger_); trigger_ = held; }
    void forget_pull() { pulled_ = false; }   // (it was pulled while the game stood still: no shot for later)
    // Whether Betaflight has such a button at all.
    virtual void set_button(double, bool there) { no_button_ = !there; }
    // What happened since the last call, to be heard (ar/cue).
    CueSet take_cues() { const CueSet c = cues_; cues_ = 0; return c; }
    // The same as sounds to be played, and a mod's own with them; and the sounds they are of (null: its package's).
    base::SoundList& sounds() { return sounds_; }
    bool in_flight() const { return flying_; }
    uint32_t serial() const { return serial_; }              // another for every game made
    virtual std::shared_ptr<const sound::SoundSet> sound_set() const { return nullptr; }
    // How what it has put up comes up, where that is a world to look at (Floating Island, Sky Canyon, Bando).
    const Wave& wave() const { return wave_; }
    void show_at_once() { wave_.at_once(); }                 // (tests: a world is there as soon as it is up)
    // Null: it keeps nothing by place.
    virtual Keeps* keeps() { return nullptr; }
    virtual void draw(double t, const Pen& pen, const SceneState& st) const = 0;
    // Words beside what it has up.
    virtual void labels(double, const Pen&, const SceneState&, Scene*) const {}
    // What it says; no field: where the take-off was is not known yet, and nothing is put up.
    void text(double t, bool field, GameText* out) const;
    // Where its targets are, the one to fly to first (the mini-map's).
    virtual int targets(Vec3* out, int max) const = 0;
    // The best so far, as it is read ("14 RINGS"); empty: none yet.
    virtual std::string best_text() const = 0;
    // Values its page offers for options of its, by their ids: the canyon that is flown in, to be kept.
    virtual std::map<std::string, int> offers() const { return {}; }
    // It is flown over the pilot's course (AR Gates): the gates are up, in the air and on the ground, and the race's own
    // panel is, unless the game speaks itself.
    virtual bool on_course() const { return false; }
    virtual bool speaks(double) const { return true; }
    virtual void course(double t, const CourseNow& now, const std::vector<CourseEvent>& events) { (void)t; (void)now; (void)events; }
    virtual CourseMates mates() const { return {}; }
    // It draws the course's gates and its line itself: the goggles leave theirs out.
    virtual bool draws_course() const { return false; }
    // It flies a course of its own just now, and times it: the pilot's is put aside, with its laps and its gates on the
    // map, until it says otherwise.
    virtual bool own_course() const { return false; }

protected:
    using Step = ar::Step;
    virtual void lifts(const Step& s, const Field& f) { (void)s; (void)f; }   // as it takes off, before begin(): what is known of the flight
    virtual void ground(const Step& s, const Field& f) { (void)s; (void)f; }
    virtual void begin(double t) = 0;                        // a new flight, or from the start again
    virtual void fly(const Step& s, const Field& f) = 0;
    virtual void end(double t) = 0;                          // the flight is over
    virtual void say(double t, GameText* out) const = 0;     // title, sub, bar
    void flash(double t, bool good, const char* fmt, ...) __attribute__((format(printf, 4, 5)));
    void flash_for(double seconds) { flash_until_ += seconds - kFlashS; }   // (that one, so long)
    static constexpr double kFlashS = 1.5;

    void cue(Cue c) {
        if (!(cues_ & cue_bit(c))) sounds_.play(kCueNames[(int)c]);
        cues_ |= cue_bit(c);
    }
    // The trigger is held, or was pulled since the last picture.
    bool firing() const { return trigger_ || pulled_; }
    bool no_button_ = false;

    bool summing(double t) const { return t >= landed_t_ && t < landed_t_ + kSummaryS; }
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
    Wave wave_;
    Rng rng_ = dice_of(first_seed_);
    static Rng dice_of(uint32_t seed) { Rng r; if (seed) r.seed(seed); return r; }
    static inline thread_local uint32_t first_seed_ = 0;   // (Games::set: a mod's script throws them as it is read, before the game is there to be given any)

    CueSet cues_ = 0;

private:
    friend class Games;
    static uint32_t next_serial() { static std::atomic<uint32_t> n{ 0 }; return ++n; }
    const uint32_t serial_ = next_serial();
    base::SoundList sounds_;
    bool trigger_ = false, pulled_ = false;
    bool have_ = false;
    double prev_t_ = 0, rest_t_ = -1e9;
    static constexpr double kMovesMs = 3.0, kMovesS = 2.0;   // as fast as this for so long is flying, whatever its height
    double moves_t_ = 0;     // since when it is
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

// Twenty coins about the field, taken in any order against the clock. They hang where the quad
// has flown: the first time at a place, flying round it sets them. In a play area they are spread
// over it at once. Then they are kept, with the best time, for the next time there.
class CoinRun : public Game, public Keeps {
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
    void give(const Vec3* coins, int n, double best_s) override;
    // The coins or the best are new: to be kept. True once.
    bool take_change() override { const bool c = changed_ && n_ == kCoins; if (c) changed_ = false; return c; }
    Keeps* keeps() override { return this; }
    int kept_count() const override { return kCoins; }
    Vec3 kept_at(int i) const override { return coin_[i]; }
    double kept_best() const override { return best_; }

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

// A game that is not one of the above: an AR mod's (armod/), which this folder knows nothing more of.
struct GameSource {
    virtual ~GameSource() = default;
    virtual std::unique_ptr<Game> make() const = 0;
    std::string key;                // which, and which version of it: another key is another game
    std::string name;               // "POP-UP GATES"
    bool by_picture = false;        // it can be played without a GPS (ar::Session::plays_by_picture)
    bool indoor = false;            // and in a room
};

// The one that is out.
class Games {
public:
    GameId id() const { return id_; }
    // Another: the one before is gone, its bests with it. False: it is out already.
    // With src, the game is the one src makes: kMod's, or one of the above whose rules are now a
    // mod's script - it is then still called by its number here.
    bool set(GameId g, uint32_t seed, const std::shared_ptr<const GameSource>& src = nullptr);
    const GameSource* source() const { return src_.get(); }
    // What the one that is out is called.
    const char* name() const { return id_ == GameId::kMod && src_ ? src_->name.c_str() : game_name(id_); }
    Game* game() { return g_.get(); }
    const Game* game() const { return g_.get(); }
    CoinRun* coins() { return id_ == GameId::kCoins && !src_ ? static_cast<CoinRun*>(g_.get()) : nullptr; }
    // What the one that is out keeps by place, whether it is built in or a mod's script.
    Keeps* keeps() { return g_ ? g_->keeps() : nullptr; }
    // The built-in one of that number, if that is what is out (not a mod's in its place).
    template <class G> G* built_in(GameId g) { return id_ == g && !src_ ? static_cast<G*>(g_.get()) : nullptr; }

private:
    GameId id_ = GameId::kNone;
    std::unique_ptr<Game> g_;
    std::shared_ptr<const GameSource> src_;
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
