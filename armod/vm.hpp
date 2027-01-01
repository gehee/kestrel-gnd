#pragma once
// One mod's script, run in a box: a Luau state with no way out of it and three limits it cannot
// lift. A mod is somebody else's code running while a quad is in the air.
//
//  - No files, no clock of the day, no network, no way to load code but the mod's own files:
//    the libraries that have those are not opened, and what is opened is read-only.
//  - Memory: its own allocator, which says no past the cap.
//  - Work: counted in steps - one for every place Luau can be stopped at (a loop going round, a
//    call, a return), and what the host charges for its own calls. Steps are counted, not timed,
//    so the same mod on the same flight uses the same number on every machine, and the checker
//    on a computer can say what it will cost on the goggles. A picture has so many; a mod that
//    takes more is stopped there and then. Behind it the thread's own CPU time, for what steps
//    do not see.
//
// Stopped is for good: the mod's code is not entered again, and why() says why. Whoever holds
// the Vm then shows the plain HUD.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

struct lua_State;

namespace armod {

struct VmLimits {
    size_t heap = 4u << 20;       // bytes of script memory
    int load_steps = 200000;      // to load it and run its top once
    int frame_steps = 3000;       // a picture
    double load_ms = 400;         // CPU, behind the steps
    double frame_ms = 6;
    int most_log = 200;           // lines of print kept
    // The clock is looked at when a call of the mod's returns, too (Vm::call). Not for a game that came with
    // the goggles (ScriptGame turns it off): those are held to the clock where they always were, at every
    // 64th step, until their slowest pictures are measured on the goggles themselves.
    bool time_at_return = true;
};

class Vm {
public:
    enum Why { kRunning = 0, kError, kSteps, kTime, kMemory };

    explicit Vm(const VmLimits& lim);
    ~Vm();
    Vm(const Vm&) = delete;
    Vm& operator=(const Vm&) = delete;

    // The state the host's own tables go into, before seal(); null: no memory for one.
    lua_State* host() const { return L_; }
    // Everything in it read-only from here, and the mod's own thread made: its globals are its
    // own, over the host's.
    bool seal();
    // The mod's thread: what its code runs on (after seal()).
    lua_State* L() const { return T_; }

    // A new picture, or the load: so many steps and so much CPU from now.
    void budget(int steps, double ms);
    // Source to a function on L's stack. False: stopped, with the file and line.
    bool load(const std::string& file, const std::string& source);
    // The function and its nargs on L's stack, called. False: stopped (an error in it stops it
    // too), and the stack is as it was before the function.
    bool call(int nargs, int nresults);
    // A host call costs this much (from inside one).
    void charge(int steps) { left_ -= steps; }

    // From here (true) to there (false) the goggles make a world for the mod - an island, a canyon, a building: their
    // own work, in slices of many pictures one after another, and not the mod's time. A call of the mod's in
    // between counts as ever. Not without end: one that has a new world made all the time is held to the clock again.
    void aside(bool on);

    void stop(Why why, const std::string& text);
    // Why it was stopped, with the place in the mod's script that was at work, where that is known apart from the error.
    void said_at(const std::string& place) {
        if (!stopped()) return;
        if (text_.compare(0, 8, "program:") == 0) text_.erase(0, std::min(text_.size(), text_.find(": ") + 2));   // (the goggles' own line for it)
        text_ = (place + ": " + text_).substr(0, kMostText);
    }
    // An error came out of the state with no protected call around it (the host at work on the mod's
    // state: a value pushed, a table made, and no memory left for it). Luau is built as C++, so that
    // is a C++ exception through whoever was at work; they catch it and say so here. Stopped, and
    // the state is left as it was thrown out of: nothing but the Vm's end touches it again.
    void thrown();
    bool stopped() const { return why_ != kRunning; }
    Why why() const { return why_; }
    const std::string& why_text() const { return text_; }   // "main.luau:12: attempt to ..."
    // As a pilot reads it.
    const char* why_words() const;

    int used() const { return budget_ - left_; }     // this picture, so far
    int worst() const { return worst_; }             // the most a picture has taken
    double slowest_ms() const { return slowest_ms_; }   // and the longest, by the clock behind the steps (its calls' ends)
    double making_ms() const { return making_most_ms_; }   // the longest the goggles were at a world of its in one picture (aside)
    void note_frame();                               // the picture is over: counted into worst()
    size_t heap() const { return heap_; }
    size_t peak() const { return peak_; }
    const VmLimits& limits() const { return lim_; }

    // What print() gives: to a log (the checker's transcript), or nowhere.
    std::function<void(const std::string&)> on_print;

    static Vm* of(lua_State* L);
    void* user = nullptr;   // whoever runs it

private:
    static void* alloc(void* ud, void* ptr, size_t osize, size_t nsize);
    static void interrupt(lua_State* L, int gc);
    VmLimits lim_;
    lua_State* L_ = nullptr;
    lua_State* T_ = nullptr;
    size_t heap_ = 0, peak_ = 0;
    int budget_ = 0, left_ = 0, worst_ = 0;
    double t0_ = 0, ms_ = 0, slowest_ms_ = 0;
    double looked_ = 0;           // the clock on the wall when it was last looked at (interrupt)
    static constexpr size_t kMostText = 400;
    // Pictures over the time: each counts kLate, one in time takes 1 off (Vm::call).
    static constexpr int kLate = 20, kMostLate = 100, kFarOver = 10;
    int lates_ = 0;
    bool late_ = false;           // this picture's is counted
    // What aside leaves out: so much at the most, and so much of it back with each picture.
    static constexpr double kMakingMs = 3000, kMakingBackMs = 1;
    double aside_at_ = -1, making_left_ms_ = kMakingMs, making_ms_ = 0, making_most_ms_ = 0;
    bool no_memory_ = false;
    Why why_ = kRunning;
    std::string text_;
};

}  // namespace armod
