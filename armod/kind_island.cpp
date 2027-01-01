// "island": a floating island with tunnels through it - Worlds' (ar/sky_rock's Island: its shape, where it hangs, how
// it is drawn, and which tunnel the way flown goes through or where it runs into the stone). The script says when
// another entrance is lit, what is written over it, and what a tunnel and the rock are worth.
#include "ar/sky_rock.hpp"
#include "armod/kinds.hpp"
#include "lua.h"
#include "lualib.h"

namespace armod {

using ar::Field;
using ar::Vec3;

namespace {

class IslandKind : public WorldKind, public ar::Island {
public:
    IslandKind(KindHost& h, lua_State* L, int size) : WorldKind(h, L) {
        big_ = size;
        std::shared_ptr<void>& k = h.keep("island");   // (where the last one hung: the next goes somewhere else)
        if (!k) k = std::make_shared<Vec3>(last_at_);
        kept_ = std::static_pointer_cast<Vec3>(k);
        last_at_ = *kept_;
    }

    const char* name() const override { return "island"; }
    const char* keys() const override { return "up, state, tunnels, lit, flying, pull_out, pos, dist, light(), dark(), label(text), kind, gone, remove()"; }

    void sense(KindHost& h, int slot, const Step& s, const Field& f) override {
        slot_ = slot;
        if (Island::up()) { watch(s, f); return; }
        if (f.far(s.b) || s.t < h.look_t()) return;
        bool none = h.none();
        const Put did = [&] { const Making making(h); return put(s, f, &none); }();
        h.no_room(none);
        *kept_ = last_at_;
        if (did == kNoPlace) h.look_t() = s.t + kLookS;
        if (did != kDone) return;
        h.note("placed island: " + std::to_string(tunnels()) + " tunnels");
        tell("placed", 0);
    }

    void draw(const KindHost&, double t, const ar::Pen& pen, const ar::SceneState& st) const override { draw_island(t, pen, st); }
    void labels(const KindHost&, double, const ar::Pen& pen, const ar::SceneState& st, ar::Scene* out) const override {
        if (!label_.empty()) label_lit(pen, st, out, label_.c_str());
    }
    int targets(Vec3* out, int max) const override { return ways_on(out, max); }

    bool get(KindHost& h, lua_State* L, const char* key) override {
        const std::string k = key;
        const bool up = Island::up();
        if (k == "state") lua_pushstring(L, up ? "up" : indoors() ? "indoors" : low_field() ? "low" : crowded() ? "crowded" : "looking");
        else if (k == "tunnels") lua_pushinteger(L, up ? tunnels() : 0);
        else if (k == "lit") { if (up && lit_ >= 0) lua_pushstring(L, kinds_of(lit_)); else lua_pushnil(L); }
        else if (k == "flying") {
            if (up && running() >= 0) lua_pushstring(L, running() == lit_ && run_end() == lit_end_ ? "lit" : "other");
            else lua_pushnil(L);
        }
        else if (k == "pull_out") lua_pushboolean(L, up && pull_out(h.now()));
        else if (k == "pos" || k == "dist") {
            const Vec3 c = up ? middle() : Vec3();
            if (k == "dist") lua_pushnumber(L, up && h.step() ? ar::norm(c - h.step()->b) : 0);
            else if (up) lua_pushvector(L, (float)c.y, (float)c.x, (float)-c.z);
            else lua_pushnil(L);
        }
        else if (k == "light") lua_pushcfunction(L, l_light, "light");
        else if (k == "dark") lua_pushcfunction(L, l_dark, "dark");
        else if (k == "label") lua_pushcfunction(L, l_label, "label");
        else return false;
        return true;
    }

private:
    static constexpr double kLookS = 2.0;    // no room: looked for again (Game::kLookS)
    static constexpr double kSameS = 3.0;    // the same tunnel again sooner than this, and it is not the lit one: not told

    ar::WorldHost& host() override { return *this; }
    const char* kinds_of(int i) const {
        static const char* const kName[4] = { "straight", "sloping", "curved", "shaft" };
        return kName[tunnel(i).kind];
    }

    void through_tunnel(const Step&, int which, bool lit, double t) override {
        if (gone()) return;
        const bool same = !lit && which == last_through_ && t - last_t_ < kSameS;
        last_through_ = which;
        last_t_ = t;
        if (same) return;
        h_->passed(t);
        h_->note(std::string("pass island: ") + kinds_of(which) + (lit ? ", the lit one" : ""));
        lua_createtable(h_->stack(), 0, 4);
        put_word("where", kinds_of(which));
        put_flag("lit", lit);
        put_num("id", which + 1);
        put_num("at", t);
        tell("pass", 1);
    }
    void into_rock(const Step&) override {
        if (gone()) return;
        h_->note("hit island: rock");
        lua_pushstring(h_->stack(), "rock");
        tell("hit", 1);
    }

    static IslandKind* me(lua_State* L, KindHost** h) {
        armod::Kind* k = kind_arg(L, h);
        if (k && std::string(k->name()) != "island") kind_error(L, "this is for an island (write island:light(), with a colon)");
        return static_cast<IslandKind*>(k);
    }
    // island:light(): another entrance is the lit one, by chance.
    static int l_light(lua_State* L) {
        KindHost* h = nullptr;
        IslandKind* b = me(L, &h);
        if (b && b->Island::up()) {
            h->charge(20);
            b->light_next();
        }
        lua_pushboolean(L, b && b->lit_ >= 0);
        return 1;
    }
    static int l_dark(lua_State* L) {
        KindHost* h = nullptr;
        if (IslandKind* b = me(L, &h)) b->lit_ = -1;
        return 0;
    }
    // island:label("STRAIGHT 100"): the words over the lit entrance; none: no words.
    static int l_label(lua_State* L) {
        KindHost* h = nullptr;
        size_t n = 0;
        const char* s = luaL_optlstring(L, 2, "", &n);
        if (IslandKind* b = me(L, &h)) b->label_.assign(s, std::min(n, sizeof(ar::Label::text) - 1));
        return 0;
    }

    std::shared_ptr<Vec3> kept_;
    std::string label_;
    int last_through_ = -1;
    double last_t_ = -1e9;
};

std::shared_ptr<Kind> make_island(KindHost& h, lua_State* L, int opts) {
    const char* w = "world.add: island";
    kind_keys(L, opts, w, { "size" });
    int size = 0;
    lua_getfield(L, opts, "size");
    if (!lua_isnil(L, -1)) {
        const std::string s = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
        size = s == "large" ? 0 : s == "medium" ? 1 : s == "small" ? 2 : -1;
        if (size < 0) kind_error(L, std::string(w) + ": \"size\" is \"large\", \"medium\" or \"small\": the largest it may be");
    }
    lua_pop(L, 1);
    return std::make_shared<IslandKind>(h, L, size);
}

}  // namespace

void island_kinds(std::vector<KindEntry>* out) { out->push_back({ "island", make_island, "hit" }); }

}  // namespace armod
