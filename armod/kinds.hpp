#pragma once
// Private to armod: the kinds of thing that are more than one ring. Each is placed, watched and
// drawn here, by the same rules as the built-in game it was lifted from; the script only says
// when, and is told what happened.
//
// A new kind: a file armod/kind_<game>.cpp with its class and a function that lists what the file
// has (kinds.cpp calls each of those). Nothing else in armod needs to know of it.
#include <cmath>
#include <initializer_list>
#include <memory>
#include <string>
#include <vector>

#include "ar/draw.hpp"
#include "ar/field.hpp"
#include "ar/scene.hpp"
#include "armod/script_game.hpp"

struct lua_State;

namespace armod {

// The most corners in one picture. The drawing is the goggles' own work and in no budget of the mod's: 64
// large things are many times the 20,000 of the largest game that came with the goggles.
constexpr int kMostDrawn = 120000;

using Step = ScriptGame::Step;

inline ar::Vec3 along(double heading) { return { std::cos(heading), std::sin(heading), 0 }; }
// A ring standing up, facing a heading.
inline ar::Hoop standing(const ar::Vec3& c, double heading, double r) { return { c, { -std::sin(heading), std::cos(heading), 0 }, { 0, 0, -1 }, r }; }
inline ar::Vec3 normal(const ar::Hoop& h) { return { h.y.y * h.x.z - h.y.z * h.x.y, h.y.z * h.x.x - h.y.x * h.x.z, h.y.x * h.x.y - h.y.y * h.x.x }; }
inline double way(const ar::Vec3& a, const ar::Vec3& b) { return std::atan2(b.y - a.y, b.x - a.x); }
inline double wrap(double a) { return std::remainder(a, 2 * ar::kPi); }
// The next to fly to is out of the picture: which way.
inline void point_to(const ar::Pen& pen, const ar::Vec3& w, const ar::Rgb& c, const ar::SceneState& st) {
    if (!pen.sees(w, 40)) pen.arrow(pen.to_camera(w), c, st.pal.ground, 70, 40);
}

// What a kind may use of the game it is in.
struct KindHost {
    virtual ~KindHost() = default;
    virtual ar::Rng& rng() = 0;                       // the game's dice: every draw in the order the built-in game made them
    virtual bool indoor() const = 0;
    virtual void no_room(bool none) = 0;              // the play area has no room for this: said to the pilot
    // What no_room was told last, and when the game looks for room again: both are the game's own, which
    // start over with the button and with another play area - also on the ground, where no thing is told.
    virtual bool none() const = 0;
    virtual double& look_t() = 0;
    virtual bool spot(const ar::Field& f, const ar::Vec3& from, double ahead, double near_m, double far_m, double spread, ar::Vec3* at, double* facing) = 0;
    virtual double worth(const Step& s, const ar::Field& f, const ar::Vec3& c, double near_m, double far_m, const ar::Vec3& last) = 0;
    virtual double margin() const = 0;
    virtual double thin() const = 0;
    virtual double heading_of(const Step& s) const = 0;   // where the quad is going, along the ground
    virtual void passed(double t) = 0;                // a target reached: the streaks
    virtual double pace() const = 0;                  // the ground speed, eased over 3 s
    virtual ar::Vec3& kept(int what) = 0;             // a place remembered from one flight to the next
    // Anything of a kind's that outlives the thing itself: things are made anew with each flight,
    // and with Down (the script's start runs again). Empty at first; the kind puts its own in.
    virtual std::shared_ptr<void>& keep(const std::string& key) = 0;
    virtual bool flying() const = 0;
    virtual double now() const = 0;
    virtual const Step* step() const = 0;             // null: no picture's rules are running
    virtual const ar::Field* field() const = 0;
    // The pilot's button is held, or was pressed since the last picture.
    virtual bool firing() const = 0;
    // To the script: the function of that name with the thing, then the `more` values on its stack.
    virtual void raise(const char* handler, int slot, int more) = 0;
    virtual void note(const std::string& line) = 0;   // the transcript
    virtual void charge(int steps) = 0;               // work done for the script counts against its budget
    // The goggles make a world (true), or are done with this picture's part of it: not the mod's time (Vm::aside). See Making.
    virtual void aside(bool on) = 0;
    // How a world to fly in comes up (ar/wave): the game's own, and it has one world at a time (Kind::world).
    virtual ar::Wave& wave() = 0;
    // The script's start runs because of Down (from the start again), in the same flight: a world that is up may stay
    // up, and this is how it was coming up. Null: a new flight, or everything is to be put up anew.
    virtual const ar::Wave* stood() const = 0;
    // How often the field has become another one: what was laid out for the one before is no good any more.
    virtual uint32_t moves() const = 0;
    // The world to fly in that is there (Kind::world), if one is.
    virtual const struct Kind* world_there() const = 0;
    // The script's stack, for the values of an event (raise).
    virtual lua_State* stack() const = 0;
    // The thing a kind was made with as one of its options ({ clear_of = tail }), if it is still there.
    virtual std::shared_ptr<struct Kind> other(int slot) const = 0;
};
// While there is one, what is done is the making of a world.
struct Making {
    KindHost& h;
    explicit Making(KindHost& host) : h(host) { h.aside(true); }
    ~Making() { h.aside(false); }
    Making(const Making&) = delete;
    Making& operator=(const Making&) = delete;
};
enum { kKeptLineFirst, kKept };

struct Kind {
    virtual ~Kind() = default;
    virtual const char* name() const = 0;
    // After update, each picture: what was flown through, by, or ran out - as events.
    virtual void sense(KindHost& h, int slot, const Step& s, const ar::Field& f) = 0;
    virtual void draw(const KindHost& h, double t, const ar::Pen& pen, const ar::SceneState& st) const = 0;
    virtual int targets(ar::Vec3* out, int max) const = 0;
    // Words beside what it has up.
    virtual void labels(const KindHost& h, double t, const ar::Pen& pen, const ar::SceneState& st, ar::Scene* out) const { (void)h; (void)t; (void)pen; (void)st; (void)out; }
    // A trick was read, before the script's own trick is told of it.
    virtual void trick(KindHost& h, int slot, double t, const motion::Trick& tr) { (void)h; (void)slot; (void)t; (void)tr; }
    // Something of it is within m of c: for another kind that keeps clear of it.
    virtual bool near(const ar::Vec3& c, double m) const { (void)c; (void)m; return false; }
    // It stays up over a landing, to be looked at: until the next flight makes its things anew.
    virtual bool stays() const { return false; }
    // It is a world to fly in, that comes up as one (KindHost::wave): a game can have one of those up at a time.
    virtual bool world() const { return false; }
    // Its things are kept by place from one day to the next (ar::Keeps): the session's files.
    virtual ar::Keeps* keeps() { return nullptr; }
    // thing.key: pushes it and says true; false: it has nothing of that name (keys() says what it has).
    virtual bool get(KindHost& h, lua_State* L, const char* key) = 0;
    virtual bool set(KindHost& h, lua_State* L, const char* key, int value) { (void)h; (void)L; (void)key; (void)value; return false; }
    virtual const char* keys() const = 0;
};

// The thing a method was called on (line:lay() - the first value), as its kind. Null: it is gone.
Kind* kind_arg(lua_State* L, KindHost** host, int* slot = nullptr);
[[noreturn]] void kind_error(lua_State* L, const std::string& what);
// An option of a table of them, as world.add reads its own.
double kind_num(lua_State* L, int opts, const char* key, double def, double lo, double hi, const char* what);

// Every key of a table of options must be one of these: a typing mistake is said, not ignored.
void kind_keys(lua_State* L, int opts, const char* what, std::initializer_list<const char*> known);
bool kind_bool(lua_State* L, int opts, const char* key, bool def, const char* what);
// An option that is another thing ({ clear_of = tail }): its slot, for KindHost::other. -1: not given.
int kind_thing(lua_State* L, int opts, const char* key, const char* what);

// What the worlds to fly in have in common (kind_building, kind_island, kind_canyon): the world itself is ar/'s, the
// same one the built-in game stands in; what is flown through or into is told to the script as it is found.
struct WorldKind : Kind, ar::WorldHost {
    WorldKind(KindHost& h, lua_State* L);      // (an error to the script if there is one already)
    bool world() const override { return true; }
    ar::Rng& dice() override { return h_->rng(); }
    ar::Wave& rise() override { return h_->wave(); }
    double rate(const Step& s, const ar::Field& f, const ar::Vec3& c, double near_m, double far_m, const ar::Vec3& last) override { return h_->worth(s, f, c, near_m, far_m, last); }

protected:
    // An event, with the `more` values that are on the stack. False: the script took the world away in it.
    bool tell(const char* event, int more) {
        if (gone()) { lua_drop(more); return false; }
        h_->raise(event, slot_, more);
        return !gone();
    }
    bool gone() const { return h_->other(slot_).get() != this; }
    void lua_drop(int n);
    // In a table on the top of the stack.
    void put_word(const char* key, const std::string& v);
    void put_num(const char* key, double v);
    void put_flag(const char* key, bool v);
    KindHost* h_;
    int slot_ = -1;                 // known from the first picture on
};

// What a file of kinds has.
struct KindEntry {
    const char* name;                                                       // world.add("name", { ... })
    std::shared_ptr<Kind> (*make)(KindHost& h, lua_State* L, int opts);     // (it checks its own options: kind_keys)
    const char* events;                                                     // functions of the script's that only it calls: "hit take", or ""
};
void snake_kinds(std::vector<KindEntry>* out);        // kind_snake.cpp
void coin_kinds(std::vector<KindEntry>* out);         // kind_coins.cpp: Coin Run
void playground_kinds(std::vector<KindEntry>* out);   // kind_playground.cpp: Freestyle Playground
void race_kinds(std::vector<KindEntry>* out);         // kind_race.cpp: Air Race
void lockdown_kinds(std::vector<KindEntry>* out);     // kind_lockdown.cpp
void building_kinds(std::vector<KindEntry>* out);     // kind_building.cpp: Bando
void island_kinds(std::vector<KindEntry>* out);       // kind_island.cpp: Worlds
void canyon_kinds(std::vector<KindEntry>* out);       // kind_canyon.cpp: Worlds
const std::vector<KindEntry>& kinds();                // all of them (kinds.cpp)

}  // namespace armod
