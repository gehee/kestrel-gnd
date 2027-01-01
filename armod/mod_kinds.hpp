#pragma once
// fpvOS ModKit: the kinds of mod there are ("kind" in mod.json). Every kind shares the package (a
// folder or a zip with mod.json at its top), its id, name, version, author, licence, "devices" and
// options, and how it is checked, put on, turned off and taken off. What differs is kept apart, a
// kind each: its reader (what else mod.json and the folder may hold), its limits and its tools.
//
//   ar-game   a game drawn into the live picture. Its rules are a script in a box (armod/vm): it
//             can add things to the world and read the flight, and nothing else - no setting of
//             the goggles, no file, no network.
//   theme     how the HUD looks. Data only: it runs no code. Named here so that one is told apart
//             from a mistake; this fpvOS has no reader for it yet.
//
// Off limits to every kind, now and later: radio power, country limits, link settings, updates,
// the network, and the critical warnings (battery, link, heat), which stay the goggles' own.
//
// A kind this fpvOS does not know is no error: the mod is listed with its name and a plain reason,
// and is not used.
#include <string>

namespace armod {

struct ModKind {
    const char* id;       // "ar-game": the word in mod.json
    const char* was;      // an older word for it, still read ("mode"); null: none
    const char* names;    // "AR GAMES": the heading of its group on the goggles
    const char* title;    // "AR games": the same on the Companion's page
    const char* one;      // "an AR game"
    bool here;            // this fpvOS reads and runs it
    const char* later;    // what a card says of one that is not here yet
};

inline constexpr ModKind kModKinds[] = {
    { "ar-game", "mode", "AR GAMES", "AR games", "an AR game", true, "" },
    { "theme", nullptr, "THEMES", "Themes", "a theme", false, "THEMES COME WITH A LATER fpvOS" },
};

// By the word in mod.json, the older one too. Null: not a kind this fpvOS knows.
inline const ModKind* mod_kind(const std::string& word) {
    for (const ModKind& k : kModKinds)
        if (word == k.id || (k.was && word == k.was)) return &k;
    return nullptr;
}

inline constexpr const char* kArGame = "ar-game";
inline constexpr const char* kTheme = "theme";

}  // namespace armod
