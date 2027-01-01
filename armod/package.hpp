#pragma once
// A mod of fpvOS ModKit as it is on disk: a folder or a zip with "mod.json" (what it is) at its
// top - the same thing as its repository. Nothing here runs it: this reads it, checks it against
// the limits and says in plain words what is wrong with it.
//
//   my-mod/
//     mod.json         its kind (armod/mod_kinds.hpp), id, name, version, who made it, where it runs, its options
//     main.luau        an AR game's rules (other .luau files beside it: require("name"))
//     sounds.json      its sounds, by name: recipes the goggles make them from (armod/recipe), or files
//     sounds/*.wav     those files; one that sounds.json does not name is a sound of its own name
//     cover.jpg        its picture on AR's page: 16 to 9, 1280 x 720 at the most
//     assets/          meshes, drawings
//
// What every kind shares is read first; the rest is the kind's own (here: an AR game's). A mod of a
// kind this fpvOS has no reader for is read as far as what is shared, and is told so by runs_here.
//
// A zip is read in memory and never unpacked (armod/unzip).
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "armod/content.hpp"
#include "armod/unzip.hpp"
#include "synth/sound_set.hpp"

namespace armod {

// The script API this build speaks. 0.x: still moving; a mod asks for the one it was written
// for, and runs where that is no newer than this.
// 2: its script has a process of its own (armod/scene, modhost/), and brings models. 1: its script runs in the
// goggles' program and puts up the goggles' own things, as the games that came with them do. Both run.
constexpr int kApiMajor = 2, kApiMinor = 0;
constexpr int kApiOldMinor = 1;               // of 1.x (a mod that says 0.1 is one of 1.0's first form, and runs)
constexpr const char* kApiText = "2.0";
constexpr const char* kApiOldText = "1.1";
// What a mod can ask for in "uses", beyond the basics.
constexpr const char* const kFeatures[] = { "tricks", "store", "sound", "button", "courses", "content" };

struct PackageLimits {
    ZipLimits zip;
    size_t most_source = 256u << 10;        // one .luau
    size_t most_sources = 1u << 20;         // all of them
    size_t most_manifest = 32u << 10;
    size_t most_cover = 400u << 10;         // a picture
    int most_cover_w = 1280, most_cover_h = 720;
    bool program_apart = false;             // the checker, on the mod's source: its program is built beside it, not in it yet
    size_t most_sounds = 32;                // sounds, by name
    size_t most_sounds_json = 128u << 10;
    size_t most_wav = 1u << 20;             // a file
    bool assets_left = false;               // a zip's models and pictures are not read, only named: the mod's own process reads them (modhost/)
    size_t most_folder = 16u << 20;         // a mod as a folder is read whole: larger ones go on as their zip
    double most_wav_s = 10, most_loop_s = 30;   // seconds: one played once, one that goes round
    size_t most_sound = 16u << 20;          // all of them once made: 48 kHz, two channels, 16 bits
};

struct Manifest {
    int format = 1;
    std::string kind = "ar-game";           // armod/mod_kinds.hpp: its own word for it ("mode" is read as "ar-game"); one not known is kept as written
    std::string id;                         // "popup-gates"
    std::string name;                       // "POP-UP GATES", as the card says it
    std::string version;                    // "1.0.0"
    std::string author, licence;
    std::string engine;                     // "luau"; "program": its own built code, run in a box (armod/program.hpp)
    std::string api;                        // "2.0"
    bool own_process() const { return engine == "luau" && !api.empty() && api.compare(0, 2, "2.") == 0; }
    std::vector<std::string> devices;       // "soc:rk3568", "caddx-ascent-vrx-pro"
    std::vector<std::string> plays;         // "gps", "vision", "indoor"
    std::vector<std::string> uses;
    std::string play_area = "optional";     // "optional", "required", "none"
    std::string help;                       // the card's
    std::string ready;                      // said on the ground, before the first flight
    std::vector<std::string> how;           // short steps, before the flight
    struct Best {
        std::string kind = "number";        // or "time"
        std::string unit, one;              // "POINTS", "POINT"
        bool higher = true;
    } best;
    // An option of the game's, on its own page in AR's panel and in the Companion: the goggles draw
    // it, keep what the pilot chose and give it to the game (settings.<id>). A mod writes no menu.
    struct Setting {
        enum Kind {
            kChoice,                        // one of a few words: its number, from 0
            kSwitch,                        // on or off: 1 or 0 (true or false to a script)
            kNumber,                        // a whole number, from..to by step: the number itself
            kPage,                          // a row that opens a page of the goggles' own (AR Courses): only for what came with them
        };
        static constexpr int kMost = 8, kMostChoices = 8;
        std::string id, name;
        std::string help;                   // one line, said while the row has the cursor
        Kind kind = kChoice;
        std::vector<std::string> choices;
        int from = 0, to = 0, step = 1;
        std::string unit;                   // after a number: "M", "%"
        std::string zero;                   // said in the place of a number's 0, where 0 is one of them: "OFF"
        int def = 0;
        bool difficulty = false;            // a harder or an easier game: each of its values keeps a best of its own
        // Shown only while another of the game's options (a choice or a switch, before this one) is one of these
        // values: "when": { "world": [1, 2] }. Empty: always. Not shown, it keeps its value and the game still has it.
        std::string when;
        std::vector<int> when_is;
        // Whether v is one of its values; the one nearest to it; and the one a step on (dir 1) or back (-1) -
        // round: past the last, the first again, else it stays.
        bool takes(int v) const;
        int nearest(int v) const;
        int stepped(int v, int dir, bool round) const;
        std::string says(int v) const;      // "EASY", "ON", "40 M"
        const char* kind_name() const;
    };
    std::vector<Setting> settings;
    const Setting* setting(const std::string& id) const;
    // What the pilot can make for it (armod/content.hpp): its maps, and the declaration of each as it is in mod.json.
    std::vector<ContentMap> content;
    std::string content_text;
    const ContentMap* map(const std::string& id) const;
    // Whether s is to be shown, the options being as now(option) says.
    template <class Now> bool shown(const Setting& s, Now now) const {
        const Setting* on = s.when.empty() ? nullptr : setting(s.when);
        if (!on) return true;
        const int v = now(*on);
        for (int is : s.when_is) if (is == v) return true;
        return false;
    }

