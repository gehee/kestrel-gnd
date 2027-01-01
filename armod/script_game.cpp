#include "armod/script_game.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <exception>
#include <map>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include "ar/course.hpp"
#include "ar/scene.hpp"
#include "armod/devices.hpp"
#include "armod/kinds.hpp"
#include "armod/recipe.hpp"
#include "armod/scene.hpp"
#include "lua.h"
#include "lualib.h"

namespace armod {

using ar::Field;
using ar::Hoop;
using ar::kDeg;
using ar::kPi;
using ar::Pen;
using ar::Rgb;
using ar::Room;
using ar::Vec3;

namespace {

constexpr int kThingTag = 1, kVoiceTag = 2;

// What a script holds of a sound it plays (sound.play): how it is to be heard, changed as it plays.
struct Voice { uint32_t id; float volume, pan, pitch; bool loop, stopped; };

// The script's axes: x east, y north, z up, from the take-off. Ours: north, east, down.
void push_place(lua_State* L, const Vec3& ned) { lua_pushvector(L, (float)ned.y, (float)ned.x, (float)-ned.z); }
void push_way(lua_State* L, const Vec3& ned) { push_place(L, ned); }
Vec3 to_ned(const float* v) { return { v[1], v[0], -(double)v[2] }; }

enum Role { kNext, kAfter, kQuiet, kText, kWarn, kRoles };
const char* const kRoleNames[] = { "next", "after", "quiet", "text", "warn" };
Rgb colour(int role, const ar::SceneState& st) {
    switch (role) {
    case kAfter: return st.pal.after;
    case kQuiet: return st.pal.other;
    case kText: return st.pal.text;
    case kWarn: return ar::kWarn;
    default: return st.pal.next;
    }
}

struct Place {
    enum Kind { kNone, kAhead, kAt } kind = kNone;
    double near_m = 40, far_m = 80;     // from the quad
    double spread = 70 * kDeg;          // to each side of where it is going
    double home_m = 15;                 // from the take-off
    double least_m = 15;                // in a play area, from the quad
    double turn = 25 * kDeg;            // how far it may face away from the way to it
    double up_m = 6;                    // higher or lower than the quad, where it has not been flown
    Vec3 at;                            // kAt
    double facing = 0;
    bool faced = false;                 // kAt: facing given (else towards the quad)
};

struct Thing {
    bool used = false, up = false;
    uint32_t gen = 0;
    Place place;
    double asked = 0, try_at = 0;
    Hoop hoop;
    double radius = 3;
    double since = 0, until = 1e18, dist = 0;
    bool target = true, sense = true, one_way = false, pop = true, rim = true;
    int role = kNext;
    float pane = 0.55f, light = 1;
    double warn_s = 3;                  // this long before it runs out, in amber
    std::shared_ptr<Kind> more;         // not a ring: a kind that places, watches and draws itself (armod/kinds.hpp)
};

struct Burst {
    Hoop h;
    double t;
    int role;
    float pane;
};

struct Ref {
    int slot;
    uint32_t gen;
};

std::string fmt(const char* f, ...) {
    char b[256];
    va_list a;
    va_start(a, f);
    std::vsnprintf(b, sizeof(b), f, a);
    va_end(a);
    return b;
}

}  // namespace

static thread_local Waits g_waits;

struct ScriptGame::Impl : KindHost {
    enum Handler { kStart, kUpdate, kPlaced, kPass, kMiss, kExpire, kShow, kLand, kRestart, kAgain, kTrick, kFieldChanged, kSettingsChanged, kGate, kLap, kLapStart, kContentChanged, kGround, kHandlers };
    static constexpr const char* kHandlerNames[kHandlers] = { "start", "update", "placed", "pass", "miss", "expire", "show", "land", "restart", "again", "trick", "field_changed",
                                                              "settings_changed", "gate", "lap", "lap_start", "content_changed", "ground" };
    // For a name that is no event: the one it is most like, if any is, or else all of them.
    // What a script with a process of its own is told of.
    static const std::vector<std::string>& own_events() {
        static const std::vector<std::string> all = [] {
            std::vector<std::string> v;
            for (const char* h : kHandlerNames) if (std::strcmp(h, "miss") && std::strcmp(h, "expire")) v.push_back(h);
            v.push_back("hit");
            return v;
        }();
        return all;
    }
    static std::string events_like(const std::string& name, const char* more = nullptr, bool own = false) {
        std::vector<std::string> all;
        if (more) all.push_back(more);
        if (own) all = own_events();
        else {
            for (const char* h : kHandlerNames) all.push_back(h);
            for (const std::string& h : kind_events()) if (std::find(all.begin(), all.end(), h) == all.end()) all.push_back(h);
        }
        size_t least = 3;                 // (letters to change, add or take away: more is another word)
        std::string like, list;
        for (const std::string& h : all) {
            list += (list.empty() ? "" : ", ") + h;
            std::vector<size_t> row(h.size() + 1);
            for (size_t i = 0; i <= h.size(); i++) row[i] = i;
            for (size_t k = 1; k <= name.size() && k < 40; k++) {
                size_t was = row[0]++;
                for (size_t i = 1; i <= h.size(); i++) {
                    const size_t next = std::min({ row[i] + 1, row[i - 1] + 1, was + (std::tolower((unsigned char)name[k - 1]) != h[i - 1]) });
                    was = row[i];
                    row[i] = next;
                }
            }
            if (row[h.size()] < least && 2 * row[h.size()] <= std::min(h.size(), name.size()) && name.size() < 40) least = row[h.size()], like = h;
        }
        return like.empty() ? "They call: " + list : "Did you mean \"" + like + "\"?";
    }

    ScriptGame& g;
    lua_State* L = nullptr;
    int handler[kHandlers] = {};
    std::map<std::string, int> more_handler;   // the kinds' own events ("hit", "take"): the mod's function for each, 0: it has none
    int things_ref = 0, drone_ref = 0, button_ref = 0, field_ref = 0, time_ref = 0, settings_ref = 0, best_ref = 0, course_ref = 0, content_ref = 0;
    ar::CourseMates mates;              // course.ghost, course.rabbit, course.lines
    bool own_course = false;            // course.own
    double course_t = -1e9;             // the picture its course was told for: the picture's limits are counted from there
    bool loaded = false;

    Thing things[kMostThings];
    std::vector<int> order;             // the slots in use, oldest first
    std::vector<Burst> bursts;
    mutable bool too_much = false;      // over kMostDrawn: what was put up last is not drawn (draw)
    bool told_too_much = false;
    Vec3 last_at;                       // where the last thing placed was

    const Step* step_ = nullptr;         // while a picture's rules run
    const Field* field_ = nullptr;
    double now_ = 0, run_t0 = 0;
    bool far = false;

    std::string title, sub, hint;
    bool sub_important = false;         // the script's line stays, over a warning of the engine's own
    bool sub_warn = false;              // and is in amber
    bool sub_warn_down = false;         // it was said on the ground, in amber: it is amber there too
    bool ready_warn = false;            // hud.ready's line is in amber
    std::string ready_title, ready_sub; // before the flight, if the script says other than the manifest
    bool has_ready = false;
    bool claimed = false;               // the pilot's button is the mod's (button.claim)
    bool held = false;                  // as the script was told last
    double streaks = 1;                 // the streaks after a pass: how fast (0: none)
    // Kept from one flight to the next, as the built-in games keep them.
    double pace_ = 8;                   // the ground speed, eased over 3 s
    Vec3 kept_[kKept];
    std::map<std::string, std::shared_ptr<void>> keeps_;
    bool down = false;                  // begin() runs because of Down,
    ar::Wave wave_was;                  // and how the world was coming up until then
    uint32_t moves_ = 0;                // the field was another so often
    std::string best_words;             // best.words: in place of the figure
    std::map<std::string, int> offers_; // hud.offer: an option, and the value its line on the page offers
    int bar_slot = -1;                  // the thing whose time the bar shows,
    uint32_t bar_gen = 0;
    float bar = -1;                     // or a figure
    bool have_best = false;             // of the best that is shown (best_key),
    double best = 0;
    std::map<std::string, double> bests;   // and all of them, by name ("": the one there is without a name)
    std::string best_key;
    std::vector<int> setting_now;       // the mod's settings as they are, in the manifest's order

    explicit Impl(ScriptGame& game) : g(game) {}

    // Where a best of that name is kept: one for each value of the settings that make the game harder or easier.
    std::string slot(const std::string& name) const {
        std::string k = name;
        const auto& all = g.pkg_->m.settings;
        for (size_t i = 0; i < all.size() && i < setting_now.size(); i++)
            if (all[i].difficulty) k += '\x1f' + all[i].id + '=' + std::to_string(setting_now[i]);
        return k;
    }
    // A setting as the script reads it: a switch true or false, the others a number.
    void push_setting(const Manifest::Setting& st, int v) {
        if (st.kind == Manifest::Setting::kSwitch) lua_pushboolean(L, v != 0);
        else lua_pushinteger(L, v);
    }

    static Impl* of(lua_State* L) { return (Impl*)Vm::of(L)->user; }

    std::vector<std::string> early;     // printed while it loaded
    void log(const std::string& s) {
        if (!g.logging_ || g.log_.size() >= (size_t)g.most_log_) return;
        g.log_.push_back(fmt("%8.2f  ", now_) + s);
    }
    // Words on the HUD: a line when they change; when only their numbers do (a clock, a distance), one a second.
    double words_t[2] = { -1e9, -1e9 };
    void log_words(int which, const char* name, const std::string& was, const char* is) {
        if (!g.logging_ || was == is) return;
        const size_t n = std::strlen(is);
        bool shape = was.size() != n;
        for (size_t i = 0; i < n && !shape; i++) shape = !(std::isdigit((unsigned char)was[i]) && std::isdigit((unsigned char)is[i])) && was[i] != is[i];
        if (!shape && now_ - words_t[which] < 1) return;
        words_t[which] = now_;
        log(std::string(name) + is);
    }

    // ---- for the kinds of thing (KindHost)

    ar::Rng& rng() override { return g.rng_; }
    bool indoor() const override { return g.indoor_; }
    void no_room(bool none) override { g.no_room_ = none; }
    void aside(bool on) override { g.vm_.aside(on); }
    bool none() const override { return g.no_room_; }
    double& look_t() override { return g.look_t_; }
    bool spot(const Field& f, const Vec3& from, double ahead, double near_m, double far_m, double spread, Vec3* at, double* facing) override {
        return g.spot(f, from, ahead, near_m, far_m, spread, at, facing);
    }
    double worth(const Step& s, const Field& f, const Vec3& c, double near_m, double far_m, const Vec3& last) override { return g.worth(s, f, c, near_m, far_m, last); }
    double margin() const override { return g.margin(); }
    double thin() const override { return g.thin(); }
    double heading_of(const Step& s) const override { return way_of(s); }
    void passed(double t) override { g.pass_t_ = t; }
    double pace() const override { return pace_; }
    Vec3& kept(int what) override { return kept_[what]; }
    std::shared_ptr<void>& keep(const std::string& key) override { return keeps_[key]; }
    bool flying() const override { return g.flying_; }
    bool firing() const override { return g.firing(); }
    std::shared_ptr<Kind> other(int slot) const override { return slot >= 0 && slot < kMostThings && things[slot].used ? things[slot].more : nullptr; }
    void raise(const char* name, int slot, int more) override {
        int h = -1, ref = 0;
        for (int i = 0; i < kHandlers; i++)
            if (!std::strcmp(kHandlerNames[i], name)) h = i;
        if (h < 0) {
            const auto it = more_handler.find(name);
            if (it != more_handler.end()) ref = it->second;
        }
        if ((h < 0 && !ref) || g.vm_.stopped() || !things[slot].used) { lua_pop(L, more); return; }
        if (g.logging_) g.counts_[name]++;
        push_thing(slot);
        lua_insert(L, -more - 1);
        if (h >= 0) event((Handler)h, more + 1);
        else call(ref, more + 1);
    }
    void note(const std::string& line) override { log(line); }
    void charge(int steps) override { g.vm_.charge(steps); }
    double now() const override { return now_; }
    const Step* step() const override { return step_; }
    const Field* field() const override { return field_; }
    ar::Wave& wave() override { return g.wave_; }
    const ar::Wave* stood() const override { return down ? &wave_was : nullptr; }
    uint32_t moves() const override { return moves_; }
    const Kind* world_there() const override {
        for (int o : order) if (things[o].more && things[o].more->world()) return things[o].more.get();
        return nullptr;
    }
    lua_State* stack() const override { return L; }

    // ---- the script's side

    [[noreturn]] static void bad(lua_State* L, const std::string& s) { luaL_error(L, "%s", s.c_str()); }

    // A table of options: every key in it must be one of `known` (a typing mistake is said, not ignored).
    static void check_keys(lua_State* L, int idx, const char* what, std::initializer_list<const char*> known) {
        lua_pushnil(L);
        while (lua_next(L, idx)) {
            lua_pop(L, 1);
            if (lua_type(L, -1) != LUA_TSTRING) bad(L, std::string(what) + ": its options are named, like { radius = 3 }");
            const char* k = lua_tostring(L, -1);
            bool ok = false;
            for (const char* n : known) ok = ok || !std::strcmp(n, k);
            if (ok) continue;
            std::string all;
            for (const char* n : known) all += std::string(all.empty() ? "" : ", ") + n;
            bad(L, std::string(what) + ": there is no option \"" + k + "\". The options: " + all);
        }
    }
    static double opt_num(lua_State* L, int idx, const char* key, double def, double lo, double hi, const char* what) {
        lua_getfield(L, idx, key);
        if (lua_isnil(L, -1)) { lua_pop(L, 1); return def; }
        if (lua_type(L, -1) != LUA_TNUMBER) bad(L, std::string(what) + ": \"" + key + "\" must be a number");
        const double v = lua_tonumber(L, -1);
        lua_pop(L, 1);
        if (!(v >= lo && v <= hi)) bad(L, fmt("%s: \"%s\" must be from %g to %g", what, key, lo, hi));
        return v;
    }
    static bool opt_bool(lua_State* L, int idx, const char* key, bool def, const char* what) {
        lua_getfield(L, idx, key);
        if (lua_isnil(L, -1)) { lua_pop(L, 1); return def; }
        if (!lua_isboolean(L, -1)) bad(L, std::string(what) + ": \"" + key + "\" must be true or false");
        const bool v = lua_toboolean(L, -1);
        lua_pop(L, 1);
        return v;
    }
    static int opt_role(lua_State* L, int idx, const char* key, int def, const char* what) {
        lua_getfield(L, idx, key);
        if (lua_isnil(L, -1)) { lua_pop(L, 1); return def; }
        const char* s = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
        int r = -1;
        for (int i = 0; i < kRoles; i++)
            if (!std::strcmp(s, kRoleNames[i])) r = i;
        lua_pop(L, 1);
        if (r < 0) bad(L, std::string(what) + ": \"" + key + "\" must be one of \"next\", \"after\", \"quiet\", \"text\", \"warn\"");
        return r;
    }

    Thing* thing_of(lua_State* L, int idx, int* slot = nullptr) {
        Ref* r = (Ref*)lua_touserdatatagged(L, idx, kThingTag);
        if (!r) bad(L, "a thing was expected here (what world.add gave)");
        if (slot) *slot = r->slot;
        Thing& t = things[r->slot];
        return t.used && t.gen == r->gen ? &t : nullptr;   // null: it is gone
    }
    void push_thing(int slot) {
        lua_getref(L, things_ref);
        lua_rawgeti(L, -1, slot + 1);
        lua_remove(L, -2);
    }
    void release(int slot) {
        Thing& t = things[slot];
        if (!t.used) return;
        t.used = t.up = false;
        if (t.more && t.more->world()) g.wave_.none();
        t.more.reset();
        t.gen++;
        for (size_t i = 0; i < order.size(); i++)
            if (order[i] == slot) { order.erase(order.begin() + (long)i); break; }
        if (L && !g.vm_.stopped()) {   // (stopped: its state is not worked on again - see fell())
            lua_getref(L, things_ref);
            lua_pushnil(L);
            lua_rawseti(L, -2, slot + 1);
            lua_pop(L, 1);
        }
    }
    void clear() {
        // (each is taken off the list here, whatever release() finds: a slot it has freed already stays on
        // the list as far as it goes, and this would never end)
        while (!order.empty()) {
            const int slot = order.back();
            order.pop_back();
            release(slot);
        }
        bar_slot = -1;
    }

