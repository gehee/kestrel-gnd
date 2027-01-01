#include "modhost/saved.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "lua.h"
#include "lualib.h"
#include "nlohmann/json.hpp"

namespace modhost {
namespace saved {

namespace {
using json = nlohmann::json;

bool out_of(lua_State* L, int idx, const std::string& at, int deep, int* left, json* o, std::string* why) {
    const auto no = [&](const std::string& s) { *why = at + " " + s; return false; };
    if (--*left < 0) return no("and all there is besides are over 20000 values");
    if (deep > kDeep) return no("is a table in a table " + std::to_string(kDeep) + " deep (or one that is in itself)");
    switch (lua_type(L, idx)) {
    case LUA_TBOOLEAN: *o = (bool)lua_toboolean(L, idx); return true;
    case LUA_TNUMBER: {
        const double v = lua_tonumber(L, idx);
        if (!std::isfinite(v)) return no("is no figure");
        if (v == std::floor(v) && std::fabs(v) < 1e15) *o = (long long)v; else *o = v;
        return true;
    }
    case LUA_TSTRING: { size_t n = 0; const char* s = lua_tolstring(L, idx, &n); *o = std::string(s, n); return true; }
    case LUA_TVECTOR: { const float* v = lua_tovector(L, idx); if (!std::isfinite(v[0] + v[1] + v[2])) return no("is no place"); *o = json{ { "$vector", { v[0], v[1], v[2] } } }; return true; }
    case LUA_TTABLE: break;
    default: return no(std::string("is a ") + luaL_typename(L, idx) + ": numbers, texts, true and false, vectors and tables of them can be kept");
    }
    const int n = lua_objlen(L, idx);
    luaL_checkstack(L, 4, "saved");
    bool list = true;
    int many = 0;
    lua_pushnil(L);
    while (lua_next(L, idx)) {
        many++;
        list = list && lua_type(L, -2) == LUA_TNUMBER && lua_tonumber(L, -2) >= 1 && lua_tonumber(L, -2) <= n;
        lua_pop(L, 1);
    }
    list = list && many == n && n > 0;
    *o = list ? json::array() : json::object();
    if (list) {
        for (int i = 1; i <= n; i++) {
            lua_rawgeti(L, idx, i);
            json v;
            const bool ok = out_of(L, lua_gettop(L), at + "[" + std::to_string(i) + "]", deep + 1, left, &v, why);
            lua_pop(L, 1);
            if (!ok) return false;
            o->push_back(std::move(v));
        }
        return true;
    }
    lua_pushnil(L);
    while (lua_next(L, idx)) {
        std::string key;
        if (lua_type(L, -2) == LUA_TSTRING) { key = lua_tostring(L, -2); if (!key.empty() && key[0] == '$') key = "$" + key; }
        else if (lua_type(L, -2) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -2))) { char b[40]; std::snprintf(b, sizeof(b), "$n%.17g", lua_tonumber(L, -2)); key = b; }
        else { lua_pop(L, 2); return no("has a key that is neither a text nor a number"); }
        json v;
        const bool ok = out_of(L, lua_gettop(L), at + "." + key.substr(0, 40), deep + 1, left, &v, why);
        lua_pop(L, 1);
        if (!ok) { lua_pop(L, 1); return false; }
        (*o)[key] = std::move(v);
    }
    return true;
}

void into(lua_State* L, const json& j, int deep) {
    luaL_checkstack(L, 4, "saved");
    if (j.is_boolean()) lua_pushboolean(L, j.get<bool>());
    else if (j.is_number()) lua_pushnumber(L, j.get<double>());
    else if (j.is_string()) { const std::string& s = j.get_ref<const std::string&>(); lua_pushlstring(L, s.data(), s.size()); }
    else if (j.is_array() && deep <= kDeep) {
        lua_newtable(L);
        int i = 0;
        for (const json& v : j) { into(L, v, deep + 1); lua_rawseti(L, -2, ++i); }
    } else if (j.is_object() && deep <= kDeep) {
        const auto w = j.find("$vector");
        if (w != j.end() && w->is_array() && w->size() == 3 && (*w)[0].is_number() && (*w)[1].is_number() && (*w)[2].is_number()) {
            lua_pushvector(L, (*w)[0].get<float>(), (*w)[1].get<float>(), (*w)[2].get<float>());
            return;
        }
        lua_newtable(L);
        for (auto it = j.begin(); it != j.end(); ++it) {
            const std::string& k = it.key();
            if (k.compare(0, 2, "$n") == 0) lua_pushnumber(L, std::atof(k.c_str() + 2));
            else lua_pushstring(L, k.c_str() + (k.compare(0, 2, "$$") == 0 ? 1 : 0));
            into(L, it.value(), deep + 1);
            lua_rawset(L, -3);
        }
    } else lua_pushnil(L);
}
}  // namespace

bool write(lua_State* L, int idx, std::string* out, std::string* why) {
    json j;
    int left = 20000;
    const int top = lua_gettop(L);
    const bool ok = out_of(L, idx, "saved", 1, &left, &j, why);
    lua_settop(L, top);
    if (!ok) return false;
    *out = j.is_array() && j.empty() ? "{}" : j.dump(-1, ' ', false, json::error_handler_t::replace);
    if (out->size() <= kMost) return true;
    *why = "it is " + std::to_string(out->size() >> 10) + " KB, and " + std::to_string(kMost >> 10) + " KB is the most";
    return false;
}

bool read(lua_State* L, const std::string& text, std::string* why) {
    const json j = text.size() > kMost ? json() : json::parse(text, nullptr, false);
    if (!j.is_object() && !j.is_array()) { *why = "it is not what was written"; return false; }
    into(L, j, 1);
    return true;
}

}  // namespace saved
}  // namespace modhost
