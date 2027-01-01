#include "modhost/host.hpp"

#include <sys/mman.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <list>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "ar/field.hpp"
#include "armod/program.hpp"
#include "armod/scene_wire.hpp"
#include "armod/unzip.hpp"
#include "armod/vm.hpp"
#include "lua.h"
#include "lualib.h"
#include "modhost/model.hpp"
#include "modhost/saved.hpp"
#include "modhost/touch.hpp"
#include "motion/quat.hpp"

namespace modhost {

using armod::Vm;
using armod::Wire;
using motion::Quat;
namespace wire = armod::wire;

namespace {

constexpr int kVoiceTag = 2, kModelTag = 3, kThingTag = 4, kLookTag = 5;
constexpr double kDeg = 3.14159265358979323846 / 180;
constexpr double kQuadM = 0.15;                        // half as wide as the quad, for what it flies into
constexpr double kMarginM = 1.5, kMarginInM = 0.25;    // so far past an opening's edge still counts, outdoors (the GPS is not exact) and in a room
constexpr float kFarM = 5000;                          // no thing is farther from the take-off

struct V3 { double x = 0, y = 0, z = 0; };             // the script's axes: east, north, up

struct Loaded {                                        // a model the goggles have
    uint32_t id = 0;
    double radius = 1;                                 // of the ball its box fits into
    float side = 1;                                    // its longest, metres as in its file
    float box[3] = { 1, 1, 1 };                        // how long, wide and high
    double middle[3] = { 0, 0, 0 };                    // of its box, in its own axes
    size_t triangles = 0;
    std::vector<Clip> clip;                            // what it can play
    int pictures = 0;
    // A shape made by the script (assets.mesh): its corners as they were given last, and whether the goggles have them.
    bool mesh = false, waits = false, smooth = false, unlit = false, one_side = false;
    uint32_t image = 0;
    std::vector<V3> corner, colour, uv;
    std::vector<uint32_t> face;
    // Its shape, to be flown through or into: what is named so in its file, and what is drawn of it.
    struct Part { std::string name; std::shared_ptr<Tris> at; };
    std::vector<Part> gate, hit;
    mutable std::shared_ptr<Tris> drawn;               // (of a shape of assets.mesh: made when it is asked for)
};

struct Look {                                          // assets.shader's
    uint32_t id = 0;
    struct Value { std::string name; int n, at; };
    std::vector<Value> value;
    float first[wire::kValues] = {};                   // its figures, where a thing says nothing else
    double reach = 0;
};

struct One {                                           // of a crowd
    bool up = false;
    V3 pos;
    double facing = 0, pitch = 0, roll = 0, size = 0, alpha = 1;   // size 0: the crowd's
    V3 tint{ 1, 1, 1 };
    double t0 = -1, t1 = -1;
    V3 p0, p1;
    int16_t turn[4] = { 32767, 0, 0, 0 };
};

struct Thing {
    uint32_t id = 0;
    const Loaded* model = nullptr;
    bool up = false, target = false, faces_you = false;
    V3 pos;
    double facing = 0, pitch = 0, roll = 0;            // degrees
    double size = 1, alpha = 1;
    V3 tint{ 1, 1, 1 };
    bool own_facing = false;                           // the script gave one
    double try_at = 0;
    int ask = 0, data = 0;                             // what is asked of the goggles for its place; the script's own table
    // Where it was in the two last pictures: how fast it goes is worked out from them.
    double t0 = -1, t1 = -1;
    V3 p0, p1;
    Quat q0, q1;
    const Look* look = nullptr;
    float value[wire::kValues] = {};
    int clip = 0;                                      // what it plays, from 1; since when, from where in it, how fast
    double clip_t = 0, clip_from = 0, speed = 1;
    bool loop = false, apart = false;
    std::vector<One> crowd;                            // scene.many
    bool dot = false;                                  // (of a target)
    bool rises = false, edges = false;                 // it comes up behind scene.front, with its edges alight there
    bool in_view = false;                              // its places are the camera's: x to the right, y ahead, z up
    std::string label;
    V3 label_tint{ 1, 1, 1 };
    double label_size = 28, label_alpha = 1;
    // To be flown through: an opening of the script's, round (tall 0) or so wide and tall; its margin, or as it is by itself (-1).
    double through = 0, through_tall = 0, margin = -1;
    int solid = -1;                                    // 0 no, 1 yes; -1: what its file says (it has something named hit_)
    double ball = 0;                                   // solid as a ball of so many metres about its middle
    bool seen = false, touching = false;               // the quad has been looked at from it; it is in it now
    double was[3] = { 0, 0, 0 }, was_size = 0;         // where the quad was as this thing sees it (its own metres)
    std::map<std::string, double> passed;              // when it was last flown through, each opening
};

struct Host {
    Vm vm;
    lua_State* L = nullptr;
    std::map<std::string, std::string> files;
    // Its zip on the card, where its models and pictures are read from, one at a time, as the script is read.
    const uint8_t* zip = nullptr;
    size_t zip_n = 0;
    std::vector<armod::ZipEntry> packed;
    const std::string* file(const std::string& name, std::string* spare, std::string* why) {
        const auto f = files.find(name);
        if (f != files.end()) return &f->second;
        for (const auto& e : packed)
            if (e.name == name) return armod::zip_read(zip, e, spare, why) ? spare : nullptr;
        return nullptr;
    }
    std::string names() const {
        std::vector<std::string> all;
        for (const auto& o : files) if (o.first != "mod.json" && (o.first.size() < 6 || o.first.compare(o.first.size() - 5, 5, ".luau"))) all.push_back(o.first);
        for (const auto& e : packed) if (!files.count(e.name) && e.name.compare(0, 7, "assets/") == 0) all.push_back(e.name);
        std::string s;
        for (const std::string& n : all) if (s.size() < 300) s += (s.empty() ? "" : ", ") + n;
        return s.empty() ? "none" : s;
    }
    wire::Shared* common = nullptr;
    std::string in, out, where_said;
    size_t in_at = 0;
    std::vector<std::string> later;                    // events that came while an answer was waited for
    std::string answered;
    bool loading = true;
    int facts_drone = 0, facts_field = 0, facts_time = 0, facts_settings = 0, facts_button = 0, facts_best = 0, facts_course = 0, facts_content = 0, facts_kestrel = 0, facts_limits = 0;
    int facts_hud = 0;
    int thing_ref = 0, mode_ref = 0;
    int next_voice = 1;
    uint32_t next_thing = 1, next_model = 1;
    std::map<std::string, Loaded> models;
    std::list<Loaded> meshes;
    std::list<Look> looks;
    size_t copies = 0;                                 // of all crowds
    std::map<uint32_t, Thing> things;
    double now = 0;
    V3 quad;
    bool indoor = false, in_run = false;
    std::string saved_text;                            // what the goggles have of it
    bool saved_told = false;
    ar::Rng dice;

    explicit Host(const armod::VmLimits& lim) : vm(lim) {}
    static Host& of(lua_State* L) { return *(Host*)Vm::of(L)->user; }

    // ---- the line to the goggles

    void flush() {
        size_t at = 0;
        while (at < out.size()) {
            const ssize_t k = write(1, out.data() + at, out.size() - at);
            if (k <= 0) _exit(0);                      // (they are gone)
            at += (size_t)k;
        }
        out.clear();
    }
    void say(std::string line) {
        for (char& c : line) if (c == '\n' || c == '\r') c = ' ';
        out += line;
        out += '\n';
        if (out.size() > (64u << 10)) flush();
    }
    std::string next() {
        for (;;) {
            const size_t nl = in.find('\n', in_at);
            if (nl != std::string::npos) {
                std::string s = in.substr(in_at, nl - in_at);
                in_at = nl + 1;
                return s;
            }
            in.erase(0, in_at);
            in_at = 0;
            char b[16384];
            const ssize_t k = read(0, b, sizeof(b));
            if (k <= 0) _exit(0);
            in.append(b, (size_t)k);
        }
    }
    // The answer to what was just asked. What comes before it waits for its turn.
    const std::string& answer() {
        flush();
        for (;;) {
            std::string s = next();
            if (s[0] == 'V') { answered = s.size() > 2 ? s.substr(2) : std::string(); return answered; }
            if (s[0] == 'F') facts(s);
            else if (s[0] == 'N') view(s);
            else later.push_back(std::move(s));
        }
    }
    [[noreturn]] static void bad(lua_State* L, const std::string& s) { luaL_error(L, "%s", s.c_str()); }

    // Where the script is: the goggles say it with what they find wrong with a call.
    void here(lua_State* S) {
        lua_Debug ar;
        for (int i = 1; i < 6 && lua_getinfo(S, i, "sl", &ar); i++)
            if (ar.currentline > 0 && std::strstr(ar.short_src, ".luau")) {
                const std::string s = std::string(ar.short_src) + ":" + std::to_string(ar.currentline);
                if (s != where_said) { where_said = s; say("L " + s); }
                return;
            }
    }

    // ---- values on the line

    struct Handles : Wire::Things {
        void push(lua_State* S, int) override { lua_pushnil(S); }
        int handle_of(lua_State* S, int) override { bad(S, "a thing, a model or a sound cannot be given here"); }
    } handles;

    void values(lua_State* S, int from, int to, std::string* o) {
        for (int i = from; i <= to; i++) {
            if (i > from) *o += ',';
            if (!Wire::write(S, i, &handles, o)) bad(S, "a function cannot be given here");
        }
    }
    int give(lua_State* S) {                           // the answer, on the stack
        const std::string a = answer();
        std::string why;
        const int n = Wire::read(S, a.c_str(), a.c_str() + a.size(), &handles, &why);
        return n < 0 ? 0 : n;
    }
    // A call of a table's, as "hud.title" (its upvalue); the second upvalue: it has an answer.
    static int l_call(lua_State* S) {
        Host& h = of(S);
        const bool asks = lua_toboolean(S, lua_upvalueindex(2));
        const int n = lua_gettop(S);
        h.here(S);
        std::string s = std::string(asks ? "Q " : "C ") + lua_tostring(S, lua_upvalueindex(1)) + " ";
        h.values(S, 1, n, &s);
        h.say(s);
        return asks ? h.give(S) : 0;
    }
    // ---- sounds

    struct Voice { int id; double volume, pan, pitch; };
    static int l_play(lua_State* S) {
        Host& h = of(S);
        size_t len = 0;
        const char* name = luaL_checklstring(S, 1, &len);
        Voice v{ h.next_voice++, 1, 0, 0 };
        h.here(S);
        std::string s = "B " + std::to_string(v.id) + " ";
        Wire::quote(name, len, &s);
        if (!lua_isnoneornil(S, 2)) {
            luaL_checktype(S, 2, LUA_TTABLE);
            s += ",";
            h.values(S, 2, 2, &s);
            const std::pair<const char*, double*> all[] = { { "volume", &v.volume }, { "pan", &v.pan }, { "pitch", &v.pitch } };
            for (const auto& k : all) {
                lua_getfield(S, 2, k.first);
                if (lua_type(S, -1) == LUA_TNUMBER) *k.second = lua_tonumber(S, -1);
                lua_pop(S, 1);
            }
        }
        h.say(s);
        *(Voice*)lua_newuserdatatagged(S, sizeof(Voice), kVoiceTag) = v;
        luaL_getmetatable(S, "voice");
        lua_setmetatable(S, -2);
        return 1;
    }
    static Voice& voice(lua_State* S) {
        Voice* v = (Voice*)lua_touserdatatagged(S, 1, kVoiceTag);
        if (!v) bad(S, "a sound was expected here (what sound.play gave)");
        return *v;
    }
    static int l_voice_get(lua_State* S) {
        const Voice& v = voice(S);
        const std::string k = luaL_checkstring(S, 2);
        if (k == "stop") lua_pushcfunction(S, l_voice_stop, "stop");
        else if (k == "volume") lua_pushnumber(S, v.volume);
        else if (k == "pan") lua_pushnumber(S, v.pan);
        else if (k == "pitch") lua_pushnumber(S, v.pitch);
        else bad(S, "a sound has no \"" + k + "\". It has: volume, pan, pitch, stop()");
        return 1;
    }
    static int l_voice_set(lua_State* S) {
        Host& h = of(S);
        Voice& v = voice(S);
        const std::string k = luaL_checkstring(S, 2);
        const double x = luaL_checknumber(S, 3);
        double* to = k == "volume" ? &v.volume : k == "pan" ? &v.pan : k == "pitch" ? &v.pitch : nullptr;
        if (!to) bad(S, "a sound's \"" + k + "\" cannot be set. These can: volume, pan, pitch");
        if (*to == x) return 0;
        *to = x;
        h.here(S);
        std::string s = "U " + std::to_string(v.id) + " " + k + " ";
        h.values(S, 3, 3, &s);
        h.say(s);
        return 0;
    }
    static int l_voice_stop(lua_State* S) {
        Host& h = of(S);
        const Voice& v = voice(S);
        h.here(S);
        std::string s = "U " + std::to_string(v.id) + " stop ";
        if (lua_gettop(S) > 1) h.values(S, 2, 2, &s);
        h.say(s);
        return 0;
    }

    // ---- the dice: the same as the goggles', thrown here

