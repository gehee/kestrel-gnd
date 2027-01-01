// Every kind of thing there is besides the ring: each file of them says what it has.
#include "armod/kinds.hpp"
#include "lua.h"

namespace armod {

const std::vector<KindEntry>& kinds() {
    static const std::vector<KindEntry> all = [] {
        std::vector<KindEntry> v;
        snake_kinds(&v);
        coin_kinds(&v);
        playground_kinds(&v);
        race_kinds(&v);
        lockdown_kinds(&v);
        building_kinds(&v);
        island_kinds(&v);
        canyon_kinds(&v);
        return v;
    }();
    return all;
}

WorldKind::WorldKind(KindHost& h, lua_State* L) : h_(&h) {
    if (const Kind* k = h.world_there())
        kind_error(L, std::string("world.add: there is a ") + k->name() + " already: a game has one world to fly in at a time (remove() that one first)");
}
void WorldKind::lua_drop(int n) { lua_pop(h_->stack(), n); }
void WorldKind::put_word(const char* key, const std::string& v) { lua_pushlstring(h_->stack(), v.data(), v.size()); lua_setfield(h_->stack(), -2, key); }
void WorldKind::put_num(const char* key, double v) { lua_pushnumber(h_->stack(), v); lua_setfield(h_->stack(), -2, key); }
void WorldKind::put_flag(const char* key, bool v) { lua_pushboolean(h_->stack(), v); lua_setfield(h_->stack(), -2, key); }

}  // namespace armod