    // "place" among the options at idx, for what ("world.add").
    static void read_place(lua_State* L, int idx, const char* what, Place* to) {
        const std::string w = what;
        lua_getfield(L, idx, "place");
        if (!lua_istable(L, -1)) bad(L, w + ": \"place\" is missing. Write place = { ahead = { 40, 80 } } or place = { at = vector.create(x, y, z) }");
        const int p = lua_gettop(L);
        check_keys(L, p, (w + ": place").c_str(), { "ahead", "spread", "clear_of_home", "clear_of_me", "turn", "up", "at", "facing" });
        lua_getfield(L, p, "ahead");
        lua_getfield(L, p, "at");
        if (lua_istable(L, -2)) {
            to->kind = Place::kAhead;
            lua_rawgeti(L, -2, 1);
            lua_rawgeti(L, -3, 2);
            if (!lua_isnumber(L, -2) || !lua_isnumber(L, -1)) bad(L, w + ": place.ahead is two distances in metres, like { 40, 80 }");
            to->near_m = lua_tonumber(L, -2);
            to->far_m = lua_tonumber(L, -1);
            lua_pop(L, 2);
            if (!(to->near_m >= 1 && to->far_m >= to->near_m && to->far_m <= 400)) bad(L, w + ": place.ahead must be from 1 to 400 m, the nearer first");
            to->spread = opt_num(L, p, "spread", 70, 0, 180, (w + ": place").c_str()) * kDeg;
            to->home_m = opt_num(L, p, "clear_of_home", 15, 5, 200, (w + ": place").c_str());
            to->least_m = opt_num(L, p, "clear_of_me", 15, 0, 200, (w + ": place").c_str());
            to->turn = opt_num(L, p, "turn", 25, 0, 180, (w + ": place").c_str()) * kDeg;
            to->up_m = opt_num(L, p, "up", 6, 0, 30, (w + ": place").c_str());
        } else if (lua_isvector(L, -1)) {
            to->kind = Place::kAt;
            to->at = to_ned(lua_tovector(L, -1));
            if (!std::isfinite(to->at.x) || !std::isfinite(to->at.y) || !std::isfinite(to->at.z)) bad(L, w + ": place: \"at\" must be a place: a part of it is not a number");
            lua_getfield(L, p, "facing");
            to->faced = lua_isnumber(L, -1);
            to->facing = to->faced ? lua_tonumber(L, -1) * kDeg : 0;
            lua_pop(L, 1);
            // (0/0 or 1/0 for a heading is no heading: it would go to the drawing as it is)
            if (!std::isfinite(to->facing)) bad(L, w + ": place: \"facing\" must be a number of degrees");
        } else bad(L, w + ": place needs \"ahead\" (two distances) or \"at\" (a vector)");
    }

    static int l_add(lua_State* L) {
        Impl* d = of(L);
        Vm::of(L)->charge(20);
        const char* kind = luaL_checkstring(L, 1);
        const bool ring = !std::strcmp(kind, "ring");
        const KindEntry* made = nullptr;
        for (const KindEntry& e : kinds())
            if (!std::strcmp(kind, e.name)) made = &e;
        if (!ring && !made) {
            std::string all = "ring";
            for (const KindEntry& e : kinds()) all += std::string(", ") + e.name;
            bad(L, std::string("world.add: there is no kind of thing \"") + kind + "\". The kinds: " + all);
        }
        if (lua_isnoneornil(L, 2) && made) { lua_settop(L, 1); lua_newtable(L); }
        luaL_checktype(L, 2, LUA_TTABLE);
        if (ring) check_keys(L, 2, "world.add", { "place", "radius", "color", "life", "after", "target", "sense", "one_way", "pop", "pane", "light", "warn" });
        // Its place among the things: looked for again once its options are read. Reading them can run the
        // script's own code (a table of options that answers with a function), and that can add a thing too:
        // the two would have had one place, and that place twice on the list.
        const auto free_slot = [&] {
            int slot = -1;
            for (int i = 0; i < kMostThings && slot < 0; i++)
                if (!d->things[i].used) slot = i;
            if (slot < 0) bad(L, fmt("world.add: there are %d things already, and that is the most there can be", kMostThings));
            return slot;
        };
        free_slot();
        Thing t;
        t.used = true;
        if (!ring) {   // a kind that looks after itself: nothing here places it
            t.more = made->make(*d, L, 2);
            const int slot = free_slot();
            t.gen = d->things[slot].gen;
            t.up = true;
            t.sense = t.target = false;
            d->things[slot] = t;
            d->order.push_back(slot);
            d->hand(L, slot, t.gen);
            d->log(fmt("world.add %s #%d", kind, slot + 1));
            return 1;
        }
        t.radius = opt_num(L, 2, "radius", 3, 0.3, 12, "world.add");
        t.role = opt_role(L, 2, "color", kNext, "world.add");
        t.target = opt_bool(L, 2, "target", true, "world.add");
        t.sense = opt_bool(L, 2, "sense", true, "world.add");
        t.one_way = opt_bool(L, 2, "one_way", false, "world.add");
        t.pop = opt_bool(L, 2, "pop", true, "world.add");
        t.pane = (float)opt_num(L, 2, "pane", 0.55, 0, 1, "world.add");
        t.light = (float)opt_num(L, 2, "light", 1, 0.1, 1, "world.add");
        t.warn_s = opt_num(L, 2, "warn", 3, 0, 60, "world.add");
        const double life = opt_num(L, 2, "life", 0, 0, 3600, "world.add");
        t.until = life > 0 ? -life : 1e18;   // (under 0: so long from when it is placed)
        t.asked = t.try_at = d->now_ + opt_num(L, 2, "after", 0, 0, 600, "world.add");
        read_place(L, 2, "world.add", &t.place);
        lua_settop(L, 2);
        const int slot = free_slot();
        t.gen = d->things[slot].gen;
        d->things[slot] = t;
        d->order.push_back(slot);
        d->hand(L, slot, t.gen);
        d->log(fmt("world.add ring #%d", slot + 1));
        return 1;
    }
    // What the script holds of a thing: left on the stack.
    void hand(lua_State* L, int slot, uint32_t gen) {
        Ref* r = (Ref*)lua_newuserdatatagged(L, sizeof(Ref), kThingTag);
        r->slot = slot;
        r->gen = gen;
        luaL_getmetatable(L, "armod.thing");
        lua_setmetatable(L, -2);
        lua_getref(L, things_ref);
        lua_pushvalue(L, -2);
        lua_rawseti(L, -2, slot + 1);
        lua_pop(L, 1);
    }

    static int l_remove(lua_State* L) {
        Impl* d = of(L);
        int slot = 0;
        if (d->thing_of(L, 1, &slot)) d->release(slot);
        return 0;
    }
    static int l_burst(lua_State* L) {
        Impl* d = of(L);
        if (Thing* t = d->thing_of(L, 1))
            if (t->up) d->burst(*t, d->now_);
        return 0;
    }
    static int l_clear(lua_State* L) {
        of(L)->clear();
        return 0;
    }
    static int l_count(lua_State* L) {
        int n = 0;
        for (int s : of(L)->order) n += of(L)->things[s].up;
        lua_pushinteger(L, n);
        return 1;
    }

    static int l_thing_index(lua_State* L) {
        Impl* d = of(L);
        const Thing* t = d->thing_of(L, 1);
        const char* k = luaL_checkstring(L, 2);
        if (!std::strcmp(k, "remove")) { lua_pushcfunction(L, l_remove, "remove"); return 1; }
        if (!std::strcmp(k, "burst")) { lua_pushcfunction(L, l_burst, "burst"); return 1; }
        if (!std::strcmp(k, "up")) { lua_pushboolean(L, t && t->up); return 1; }
        if (!std::strcmp(k, "gone")) { lua_pushboolean(L, !t); return 1; }
        if (!t) { lua_pushnil(L); return 1; }
        if (t->more) {
            const std::shared_ptr<Kind> more = t->more;
            if (!std::strcmp(k, "kind")) lua_pushstring(L, more->name());
            else if (!more->get(*d, L, k)) bad(L, std::string("a ") + more->name() + " has no \"" + k + "\". It has: " + more->keys());
            return 1;
        }
        if (!std::strcmp(k, "dist")) lua_pushnumber(L, t->up ? t->dist : 0);
        else if (!std::strcmp(k, "pos")) { if (t->up) push_place(L, t->hoop.c); else lua_pushnil(L); }
        else if (!std::strcmp(k, "left")) lua_pushnumber(L, t->up && t->until < 1e17 ? t->until - d->now_ : 0);
        else if (!std::strcmp(k, "life")) lua_pushnumber(L, t->up && t->until < 1e17 ? t->until - t->since : 0);
        else if (!std::strcmp(k, "age")) lua_pushnumber(L, t->up ? d->now_ - t->since : 0);
        else if (!std::strcmp(k, "radius")) lua_pushnumber(L, t->up ? t->hoop.r : t->radius);
        else if (!std::strcmp(k, "kind")) lua_pushstring(L, "ring");
        else bad(L, std::string("a thing has no \"") + k + "\". It has: up, gone, pos, dist, left, life, age, radius, kind, remove(), burst()");
        return 1;
    }
    static int l_thing_newindex(lua_State* L) {
        Impl* d = of(L);
        Thing* t = d->thing_of(L, 1);
        const char* k = luaL_checkstring(L, 2);
        if (t && t->more) {
            const std::shared_ptr<Kind> more = t->more;
            if (!more->set(*d, L, k, 3)) bad(L, std::string("a ") + more->name() + "'s \"" + k + "\" cannot be set");
            return 0;
        }
        if (!std::strcmp(k, "life")) {
            const double v = luaL_checknumber(L, 3);
            if (!(v >= 0 && v <= 3600)) bad(L, "thing.life must be from 0 to 3600 seconds");
            if (t) t->until = v > 0 ? (t->up ? t->since + v : -v) : 1e18;
        } else if (!std::strcmp(k, "color")) {
            lua_settop(L, 3);
            lua_newtable(L);
            lua_pushvalue(L, 3);
            lua_setfield(L, -2, "color");
            const int r = opt_role(L, lua_gettop(L), "color", kNext, "thing.color");
            if (t) t->role = r;
        } else bad(L, std::string("a thing's \"") + k + "\" cannot be set. What can: life, color");
        return 0;
    }

    static int l_title(lua_State* L) {
        Impl* d = of(L);
        size_t n = 0;
        const char* s = luaL_checklstring(L, 1, &n);
        d->log_words(0, "hud.title ", d->title, s);
        d->title.assign(s, std::min(n, sizeof(ar::GameText::title) - 1));
        return 0;
    }
    static int l_sub(lua_State* L) {
        Impl* d = of(L);
        size_t n = 0;
        const char* s = luaL_checklstring(L, 1, &n);
        const char* how = luaL_optstring(L, 2, "");
        if (*how && std::strcmp(how, "important") != 0 && std::strcmp(how, "warn") != 0) bad(L, "hud.sub: the second, if there is one, is \"important\" or \"warn\"");
        d->log_words(1, "hud.sub ", d->sub, s);
        d->sub.assign(s, std::min(n, sizeof(ar::GameText::sub) - 1));
        d->sub_important = *how != 0;
        d->sub_warn = *how == 'w';
        d->sub_warn_down = d->sub_warn && !d->g.flying_;
        return 0;
    }
    // hud.ready(title, sub): what is said before the flight, where the manifest's name and "ready" are not it.
    static int l_ready(lua_State* L) {
        Impl* d = of(L);
        size_t n = 0, m = 0;
        const char* s = luaL_checklstring(L, 1, &n);
        const char* u = luaL_optlstring(L, 2, "", &m);
        d->ready_title.assign(s, std::min(n, sizeof(ar::GameText::title) - 1));
        d->ready_sub.assign(u, std::min(m, sizeof(ar::GameText::sub) - 1));
        d->has_ready = true;
        const char* how = luaL_optstring(L, 3, "");   // hud.ready(title, sub, "warn"): that line in amber
        if (*how && std::strcmp(how, "warn") != 0) bad(L, "hud.ready: the third, if there is one, is \"warn\"");
        d->ready_warn = *how != 0;
        return 0;
    }
    // world.streaks(k): the streaks of light after a pass, k times as fast; 0: none.
    static int l_streaks(lua_State* L) {
        const double k = luaL_checknumber(L, 1);
        if (!(k >= 0 && k <= 4)) bad(L, "world.streaks: from 0 (none) to 4");
        of(L)->streaks = k;
        return 0;
    }
    static int l_bar(lua_State* L) {
        Impl* d = of(L);
        d->bar_slot = -1;
        d->bar = -1;
        if (lua_isnoneornil(L, 1)) return 0;
        if (lua_isnumber(L, 1)) {
            d->bar = (float)std::min(1.0, std::max(0.0, lua_tonumber(L, 1)));
            return 0;
        }
        int slot = 0;
        if (Thing* t = d->thing_of(L, 1, &slot)) {
            d->bar_slot = slot;
            d->bar_gen = t->gen;
        }
        return 0;
    }
    static int l_flash(lua_State* L) {
        Impl* d = of(L);
        const char* s = luaL_checkstring(L, 1);
        const char* how = luaL_optstring(L, 2, "good");
        if (std::strcmp(how, "good") != 0 && std::strcmp(how, "bad") != 0) bad(L, "hud.flash: the second is \"good\" or \"bad\"");
        const double secs = luaL_optnumber(L, 3, kFlashS);
        if (!(secs >= 0.5 && secs <= 5)) bad(L, "hud.flash: the third is how long, 0.5 to 5 seconds");
        d->g.flash(d->now_, how[0] == 'g', "%s", s);
        d->g.flash_for(secs);
        d->log(std::string("hud.flash ") + s);
        return 0;
    }
    // ---- sounds

    // Every name there is, for a mistyped one.
    std::string all_sounds() const {
        std::string all;
        const auto add = [&](const std::string& n) { if (all.size() < 400) all += (all.empty() ? "" : ", ") + n; };
        if (g.sounds_) for (const auto& s : g.sounds_->sounds) add(s.first);
        for (const char* n : ar::kCueNames) if (!g.sounds_ || !g.sounds_->sounds.count(n)) add(n);
        return all;
    }
    static float opt_level(lua_State* L, int idx, const char* key, double def, double lo, double hi) { return (float)opt_num(L, idx, key, def, lo, hi, "sound.play"); }
    // sound.play("pass"), sound.play("engine", { loop = true, volume = 0.5, pan = -1, pitch = 3 }): one of the mod's
    // sounds, or of the goggles' own (ar/cue), by its name. Gives what it can be changed and stopped by.
    static int l_play(lua_State* L) {
        Impl* d = of(L);
        const char* name = luaL_checkstring(L, 1);
        const int c = ar::cue_named(name);
        const auto& set = d->g.sounds_;
        const auto own = set ? set->sounds.find(name) : decltype(set->sounds.end())();
        const bool have = set && own != set->sounds.end();
        if (!have && c < 0 && !d->g.pkg_->silent.count(name)) bad(L, std::string("sound.play: there is no sound \"") + name + "\". The sounds: " + d->all_sounds());
        Voice v{ 0, 1, 0, 0, have && own->second.loop, false };
        if (!lua_isnoneornil(L, 2)) {
            luaL_checktype(L, 2, LUA_TTABLE);
            check_keys(L, 2, "sound.play", { "volume", "pan", "pitch", "loop" });
            v.volume = opt_level(L, 2, "volume", 1, 0, 1);
            v.pan = opt_level(L, 2, "pan", 0, -1, 1);
            v.pitch = opt_level(L, 2, "pitch", 0, -24, 24);
            v.loop = opt_bool(L, 2, "loop", v.loop, "sound.play");
        }
        Vm::of(L)->charge(4);
        if (!d->loaded || d->loading) { lua_pushnil(L); return 1; }   // (nothing has happened yet)
        v.id = d->voices_++;
        if (!d->voices_) d->voices_ = 1;
        if (c >= 0) d->g.cues_ |= ar::cue_bit((ar::Cue)c);
        base::SoundCmd k;
        k.call(name);
        k.id = v.id;
        k.loop = v.loop;
        k.volume = v.volume;
        k.pan = v.pan;
        k.pitch = v.pitch;
        d->g.sounds().add(k);
        d->log(std::string("sound.play ") + name);
        if (d->g.logging_) d->g.counts_[std::string("sound.") + name]++;
        *(Voice*)lua_newuserdatatagged(L, sizeof(Voice), kVoiceTag) = v;
        luaL_getmetatable(L, "armod.voice");
        lua_setmetatable(L, -2);
        return 1;
    }
    static Voice* voice_of(lua_State* L) {
        Voice* v = (Voice*)lua_touserdatatagged(L, 1, kVoiceTag);
        if (!v) bad(L, "a sound was expected here (what sound.play gave)");
        return v;
    }
    static int l_voice_index(lua_State* L) {
        const Voice* v = voice_of(L);
        const char* k = luaL_checkstring(L, 2);
        if (!std::strcmp(k, "stop")) lua_pushcfunction(L, l_voice_stop, "stop");
        else if (!std::strcmp(k, "volume")) lua_pushnumber(L, v->volume);
        else if (!std::strcmp(k, "pan")) lua_pushnumber(L, v->pan);
        else if (!std::strcmp(k, "pitch")) lua_pushnumber(L, v->pitch);
        else bad(L, std::string("a sound has no \"") + k + "\". It has: volume, pan, pitch, stop()");
        return 1;
    }
    static int l_voice_newindex(lua_State* L) {
        Impl* d = of(L);
        Voice* v = voice_of(L);
        const char* k = luaL_checkstring(L, 2);
        const double x = luaL_checknumber(L, 3);
        const auto within = [&](double lo, double hi) { return (float)(std::isfinite(x) ? std::min(hi, std::max(lo, x)) : lo > 0 ? lo : 0); };
        float* to = nullptr;
        float is = 0;
        if (!std::strcmp(k, "volume")) { to = &v->volume; is = within(0, 1); }
        else if (!std::strcmp(k, "pan")) { to = &v->pan; is = within(-1, 1); }
        else if (!std::strcmp(k, "pitch")) { to = &v->pitch; is = within(-24, 24); }
        else bad(L, std::string("a sound's \"") + k + "\" cannot be set. These can: volume, pan, pitch");
        if (v->stopped || *to == is) return 0;
        *to = is;
        Vm::of(L)->charge(2);
        base::SoundCmd c;
        c.op = base::SoundCmd::kSet;
        c.id = v->id;
        c.volume = v->volume;
        c.pan = v->pan;
        c.pitch = v->pitch;
        d->g.sounds().add(c);
        return 0;
    }
    static int l_voice_stop(lua_State* L) {
        Impl* d = of(L);
        Voice* v = voice_of(L);
        const double s = luaL_optnumber(L, 2, 0.05);
        if (!(s >= 0 && s <= 10)) bad(L, "sound:stop(seconds): from 0 to 10");
        if (v->stopped) return 0;
        v->stopped = true;
        d->quiet(v->id, (float)s);
        return 0;
    }
    // One sound ends, or (0) all that go round.
    void quiet(uint32_t id, float seconds) {
        base::SoundCmd c;
        c.op = base::SoundCmd::kStop;
        c.id = id;
        c.seconds = seconds;
        g.sounds().add(c);
    }