    static int l_unit(lua_State* S) { lua_pushnumber(S, of(S).dice.unit()); return 1; }
    static int l_range(lua_State* S) {
        const double a = luaL_checknumber(S, 1), b = luaL_checknumber(S, 2);
        lua_pushnumber(S, of(S).dice.in(a, b));
        return 1;
    }
    static int l_int(lua_State* S) {
        const int a = luaL_checkinteger(S, 1), b = luaL_checkinteger(S, 2);
        if (b < a) bad(S, "rng.int: the second must not be less than the first");
        const uint32_t span = (uint32_t)b - (uint32_t)a + 1, r = of(S).dice.next();
        lua_pushinteger(S, (int)((uint32_t)a + (span ? r % span : r)));
        return 1;
    }
    static int l_shuffle(lua_State* S) {
        luaL_checktype(S, 1, LUA_TTABLE);
        const int n = lua_objlen(S, 1), from = luaL_optinteger(S, 2, 1);
        if (from < 1) bad(S, "rng.shuffle: the second, if there is one, is where to start: 1 or more");
        if (lua_getreadonly(S, 1)) bad(S, "rng.shuffle: this list cannot be changed");
        for (int i = n; i > from; i--) {
            const int j = from + (int)(of(S).dice.next() % (uint32_t)(i - from + 1));
            lua_rawgeti(S, 1, i);
            lua_rawgeti(S, 1, j);
            lua_rawseti(S, 1, i);
            lua_rawseti(S, 1, j);
        }
        return 0;
    }
    static int l_seed(lua_State* S) {                  // rng.seed(417): from here on the same throws as every time after it
        of(S).dice.seed((uint32_t)luaL_checkinteger(S, 1));
        return 0;
    }

    // ---- models and pictures

    void send(lua_State* S, const std::string& line, const char* what = "assets") {
        say(line);
        const std::string a = answer();
        if (a != "true") bad(S, std::string(what) + ": the goggles did not take it" + (a.empty() ? "" : ": " + a));
    }
    const Loaded* load(lua_State* S, const char* path, bool picture) {
        const std::string key = std::string(picture ? "picture " : "model ") + path;
        const auto had = models.find(key);
        if (had != models.end()) return &had->second;
        const std::string fn = picture ? "assets.picture: " : "assets.model: ";
        if (!loading) bad(S, fn + "files are read as the script is read, outside of its functions (they take too long for a flight)");
        std::string spare, why;
        const std::string* const f = file(path, &spare, &why);
        if (!f) bad(S, fn + (why.empty() ? "there is no \"" + std::string(path) + "\" in the mod. Its files: " + names() : why));
        if (models.size() >= (size_t)wire::kMostModels) bad(S, fn + "over " + std::to_string(wire::kMostModels) + " of them");
        here(S);
        flush();
        auto m = std::make_unique<Model>();
        const uint8_t* p = (const uint8_t*)f->data();
        bool ok;
        if (picture) {
            Image im;
            ok = read_image(p, f->size(), &im, &why);
            if (ok) card(std::move(im), m.get());
        } else ok = read_glb(p, f->size(), m.get(), &why);
        if (!ok) bad(S, fn + "\"" + path + "\": " + why);
        spare = std::string();
        for (const std::string& n : m->notes) say("P note: \"" + std::string(path) + "\": " + n);
        Loaded l;
        l.drawn = std::make_shared<Tris>();
        for (const Part& q : m->level[0])
            for (size_t i = 0; i + 2 < q.index.size(); i += 3) {
                const float* c[3];
                for (size_t k = 0; k < 3; k++) c[k] = q.rest.empty() ? q.v[q.index[i + k]].p : q.rest[q.index[i + k]].p;
                l.drawn->add(c[0], c[1], c[2]);
            }
        l.drawn->build();
        for (const Hull& w : m->hull) {
            auto t = std::make_shared<Tris>();
            for (size_t i = 0; i + 8 < w.corner.size(); i += 9) t->add(&w.corner[i], &w.corner[i + 3], &w.corner[i + 6]);
            t->build();
            if (!t->empty()) (w.gate ? l.gate : l.hit).push_back({ w.name, t });
        }
        make_levels(m.get());
        l.id = next_model++;
        for (int k = 0; k < 3; k++) { l.box[k] = m->hi[k] - m->lo[k]; l.middle[k] = (m->hi[k] + m->lo[k]) / 2; }
        l.side = picture ? l.box[2] : std::max({ l.box[0], l.box[1], l.box[2] });
        l.radius = 0.5 * std::sqrt((double)l.box[0] * l.box[0] + (double)l.box[1] * l.box[1] + (double)l.box[2] * l.box[2]);
        l.triangles = m->triangles;
        const std::string id = std::to_string(l.id) + " ";
        l.clip = m->clip;
        l.pictures = (int)m->image.size();
        for (size_t i = 0; i < m->image.size(); i++) {
            Image& im = m->image[i];
            std::memcpy(common->window, im.rgba.data(), im.rgba.size());
            send(S, "Z image " + id + std::to_string(i) + " " + std::to_string(im.w) + " " + std::to_string(im.h));
            im = Image();
        }
        for (int k = 0; k < wire::kLevels; k++)
            for (const Part& q : m->level[k]) {
                std::memcpy(common->window, q.v.data(), q.v.size() * sizeof(wire::Vertex));
                std::memcpy(common->window + q.v.size() * sizeof(wire::Vertex), q.index.data(), q.index.size() * 4);
                std::memcpy(common->window + q.v.size() * sizeof(wire::Vertex) + q.index.size() * 4, q.skin.data(), q.skin.size() * sizeof(wire::Skin));
                send(S, "Z part " + id + std::to_string(k) + " " + std::to_string(q.image) + " " + std::to_string(q.flags | (q.skin.empty() ? 0u : (uint32_t)wire::kSkinned)) + " " + std::to_string(q.v.size()) + " " + std::to_string(q.index.size()));
            }
        if (m->joints) {
            const size_t n = m->frames.size() * sizeof(float);
            std::memcpy(common->window, m->frames.data(), n);
            for (size_t i = 0; i < m->clip.size(); i++) std::memcpy(common->window + n + i * sizeof(wire::Clip), &m->clip[i].at, sizeof(wire::Clip));
            send(S, "Z anim " + id + std::to_string(m->joints) + " " + std::to_string(m->frames.size() / 12 / (size_t)m->joints) + " " + std::to_string(m->clip.size()));
            // Whatever it plays, it stays within this: what the goggles hold a target by.
            std::vector<armod::skin::Box> box((size_t)m->joints);
            for (int k = 0; k < wire::kLevels; k++)
                for (const Part& q : m->level[k])
                    for (size_t i = 0; i < q.v.size(); i++)
                        for (int c = 0; c < 4; c++) if (q.skin[i].w[c]) box[q.skin[i].j[c]].add(q.v[i].p);
            l.radius = std::max(l.radius, armod::skin::reach(box, m->frames.data(), (int)(m->frames.size() / 12 / (size_t)m->joints), l.middle));
        }
        send(S, "Z done " + id);
        return &(models[key] = l);
    }
    static int l_asset(lua_State* S) {
        Host& h = of(S);
        const Loaded* m = h.load(S, luaL_checkstring(S, 1), lua_toboolean(S, lua_upvalueindex(1)));
        *(const Loaded**)lua_newuserdatatagged(S, sizeof(m), kModelTag) = m;
        luaL_getmetatable(S, "model");
        lua_setmetatable(S, -2);
        return 1;
    }
    static int l_model_get(lua_State* S) {
        const Loaded* const* m = (const Loaded* const*)lua_touserdatatagged(S, 1, kModelTag);
        const std::string k = luaL_checkstring(S, 2);
        if (!m) bad(S, "a model was expected here (what assets.model gave)");
        if (k == "length") lua_pushnumber(S, (*m)->box[0]);
        else if (k == "width") lua_pushnumber(S, (*m)->box[1]);
        else if (k == "height") lua_pushnumber(S, (*m)->box[2]);
        else if (k == "triangles") lua_pushinteger(S, (int)(*m)->triangles);
        else if (k == "clips") {
            lua_newtable(S);
            for (size_t i = 0; i < (*m)->clip.size(); i++) { lua_pushstring(S, (*m)->clip[i].name.c_str()); lua_rawseti(S, -2, (int)i + 1); }
        } else if (k == "change" && (*m)->mesh) lua_pushcfunction(S, l_mesh_change, "change");
        else bad(S, "a model has no \"" + k + "\". It has: length, width, height (metres, as in its file), triangles, clips (the names of its animations)" + ((*m)->mesh ? ", change()" : ""));
        return 1;
    }

    // ---- shapes the script makes

