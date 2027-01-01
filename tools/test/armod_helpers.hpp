#pragma once
// For the tests of AR mods: what they all begin with - a field, one of the games that come with the
// goggles read from its folder, a square play area.
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

#include "ar/scene.hpp"
#include "armod/library.hpp"
#include "armod/package.hpp"
#include "armod/script_game.hpp"
#include "tools/test/ar_pilot.hpp"

using namespace ar;
using namespace armod;
using ar_pilot::Pilot;

inline int fails = 0;
#define CHECK(x) do { if (!(x)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)

inline Field field(double radius = 120, double limit = 120) {
    Field f;
    f.known = true;
    f.radius = radius;
    f.limit = limit;
    return f;
}

inline std::shared_ptr<Package> builtin(const char* id) {
    auto p = std::make_shared<Package>();
    std::string why;
    if (!load_folder(std::string(ARMOD_MODS_DIR) + "/" + id, PackageLimits(), p.get(), &why)) { std::printf("  %s: %s\n", id, why.c_str()); fails++; }
    return p;
}

inline Area square(double half, double cx = 0, double cy = 0) {
    Area a;
    a.n = 4;
    a.c[0] = { cx - half, cy - half, 0 };
    a.c[1] = { cx + half, cy - half, 0 };
    a.c[2] = { cx + half, cy + half, 0 };
    a.c[3] = { cx - half, cy + half, 0 };
    return a;
}
