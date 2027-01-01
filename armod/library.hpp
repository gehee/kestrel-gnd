#pragma once
// The mods there are on these goggles (fpvOS ModKit): the ones that came with them (mods/, built
// into the program) and the ones the pilot put on (a folder of folders and zips, of every kind
// together: mod.json says which, armod/mod_kinds.hpp). Each is read and checked once; one that
// cannot be used - a kind this fpvOS does not know among them - is still listed, with the reason,
// so that nobody wonders where it went.
//
// A game's engine is "luau" (its rules are its script, armod/script_game) or "program" (armod/program.hpp).
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "ar/games.hpp"
#include "armod/package.hpp"
#include "armod/vm.hpp"

namespace armod {

struct BuiltinFile {
    const char* mod;
    const char* name;
    const unsigned char* data;
    size_t size;
};
extern const BuiltinFile kBuiltinFiles[];
extern const unsigned char kDefaultSounds[];   // armod/default-sounds.json, and a 0
// The goggles' own sounds, for what a mod has none of (ar/cue): made from that file, once.
std::shared_ptr<const sound::SoundSet> default_sounds();
extern const int kBuiltinFileCount;

struct Mod {
    std::shared_ptr<const Package> pkg;   // null: it could not be read at all
    std::string id, name;                 // (the file's name, where the mod's own is not known)
    std::string kind;                     // "ar-game", "theme", or a word this fpvOS does not know; "": it could not be read
    std::string path;                     // where it was put on; "": it came with the goggles
    std::string from;                     // where the Companion that put it on got it ("github:owner/repo@commit tag"); "": not said
    std::string problem;                  // why it cannot be played here ("NOT FOR THIS RECEIVER"); "": it can
    std::string detail;                   // and the whole of it, for the author
    std::shared_ptr<const ar::GameSource> source;   // what makes its game
    int slot = -1;                        // its place in AR's panel, for one that came with the goggles (Library::slot)
    // An update of a game that came with the goggles, put on since: the version that came. ok(): it is played in that
    // one's place, and counts as one of the goggles' own (pkg->builtin). Not ok(): the one that came is played.
    std::string included;
    bool ok() const { return problem.empty(); }
    bool game() const { return kind == "ar-game"; }   // one of AR's panel
};

class Library {
public:
    static constexpr int kMost = 64;
    // The ones that came with the goggles.
    void load_builtin(const VmLimits& lim = VmLimits());
    // And the ones in a folder: each folder or .zip in it is one. One whose id is taken already
    // (by a built-in one, or twice) is listed as such and not played.
    // older: a folder an older fpvOS kept them in, read only for what is not here already.
    // A mod is read whole to be listed: once every place is taken (kMost), the rest of a folder is not read.
    void scan(const std::string& dir, const VmLimits& lim = VmLimits(), bool older = false);
    // How many of the folders' mods scan() has read from the card.
    int read() const { return read_; }
    void clear() { mods_.clear(); }
    // Mods written the way the goggles' first games are ("api": "1.0": the script inside the goggles' program, with the
    // goggles' own things) and those with a program of their own: not for the pilot's mods. The tests of that way ask for it.
    static inline bool old_ways = false;
    const std::vector<Mod>& mods() const { return mods_; }
    const Mod* find(const std::string& id) const;
    // The built-in one that has a place of its own in AR's panel: 0 AR Gates, then as ar::GameId
    // numbers them (1 Pop-up Gates ... 9 Lockdown; 8 is Worlds, whichever of its worlds is chosen). Null: not one of those, or it is not there.
    const Mod* slot(int game) const;
    // What makes the game of a place in the panel, or (game kModSlot) of the mod of that id. Null:
    // there is none, or it cannot be played here.
    std::shared_ptr<const ar::GameSource> source(int game, const std::string& id) const;
    static constexpr int kModSlot = (int)ar::GameId::kMod;
    // The ones the pilot put on: mods of their own, no updates of the goggles' games.
    std::vector<const Mod*> installed() const;
    // All that can be taken off again: those, and the updates.
    std::vector<const Mod*> removable() const;
    // The one of that id that can be taken off (it may be an update); null: there is none.
    const Mod* put_on(const std::string& id) const;
    // The game of that id that came with the goggles, or the update in its place; null: none did.
    const Mod* came(const std::string& id) const;
    // One mod from the files it is made of (the kit's checker, the tests).
    // programs: the built programs these goggles run (read_programs); null: not asked (the checker).
    static Mod make(std::shared_ptr<Package> pkg, bool builtin, const VmLimits& lim, const std::map<std::string, std::string>* programs = nullptr);
    // A mod with a program of its own ("engine": "program") is run only when the Companion put that very
    // zip on these goggles: it is the Companion that looks at where the program was built. What it put on
    // is kept in a file of the goggles' own, not on the card: a line each, the mod's id and its zip's
    // SHA-256. An update of a game that came with the goggles is in it too: a zip on the card that has such
    // a game's id is nobody's word for being ours. Read before scan().
    void read_programs(const std::string& file);

private:
    void add(Mod m);
    bool update(Mod* m, Package* pkg);
    std::vector<Mod> mods_;
    int read_ = 0;
    std::map<std::string, std::string> programs_;
};

// The repository the updates of a game that comes with the goggles are released from, "gehee/fpvOS_mod_ar_popup_gates";
// and whether a mod's from line (below) is a release of it.
std::string home_repo(const std::string& id);
bool from_home(const std::string& id, const std::string& line);
// Two versions ("1.10.0"): under 0, 0 or over 0, as a is older than b, the same, or newer.
int version_order(const std::string& a, const std::string& b);

// The file of read_programs: a mod's program (or update) allowed (its zip's SHA-256), or with "" no longer.
bool allow_program(const std::string& file, const std::string& id, const std::string& sum);

// The pilot's mods in one folder moved to another (from the goggles' own memory to the SD card,
// where an update of fpvOS does not reach): each folder or .zip, whole or not at all. One of the
// same name that is there already is replaced: what is in `from` was put on last. How many moved.
// most_bytes, where it is not 0: only as many as fit in that, the smallest first (the way back, into
// the goggles' own memory, which is small); *left: how many stayed for want of room.
int move_mods(const std::string& from, const std::string& to, uint64_t most_bytes = 0, int* left = nullptr);

// The mods of a folder an older fpvOS kept them in ("ar-mods"), taken into the one this fpvOS reads:
// each folder or .zip that has none of its name there yet (one that has stays where it was, untouched),
// and the old folder itself once it is empty. How many moved.
int adopt_mods(const std::string& old_dir, const std::string& dir);

// Where a mod was got from, kept beside it in its folder (".<its file's name>.from", one line): written, read
// ("": none), and gone with "". Two forms: "github:owner/repo@TAG sha256:<64 hex>" (a release: the zip itself is
// named), and from before releases "github:owner/repo@<40 hex commit> REF".
constexpr size_t kMostFrom = 260;
bool from_ok(const std::string& line);
// The SHA-256 a release's line names; "": the line is not of that form.
std::string from_sum(const std::string& line);
void write_from(const std::string& mod_path, const std::string& from);
std::string read_from(const std::string& mod_path);


}  // namespace armod