    // A Luau table as JSON, for the one reader of recipes there is. Of a size no recipe comes near.
    static nlohmann::json to_json(lua_State* L, int idx, int depth, int* left) {
        if (--*left < 0 || depth > 6) bad(L, "sound.make: that is too much for one sound");
        switch (lua_type(L, idx)) {
        case LUA_TNUMBER: return lua_tonumber(L, idx);
        case LUA_TBOOLEAN: return (bool)lua_toboolean(L, idx);
        case LUA_TSTRING: return std::string(lua_tostring(L, idx));
        case LUA_TTABLE: break;
        default: bad(L, "sound.make: a recipe is made of numbers, words, true and false, and tables of them");
        }
        if (idx < 0) idx = lua_gettop(L) + idx + 1;
        luaL_checkstack(L, 4, "sound.make");
        nlohmann::json o = nlohmann::json::object(), a = nlohmann::json::array();
        const int n = lua_objlen(L, idx);
        for (int i = 1; i <= n; i++) {
            lua_rawgeti(L, idx, i);
            a.push_back(to_json(L, lua_gettop(L), depth + 1, left));
            lua_pop(L, 1);
        }
        lua_pushnil(L);
        while (lua_next(L, idx)) {
            if (lua_type(L, -2) == LUA_TSTRING) o[lua_tostring(L, -2)] = to_json(L, lua_gettop(L), depth + 1, left);
            lua_pop(L, 1);
        }
        if (n && !o.empty()) bad(L, "sound.make: a table is a list or has names in it, not both");
        return n ? a : o;
    }
    // sound.make("laser", { ... }): a recipe as sounds.json has them, from the script. Only as it is read: the
    // goggles make the sounds before the flight.
    static int l_make(lua_State* L) {
        Impl* d = of(L);
        const std::string name = luaL_checkstring(L, 1);
        luaL_checktype(L, 2, LUA_TTABLE);
        if (d->host ? !d->loading : d->loaded) bad(L, "sound.make: sounds are made as the script is read, outside of its functions");
        if (!sound_name_ok(name)) bad(L, "sound.make: a name is 1 to 24 of a-z 0-9 _ -");
        int left = 2000;
        nlohmann::json j = to_json(L, 2, 0, &left);
        Vm::of(L)->charge(2000 - left);
        const PackageLimits lim;
        std::string why;
        auto all = std::make_shared<sound::SoundSet>();
        if (d->g.sounds_) *all = *d->g.sounds_; else all->key = d->g.pkg_->key();
        sound::SoundSource s;
        if (!read_recipe(j, &s.recipe, &why)) bad(L, "sound.make \"" + name + "\": " + why);
        s.loop = s.recipe.loop;
        all->sounds[name] = std::move(s);
        if (all->sounds.size() > lim.most_sounds) bad(L, "sound.make: over " + std::to_string(lim.most_sounds) + " sounds");
        size_t bytes = 0;
        for (const auto& e : all->sounds) bytes += size_of_sound(e.second);
        if (bytes > lim.most_sound) bad(L, "sound.make: over " + std::to_string(lim.most_sound >> 20) + " MB of sound in all");
        const std::string text = name + j.dump();
        char mark[12];
        std::snprintf(mark, sizeof(mark), "+%08x", crc32((const uint8_t*)text.data(), text.size()));
        all->key += mark;
        d->g.sounds_ = std::move(all);
        return 0;
    }
    uint32_t voices_ = 1;               // the next sound's number

    // button.claim(true): the pilot's button (USER1) is the mod's from now on, and does not put everything up anew.
    static int l_claim(lua_State* L) {
        luaL_checktype(L, 1, LUA_TBOOLEAN);
        of(L)->claimed = lua_toboolean(L, 1);
        return 0;
    }
    // hud.offer("canyon", 417): the line of that option (one with a number) on the game's page offers this value: OK takes it.
    static int l_offer(lua_State* L) {
        Impl* d = of(L);
        const std::string id = luaL_checkstring(L, 1);
        const Manifest::Setting* s = d->g.pkg_->m.setting(id);
        if (!s || s->kind != Manifest::Setting::kNumber) bad(L, "hud.offer: \"" + id + "\" is no option of the mod's with \"kind\": \"number\"");
        if (lua_isnoneornil(L, 2)) { d->offers_.erase(id); return 0; }
        const double v = luaL_checknumber(L, 2);
        if (!(v >= s->from && v <= s->to)) bad(L, fmt("hud.offer: %s is from %d to %d", id.c_str(), s->from, s->to));
        d->offers_[id] = s->nearest((int)std::lround(v));
        return 0;
    }
    // best.words("NO. 417 IN 45.2 S"): what the panel's card says in place of the figure; nothing: the figure again.
    static int l_best_words(lua_State* L) {
        size_t n = 0;
        const char* s = luaL_optlstring(L, 1, "", &n);
        of(L)->best_words.assign(s, std::min<size_t>(n, 32));
        return 0;
    }
    static int l_unit(lua_State* L) {
        lua_pushnumber(L, of(L)->g.rng_.unit());
        return 1;
    }
    static int l_range(lua_State* L) {
        const double a = luaL_checknumber(L, 1), b = luaL_checknumber(L, 2);
        lua_pushnumber(L, of(L)->g.rng_.in(a, b));
        return 1;
    }
    static int l_int(lua_State* L) {
        const int a = luaL_checkinteger(L, 1), b = luaL_checkinteger(L, 2);
        if (b < a) bad(L, "rng.int: the second must not be less than the first");
        // (counted without a sign: from the least whole number to the most there are 2^32 of them, which is 0
        // here - every number the dice can show - and a remainder by 0 is not for a mod to ask for)
        const uint32_t span = (uint32_t)b - (uint32_t)a + 1, r = of(L)->g.rng_.next();
        lua_pushinteger(L, (int)((uint32_t)a + (span ? r % span : r)));
        return 1;
    }
    // rng.shuffle(list[, from]): its values from the from-th on (1: all of them) in an order of chance - one
    // throw of the dice for each but the first of those, the last of the list first.
    static int l_shuffle(lua_State* L) {
        luaL_checktype(L, 1, LUA_TTABLE);
        const int n = lua_objlen(L, 1), from = luaL_optinteger(L, 2, 1);
        if (from < 1) bad(L, "rng.shuffle: the second, if there is one, is where to start: 1 or more");
        if (n > 4096) bad(L, "rng.shuffle: a list of at most 4096");
        if (lua_getreadonly(L, 1)) bad(L, "rng.shuffle: this list cannot be changed");
        Vm::of(L)->charge(n / 8);
        for (int i = n; i > from; i--) {
            const int j = from + (int)(of(L)->g.rng_.next() % (uint32_t)(i - from + 1));
            lua_rawgeti(L, 1, i);
            lua_rawgeti(L, 1, j);
            lua_rawseti(L, 1, i);
            lua_rawseti(L, 1, j);
        }
        return 0;
    }
    // best.submit(v[, name]): true if it is the best so far - of that name, where a game has more than one (a level's).
    static int l_submit(lua_State* L) {
        Impl* d = of(L);
        const double v = luaL_checknumber(L, 1);
        const std::string name = luaL_optstring(L, 2, "");
        const std::string at = d->slot(name);
        if (name.size() > 24 || (d->bests.size() >= 64 && !d->bests.count(at))) bad(L, "best.submit: a name of at most 24 letters, and 64 bests in all");
        if (!std::isfinite(v)) return 0;
        const bool higher = d->g.pkg_->m.best.higher;
        const auto it = d->bests.find(at);
        if (it != d->bests.end() && (higher ? v <= it->second : v >= it->second)) { lua_pushboolean(L, false); return 1; }
        d->bests[at] = v;
        d->keep_bests();
        d->show_best();
        lua_pushboolean(L, true);
        return 1;
    }
    // best.of(name): that one, or nil.
    static int l_best_of(lua_State* L) {
        Impl* d = of(L);
        const auto it = d->bests.find(d->slot(luaL_optstring(L, 1, "")));
        if (it == d->bests.end()) lua_pushnil(L);
        else lua_pushnumber(L, it->second);
        return 1;
    }
    // best.show(name): the one that best.value and the panel's card read from now on.
    static int l_best_show(lua_State* L) {
        Impl* d = of(L);
        d->best_key = luaL_optstring(L, 1, "");
        d->show_best();
        return 0;
    }
    // best.clear(name): that one is forgotten (Coin Run: new coins, and the best time was the old ones').
    static int l_best_clear(lua_State* L) {
        Impl* d = of(L);
        d->bests.erase(d->slot(luaL_optstring(L, 1, "")));
        d->keep_bests();
        d->show_best();
        return 0;
    }
    void keep_bests() { if (host && g.run_.saves) g.run_.saves->put_best(g.pkg_->m.id, bests); }
    void show_best(bool early = false) {
        const auto it = bests.find(slot(best_key));
        have_best = it != bests.end();
        best = have_best ? it->second : 0;
        if (early) return;                  // (the script's table of it is not there yet)
        open(best_ref);
        if (have_best) lua_pushnumber(L, best); else lua_pushnil(L);
        lua_rawsetfield(L, -2, "value");
        shut();
    }
    // ---- the pilot's course ("uses": ["courses"])

    static Impl* on_course(lua_State* L, const char* what) {
        Impl* d = of(L);
        if (!d->g.on_course()) bad(L, std::string(what) + ": mod.json needs \"uses\": [\"courses\"]");
        return d;
    }
    // course.ghost(true): the best lap as a small quad beside the pilot's, with the gap to it.
    static int l_course_ghost(lua_State* L) {
        Impl* d = on_course(L, "course.ghost");
        luaL_checktype(L, 1, LUA_TBOOLEAN);
        d->mates.ghost = lua_toboolean(L, 1);
        return 0;
    }
    // course.rabbit(3): and once more, 3 % faster; 0: none.
    static int l_course_rabbit(lua_State* L) {
        Impl* d = on_course(L, "course.rabbit");
        const double v = luaL_checknumber(L, 1);
        if (!(v >= 0 && v <= 20)) bad(L, "course.rabbit: 0 (none) to 20 percent faster");
        d->mates.rabbit = v / 100;
        return 0;
    }
    // course.lines(3): the ways of the last 3 flights as lines in the air; 0: none.
    static int l_course_lines(lua_State* L) {
        Impl* d = on_course(L, "course.lines");
        const int n = luaL_checkinteger(L, 1);
        if (n < 0 || n > 3) bad(L, "course.lines: 0 (none) to 3 flights");
        d->mates.lines = n;
        return 0;
    }
    // course.own(true): the mod has a course of its own up and times it itself. The pilot's is put aside: no laps on it, and
    // the map has the mod's targets. false: the pilot's again.
    static int l_course_own(lua_State* L) {
        Impl* d = on_course(L, "course.own");
        luaL_checktype(L, 1, LUA_TBOOLEAN);
        d->own_course = lua_toboolean(L, 1);
        return 0;
    }
    void course_facts(const ar::CourseNow& n) {
        open(course_ref);
        const auto put = [&](const char* k, bool there, double v) { if (there) lua_pushnumber(L, v); else lua_pushnil(L); lua_rawsetfield(L, -2, k); };
        lua_pushstring(L, n.name.c_str()); lua_rawsetfield(L, -2, "name");
        lua_pushboolean(L, n.recording); lua_rawsetfield(L, -2, "recording");
        lua_pushboolean(L, n.in_lap); lua_rawsetfield(L, -2, "in_lap");
        put("gates", true, n.gates);
        put("next", n.next > 0, n.next);
        put("dist", n.dist >= 0, n.dist);
        put("lap", n.in_lap, n.lap);
        put("laps", true, n.laps);
        put("time", n.in_lap, n.lap_s);
        put("last", n.last_s > 0, n.last_s);
        put("best", n.best_s > 0, n.best_s);
        put("delta", n.have_delta, n.delta_s);
        shut();
        if (host && n.at) tell_gates(*n.at);
    }

    // ---- for a script of its own process: what is more than one figure, sent when it is another

    ar::Palette pal;                        // the theme's colours
    Field last_field;                       // as it was in the last picture,
    bool have_field = false;
    Vec3 zero;                              // where a map's places are counted from
    double ground_t = -1e9;                 // mode.ground was called for this picture
    std::map<std::string, std::string> told;
    void tell(const char* name) {           // the value on the stack, as name
        std::string v;
        const bool ok = Wire::write(L, -1, nullptr, &v);
        lua_pop(L, 1);
        std::string& was = told[name];
        if (!ok || was == v) return;
        was = v;
        proc.send(std::string("F ") + name + "=" + v);
    }
    void tell_colours() {
        lua_createtable(L, 0, 6);
        const std::pair<const char*, Rgb> all[] = { { "next", pal.next }, { "after", pal.after }, { "quiet", pal.other }, { "text", pal.text }, { "warn", ar::kWarn }, { "dark", pal.ground } };
        for (const auto& c : all) { lua_pushvector(L, c.second.r, c.second.g, c.second.b); lua_setfield(L, -2, c.first); }
        tell("hud.colors");
    }
    void tell_area(const Field& f) {
        if (f.room.on && f.room.size > 0) {
            const Vec3 o = f.home + f.room.moved;
            const double s = f.room.size, h = s / 2;
            const Vec3 c[4] = { { o.x, o.y - h, f.home.z }, { o.x + s, o.y - h, f.home.z }, { o.x + s, o.y + h, f.home.z }, { o.x, o.y + h, f.home.z } };
            lua_createtable(L, 4, 0);
            for (int i = 0; i < 4; i++) { push_place(L, c[i]); lua_rawseti(L, -2, i + 1); }
        } else if (f.bounded()) {
            const ar::Area& a = f.play.area();
            lua_createtable(L, a.n, 0);
            for (int i = 0; i < a.n; i++) { push_place(L, { a.c[i].x, a.c[i].y, f.home.z }); lua_rawseti(L, -2, i + 1); }
        } else lua_pushnil(L);
        tell("field.area");
    }
    void tell_gates(const std::vector<ar::GateNed>& all) {
        lua_createtable(L, (int)all.size(), 0);
        for (size_t i = 0; i < all.size(); i++) {
            lua_createtable(L, 0, 3);
            Vec3 c = all[i].c;
            c.z = std::round(c.z * 100) / 100;
            push_place(L, c); lua_setfield(L, -2, "pos");
            lua_pushnumber(L, all[i].heading); lua_setfield(L, -2, "facing");
            lua_pushnumber(L, all[i].size); lua_setfield(L, -2, "size");
            lua_rawseti(L, -2, (int)i + 1);
        }
        tell("course.places");
    }
    // The camera, for view.*
    std::string lens_told;
    void tell_view(const Step& s, const Field& f) {
        const ar::Lens& l = f.lens;
        const std::string now = fmt("N lens %d %d %d %.9g %.9g %.9g %.9g %.9g %.9g", (int)l.kind, l.w, l.h, l.f, l.cx, l.cy, l.max_deg, l.k1, l.k2);
        if (now != lens_told) proc.send(lens_told = now);
        const ar::Quat& q = s.pose.q;
        proc.send(fmt("N at %.9g %.9g %.9g %.9g", q.w, q.x, q.y, q.z));
    }
    static Vec3 place_arg(lua_State* L, const char* what) {
        const float* v = lua_tovector(L, 1);
        if (!v || !std::isfinite(v[0]) || !std::isfinite(v[1]) || !std::isfinite(v[2])) bad(L, std::string(what) + ": the first is a place, a vector");
        return to_ned(v);
    }
    static double room_arg(lua_State* L, const char* what) {
        const double r = luaL_optnumber(L, 2, 0);
        if (!(r >= 0 && r <= 200)) bad(L, std::string(what) + ": the second is how much room it needs to each side, 0 to 200 m");
        return r;
    }
    static int l_field_inside(lua_State* L) {
        Impl* d = of(L);
        const Vec3 p = place_arg(L, "field.inside");
        const double r = room_arg(L, "field.inside");
        lua_pushboolean(L, d->have_field && d->last_field.inside(p, r));
        return 1;
    }
    static int l_field_ground(lua_State* L) {
        Impl* d = of(L);
        const Vec3 p = place_arg(L, "field.ground");
        lua_pushnumber(L, d->have_field ? d->last_field.rise(p) : 0);
        return 1;
    }
    static int l_field_allowed(lua_State* L) {
        Impl* d = of(L);
        Vec3 p = place_arg(L, "field.allowed");
        const double r = room_arg(L, "field.allowed");
        const Field& f = d->last_field;
        if (!d->have_field || !f.inside(p, r)) { lua_pushnil(L); return 1; }
        const double h = f.home.z - p.z;
        p.z = f.home.z - (f.room.on ? std::max(std::min(h, 2.4 - r), r + 0.3) : f.height(h, r, p));
        push_place(L, p);
        return 1;
    }
    static int l_hud_streaks(lua_State* L) {
        Impl* d = of(L);
        const double k = luaL_optnumber(L, 1, 1);
        if (!(k > 0 && k <= 4)) bad(L, "hud.streaks: how fast they are, over 0 to 4 (1: as after a gate)");
        d->streaks = k;
        d->g.pass_t_ = d->now_;
        return 0;
    }

