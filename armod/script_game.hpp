#pragma once
// A game whose rules are a mod's script (main.luau), as one more ar::Game: the session, the
// mini-map, the recording and the simulation see nothing new.
//
// The script adds things and is told what happens to them; this places them, watches them and
// draws them. Where a thing may be is not the script's to say: every place goes through the
// field's rules (ar/field), as the built-in games' do - nothing under the floor, over the top,
// outside the play area or over the pilot - and there is no call that turns that off.
//
// The script, per picture: what was passed or ran out (pass, expire), what could now be placed
// (placed), then update(dt). On the ground it is not run. A script that is stopped (armod/vm)
// leaves the plain HUD and two lines that say so.
#include <functional>
#include <memory>
#include <map>
#include <string>
#include <vector>

#include "ar/games.hpp"
#include "armod/devices.hpp"
#include "armod/package.hpp"
#include "armod/program.hpp"
#include "armod/saves.hpp"
#include "armod/vm.hpp"

namespace armod {

class ModScene;

// A mod whose rules are a program ("engine": "program", armod/program.hpp): the same calls and the
// same events as a script's, sent over a line to a process in a box. Here it is one more script
// game: a script of the goggles' own stands where the mod's would, and passes each event on.
struct ProgramRun {
    std::string elf;            // the program; empty: the mod's own for this receiver (bin/<soc>/main)
    std::string file;           // the checker's: the file elf was read from (see Process::start)
#if KESTREL_BOARD_VRXPRO
    bool all_walls = true;      // goggles: a box with a wall missing is a program that is not run
#else
    bool all_walls = false;     // a computer (the checker, the tests): the walls this user may put up
#endif
    BoxLimits box;
    Saves* saves = nullptr;     // what it keeps from one flight to the next, and where; null: nothing is kept (the checker, a trial)
    bool author = false;        // put on by hand, by who writes it: what is left out of the picture is said in the HUD
    bool wait_load = false;     // the script is read to its end before anything else (the checker; a mod about to be put on)
};

class ScriptGame : public ar::Game {
public:
    static constexpr int kMostThings = 64;
    static constexpr int kMostLog = 400;

    ScriptGame(std::shared_ptr<const Package> pkg, const VmLimits& lim = VmLimits(), const ProgramRun& run = ProgramRun());
    ~ScriptGame() override;

    void restart(double t) override;
    void again(double t) override;
    void moved(double t, const ar::Field& f) override;
    void trick(double t, const motion::Trick& tr) override;
    void set_option(double t, const char* id, double value) override;
    bool takes_trigger() const override;
    bool wants_place() const override;
    void set_home(const ar::Vec3& at) override;
    void set_palette(const ar::Palette& p) override;
    bool wants_ground() const override;
    bool draws_course() const override;
    bool own_course() const override;
    void set_place(double t, int id, const ar::Vec3& at) override;
    void set_button(double t, bool there) override;
    ar::Keeps* keeps() override;
    void draw(double t, const ar::Pen& pen, const ar::SceneState& st) const override;
    void labels(double t, const ar::Pen& pen, const ar::SceneState& st, ar::Scene* out) const override;
    int targets(ar::Vec3* out, int max) const override;
    std::string best_text() const override;
    std::map<std::string, int> offers() const override;
    bool on_course() const override;
    bool speaks(double t) const override;
    void course(double t, const ar::CourseNow& now, const std::vector<ar::CourseEvent>& events) override;
    ar::CourseMates mates() const override;
    std::shared_ptr<const sound::SoundSet> sound_set() const override { return sounds_; }

    // A map of the pilot's for it ("content" in mod.json): the script reads it as content.<id>.
    void set_map(double t, const ar::GameMap& m, ar::MapPlace place, const ar::Vec3& from_home, bool taking_off) override;

    // A setting of the mod's ("settings" in mod.json), by its id: the number of the choice.
    void set_setting(const std::string& id, int value);

    bool stopped() const { return vm_.stopped(); }
    const Vm& vm() const { return vm_; }
    const Package& package() const { return *pkg_; }
    // What happened, a line each: the mod's own print(), every event given to it and every word
    // it put on the HUD, with the time. For the checker's transcript; off unless asked for.
    void keep_log(bool on, int most = kMostLog);   // (what it printed while it loaded comes first)
    const std::vector<std::string>& log() const { return log_; }
    // For the checker: the rings that have waited over secs for a place, each in words; and whether the script has a function for an event.
    std::vector<std::string> unplaced(double secs) const;
    bool listens(const std::string& event) const;
    // While the log is kept: how often each event was given to the script, and each sound played by it ("sound.pass").
    const std::map<std::string, int>& counts() const { return counts_; }
    int count() const;   // things that are up
    // A program's: whether it is one, the walls of its box, the longest it took to answer (ms), and
    // how often it was waited for in vain (its answer came a picture later).
    bool program() const;
    std::string walls() const;
    double slowest_ms() const;
    double usual_ms() const;   // (the mean)
    int late() const;
    // Its script has a process of its own ("api": "2.0"); it is still reading the mod's files.
    bool own_process() const;
    bool loading() const;
    const ModScene* scene() const;   // what it has put into the world; null: a mod of the first kind
    bool has_things() const override { return own_process() && !stopped(); }
    void hide_things(double t) override;

    struct Impl;
    using ar::Game::Step;   // (for the kinds of thing: armod/kinds.hpp)

protected:
    void lifts(const Step& s, const ar::Field& f) override;
    void ground(const Step& s, const ar::Field& f) override;
    void begin(double t) override;
    void fly(const Step& s, const ar::Field& f) override;
    void end(double t) override;
    void say(double t, ar::GameText* out) const override;

private:
    friend struct Impl;
    std::shared_ptr<const Package> pkg_;
    ProgramRun run_;
    Vm vm_;
    std::unique_ptr<Impl> d_;
    std::shared_ptr<const sound::SoundSet> sounds_;   // the package's, and what the script made as it was read
    bool logging_ = false;
    int most_log_ = kMostLog;
    std::vector<std::string> log_;
    std::map<std::string, int> counts_;
};

// What the pictures waited for scripts since it was last asked, for the log. The drawing thread's own.
struct Waits { double ms = 0, most_ms = 0; int pictures = 0, late = 0; };
Waits take_waits();

// What makes one, for ar::Games.
struct ScriptSource : ar::GameSource {
    std::shared_ptr<const Package> pkg;
    VmLimits limits;
    ProgramRun run;
    std::unique_ptr<ar::Game> make() const override { return std::unique_ptr<ar::Game>(new ScriptGame(pkg, limits, run)); }
};

}  // namespace armod
