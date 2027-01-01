#pragma once
// What the pilot can make for a mod: maps, as its mod.json declares them, and the files the Companion's Map
// Editor makes of them. The Companion reads the same declaration by the same rules (its courses/items.js).
//
//     "content": [{ "id": "arenas", "name": "ARENAS", "kind": "map", "most": 20,
//       "fields": [{ "id": "waves", "name": "WAVES", "kind": "number", "from": 1, "to": 10, "default": 3 }],
//       "items": [
//         { "id": "turret", "name": "TURRET", "shape": "point", "most": 30, "height": [3, 40], "turns": true, "fields": [...] },
//         { "id": "ring",   "name": "RING",   "shape": "gate",  "most": 12, "size": [4, 10] },
//         { "id": "patrol", "name": "PATROL", "shape": "path",  "most": 8 },
//         { "id": "safe",   "name": "SAFE ZONE", "shape": "zone", "most": 4, "size": [5, 60] }] }]
//
// A map's file:
//     { "format": 1, "mod", "content", "name", "start": { "lat", "lon" }, "values": {...}, "things": [
//       { "item": "turret", "x", "y", "z", "facing", "values" }, { "item": "ring", "x", "y", "z", "facing", "size" },
//       { "item": "patrol", "points": [[x, y, z], ...] }, { "item": "safe", "x", "y", "radius", "bottom", "top" }] }
// in metres from its take-off (x east, y north, z up) and compass degrees. "start" is the only place in it; a map
// with none (a shape) goes wherever the quad takes off.
//
// Both can come from anyone. In a declaration, what is not right or not known is left out, and said in the notes.
// A file is taken or not, as a whole, but for things and values the mod no longer has.
#include <string>
#include <vector>

namespace armod {

struct ContentField {
    enum Kind { kNumber, kChoice, kSwitch, kText } kind = kNumber;
    std::string id, name;
    double from = 0, to = 100, step = 1, def = 0;    // a choice's def: which of them, from 0; a switch's: 0 or 1
    std::vector<std::string> choices;
    int most = 40;                                   // a text's letters
    std::string text;                                // and what it is as the mod comes
};
struct ContentItem {
    enum Shape { kPoint, kGate, kPath, kZone } shape = kPoint;
    std::string id, name;
    int least = 0, most = 50;
    double low = 3, high = 60;                       // m over the take-off
    double small = 0, large = 0;                     // a gate's size, a zone's radius, m
    bool turns = false;                              // a point's: it faces somewhere
    std::vector<ContentField> fields;
};
struct ContentMap {
    static constexpr int kMostMaps = 8, kMostItems = 12, kMostFields = 12;
    std::string id, name;
    int most = 20;                                   // maps of it on the goggles
    std::vector<ContentField> fields;                // of the map as a whole
    std::vector<ContentItem> items;
    const ContentItem* item(const std::string& id, int* at = nullptr) const;
};

// The "content" of a mod.json, as text. The maps it declares; what is left out of it, in the notes.
void read_content(const std::string& json, std::vector<ContentMap>* out, std::vector<std::string>* notes);

struct ContentValue { double n = 0; std::string text; };
struct MapPoint { double x = 0, y = 0, z = 0; };     // m from the take-off: east, north, up
struct MapThing {
    int item = 0;                                    // of its declaration's
    MapPoint at;                                     // a zone's: its middle, z its bottom
    double facing = 0, size = 0;                     // compass degrees; a gate's size or a zone's radius
    double top = 0;                                  // a zone's
    std::vector<MapPoint> points;                    // a path's
    std::vector<ContentValue> values;                // its item's fields, in their order
};
struct MapFile {
    static constexpr int kMostThings = 200, kMostPoints = 32;
    static constexpr size_t kMostBytes = 64 << 10;
    ContentMap decl;                                 // what it was read by
    std::string mod, name;
    bool placed = false;
    double lat = 0, lon = 0;                         // where its take-off is: never the game's to know
    std::vector<ContentValue> values;
    std::vector<MapThing> things;
    int count(int item) const;
};

// A map's file, for that mod's map. False: why not, in a few words.
bool read_map(const std::string& text, const std::string& mod, const ContentMap& decl, MapFile* out, std::string* why);

// The map as it stands to this take-off: every thing moved by (east, north), and then what is flown at kept clear -
// no lower than it can safely be, and not over the pilot's head. In a room (indoors) only what is below its floor is moved.
constexpr double kMapClearM = 10.0;                  // from the take-off, along the ground
constexpr double kMapLowM = 3.0;                     // over it
void settle(MapFile* m, double east, double north, bool indoors);

// JSON as lines of at most some 200 characters, plain letters only: what a page of the goggles sends.
std::string json_lines(const std::string& json);

}  // namespace armod