    static int l_has(lua_State* L) {
        const char* f = luaL_checkstring(L, 1);
        bool have = false;
        for (const char* k : kFeatures) have = have || !std::strcmp(k, f);
        lua_pushboolean(L, have);
        return 1;
    }

    // ---- a program in place of a script (armod/program.hpp)
    //
    // To it, a line each:  H fpvos-mod 1          at its start: it answers  H 1 start update pass ...  (the events it has a function for)
    //                      F drone.speed=12 ...   what a script reads as drone, field, time ... : the ones that are new
    //                      E pass @7,2            an event, with its values
    //                      V 4                    the answer to a Q, N or G of its
    // From it:  A 7 ring {place={ahead={40,80}}}  world.add: 7 is the number it gives the thing
    //           C hud.title "SCORE 3"             a call;  Q rng.int 1,6  one whose answer it waits for
    //           M 7 lay ...   N 7 lay ...         a thing's own call, without and with an answer
    //           G 7 dist      S 7 health 0.5      a thing's value read, and set
    //           P text                            print
    //           .                                 it is done with the event
    // Each of its calls is the script's call of that name, with the same checks: nothing is trusted.

    struct Handles : Wire::Things {
        Impl& d;
        explicit Handles(Impl& impl) : d(impl) {}
        void push(lua_State* L, int handle) override {
            const auto it = d.handle.find(handle);
            if (it == d.handle.end()) { lua_pushnil(L); return; }
            const Ref r = it->second;
            if (d.things[r.slot].used && d.things[r.slot].gen == r.gen) { d.push_thing(r.slot); return; }
            Ref* o = (Ref*)lua_newuserdatatagged(L, sizeof(Ref), kThingTag);   // (gone: it says so, as a script's does)
            *o = r;
            luaL_getmetatable(L, "armod.thing");
            lua_setmetatable(L, -2);
        }
        int handle_of(lua_State* L, int idx) override {
            const Ref* r = (const Ref*)lua_touserdatatagged(L, idx, kThingTag);
            if (!r) return 0;
            const auto it = d.handle_back.find(((uint64_t)r->slot << 32) | r->gen);
            return it == d.handle_back.end() ? 0 : it->second;
        }
    };
    Process proc;
    bool is_program = false;
    Handles handles{ *this };
    std::map<int, Ref> handle;              // the program's number for a thing
    std::map<uint64_t, int> handle_back;
    int owed = 0;                           // events it has not said it is done with
    double owed_since = 0;
    double looked = 0;                      // when it was last listened to (pump)
    std::string facts_sent[9];
    std::vector<std::string> facts_names[9];
    double slowest_ms = 0, all_ms = 0;
    static constexpr double kUnheard = 100;    // ms between two pictures that count as time it had
    static constexpr double kBehind = 0.3;     // of a picture's wait, while it is behind
    bool behind = false;       // it still owed an answer as this picture began
    bool untold = false;       // and was not told of this picture's update
    double wait_left_ms = 0;   // of BoxLimits::answer_ms, what this picture has not waited yet (pump)
    int late = 0, answers = 0;

    // ---- a script in a process of its own (modhost/): it speaks as a program does, and some more
    //
    // To it:    H fpvos-host 1 <bytes of its files> <bytes in common> <seed>;  E load: read the script
    // From it:  K start update   the events the script has a function for, once it is read
    //           L main.luau:12   where the script is with the calls that follow
    //           B 3 "pass",{..}  sound.play: 3 is the number it gives the sound;  U 3 volume 0.5;  U 3 stop 0.1
    //           Z part 1 ...     a piece of a model is in the window (armod/scene): answered when it has been taken
    //           X error text     the script's own error: the end of it
    bool host = false, greeted = false, loading = false, started_late = false;   // (greeted: it has said that it is there)
    std::unique_ptr<ModScene> scene;
    std::string origin;                     // where the script is
    bool commanding = false;                // one of its calls is being done: what is wrong with it is said with the place
    std::map<std::string, bool> listens;    // its events
    std::map<int, int> voice;               // the number it gave a sound: a reference to ours
    std::vector<std::string> changed_late;  // the maps that changed while it was still being read
    double owed_dt = 0;                     // the pictures it was not told of, being behind
    double held_since = -1;
    static constexpr double kLoadS = 20, kHoldS = 5;

    static void add_file(std::string* all, const std::string& name, const std::string& data) {
        const uint32_t n[2] = { (uint32_t)name.size(), (uint32_t)data.size() };
        all->append((const char*)n, sizeof(n));
        *all += name;
        *all += data;
    }
    static std::string files_of(const Package& p) {
        std::string all;
        for (const auto& f : p.files) {
            if (f.first.compare(0, 4, "bin/") == 0 || f.first.compare(0, 7, "sounds/") == 0 || f.first.compare(0, 5, "cover") == 0) continue;
            add_file(&all, f.first, f.second);
        }
        return all;
    }
    bool start_host(std::string* bridge) {
        Vm& vm = g.vm_;
        std::string why;
        const std::string elf = mod_host_elf();
        if (elf.empty() && mod_host_file.empty()) { vm.stop(Vm::kError, "this program was built without what runs such a mod"); return false; }
        std::string all = files_of(*g.pkg_);
        if (g.run_.saves) add_file(&all, "saved\n", g.run_.saves->get(g.pkg_->m.id).saved);   // (modhost/saved: no file of a mod can have that name)
        scene.reset(new ModScene());
        // Its models and pictures stay in its zip: its own process reads them from there.
        int zip = -1;
        struct stat zst {};
        if (!g.pkg_->left.empty()) {
            zip = ::open(g.pkg_->from.c_str(), O_RDONLY | O_CLOEXEC);
            if (zip < 0 || fstat(zip, &zst) != 0) { if (zip >= 0) ::close(zip); vm.stop(Vm::kError, "its zip cannot be read any more: is the SD card in?"); return false; }
        }
        const int files = Process::memory(all.size(), &all, true);
        if (scene->memory() < 0 || files < 0) {
            if (zip >= 0) ::close(zip); vm.stop(Vm::kMemory, "no memory for it"); return false; }
        BoxLimits box = g.run_.box;
        box.memory = 192u << 20;            // (its scripts 64 MB, what it reads its files with, and what is in common)
        proc.share({ files, scene->memory(), zip });
        const bool ok = proc.start(elf, g.run_.all_walls ? Process::kAll : Process::kCan, box, &why, mod_host_file);
        proc.share({});
        ::close(files);
        if (zip >= 0) ::close(zip);
        if (!ok) { vm.stop(Vm::kError, why); return false; }
        wait_left_ms = box.answer_ms;
        // (its hello is not waited for: it looks through its zip on the card first, and this is the thread that draws.
        // It is the first line of its that command() gets, within the time it has to load)
        if (!proc.send(fmt("H fpvos-host 1 %zu %zu %u %llu", all.size(), sizeof(wire::Shared), g.rng_.s, (unsigned long long)zst.st_size))) { vm.stop(Vm::kError, proc.why()); return false; }
        // (every event goes to it, but for those it says it has no function for)
        *bridge = "local call = program.call\nlocal mode = {}\n";
        std::vector<std::string> names(kHandlerNames, kHandlerNames + kHandlers);
        for (const std::string& h : kind_events()) names.push_back(h);
        for (const std::string& n : names) *bridge += "function mode." + n + "(...) call(\"" + n + "\", ...) end\n";
        *bridge += "call(\"load\")\nreturn mode\n";
        tell_colours();
        if (g.on_course()) tell_gates({});    // (none out yet: a list with nothing in it, not nil)
        loading = true;
        log("the script has a process of its own; its box: " + (proc.walls().empty() ? std::string("none") : proc.walls()));
        return true;
    }
    // "K start update pass": the script is read.
    void read_names(lua_State* S, const std::string& ln) {
        const char* p = ln.c_str() + 1;
        const char* const end = ln.c_str() + ln.size();
        for (std::string n = word(p, end); !n.empty(); n = word(p, end)) {
            bool known = false;
            for (const std::string& h : own_events()) known = known || n == h;
            if (!known) bad(S, "the table it returns has a function \"" + n.substr(0, 40) + "\", which the goggles never call. " + events_like(n, nullptr, true));
            listens[n] = true;
        }
        loading = false;
        scene->complete();
        // What it still owes is owed from now: the time it had to be read (kLoadS) is over, and counted from when the
        // reading began the wait for an answer (late_s) was long past. A picture whose wait ran out between this line
        // and the next one, which says the reading is done with, stopped the script ("took too long"): the more there
        // was to make ready above, the more often (Freestyle Playground 2.3.0 in the goggles' simulator, 2 starts in 4).
        owed_since = Process::now_ms();
    }
    // scene.place{ place = ..., radius = ... }: where something of that size may be, and which way it faces; nothing:
    // nowhere, now. Its place is looked for as a ring's is.
    static int l_scene_place(lua_State* S) {
        Impl* d = of(S);
        luaL_checktype(S, 1, LUA_TTABLE);
        Thing t;
        t.radius = opt_num(S, 1, "radius", 1, 0.3, 12, "scene.add");
        read_place(S, 1, "scene.add", &t.place);
        if (!d->step_ || !d->field_ || d->far || !d->put(t, *d->step_, *d->field_)) return 0;
        push_place(S, t.hoop.c);
        const Vec3 n = normal(t.hoop);
        lua_pushnumber(S, std::fmod(std::atan2(n.y, n.x) / kDeg + 360, 360));
        return 2;
    }
    void sound_line(lua_State* S, char what, int n, const char* p, const char* end) {
        std::string why;
        if (what == 'B') {
            lua_getglobal(S, "sound");
            lua_getfield(S, -1, "play");
            lua_remove(S, -2);
            const int k = Wire::read(S, p, end, &handles, &why);
            if (k < 0) bad(S, "sound.play: " + why);
            lua_call(S, k, 1);
            if (lua_isnil(S, -1)) return;
            if (voice.size() >= 256) { lua_unref(S, voice.begin()->second); voice.erase(voice.begin()); }
            const auto had = voice.find(n);
            if (had != voice.end()) lua_unref(S, had->second);
            voice[n] = lua_ref(S, -1);
            return;
        }
        const std::string key = word(p, end);
        const auto v = voice.find(n);
        if (v == voice.end()) return;
        lua_getref(S, v->second);
        if (key == "stop") {
            lua_getfield(S, -1, "stop");
            lua_insert(S, -2);
            const int k = Wire::read(S, p, end, &handles, &why);
            if (k < 0) bad(S, "sound:stop: " + why);
            lua_call(S, 1 + k, 0);
        } else {
            if (Wire::read(S, p, end, &handles, &why) != 1) bad(S, "a sound's \"" + key.substr(0, 40) + "\" is set to one number");
            lua_setfield(S, -2, key.c_str());
        }
    }
    // What it still has to say, with no event to tell it: while it reads its files, or being late.
    static int l_idle(lua_State* S) { of(S)->pump(S); return 0; }
    // Once a picture, whichever comes first of what it is asked for: it is drawn only where the quad knows its place and
    // its way north, and on the ground it often does not.
    double idle_t = -1e18;
    void idle_at(double t) {
        if (t == idle_t) return;
        idle_t = t;
        idle();
    }
    void idle() {
        if (scene && !g.vm_.stopped() && !scene->failed().empty()) {   // (found out beside it, once it was read)
            g.vm_.stop(Vm::kError, scene->failed());
            stopped();
            return;
        }
        if (!host || g.vm_.stopped()) return;
        if (!loading && !changed_late.empty() && !g.flying_ && !started_late) {   // (its map was chosen before it was read)
            std::vector<std::string> ids;
            ids.swap(changed_late);
            try {
                frame();
                for (const std::string& id : ids) {
                    if (g.vm_.stopped()) return;
                    lua_pushstring(L, id.c_str());
                    event(kContentChanged, 1);
                }
            } catch (const std::exception&) { fell(); }
            return;
        }
        if (!owed) return;
        try {
            frame();
            lua_pushcfunction(L, l_idle, "idle");
            if (!g.vm_.call(0, 0)) stopped();
        } catch (const std::exception&) { fell(); }
    }

    bool start_program(std::string* bridge) {
        Vm& vm = g.vm_;
        std::string why;
        const std::string name = std::string("bin/") + this_device().soc + "/main";
        const std::string* elf = g.run_.elf.empty() ? g.pkg_->program_here() : &g.run_.elf;
        if (!elf) { vm.stop(Vm::kError, "it has no program for this receiver (" + name + ")"); return false; }
        if (!proc.start(*elf, g.run_.all_walls ? Process::kAll : Process::kCan, g.run_.box, &why, g.run_.file)) { vm.stop(Vm::kError, why); return false; }
        std::string ln;
        wait_left_ms = g.run_.box.answer_ms;   // (for what it is told while it loads)
        if (!proc.send("H fpvos-mod 1") || proc.line(&ln, g.run_.box.hello_ms) != Process::kLine) {
            if (proc.running()) proc.stop("its program did not start in time");
            vm.stop(Vm::kTime, proc.why());
            return false;
        }
        if (ln.compare(0, 1, "!") == 0) { proc.stop(); vm.stop(Vm::kError, "its box could not be made (" + ln.substr(1) + ")"); return false; }
        if (ln.compare(0, 3, "H 1") != 0 || (ln.size() > 3 && ln[3] != ' ')) {
            proc.stop();
            vm.stop(Vm::kError, "its program does not speak as this fpvOS does (it must be built with the kit's fpvos_mod.h)");
            return false;
        }
        *bridge = "local call = program.call\nlocal mode = {}\n";
        bool has_load = false;
        size_t at = 3;
        while (at < ln.size()) {
            const size_t next = ln.find(' ', at + 1);
            const std::string ev = ln.substr(at + 1, (next == std::string::npos ? ln.size() : next) - at - 1);
            at = next == std::string::npos ? ln.size() : next;
            if (ev.empty()) continue;
            bool known = ev == "load";
            for (const char* h : kHandlerNames) known = known || ev == h;
            for (const std::string& h : kind_events()) known = known || ev == h;
            if (!known) {
                proc.stop();
                vm.stop(Vm::kError, "its program has a function for \"" + ev.substr(0, 40) + "\", which the goggles never call. " + events_like(ev, "load"));
                return false;
            }
            if (ev == "load") has_load = true;
            else *bridge += "function mode." + ev + "(...) call(\"" + ev + "\", ...) end\n";
        }
        if (has_load) *bridge += "call(\"load\")\n";
        *bridge += "return mode\n";
        log("program started; its box: " + (proc.walls().empty() ? std::string("none") : proc.walls()));
        return true;
    }

