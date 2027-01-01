// "canyon": a gorge of floating land with a river in it, all about the pilot - Worlds' (ar/canyon's Gorge: laid out
// from its number, put up, drawn, and what the way flown goes into, by and through). The script says which number,
// what is written over what there is to find, and what each of it is worth.
//
// Laying one out takes many pictures, so it is kept from one thing to the next: the same number in the next flight is
// there at once, and with Down (start runs again in the same flight) the one that is up stays up.
#include "ar/canyon.hpp"
#include "armod/kinds.hpp"
#include "lua.h"
#include "lualib.h"

namespace armod {

using ar::Field;
using ar::Gorge;
using ar::Vec3;

namespace {

struct Kept {
    Gorge g;
    uint32_t moves = 0;
};

class CanyonKind : public WorldKind, private ar::GorgeEvents {
public:
    CanyonKind(KindHost& h, lua_State* L, int number, const std::string words[4]) : WorldKind(h, L) {
        for (int i = 0; i < 4; i++) words_[i] = words[i];
        std::shared_ptr<void>& k = h.keep("canyon");
        if (!k) k = std::make_shared<Kept>();
        kept_ = std::static_pointer_cast<Kept>(k);
        Gorge& g = kept_->g;
        g.belongs(this, this);
        g.from_the_start(h.now());
        const ar::Wave* was = h.stood();
        const bool other = g.number() > 0 && g.number() != number && !(was && number == 0);
        if (other) g.another();
        if (!other && was && g.up() && (was->waiting() || was->running() || was->over())) h.wave() = *was;
        else g.take_down();
        if (kept_->moves != h.moves()) g.lay_anew();
        kept_->moves = h.moves();
        g.ask(number);
    }

    const char* name() const override { return "canyon"; }
    const char* keys() const override { return "up, state, number, finds, found, running, run_time, done, away, pos, dist, kind, gone, remove()"; }

    void sense(KindHost& h, int slot, const Step& s, const Field& f) override {
        slot_ = slot;
        bool none = h.none();
        const auto in = [&] { return g().fly_in(s, f, s.t >= h.look_t(), &none); };
        const bool look_later = g().up() ? in() : [&] { const Making making(h); return in(); }();
        if (look_later) h.look_t() = s.t + kLookS;
        if (!gone()) h.no_room(none);
    }

    void draw(const KindHost&, double t, const ar::Pen& pen, const ar::SceneState& st) const override { g().draw_gorge(t, pen, st); }
    void labels(const KindHost&, double, const ar::Pen& pen, const ar::SceneState& st, ar::Scene* out) const override {
        const char* const find[3] = { words_[1].c_str(), words_[2].c_str(), words_[3].c_str() };
        g().label_gorge(pen, st, out, words_[0].c_str(), find);
    }
    int targets(Vec3* out, int max) const override { return g().ways_on(out, max); }

    bool get(KindHost& h, lua_State* L, const char* key) override {
        const std::string k = key;
        const Gorge& c = g();
        if (k == "state") lua_pushstring(L, c.indoors() ? "indoors" : c.low_field() ? "low" : c.up() ? "up" : c.crowded() ? "crowded" : "making");
        else if (k == "number") lua_pushinteger(L, c.number());
        else if (k == "finds") lua_pushinteger(L, c.finds());
        else if (k == "found") lua_pushinteger(L, c.found());
        else if (k == "running") lua_pushboolean(L, c.running());
        else if (k == "run_time") lua_pushnumber(L, c.running() ? std::max(0.0, h.now() - c.run_at()) : 0);
        else if (k == "done") lua_pushnumber(L, c.running() ? std::min(1.0, std::max(0.0, c.done())) : 0);
        else if (k == "away") lua_pushnumber(L, c.away(h.now()));
        else if (k == "pos" || k == "dist") {
            Vec3 p;
            const bool there = c.ways_on(&p, 1) > 0;
            if (k == "dist") lua_pushnumber(L, there && h.step() ? ar::norm(p - h.step()->b) : 0);
            else if (there) lua_pushvector(L, (float)p.y, (float)p.x, (float)-p.z);
            else lua_pushnil(L);
        }
        else return false;
        return true;
    }

private:
    static constexpr double kLookS = 2.0;   // no room: looked for again (Game::kLookS)

    Gorge& g() const { return kept_->g; }

    void stands(const Step&) override {
        h_->note("placed canyon: no. " + std::to_string(g().number()) + ", " + std::to_string(g().finds()) + " to find");
        tell("placed", 0);
    }
    void into_rock(const Step&) override {
        if (gone()) return;
        h_->note("hit canyon: rock");
        lua_pushstring(h_->stack(), "rock");
        tell("hit", 1);
    }
    void by_rock(const Step&, double m) override {
        if (gone()) return;
        h_->note("close canyon");
        lua_pushnumber(h_->stack(), m);
        tell("close", 1);
    }
    void through(const char* what, bool first, double since) {
        h_->note(std::string("pass canyon: ") + what + (first ? ", the first time" : ""));
        lua_createtable(h_->stack(), 0, 3);
        put_word("where", what);
        put_flag("first", first);
        put_num("since", since);
        tell("pass", 1);
    }
    void under(const Step& s, int find, bool first, double t) override {
        if (gone()) return;
        static const char* const kName[3] = { "arch", "cave", "tunnel" };
        h_->passed(t);
        through(kName[g().find(find).kind], first, s.t);
    }
    void out_of_narrows(const Step&, double since) override { if (!gone()) through("narrows", false, since); }
    void run_begins(const Step&, double t) override {
        if (gone()) return;
        h_->passed(t);
        h_->note("run_start canyon");
        tell("run_start", 0);
    }
    void run_ends(const Step&, double t, double secs) override {
        if (gone()) return;
        h_->passed(t);
        h_->note("run_end canyon");
        lua_pushnumber(h_->stack(), secs);
        tell("run_end", 1);
    }
    void run_lost(const Step&) override {
        if (gone()) return;
        h_->note("run_lost canyon");
        tell("run_lost", 0);
    }

    std::shared_ptr<Kept> kept_;
    std::string words_[4];
};

std::shared_ptr<Kind> make_canyon(KindHost& h, lua_State* L, int opts) {
    const char* w = "world.add: canyon";
    kind_keys(L, opts, w, { "number", "labels" });
    const int number = (int)kind_num(L, opts, "number", 0, 0, Gorge::kMostNumber, w);
    std::string words[4];
    lua_getfield(L, opts, "labels");
    if (!lua_isnil(L, -1)) {
        const char* const lw = "world.add: canyon: labels";
        if (!lua_istable(L, -1)) kind_error(L, std::string(w) + ": \"labels\" must be a table, like { run = \"IN HERE\", arch = \"ARCH 100\" }");
        const int t = lua_gettop(L);
        kind_keys(L, t, lw, { "run", "arch", "cave", "tunnel" });
        static const char* const kOf[4] = { "run", "arch", "cave", "tunnel" };
        for (int i = 0; i < 4; i++) {
            lua_getfield(L, t, kOf[i]);
            if (!lua_isnil(L, -1)) {
                if (lua_type(L, -1) != LUA_TSTRING) kind_error(L, std::string(lw) + ": \"" + kOf[i] + "\" must be words");
                words[i] = std::string(lua_tostring(L, -1)).substr(0, sizeof(ar::Label::text) - 1);
            }
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    return std::make_shared<CanyonKind>(h, L, number, words);
}

}  // namespace

void canyon_kinds(std::vector<KindEntry>* out) { out->push_back({ "canyon", make_canyon, "hit close run_start run_end run_lost" }); }

}  // namespace armod