    static std::vector<V3> vectors(lua_State* S, int idx, const std::string& what, double most) {
        std::vector<V3> o;
        if (lua_isnoneornil(S, idx)) return o;
        if (!lua_istable(S, idx)) bad(S, what + " is a list of vectors");
        const int n = lua_objlen(S, idx);
        if (n > (int)wire::kMostMesh * 3) bad(S, what + ": over " + std::to_string(wire::kMostMesh * 3) + " of them");
        o.resize((size_t)n);
        for (int i = 0; i < n; i++) {
            lua_rawgeti(S, idx, i + 1);
            const float* v = lua_tovector(S, -1);
            if (!v || !(std::fabs(v[0]) <= most) || !(std::fabs(v[1]) <= most) || !(std::fabs(v[2]) <= most)) bad(S, what + ": number " + std::to_string(i + 1) + " is no vector that can be used");
            o[(size_t)i] = { v[0], v[1], v[2] };
            lua_pop(S, 1);
        }
        return o;
    }
    // corners, faces and what else there is of it, from the stack; faces may be left out where there are some already.
    static void mesh_from(lua_State* S, int at, Loaded* m, const std::string& fn) {
        std::vector<V3> corner = vectors(S, at, fn + ": the corners", 5000);
        if (corner.size() < 3) bad(S, fn + ": the first is its corners, three or more vectors in metres: x to its right, y the way it faces, z up");
        std::vector<uint32_t> face;
        if (!lua_isnoneornil(S, at + 1)) {
            luaL_checktype(S, at + 1, LUA_TTABLE);
            const int n = lua_objlen(S, at + 1);
            if (n < 3 || n % 3) bad(S, fn + ": the second is its triangles, three corner numbers for each: { 1, 2, 3,  1, 3, 4 }");
            if (n / 3 > (int)wire::kMostMesh) bad(S, fn + ": " + std::to_string(n / 3) + " triangles: " + std::to_string(wire::kMostMesh) + " is the most for one shape. Make several");
            for (int i = 1; i <= n; i++) {
                lua_rawgeti(S, at + 1, i);
                const double x = lua_isnumber(S, -1) ? lua_tonumber(S, -1) : -1;
                if (!(x >= 1 && x <= (double)corner.size()) || x != std::floor(x)) bad(S, fn + ": the second names corner " + (x >= 0 ? std::to_string((long long)std::min(x, 1e9)) : std::string("?")) + ", and there are " + std::to_string(corner.size()));
                face.push_back((uint32_t)x - 1);
                lua_pop(S, 1);
            }
        } else {
            if (m->face.empty()) bad(S, fn + ": the second is its triangles, three corner numbers for each: { 1, 2, 3,  1, 3, 4 }");
            if (corner.size() != m->corner.size()) bad(S, fn + ": there are " + std::to_string(corner.size()) + " corners now and there were " + std::to_string(m->corner.size()) + ": then its triangles have to be given again");
            face = m->face;
        }
        std::vector<V3> colour, uv;
        const int o = at + 2;
        const bool more = !lua_isnoneornil(S, o);
        if (more) {
            luaL_checktype(S, o, LUA_TTABLE);
            for (const auto& k : { std::make_pair("colors", &colour), std::make_pair("uv", &uv) }) {
                lua_getfield(S, o, k.first);
                *k.second = vectors(S, lua_gettop(S), fn + ": \"" + k.first + "\"", 1000);
                lua_pop(S, 1);
                if (!k.second->empty() && k.second->size() != corner.size()) bad(S, fn + ": \"" + k.first + "\" has " + std::to_string(k.second->size()) + " vectors for " + std::to_string(corner.size()) + " corners");
            }
        }
        if (!colour.empty() || corner.size() != m->corner.size()) m->colour = std::move(colour);
        if (!uv.empty() || corner.size() != m->corner.size()) m->uv = std::move(uv);
        m->corner = std::move(corner);
        m->drawn.reset();
        m->face = std::move(face);
        double lo[3] = { 1e9, 1e9, 1e9 }, hi[3] = { -1e9, -1e9, -1e9 };
        for (const uint32_t f : m->face) {
            const V3& c = m->corner[f];
            const double p[3] = { c.y, c.x, -c.z };
            for (int k = 0; k < 3; k++) { lo[k] = std::min(lo[k], p[k]); hi[k] = std::max(hi[k], p[k]); }
        }
        double r = 0;
        for (int k = 0; k < 3; k++) { m->box[k] = (float)(hi[k] - lo[k]); m->middle[k] = (hi[k] + lo[k]) / 2; r += (hi[k] - lo[k]) * (hi[k] - lo[k]); }
        m->radius = std::max(1e-3, 0.5 * std::sqrt(r));
        m->triangles = m->face.size() / 3;
        if (!(r > 1e-9)) bad(S, fn + ": all its corners are in one place");
    }
    // Its corners as the goggles want them, in the window. How large they are.
    size_t lay_out(const Loaded& m, std::string* line) {
        std::vector<wire::Vertex> v;
        std::vector<uint32_t> ix;
        const auto at = [&](uint32_t k) {
            wire::Vertex o{};
            const V3& c = m.corner[k];
            o.p[0] = (float)c.y; o.p[1] = (float)c.x; o.p[2] = (float)-c.z;
            const V3 q = m.colour.empty() ? V3{ 1, 1, 1 } : m.colour[k];
            const double rgb[3] = { q.x, q.y, q.z };
            for (int i = 0; i < 3; i++) o.c[i] = (uint8_t)std::lround(std::clamp(rgb[i], 0.0, 1.0) * 255);
            o.c[3] = 255;
            if (!m.uv.empty()) { o.uv[0] = (float)m.uv[k].x; o.uv[1] = (float)m.uv[k].y; }
            return o;
        };
        const auto side = [&](const wire::Vertex& a, const wire::Vertex& b, const wire::Vertex& c, double* n) {
            double u[3], w[3];
            for (int i = 0; i < 3; i++) { u[i] = b.p[i] - a.p[i]; w[i] = c.p[i] - a.p[i]; }
            n[0] = u[1] * w[2] - u[2] * w[1]; n[1] = u[2] * w[0] - u[0] * w[2]; n[2] = u[0] * w[1] - u[1] * w[0];
        };
        const auto face = [](wire::Vertex* o, const double* n) {
            const double l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            for (int i = 0; i < 3; i++) o->n[i] = l > 1e-12 ? (int8_t)std::lround(n[i] / l * 127) : 0;
        };
        if (m.smooth) {
            for (uint32_t k = 0; k < m.corner.size(); k++) v.push_back(at(k));
            std::vector<double> sum(3 * v.size());
            for (size_t i = 0; i < m.face.size(); i += 3) {
                double n[3];
                side(v[m.face[i]], v[m.face[i + 1]], v[m.face[i + 2]], n);
                for (int c = 0; c < 3; c++) for (int k = 0; k < 3; k++) sum[3 * m.face[i + (size_t)c] + (size_t)k] += n[k];
            }
            for (size_t k = 0; k < v.size(); k++) face(&v[k], &sum[3 * k]);
            ix = m.face;
        } else
            for (size_t i = 0; i < m.face.size(); i += 3) {
                wire::Vertex c[3] = { at(m.face[i]), at(m.face[i + 1]), at(m.face[i + 2]) };
                double n[3];
                side(c[0], c[1], c[2], n);
                for (wire::Vertex& o : c) { face(&o, n); ix.push_back((uint32_t)v.size()); v.push_back(o); }
            }
        const size_t vn = v.size() * sizeof(wire::Vertex), in = ix.size() * 4;
        std::memcpy(common->window, v.data(), vn);
        std::memcpy(common->window + vn, ix.data(), in);
        *line = "Z mesh " + std::to_string(m.id) + " " + std::to_string(m.image ? (int)m.image : -1) + " " + std::to_string((m.one_side ? 0u : (uint32_t)wire::kBothSides) | (m.unlit ? (uint32_t)wire::kUnlit : 0u)) + " " + std::to_string(v.size()) + " " + std::to_string(ix.size());
        return vn + in;
    }
    // What was changed goes to the goggles with the list, so much of it in one picture; the rest with the next.
    void send_meshes(lua_State* S) {
        size_t sent = 0;
        for (auto it = meshes.begin(); it != meshes.end() && (loading || sent < wire::kMeshBytes);) {
            Loaded& m = *it;
            const auto next = std::next(it);
            if (m.waits) {
                std::string line;
                sent += lay_out(m, &line);
                send(S, line);
                m.waits = false;
                if (!loading) meshes.splice(meshes.end(), meshes, it);   // (the next time the others are first)
            }
            it = next;
            if (sent && it == meshes.end()) break;
        }
    }
    uint32_t picture_of(lua_State* S, int idx, const char* fn) {   // a picture, by its file or as assets.picture gave it; 0: none
        if (lua_isnoneornil(S, idx)) return 0;
        const Loaded* m;
        if (lua_type(S, idx) == LUA_TSTRING) m = load(S, lua_tostring(S, idx), true);
        else {
            const Loaded* const* p = (const Loaded* const*)lua_touserdatatagged(S, idx, kModelTag);
            if (!p || !(*p)->pictures) bad(S, std::string(fn) + ": \"image\" is a picture's file, or what assets.picture gave");
            m = *p;
        }
        return m->id;
    }
    static void push_model(lua_State* S, const Loaded* m) {
        *(const Loaded**)lua_newuserdatatagged(S, sizeof(m), kModelTag) = m;
        luaL_getmetatable(S, "model");
        lua_setmetatable(S, -2);
    }
    static int l_mesh(lua_State* S) {
        Host& h = of(S);
        lua_settop(S, 3);
        if (h.models.size() + h.meshes.size() >= (size_t)wire::kMostModels) bad(S, "assets.mesh: over " + std::to_string(wire::kMostModels) + " models and shapes. Change one that is there: shape:change(corners, faces)");
        if (!lua_isnil(S, 3)) { luaL_checktype(S, 3, LUA_TTABLE); keys(S, 3, "assets.mesh", { "colors", "uv", "image", "smooth", "one_side", "unlit" }); }
        Loaded m;
        m.mesh = m.waits = true;
        mesh_from(S, 1, &m, "assets.mesh");
        if (!lua_isnil(S, 3)) {
            lua_getfield(S, 3, "image");
            m.image = h.picture_of(S, lua_gettop(S), "assets.mesh");
            lua_pop(S, 1);
            for (const auto& k : { std::make_pair("smooth", &m.smooth), std::make_pair("one_side", &m.one_side), std::make_pair("unlit", &m.unlit) }) {
                lua_getfield(S, 3, k.first);
                if (!lua_isnil(S, -1)) *k.second = yes(S, lua_gettop(S), k.first);
                lua_pop(S, 1);
            }
        }
        m.side = 1;                                    // (its "size" is how many times as large: it may have another shape the next moment)
        m.id = h.next_model++;
        h.meshes.push_back(std::move(m));
        if (h.loading) { h.here(S); h.send_meshes(S); }
        push_model(S, &h.meshes.back());
        return 1;
    }
    static int l_mesh_change(lua_State* S) {
        Host& h = of(S);
        const Loaded* const* p = (const Loaded* const*)lua_touserdatatagged(S, 1, kModelTag);
        if (!p || !(*p)->mesh) bad(S, "change: only a shape of assets.mesh can be changed: write shape:change(corners), with a colon");
        lua_settop(S, 4);
        if (!lua_isnil(S, 4)) { luaL_checktype(S, 4, LUA_TTABLE); keys(S, 4, "change", { "colors", "uv" }); }
        Loaded& m = const_cast<Loaded&>(**p);
        mesh_from(S, 2, &m, "change");
        m.waits = true;
        if (h.loading) { h.here(S); h.send_meshes(S); }
        return 0;
    }

    // ---- looks of its own

    static int l_shader(lua_State* S) {
        Host& h = of(S);
        luaL_checktype(S, 1, LUA_TTABLE);
        keys(S, 1, "assets.shader", { "pixel", "shape", "image", "values", "reach", "see_through" });
        if (!h.loading) bad(S, "assets.shader: shaders are made as the script is read, outside of its functions (building one takes too long for a flight)");
        if (h.looks.size() >= (size_t)wire::kMostShaders) bad(S, "assets.shader: over " + std::to_string(wire::kMostShaders) + " of them");
        Look l;
        std::string text[2];
        for (int k = 0; k < 2; k++) {
            lua_getfield(S, 1, k ? "shape" : "pixel");
            if (!lua_isnil(S, -1)) {
                if (lua_type(S, -1) != LUA_TSTRING) bad(S, "assets.shader: \"pixel\" and \"shape\" are texts");
                text[k] = lua_tostring(S, -1);
                if (text[k].size() > wire::kShaderText) bad(S, "assets.shader: a text of over " + std::to_string(wire::kShaderText >> 10) + " KB");
            }
            lua_pop(S, 1);
        }
        if (text[0].empty() && text[1].empty()) bad(S, "assets.shader: \"pixel\" (its colour) or \"shape\" (its corners) is missing");
        lua_getfield(S, 1, "image");
        const uint32_t image = h.picture_of(S, lua_gettop(S), "assets.shader");
        lua_pop(S, 1);
        l.reach = 1;
        lua_getfield(S, 1, "reach");
        if (!lua_isnil(S, -1)) l.reach = number(S, lua_gettop(S), "reach", 0, 20);
        lua_pop(S, 1);
        if (text[1].empty()) l.reach = 0;
        bool clear = false;
        lua_getfield(S, 1, "see_through");
        if (!lua_isnil(S, -1)) clear = yes(S, lua_gettop(S), "see_through");
        lua_pop(S, 1);
        std::string values;
        int at = 0;
        lua_getfield(S, 1, "values");
        if (!lua_isnil(S, -1)) {
            luaL_checktype(S, -1, LUA_TTABLE);
            const int v = lua_gettop(S);
            std::map<std::string, V3> all;             // (in the order of their names: the same every time)
            std::map<std::string, int> how;
            lua_pushnil(S);
            while (lua_next(S, v)) {
                if (lua_type(S, -2) != LUA_TSTRING) bad(S, "assets.shader: \"values\" is { name = number or vector }");
                const std::string name = lua_tostring(S, -2);
                const float* q = lua_tovector(S, -1);
                if (!q && lua_type(S, -1) != LUA_TNUMBER) bad(S, "assets.shader: values." + name.substr(0, 40) + " is a number or a vector");
                all[name] = q ? V3{ q[0], q[1], q[2] } : V3{ lua_tonumber(S, -1), 0, 0 };
                how[name] = q ? 3 : 1;
                lua_pop(S, 1);
            }
            for (const auto& e : all) {
                const int n = how[e.first];
                if (at + n > wire::kValues) bad(S, "assets.shader: its values are over " + std::to_string(wire::kValues) + " numbers (a vector is three)");
                const double q[3] = { e.second.x, e.second.y, e.second.z };
                for (int k = 0; k < n; k++) l.first[at + k] = (float)q[k];
                l.value.push_back({ e.first, n, at });
                std::string name = e.first.substr(0, 40);
                for (char& c : name) if ((unsigned char)c <= 32) c = '_';
                values += (values.empty() ? "" : ",") + name + ":" + std::to_string(n);
                at += n;
            }
        }
        lua_pop(S, 1);
        l.id = (uint32_t)h.looks.size() + 1;
        std::memcpy(h.common->window, text[0].data(), text[0].size());
        std::memcpy(h.common->window + text[0].size(), text[1].data(), text[1].size());
        h.here(S);
        char b[120];
        std::snprintf(b, sizeof(b), "Z shader %u %d %g %d %zu %zu ", l.id, image ? (int)image : 0, l.reach, clear ? 1 : 0, text[0].size(), text[1].size());
        h.send(S, b + (values.empty() ? std::string("-") : values), "assets.shader");
        h.looks.push_back(l);
        *(const Look**)lua_newuserdatatagged(S, sizeof(Look*), kLookTag) = &h.looks.back();
        luaL_getmetatable(S, "shader");
        lua_setmetatable(S, -2);
        return 1;
    }
    static int l_look_get(lua_State* S) { bad(S, "a shader has nothing to read: give it to a thing, thing.material = shader"); }

    // ---- what is in the world