    // What a script reads as tables, to the program: the tables that are not as they were sent last.
    void send_facts() {
        const std::pair<const char*, int> tables[] = { { "drone", drone_ref }, { "field", field_ref }, { "time", time_ref }, { "settings", settings_ref },
                                                       { "button", button_ref }, { "best", best_ref }, { "course", course_ref }, { "kestrel", -1 }, { "kestrel.limits", -2 } };
        std::string all;
        int i = 0;
        for (const auto& t : tables) {
            std::string f;
            std::vector<std::string> names;
            if (t.second >= 0) lua_getref(L, t.second);
            else {
                lua_getglobal(L, "kestrel");
                if (t.second == -2) { lua_getfield(L, -1, "limits"); lua_remove(L, -2); }
            }
            bool value = false;
            if (lua_istable(L, -1)) {
                lua_pushnil(L);
                while (lua_next(L, -2)) {
                    const int ty = lua_type(L, -1);
                    if (lua_type(L, -2) == LUA_TSTRING && (ty == LUA_TNUMBER || ty == LUA_TBOOLEAN || ty == LUA_TSTRING || ty == LUA_TVECTOR)) {
                        f += std::string(" ") + t.first + "." + lua_tostring(L, -2) + "=";
                        Wire::write(L, -1, nullptr, &f);
                        value = value || !std::strcmp(lua_tostring(L, -2), "value");
                        names.push_back(lua_tostring(L, -2));
                    }
                    lua_pop(L, 1);
                }
            }
            lua_pop(L, 1);
            if (!std::strcmp(t.first, "best") && !value) f += " best.value=nil";
            // (what was there and is no more: a lap's time once the lap is over)
            std::string gone;
            for (const std::string& n : facts_names[i])
                if (std::find(names.begin(), names.end(), n) == names.end() && !(n == "value" && !std::strcmp(t.first, "best"))) gone += std::string(" ") + t.first + "." + n + "=nil";
            facts_names[i] = names;
            if (f != facts_sent[i] || !gone.empty()) { all += f + gone; facts_sent[i] = f; }
            i++;
        }
        if (!all.empty()) proc.send("F" + all);
    }

    // program.call(event, ...): the event to the program, and what it does about it.
    static int l_program_call(lua_State* L) {
        Impl* d = of(L);
        const char* name = luaL_checkstring(L, 1);
        const bool update = d->host && (!std::strcmp(name, "update") || !std::strcmp(name, "ground"));
        if (d->host && std::strcmp(name, "load") != 0) {
            if (d->loading) {   // (nothing is told to a script that is still being read; its start comes when it is)
                if (update) d->untold = true;               // (read by the end of this picture: its start is the next one's, and its show comes after that)
                if (!std::strcmp(name, "start")) d->started_late = true;
                if (!std::strcmp(name, "land")) d->started_late = false;
                if (!std::strcmp(name, "content_changed")) {
                    const std::string id = luaL_checkstring(L, 2);
                    if (std::find(d->changed_late.begin(), d->changed_late.end(), id) == d->changed_late.end()) d->changed_late.push_back(id);
                }
                d->pump(L);
                return 0;
            }
            // Behind already: it is not told of pictures that are over, only of how long they were.
            const bool show = !std::strcmp(name, "show");
            if (show && d->untold) return 0;            // (nor of the show of a picture whose update it was not told of)
            if (update) d->untold = false;
            if (d->owed && (update || show)) {
                d->pump(L);
                if (d->owed) {
                    if (update) { d->owed_dt += lua_tonumber(L, 2); d->untold = true; }
                    return 0;
                }
                // (it was done with the last one meanwhile: it is told of this one. Told of its show alone, and that late again, it was never told of an update any more)
            }
            if (update) { lua_pushnumber(L, lua_tonumber(L, 2) + d->owed_dt); lua_replace(L, 2); d->owed_dt = 0; }
            else if (!d->listens.count(name) && std::strcmp(name, "start") && std::strcmp(name, "land")) return 0;
        }
        std::string line = std::string("E ") + name;
        const int top = lua_gettop(L);
        for (int i = 2; i <= top; i++) {
            line += i == 2 ? " " : ",";
            if (!Wire::write(L, i, &d->handles, &line)) line += "nil";
        }
        d->send_facts();
        if (!d->proc.send(line)) bad(L, d->proc.why());
        if (d->owed++ == 0) d->owed_since = Process::now_ms();
        d->pump(L);
        return 0;
    }
    // Its lines, until it is done with all it was told, or for as long as a picture can wait: one wait for
    // the whole picture (wait_left_ms, given anew by frame()), not one for each of the picture's events - a
    // program that answers slowly, or not at all, held the thread that draws for as many waits as the
    // picture had events.
    void pump(lua_State* L) {
        const BoxLimits& lim = g.run_.box;
        const double t0 = Process::now_ms(), had = wait_left_ms;
        // Time in which nobody listened is not its own: no pictures are made while the link is lost or a page covers
        // them, and a script that waits for an answer of the goggles' cannot go on.
        if (t0 - looked > kUnheard) owed_since = std::min(t0, owed_since + (t0 - looked - kUnheard));
        looked = t0;
        // A script that was still at work when the last picture was done may be hung: it is looked at, and has the
        // whole time again as soon as it says something. (Waiting 4 ms for one that hung cost the live video pictures.)
        double most = host && behind ? std::min(had, kBehind * lim.answer_ms) : had;
        std::string ln;
        while (owed > 0) {
            // (one that talks without end is as late as one that says nothing)
            const double left = most - (Process::now_ms() - t0);
            const Process::Got got = left > 0 ? proc.line(&ln, left) : Process::kLate;
            looked = Process::now_ms();
            if (got == Process::kGone) bad(L, proc.why().empty() ? "its program ended" : proc.why());
            if (got == Process::kLate) {
                wait_left_ms = 0;
                late++;
                g_waits.late++;
                g_waits.ms += Process::now_ms() - t0;
                g_waits.most_ms = std::max(g_waits.most_ms, Process::now_ms() - t0);
                if (Process::now_ms() - owed_since > (loading ? kLoadS : lim.late_s) * 1e3 || owed > lim.most_owed) {
                    proc.stop(host ? "its script took too long: is there a loop that does not end?" : "its program took too long to answer");
                    g.vm_.stop(Vm::kTime, proc.why());
                    bad(L, proc.why());
                }
                return;   // (what it still has to say is read with the next event)
            }
            most = had;
            commanding = true;
            command(L, ln);
            commanding = false;
        }
        behind = false;                                    // (it has caught up)
        const double took = Process::now_ms() - t0;
        wait_left_ms = std::max(0.0, had - took);
        slowest_ms = std::max(slowest_ms, took);
        g_waits.ms += took;
        g_waits.most_ms = std::max(g_waits.most_ms, took);
        all_ms += took;
        answers++;
    }
    static std::string word(const char*& p, const char* end) {
        while (p < end && *p == ' ') p++;
        const char* a = p;
        while (p < end && *p != ' ') p++;
        return std::string(a, p);
    }
    void answer(lua_State* L, int from) {
        std::string v = "V ";
        for (int i = from; i <= lua_gettop(L); i++) {
            if (i > from) v += ",";
            if (!Wire::write(L, i, &handles, &v)) v += "nil";
        }
        lua_settop(L, from - 1);
        if (!proc.send(v)) bad(L, proc.why());
    }
    void command(lua_State* L, const std::string& ln) {
        g.vm_.charge(1);
        if (host && !greeted) {
            if (ln != "H 1 host") {
                proc.stop();
                g.vm_.stop(Vm::kError, "its process did not start: " + ln.substr(0, 60));
                bad(L, "stopped");
            }
            greeted = true;
            return;
        }
        if (ln == ".") {
            owed--;
            owed_since = Process::now_ms();
            return;
        }
        const char* p = ln.c_str() + 2;
        const char* const end = ln.c_str() + ln.size();
        if (ln.size() < 2 || ln[1] != ' ') bad(L, "its program sent a line that is not understood: " + ln.substr(0, 40));
        std::string why;
        const int top = lua_gettop(L);
        switch (ln[0]) {
        case 'P':
            if (g.vm_.on_print) g.vm_.on_print(ln.substr(2, 200));
            return;
        case 'K': case 'L': case 'B': case 'U': case 'X': case 'Z': case 'J':
            if (!host) break;
            if (ln[0] == 'J') { log(ln.substr(2, 120)); return; }   // (what the quad did with its things, for the checker's list)
            if (ln[0] == 'K') { origin = "main.luau"; if (loading) read_names(L, ln); }
            else if (ln[0] == 'L') origin = ln.substr(2, 80);
            else if (ln[0] == 'X') {
                commanding = false;         // (its own words say where)
                const bool memory = ln.compare(2, 7, "memory ") == 0;
                g.vm_.stop(memory ? Vm::kMemory : Vm::kError, ln.substr(std::min(ln.size(), (size_t)(memory ? 9 : 8))));
                bad(L, "stopped");
            } else if (ln.compare(0, 8, "Z saved ") == 0) {
                const long long n = std::atoll(ln.c_str() + 8);
                if (n < 0 || n > (long long)Saves::kMost) bad(L, "saved: over " + std::to_string(Saves::kMost >> 10) + " KB");
                if (g.run_.saves) g.run_.saves->put_saved(g.pkg_->m.id, std::string((const char*)scene->shared()->window, (size_t)n));
                lua_pushboolean(L, true);
                answer(L, top + 1);
            } else if (ln[0] == 'Z') {
                if (!loading && ln.compare(2, 5, "mesh ")) bad(L, "assets: a model in the middle of a flight");
                bool taken;
                {   // (while it loads, what the goggles do with its models is not its own time: a large one alone takes a slow receiver longer than a picture may)
                    struct Aside { Vm& vm; const bool on; Aside(Vm& v, bool o) : vm(v), on(o) { if (on) vm.aside(true); } ~Aside() { if (on) vm.aside(false); } } aside(g.vm_, loading);
                    taken = scene->take_piece(ln.substr(2), &why);
                }
                if (!taken) bad(L, "assets: " + why);
                lua_pushboolean(L, true);
                answer(L, top + 1);
            } else {
                const int n = std::atoi(word(p, end).c_str());
                sound_line(L, ln[0], n, p, end);
            }
            lua_settop(L, top);
            return;
        case 'A': {   // world.add
            const int h = std::atoi(word(p, end).c_str());
            const std::string kind = word(p, end);
            lua_getglobal(L, "world");
            lua_getfield(L, -1, "add");
            lua_remove(L, -2);
            lua_pushlstring(L, kind.data(), kind.size());
            const int n = Wire::read(L, p, end, &handles, &why);
            if (n < 0) bad(L, "world.add(\"" + kind + "\"): " + why);
            lua_call(L, 1 + n, 1);
            const Ref* r = (const Ref*)lua_touserdatatagged(L, -1, kThingTag);
            if (r && h > 0) {
                if (handle.size() > 2048) forget();
                const auto old = handle.find(h);
                if (old != handle.end()) handle_back.erase(((uint64_t)old->second.slot << 32) | old->second.gen);
                handle[h] = *r;
                handle_back[((uint64_t)r->slot << 32) | r->gen] = h;
            }
            lua_settop(L, top);
            return;
        }
        case 'C':
        case 'Q': {   // a call of a table's: hud.title
            const std::string name = word(p, end);
            const size_t dot = name.find('.');
            const std::string tbl = name.substr(0, dot), fn = dot == std::string::npos ? "" : name.substr(dot + 1);
            bool ours = false;
            for (const char* t : { "world", "hud", "rng", "sound", "button", "best", "course", "kestrel", "field" }) ours = ours || tbl == t;
            ours = ours || (host && name == "scene.place");
            if (ours) {
                lua_getglobal(L, tbl.c_str());
                lua_getfield(L, -1, fn.c_str());
                lua_remove(L, -2);
            }
            if (!ours || !lua_isfunction(L, -1)) bad(L, "there is no " + name.substr(0, 40) + "()");
            const int n = Wire::read(L, p, end, &handles, &why);
            if (n < 0) bad(L, name + ": " + why);
            lua_call(L, n, ln[0] == 'Q' ? LUA_MULTRET : 0);
            if (ln[0] == 'Q') answer(L, top + 1);
            lua_settop(L, top);
            return;
        }
        case 'M':
        case 'N':     // a thing's own call
        case 'G':     // its value
        case 'S': {
            const int h = std::atoi(word(p, end).c_str());
            const std::string key = word(p, end);
            handles.push(L, h);
            if (lua_isnil(L, -1)) {   // (a number it never gave a thing)
                if (ln[0] == 'N' || ln[0] == 'G') answer(L, top + 1);
                lua_settop(L, top);
                return;
            }
            if (ln[0] == 'G') {
                lua_getfield(L, -1, key.c_str());
                lua_remove(L, -2);
                answer(L, top + 1);
            } else if (ln[0] == 'S') {
                if (Wire::read(L, p, end, &handles, &why) != 1) bad(L, "a thing's \"" + key + "\" is set to one value" + (why.empty() ? "" : ": " + why));
                lua_setfield(L, -2, key.c_str());
            } else {
                lua_getfield(L, -1, key.c_str());
                if (!lua_isfunction(L, -1)) bad(L, "a thing has no " + key.substr(0, 40) + "()");
                lua_insert(L, -2);
                const int n = Wire::read(L, p, end, &handles, &why);
                if (n < 0) bad(L, key + ": " + why);
                lua_call(L, 1 + n, ln[0] == 'N' ? LUA_MULTRET : 0);
                if (ln[0] == 'N') answer(L, top + 1);
            }
            lua_settop(L, top);
            return;
        }
        default: break;
        }
        bad(L, "its program sent a line that is not understood: " + ln.substr(0, 40));
    }
    // The numbers of things that are gone.
    void forget() {
        for (auto it = handle.begin(); it != handle.end();) {
            const Ref r = it->second;
            if (things[r.slot].used && things[r.slot].gen == r.gen) { ++it; continue; }
            handle_back.erase(((uint64_t)r.slot << 32) | r.gen);
            it = handle.erase(it);
        }
    }

    // ---- the host's tables

    int table(const char* name, const luaL_Reg* fns) {
        lua_State* H = g.vm_.host();
        lua_newtable(H);
        for (; fns && fns->name; fns++) {
            lua_pushcfunction(H, fns->func, fns->name);
            lua_setfield(H, -2, fns->name);
        }
        lua_pushvalue(H, -1);
        lua_setglobal(H, name);
        const int ref = lua_ref(H, -1);
        lua_pop(H, 1);
        return ref;
    }
    // (the tables of facts are read-only to the script: opened for the moment the host writes)
    void open(int ref) { lua_getref(L, ref); lua_setreadonly(L, -1, false); }
    void shut() { lua_setreadonly(L, -1, true); lua_pop(L, 1); }
    void set_field(int ref, const char* k, double v) { open(ref); lua_pushnumber(L, v); lua_rawsetfield(L, -2, k); shut(); }

    void set_flag(int ref, const char* k, bool v) { open(ref); lua_pushboolean(L, v); lua_rawsetfield(L, -2, k); shut(); }

    // How the quad is held (its own axes, not the camera's), in degrees, and how fast it turns, degrees a second. Its
    // table is on the stack.
    ar::Quat last_q;
    double last_q_t = -1e9;
    void attitude(const Step& s, const Field& f, const Vec3&) {
        const ar::Quat q = motion::qnorm(motion::qmul(s.pose.q, motion::qconj(f.body_from_cam)));   // the world from its body: x forward, y right, z down
        const Vec3 nose = ar::rotate(q, { 1, 0, 0 }), right = ar::rotate(q, { 0, 1, 0 }), down = ar::rotate(q, { 0, 0, 1 });
        push_way(L, down * -1.0); lua_rawsetfield(L, -2, "up");
        push_way(L, right); lua_rawsetfield(L, -2, "right");
        push_way(L, nose); lua_rawsetfield(L, -2, "nose");
        lua_pushnumber(L, std::asin(std::clamp(-nose.z, -1.0, 1.0)) / kDeg); lua_rawsetfield(L, -2, "pitch");
        lua_pushnumber(L, std::atan2(right.z, down.z) / kDeg); lua_rawsetfield(L, -2, "roll");
        double rate = 0;
        if (s.t > last_q_t && s.t - last_q_t < 0.5) {
            const ar::Quat d = motion::qmul(motion::qconj(last_q), q);
            rate = 2 * std::atan2(std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z), std::fabs(d.w)) / (s.t - last_q_t) / kDeg;
        }
        last_q = q;
        last_q_t = s.t;
        lua_pushnumber(L, rate); lua_rawsetfield(L, -2, "turn_rate");
        lua_pushboolean(L, f.angle_mode); lua_rawsetfield(L, -2, "angle_mode");
    }
    void facts(const Step& s, const Field& f, bool flying = true) {
        const Vec3 fw = s.pose.forward();
        open(drone_ref);
        push_place(L, s.b); lua_rawsetfield(L, -2, "pos");
        push_way(L, s.v); lua_rawsetfield(L, -2, "vel");
        push_way(L, fw); lua_rawsetfield(L, -2, "forward");
        lua_pushnumber(L, ar::norm(s.v)); lua_rawsetfield(L, -2, "speed");
        lua_pushnumber(L, std::hypot(s.v.x, s.v.y)); lua_rawsetfield(L, -2, "ground_speed");
        lua_pushnumber(L, pace_); lua_rawsetfield(L, -2, "pace");
        lua_pushnumber(L, s.height); lua_rawsetfield(L, -2, "height");
        lua_pushnumber(L, -s.v.z); lua_rawsetfield(L, -2, "climb");
        lua_pushnumber(L, std::fmod(std::atan2(fw.y, fw.x) / kDeg + 360, 360)); lua_rawsetfield(L, -2, "heading");
        lua_pushnumber(L, std::fmod(way_of(s) / kDeg + 360, 360)); lua_rawsetfield(L, -2, "course");
        lua_pushboolean(L, flying); lua_rawsetfield(L, -2, "flying");
        if (host) attitude(s, f, fw);
        shut();
        open(field_ref);
        lua_pushboolean(L, f.room.on); lua_rawsetfield(L, -2, "indoor");
        lua_pushboolean(L, f.bounded()); lua_rawsetfield(L, -2, "bounded");
        lua_pushboolean(L, far); lua_rawsetfield(L, -2, "far");
        lua_pushboolean(L, g.no_room_); lua_rawsetfield(L, -2, "no_room");
        lua_pushnumber(L, f.low); lua_rawsetfield(L, -2, "floor");
        lua_pushnumber(L, f.top()); lua_rawsetfield(L, -2, "top");
        lua_pushnumber(L, f.radius); lua_rawsetfield(L, -2, "radius");
        push_place(L, f.home); lua_rawsetfield(L, -2, "home");
        if (host && place_id) { lua_pushinteger(L, place_id); lua_rawsetfield(L, -2, "place"); push_place(L, place_at); lua_rawsetfield(L, -2, "place_at"); }
        shut();
        if (host) {
            last_field = f;
            have_field = true;
            tell_area(f);
            tell_view(s, f);
        }
        open(time_ref);
        lua_pushnumber(L, s.t); lua_rawsetfield(L, -2, "now");
        lua_pushnumber(L, s.t - s.t0); lua_rawsetfield(L, -2, "dt");
        lua_pushnumber(L, s.t - run_t0); lua_rawsetfield(L, -2, "run");
        shut();
        if (held != g.firing()) set_flag(button_ref, "down", held = g.firing());
    }
    int place_id = 0;                       // the field's number (ar/places), and where its place is
    Vec3 place_at;
    void tell_left_out() {
        told_too_much = true;
        const std::string s = "too much to draw in one picture: " + std::to_string(scene->left_out()) + " of its things are left out, the farthest first";
        std::fprintf(stderr, "armod: %s: %s\n", g.pkg_->m.id.c_str(), s.c_str());
        log("TOO MUCH TO DRAW: " + s);
        g.flash(now_, false, "TOO MUCH TO DRAW: FARTHEST LEFT OUT");
        g.flash_for(4);
    }
    void set_now(double t) {
        now_ = t;
        if (loaded && !g.vm_.stopped()) set_field(time_ref, "now", t);
    }

