#include "armod/vm.hpp"

#include <algorithm>
#include <time.h>

#include <cstdlib>
#include <cstring>
#include <exception>

#include "luacode.h"
#include "lua.h"
#include "lualib.h"

namespace armod {

namespace {

double cpu_ms() {
    timespec ts;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    return ts.tv_sec * 1e3 + ts.tv_nsec * 1e-6;
}

double wall_ms() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1e3 + ts.tv_nsec * 1e-6;
}

int l_print(lua_State* L) {
    Vm* vm = Vm::of(L);
    const int n = lua_gettop(L);
    std::string line;
    for (int i = 1; i <= n && line.size() < 400; i++) {
        size_t l = 0;
        const char* s = luaL_tolstring(L, i, &l);
        if (i > 1) line += ' ';
        line.append(s, std::min(l, (size_t)400));
        lua_pop(L, 1);
    }
    vm->charge(5);
    if (vm->on_print) vm->on_print(line);
    return 0;
}

// string.find and string.split look for one text in another with no stop on the way: a long
// one in a long one is a second of work in one call. Refused before it starts.
constexpr double kMostSearch = 4e6;
int l_find(lua_State* L) {
    size_t a = 0, b = 0;
    luaL_checklstring(L, 1, &a);
    luaL_checklstring(L, 2, &b);
    if ((double)a * (double)b > kMostSearch) luaL_error(L, "string.find: the texts are too long to search one for the other");
    lua_pushvalue(L, lua_upvalueindex(1));
    lua_insert(L, 1);
    lua_call(L, lua_gettop(L) - 1, LUA_MULTRET);
    return lua_gettop(L);
}
int l_split(lua_State* L) {
    size_t a = 0, b = 0;
    luaL_checklstring(L, 1, &a);
    luaL_optlstring(L, 2, ",", &b);
    if ((double)a * (double)b > kMostSearch) luaL_error(L, "string.split: the texts are too long");
    lua_pushvalue(L, lua_upvalueindex(1));
    lua_insert(L, 1);
    lua_call(L, lua_gettop(L) - 1, LUA_MULTRET);
    return lua_gettop(L);
}

// match, gmatch and gsub: a pattern's set ("[abc]*") is gone through for each letter of the text, with
// no stop on the way either.
int l_pattern(lua_State* L) {
    size_t a = 0, b = 0;
    luaL_checklstring(L, 1, &a);
    luaL_checklstring(L, 2, &b);
    if ((double)a * (double)b > kMostSearch) luaL_error(L, "string.%s: the text and the pattern are too long for each other", lua_tostring(L, lua_upvalueindex(2)));
    lua_pushvalue(L, lua_upvalueindex(1));
    lua_insert(L, 1);
    lua_call(L, lua_gettop(L) - 1, LUA_MULTRET);
    return lua_gettop(L);
}

void guard(lua_State* L, const char* lib, const char* name, lua_CFunction fn) {
    lua_getglobal(L, lib);
    lua_getfield(L, -1, name);
    lua_pushstring(L, name);
    lua_pushcclosure(L, fn, name, 2);
    lua_setfield(L, -2, name);
    lua_pop(L, 1);
}

// Where its code is, as " at main.luau:12"; nothing where that is not known.
std::string where(lua_State* L) {
    lua_Debug ar;
    for (int i = 0; i < 4 && lua_getinfo(L, i, "sl", &ar); i++)
        if (ar.currentline > 0 && std::strstr(ar.short_src, ".luau")) return std::string(", at ") + ar.short_src + ":" + std::to_string(ar.currentline);
    return "";
}

}  // namespace

Vm* Vm::of(lua_State* L) { return (Vm*)lua_callbacks(L)->userdata; }

void* Vm::alloc(void* ud, void* ptr, size_t osize, size_t nsize) {
    Vm* vm = (Vm*)ud;
    if (nsize == 0) {
        std::free(ptr);
        vm->heap_ -= osize;
        return nullptr;
    }
    if (nsize > osize && vm->heap_ - osize + nsize > vm->lim_.heap) {
        vm->no_memory_ = true;
        return nullptr;
    }
    void* p = std::realloc(ptr, nsize);
    if (!p) return nullptr;
    vm->heap_ = vm->heap_ - osize + nsize;
    if (vm->heap_ > vm->peak_) vm->peak_ = vm->heap_;
    return p;
}