    static void keys(lua_State* S, int idx, const char* what, std::initializer_list<const char*> known) {
        lua_pushnil(S);
        while (lua_next(S, idx)) {
            lua_pop(S, 1);
            const char* k = lua_type(S, -1) == LUA_TSTRING ? lua_tostring(S, -1) : "";
            bool ok = false;
            std::string all;
            for (const char* n : known) { ok = ok || !std::strcmp(n, k); all += (all.empty() ? "" : ", ") + std::string(n); }
            if (!ok) bad(S, std::string(what) + ": there is no option \"" + k + "\". The options: " + all);
        }
    }
    static double number(lua_State* S, int idx, const char* k, double lo, double hi) {
        if (lua_type(S, idx) != LUA_TNUMBER) bad(S, std::string("a thing's \"") + k + "\" is a number");
        const double v = lua_tonumber(S, idx);
        if (!(v >= lo && v <= hi)) { char b[120]; std::snprintf(b, sizeof(b), "a thing's \"%s\" is from %g to %g", k, lo, hi); bad(S, b); }
        return v;
    }
    static V3 place(lua_State* S, int idx, const char* k) {
        const float* v = lua_tovector(S, idx);
        if (!v) bad(S, std::string("a thing's \"") + k + "\" is a vector: vector.create(x, y, z)");
        for (int i = 0; i < 3; i++) if (!(std::fabs(v[i]) <= kFarM)) bad(S, std::string("a thing's \"") + k + "\" is no place within 5 km of the take-off");
        return { v[0], v[1], v[2] };
    }
    static double angle(lua_State* S, int idx, const char* k) {
        const double v = number(S, idx, k, -1e7, 1e7);
        return std::fmod(std::fmod(v, 360) + 360, 360);
    }
    static bool yes(lua_State* S, int idx, const char* k) {
        if (!lua_isboolean(S, idx)) bad(S, std::string("a thing's \"") + k + "\" is true or false");
        return lua_toboolean(S, idx);
    }
    // One of a thing's figures. False: it has none of that name (that can be set).
    bool set(lua_State* S, Thing& t, const std::string& k, int idx) {
        if (k == "pos") {
            t.pos = place(S, idx, "pos");
            t.up = true;
            if (t.ask) { lua_unref(L, t.ask); t.ask = 0; }   // (the script has found it one itself)
        }
        else if (k == "facing") { t.facing = angle(S, idx, "facing"); t.own_facing = true; }
        else if (k == "pitch") t.pitch = angle(S, idx, "pitch");
        else if (k == "roll") t.roll = angle(S, idx, "roll");
        else if (k == "size") t.size = number(S, idx, "size", 0.01, 1000);
        else if (k == "alpha") t.alpha = number(S, idx, "alpha", 0, 1);
        else if (k == "tint") {
            const float* v = lua_tovector(S, idx);
            if (!v || !(v[0] >= 0 && v[1] >= 0 && v[2] >= 0 && v[0] <= 4 && v[1] <= 4 && v[2] <= 4)) bad(S, "a thing's \"tint\" is a vector of red, green and blue: 1 leaves the colour as it is, 4 is the most");
            t.tint = { v[0], v[1], v[2] };
        } else if (k == "target") {
            t.dot = lua_type(S, idx) == LUA_TSTRING && !std::strcmp(lua_tostring(S, idx), "dot");   // (on the map, with no arrow to it)
            if (!t.dot && !lua_isboolean(S, idx)) bad(S, "a thing's \"target\" is true, false or \"dot\": on the map, but no arrow points to it");
            t.target = t.dot || lua_toboolean(S, idx);
        }
        else if (k == "faces_you") t.faces_you = yes(S, idx, "faces_you");
        else if (k == "material") {
            const Look* was = t.look;
            if (lua_isnil(S, idx)) t.look = nullptr;
            else {
                const Look* const* l = (const Look* const*)lua_touserdatatagged(S, idx, kLookTag);
                if (!l) bad(S, "a thing's \"material\" is what assets.shader gave, or nil for its own look");
                t.look = *l;
            }
            if (t.look && t.look != was) std::copy(t.look->first, t.look->first + wire::kValues, t.value);
        } else if (k == "values") {
            if (!lua_istable(S, idx)) bad(S, "a thing's \"values\" is { name = number or vector }, for its material");
            if (!t.look) bad(S, "a thing's \"values\" are for its material: set thing.material first");
            lua_pushnil(S);
            while (lua_next(S, idx)) {
                const std::string name = lua_type(S, -2) == LUA_TSTRING ? lua_tostring(S, -2) : "?";
                const Look::Value* v = nullptr;
                std::string all;
                for (const auto& e : t.look->value) { if (e.name == name) v = &e; all += (all.empty() ? "" : ", ") + e.name; }
                if (!v) bad(S, "this material has no value \"" + name.substr(0, 40) + "\". Its values: " + (all.empty() ? "none" : all));
                const float* q = lua_tovector(S, -1);
                if (v->n == 3 ? !q : lua_type(S, -1) != LUA_TNUMBER) bad(S, "values." + name + " is a " + (v->n == 3 ? "vector" : "number"));
                const float x = q ? 0 : (float)lua_tonumber(S, -1);
                for (int c = 0; c < v->n; c++) {
                    const float f = v->n == 3 ? q[c] : x;
                    if (!std::isfinite(f)) bad(S, "values." + name + " is no figure");
                    t.value[v->at + c] = f;
                }
                lua_pop(S, 1);
            }
        } else if (k == "rises") {
            const bool e = lua_type(S, idx) == LUA_TSTRING && !std::strcmp(lua_tostring(S, idx), "edges");
            if (!e && !lua_isboolean(S, idx)) bad(S, "a thing's \"rises\" is true, false or \"edges\": it comes up behind scene.front, with its edges alight");
            t.edges = e;
            t.rises = e || lua_toboolean(S, idx);
        } else if (k == "in_view") {
            const bool was = t.in_view;
            t.in_view = yes(S, idx, "in_view");
            if (t.in_view != was) t.t0 = t.t1 = -1;
        } else if (k == "label") {
            if (lua_isnil(S, idx)) t.label.clear();
            else if (lua_type(S, idx) != LUA_TSTRING && lua_type(S, idx) != LUA_TNUMBER) bad(S, "a thing's \"label\" is a text of up to " + std::to_string(wire::kLabel - 1) + " letters, or nil for none");
            else {
                lua_pushvalue(S, idx);                 // (a number is not made a text where the script has it)
                t.label = std::string(lua_tostring(S, -1)).substr(0, wire::kLabel - 1);
                lua_pop(S, 1);
            }
        } else if (k == "label_tint") {
            const float* v = lua_tovector(S, idx);
            if (!v || !(v[0] >= 0 && v[1] >= 0 && v[2] >= 0 && v[0] <= 1 && v[1] <= 1 && v[2] <= 1)) bad(S, "a thing's \"label_tint\" is a vector of red, green and blue, each from 0 to 1");
            t.label_tint = { v[0], v[1], v[2] };
        } else if (k == "label_size") t.label_size = number(S, idx, "label_size", 12, 90);
        else if (k == "label_alpha") t.label_alpha = number(S, idx, "label_alpha", 0, 1);
        else if (k == "margin") t.margin = lua_isnil(S, idx) ? -1 : number(S, idx, "margin", 0, 20);
        else if (k == "through") {
            t.through = t.through_tall = 0;
            if (lua_istable(S, idx)) {                 // { 4, 3 }: so wide and so tall
                double* const o[2] = { &t.through, &t.through_tall };
                for (int c = 0; c < 2; c++) {
                    lua_rawgeti(S, idx, c + 1);
                    *o[c] = number(S, lua_gettop(S), "through", 0.1, 500);
                    lua_pop(S, 1);
                }
            } else if (!lua_isnil(S, idx)) t.through = number(S, idx, "through", 0.05, 500);
        } else if (k == "solid") {
            t.ball = 0;
            if (lua_isnil(S, idx)) t.solid = -1;
            else if (lua_isboolean(S, idx)) t.solid = lua_toboolean(S, idx);
            else { t.ball = number(S, idx, "solid", 0.05, 500); t.solid = 1; }
        } else return false;
        return true;
    }
    Thing* thing(lua_State* S, int idx) {              // null: it is gone
        const uint32_t* id = (const uint32_t*)lua_touserdatatagged(S, idx, kThingTag);
        if (!id) bad(S, "a thing was expected here (what scene.add gave): write thing:name(), with a colon");
        const auto it = things.find(*id);
        return it == things.end() ? nullptr : &it->second;
    }
    void push_thing(lua_State* S, uint32_t id) {
        lua_getref(S, thing_ref);
        lua_rawgeti(S, -1, (int)id);
        lua_remove(S, -2);
    }
    static int l_scene_add(lua_State* S) {
        Host& h = of(S);
        const Loaded* const* m = (const Loaded* const*)lua_touserdatatagged(S, 1, kModelTag);
        if (!m) bad(S, "scene.add: the first is a model: local dragon = assets.model(\"assets/dragon.glb\"), above the functions");
        if (lua_isnoneornil(S, 2)) bad(S, "scene.add: where? scene.add(model, { place = { ahead = { 40, 80 } } }) or { place = { at = vector.create(x, y, z) } }");
        luaL_checktype(S, 2, LUA_TTABLE);
        keys(S, 2, "scene.add", { "place", "size", "facing", "pitch", "roll", "alpha", "tint", "target", "faces_you", "material", "values", "in_view", "rises", "label", "label_tint", "label_size", "label_alpha", "through", "margin", "solid" });
        if (h.things.size() >= (size_t)wire::kMostItems) bad(S, "scene.add: there are " + std::to_string(wire::kMostItems) + " things already, and that is the most there can be");
        Thing t;
        t.model = *m;
        t.size = (*m)->side;
        for (const char* k : { "size", "facing", "pitch", "roll", "alpha", "tint", "target", "faces_you", "material", "values", "in_view", "rises", "label", "label_tint", "label_size", "label_alpha", "through", "margin", "solid" }) {
            lua_getfield(S, 2, k);
            if (!lua_isnil(S, -1)) h.set(S, t, k, lua_gettop(S));
            lua_pop(S, 1);
        }
        lua_getfield(S, 2, "place");
        if (!lua_istable(S, -1)) bad(S, "scene.add: \"place\" is missing. Write place = { ahead = { 40, 80 } } or place = { at = vector.create(x, y, z) }");
        const int p = lua_gettop(S);
        lua_getfield(S, p, "at");
        if (!lua_isnil(S, -1)) {
            keys(S, p, "scene.add: place", { "at", "facing" });
            t.pos = place(S, lua_gettop(S), "place.at");
            lua_getfield(S, p, "facing");
            if (!lua_isnil(S, -1)) t.facing = angle(S, lua_gettop(S), "place.facing");
            lua_pop(S, 1);
            t.up = true;
        } else {
            keys(S, p, "scene.add: place", { "ahead", "spread", "clear_of_home", "clear_of_me", "turn", "up" });
            lua_pushvalue(S, p);
            t.ask = lua_ref(S, -1);
            lua_pop(S, 1);
        }
        lua_settop(S, 2);
        t.id = h.next_thing++;
        *(uint32_t*)lua_newuserdatatagged(S, sizeof(uint32_t), kThingTag) = t.id;
        luaL_getmetatable(S, "scene.thing");
        lua_setmetatable(S, -2);
        lua_getref(S, h.thing_ref);
        lua_pushvalue(S, -2);
        lua_rawseti(S, -2, (int)t.id);
        lua_pop(S, 1);
        const uint32_t id = t.id;
        h.things[id] = t;
        if (t.ask) { h.here(S); h.find_place(S, h.things[id]); }
        return 1;
    }
    static Quat turned(const Thing& t) { return turned(t.facing, t.pitch, t.roll); }
    static Quat turned(double facing, double pitch, double roll) {   // in the goggles' axes
        const double y[3] = { 0, 0, facing * kDeg }, p[3] = { 0, pitch * kDeg, 0 }, r[3] = { roll * kDeg, 0, 0 };
        return motion::qmul(motion::qmul(motion::qexp(y), motion::qexp(p)), motion::qexp(r));
    }
    static V3 to_middle(const Thing& t) {              // from its pos, in the script's axes
        const Quat q = turned(t);
        const double k = t.size / t.model->side;
        const Quat v = motion::qmul(motion::qmul(q, { 0, t.model->middle[0] * k, t.model->middle[1] * k, t.model->middle[2] * k }), motion::qconj(q));
        return { v.y, v.x, -v.z };
    }
    // A place ahead is the goggles' to find: they know the field. True: it has one now.
    bool find_place(lua_State* S, Thing& t) {
        lua_newtable(S);
        lua_getref(S, t.ask);
        lua_setfield(S, -2, "place");
        lua_pushnumber(S, std::min(12.0, std::max(0.3, t.model->radius * t.size / t.model->side)));
        lua_setfield(S, -2, "radius");
        std::string s = "Q scene.place ";
        Wire::write(S, -1, &handles, &s);
        lua_pop(S, 1);
        say(s);
        const int n = give(S);
        const bool ok = n == 2 && lua_isvector(S, -2) && lua_isnumber(S, -1);
        if (ok) {
            const float* v = lua_tovector(S, -2);
            if (!t.own_facing) t.facing = lua_tonumber(S, -1);
            const V3 off = to_middle(t);               // (its middle goes there, wherever its file has its zero)
            t.pos = { v[0] - off.x, v[1] - off.y, v[2] - off.z };
            t.up = true;
            lua_unref(S, t.ask);
            t.ask = 0;
        } else t.try_at = now + 0.25;
        lua_pop(S, n);
        return ok;
    }
    void take_away(uint32_t id) {
        const auto it = things.find(id);
        if (it == things.end()) return;
        copies -= it->second.crowd.size();
        if (it->second.ask) lua_unref(L, it->second.ask);
        if (it->second.data) lua_unref(L, it->second.data);
        things.erase(it);
        lua_getref(L, thing_ref);
        lua_pushnil(L);
        lua_rawseti(L, -2, (int)id);
        lua_pop(L, 1);
    }
    static int l_scene_remove(lua_State* S) {
        Host& h = of(S);
        if (const Thing* t = h.thing(S, 1)) h.take_away(t->id);
        return 0;
    }
    static int l_scene_clear(lua_State* S) { of(S).clear(); return 0; }
    void clear() { front.on = 0; while (!things.empty()) take_away(things.begin()->first); }
    // scene.front{ from, way, at, speed, soft, ... }, or nil: what "rises" is coming up behind it. In every picture, or once: it goes on by itself.
    wire::Front front{};
    double front_t = 0;
    static int l_scene_front(lua_State* S) {
        Host& h = of(S);
        lua_settop(S, 1);
        if (lua_isnil(S, 1)) { h.front.on = 0; return 0; }
        luaL_checktype(S, 1, LUA_TTABLE);
        keys(S, 1, "scene.front", { "from", "way", "at", "speed", "soft", "lean", "foot", "rise", "slow", "near", "free", "light" });
        const auto vec = [&](const char* k, V3 o, bool must) {
            lua_getfield(S, 1, k);
            const float* v = lua_tovector(S, -1);
            if (!v && (must || !lua_isnil(S, -1))) bad(S, std::string("scene.front: \"") + k + "\" is a vector: vector.create(x, y, z)");
            if (v) o = { v[0], v[1], v[2] };
            lua_pop(S, 1);
            return o;
        };
        const auto num = [&](const char* k, double o, double lo, double hi) {
            lua_getfield(S, 1, k);
            if (!lua_isnil(S, -1)) {
                const double v = lua_type(S, -1) == LUA_TNUMBER ? lua_tonumber(S, -1) : NAN;
                if (!(v >= lo && v <= hi)) { char b[120]; std::snprintf(b, sizeof(b), "scene.front: \"%s\" is a number from %g to %g", k, lo, hi); bad(S, b); }
                o = v;
            }
            lua_pop(S, 1);
            return o;
        };
        const V3 from = vec("from", {}, true), way = vec("way", {}, true), light = vec("light", { 1, 1, 1 }, false);
        for (double c : { from.x, from.y, from.z }) if (!(std::fabs(c) <= kFarM)) bad(S, "scene.front: \"from\" is no place within 5 km of the take-off");
        const double l = std::sqrt(way.x * way.x + way.y * way.y + way.z * way.z);
        if (!(l > 1e-6 && l < 1e6)) bad(S, "scene.front: \"way\" is the way it goes, and not 0");
        for (double c : { light.x, light.y, light.z }) if (!(c >= 0 && c <= 1)) bad(S, "scene.front: \"light\" is a vector of red, green and blue, each from 0 to 1");
        wire::Front f{};
        f.on = 1;
        f.o[0] = (float)from.y; f.o[1] = (float)from.x; f.o[2] = (float)-from.z;
        f.n[0] = (float)(way.y / l); f.n[1] = (float)(way.x / l); f.n[2] = (float)(-way.z / l);
        f.at = (float)num("at", 0, -10000, 10000);
        f.speed = (float)num("speed", 0, 0, 500);
        f.soft = (float)num("soft", 8, 0.5, 200);
        f.lean = (float)num("lean", 1, 0, 10);
        f.foot = (float)-num("foot", from.z, -5000, 5000);
        f.rise = (float)num("rise", 2, 0, 100);
        f.slow = (float)num("slow", 0, 0, 1000);
        f.by = (float)num("near", 8, 0, 500);
        f.free = (float)num("free", std::max(25.0, f.by + 1.0), f.by + 0.1, 1000);
        f.light[0] = (float)light.x; f.light[1] = (float)light.y; f.light[2] = (float)light.z;
        h.front = f;
        h.front_t = h.now;
        return 0;
    }
    static int l_scene_count(lua_State* S) { lua_pushinteger(S, (int)of(S).things.size()); return 1; }
    static int l_look_at(lua_State* S) {
        Host& h = of(S);
        Thing* t = h.thing(S, 1);
        const V3 to = place(S, 2, "look_at");
        if (!t) return 0;
        const double x = to.x - t->pos.x, y = to.y - t->pos.y, z = to.z - t->pos.z, g = std::hypot(x, y);
        if (g > 1e-6) t->facing = std::fmod(std::atan2(x, y) / kDeg + 360, 360);
        if (g > 1e-6 || std::fabs(z) > 1e-6) t->pitch = std::atan2(z, g) / kDeg;
        return 0;
    }