    // ---- loading

    static int l_require(lua_State* L) {
        Impl* d = of(L);
        const std::string name = luaL_checkstring(L, 1);
        std::string bad_name;
        const std::string file = name + ".luau";
        if (!safe_name(file, &bad_name)) bad(L, "require: " + bad_name);
        lua_getfield(L, lua_upvalueindex(1), name.c_str());
        if (!lua_isnil(L, -1)) {
            if (lua_islightuserdata(L, -1)) bad(L, "require: \"" + name + "\" requires itself, in a circle");
            return 1;
        }
        lua_pop(L, 1);
        const std::string* src = d->g.pkg_->file(file);
        if (!src) bad(L, "require: there is no \"" + file + "\" in the mod");
        lua_pushlightuserdata(L, d);   // (being loaded)
        lua_setfield(L, lua_upvalueindex(1), name.c_str());
        if (!d->g.vm_.load(file, *src)) bad(L, d->g.vm_.why_text());
        lua_call(L, 0, 1);
        if (lua_isnil(L, -1)) { lua_pop(L, 1); lua_pushboolean(L, true); }
        lua_pushvalue(L, -1);
        lua_setfield(L, lua_upvalueindex(1), name.c_str());
        return 1;
    }

    void load() {
        Vm& vm = g.vm_;
        lua_State* H = vm.host();
        if (!H) { vm.stop(Vm::kMemory, "no memory for it"); return; }
        vm.user = this;
        static const luaL_Reg world[] = { { "add", l_add }, { "remove", l_remove }, { "clear", l_clear }, { "count", l_count }, { "streaks", l_streaks }, { nullptr, nullptr } };
        static const luaL_Reg hud[] = { { "title", l_title }, { "sub", l_sub }, { "bar", l_bar }, { "flash", l_flash }, { "ready", l_ready }, { "offer", l_offer }, { "streaks", l_hud_streaks }, { nullptr, nullptr } };
        static const luaL_Reg rng[] = { { "unit", l_unit }, { "range", l_range }, { "int", l_int }, { "shuffle", l_shuffle }, { nullptr, nullptr } };
        static const luaL_Reg best[] = { { "submit", l_submit }, { "of", l_best_of }, { "show", l_best_show }, { "clear", l_best_clear }, { "words", l_best_words }, { nullptr, nullptr } };
        static const luaL_Reg sound[] = { { "play", l_play }, { "make", l_make }, { nullptr, nullptr } };
        static const luaL_Reg button[] = { { "claim", l_claim }, { nullptr, nullptr } };
        static const luaL_Reg kestrel[] = { { "has", l_has }, { nullptr, nullptr } };
        table("world", world);
        table("hud", hud);
        table("rng", rng);
        table("sound", sound);
        button_ref = table("button", button);   // (down and missing are not there until they are so: what is there as a script is read is taken to stay as it is)
        best_ref = table("best", best);
        static const luaL_Reg course[] = { { "ghost", l_course_ghost }, { "rabbit", l_course_rabbit }, { "lines", l_course_lines }, { "own", l_course_own }, { nullptr, nullptr } };
        course_ref = table("course", course);
        drone_ref = table("drone", nullptr);
        static const luaL_Reg fields[] = { { "inside", l_field_inside }, { "ground", l_field_ground }, { "allowed", l_field_allowed }, { nullptr, nullptr } };
        field_ref = table("field", fields);
        time_ref = table("time", nullptr);
        settings_ref = table("settings", nullptr);
        content_ref = table("content", nullptr);   // (content.<id>: nil while there is no map)
        const int k = table("kestrel", kestrel);
        lua_getref(H, k);
        lua_pushstring(H, g.pkg_->m.own_process() ? kApiText : kApiOldText); lua_setfield(H, -2, "api");
        lua_pushstring(H, this_device().id); lua_setfield(H, -2, "device");
        lua_pushstring(H, this_device().soc); lua_setfield(H, -2, "soc");
        lua_newtable(H);
        if (g.pkg_->m.own_process()) {   // (no steps: its share of the processor)
            lua_pushinteger(H, 64 << 10); lua_setfield(H, -2, "memory_kb");
            lua_pushinteger(H, wire::kMostItems); lua_setfield(H, -2, "things");
            lua_pushinteger(H, ModScene::kMostTriangles); lua_setfield(H, -2, "triangles");
            lua_pushinteger(H, wire::kMostCopies); lua_setfield(H, -2, "copies");
        } else {
            lua_pushinteger(H, vm.limits().frame_steps); lua_setfield(H, -2, "steps");
            lua_pushinteger(H, (int)(vm.limits().heap >> 10)); lua_setfield(H, -2, "memory_kb");
            lua_pushinteger(H, kMostThings); lua_setfield(H, -2, "things");
        }
        lua_setreadonly(H, -1, true);
        lua_setfield(H, -2, "limits");
        lua_pop(H, 1);
        lua_getref(H, settings_ref);
        setting_now.clear();
        for (const Manifest::Setting& s : g.pkg_->m.settings) {
            setting_now.push_back(s.def);
            if (s.kind == Manifest::Setting::kPage) continue;
            if (s.kind == Manifest::Setting::kSwitch) lua_pushboolean(H, s.def != 0); else lua_pushinteger(H, s.def);
            lua_setfield(H, -2, s.id.c_str());
        }
        lua_pop(H, 1);
        luaL_newmetatable(H, "armod.thing");
        lua_pushcfunction(H, l_thing_index, "thing"); lua_setfield(H, -2, "__index");
        lua_pushcfunction(H, l_thing_newindex, "thing"); lua_setfield(H, -2, "__newindex");
        lua_pushstring(H, "thing"); lua_setfield(H, -2, "__type");
        lua_setreadonly(H, -1, true);
        lua_pop(H, 1);
        luaL_newmetatable(H, "armod.voice");
        lua_pushcfunction(H, l_voice_index, "sound"); lua_setfield(H, -2, "__index");
        lua_pushcfunction(H, l_voice_newindex, "sound"); lua_setfield(H, -2, "__newindex");
        lua_pushstring(H, "sound"); lua_setfield(H, -2, "__type");
        lua_setreadonly(H, -1, true);
        lua_pop(H, 1);
        lua_newtable(H);
        lua_pushcclosure(H, l_require, "require", 1);
        lua_setglobal(H, "require");
        lua_newtable(H);
        things_ref = lua_ref(H, -1);
        lua_pop(H, 1);
        vm.on_print = [this](const std::string& s) {
            if (!loaded && !g.logging_) { if (early.size() < 50) early.push_back("print " + s); }   // (nobody can have asked for the list yet)
            else log("print " + s);
        };
        host = g.pkg_->m.own_process();
        is_program = host || g.pkg_->m.engine == "program";
        static const luaL_Reg program[] = { { "call", l_program_call }, { nullptr, nullptr } };
        if (is_program) table("program", program);
        static const luaL_Reg scenes[] = { { "place", l_scene_place }, { nullptr, nullptr } };
        if (host) table("scene", scenes);
        if (!vm.seal()) return;
        L = vm.L();
        std::string bridge;
        const std::string* main = g.pkg_->file("main.luau");
        if (is_program) {
            if (!(host ? start_host(&bridge) : start_program(&bridge))) return;
            main = &bridge;
        }
        const char* const file = is_program ? "program" : "main.luau";
        if (!main) { vm.stop(Vm::kError, "no main.luau in the mod"); return; }
        vm.budget(vm.limits().load_steps, vm.limits().load_ms);
        if (!vm.load(file, *main) || !vm.call(0, 1)) return;
        if (!lua_istable(L, -1)) {
            lua_pop(L, 1);
            vm.stop(Vm::kError, "main.luau: it must end with \"return mode\", the table that has its start, update, pass ... in it");
            return;
        }
        // Every function in it must be one this build calls: a name spelled wrong would never run.
        lua_pushnil(L);
        while (lua_next(L, -2)) {
            const bool fn = lua_isfunction(L, -1);
            lua_pop(L, 1);
            if (!fn || lua_type(L, -1) != LUA_TSTRING) continue;
            const char* name = lua_tostring(L, -1);
            bool known = false;
            for (const char* h : kHandlerNames) known = known || !std::strcmp(h, name);
            for (const std::string& h : kind_events()) known = known || h == name;
            if (known) continue;
            vm.stop(Vm::kError, std::string("main.luau: the table it returns has a function \"") + std::string(name).substr(0, 40) + "\", which the goggles never call. " + events_like(name));
            lua_pop(L, 2);
            return;
        }
        // Its function for each event. The table is the mod's own, and may answer a look-up with code
        // (__index): looked up as its code is run, in a protected call and within the load's limits.
        lua_pushcfunction(L, l_handlers, "handlers");
        lua_insert(L, -2);
        if (!vm.call(1, 0)) return;
        loaded = true;
    }
    static int l_handlers(lua_State* L) {
        Impl* d = of(L);
        for (int i = 0; i < kHandlers; i++) {
            lua_getfield(L, 1, kHandlerNames[i]);
            d->handler[i] = lua_isfunction(L, -1) ? lua_ref(L, -1) : 0;
            lua_pop(L, 1);
        }
        for (const std::string& h : kind_events()) {
            lua_getfield(L, 1, h.c_str());
            d->more_handler[h] = lua_isfunction(L, -1) ? lua_ref(L, -1) : 0;
            lua_pop(L, 1);
        }
        return 0;
    }
    // The functions of a script that only a kind of thing calls, of all the kinds there are.
    static const std::vector<std::string>& kind_events() {
        static const std::vector<std::string> all = [] {
            std::vector<std::string> v;
            for (const KindEntry& e : kinds()) {
                std::string w;
                for (const char* c = e.events;; c++) {
                    if (*c && *c != ' ' && *c != ',') { w += *c; continue; }
                    bool have = w.empty();
                    for (const std::string& o : v) have = have || o == w;
                    for (const char* h : kHandlerNames) have = have || w == h;
                    if (!have) v.push_back(w);
                    w.clear();
                    if (!*c) break;
                }
            }
            return v;
        }();
        return all;
    }

    // An event: the function of that name, if the mod has one. nargs of them are on the stack.
    bool event(Handler h, int nargs) { return call(handler[h], nargs); }
    bool call(int ref, int nargs) {
        if (g.vm_.stopped() || !ref) { if (L) lua_pop(L, nargs); return false; }
        lua_getref(L, ref);
        lua_insert(L, -nargs - 1);
        if (g.vm_.call(nargs, 0)) return true;
        stopped();
        return false;
    }
    // The host's own work on the mod's state threw: Luau is built as C++, so a value it has no memory
    // for (a text pushed, a table made) outside a protected call is a C++ exception, and so is any
    // error of the script's there. Every way into the game from the goggles ends here with it: the mod
    // is stopped, as for any other error of its, and its state is not touched again (Vm::thrown).
    void fell() {
        g.vm_.thrown();
        step_ = nullptr;
        field_ = nullptr;
        stopped();
    }
    bool ended = false;
    void stopped() {
        if (ended) return;
        ended = true;
        if (commanding && !origin.empty()) g.vm_.said_at(origin);
        commanding = false;
        if (scene) scene->clear();
        clear();
        quiet(0, 0.3f);
        bursts.clear();
        proc.stop("the mod was stopped");
        std::fprintf(stderr, "armod: %s stopped: %s\n", g.pkg_->m.id.c_str(), g.vm_.why_text().c_str());
        log("STOPPED: " + g.vm_.why_text());
    }
    void frame() {
        g.vm_.budget(g.vm_.limits().frame_steps, g.vm_.limits().frame_ms);
        wait_left_ms = g.run_.box.answer_ms;
        behind = owed > 0;
        g_waits.pictures++;
    }

    // ---- things

    void burst(const Thing& t, double at) {
        if (bursts.size() >= 8) bursts.erase(bursts.begin());
        bursts.push_back({ t.hoop, at, t.role, t.pane });
    }

    void raise(Thing& t, const Step& s, const Vec3& at, double facing) {
        t.hoop = standing(at, facing, g.indoor_ ? Room::kRadiusM : t.radius);
        t.dist = ar::norm(at - s.b);
        t.since = s.t;
        t.until = t.until < 0 ? s.t - t.until : 1e18;
        t.up = true;
        last_at = at;
    }

    // Somewhere ahead of the quad, as Pop-up Gates has always put its gate (the same draws of the
    // dice, in the same order): in a room close ahead; in a play area the best of its places;
    // else ahead, and near the edge to any side - rather where it has been flown.
    bool put_ahead(Thing& t, const Step& s, const Field& f) {
        const Place& p = t.place;
        if (g.indoor_) {
            Vec3 c;
            double to = 0;
            if (!g.spot(f, s.b, way_of(s), Room::kNearM, Room::kFarM, 30 * kDeg, &c, &to)) return false;
            raise(t, s, c, to);
            return true;
        }
        const double r = t.radius;
        if (f.bounded()) {
            Vec3 spot[60], at;
            const int n = f.play.spots(g.rng_, r + ar::Area::kFenceM, f.home, p.home_m, spot, 60);
            bool wide = false;
            for (int i = 1; i < n; i++) wide = wide || ar::norm(spot[i] - spot[0]) > p.least_m;
            g.no_room_ = !wide;
            double best = -1e9, lo, hi;
            for (int i = 0; wide && i < n; i++) {
                if (std::hypot(spot[i].x - s.b.x, spot[i].y - s.b.y) < p.least_m) continue;
                const double q = g.worth(s, f, spot[i], p.near_m, p.far_m, last_at);
                if (q > best) { best = q; at = spot[i]; }
            }
            if (best < -1e8) return false;
            at.z = -f.height(f.flown.at(at, &lo, &hi) ? g.rng_.in(lo, hi) : s.height + g.rng_.in(-p.up_m, p.up_m), r, at);
            raise(t, s, at, way(s.b, at) + g.rng_.in(-p.turn, p.turn));
            return true;
        }
        const double ahead = way_of(s);
        double best = -1e9;
        Vec3 at;
        double facing = 0;
        for (int round = 0; round < 2 && best < -1e8; round++)
            for (int i = 0; i < 40; i++) {
                const double off = g.rng_.in(-1, 1) * (round ? kPi : p.spread), dist = g.rng_.in(p.near_m, p.far_m);
                Vec3 c = s.b + along(ahead + off) * dist;
                if (!f.inside(c, r) || f.out(c) < p.home_m) continue;
                double lo = 0, hi = 0, l2, h2;
                const bool flown = f.flown.at(c, &lo, &hi);
                c.z = -f.height(flown ? g.rng_.in(lo, hi) : s.height + g.rng_.in(-p.up_m, p.up_m), r, c);
                const double q = (flown ? 2 : 0) + (f.flown.at(ar::lerp(s.b, c, 0.5), &l2, &h2) ? 1 : 0) - std::fabs(off) + g.rng_.unit();
                if (q <= best) continue;
                best = q;
                at = c;
                facing = ahead + off + g.rng_.in(-p.turn, p.turn);
            }
        if (best < -1e8) return false;
        raise(t, s, at, facing);
        return true;
    }