void Vm::interrupt(lua_State* L, int gc) {
    if (gc >= 0) return;   // (the collector's own)
    Vm* vm = of(L);
    // Stopped already, and still in its code (it caught the error): every stop from here on
    // throws again, so there is nothing it can go on doing.
    if (vm->why_ != kRunning) luaL_error(L, "stopped");
    // It was refused memory and went on (it caught the error): that is the end of it all the same.
    if (vm->no_memory_) {
        vm->stop(kMemory, "it used more memory than a mod may (" + std::to_string(vm->lim_.heap >> 10) + " KB)");
        luaL_error(L, "stopped: too much memory");
    }
    // (-2: from the stops fpvOS put into Luau where it had none, luaD_callint and luaV_lessthan. Not counted
    // as steps, so that a mod uses as many as it always did.)
    if (gc == -1 && --vm->left_ < 0) {
        vm->stop(kSteps, std::string("it did more ") + (vm->budget_ != vm->lim_.load_steps ? "in one picture" : "while it loaded") + " than a mod may (" + std::to_string(vm->budget_) + " steps)" + where(L));
        luaL_error(L, "stopped: too many steps");
    }
    // The clock: with every 64th step. And between them, as soon as half a millisecond has gone since the last
    // look, for one far over its time, as when it returns (Vm::call): one call of a library is one step, however
    // long it takes. (The thread's own time is a call into the kernel; the time of the day's is not, so that
    // one is asked first. Not for a game that came with the goggles, which is as it always was.)
    double most = vm->ms_;
    if (gc != -1 || (vm->left_ & 63) != 0) {
        if (!vm->lim_.time_at_return) return;
        const double now = wall_ms();
        if (now - vm->looked_ < 0.5) return;
        vm->looked_ = now;
        if (vm->ms_ == vm->lim_.frame_ms) most *= kFarOver;
    }
    if (cpu_ms() - vm->t0_ > most) {
        vm->stop(kTime, std::string("it took longer ") + (vm->ms_ == vm->lim_.frame_ms ? "in one picture" : "to load") + " than a mod may" + where(L));
        luaL_error(L, "stopped: too long");
    }
}

Vm::Vm(const VmLimits& lim) : lim_(lim) {
    L_ = lua_newstate(alloc, this);
    if (!L_) return;
    lua_callbacks(L_)->userdata = this;
    // The libraries with nothing in them that reaches out of the box. Not os (the time of day),
    // not debug, not coroutine (for now: one thing fewer to bound).
    static const luaL_Reg libs[] = {
        { "", luaopen_base }, { LUA_TABLIBNAME, luaopen_table }, { LUA_STRLIBNAME, luaopen_string }, { LUA_MATHLIBNAME, luaopen_math },
        { LUA_BITLIBNAME, luaopen_bit32 }, { LUA_BUFFERLIBNAME, luaopen_buffer }, { LUA_UTF8LIBNAME, luaopen_utf8 }, { LUA_VECLIBNAME, luaopen_vector },
    };
    for (const luaL_Reg& l : libs) {
        lua_pushcfunction(L_, l.func, nullptr);
        lua_pushstring(L_, l.name);
        lua_call(L_, 1, 0);
    }
    for (const char* gone : { "getfenv", "setfenv", "collectgarbage", "newproxy", "gcinfo" }) {
        lua_pushnil(L_);
        lua_setglobal(L_, gone);
    }
    lua_pushcfunction(L_, l_print, "print");
    lua_setglobal(L_, "print");
    guard(L_, "string", "find", l_find);
    guard(L_, "string", "split", l_split);
    for (const char* n : { "match", "gmatch", "gsub" }) guard(L_, "string", n, l_pattern);
    // (math.random is seeded by the host with the game's own seed: see ScriptGame; here it is taken
    // out, so that nothing in a mod differs from one run to the next)
    lua_getglobal(L_, "math");
    for (const char* gone : { "random", "randomseed" }) {
        lua_pushnil(L_);
        lua_setfield(L_, -2, gone);
    }
    lua_pop(L_, 1);
}

Vm::~Vm() {
    if (L_) lua_close(L_);
}

bool Vm::seal() {
    if (!L_) {
        stop(kMemory, "no memory for it");
        return false;
    }
    luaL_sandbox(L_);
    T_ = lua_newthread(L_);
    lua_ref(L_, -1);   // (kept for as long as the state)
    lua_pop(L_, 1);
    luaL_sandboxthread(T_);
    lua_callbacks(L_)->interrupt = interrupt;
    return true;
}

void Vm::budget(int steps, double ms) {
    budget_ = left_ = steps;
    ms_ = ms;
    t0_ = cpu_ms();
    looked_ = wall_ms();
}

void Vm::aside(bool on) {
    if (on == (aside_at_ >= 0)) return;
    const double now = cpu_ms();
    if (on) { aside_at_ = now; return; }
    const double took = now - aside_at_, out = std::min(took, making_left_ms_);
    aside_at_ = -1;
    t0_ += out;
    making_left_ms_ -= out;
    making_ms_ += took;
}