    // ---- what plays

    static int l_play_clip(lua_State* S) {             // thing:play("fly", { loop = true, speed = 1, from = 0 })
        Host& h = of(S);
        Thing* t = h.thing(S, 1);
        const std::string name = luaL_checkstring(S, 2);
        lua_settop(S, 3);
        bool loop = false, apart = false;
        double speed = 1, from = 0;
        if (!lua_isnil(S, 3)) {
            luaL_checktype(S, 3, LUA_TTABLE);
            keys(S, 3, "play", { "loop", "speed", "from", "apart" });
            for (const auto& k : { std::make_pair("loop", &loop), std::make_pair("apart", &apart) }) {
                lua_getfield(S, 3, k.first);
                if (!lua_isnil(S, -1)) *k.second = yes(S, lua_gettop(S), k.first);
                lua_pop(S, 1);
            }
            lua_getfield(S, 3, "speed");
            if (!lua_isnil(S, -1)) speed = number(S, lua_gettop(S), "speed", 0, 20);
            lua_getfield(S, 3, "from");
            if (!lua_isnil(S, -1)) from = number(S, lua_gettop(S), "from", 0, 3600);
            lua_pop(S, 2);
        }
        if (!t) return 0;
        std::string all;
        for (size_t i = 0; i < t->model->clip.size(); i++) {
            all += (all.empty() ? "" : ", ") + t->model->clip[i].name;
            if (t->model->clip[i].name != name) continue;
            t->clip = (int)i + 1;
            t->clip_t = h.now;
            t->clip_from = from;
            t->speed = speed;
            t->loop = loop;
            t->apart = apart;
            return 0;
        }
        bad(S, "play: this model has no animation \"" + name.substr(0, 40) + "\". Its animations: " + (all.empty() ? "none" : all));
    }
    static int l_stop_clip(lua_State* S) { if (Thing* t = of(S).thing(S, 1)) t->clip = 0; return 0; }
    double played(const Thing& t) const {              // how far into it
        const double s = t.model->clip[(size_t)t.clip - 1].seconds, x = t.clip_from + std::max(0.0, now - t.clip_t) * t.speed;
        return t.loop && s > 0 ? std::fmod(x, s) : std::min(x, s);
    }
    static void push_playing(lua_State* S, const Host& h, const Thing& t) {
        if (!t.clip || (!t.loop && h.played(t) >= t.model->clip[(size_t)t.clip - 1].seconds)) lua_pushnil(S);
        else lua_pushstring(S, t.model->clip[(size_t)t.clip - 1].name.c_str());
    }
    static void push_values(lua_State* S, const Thing& t) {
        lua_newtable(S);
        if (t.look)
            for (const auto& v : t.look->value) {
                if (v.n == 3) lua_pushvector(S, t.value[v.at], t.value[v.at + 1], t.value[v.at + 2]);
                else lua_pushnumber(S, t.value[v.at]);
                lua_setfield(S, -2, v.name.c_str());
            }
    }
    static void push_material(lua_State* S, const Thing& t) {
        if (!t.look) { lua_pushnil(S); return; }
        *(const Look**)lua_newuserdatatagged(S, sizeof(Look*), kLookTag) = t.look;
        luaL_getmetatable(S, "shader");
        lua_setmetatable(S, -2);
    }

    // ---- many of one model (scene.many)

    static int l_scene_many(lua_State* S) {
        Host& h = of(S);
        const Loaded* const* m = (const Loaded* const*)lua_touserdatatagged(S, 1, kModelTag);
        if (!m) bad(S, "scene.many: the first is a model: scene.many(bird, 200)");
        const int n = luaL_checkinteger(S, 2);
        lua_settop(S, 3);
        if (n < 1 || h.copies + (size_t)std::max(0, n) > (size_t)wire::kMostCopies) bad(S, "scene.many: " + std::to_string(n) + " more, and " + std::to_string(h.copies) + " are there: " + std::to_string(wire::kMostCopies) + " in all crowds together is the most");
        if (h.things.size() >= (size_t)wire::kMostItems) bad(S, "scene.many: there are " + std::to_string(wire::kMostItems) + " things already, and that is the most there can be");
        Thing t;
        t.model = *m;
        t.size = (*m)->side;
        if (!lua_isnil(S, 3)) {
            luaL_checktype(S, 3, LUA_TTABLE);
            keys(S, 3, "scene.many", { "size", "alpha", "tint", "faces_you", "rises", "material", "values" });
            for (const char* k : { "size", "alpha", "tint", "faces_you", "rises", "material", "values" }) {
                lua_getfield(S, 3, k);
                if (!lua_isnil(S, -1)) h.set(S, t, k, lua_gettop(S));
                lua_pop(S, 1);
            }
        }
        t.crowd.resize((size_t)n);
        h.copies += (size_t)n;
        t.up = true;
        t.id = h.next_thing++;
        *(uint32_t*)lua_newuserdatatagged(S, sizeof(uint32_t), kThingTag) = t.id;
        luaL_getmetatable(S, "scene.crowd");
        lua_setmetatable(S, -2);
        lua_getref(S, h.thing_ref);
        lua_pushvalue(S, -2);
        lua_rawseti(S, -2, (int)t.id);
        lua_pop(S, 1);
        const uint32_t id = t.id;
        h.things[id] = std::move(t);
        return 1;
    }
    static One* one(lua_State* S, Thing* t) {          // the one that is meant; null: the crowd is gone
        const int i = luaL_checkinteger(S, 2);
        if (!t) return nullptr;
        if (i < 1 || i > (int)t->crowd.size()) bad(S, "there is no number " + std::to_string(i) + " in this crowd: 1 to " + std::to_string(t->crowd.size()));
        return &t->crowd[(size_t)i - 1];
    }
    static int l_crowd_put(lua_State* S) {             // crowd:put(i, pos, facing, size, pitch, roll)
        One* o = one(S, of(S).thing(S, 1));
        const V3 p = place(S, 3, "pos");
        lua_settop(S, 7);
        if (!o) return 0;
        const bool turns = !lua_isnil(S, 4) || !lua_isnil(S, 6) || !lua_isnil(S, 7);
        if (!lua_isnil(S, 4)) o->facing = angle(S, 4, "facing");
        if (!lua_isnil(S, 5)) o->size = number(S, 5, "size", 0.01, 1000);
        if (!lua_isnil(S, 6)) o->pitch = angle(S, 6, "pitch");
        if (!lua_isnil(S, 7)) o->roll = angle(S, 7, "roll");
        o->pos = p;
        if (!o->up) o->t0 = o->t1 = -1;
        o->up = true;
        if (turns) {
            const Quat q = turned(o->facing, o->pitch, o->roll);
            const double c[4] = { q.w, q.x, q.y, q.z };
            for (int k = 0; k < 4; k++) o->turn[k] = (int16_t)std::lround(std::clamp(c[k], -1.0, 1.0) * 32767);
        }
        return 0;
    }
    static int l_crowd_paint(lua_State* S) {           // crowd:paint(i, tint, alpha)
        One* o = one(S, of(S).thing(S, 1));
        lua_settop(S, 4);
        const float* v = lua_isnil(S, 3) ? nullptr : lua_tovector(S, 3);
        if (!lua_isnil(S, 3) && (!v || !(v[0] >= 0 && v[1] >= 0 && v[2] >= 0 && v[0] <= 3.9f && v[1] <= 3.9f && v[2] <= 3.9f))) bad(S, "paint: the second is a vector of red, green and blue: 1 leaves the colour as it is, 3.9 is the most");
        const double a = lua_isnil(S, 4) ? -1 : number(S, 4, "alpha", 0, 1);
        if (!o) return 0;
        if (v) o->tint = { v[0], v[1], v[2] };
        if (a >= 0) o->alpha = a;
        return 0;
    }
    static int l_crowd_hide(lua_State* S) { if (One* o = one(S, of(S).thing(S, 1))) o->up = false; return 0; }
    static int l_crowd_pos(lua_State* S) {
        const One* o = one(S, of(S).thing(S, 1));
        if (o && o->up) lua_pushvector(S, (float)o->pos.x, (float)o->pos.y, (float)o->pos.z); else lua_pushnil(S);
        return 1;
    }
    static void push_rises(lua_State* S, const Thing& t) { if (t.edges) lua_pushstring(S, "edges"); else lua_pushboolean(S, t.rises); }
    static int l_crowd_get(lua_State* S) {
        Host& h = of(S);
        const Thing* t = h.thing(S, 1);
        const std::string k = luaL_checkstring(S, 2);
        const std::pair<const char*, lua_CFunction> all[] = { { "put", l_crowd_put }, { "paint", l_crowd_paint }, { "hide", l_crowd_hide }, { "pos", l_crowd_pos }, { "play", l_play_clip }, { "stop", l_stop_clip }, { "remove", l_scene_remove } };
        for (const auto& f : all) if (k == f.first) { lua_pushcfunction(S, f.second, f.first); return 1; }
        if (k == "gone") { lua_pushboolean(S, !t); return 1; }
        if (!t) { lua_pushnil(S); return 1; }
        if (k == "count") lua_pushinteger(S, (int)t->crowd.size());
        else if (k == "size") lua_pushnumber(S, t->size);
        else if (k == "alpha") lua_pushnumber(S, t->alpha);
        else if (k == "tint") lua_pushvector(S, (float)t->tint.x, (float)t->tint.y, (float)t->tint.z);
        else if (k == "faces_you") lua_pushboolean(S, t->faces_you);
        else if (k == "rises") push_rises(S, *t);
        else if (k == "material") push_material(S, *t);
        else if (k == "values") push_values(S, *t);
        else if (k == "playing") push_playing(S, h, *t);
        else if (k == "data") {
            Thing& own = h.things[t->id];
            if (!own.data) { lua_newtable(S); own.data = lua_ref(S, -1); }
            else lua_getref(S, own.data);
        } else bad(S, "a crowd has no \"" + k + "\". It has: put(i, pos, facing, size, pitch, roll), paint(i, tint, alpha), hide(i), pos(i), count, size, alpha, tint, faces_you, rises, material, values, playing, gone, data, play(), stop(), remove()");
        return 1;
    }
    static int l_crowd_set(lua_State* S) {
        Host& h = of(S);
        Thing* t = h.thing(S, 1);
        const std::string k = luaL_checkstring(S, 2);
        bool ok = false;
        for (const char* n : { "size", "alpha", "tint", "faces_you", "rises", "material", "values" }) ok = ok || k == n;
        if (!ok) bad(S, "a crowd's \"" + k.substr(0, 40) + "\" cannot be set. What can, for all of it: size, alpha, tint, faces_you, rises, material, values. For one of it: put(i, pos, facing), paint(i, tint), hide(i)");
        if (t) h.set(S, *t, k, 3);
        return 0;
    }

