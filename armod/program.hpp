#pragma once
// A mod whose rules are a program (its own built code, "engine": "program"), run as a process of
// its own in a box. A mod is somebody else's code running while a quad is in the air, and this
// one is not a script the goggles can count the steps of: so it is kept out of everything.
//
// The walls, each put up before a byte of the program runs:
//  - It is never a file: its bytes go from the mod's zip to memory and are started from there.
//  - A process of its own, with namespaces of its own: no network, no other process to see,
//    an empty folder for a disk. Its user is nobody, and it can gain nothing (no_new_privs).
//  - A list of the few system calls it may make (read and write on the two ends it was given,
//    memory, the clock). Every other one is refused: no file, no socket, no second process.
//  - Memory: a cap it cannot lift.
//  - Its turn at the processor comes after the goggles' own work (nice 10).
//  - Time: it is asked, and waited for only so long (ScriptGame); one that does not answer is ended.
//
// What it says and is told goes over one socket, a line each (modkit/sdk/fpvos_mod.h has the
// other end). Nothing it sends is trusted: armod/script_game reads it as it reads a script's calls.
//
// kAll is what goggles do: a wall that cannot be put up is a program that is not run. On a
// computer (the checker, the tests) the user may not be allowed to build some of them, and the
// program is the author's own: kCan puts up the ones it can and says which.
#include <cstddef>
#include <string>
#include <vector>

struct lua_State;

namespace armod {

struct BoxLimits {
    size_t memory = 64u << 20;        // bytes of address space
    size_t most_line = 256u << 10;    // one line of its
    size_t most_hello = 2048;         // but its hello: the events it has a function for, each named once
    double hello_ms = 1500;           // to start and say what it answers to
    double answer_ms = 1;             // waited for, a picture: in flight its process shares the processors with the
                                      // radio, the video and the tracker, and 4 ms cost the HUD every second picture
    double late_s = 0.5;              // an answer owed for this long: it is ended
    int most_owed = 64;               // or this many of them
};

class Process {
public:
    enum Box { kAll, kCan };
    enum Got { kLine, kLate, kGone };

    Process() = default;
    ~Process();
    Process(const Process&) = delete;
    Process& operator=(const Process&) = delete;

    // The program (a static executable for this machine), started in its box. False: why.
    // file: where the checker read it from. Only a computer that is not Linux uses it: there is no
    // box there, and the author's own program is started from its own file.
    bool start(const std::string& elf, Box box, const BoxLimits& lim, std::string* why, const std::string& file = std::string());
    // What a mod's script is run by (modhost/), and what it has in common with the goggles beside its lines: the
    // mod's files, to read (4), and the memory its models and its list of things go through (5). -1: none of that.
    // zip: and its zip on the card, to read (6), where its models and pictures are left in it.
    struct Shared { int files = -1, memory = -1, zip = -1; };
    void share(const Shared& s) { share_ = s; }             // (before start; whoever opened them closes them)
    // A piece of memory without a name, n bytes long, that nobody can make shorter; what is given is in it.
    // fixed: nor write to. -1: none to be had.
    static int memory(size_t n, const std::string* what = nullptr, bool fixed = false);

    // A line to it, never waited for: one it has no room for, because it does not read what it is told,
    // ends it. False: it is gone.
    bool send(const std::string& line);
    // Its next line, waited for so long. The one after the goggles' hello may be most_hello long, the
    // others most_line: one that is longer ends it (kGone). Bytes of its that are no letters (under 32,
    // and 127) are handed on as "?", a tab as a space.
    Got line(std::string* out, double wait_ms);
    // Ended, now.
    void stop(const std::string& why = std::string());
    bool running() const { return pid_ > 0; }
    const std::string& why() const { return why_; }       // why it is gone
    const std::string& walls() const { return walls_; }   // the walls that are up: "memory calls names nobody"
    const BoxLimits& limits() const { return lim_; }
    int pid() const { return pid_; }
    size_t held() const { return in_.size(); }            // bytes of its lines kept here now

    // One that was killed, its end not waited for by who killed it (the thread that draws): it may be in the middle of
    // a read from the card, or of taking its box down.
    static void let_go(int pid);

    // Whether this build and this machine can run one at all.
    static bool possible();
    static double now_ms();

private:
    Shared share_;
    void gone(const std::string& why);
    BoxLimits lim_;
    int pid_ = -1, fd_ = -1;
    std::string in_, why_, walls_;
    size_t head_ = 0;
    bool hello_ = false;   // it was said hello to ("H ..."): its next line is its own hello, a short one
};

// What goes over the line, as text: a number, true, false, nil, "text", <x,y,z> (a place or a way,
// the script's axes), @7 (a thing, by the number the program gave it), { a=1, b={...}, 3, 4 }.
struct Wire {
    // Values apart by commas, pushed on L. How many; -1: not well written (why says what).
    // thing(h) pushes the thing of that number (or nil).
    struct Things {
        virtual ~Things() = default;
        virtual void push(lua_State* L, int handle) = 0;
        virtual int handle_of(lua_State* L, int idx) = 0;   // 0: not one of the program's
    };
    static int read(lua_State* L, const char* p, const char* end, Things* things, std::string* why);
    // The value at idx, written. False: it cannot be sent (a function).
    static bool write(lua_State* L, int idx, Things* things, std::string* out, int deep = 0);
    static void quote(const char* s, size_t n, std::string* out);
};

// The program every script of its own process is run by (modhost/), as it was built with the goggles' own. Empty:
// this build has none.
std::string mod_host_elf();
// On a computer that is not Linux the checker is that program itself, when it is started with kModHostWord: its own file.
extern std::string mod_host_file;
extern std::string mod_host_other;     // the tests': another program in its place, one that means harm
constexpr const char* kModHostWord = "--mod-host";

}  // namespace armod