void Vm::note_frame() {
    making_most_ms_ = std::max(making_most_ms_, making_ms_);
    making_ms_ = 0;
    making_left_ms_ = std::min(kMakingMs, making_left_ms_ + kMakingBackMs);
    if (used() > worst_) worst_ = used();
    if (!late_ && lates_ > 0) lates_--;
    late_ = false;
}

void Vm::stop(Why why, const std::string& text) {
    if (why_ != kRunning) return;
    why_ = why;
    // (a mod's error is its own text: megabytes of it, or a terminal's control codes, go no further)
    text_ = text.substr(0, kMostText);
    if (text.size() > kMostText) {
        while (!text_.empty() && ((unsigned char)text[text_.size()] & 0xC0) == 0x80) text_.pop_back();
        text_ += "...";
    }
    for (char& c : text_)
        if ((unsigned char)c < 32 || c == 127) c = ' ';
}

void Vm::thrown() {
    if (stopped()) return;
    if (no_memory_) stop(kMemory, "it used more memory than a mod may (" + std::to_string(lim_.heap >> 10) + " KB)");
    else stop(kError, "an error outside of its functions");
}

const char* Vm::why_words() const {
    switch (why_) {
    case kError: return "IT HAS AN ERROR";
    case kSteps:
    case kTime: return "IT TOOK TOO LONG";
    case kMemory: return "IT USED TOO MUCH MEMORY";
    default: return "";
    }
}

bool Vm::load(const std::string& file, const std::string& source) {
    if (stopped() || !T_) return false;
    // What the host changes from one picture to the next: read each time, never taken as fixed.
    static const char* const kMutable[] = { "drone", "field", "time", "settings", "best", "course", "content", "button", "hud", "kestrel", nullptr };
    lua_CompileOptions opt = {};
    opt.optimizationLevel = 1;
    opt.debugLevel = 1;
    opt.mutableGlobals = kMutable;
    size_t n = 0;
    char* code = luau_compile(source.data(), source.size(), &opt, &n);
    if (!code) {
        stop(kMemory, "no memory to read " + file);
        return false;
    }
    const std::string chunk = "=" + file;
    const int bad = luau_load(T_, chunk.c_str(), code, n, 0);
    std::free(code);
    if (bad) {
        const char* s = lua_tostring(T_, -1);
        stop(no_memory_ ? kMemory : kError, s ? s : file + ": cannot be read");
        lua_pop(T_, 1);
        return false;
    }
    return true;
}

bool Vm::call(int nargs, int nresults) {
    if (!T_) return false;
    // (told in the middle of the making of a world: this much is the mod's own time)
    struct Own {
        Vm& vm;
        const bool was;
        explicit Own(Vm& v) : vm(v), was(v.aside_at_ >= 0) { if (was) vm.aside(false); }
        ~Own() { if (was) vm.aside(true); }
    } own(*this);
    if (stopped()) {
        lua_pop(T_, nargs + 1);
        return false;
    }
    no_memory_ = false;
    const int base = lua_gettop(T_) - nargs - 1;
    const int status = lua_pcall(T_, nargs, nresults, 0);
    // The clock, looked at here too. While it runs it is looked at with every 64th step (interrupt), and
    // one call of a library is one step however long it takes: a mod could sort a long list a few times
    // in every picture, hold the thread that draws for a quarter of a second each time, and go on for
    // ever. Not the first picture over the time is its last: a busy computer makes one of any mod's
    // late now and then. The sixth in a row is, or more than one in twenty for long; and one far over, at once.
    const double took = cpu_ms() - t0_;
    if (ms_ == lim_.frame_ms && took > slowest_ms_) slowest_ms_ = took;
    if (lim_.time_at_return && status == 0 && !stopped() && !no_memory_ && took > ms_) {
        if (!late_) { late_ = true; lates_ += kLate; }
        if (ms_ != lim_.frame_ms || took > ms_ * kFarOver || lates_ > kMostLate) stop(kTime, std::string("it took longer ") + (ms_ == lim_.frame_ms ? "in one picture" : "to load") + " than a mod may");
    }
    if (status == 0 && !stopped() && !no_memory_) return true;
    if (!stopped()) {
        // (an error that is a number is made text here, which takes memory: none left for it is no reason to end the goggles' program)
        const char* s = nullptr;
        if (status != LUA_ERRMEM) {
            try { s = lua_tostring(T_, -1); } catch (const std::exception&) {}
        }
        if (status == LUA_ERRMEM || no_memory_) stop(kMemory, "it used more memory than a mod may (" + std::to_string(lim_.heap >> 10) + " KB)");
        else stop(kError, s ? s : "an error that is not text");
    }
    lua_settop(T_, base);
    return false;
}

}  // namespace armod