    static void push_axis(lua_State* S, const Quat& q, double x, double y, double z) {
        const Quat v = motion::qmul(motion::qmul(q, { 0, x, y, z }), motion::qconj(q));
        lua_pushvector(S, (float)v.y, (float)v.x, (float)-v.z);
    }
    static int l_thing_get(lua_State* S) {
        Host& h = of(S);
        const Thing* t = h.thing(S, 1);
        const std::string k = luaL_checkstring(S, 2);
        if (k == "remove") { lua_pushcfunction(S, l_scene_remove, "remove"); return 1; }
        if (k == "look_at") { lua_pushcfunction(S, l_look_at, "look_at"); return 1; }
        if (k == "play") { lua_pushcfunction(S, l_play_clip, "play"); return 1; }
        if (k == "stop") { lua_pushcfunction(S, l_stop_clip, "stop"); return 1; }
        if (k == "gone") { lua_pushboolean(S, !t); return 1; }
        if (k == "up") { lua_pushboolean(S, t && t->up); return 1; }
        if (!t) { lua_pushnil(S); return 1; }
        if (k == "pos") { if (t->up) lua_pushvector(S, (float)t->pos.x, (float)t->pos.y, (float)t->pos.z); else lua_pushnil(S); }
        else if (k == "middle") { const V3 o = to_middle(*t); if (t->up) lua_pushvector(S, (float)(t->pos.x + o.x), (float)(t->pos.y + o.y), (float)(t->pos.z + o.z)); else lua_pushnil(S); }
        else if (k == "dist") lua_pushnumber(S, t->up ? std::sqrt(std::pow(t->pos.x - h.quad.x, 2) + std::pow(t->pos.y - h.quad.y, 2) + std::pow(t->pos.z - h.quad.z, 2)) : 0);
        else if (k == "facing") lua_pushnumber(S, t->facing);
        else if (k == "pitch") lua_pushnumber(S, t->pitch);
        else if (k == "roll") lua_pushnumber(S, t->roll);
        else if (k == "size") lua_pushnumber(S, t->size);
        else if (k == "alpha") lua_pushnumber(S, t->alpha);
        else if (k == "tint") lua_pushvector(S, (float)t->tint.x, (float)t->tint.y, (float)t->tint.z);
        else if (k == "target") { if (t->dot) lua_pushstring(S, "dot"); else lua_pushboolean(S, t->target); }
        else if (k == "faces_you") lua_pushboolean(S, t->faces_you);
        else if (k == "in_view") lua_pushboolean(S, t->in_view);
        else if (k == "rises") push_rises(S, *t);
        else if (k == "label") { if (t->label.empty()) lua_pushnil(S); else lua_pushstring(S, t->label.c_str()); }
        else if (k == "label_tint") lua_pushvector(S, (float)t->label_tint.x, (float)t->label_tint.y, (float)t->label_tint.z);
        else if (k == "label_size") lua_pushnumber(S, t->label_size);
        else if (k == "label_alpha") lua_pushnumber(S, t->label_alpha);
        else if (k == "margin") lua_pushnumber(S, h.margin(*t));
        else if (k == "through") {
            if (!t->through) lua_pushnil(S);
            else if (!t->through_tall) lua_pushnumber(S, t->through);
            else { lua_newtable(S); lua_pushnumber(S, t->through); lua_rawseti(S, -2, 1); lua_pushnumber(S, t->through_tall); lua_rawseti(S, -2, 2); }
        } else if (k == "solid") { if (t->ball > 0) lua_pushnumber(S, t->ball); else lua_pushboolean(S, is_solid(*t)); }
        else if (k == "material") push_material(S, *t);
        else if (k == "values") push_values(S, *t);
        else if (k == "playing") push_playing(S, h, *t);
        else if (k == "forward") push_axis(S, turned(*t), 1, 0, 0);
        else if (k == "right") push_axis(S, turned(*t), 0, 1, 0);
        else if (k == "above") push_axis(S, turned(*t), 0, 0, -1);
        else if (k == "data") {
            Thing& own = h.things[t->id];
            if (!own.data) { lua_newtable(S); own.data = lua_ref(S, -1); }
            else lua_getref(S, own.data);
        } else bad(S, "a thing has no \"" + k + "\". It has: pos, middle, dist, facing, pitch, roll, size, alpha, tint, target, through, margin, solid, faces_you, in_view, rises, label, label_tint, label_size, label_alpha, material, values, playing, forward, right, above, up, gone, data, look_at(), play(), stop(), remove()");
        return 1;
    }
    static int l_thing_set(lua_State* S) {
        Host& h = of(S);
        Thing* t = h.thing(S, 1);
        const std::string k = luaL_checkstring(S, 2);
        Thing spare;                                   // (it is gone: what is written is still looked at)
        if (!t && (k == "values" || k == "material")) return 0;
        if (!h.set(S, t ? *t : spare, k, 3)) bad(S, "a thing's \"" + k + "\" cannot be set. What can: pos, facing, pitch, roll, size, alpha, tint, target, through, margin, solid, faces_you, in_view, rises, label, label_tint, label_size, label_alpha, material, values. Your own values go into thing.data");
        return 0;
    }

    // ---- flown through, flown into, in the way, near

    double margin(const Thing& t) const { return t.margin >= 0 ? t.margin : indoor ? kMarginInM : kMarginM; }
    static bool is_solid(const Thing& t) { return t.solid > 0 || (t.solid < 0 && t.model && !t.model->hit.empty()); }
    static const Tris& shape(const Loaded& m) {        // what is drawn of it
        if (!m.drawn) {
            auto t = std::make_shared<Tris>();
            const auto at = [&](uint32_t f, float* o) { const V3& c = m.corner[f]; o[0] = (float)c.y; o[1] = (float)c.x; o[2] = (float)-c.z; };
            for (size_t i = 0; i + 2 < m.face.size(); i += 3) {
                float c[3][3];
                for (size_t k = 0; k < 3; k++) at(m.face[i + k], c[k]);
                t->add(c[0], c[1], c[2]);
            }
            t->build();
            m.drawn = t;
        }
        return *m.drawn;
    }
    static std::vector<std::pair<const char*, const Tris*>> solids(const Thing& t) {
        std::vector<std::pair<const char*, const Tris*>> all;
        for (const auto& p : t.model->hit) all.push_back({ p.name.c_str(), p.at.get() });
        if (all.empty()) all.push_back({ "", &shape(*t.model) });
        return all;
    }
    static double metres(const Thing& t) { return t.size / t.model->side; }   // one of its own
    // A place as this thing sees it, in its own metres; and back.
    static void as_it_sees(const Thing& t, const V3& w, double* o) {
        const Quat q = turned(t), v = motion::qmul(motion::qmul(motion::qconj(q), { 0, w.y - t.pos.y, w.x - t.pos.x, t.pos.z - w.z }), q);
        const double k = metres(t);
        o[0] = v.x / k; o[1] = v.y / k; o[2] = v.z / k;
    }
    static V3 from_it(const Thing& t, const double* p, bool way = false) {
        const Quat q = turned(t), v = motion::qmul(motion::qmul(q, { 0, p[0], p[1], p[2] }), motion::qconj(q));
        const double k = way ? 1 : metres(t);
        return { (way ? 0 : t.pos.x) + v.y * k, (way ? 0 : t.pos.y) + v.x * k, (way ? 0 : t.pos.z) - v.z * k };
    }
    struct Met { double at = 0, off = 0; bool front = false; };
    // From a to b, both as the thing sees them: through that opening? more: so far past its edge counts too.
    static bool crosses(const Tris& g, const double* a, const double* b, double more, Met* m) {
        double n[3], d[3], len = 0, t = 0;
        for (int k = 0; k < 3; k++) d[k] = b[k] - a[k];
        if (!g.across(n)) {                            // (it is no flat opening but a space: into it)
            if (!g.ray(a, d, 1, &t, n)) return false;
            m->front = d[0] * n[0] + d[1] * n[1] + d[2] * n[2] < 0;
        } else {
            double side = 0;
            for (int k = 0; k < 3; k++) { len += n[k] * d[k]; side += n[k] * (g.centre[k] - a[k]); }
            if (std::fabs(len) < 1e-12) return false;
            t = side / len;
            if (t < 0 || t >= 1) return false;
            const double p[3] = { a[0] + d[0] * t, a[1] + d[1] * t, a[2] + d[2] * t };
            if (g.dist(p, more + 1e-3) > more + 1e-6 && !g.ray(a, d, 1, &t)) return false;
            m->front = len < 0;
        }
        m->at = t;
        m->off = std::sqrt(std::pow(a[0] + d[0] * t - g.centre[0], 2) + std::pow(a[1] + d[1] * t - g.centre[1], 2) + std::pow(a[2] + d[2] * t - g.centre[2], 2));
        return true;
    }
    static bool crosses(const Thing& t, const double* a, const double* b, double more, Met* m) {   // the script's own opening, across the way it faces
        const double k = metres(t), dx = b[0] - a[0];
        if (std::fabs(dx) < 1e-12) return false;
        const double at = (t.model->middle[0] - a[0]) / dx;
        if (at < 0 || at >= 1) return false;
        const double y = (a[1] + (b[1] - a[1]) * at - t.model->middle[1]) * k, z = (a[2] + (b[2] - a[2]) * at - t.model->middle[2]) * k;
        if (t.through_tall > 0 ? std::fabs(y) > t.through / 2 + more || std::fabs(z) > t.through_tall / 2 + more : std::hypot(y, z) > t.through + more) return false;
        m->at = at;
        m->off = std::hypot(y, z) / k;
        m->front = dx < 0;
        return true;
    }
    // What the quad did between the last picture and this one, thing by thing. (pos: where the quad is.)
    void touches() {
        std::vector<uint32_t> ids;
        for (const auto& e : things)
            if (e.second.up && !e.second.in_view && e.second.crowd.empty() && (e.second.through > 0 || !e.second.model->gate.empty() || is_solid(e.second))) ids.push_back(e.first);
            else things[e.first].seen = false;
        for (uint32_t id : ids) {
            const auto it = things.find(id);
            if (it == things.end()) continue;
            Thing& t = it->second;
            double a[3], b[3];
            as_it_sees(t, quad, b);
            std::copy(t.was, t.was + 3, a);
            const double k = metres(t);
            const double went = std::sqrt(std::pow(b[0] - a[0], 2) + std::pow(b[1] - a[1], 2) + std::pow(b[2] - a[2], 2)) * k;
            const bool looked = t.seen && t.was_size == t.size && went < 25;   // (farther in one picture: it, or the quad, was put somewhere else)
            t.seen = true;
            t.was_size = t.size;
            std::copy(b, b + 3, t.was);
            if (looked && went > 1e-6) {
                struct Pass { std::string part; Met m; };
                std::vector<Pass> all;
                Met m;
                const double more = margin(t);
                if (t.through > 0 && crosses(t, a, b, more, &m)) all.push_back({ "", m });
                for (const auto& g : t.model->gate) if (crosses(*g.at, a, b, more / k, &m)) all.push_back({ g.name, m });
                for (const Pass& p : all) {
                    const auto had = t.passed.find(p.part);
                    if (had != t.passed.end() && now >= had->second && now - had->second < 0.5) continue;   // (one that hovers in it)
                    t.passed[p.part] = now;
                    double at[3];
                    for (int c = 0; c < 3; c++) at[c] = a[c] + (b[c] - a[c]) * p.m.at;
                    tell(id, "pass", p.part, from_it(t, at), &p.m, k);
                    if (!things.count(id)) break;      // (the script took it away)
                }
            }
            const auto still = things.find(id);
            if (still == things.end() || &still->second != &t || !is_solid(t)) continue;
            // Into it: through its side, or within the quad's own size of it.
            bool in = false;
            std::string part;
            double at[3] = { b[0], b[1], b[2] };
            const double r = kQuadM / k, far = t.touching ? r + 0.2 / k : r;
            if (t.ball > 0) {
                const double* c = t.model->middle;
                double w[3] = { b[0], b[1], b[2] };
                if (looked) {                          // the nearest it came
                    double dd = 0, dc = 0;
                    for (int q = 0; q < 3; q++) { dd += (b[q] - a[q]) * (b[q] - a[q]); dc += (b[q] - a[q]) * (c[q] - a[q]); }
                    const double s = dd > 0 ? std::clamp(dc / dd, 0.0, 1.0) : 1;
                    for (int q = 0; q < 3; q++) w[q] = a[q] + (b[q] - a[q]) * s;
                }
                in = std::sqrt(std::pow(w[0] - c[0], 2) + std::pow(w[1] - c[1], 2) + std::pow(w[2] - c[2], 2)) * k < t.ball + far * k;
                std::copy(w, w + 3, at);
            } else
                for (const auto& s : solids(t)) {
                    double way[3], when = 1;
                    for (int q = 0; q < 3; q++) way[q] = b[q] - a[q];
                    const bool cut = looked && went > 1e-6 && s.second->ray(a, way, 1, &when);
                    if (!cut && s.second->dist(b, far) >= far) continue;
                    in = true;
                    part = s.first;
                    if (cut) for (int q = 0; q < 3; q++) at[q] = a[q] + way[q] * when;
                    break;
                }
            const bool was = t.touching;
            t.touching = in;
            if (in && !was) tell(id, "hit", part, from_it(t, at), nullptr, k);
        }
    }
    // mode.pass(thing, how), mode.hit(thing, how)
    void tell(uint32_t id, const char* name, const std::string& part, const V3& at, const Met* m, double k) {
        if (!mode_ref) return;
        lua_getref(L, mode_ref);
        lua_rawgetfield(L, -1, name);
        lua_remove(L, -2);
        const bool heard = lua_isfunction(L, -1);
        say(std::string("J ") + name + " #" + std::to_string(id) + (part.empty() ? "" : " \"" + part + "\"") + (heard ? "" : " (there is no mode." + std::string(name) + ")"));
        if (!heard) { lua_pop(L, 1); return; }
        push_thing(L, id);
        lua_newtable(L);
        lua_pushstring(L, part.c_str()); lua_setfield(L, -2, "part");
        lua_pushvector(L, (float)at.x, (float)at.y, (float)at.z); lua_setfield(L, -2, "pos");
        if (m) {
            lua_pushboolean(L, m->front); lua_setfield(L, -2, "front");
            lua_pushnumber(L, m->off * k); lua_setfield(L, -2, "off");
        }
        budget();
        if (!vm.call(2, 0)) over();
    }
    static V3 vec_of(lua_State* S, int idx, const char* what) {
        const float* v = lua_tovector(S, idx);
        if (!v || !std::isfinite(v[0] + v[1] + v[2])) bad(S, what);
        return { v[0], v[1], v[2] };
    }
    // scene.ray(from, way[, length[, not_this]]): the first thing in the way: the thing, where, how far, which part. Nothing: nil.
    static int l_scene_ray(lua_State* S) {
        Host& h = of(S);
        const char* const how = "scene.ray(from, way, length): from is a place and way a direction, both vectors";
        const V3 o = vec_of(S, 1, how), w = vec_of(S, 2, how);
        const double l = std::sqrt(w.x * w.x + w.y * w.y + w.z * w.z);
        if (l < 1e-9) bad(S, "scene.ray: its direction is nothing (0, 0, 0)");
        const double most = lua_isnoneornil(S, 3) ? l : luaL_checknumber(S, 3);
        if (!(most > 0 && most <= 2 * kFarM)) bad(S, "scene.ray: a length is over 0 and no more than 10000 m");
        const Thing* spare = lua_isnoneornil(S, 4) ? nullptr : h.thing(S, 4);
        const V3 end{ o.x + w.x / l * most, o.y + w.y / l * most, o.z + w.z / l * most };
        double best = 1;
        const Thing* found = nullptr;
        std::string part;
        for (const auto& e : h.things) {
            const Thing& t = e.second;
            if (!t.up || t.in_view || &t == spare || !t.crowd.empty() || t.solid == 0) continue;
            double a[3], b[3], d[3], s[3], when = 0;
            as_it_sees(t, o, a);
            as_it_sees(t, end, b);
            double dd = 0, ds = 0, ss = 0;
            const bool ball = t.ball > 0;
            const double r = ball ? t.ball / metres(t) : 0;
            for (int k = 0; k < 3; k++) { d[k] = b[k] - a[k]; s[k] = a[k] - t.model->middle[k]; dd += d[k] * d[k]; ds += d[k] * s[k]; ss += s[k] * s[k]; }
            if (ball) {
                const double in = ds * ds - dd * (ss - r * r);
                if (in < 0) continue;
                when = ss <= r * r ? 0 : (-ds - std::sqrt(in)) / dd;
                if (when < 0 || when > best) continue;
                best = when;
                found = &t;
                part.clear();
                continue;
            }
            for (const auto& q : solids(t))
                if (q.second->ray(a, d, best, &when)) { best = when; found = &t; part = q.first; }
        }
        if (!found) { lua_pushnil(S); return 1; }
        h.push_thing(S, found->id);
        lua_pushvector(S, (float)(o.x + (end.x - o.x) * best), (float)(o.y + (end.y - o.y) * best), (float)(o.z + (end.z - o.z) * best));
        lua_pushnumber(S, best * most);
        lua_pushstring(S, part.c_str());
        return 4;
    }
    // scene.near(place, radius): what has its middle there, the nearest first; and how far each is.
    static int l_scene_near(lua_State* S) {
        Host& h = of(S);
        const V3 p = vec_of(S, 1, "scene.near(place, radius): place is a vector, as drone.pos is");
        const double r = luaL_checknumber(S, 2);
        if (!(r >= 0)) bad(S, "scene.near: a radius is 0 or more");
        std::vector<std::pair<double, uint32_t>> all;
        for (const auto& e : h.things) {
            const Thing& t = e.second;
            if (!t.up || t.in_view || !t.crowd.empty()) continue;
            const V3 o = to_middle(t);
            const double d = std::sqrt(std::pow(t.pos.x + o.x - p.x, 2) + std::pow(t.pos.y + o.y - p.y, 2) + std::pow(t.pos.z + o.z - p.z, 2));
            if (d <= r) all.push_back({ d, t.id });
        }
        std::sort(all.begin(), all.end());
        lua_newtable(S);
        lua_newtable(S);
        for (size_t i = 0; i < all.size(); i++) {
            h.push_thing(S, all[i].second); lua_rawseti(S, -3, (int)i + 1);
            lua_pushnumber(S, all[i].first); lua_rawseti(S, -2, (int)i + 1);
        }
        return 2;
    }

