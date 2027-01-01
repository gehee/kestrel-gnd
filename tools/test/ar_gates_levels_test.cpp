// The courses AR Gates makes (mods2/ar-gates/maker.luau, elements.luau), by themselves: many numbers of each level, on
// open ground and in play areas. What each must keep to is measured here again, from the way and the gates it gives, and
// a made-up quad - so much thrust and no more, a little late - flies each of them round and over the line again.
//
//     ar_gates_levels_test                 all of it
//     ar_gates_levels_test level 2         MEDIUM alone
//     ar_gates_levels_test bake            writes mods2/ar-gates/open.luau anew: after any change of the maker or the elements
//     ar_gates_levels_test show N          and course N of each level as lines of text, for tools/gates_course_picture.py
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "lua.h"
#include "luacode.h"
#include "lualib.h"

namespace {

int g_failed = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #c); g_failed++; } } while (0)

struct V { double x = 0, y = 0, z = 0; };
V operator+(V a, V b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
V operator-(V a, V b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
V operator*(V a, double k) { return { a.x * k, a.y * k, a.z * k }; }
double dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
double len(V a) { return std::sqrt(dot(a, a)); }

struct Gate { V pos, on; double size = 0, s = 0, facing = 0, pitch = 0; int of = 0, twin = 0; };
struct Track { std::vector<V> p; std::vector<double> s; std::vector<Gate> gates; std::vector<std::string> names; std::vector<double> low; double lng = 0; };

// ---- the two scripts, with nothing of the goggles

int require(lua_State* L) {
    const std::string name = luaL_checkstring(L, 1);
    lua_getfield(L, LUA_REGISTRYINDEX, ("mod:" + name).c_str());
    if (!lua_isnil(L, -1)) return 1;
    std::ifstream in(std::string(ARMOD_MODS_DIR) + "/ar-gates/" + name + ".luau");
    std::stringstream text;
    text << in.rdbuf();
    size_t n = 0;
    const std::string src = text.str();
    char* code = luau_compile(src.data(), src.size(), nullptr, &n);
    lua_State* T = lua_newthread(lua_mainthread(L));
    const int bad = luau_load(T, ("=" + name).c_str(), code, n, 0) || lua_resume(T, nullptr, 0);
    free(code);
    if (bad) luaL_error(L, "%s", lua_tostring(T, -1));
    lua_xmove(T, L, 1);
    lua_pushvalue(L, -1);
    lua_setfield(L, LUA_REGISTRYINDEX, ("mod:" + name).c_str());
    return 1;
}

V vec(lua_State* L, int i) { const float* v = lua_tovector(L, i); return v ? V{ v[0], v[1], v[2] } : V(); }
double num(lua_State* L, const char* k) { lua_getfield(L, -1, k); const double v = lua_tonumber(L, -1); lua_pop(L, 1); return v; }

struct Maker {
    lua_State* L = luaL_newstate();
    int maker = 0;
    int steps = 0;
    double ms = 0, worst = 0;                              // of this machine: to compare, not to hold it to
    Maker() {
        luaL_openlibs(L);
        lua_pushcfunction(L, require, "require");
        lua_setglobal(L, "require");
        lua_pushcfunction(L, require, "require");
        lua_pushstring(L, "maker");
        if (lua_pcall(L, 1, 1, 0)) { std::printf("%s\n", lua_tostring(L, -1)); std::exit(1); }
        maker = lua_ref(L, -1);
        lua_pop(L, 1);
    }
    ~Maker() { lua_close(L); }
    void call(int args, int results) { if (lua_pcall(L, args, results, 0)) { std::printf("%s\n", lua_tostring(L, -1)); std::exit(1); } }
    // maker.build and its elements are on the stack: the course of them.
    void built(int level, Track* out) {
        lua_pushinteger(L, level);
        call(2, 1);
        out->lng = num(L, "long");
        auto list = [&](const char* k, auto each) {
            lua_getfield(L, -1, k);
            const int n = lua_objlen(L, -1);
            for (int i = 1; i <= n; i++) { lua_rawgeti(L, -1, i); each(); lua_pop(L, 1); }
            lua_pop(L, 1);
        };
        list("p", [&] { out->p.push_back(vec(L, -1)); });
        list("s", [&] { out->s.push_back(lua_tonumber(L, -1)); });
        list("names", [&] { out->names.push_back(lua_tostring(L, -1)); });
        list("low", [&] { out->low.push_back(lua_tonumber(L, -1)); });
        list("gates", [&] {
            Gate g;
            lua_getfield(L, -1, "pos"); g.pos = vec(L, -1); lua_pop(L, 1);
            lua_getfield(L, -1, "on"); g.on = vec(L, -1); lua_pop(L, 1);
            g.size = num(L, "size"); g.s = num(L, "s"); g.of = (int)num(L, "of"); g.twin = (int)num(L, "twin"); g.facing = num(L, "facing"); g.pitch = num(L, "pitch");
            out->gates.push_back(g);
        });
        lua_pop(L, 1);
    }
    // One of the ready made ones (mods2/ar-gates/open.luau).
    bool ready(int level, int number, Track* out) {
        lua_getglobal(L, "require");
        lua_pushstring(L, "open");
        call(1, 1);
        lua_getfield(L, -1, "get");
        lua_pushinteger(L, level);
        lua_pushinteger(L, number);
        call(2, 2);
        lua_pop(L, 1);
        lua_remove(L, -2);
        const bool ok = lua_istable(L, -1);
        *out = Track();
        lua_getref(L, maker);
        if (ok) { lua_getfield(L, -1, "build"); lua_pushvalue(L, -3); built(level, out); }
        lua_pop(L, 2);
        return ok;
    }
    // The course as it is kept: a line of its elements, and how high it goes.
    std::string line(int level) {
        lua_getref(L, maker);
        lua_getfield(L, -1, "made");
        std::string all;
        for (int i = 1; i <= lua_objlen(L, -1); i++) {
            lua_rawgeti(L, -1, i);
            lua_getfield(L, -1, "kind");
            char b[200];
            const std::string kind = lua_tostring(L, -1);
            lua_pop(L, 1);
            std::snprintf(b, sizeof(b), "%s%s %g %.5f %.3f %.3f %.5f %.3f", i > 1 ? ";" : "", kind.c_str(), num(L, "side"), num(L, "a"), num(L, "x"), num(L, "y"), num(L, "h"), num(L, "z"));
            all += b;
            lua_pop(L, 1);
        }
        lua_pop(L, 2);
        return all;
    }
    bool make(int level, int number, const std::vector<V>& corners, V home, double floor, double top, Track* out, int tries = 0) {
        lua_getref(L, maker);
        lua_getfield(L, -1, "begin");
        lua_createtable(L, 0, 6);
        lua_pushinteger(L, level); lua_setfield(L, -2, "level");
        lua_pushinteger(L, number); lua_setfield(L, -2, "number");
        lua_createtable(L, (int)corners.size(), 0);
        for (size_t i = 0; i < corners.size(); i++) { lua_pushvector(L, (float)corners[i].x, (float)corners[i].y, 0); lua_rawseti(L, -2, (int)i + 1); }
        lua_setfield(L, -2, "corners");
        lua_pushvector(L, (float)home.x, (float)home.y, 0); lua_setfield(L, -2, "home");
        lua_pushnumber(L, floor); lua_setfield(L, -2, "floor");
        lua_pushnumber(L, top); lua_setfield(L, -2, "top");
        if (tries) { lua_pushinteger(L, tries); lua_setfield(L, -2, "tries"); }
        call(1, 0);
        bool done = false, ok = false;
        for (steps = 0; !done; steps++) {                  // (ten in a picture, as the game does)
            const auto t0 = std::chrono::steady_clock::now();
            lua_getfield(L, -1, "step");
            lua_pushinteger(L, 10);
            call(1, 0);
            const double d = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            ms += d;
            worst = std::max(worst, d);
            lua_getfield(L, -1, "done"); done = lua_toboolean(L, -1); lua_pop(L, 1);
        }
        lua_getfield(L, -1, "ok"); ok = lua_toboolean(L, -1); lua_pop(L, 1);
        *out = Track();
        if (ok) {
            lua_getfield(L, -1, "build");
            lua_getfield(L, -2, "made");
            built(level, out);
        }
        lua_pop(L, 1);
        return ok;
    }
};

double room(const std::vector<V>& c, V p) {
    double near = 1e9;
    bool in = false;
    for (size_t i = 0, j = c.size() - 1; i < c.size(); j = i++) {
        const V a = c[j], b = c[i], d = { b.x - a.x, b.y - a.y, 0 }, q = { p.x - a.x, p.y - a.y, 0 };
        const double f = std::min(1.0, std::max(0.0, dot(q, d) / dot(d, d)));
        near = std::min(near, len(q - d * f));
        if ((b.y > p.y) != (a.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) in = !in;
    }
    return in ? near : -near;
}

V along(const Track& t, double s) {
    s = std::fmod(s + 10 * t.lng, t.lng);
    size_t i = (size_t)(std::upper_bound(t.s.begin(), t.s.end(), s) - t.s.begin());
    if (i >= t.s.size()) return t.p[0] + (t.p.back() - t.p[0]) * ((t.lng - s) / std::max(1e-6, t.lng - t.s.back()));
    if (i == 0) i = 1;
    return t.p[i - 1] + (t.p[i] - t.p[i - 1]) * ((s - t.s[i - 1]) / (t.s[i] - t.s[i - 1]));
}

struct Seen { double off = 0, low = 1e9, lap = 0, room = 1e9; bool all = false; };

// Twice round at so many m/s, by the way it is shown: the thrust it has is so many times its weight, it answers a
// little late, and the air holds it back. Every gate in its order and from its front.
Seen fly(const Track& t, double speed, const std::vector<V>& corners) {
    Seen o;
    const double dt = 0.01, g = 9.81, most = 5 * g, lag = 0.07;
    V p = along(t, 0), v = (along(t, 1) - p) * speed, a;
    double s = 0, time = 0, line = -1;
    size_t next = 0;
    int laps = 0;
    while (time < 400 && laps < 2) {
        // Where it is on the way, looked for from where it was.
        double best = 1e9, at = s;
        for (double q = s - 1; q < s + 3; q += 0.25) { const double d = len(along(t, q) - p); if (d < best) { best = d; at = q; } }
        s = at;
        o.off = std::max(o.off, best);
        const V to = along(t, s + std::max(2.5, speed * 0.3)), on = to - p;
        V want = (on * (speed / std::max(0.1, len(on))) - v) * 6 + v * (0.012 * len(v)) + V{ 0, 0, g };   // thrust: what turns it, and holds it up
        const double l = len(want);
        if (l > most) want = want * (most / l);
        a = a + (want - a) * (dt / lag);
        const V was = p;
        v = v + (a - v * (0.012 * len(v)) - V{ 0, 0, g }) * dt;
        p = p + v * dt;
        time += dt;
        o.low = std::min(o.low, p.z);
        o.room = std::min(o.room, room(corners, p));
        const Gate& e = t.gates[next];
        const double da = dot(was - e.pos, e.on), db = dot(p - e.pos, e.on);
        if (da < 0 && db >= 0 && len(was + (p - was) * (da / (da - db)) - e.pos) < e.size / 2) {
            if (next == 0) {
                if (line >= 0) { o.lap = time - line; laps++; }
                line = time;
            }
            next = (next + 1) % t.gates.size();
        }
    }
    o.all = laps == 2;
    return o;
}

// Open ground, as the game has it (levels.luau): the pilot stands at 0, 0.
const std::vector<V> kOpen = { { -75, 12 }, { 75, 12 }, { 75, 70 }, { 45, 100 }, { -45, 100 }, { -75, 70 } };
constexpr int kTries = 40;                                  // the ready made ones: nobody waits for them
// What each level is there for, in every one of the ready made ones (one in 50 may do without), and what comes with it in some.
const std::vector<std::string> kMust[3] = { { "WIDE TURN", "STEP UP", "STEP DOWN" }, { "SLALOM", "HAIRPIN", "CLIMB", "DIVE" }, { "POWER LOOP", "SPLIT-S", "DIVE GATE" } };
const std::vector<std::string> kSome[3] = { {}, { "TURN" }, { "LADDER", "SLALOM", "HAIRPIN" } };
struct Place { const char* name; std::vector<V> corners; V home; double top; int numbers; double made; bool ready = false; };   // made: the share of numbers that must give a course

}  // namespace

int main(int argc, char** argv) {
    Maker m;
    if (argc > 2 && !std::strcmp(argv[1], "show")) {
        for (int level = 1; level <= 3; level++) {
            Track t;
            const std::vector<V> f = kOpen;
            if (!m.make(level, std::atoi(argv[2]), f, {}, 3, 60, &t)) continue;
            std::printf("course %d %s %.0f\n", level, argv[2], t.lng);
            for (const V& c : f) std::printf("corner %.2f %.2f\n", c.x, c.y);
            for (const V& p : t.p) std::printf("p %.2f %.2f %.2f\n", p.x, p.y, p.z);
            for (const Gate& g : t.gates) std::printf("gate %.2f %.2f %.2f %.1f %.1f %.1f %d %d\n", g.pos.x, g.pos.y, g.pos.z, g.facing, g.pitch, g.size, g.of, g.twin);
            for (const std::string& n : t.names) std::printf("name %s\n", n.c_str());
        }
        return 0;
    }
    if (argc > 1 && !std::strcmp(argv[1], "bake")) {
        std::printf("-- The courses for open ground, ready made: what maker.luau makes of OPEN (levels.luau) for each level and number.\n"
                    "-- Written by `ar_gates_levels_test bake > mods2/ar-gates/open.luau`; not by hand.\n"
                    "-- Of each: how high it goes, metres, then its elements: kind side a x y h z.\nlocal ALL = {\n");
        for (int level = 1; level <= 3; level++) {
            if (argc > 2 && std::atoi(argv[2]) != level) continue;
            std::printf("    {\n");
            for (int n = 1; n <= 50; n++) {
                Track t;
                if (!m.make(level, n, kOpen, {}, 3, 60, &t, kTries)) return 1;
                double high = 0;
                for (const Gate& g : t.gates) high = std::max(high, g.pos.z + g.size / 2);
                for (const V& p : t.p) high = std::max(high, p.z);
                std::printf("        \"%.1f|%s\",\n", high + 0.1, m.line(level).c_str());
            }
            std::printf("    },\n");
        }
        std::printf("}\n\nlocal open = {}\n\n-- Its elements, and how high it goes. nil: there is none.\nfunction open.get(level, number)\n"
                    "    local text = ALL[level] and ALL[level][number]\n    if not text then return nil end\n"
                    "    local high, all = table.unpack(string.split(text, \"|\"))\n    local made = {}\n"
                    "    for i, one in string.split(all, \";\") do\n        local w = string.split(one, \" \")\n        local n = {}\n"
                    "        for k = 2, 7 do n[k] = tonumber(w[k]) :: number end\n"
                    "        made[i] = { kind = w[1], side = n[2], a = n[3], x = n[4], y = n[5], h = n[6], z = n[7] }\n    end\n"
                    "    return made, tonumber(high)\nend\n\nreturn open\n");
        return 0;
    }
    const Place places[] = {
        { "open, ready made", kOpen, {}, 60, 50, 1, true },
        { "open ground", kOpen, {}, 60, 50, 1 },
        { "area 100 x 60", { { -50, -5 }, { 50, -5 }, { 50, 55 }, { -50, 55 } }, {}, 60, 20, 0.95 },
        { "area of five sides", { { -30, -10 }, { 45, -15 }, { 70, 40 }, { 10, 90 }, { -50, 50 } }, {}, 60, 20, 1 },
        { "area with a bend", { { -20, -10 }, { 80, -10 }, { 80, 45 }, { 35, 45 }, { 35, 95 }, { -20, 95 } }, {}, 60, 20, 0.7 },
        { "area 70 x 50", { { -35, 0 }, { 35, 0 }, { 35, 50 }, { -35, 50 } }, {}, 60, 20, 0 },
        { "open, ceiling 30 m", kOpen, {}, 25, 20, 1 },
        { "area 25 x 20", { { -12, 0 }, { 12, 0 }, { 12, 20 }, { -12, 20 } }, {}, 60, 3, 0 },
    };
    const double speeds[3][2] = { { 7, 11 }, { 8, 13 }, { 9, 14 } };
    const char* const names[3] = { "EASY", "MEDIUM", "HARD" };
    const int one = argc > 2 && !std::strcmp(argv[1], "level") ? std::atoi(argv[2]) : 0;
    for (const Place& f : places) {
        for (int level = 1; level <= 3; level++) {
            if (one && level != one) continue;
            int made = 0, steps = 0, most_steps = 0, flown = 0;
            double tightest = 1e9, shortest = 1e9, longest = 0, off = 0, low = 1e9, quick = 1e9, slow = 0, least_room = 1e9;
            size_t few = 99, many = 0;
            std::map<std::string, int> has;
            m.ms = m.worst = 0;
            for (int number = 1; number <= f.numbers; number++) {
                Track t, again;
                m.steps = 0;
                const bool ok = f.ready ? m.ready(level, number, &t) : m.make(level, number, f.corners, f.home, 3, f.top, &t);
                steps += m.steps;
                most_steps = std::max(most_steps, m.steps);
                if (!ok) continue;
                made++;
                for (const std::string& n : std::set<std::string>(t.names.begin(), t.names.end())) has[n]++;
                if (f.ready && number % 25 == 1) {          // (and it is still what the maker makes)
                    CHECK(m.make(level, number, f.corners, f.home, 3, f.top, &again, kTries) && again.gates.size() == t.gates.size());
                    for (size_t i = 0; i < std::min(t.gates.size(), again.gates.size()); i++) CHECK(len(t.gates[i].pos - again.gates[i].pos) < 0.05);
                }
                if (number <= 3 && !f.ready) {                     // the same number: the same course
                    CHECK(m.make(level, number, f.corners, f.home, 3, f.top, &again));
                    CHECK(again.p.size() == t.p.size() && again.gates.size() == t.gates.size());
                    for (size_t i = 0; i < std::min(t.gates.size(), again.gates.size()); i++) CHECK(len(t.gates[i].pos - again.gates[i].pos) == 0);
                }
                shortest = std::min(shortest, t.lng);
                longest = std::max(longest, t.lng);
                few = std::min(few, t.gates.size());
                many = std::max(many, t.gates.size());
                int bad = 0;
                for (size_t i = 0; i < t.p.size(); i++) {
                    const V p = t.p[i];
                    bad += room(f.corners, p) < 1.5 || std::hypot(p.x - f.home.x, p.y - f.home.y) < 13.5 || p.z < 7 || p.z > f.top;
                    const V q = t.p[(i + 1) % t.p.size()];
                    bad += len(q - p) > 1.6;                // (it is one way, and closed)
                }
                if (bad) std::printf("  %s, %s %d: %d places on its way are wrong\n", f.name, names[level - 1], number, bad);
                CHECK(!bad);
                // No turn, level or in a loop, tighter than the level has them.
                double tight = 1e9;
                for (double q = 0; q < t.lng; q += 1) {
                    const V a = along(t, q - 2), b = along(t, q), c = along(t, q + 2), u = b - a, w = c - b;
                    tight = std::min(tight, 2 / std::max(1e-6, std::acos(std::min(1.0, dot(u, w) / (len(u) * len(w))))));
                }
                tightest = std::min(tightest, tight);
                bad = 0;
                for (size_t i = 0; i < t.gates.size(); i++) {
                    const Gate& g = t.gates[i];
                    CHECK(std::fabs(len(g.on) - 1) < 1e-3);
                    bad += room(f.corners, g.pos) < g.size / 2 + 2 || g.pos.z + g.size / 2 > f.top || g.pos.z - g.size / 2 < 4 || g.pos.z < t.low[(size_t)g.of - 1] - 0.05;
                    CHECK(len(along(t, g.s) - g.pos) < 0.3);
                    for (size_t j = i + 1; j < t.gates.size(); j++)
                        bad += len(g.pos - t.gates[j].pos) < (t.gates[j].of == g.of ? 8 : 12) && t.gates[j].twin != (int)i + 1;
                }
                CHECK(!bad);
                for (double v : speeds[level - 1]) {
                    const Seen o = fly(t, v, f.corners);
                    CHECK(o.all);
                    if (!o.all) std::printf("  %s, %s %d at %.0f m/s: not flown round (%.1f m off its way)\n", f.name, names[level - 1], number, v, o.off);
                    flown += o.all;
                    off = std::max(off, o.off);
                    low = std::min(low, o.low);
                    least_room = std::min(least_room, o.room);
                    quick = std::min(quick, o.lap);
                    slow = std::max(slow, o.lap);
                }
            }
            std::printf("%-20s %-6s %2d of %2d made", f.name, names[level - 1], made, f.numbers);
            if (made) std::printf(", %2zu to %2zu gates, %3.0f to %3.0f m, a lap %2.0f to %2.0f s, %3d flown, at most %.1f m off, lowest %4.1f m, %4.1f m from the edge, tightest turn %.1f m", few, many, shortest, longest, quick, slow, flown, off, low, least_room, tightest);
            std::printf("; pictures to make one %d (%d at most), %.2f ms each\n", steps / f.numbers, most_steps, m.ms / std::max(1, steps));
            if (made) {
                std::printf("    with");
                for (const auto& h : has) std::printf(" %s %d,", h.first.c_str(), h.second);
                std::printf("\n");
            }
            if (f.ready) {
                for (const std::string& n : kMust[level - 1]) CHECK(has[n] >= 0.98 * made);
                for (const std::string& n : kSome[level - 1]) CHECK(has[n] >= made / 10);
            }
            CHECK(made >= f.made * f.numbers);
            if (made) CHECK(low > 4 && least_room > 0 && tightest > (level == 1 ? 10 : level == 2 ? 7.5 : 5.5));
        }
    }
    std::printf(g_failed ? "%d checks failed\n" : "all good\n", g_failed);
    return g_failed ? 1 : 0;
}