    bool plays_by(const char* what) const;
    bool wants(const char* feature) const;
    // A "page" setting that opens one of the goggles' own pages: "courses", for a mod that uses them.
    bool page(const Setting& s) const { return s.kind == Setting::kPage && s.id == "courses" && wants("courses"); }
};

struct Package {
    Manifest m;
    std::map<std::string, std::string> files;   // by name in the mod; "mod.json" among them
    std::map<std::string, uint32_t> left;       // the files of its zip that were not read, with their CRC-32 (PackageLimits::assets_left)
    std::string from;                           // where it was read from
    std::string sum;                            // read from a zip: that zip's SHA-256 (what a release of it is named by); "": not worked out
    bool builtin = false;                       // came with the goggles
    std::shared_ptr<const sound::SoundSet> sounds;   // what of its sounds can be played; null: it brings none
    std::set<std::string> silent;               // the names of those that cannot
    std::vector<std::string> notes;             // not wrong, but worth saying (the checker prints them)
    const std::string* file(const std::string& name) const {
        const auto it = files.find(name);
        return it == files.end() ? nullptr : &it->second;
    }
    // Its picture, by its name in the mod; "": it has none that can be shown (why, in notes). now(option):
    // what each option is - one that is a choice can have a picture for each of its values, cover-<id>-<n>.jpg.
    template <class Now> std::string cover(Now now) const {
        for (const Manifest::Setting& s : m.settings) {
            const std::string name = "cover-" + s.id + "-" + std::to_string(now(s)) + ".jpg";
            if (file(name) && m.shown(s, now)) return name;
        }
        return file("cover.jpg") ? "cover.jpg" : "";
    }
    // A program mod's built program for a chip ("rk3568"): bin/<soc>/main. Null: it has none for it.
    const std::string* program_for(const std::string& soc) const { return file("bin/" + soc + "/main"); }
    // The one this build runs. (The preview on a computer has no chip of its own: it tries the first there is.)
    const std::string* program_here() const;
    // Its files as they are: 8 hex digits, another when any of them changes.
    std::string mark() const;
    std::string key() const { return m.id + "@" + m.version + "#" + mark(); }
};

// A JPEG's size, from its own head. False: not one, or of a kind that is not read here.
// A name a sound can have, and how much of the memory for them it takes once it is made.
bool sound_name_ok(const std::string& s);
size_t size_of_sound(const sound::SoundSource& s);
bool jpeg_size(const std::string& data, int* w, int* h);

// "mod.json" as text. False: what is wrong with it, with the line where there is one.
bool read_manifest(const std::string& json, Manifest* m, std::vector<std::string>* notes, std::string* why);

// From files already in memory (a zip's, a folder's, the built-in ones).
bool make_package(std::vector<ZipFile> files, const PackageLimits& lim, Package* out, std::string* why);
bool load_zip(const std::string& path, const PackageLimits& lim, Package* out, std::string* why);
bool load_zip(const uint8_t* zip, size_t n, const PackageLimits& lim, Package* out, std::string* why);
// A zip's SHA-256, a piece at a time; "": it cannot be read.
std::string zip_sum(const std::string& path);
// A folder, as a git repository is: files that start with a dot are left out.
bool load_folder(const std::string& path, const PackageLimits& lim, Package* out, std::string* why);
// Either.
bool load_path(const std::string& path, const PackageLimits& lim, Package* out, std::string* why);

// Whether this build can run it: its kind, the API it asks for, its features, its engine. False: why,
// as a card says it ("NEEDS A NEWER fpvOS").
// "page" in mod.json is kept for the mod's own page in the Companion. Nothing reads it yet: goggles say what is wrong
// with it and take the mod all the same; the checker lets no mod out with it written another way. What is wrong.
std::vector<std::string> reserved_problems(const std::string& mod_json);
bool runs_here(const Manifest& m, std::string* why);
// For a mod whose kind this fpvOS does not use: a sentence saying so ("this is a theme: ..."). "": it does.
std::string kind_refusal(const Manifest& m);

}  // namespace armod
