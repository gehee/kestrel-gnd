// "building": a building of light to fly into - Bando's (ar/bando's Building: its shape, where it stands, how it is
// drawn, and which gap or wall the way flown goes through). The script says when another gap is lit and what a gap,
// a dive down the shaft and a wall are worth.
//
// Its heights are not the script's: the lowest floor is over the ground by what the field asks and more, and its
// foot is closed.
#include "ar/bando.hpp"
#include "armod/kinds.hpp"
#include "lua.h"
#include "lualib.h"

namespace armod {

using ar::Field;
using ar::Vec3;

namespace {

class BuildingKind : public WorldKind, public ar::Building {
public:
    BuildingKind(KindHost& h, lua_State* L, int size, int storeys) : WorldKind(h, L) {
        big_ = size;
        most_storeys_ = storeys;
        lights_ = false;
        std::shared_ptr<void>& k = h.keep("building");   // (where the last one stood: the next goes somewhere else)
        if (!k) k = std::make_shared<Vec3>(last_at_);
        kept_ = std::static_pointer_cast<Vec3>(k);
        last_at_ = *kept_;
    }

    const char* name() const override { return "building"; }
    const char* keys() const override { return "up, state, floors, inside, pull_out, lit, pos, dist, light(front), dark(), kind, gone, remove()"; }

    void sense(KindHost& h, int slot, const Step& s, const Field& f) override {
        slot_ = slot;
        if (Building::up()) { watch(s, f); return; }
        if (f.far(s.b) || s.t < h.look_t()) return;
        bool none = h.none();
        const bool placed = [&] { const Making making(h); return put(s, f, &none); }();
        h.no_room(none);
        if (!placed) { h.look_t() = s.t + kLookS; return; }
        *kept_ = last_at_;
        h.note("placed building: " + std::to_string(storeys()) + " floors, " + std::to_string(gaps()) + " gaps");
        tell("placed", 0);
    }

    void draw(const KindHost&, double t, const ar::Pen& pen, const ar::SceneState& st) const override { draw_building(t, pen, st); }
    int targets(Vec3* out, int max) const override { return middle_of_it(out, max); }

    bool get(KindHost& h, lua_State* L, const char* key) override {
        const std::string k = key;
        if (k == "state") lua_pushstring(L, Building::up() ? "up" : indoors() ? "indoors" : low_field() ? "low" : "looking");
        else if (k == "floors") lua_pushinteger(L, Building::up() ? storeys() : 0);
        else if (k == "inside") lua_pushboolean(L, Building::up() && inside());
        else if (k == "pull_out") lua_pushboolean(L, Building::up() && pull_out(h.now()));
        else if (k == "lit") { if (Building::up() && lit_ >= 0) { const std::string w = where(gap(lit_)); lua_pushlstring(L, w.data(), w.size()); } else lua_pushnil(L); }
        else if (k == "pos" || k == "dist") {
            Vec3 c;
            const bool there = middle_of_it(&c, 1) > 0;
            if (k == "dist") lua_pushnumber(L, there && h.step() ? ar::norm(c - h.step()->b) : 0);
            else if (there) lua_pushvector(L, (float)c.y, (float)c.x, (float)-c.z);
            else lua_pushnil(L);
        }
        else if (k == "light") lua_pushcfunction(L, l_light, "light");
        else if (k == "dark") lua_pushcfunction(L, l_dark, "dark");
        else return false;
        return true;
    }

private:
    static constexpr double kLookS = 2.0;   // no room: looked for again (Game::kLookS)

    ar::WorldHost& host() override { return *this; }

    void through(const Step& s, const Through& g) override {
        if (gone()) return;
        if (g.lit || g.dive) h_->passed(g.t);
        const std::string w = where(g.gap);
        h_->note("pass building: " + w + (g.lit ? ", the lit one" : "") + (g.dive ? ", down the shaft" : ""));
        lua_State* L = h_->stack();
        lua_createtable(L, 0, 5);
        put_word("where", w);
        put_flag("lit", g.lit);
        put_flag("dive", g.dive);
        put_num("floor", g.gap.level + 1);
        put_num("id", 1 + g.gap.j + 8 * (g.gap.i + 8 * (g.gap.level + 8 * g.gap.face)));
        (void)s;
        tell("pass", 1);
    }
    void struck(const Step&, const Gap& g) override {
        if (gone()) return;
        const char* what = g.face != kSlab ? "wall" : g.level == storeys() ? "roof" : "floor";
        h_->note(std::string("hit building: ") + what);
        lua_pushstring(h_->stack(), what);
        tell("hit", 1);
    }

    static BuildingKind* me(lua_State* L, KindHost** h) {
        armod::Kind* k = kind_arg(L, h);
        if (k && std::string(k->name()) != "building") kind_error(L, "this is for a building (write building:light(), with a colon)");
        return static_cast<BuildingKind*>(k);
    }
    // building:light(front): another gap is the lit one, by chance - front: rather one on the side of the take-off.
    static int l_light(lua_State* L) {
        KindHost* h = nullptr;
        BuildingKind* b = me(L, &h);
        const bool front = lua_toboolean(L, 2);
        if (b && b->Building::up()) {
            h->charge(20);
            b->lights_ = true;
            b->light(front);
        }
        lua_pushboolean(L, b && b->lit_ >= 0);
        return 1;
    }
    static int l_dark(lua_State* L) {
        KindHost* h = nullptr;
        if (BuildingKind* b = me(L, &h)) { b->lights_ = false; b->lit_ = -1; }
        return 0;
    }

    std::shared_ptr<Vec3> kept_;
};

std::shared_ptr<Kind> make_building(KindHost& h, lua_State* L, int opts) {
    const char* w = "world.add: building";
    kind_keys(L, opts, w, { "size", "floors" });
    int size = 0;
    lua_getfield(L, opts, "size");
    if (!lua_isnil(L, -1)) {
        const std::string s = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
        size = s == "large" ? 0 : s == "medium" ? 1 : s == "small" ? 2 : -1;
        if (size < 0) kind_error(L, std::string(w) + ": \"size\" is \"large\", \"medium\" or \"small\": the largest it may be");
    }
    lua_pop(L, 1);
    const int floors = (int)kind_num(L, opts, "floors", ar::Building::kStoreys, 1, ar::Building::kStoreys, w);
    return std::make_shared<BuildingKind>(h, L, size, floors);
}

}  // namespace

void building_kinds(std::vector<KindEntry>* out) { out->push_back({ "building", make_building, "hit" }); }

}  // namespace armod