    // Where the script says - if the field allows it there; its height is brought between the
    // floor and the top either way.
    bool put_at(Thing& t, const Step& s, const Field& f) {
        Vec3 c = f.home + Vec3{ t.place.at.x, t.place.at.y, 0 };
        const double r = g.indoor_ ? Room::kRadiusM : t.radius;
        if (!f.inside(c, g.indoor_ ? f.room.wall() : r)) return false;
        if (g.indoor_) c.z = -std::min(Room::kHighM, std::max(Room::kLowM, -t.place.at.z));
        else c.z = -f.height(-t.place.at.z, r, c);
        raise(t, s, c, t.place.faced ? t.place.facing : way(s.b, c));
        return true;
    }

    bool put(Thing& t, const Step& s, const Field& f) { return t.place.kind == Place::kAt ? put_at(t, s, f) : put_ahead(t, s, f); }
};

constexpr const char* ScriptGame::Impl::kHandlerNames[];

Kind* kind_arg(lua_State* L, KindHost** host, int* slot) {
    ScriptGame::Impl* d = ScriptGame::Impl::of(L);
    *host = d;
    Thing* t = d->thing_of(L, 1, slot);
    if (t && !t->more) ScriptGame::Impl::bad(L, "this is not for a ring");
    return t ? t->more.get() : nullptr;
}
void kind_error(lua_State* L, const std::string& what) { ScriptGame::Impl::bad(L, what); }
double kind_num(lua_State* L, int opts, const char* key, double def, double lo, double hi, const char* what) {
    return ScriptGame::Impl::opt_num(L, opts, key, def, lo, hi, what);
}
void kind_keys(lua_State* L, int opts, const char* what, std::initializer_list<const char*> known) { ScriptGame::Impl::check_keys(L, opts, what, known); }
bool kind_bool(lua_State* L, int opts, const char* key, bool def, const char* what) { return ScriptGame::Impl::opt_bool(L, opts, key, def, what); }
int kind_thing(lua_State* L, int opts, const char* key, const char* what) {
    lua_getfield(L, opts, key);
    if (lua_isnil(L, -1)) { lua_pop(L, 1); return -1; }
    if (!lua_touserdatatagged(L, -1, kThingTag)) ScriptGame::Impl::bad(L, std::string(what) + ": \"" + key + "\" must be a thing (what world.add gave)");
    int slot = -1;
    const bool there = ScriptGame::Impl::of(L)->thing_of(L, -1, &slot) != nullptr;
    lua_pop(L, 1);
    return there ? slot : -1;
}

namespace {
// (a game that came with the goggles is ours: it keeps the clock it was flown with - VmLimits::time_at_return)
VmLimits limits_of(const Package& pkg, VmLimits lim) {
    if (pkg.builtin) lim.time_at_return = false;
    return lim;
}
}  // namespace

ScriptGame::ScriptGame(std::shared_ptr<const Package> pkg, const VmLimits& lim, const ProgramRun& run)
    : pkg_(std::move(pkg)), run_(run), vm_(limits_of(*pkg_, lim)), d_(new Impl(*this)) {
    sounds_ = pkg_->sounds;
    if (run_.saves && pkg_->m.own_process()) { d_->bests = run_.saves->get(pkg_->m.id).best; d_->show_best(true); }
    try {
        d_->load();
    } catch (const std::exception&) {
        d_->fell();
    }
    for (const double until = Process::now_ms() + 1e3 * Impl::kLoadS; run_.wait_load && loading() && Process::now_ms() < until;) d_->idle();
    if (vm_.stopped()) d_->stopped();
}
bool ScriptGame::program() const { return d_->is_program; }
std::string ScriptGame::walls() const { return d_->proc.walls(); }
Waits take_waits() { const Waits w = g_waits; g_waits = Waits(); return w; }
double ScriptGame::slowest_ms() const { return d_->slowest_ms; }
double ScriptGame::usual_ms() const { return d_->answers ? d_->all_ms / d_->answers : 0; }
int ScriptGame::late() const { return d_->late; }
bool ScriptGame::own_process() const { return d_->host; }
bool ScriptGame::loading() const { return d_->loading && !vm_.stopped(); }
const ModScene* ScriptGame::scene() const { return d_->scene.get(); }
void ScriptGame::hide_things(double t) {
    if (!d_->scene) return;
    d_->scene->hide(!d_->scene->hidden());
    flash(t, true, d_->scene->hidden() ? "MOD HIDDEN" : "MOD SHOWN");
}

ScriptGame::~ScriptGame() = default;

int ScriptGame::count() const {
    int n = 0;
    for (int s : d_->order) n += d_->things[s].up;
    return n;
}

void ScriptGame::set_setting(const std::string& id, int value) { set_option(std::nan(""), id.c_str(), value); }

// One of the mod's own settings: the value nearest to what is asked that it has, and the best shown is
// that value's where it is one that makes the game harder. Anything else by that name: a number the
// goggles give a game they know (Air Race's distances), as it is.
//
// (This and every way into the game below is one try: what the goggles' own work on the mod's state throws
// stops the mod - Impl::fell() - and never the goggles.)
void ScriptGame::set_option(double t, const char* id, double value) try {
    Impl& d = *d_;
    if (!d.loaded || vm_.stopped()) return;
    lua_State* L = d.L;
    const auto& all = pkg_->m.settings;
    for (size_t i = 0; i < all.size() && i < d.setting_now.size(); i++) {
        const Manifest::Setting& st = all[i];
        if (st.id != id) continue;
        if (st.kind == Manifest::Setting::kPage || !std::isfinite(value)) return;
        const int v = st.nearest((int)std::lround(std::min(std::max(value, -1e6), 1e6)));
        if (v == d.setting_now[i]) return;
        d.setting_now[i] = v;
        d.open(d.settings_ref);
        d.push_setting(st, v);
        lua_rawsetfield(L, -2, id);
        d.shut();
        if (st.difficulty) d.show_best();
        if (t >= 0 && std::isfinite(t)) d.set_now(t);
        d.frame();
        d.log(fmt("settings.%s = %s", id, st.says(v).c_str()));
        d.event(Impl::kSettingsChanged, 0);
        return;
    }
    lua_getref(L, d.settings_ref);
    lua_rawgetfield(L, -1, id);
    const bool same = lua_isnumber(L, -1) && lua_tonumber(L, -1) == value;
    lua_pop(L, 2);
    if (same) return;
    d.set_field(d.settings_ref, id, value);
    if (t >= 0 && std::isfinite(t)) d.set_now(t);
    d.frame();
    d.log(fmt("settings.%s = %g", id, value));
    d.event(Impl::kSettingsChanged, 0);
} catch (const std::exception&) {
    d_->fell();
}

namespace {
// Read-only all through: what is on top of the stack.
void closed(lua_State* L) { lua_setreadonly(L, -1, true); }
void push_point(lua_State* L, const MapPoint& p) { lua_pushvector(L, (float)p.x, (float)p.y, (float)p.z); }
// A thing's own fields, or the map's, beside what the goggles say of it.
void push_values(lua_State* L, const std::vector<ContentField>& fields, const std::vector<ContentValue>& values) {
    for (size_t i = 0; i < fields.size() && i < values.size(); i++) {
        switch (fields[i].kind) {
        case ContentField::kSwitch: lua_pushboolean(L, values[i].n != 0); break;
        case ContentField::kText:   lua_pushlstring(L, values[i].text.data(), values[i].text.size()); break;
        default:                    lua_pushnumber(L, values[i].n);
        }
        lua_rawsetfield(L, -2, fields[i].id.c_str());
    }
}
void push_map(lua_State* L, const MapFile& m) {
    lua_newtable(L);
    lua_pushlstring(L, m.name.data(), m.name.size());
    lua_rawsetfield(L, -2, "name");
    push_values(L, m.decl.fields, m.values);
    for (size_t k = 0; k < m.decl.items.size(); k++) {   // (each of its items, an empty list where there is none of it)
        const ContentItem& item = m.decl.items[k];
        lua_newtable(L);
        int n = 0;
        for (const MapThing& t : m.things) {
            if (t.item != (int)k) continue;
            lua_newtable(L);
            push_values(L, item.fields, t.values);
            const auto put = [&](const char* key, double v) { lua_pushnumber(L, v); lua_rawsetfield(L, -2, key); };
            push_point(L, t.at);
            lua_rawsetfield(L, -2, "pos");
            if (item.shape == ContentItem::kGate || item.turns) put("facing", t.facing);
            if (item.shape == ContentItem::kGate) put("size", t.size);
            if (item.shape == ContentItem::kZone) { put("radius", t.size); put("bottom", t.at.z); put("top", t.top); }
            if (item.shape == ContentItem::kPath) {
                lua_newtable(L);
                for (size_t i = 0; i < t.points.size(); i++) { push_point(L, t.points[i]); lua_rawseti(L, -2, (int)i + 1); }
                closed(L);
                lua_rawsetfield(L, -2, "points");
            }
            closed(L);
            lua_rawseti(L, -2, ++n);
        }
        closed(L);
        lua_rawsetfield(L, -2, item.id.c_str());
    }
    closed(L);
}
}  // namespace

// A script with a process of its own is sent the map, whole, before it is told of it: what it is sent and what happens
// come to it in one line, one after the other, so it has the places of this take-off as it starts.
// (A program is not told of maps yet: its bridge has no content.)
void ScriptGame::set_map(double t, const ar::GameMap& g, ar::MapPlace place, const Vec3& from_home, bool taking_off) try {
    Impl& d = *d_;
    if (!d.loaded || vm_.stopped() || !pkg_->m.map(g.id)) return;
    const auto file = std::static_pointer_cast<const MapFile>(g.map);
    const bool here = file && place != ar::MapPlace::kElsewhere && place != ar::MapPlace::kNoGps;
    if (t >= 0 && std::isfinite(t)) d.set_now(t);
    d.frame();
    d.open(d.content_ref);
    if (here) {
        MapFile m = *file;
        settle(&m, from_home.y, from_home.x, indoor_);
        // (its places are where drone.pos and scene.add have theirs. For the older way they are from the take-off, which its world.add adds.)
        if (d.host)
            for (MapThing& th : m.things) {
                const auto on = [&](MapPoint* p) { p->x += d.zero.y; p->y += d.zero.x; p->z -= d.zero.z; };
                on(&th.at);
                th.top -= d.zero.z;
                for (MapPoint& p : th.points) on(&p);
            }
        push_map(d.L, m);
    } else lua_pushnil(d.L);
    if (d.host) {
        std::string line = "F content." + g.id + "=";
        Wire::write(d.L, -1, nullptr, &line);
        d.proc.send(line);
    }
    lua_rawsetfield(d.L, -2, g.id.c_str());
    d.shut();
    d.log(!file ? fmt("content.%s: no map", g.id.c_str()) : here ? fmt("content.%s: \"%s\", %d things", g.id.c_str(), file->name.c_str(), (int)file->things.size())
                : fmt("content.%s: \"%s\" is not for here", g.id.c_str(), file->name.c_str()));
    if (taking_off) {   // (start() comes next, and reads it)
        if (file && !here) {
            flash(t, false, place == ar::MapPlace::kNoGps ? "THE MAP NEEDS A GPS" : "THE MAP IS FOR ANOTHER PLACE");
            flash_for(5);
        }
        return;
    }
    lua_pushstring(d.L, g.id.c_str());
    d.event(Impl::kContentChanged, 1);
} catch (const std::exception&) {
    d_->fell();
}

bool ScriptGame::wants_place() const { return d_->host && !vm_.stopped(); }

bool ScriptGame::takes_trigger() const { return d_->claimed && !vm_.stopped(); }

void ScriptGame::set_button(double t, bool there) try {
    if (no_button_ == !there) return;
    Game::set_button(t, there);
    Impl& d = *d_;
    if (!d.loaded || vm_.stopped()) return;
    d.set_flag(d.button_ref, "missing", !there);
    if (t >= 0 && std::isfinite(t)) d.set_now(t);
    d.frame();
    d.event(Impl::kSettingsChanged, 0);
} catch (const std::exception&) {
    d_->fell();
}

ar::Keeps* ScriptGame::keeps() {
    for (int slot : d_->order)
        if (d_->things[slot].more)
            if (ar::Keeps* k = d_->things[slot].more->keeps()) return k;
    return nullptr;
}

void ScriptGame::set_place(double t, int id, const Vec3& at) try {
    Impl& d = *d_;
    if (!d.host || !d.loaded || vm_.stopped() || id <= 0) return;
    d.place_id = id;
    d.place_at = at;
    if (t >= 0 && std::isfinite(t)) d.set_now(t);
    d.frame();
    d.open(d.field_ref);
    lua_pushinteger(d.L, id); lua_rawsetfield(d.L, -2, "place");
    push_place(d.L, at); lua_rawsetfield(d.L, -2, "place_at");
    d.shut();
    d.event(Impl::kFieldChanged, 0);
} catch (const std::exception&) {
    d_->fell();
}

// What a script can read of the quad and the field is there in its start() too.
void ScriptGame::lifts(const Step& s, const Field& f) try {
    Impl& d = *d_;
    if (!d.loaded || vm_.stopped()) return;
    d.far = f.far(s.b);
    d.run_t0 = s.t;
    d.facts(s, f);
} catch (const std::exception&) {
    d_->fell();
}

void ScriptGame::keep_log(bool on, int most) {
    logging_ = on;
    most_log_ = most;
    if (!on) return;
    for (const std::string& s : d_->early) d_->log(s);
    d_->early.clear();
}

std::vector<std::string> ScriptGame::unplaced(double secs) const {
    std::vector<std::string> out;
    for (int slot : d_->order) {
        const Thing& t = d_->things[slot];
        if (t.more || t.up || d_->now_ - t.asked < secs) continue;
        out.push_back(fmt("ring #%d was asked for at %.1f s and never placed", slot + 1, t.asked) + (t.place.kind == Place::kAt ? ": its \"at\" is outside of the field, or there is no room there" : ": no room for it was found"));
    }
    return out;
}

bool ScriptGame::listens(const std::string& event) const {
    for (int i = 0; i < Impl::kHandlers; i++)
        if (event == Impl::kHandlerNames[i]) return d_->handler[i] != 0 && (!d_->host || d_->listens.count(event));
    const auto it = d_->more_handler.find(event);
    if (d_->host && !d_->listens.count(event)) return false;
    return it != d_->more_handler.end() && it->second != 0;
}

void ScriptGame::set_home(const Vec3& at) { d_->zero = at; }

void ScriptGame::set_palette(const ar::Palette& p) try {
    Impl& d = *d_;
    const auto same = [](const Rgb& a, const Rgb& b) { return a.r == b.r && a.g == b.g && a.b == b.b; };
    if (!d.host || !d.loaded || vm_.stopped() || (same(p.next, d.pal.next) && same(p.after, d.pal.after) && same(p.other, d.pal.other) && same(p.text, d.pal.text) && same(p.ground, d.pal.ground))) return;
    d.pal = p;
    d.tell_colours();
} catch (const std::exception&) {
    d_->fell();
}

bool ScriptGame::wants_ground() const { return d_->host && !vm_.stopped() && d_->listens.count("ground"); }

bool ScriptGame::own_course() const { return d_->own_course && draws_course(); }
bool ScriptGame::draws_course() const { return d_->host && !vm_.stopped() && !d_->loading && on_course(); }

void ScriptGame::ground(const Step& s, const Field& f) try {
    Impl& d = *d_;
    if (!d.loaded || vm_.stopped() || !wants_ground()) return;
    d.now_ = d.ground_t = s.t;
    d.step_ = &s;
    d.field_ = &f;
    d.far = false;
    if (d.course_t != s.t) d.frame();
    d.facts(s, f, false);
    lua_pushnumber(d.L, s.t - s.t0);
    d.event(Impl::kGround, 1);
    vm_.note_frame();
    if (d.scene && !vm_.stopped()) d.scene->take(s.t);
    d.step_ = nullptr;
    d.field_ = nullptr;
} catch (const std::exception&) {
    d_->fell();
}

void ScriptGame::begin(double t) try {
    Impl& d = *d_;
    d.clear();
    if (d.scene) d.scene->clear();
    d.quiet(0, 0.15f);
    d.bursts.clear();
    pass_t_ = -1e9;
    d.far = false;
    d.run_t0 = t;
    d.bar = -1;
    d.sub_important = d.sub_warn = false;
    if (!d.loaded || vm_.stopped()) return;
    d.set_now(t);
    d.set_field(d.time_ref, "run", 0);
    d.frame();
    if (d.host) d.show_best();                         // (what was kept from other flights)
    d.log("start");
    if (!d.loading) d.changed_late.clear();
    d.event(Impl::kStart, 0);
    vm_.note_frame();
} catch (const std::exception&) {
    d_->fell();
}

