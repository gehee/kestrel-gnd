#pragma once
// A map the pilot made for a game (the Companion's Map Editor), as the session hands it on: what is on it is
// the game's own to know (armod/content.hpp), where it is is the session's, and the game is never told.
#include <memory>
#include <string>

namespace ar {

struct GameMap {
    static constexpr double kFarM = 500.0;   // made for a take-off farther from here than this: another place's
    std::string id;                          // which of the game's maps it is ("arenas")
    std::shared_ptr<const void> map;
    bool placed = false;                     // it has a take-off of its own, there; else it goes where the quad takes off
    double lat = 0, lon = 0;
    bool operator==(const GameMap& o) const { return id == o.id && map == o.map; }
};
// How a map stands to this flight's take-off.
enum class MapPlace {
    kHere,       // its own take-off is so far from this one
    kNotYet,     // where this flight takes off is not known yet: as if it were the map's
    kElsewhere,  // it is another place's
    kNoGps,      // it has a place, and this quad has none
};

}  // namespace ar