    // ---- what is kept from one flight to the next: the script's global table "saved"

    void read_saved() {
        const auto f = files.find(kSavedFile);
        std::string why;
        lua_State* S = L;
        if (f == files.end() || f->second.empty() || !saved::read(S, f->second, &why)) {
            if (!why.empty()) say("P note: what was saved could not be read (" + why + "): it begins anew");
            lua_newtable(S);
        } else saved_text = f->second;
        lua_setglobal(S, "saved");
        files.erase(kSavedFile);
    }
    void write_saved() {
        lua_getglobal(L, "saved");
        std::string text, why;
        const bool ok = lua_istable(L, -1) ? saved::write(L, lua_gettop(L), &text, &why) : (why = "\"saved\" is no table any more", false);
        lua_pop(L, 1);
        if (!ok) {
            if (!saved_told) say("P note: nothing is saved: " + why);
            saved_told = true;
            return;
        }
        if (text == "{}" ? saved_text.empty() || saved_text == text : text == saved_text) return;
        std::memcpy(common->window, text.data(), text.size());
        say("Z saved " + std::to_string(text.size()));
        if (answer() == "true") saved_text = text;
    }

    // The list for the goggles, as things are now.
    uint32_t lists = 0;
    void publish() {
        send_meshes(L);
        if (things.empty() && !lists) return;
        lists++;
        wire::Slot& s = common->slot[(lists - 1) % wire::kSlots];
        uint32_t n = 0, copy = 0;
        for (auto& e : things) {
            Thing& t = e.second;
            if (!t.up) continue;
            const Quat q = turned(t);
            if (t.t1 < 0 || now < t.t1) { t.t0 = -1; t.t1 = now; }
            else if (now > t.t1) { t.t0 = t.t1; t.p0 = t.p1; t.q0 = t.q1; t.t1 = now; }
            t.p1 = t.pos;
            t.q1 = q;
            wire::Item& i = s.item[n++];
            i.id = t.id;
            i.model = t.model->id;
            i.flags = (t.target ? (uint32_t)wire::kTarget : 0u) | (t.faces_you ? (uint32_t)wire::kFacesYou : 0u) | (t.in_view ? (uint32_t)wire::kInView : 0u) | (t.dot ? (uint32_t)wire::kDot : 0u) | (t.rises ? (uint32_t)wire::kRises : 0u) | (t.edges ? (uint32_t)wire::kEdges : 0u);
            i.pos[0] = (float)t.pos.y; i.pos[1] = (float)t.pos.x; i.pos[2] = (float)-t.pos.z;
            i.turn[0] = (float)q.w; i.turn[1] = (float)q.x; i.turn[2] = (float)q.y; i.turn[3] = (float)q.z;
            for (int k = 0; k < 3; k++) i.vel[k] = i.spin[k] = 0;
            const double dt = t.t0 >= 0 ? t.t1 - t.t0 : 0;
            if (dt > 1e-4 && dt < 0.5) {
                const double v[3] = { (t.p1.y - t.p0.y) / dt, (t.p1.x - t.p0.x) / dt, -(t.p1.z - t.p0.z) / dt };
                if (v[0] * v[0] + v[1] * v[1] + v[2] * v[2] < 100.0 * 100.0)   // (faster: it was put somewhere else)
                    for (int k = 0; k < 3; k++) i.vel[k] = (float)v[k];
                Quat d = motion::qmul(q, motion::qconj(t.q0));
                if (d.w < 0) d = { -d.w, -d.x, -d.y, -d.z };
                const double sn = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z), a = 2 * std::atan2(sn, d.w);
                if (sn > 1e-9 && a / dt < 40 && a < 1.5) { i.spin[0] = (float)(d.x / sn * a / dt); i.spin[1] = (float)(d.y / sn * a / dt); i.spin[2] = (float)(d.z / sn * a / dt); }
            }
            i.size = (float)(t.size / t.model->side);
            i.alpha = (float)t.alpha;
            i.tint[0] = (float)t.tint.x; i.tint[1] = (float)t.tint.y; i.tint[2] = (float)t.tint.z;
            i.shader = t.look ? t.look->id : 0;
            std::copy(t.value, t.value + wire::kValues, i.value);
            std::memset(i.label, 0, sizeof(i.label));
            std::memcpy(i.label, t.label.data(), std::min(t.label.size(), sizeof(i.label) - 1));
            i.label_tint[0] = (float)t.label_tint.x; i.label_tint[1] = (float)t.label_tint.y; i.label_tint[2] = (float)t.label_tint.z;
            i.label_px = (float)t.label_size;
            i.label_alpha = (float)t.label_alpha;
            i.clip = (uint32_t)t.clip;
            i.clip_at = t.clip ? (float)played(t) : 0;
            i.clip_rate = (float)t.speed;
            if (t.loop) i.flags |= wire::kLoop;
            i.first = i.many = 0;
            if (t.crowd.empty()) continue;
            i.first = copy;
            const double whole = t.clip ? t.model->clip[(size_t)t.clip - 1].seconds : 0;
            for (size_t k = 0; k < t.crowd.size() && copy < (uint32_t)wire::kMostCopies; k++) {
                One& o = t.crowd[k];
                if (!o.up) continue;
                if (o.t1 < 0 || now < o.t1) { o.t0 = -1; o.t1 = now; }
                else if (now > o.t1) { o.t0 = o.t1; o.p0 = o.p1; o.t1 = now; }
                o.p1 = o.pos;
                wire::Copy& c = s.copy[copy++];
                c.pos[0] = (float)o.pos.y; c.pos[1] = (float)o.pos.x; c.pos[2] = (float)-o.pos.z;
                const double w = o.t0 >= 0 ? o.t1 - o.t0 : 0;
                const double v[3] = { o.p1.y - o.p0.y, o.p1.x - o.p0.x, o.p0.z - o.p1.z };
                const bool goes = w > 1e-4 && w < 0.5 && v[0] * v[0] + v[1] * v[1] + v[2] * v[2] < 1e4 * w * w;
                for (int z = 0; z < 3; z++) { c.vel[z] = goes ? (float)(v[z] / w) : 0; }
                std::copy(o.turn, o.turn + 4, c.turn);
                c.size = o.size > 0 ? (float)(o.size / t.size) : 1;
                c.clip_at = t.apart ? (float)(std::fmod((double)(k + 1) * 0.61803398875, 1.0) * whole) : 0;   // (spread over it, and no two that are neighbours close together)
                const double q[3] = { o.tint.x, o.tint.y, o.tint.z };
                for (int z = 0; z < 3; z++) c.tint[z] = (uint8_t)std::lround(std::clamp(q[z] * 64, 0.0, 255.0));
                c.tint[3] = (uint8_t)std::lround(o.alpha * 255);
            }
            i.many = copy - i.first;
            if (!i.many) n--;                          // (none of it is up)
        }
        s.t = now;
        s.front = front;
        s.front.at += (float)(front.speed * std::max(0.0, now - front_t));
        s.n = n;
        s.copies = copy;
        common->newest.store(lists, std::memory_order_release);
    }

    // The table on top of the stack, and every one in it: read-only.
    static void closed(lua_State* S) {
        if (!lua_istable(S, -1)) return;
        luaL_checkstack(S, 4, "content");
        lua_pushnil(S);
        while (lua_next(S, -2)) { closed(S); lua_pop(S, 1); }
        lua_setreadonly(S, -1, true);
    }

    // ---- what the script reads: "F drone.speed=12 time.now=3.5 ..."

    void facts(const std::string& line) {
        const char* p = line.c_str() + 1;
        while (*p) {
            while (*p == ' ') p++;
            const char* eq = std::strchr(p, '=');
            if (!eq) return;
            const char* e = eq + 1;
            int deep = 0;
            for (; *e; e++) {
                if (*e == '"') { for (e++; *e && *e != '"'; e++) if (*e == '\\' && e[1]) e++; if (!*e) break; }
                else if (*e == '{' || *e == '<') deep++;
                else if (*e == '}' || *e == '>') deep--;
                else if (*e == ' ' && deep <= 0) break;
            }
            std::string name(p, eq), why;
            const size_t dot = name.rfind('.');
            const std::string table = name.substr(0, dot), key = dot == std::string::npos ? "" : name.substr(dot + 1);
            const std::pair<const char*, int> all[] = { { "hud", facts_hud }, { "drone", facts_drone }, { "field", facts_field }, { "time", facts_time }, { "settings", facts_settings }, { "button", facts_button },
                                                        { "best", facts_best }, { "course", facts_course }, { "content", facts_content }, { "kestrel", facts_kestrel }, { "kestrel.limits", facts_limits } };
            for (const auto& t : all) {
                if (table != t.first || key.empty()) continue;
                lua_getref(L, t.second);
                lua_setreadonly(L, -1, false);
                const std::string v(eq + 1, e);
                if (Wire::read(L, v.c_str(), v.c_str() + v.size(), &handles, &why) == 1) {
                    if (name == "time.now") now = lua_tonumber(L, -1);
                    if (name == "field.indoor") indoor = lua_toboolean(L, -1);
                    if (name == "drone.pos") if (const float* q = lua_tovector(L, -1)) quad = { q[0], q[1], q[2] };
                    closed(L);
                    lua_rawsetfield(L, -2, key.c_str());
                }
                lua_setreadonly(L, -1, true);
                lua_pop(L, 1);
            }
            p = e;
        }
    }

    // ---- the camera, as it was in the picture the script is told of