void ScriptGame::end(double t) try {
    Impl& d = *d_;
    if (d.loaded && !vm_.stopped()) {
        d.set_now(t);
        d.frame();
        d.quiet(0, 1.5f);   // (what the script begins now is heard to its end)
        d.log("land");
        d.event(Impl::kLand, 0);
        vm_.note_frame();
    }
    if (d.scene) d.scene->clear();
    // (what stays up over a landing stays; the rest goes)
    const std::vector<int> slots = d.order;
    for (int slot : slots)
        if (!(d.things[slot].more && d.things[slot].more->stays())) d.release(slot);
    d.bar_slot = -1;
} catch (const std::exception&) {
    d_->fell();
}

void ScriptGame::restart(double t) try {
    Impl& d = *d_;
    d.wave_was = wave_;
    d.down = true;
    Game::restart(t);
    d.down = false;
    if (!d.loaded || vm_.stopped()) return;
    d.frame();
    d.event(Impl::kRestart, 0);
} catch (const std::exception&) {
    d_->fell();
}

void ScriptGame::again(double t) try {
    Game::again(t);
    Impl& d = *d_;
    if (!d.loaded || vm_.stopped()) return;
    d.frame();
    d.event(Impl::kAgain, 0);
} catch (const std::exception&) {
    d_->fell();
}

void ScriptGame::moved(double t, const Field& f) try {
    Impl& d = *d_;
    d.moves_++;
    Game::moved(t, f);
    if (!d.loaded || vm_.stopped()) return;
    d.frame();
    // (Coin Run: the new field is known in field_changed - to the script what does not need the
    // quad, and to the kinds all of it: KindHost::field())
    d.open(d.field_ref);
    lua_pushboolean(d.L, f.room.on); lua_rawsetfield(d.L, -2, "indoor");
    lua_pushboolean(d.L, f.bounded()); lua_rawsetfield(d.L, -2, "bounded");
    lua_pushnumber(d.L, f.low); lua_rawsetfield(d.L, -2, "floor");
    lua_pushnumber(d.L, f.top()); lua_rawsetfield(d.L, -2, "top");
    lua_pushnumber(d.L, f.radius); lua_rawsetfield(d.L, -2, "radius");
    d.shut();
    if (d.host) {
        d.last_field = f;
        d.have_field = true;
        d.tell_area(f);
    }
    const Field* const before = d.field_;
    d.field_ = &f;
    d.event(Impl::kFieldChanged, 0);
    d.field_ = before;
} catch (const std::exception&) {
    d_->fell();
}

void ScriptGame::trick(double t, const motion::Trick& tr) try {
    Impl& d = *d_;
    if (!d.loaded || vm_.stopped() || !flying_) return;
    d.set_now(t);
    d.frame();
    {
        const std::vector<int> slots = d.order;
        for (int slot : slots) {
            const std::shared_ptr<Kind> more = d.things[slot].used ? d.things[slot].more : nullptr;
            if (more && !vm_.stopped()) more->trick(d, slot, t, tr);
        }
    }
    if (!d.handler[Impl::kTrick] || vm_.stopped()) return;
    lua_State* L = d.L;
    lua_newtable(L);
    static const char* const kKinds[] = { "flip", "roll", "yaw_spin", "inverted_yaw_spin", "power_loop", "barrel_roll", "trippy_spin",
                                          "split_s", "half_matty", "immelmann", "orbit", "side_flip" };
    const size_t kind = (size_t)tr.kind;
    lua_pushstring(L, kind < sizeof(kKinds) / sizeof(kKinds[0]) ? kKinds[kind] : "other"); lua_setfield(L, -2, "kind");
    lua_pushstring(L, tr.name); lua_setfield(L, -2, "name");
    lua_pushinteger(L, tr.points); lua_setfield(L, -2, "points");
    lua_pushinteger(L, tr.turns); lua_setfield(L, -2, "turns");
    lua_pushinteger(L, tr.dir); lua_setfield(L, -2, "dir");
    lua_pushnumber(L, tr.secs); lua_setfield(L, -2, "secs");
    d.event(Impl::kTrick, 1);
} catch (const std::exception&) {
    d_->fell();
}

void ScriptGame::fly(const Step& s, const Field& f) try {
    Impl& d = *d_;
    if (!d.loaded || vm_.stopped()) return;
    lua_State* L = d.L;
    d.now_ = s.t;
    d.step_ = &s;
    d.field_ = &f;
    d.far = f.far(s.b);
    d.pace_ += (std::hypot(s.v.x, s.v.y) - d.pace_) * std::min(1.0, (s.t - s.t0) / 3);
    if (d.course_t != s.t) d.frame();
    d.facts(s, f);
    if (d.started_late && !d.loading) {   // (it was still being read as the quad took off)
        d.started_late = false;
        d.changed_late.clear();   // (its start reads them)
        d.run_t0 = s.t;
        if (d.host) d.show_best();                         // (what was kept from other flights)
        d.log("start");
        d.event(Impl::kStart, 0);
    }
    // The pilot's button is the mod's: held for long all the same, it takes the mod's things away.
    if (d.host && d.claimed) {
        if (!firing()) d.held_since = -1;
        else if (d.held_since < 0) d.held_since = s.t;
        else if (d.held_since < 1e17 && s.t - d.held_since > Impl::kHoldS) { d.held_since = 1e18; hide_things(s.t); }
    }
    // Its rules first; then what happened to its things, each told as it is found; then what
    // waits for a place; and last, what it has to say.
    lua_pushnumber(L, s.t - s.t0);
    d.event(Impl::kUpdate, 1);
    // What was flown through, and what ran out.
    for (size_t i = 0; i < d.order.size() && !vm_.stopped(); i++) {
        const int slot = d.order[i];
        Thing& t = d.things[slot];
        if (!t.up || t.more) continue;
        t.dist = ar::norm(t.hoop.c - s.b);
        double at = 0;
        const Vec3 n = normal(t.hoop);
        const bool hit = t.sense && (!t.one_way || ar::dot(s.b - s.a, n) > 0) && ar::through(t.hoop.c, n, t.hoop.r + margin(), s.a, s.b, &at);
        if (!hit && !(s.t > t.until)) continue;
        if (hit) {
            pass_t_ = s.t0 + (s.t - s.t0) * at;
            d.burst(t, pass_t_);
        }
        d.log(fmt("%s #%d", hit ? "pass" : "expire", slot + 1));
        d.push_thing(slot);
        t.up = false;
        if (logging_) counts_[hit ? "pass" : "expire"]++;
        const uint32_t gen = t.gen;   // (the event may take it away and add another, which gets its place: that one stays)
        d.event(hit ? Impl::kPass : Impl::kExpire, 1);
        if (d.things[slot].used && d.things[slot].gen == gen && !d.things[slot].up) d.release(slot);
        i = (size_t)-1;   // (the list is another now: from its start, what is still up)
    }
    {   // (the kinds that watch themselves: one event each a picture, at the most)
        const std::vector<int> slots = d.order;
        for (int slot : slots) {
            const std::shared_ptr<Kind> more = d.things[slot].used ? d.things[slot].more : nullptr;
            if (more && !vm_.stopped()) more->sense(d, slot, s, f);
        }
    }
    // What waits for a place.
    for (size_t i = 0; i < d.order.size() && !vm_.stopped(); i++) {
        const int slot = d.order[i];
        Thing& t = d.things[slot];
        if (t.up || t.more || d.far || s.t < t.try_at) continue;
        if (!d.put(t, s, f)) {
            t.try_at = s.t + (no_room_ ? kLookS : 0.5);
            continue;
        }
        d.log(fmt("placed #%d %.0f m away, %.0f m up", slot + 1, t.dist, -t.hoop.c.z));
        d.push_thing(slot);
        d.event(Impl::kPlaced, 1);
    }
    d.event(Impl::kShow, 0);
    vm_.note_frame();
    if (d.scene && !vm_.stopped()) d.scene->take(s.t);
    if (d.scene && d.scene->left_out() && !d.told_too_much && run_.author) d.tell_left_out();
    d.step_ = nullptr;
    d.field_ = nullptr;
    if (d.too_much && !d.told_too_much) {
        d.told_too_much = true;
        std::fprintf(stderr, "armod: %s: too much to draw in one picture: what it put up last is left out\n", pkg_->m.id.c_str());
        d.log("TOO MUCH TO DRAW in one picture: what was put up last is left out");
    }
} catch (const std::exception&) {
    d_->fell();
}

void ScriptGame::say(double t, ar::GameText* o) const {
    d_->idle_at(t);
    const Impl& d = *d_;
    const Manifest& m = pkg_->m;
    if (vm_.stopped()) {
        std::snprintf(o->title, sizeof(o->title), "MOD STOPPED");
        // A script's own error in its own words, with its file and line: whoever flies it is often who wrote it.
        if (d.host && vm_.why() == Vm::kError) std::snprintf(o->sub, sizeof(o->sub), "%s", vm_.why_text().c_str());
        else std::snprintf(o->sub, sizeof(o->sub), "%s: %s", m.name.c_str(), vm_.why_words());
        o->warn = true;
        return;
    }
    if (d.loading) {
        std::snprintf(o->title, sizeof(o->title), "%s", m.name.c_str());
        std::snprintf(o->sub, sizeof(o->sub), "LOADING");
        return;
    }
    if (!flying_ && !summing(t)) {
        if (d.has_ready) {
            std::snprintf(o->title, sizeof(o->title), "%s", d.ready_title.c_str());
            std::snprintf(o->sub, sizeof(o->sub), "%s", d.ready_sub.c_str());
            o->warn = d.ready_warn;
            return;
        }
        std::snprintf(o->title, sizeof(o->title), "%s", m.name.c_str());
        // Before the flight: what to do first, then how it is played ("how"), a line every 4 s.
        const int lines = 1 + (int)m.how.size(), at = lines > 1 && t > 0 ? (int)std::fmod(t / 4, lines) : 0;
        std::snprintf(o->sub, sizeof(o->sub), "%s", at ? m.how[(size_t)at - 1].c_str() : m.ready.empty() ? "TAKE OFF" : m.ready.c_str());
        return;
    }
    std::snprintf(o->title, sizeof(o->title), "%s", d.title.c_str());
    if (!flying_) {
        std::snprintf(o->sub, sizeof(o->sub), "%s", d.sub.c_str());
        o->warn = d.sub_warn_down;
        return;
    }
    // The engine's own warning (too far out, no room) has the second line - but not while a ring
    // of the mod's is up to fly to, nor over a line the mod calls important.
    bool target = false;
    for (int s : d.order) target = target || (d.things[s].up && d.things[s].target);
    Vec3 one;
    if (d.scene) target = target || d.scene->targets(&one, 1) > 0;
    if (target || d.sub_important || !say_place(d.far, o)) {
        std::snprintf(o->sub, sizeof(o->sub), "%s", d.sub.c_str());
        o->warn = d.sub_warn;
    }
    if (d.bar_slot >= 0) {
        const Thing& b = d.things[d.bar_slot];
        if (b.used && b.up && b.gen == d.bar_gen && b.until < 1e17) o->bar = (float)std::min(1.0, std::max(0.0, (b.until - t) / (b.until - b.since)));
    } else if (d.bar >= 0) o->bar = d.bar;
}

void ScriptGame::draw(double t, const Pen& pen, const ar::SceneState& st) const {
    const Impl& d = *d_;
    d_->idle_at(t);
    if (vm_.stopped()) return;
    const bool shown = flying_ || std::fabs(t - d.ground_t) < 0.5;
    if (d.scene) d.scene->draw(t, pen, shown);
    if (d.scene && shown) {
        Vec3 to[1];
        const int n = d.scene->hidden() ? 0 : d.scene->targets(to, 1, true);
        if (n && !pen.sees(to[0], 40)) pen.arrow(pen.to_camera(to[0]), colour(kNext, st), st.pal.ground, 70, 40);
    }
    for (const Burst& b : d.bursts) {
        const double since = t - b.t;
        if (since >= 0 && since < 0.6) ar::draw_hoop(pen, b.h, colour(b.role, st), 1, b.pane, (float)(1 - since / 0.6), true, t, st, thin());
    }
    const int before = pen.mesh()->vertices();
    for (int slot : d.order) {
        const Thing& th = d.things[slot];
        if (!th.up) continue;
        if (pen.mesh()->vertices() - before > kMostDrawn) break;
        if (th.more) { th.more->draw(d, t, pen, st); continue; }
        Hoop h = th.hoop;
        if (th.pop) h.r *= std::min(1.0, std::max(0.05, (t - th.since) / 0.25));   // popping up
        const Rgb c = th.until < 1e17 && th.until - t < th.warn_s ? ar::kWarn : colour(th.role, st);
        ar::draw_hoop(pen, h, c, th.light, th.pane, 0, th.rim, t, st, thin());
        if (th.target && !pen.sees(th.hoop.c, 40)) pen.arrow(pen.to_camera(th.hoop.c), c, st.pal.ground, 70, 40);
    }
    if (pen.mesh()->vertices() - before > kMostDrawn) d.too_much = true;
    if (d.streaks > 0 && !wave_.waiting()) ar::draw_streaks(wave_.pen(pen, t, st), (t - pass_t_) * d.streaks, st);
}

void ScriptGame::labels(double t, const Pen& pen, const ar::SceneState& st, ar::Scene* out) const {
    const Impl& d = *d_;
    if (vm_.stopped()) return;
    if (d.scene && (flying_ || std::fabs(t - d.ground_t) < 0.5)) d.scene->labels(t, pen, out);
    for (int slot : d.order)
        if (d.things[slot].up && d.things[slot].more) d.things[slot].more->labels(d, t, pen, st, out);
}

int ScriptGame::targets(Vec3* out, int max) const {
    const Impl& d = *d_;
    int n = 0;
    for (int slot : d.order) {
        const Thing& t = d.things[slot];
        if (t.more) n += t.more->targets(out + n, max - n);
        else if (t.up && t.target && n < max) out[n++] = t.hoop.c;
    }
    if (d.scene && !d.scene->hidden() && !vm_.stopped()) n += d.scene->targets(out + n, max - n);
    return n;
}

std::map<std::string, int> ScriptGame::offers() const { return d_->offers_; }

bool ScriptGame::on_course() const { return pkg_->m.wants("courses"); }
bool ScriptGame::speaks(double t) const { return vm_.stopped() || ((flying_ || summing(t)) && !d_->title.empty()); }
ar::CourseMates ScriptGame::mates() const { return vm_.stopped() ? ar::CourseMates() : d_->mates; }

// Before the picture's own rules (fly), and with the quad on the ground too: the gates are there, and count.
void ScriptGame::course(double t, const ar::CourseNow& now, const std::vector<ar::CourseEvent>& events) try {
    Impl& d = *d_;
    if (!d.loaded || vm_.stopped()) return;
    d.set_now(t);
    d.frame();
    d.course_t = t;
    d.course_facts(now);
    lua_State* L = d.L;
    for (const ar::CourseEvent& e : events) {
        if (vm_.stopped()) return;
        switch (e.kind) {
        case ar::CourseEvent::kGate:
            d.log(fmt("gate %d", e.gate));
            lua_pushinteger(L, e.gate);
            d.event(Impl::kGate, 1);
            break;
        case ar::CourseEvent::kLap:
            d.log(fmt("lap %.2f%s", e.lap_s, e.best ? ", the best" : ""));
            lua_createtable(L, 0, 3);
            lua_pushnumber(L, e.lap_s); lua_setfield(L, -2, "time");
            lua_pushboolean(L, e.best); lua_setfield(L, -2, "best");
            if (e.before_s > 0) { lua_pushnumber(L, e.before_s); lua_setfield(L, -2, "before"); }
            d.event(Impl::kLap, 1);
            break;
        case ar::CourseEvent::kLapStart:
            d.log("lap_start");
            lua_pushboolean(L, e.best);
            d.event(Impl::kLapStart, 1);
            break;
        }
        if (logging_) counts_[Impl::kHandlerNames[e.kind == ar::CourseEvent::kGate ? Impl::kGate : e.kind == ar::CourseEvent::kLap ? Impl::kLap : Impl::kLapStart]]++;
    }
    vm_.note_frame();
} catch (const std::exception&) {
    d_->fell();
}

std::string ScriptGame::best_text() const {
    const Impl& d = *d_;
    const Manifest::Best& b = pkg_->m.best;
    if (!d.best_words.empty()) return d.best_words;
    if (!d.have_best) return std::string();
    if (b.kind == "time") return d.best > 0 ? ar::format_time(d.best) : std::string();
    if (d.best == 0) return std::string();
    const long v = std::lround(d.best);
    return std::to_string(v) + (b.unit.empty() ? "" : " " + (v == 1 && !b.one.empty() ? b.one : b.unit));
}

}  // namespace armod