    ar::Lens lens;
    Quat faces;
    bool saw = false;
    void view(const std::string& s) {
        int kind = 0;
        ar::Lens l;
        Quat q;
        if (std::sscanf(s.c_str(), "N lens %d %d %d %lf %lf %lf %lf %lf %lf", &kind, &l.w, &l.h, &l.f, &l.cx, &l.cy, &l.max_deg, &l.k1, &l.k2) == 9) {
            l.kind = (ar::Lens::Kind)kind;
            lens = l;
        } else if (std::sscanf(s.c_str(), "N at %lf %lf %lf %lf", &q.w, &q.x, &q.y, &q.z) == 4) { faces = q; saw = true; }
    }
    // Through a place of the picture (0, 0: its upper left; 1, 1: its lower right), as the camera has it: x to the right, y down, z ahead.
    static ar::Vec3 through(lua_State* S, const char* fn) {
        const double x = luaL_checknumber(S, 1), y = luaL_checknumber(S, 2);
        if (!(x >= -1 && x <= 2 && y >= -1 && y <= 2)) bad(S, std::string(fn) + ": a place in the picture is 0, 0 at its upper left and 1, 1 at its lower right");
        const Host& h = of(S);
        return h.lens.ray(x * h.lens.w, y * h.lens.h);
    }
    static int l_view_at(lua_State* S) {               // so far along it, for a thing with in_view = true
        const ar::Vec3 r = through(S, "view.at");
        const double d = luaL_checknumber(S, 3);
        if (!(d >= 0 && d <= 1000)) bad(S, "view.at: the third is how far ahead of the camera, 0 to 1000 m");
        lua_pushvector(S, (float)(r.x * d), (float)(r.z * d), (float)(-r.y * d));
        return 1;
    }
    static int l_view_way(lua_State* S) {              // the way it is in the world
        const ar::Vec3 w = ar::rotate(of(S).faces, through(S, "view.way"));
        lua_pushvector(S, (float)w.y, (float)w.x, (float)-w.z);
        return 1;
    }
    static int l_view_sees(lua_State* S) {             // is that place in the picture, and where
        const Host& h = of(S);
        const V3 p = place(S, 1, "place");
        const ar::Vec3 c = ar::rotate(motion::qconj(h.faces), { p.y - h.quad.y, p.x - h.quad.x, h.quad.z - p.z });
        double u = 0, v = 0;
        if (!h.saw || !h.lens.project(c, &u, &v)) { lua_pushboolean(S, false); return 1; }
        lua_pushboolean(S, h.lens.inside(u, v));
        lua_pushnumber(S, u / h.lens.w);
        lua_pushnumber(S, v / h.lens.h);
        return 3;
    }

    // ---- the script

    static int l_require(lua_State* S) {
        Host& h = of(S);
        const std::string name = luaL_checkstring(S, 1), file = name + ".luau";
        lua_getfield(S, lua_upvalueindex(1), name.c_str());
        if (!lua_isnil(S, -1)) {
            if (lua_islightuserdata(S, -1)) bad(S, "require: \"" + name + "\" requires itself, in a circle");
            return 1;
        }
        lua_pop(S, 1);
        const auto src = h.files.find(file);
        if (src == h.files.end()) bad(S, "require: there is no \"" + file + "\" in the mod");
        lua_pushlightuserdata(S, &h);
        lua_setfield(S, lua_upvalueindex(1), name.c_str());
        if (!h.vm.load(file, src->second)) bad(S, h.vm.why_text());
        lua_call(S, 0, 1);
        if (lua_isnil(S, -1)) { lua_pop(S, 1); lua_pushboolean(S, true); }
        lua_pushvalue(S, -1);
        lua_setfield(S, lua_upvalueindex(1), name.c_str());
        return 1;
    }

    struct Fn { const char* name; lua_CFunction fn; };
    int table(const char* name, std::initializer_list<Fn> own, std::initializer_list<const char*> tell, std::initializer_list<const char*> ask, const char* in = nullptr) {
        lua_State* H = vm.host();
        lua_newtable(H);
        for (const Fn& f : own) { lua_pushcfunction(H, f.fn, f.name); lua_setfield(H, -2, f.name); }
        for (int asks = 0; asks < 2; asks++)
            for (const char* f : asks ? ask : tell) {
                lua_pushstring(H, (std::string(name) + "." + f).c_str());
                lua_pushboolean(H, asks);
                lua_pushcclosure(H, l_call, f, 2);
                lua_setfield(H, -2, f);
            }
        const int ref = lua_ref(H, -1);
        if (in) { lua_getglobal(H, in); lua_insert(H, -2); lua_setfield(H, -2, name); lua_pop(H, 1); }
        else lua_setglobal(H, name);
        return ref;
    }
    void meta(const char* name, const char* type, lua_CFunction get, lua_CFunction set, lua_CFunction call = nullptr) {
        lua_State* H = vm.host();
        luaL_newmetatable(H, name);
        lua_pushcfunction(H, get, type); lua_setfield(H, -2, "__index");
        if (set) { lua_pushcfunction(H, set, type); lua_setfield(H, -2, "__newindex"); }
        if (call) { lua_pushcfunction(H, call, type); lua_setfield(H, -2, "__namecall"); }
        lua_pushstring(H, type); lua_setfield(H, -2, "__type");
        lua_setreadonly(H, -1, true);
        lua_pop(H, 1);
    }
    bool prepare() {
        lua_State* H = vm.host();
        if (!H) return false;
        vm.user = this;
        facts_hud = table("hud", {}, { "title", "sub", "bar", "flash", "ready", "offer", "streaks" }, {});
        table("view", { { "at", l_view_at }, { "way", l_view_way }, { "sees", l_view_sees } }, {}, {});
        table("rng", { { "unit", l_unit }, { "range", l_range }, { "int", l_int }, { "shuffle", l_shuffle }, { "seed", l_seed } }, {}, {});
        table("sound", { { "play", l_play } }, { "make" }, {});
        table("scene", { { "add", l_scene_add }, { "remove", l_scene_remove }, { "clear", l_scene_clear }, { "count", l_scene_count }, { "many", l_scene_many }, { "ray", l_scene_ray }, { "near", l_scene_near }, { "front", l_scene_front } }, {}, {});
        lua_newtable(H);
        for (int picture = 0; picture < 2; picture++) {
            lua_pushboolean(H, picture);
            lua_pushcclosure(H, l_asset, picture ? "picture" : "model", 1);
            lua_setfield(H, -2, picture ? "picture" : "model");
        }
        lua_pushcfunction(H, l_mesh, "mesh"); lua_setfield(H, -2, "mesh");
        lua_pushcfunction(H, l_shader, "shader"); lua_setfield(H, -2, "shader");
        lua_setglobal(H, "assets");
        facts_button = table("button", {}, { "claim" }, {});
        facts_best = table("best", {}, { "show", "clear", "words" }, { "submit", "of" });
        facts_course = table("course", {}, { "ghost", "rabbit", "lines", "own" }, {});
        facts_drone = table("drone", {}, {}, {});
        facts_field = table("field", {}, {}, { "inside", "ground", "allowed" });
        facts_time = table("time", {}, {}, {});
        facts_settings = table("settings", {}, {}, {});
        facts_content = table("content", {}, {}, {});
        facts_kestrel = table("kestrel", {}, {}, { "has" });
        facts_limits = table("limits", {}, {}, {}, "kestrel");
        meta("voice", "sound", l_voice_get, l_voice_set);
        meta("model", "model", l_model_get, nullptr);
        meta("scene.thing", "thing", l_thing_get, l_thing_set);
        meta("scene.crowd", "crowd", l_crowd_get, l_crowd_set);
        meta("shader", "shader", l_look_get, nullptr);
        lua_newtable(H);
        lua_pushcclosure(H, l_require, "require", 1);
        lua_setglobal(H, "require");
        lua_newtable(H);
        thing_ref = lua_ref(H, -1);
        lua_pop(H, 1);
        vm.on_print = [this](const std::string& s) { say("P " + s.substr(0, 200)); };
        if (!vm.seal()) return false;
        L = vm.L();
        return true;
    }
    // Its error, and the end of it: the goggles say it, and end this.
    [[noreturn]] void over() {
        std::string s = std::string("X ") + (vm.why() == Vm::kMemory ? "memory " : "error ") + vm.why_text();
        say(s);
        flush();
        for (;;) next();
    }
    void budget() { vm.budget(2000000000, 1e12); }     // (how long it may take is the goggles' to say)

    void read_script() {
        const auto main = files.find("main.luau");
        budget();
        read_saved();
        if (main == files.end()) { vm.stop(Vm::kError, "no main.luau in the mod"); over(); }
        if (!vm.load("main.luau", main->second) || !vm.call(0, 1)) over();
        // (what it takes to draw things behind a front is made on the ground, and only for a mod that has one)
        for (const auto& f : files) if (f.first.size() > 5 && f.first.substr(f.first.size() - 5) == ".luau" && f.second.find("scene.front") != std::string::npos) { say("Z front"); answer(); break; }
        loading = false;
        if (zip) { munmap((void*)zip, zip_n); zip = nullptr; packed.clear(); }   // (the card is not held on to)
        if (!lua_istable(L, -1)) { vm.stop(Vm::kError, "main.luau: it must end with \"return mode\", the table that has its start, update, pass ... in it"); over(); }
        std::string names = "K";
        lua_pushnil(L);
        while (lua_next(L, -2)) {
            if (lua_isfunction(L, -1) && lua_type(L, -2) == LUA_TSTRING) {
                std::string n = std::string(lua_tostring(L, -2)).substr(0, 40);
                for (char& c : n) if (c == ' ' || (unsigned char)c < 32) c = '_';
                names += " " + n;
            }
            lua_pop(L, 1);
        }
        mode_ref = lua_ref(L, -1);
        lua_pop(L, 1);
        say(names == "K" ? "K " : names);
    }
    // The mod's function of that name, with what is on the line for it (or a thing of the scene's).
    void call(const std::string& name, const char* args, uint32_t thing) {
        if (!mode_ref) return;
        lua_getref(L, mode_ref);
        lua_rawgetfield(L, -1, name.c_str());
        lua_remove(L, -2);
        if (!lua_isfunction(L, -1)) { lua_pop(L, 1); return; }
        std::string why;
        int n = 0;
        if (thing) { push_thing(L, thing); n = 1; }
        else if (args) n = Wire::read(L, args, args + std::strlen(args), &handles, &why);
        if (n < 0) { lua_pop(L, 1); return; }
        budget();
        if (!vm.call(n, 0)) over();
    }
    void event(const std::string& line) {
        const size_t sp = line.find(' ', 2);
        const std::string name = line.substr(2, sp == std::string::npos ? sp : sp - 2);
        if (name == "load") read_script();
        else {
            if (name == "start") in_run = true;
            if (name == "start") clear();              // (a new run begins with an empty world, as with the goggles' things)
            call(name, sp == std::string::npos ? "" : line.c_str() + sp + 1, 0);
            if (name == "update") touches();
            if (name == "update" || name == "ground") {   // what waits for a place
                std::vector<uint32_t> ids;
                for (const auto& t : things) if (t.second.ask && now >= t.second.try_at) ids.push_back(t.first);
                for (uint32_t id : ids) {
                    const auto it = things.find(id);
                    if (it != things.end() && it->second.ask && find_place(L, it->second)) call("placed", nullptr, id);
                }
            }
            if (name == "land") { clear(); in_run = false; }
            if (!in_run && name != "ground") write_saved();
        }
        publish();
        say(".");
        flush();
    }
};

bool read_files(const uint8_t* p, size_t n, std::map<std::string, std::string>* to) {
    size_t at = 0;
    while (at + 8 <= n) {
        uint32_t a, b;
        std::memcpy(&a, p + at, 4);
        std::memcpy(&b, p + at + 4, 4);
        at += 8;
        if (a > n - at || b > n - at - a) return false;
        (*to)[std::string((const char*)p + at, a)] = std::string((const char*)p + at + a, b);
        at += (size_t)a + b;
    }
    return at == n;
}

}  // namespace

int run() {
    armod::VmLimits lim;
    lim.heap = 64u << 20;
    lim.load_steps = lim.frame_steps = 2000000000;
    lim.load_ms = lim.frame_ms = 1e12;
    static Host* h = new Host(lim);                    // (never put away: the process ends)
    const std::string hello = h->next();
    unsigned long long files = 0, common = 0, zip = 0;
    unsigned seed = 1;
    if (std::sscanf(hello.c_str(), "H fpvos-host 1 %llu %llu %u %llu", &files, &common, &seed, &zip) != 4 || common != sizeof(wire::Shared)) return 2;
    if (files) {
        void* p = mmap(nullptr, (size_t)files, PROT_READ, MAP_SHARED, 4, 0);
        if (p == MAP_FAILED) return 3;
        if (!read_files((const uint8_t*)p, (size_t)files, &h->files)) return 3;
        munmap(p, (size_t)files);
    }
    void* m = mmap(nullptr, sizeof(wire::Shared), PROT_READ | PROT_WRITE, MAP_SHARED, 5, 0);
    if (m == MAP_FAILED) return 4;
    h->common = (wire::Shared*)m;
    if (zip) {
        void* z = mmap(nullptr, (size_t)zip, PROT_READ, MAP_PRIVATE, 6, 0);
        std::string why;
        if (z == MAP_FAILED) return 6;
        h->zip = (const uint8_t*)z;
        h->zip_n = (size_t)zip;
        if (!armod::zip_index(h->zip, h->zip_n, armod::ZipLimits(), &h->packed, &why)) return 6;
        close(6);
    }
    h->dice.seed(seed);
    if (!h->prepare()) return 5;
    h->say("H 1 host");
    h->flush();
    for (;;) {
        std::string s;
        if (!h->later.empty()) { s = h->later.front(); h->later.erase(h->later.begin()); }
        else s = h->next();
        if (s[0] == 'F') h->facts(s);
        else if (s[0] == 'N') h->view(s);
        else if (s.compare(0, 2, "E ") == 0) h->event(s);
    }
}

}  // namespace modhost
