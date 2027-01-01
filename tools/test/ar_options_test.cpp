// Each AR game's own options (hud/ar_game_options, the page AR's panel opens on a game, and the
// games' groups on the Companion's AR page): what is chosen is kept by the game's id and read back
// after a restart; what was chosen before there were pages (Air Race's level and distance, Sky
// canyon in Worlds, AR Gates' ghost and rabbit) is what is chosen now; a kept value that is not one
// of the option's values any more counts as not chosen; nothing is changed while armed; and the
// panel's rows and the Companion's items come from the same list, the mod's "settings".
// All of it made up here.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <filesystem>
#include <iterator>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

#include "armod/devices.hpp"
#include "armod/script_game.hpp"
#include "armod/library.hpp"
#include "hud/ar_game_options.hpp"
#include "hud/ar_settings.hpp"
#include "hud/ar_view.hpp"
#include "hud/settings.hpp"

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
using Check = kestrel_ui::remote_config::Page::Check;
using kestrel_ui::ArLauncher;

static bool has(const std::string& s, const std::string& what) { return s.find(what) != std::string::npos; }
static void write(const std::string& f, const std::string& s) { std::ofstream(f, std::ios::binary) << s; }

static std::map<std::string, std::string> lines(const std::string& text) {
    std::map<std::string, std::string> m;
    std::istringstream in(text);
    std::string l;
    while (std::getline(in, l)) {
        const size_t c = l.find(": ");
        CHECK(c != std::string::npos && l.size() < 600);
        for (unsigned char x : l) CHECK(x >= 0x20 && x <= 0x7e);
        if (c != std::string::npos) CHECK(m.emplace(l.substr(0, c), l.substr(c + 2)).second);   // each once
    }
    return m;
}

// A pilot's mod with one option of each kind; `pace` as an older version of it had it, with two
// more words, and as a newer one has it.
static std::string mod_json(const std::string& id, const std::string& name, const std::string& settings) {
    return "{\"format\":1,\"kind\":\"mode\",\"id\":\"" + id + "\",\"name\":\"" + name + "\",\"version\":\"1.0.0\",\"author\":\"Nobody\",\"engine\":\"luau\",\"api\":\"2.0\","
           "\"devices\":[\"soc:" + armod::this_device().soc + "\"],\"plays\":[\"gps\"],\"card\":{\"help\":\"Rings in a row, made up for a test.\"}" +
           (settings.empty() ? "" : ",\"settings\":[" + settings + "]") + "}";
}
static const char* kRings =
    R"({"id":"pace","name":"PACE","choices":["SLOW","NORMAL","FAST"],"default":1,"difficulty":true,"help":"How fast the rings come."},)"
    R"({"id":"wind","name":"WIND","kind":"switch","default":false,"help":"The rings drift."},)"
    R"({"id":"rings","name":"RINGS","kind":"number","from":5,"to":20,"step":5,"default":10,"help":"How many rings a run is."},)"
    R"({"id":"rest","name":"REST","kind":"number","from":0,"to":30,"step":10,"default":0,"unit":"S","zero":"NONE","help":"A rest between runs."})";

int main() {
    char tmp[] = "/tmp/ar_options_XXXXXX";
    const std::string root = mkdtemp(tmp), conf = root + "/conf", dir = root + "/mods";
    mkdir(dir.c_str(), 0755);
    for (const char* id : { "test-rings", "no-options" }) mkdir((dir + "/" + id).c_str(), 0755);
    write(dir + "/test-rings/mod.json", mod_json("test-rings", "TEST RINGS", kRings));
    write(dir + "/test-rings/main.luau", "return {}");
    write(dir + "/no-options/mod.json", mod_json("no-options", "NO OPTIONS", ""));
    write(dir + "/no-options/main.luau", "return {}");
    auto lib = std::make_shared<armod::Library>();
    lib->load_builtin();
    lib->scan(dir);
    const armod::Mod* rings = lib->find("test-rings");
    const armod::Mod* race = lib->find("air-race");
    const armod::Mod* worlds = lib->find("worlds");
    const armod::Mod* gates = lib->find("ar-gates");
    CHECK(rings && rings->ok() && rings->pkg && rings->pkg->m.settings.size() == 4);
    CHECK(race && race->ok() && worlds && worlds->ok() && gates && gates->ok());
    if (!rings || !rings->ok() || !race || !worlds || !gates) { std::printf("the mods were not made: %s\n", rings ? rings->detail.c_str() : "?"); return 1; }
    // (a test waits for a script to be read and to answer: no picture is owed here)
    for (const armod::Mod& m : lib->mods())
        if (m.source) {
            auto* src = const_cast<armod::ScriptSource*>(static_cast<const armod::ScriptSource*>(m.source.get()));
            src->run.wait_load = true;
            src->run.box.answer_ms = 2000;
        }
    auto opt = [&](const armod::Mod* m, const char* id) {
        const armod::Manifest::Setting* o = m->pkg->m.setting(id);
        if (!o) { std::printf("FAIL: %s has no option %s\n", m->id.c_str(), id); fails++; static const armod::Manifest::Setting none; return &none; }
        return o;
    };

    // The games that came with the goggles: what moved out of the panel is theirs now, and no game has more than fit a page.
    CHECK(opt(race, "race_level")->difficulty && opt(race, "race_level")->choices.size() == 3 && opt(race, "race_gap")->kind == armod::Manifest::Setting::kNumber);
    CHECK(opt(worlds, "canyon")->zero == "NEW EACH FLIGHT" && opt(worlds, "canyon")->to == 999);
    CHECK(opt(gates, "courses")->kind == armod::Manifest::Setting::kPage && opt(gates, "ghost")->kind == armod::Manifest::Setting::kSwitch && opt(gates, "rabbit")->choices.size() == 6);
    // "when": an option shown only for a value of another. What is wrong with one is said.
    {
        const std::string by = R"({"id":"world","name":"WORLD","choices":["A","B"]},{"id":"fast","name":"FAST","kind":"switch"},{"id":"n","name":"N","kind":"number","from":0,"to":3},)";
        auto read = [&](const std::string& settings, armod::Manifest* m) {
            std::string why;
            std::vector<std::string> notes;
            *m = armod::Manifest();
            if (!armod::read_manifest(mod_json("whens", "WHENS", settings), m, &notes, &why)) return why.empty() ? std::string("?") : why;
            for (const std::string& n : notes) if (has(n, "setting")) return "note: " + n;   // (not the word for its kind)
            return std::string();
        };
        armod::Manifest m;
        std::string got = read(std::string(by).replace(by.find("\"n\""), 3, "\"nn\"") + R"({"id":"deep","name":"DEEP","kind":"switch","when":{"world":[1]}},{"id":"wild","name":"WILD","kind":"switch","when":{"fast":[true]}})", &m);
        if (!got.empty()) std::printf("when: %s\n", got.c_str());
        CHECK(got.empty() && m.settings.size() == 5);
        for (int w = 0; w < 2; w++) for (int f = 0; f < 2; f++) {
            const auto now = [&](const armod::Manifest::Setting& s) { return s.id == "world" ? w : s.id == "fast" ? f : 0; };
            if (m.settings.size() == 5) CHECK(m.shown(m.settings[0], now) && m.shown(m.settings[3], now) == (w == 1) && m.shown(m.settings[4], now) == (f == 1));
        }
        const std::string ok = std::string(by).replace(by.find("\"n\""), 3, "\"nn\"");
        for (const char* bad : { R"({"world":[2]})", R"({"world":[]})", R"({"world":1})", R"({"nn":[1]})", R"({"later":[1]})", R"({"fast":[1]})", R"({"world":[true]})", R"({"world":[1],"fast":[true]})", "[]", R"({"deep":[true]})", R"({"world":[-1]})" })
            CHECK(has(read(ok + R"({"id":"deep","name":"DEEP","kind":"switch","when":)" + bad + "}", &m), "when"));
        CHECK(has(read(ok + R"({"id":"deep","name":"DEEP","kind":"switch","when":{"world":[1]}},{"id":"more","name":"MORE","kind":"switch","when":{"deep":[true]}})", &m), "of its own"));
    }
    int with = 0;
    for (const armod::Mod& m : lib->mods()) {
        if (!m.pkg) continue;
        CHECK((int)m.pkg->m.settings.size() <= ArLauncher::kMostOptions);
        if (!m.pkg->m.settings.empty()) with++;
        for (const auto& o : m.pkg->m.settings) CHECK(!o.help.empty() && o.help.size() <= 120 && o.name.size() <= 20);
    }
    CHECK(with == 6);   // (Air Race, Worlds, AR Gates, Lockdown and Freestyle Playground, and the test's)

    // 1. Nothing chosen: each as its game came, and nothing in the file.
    {
        write(conf, "ar_on: true\n");
        Settings s;
        s.load(conf);
        ArGameOptions o(s);
        CHECK(o.get("test-rings", *opt(rings, "pace")) == 1 && o.get("test-rings", *opt(rings, "wind")) == 0);
        CHECK(o.get("test-rings", *opt(rings, "rings")) == 10 && o.get("test-rings", *opt(rings, "rest")) == 0);
        CHECK(o.get("air-race", *opt(race, "race_level")) == 0 && o.get("air-race", *opt(race, "race_gap")) == 100);
        CHECK(o.get("worlds", *opt(worlds, "canyon")) == 0 && o.get("ar-gates", *opt(gates, "ghost")) == 0 && o.get("ar-gates", *opt(gates, "rabbit")) == 0);
        CHECK(!has(s.all_text(), "mod_"));

        // Chosen: kept by the game's id, at once; only one of its values is taken.
        CHECK(o.set("test-rings", *opt(rings, "pace"), 2) && o.set("test-rings", *opt(rings, "wind"), 1));
        CHECK(o.set("test-rings", *opt(rings, "rings"), 20) && o.set("test-rings", *opt(rings, "rest"), 30));
        CHECK(!o.set("test-rings", *opt(rings, "pace"), 3) && !o.set("test-rings", *opt(rings, "pace"), -1));
        CHECK(!o.set("test-rings", *opt(rings, "rings"), 12) && !o.set("test-rings", *opt(rings, "rings"), 25) && !o.set("test-rings", *opt(rings, "wind"), 2));
        CHECK(!o.set("ar-gates", *opt(gates, "courses"), 1));   // (a row that opens a page: nothing to keep)
        CHECK(o.get("test-rings", *opt(rings, "pace")) == 2 && o.get("test-rings", *opt(rings, "rings")) == 20);
        const std::string all = s.all_text();
        CHECK(has(all, "mod_test-rings_pace: 2") && has(all, "mod_test-rings_wind: 1") && has(all, "mod_test-rings_rings: 20") && has(all, "mod_test-rings_rest: 30"));

        // As it came again: not kept at all (a newer mod's default is then taken by who never chose).
        CHECK(o.set("test-rings", *opt(rings, "rings"), 10));
        CHECK(!has(s.all_text(), "mod_test-rings_rings"));
        CHECK(o.defaults(rings->pkg->m) == 3 && o.defaults(rings->pkg->m) == 0);
        CHECK(!has(s.all_text(), "mod_") && o.get("test-rings", *opt(rings, "pace")) == 1);

        // Every game's at once, as the pictures are made from them.
        CHECK(o.set("test-rings", *opt(rings, "pace"), 0));
        const ArGameOptions::Values v = o.all(*lib);
        CHECK(ArGameOptions::of(v, lib.get(), "test-rings", "pace") == 0 && ArGameOptions::of(v, lib.get(), "test-rings", "rings") == 10);
        CHECK(ArGameOptions::of(v, lib.get(), "air-race", "race_gap") == 100 && ArGameOptions::of(v, lib.get(), "no-such", "x") == 0);
        CHECK(!v.count("ar-gates.courses") && v.count("ar-gates.ghost"));
        CHECK(ArGameOptions::of({}, lib.get(), "test-rings", "pace") == 1);   // (not read yet: as it came)
    }

    // 2. After a restart: what the file holds, by the game's id. And what was chosen before there were
    // pages is what is chosen now, kept where it was - an older fpvOS put back reads it as it left it.
    {
        write(conf, "mod_test-rings_pace: 2\nmod_test-rings_rest: 20\nmod_test-rings_wind: 1\n"
                    "ar_air_race_level: 2\nar_race_gap_pct: 130\nar_canyon_no: 417\nar_ghost: true\nar_rabbit: 5\nar_lines: 3\n");
        Settings s;
        s.load(conf);
        ArGameOptions o(s);
        CHECK(o.get("test-rings", *opt(rings, "pace")) == 2 && o.get("test-rings", *opt(rings, "rest")) == 20 && o.get("test-rings", *opt(rings, "wind")) == 1);
        CHECK(o.get("air-race", *opt(race, "race_level")) == 2 && o.get("air-race", *opt(race, "race_gap")) == 130);
        CHECK(o.get("worlds", *opt(worlds, "canyon")) == 417);
        CHECK(o.get("ar-gates", *opt(gates, "ghost")) == 1 && o.get("ar-gates", *opt(gates, "rabbit")) == 4);   // (5 %: its fifth word)
        CHECK(o.get("ar-gates", *opt(gates, "lines")) == 2);   // (the last 3: its third word)

        CHECK(o.set("air-race", *opt(race, "race_level"), 1) && o.set("air-race", *opt(race, "race_gap"), 70));
        CHECK(o.set("worlds", *opt(worlds, "canyon"), 0) && o.set("ar-gates", *opt(gates, "ghost"), 0) && o.set("ar-gates", *opt(gates, "rabbit"), 5) && o.set("ar-gates", *opt(gates, "lines"), 1));
        const std::string all = s.all_text();
        CHECK(has(all, "ar_air_race_level: 1") && has(all, "ar_race_gap_pct: 70") && has(all, "ar_canyon_no: 0") && has(all, "ar_rabbit: 10"));
        CHECK(!has(all, "mod_air-race") && !has(all, "mod_worlds") && !has(all, "mod_ar-gates"));
        CHECK(!s.get(hud::setting::ar_ghost) && s.get(hud::setting::ar_rabbit) == 10 && s.get(hud::setting::ar_lines) == 1);
        CHECK(!o.set("air-race", *opt(race, "race_gap"), 75) && !o.set("worlds", *opt(worlds, "canyon"), 1000));
        CHECK(o.defaults(race->pkg->m) == 2 && s.get(hud::setting::ar_air_race_level) == 0 && s.get(hud::setting::ar_race_gap_pct) == 100);
    }

    // 2b. What a build before fpvOS ModKit kept (as "ar_game_..."): still read; the new name wins where both are;
    // the next change is kept under the new name and the old line goes, also when the change is back to as it came.
    {
        write(conf, "ar_game_test-rings_pace: 2\nar_game_test-rings_rest: 20\nar_game_test-rings_wind: 1\n"
                    "ar_game_test-rings_rings: 20\nmod_test-rings_rings: 5\n");
        Settings s;
        s.load(conf);
        ArGameOptions o(s);
        CHECK(o.get("test-rings", *opt(rings, "pace")) == 2 && o.get("test-rings", *opt(rings, "rest")) == 20 && o.get("test-rings", *opt(rings, "wind")) == 1);
        CHECK(o.get("test-rings", *opt(rings, "rings")) == 5);
        CHECK(o.set("test-rings", *opt(rings, "rest"), 30) && o.get("test-rings", *opt(rings, "rest")) == 30);
        CHECK(o.set("test-rings", *opt(rings, "pace"), 1) && o.get("test-rings", *opt(rings, "pace")) == 1);
        const std::string all = s.all_text();
        CHECK(has(all, "mod_test-rings_rest: 30") && !has(all, "ar_game_test-rings_rest") && !has(all, "test-rings_pace"));
        CHECK(has(all, "ar_game_test-rings_wind: 1"));   // (not touched: left where it is)
    }

    // 2c. The art style is Worlds' alone, low poly as it comes; a neon chosen there stays. A low poly an earlier
    // build kept for another game, in the goggles' memory, in the game's own file or for all of AR, says nothing.
    {
        namespace fs = std::filesystem;
        const fs::path at = fs::path(conf).parent_path() / "styles" / "fpvos" / "mod-settings";
        auto lib = std::make_shared<armod::Library>();
        lib->load_builtin();
        std::string low = "ar_style: 1\n";
        fs::create_directories(at);
        for (const armod::Mod& m : lib->mods()) {
            if (m.id == "worlds") continue;
            low += "mod_" + m.id + "_art_style: 1\nar_game_" + m.id + "_art_style: 1\n";
            write((at / (m.id + ".conf")).string(), "art_style: 1\n");
        }
        const auto* a = lib->find("worlds")->pkg->m.setting("art_style");
        CHECK(a && a->def == 1);
        // The look each game is drawn in, as the panel turns it on.
        auto looks = [&](const ArGameOptions& o, int worlds) {
            int seen = 0;
            for (const char* card : { "ar_gates", "ar_popup", "ar_coins", "ar_tower", "ar_air_race", "ar_bando", "ar_snake", "ar_lockdown", "ar_worlds" }) {
                ArChoice c;
                c.mods = lib;
                c.options = o.all(*lib);
                if (!c.set(card, 1) || !c.mod_on()) { std::printf("%s: not a card\n", card); CHECK(false); continue; }
                seen++;
                CHECK((c.mod_on()->pkg->m.setting("art_style") != nullptr) == (c.mod_on()->id == "worlds"));
                CHECK(c.style() == (c.mod_on()->id == "worlds" ? worlds : 0));
            }
            CHECK(seen == 9);
        };
        for (const std::string& dir : { std::string(), at.string() }) {
            write(conf, low);
            {
                Settings s;
                s.load(conf);
                ArGameOptions o(s);
                o.keep_in(dir, *lib);
                looks(o, 1);
                CHECK(o.set("worlds", *a, 0));
                looks(o, 0);
                write(conf, s.all_text());
            }
            Settings s;   // (the next start)
            s.load(conf);
            ArGameOptions o(s);
            o.keep_in(dir, *lib);
            looks(o, 0);
            CHECK(o.set("worlds", *a, 1));
            looks(o, 1);
        }
        for (const char* kept : { "mod_worlds_art_style: 0\n", "mod_worlds_art_style: 1\n" }) {
            write(conf, kept);
            Settings s;
            s.load(conf);
            looks(ArGameOptions(s), kept[22] - '0');
        }
    }

    // 2d. On the recordings partition: a file for each game, in a folder beside the mods. What the goggles
    // remembered is taken there, a game's own file is what counts, and nothing of one game is in another's.
    {
        namespace fs = std::filesystem;
        const fs::path at = fs::path(conf).parent_path() / "partition" / "fpvos" / "mod-settings";
        const auto file = [&](const char* id) {
            std::ifstream f(at / (std::string(id) + ".conf"));
            return std::string(std::istreambuf_iterator<char>(f), {});
        };
        armod::Library built;
        built.load_builtin();
        const auto* fire = built.find("lockdown")->pkg->m.setting("fire");
        const auto* world = built.find("worlds")->pkg->m.setting("world");
        const auto* ghost = built.find("ar-gates")->pkg->m.setting("ghost");
        const auto* level = built.find("air-race")->pkg->m.setting("race_level");
        write(conf, "mod_lockdown_fire: 1\nar_ghost: true\n");
        {
            Settings s;
            s.load(conf);
            ArGameOptions o(s);
            o.keep_in("", built);   // no partition: the goggles' own memory
            CHECK(o.get("lockdown", *fire) == 1 && !fs::exists(at));
            o.keep_in(at.string(), built);
            CHECK(o.get("lockdown", *fire) == 1 && o.get("ar-gates", *ghost) == 1 && o.get("worlds", *world) == 0);
            CHECK(o.set("air-race", *level, 2) && o.get("air-race", *level) == 2);
        }
        CHECK(file("lockdown") == "fire: 1\n" && file("ar-gates") == "ghost: 1\n" && file("air-race") == "race_level: 2\n" && !fs::exists(at / "worlds.conf"));
        {   // back to as it came: its file is empty, and counts, and no other game's is touched
            Settings s;
            s.load(conf);
            ArGameOptions o(s);
            o.keep_in(at.string(), built);
            CHECK(o.set("lockdown", *fire, 0));
        }
        CHECK(fs::exists(at / "lockdown.conf") && file("lockdown").empty() && file("ar-gates") == "ghost: 1\n" && file("air-race") == "race_level: 2\n");
        {   // an update wrote the goggles' memory anew: all of it is still there
            write(conf, "");
            Settings s;
            s.load(conf);
            ArGameOptions o(s);
            CHECK(o.get("air-race", *level) == 0);
            o.keep_in(at.string(), built);
            CHECK(o.get("air-race", *level) == 2 && o.get("ar-gates", *ghost) == 1 && o.get("lockdown", *fire) == 0);
            CHECK(o.set("worlds", *world, 1));
            o.keep_in("", built);   // the partition is gone: what the goggles remember
            CHECK(o.get("worlds", *world) == 1 && o.set("lockdown", *fire, 1));
            o.keep_in(at.string(), built);   // and back
            CHECK(o.get("worlds", *world) == 1 && o.get("lockdown", *fire) == 0);
        }
        {   // formatted: the files are made again from the goggles' memory
            fs::remove_all(at);
            Settings s;
            s.load(conf);
            { ArGameOptions o(s); o.keep_in(at.string(), built); CHECK(o.get("worlds", *world) == 1); }
            CHECK(file("worlds") == "world: 1\n");
        }
        {   // written by hand, or not to be written: no harm
            write((at / "worlds.conf").string(), "world: 7\nnothing\n");
            write((at.parent_path() / "a-file").string(), "");
            Settings s;
            s.load(conf);
            ArGameOptions o(s);
            o.keep_in(at.string(), built);
            CHECK(o.get("worlds", *world) == 0);
            o.keep_in((at.parent_path() / "a-file" / "in").string(), built);
            CHECK(o.set("worlds", *world, 1) && o.get("worlds", *world) == 1);
        }
        {   // far larger than a game's file ever is (by hand, or the card's directory broken): not read and left as
            // it is; what the goggles remember counts for that game, and a change is kept there
            const std::string big_fire = "fire: 0\n" + std::string(8000, '#') + "\n", big_world = std::string(5000, ' ') + "\nworld: 1\n";
            write((at / "lockdown.conf").string(), big_fire);
            write((at / "worlds.conf").string(), big_world);
            write(conf, "mod_lockdown_fire: 1\n");
            {
                Settings s;
                s.load(conf);
                ArGameOptions o(s);
                o.keep_in(at.string(), built);
                CHECK(o.get("lockdown", *fire) == 1 && o.get("worlds", *world) == 0);
                CHECK(o.all(built)["lockdown.fire"] == 1 && o.all(built)["worlds.world"] == 0);
                CHECK(o.set("worlds", *world, 1) && o.get("worlds", *world) == 1 && o.set("lockdown", *fire, 0) && o.get("lockdown", *fire) == 0);
            }
            CHECK(file("lockdown") == big_fire && file("worlds") == big_world);
            {   // (after a restart: as it was changed)
                Settings s;
                s.load(conf);
                ArGameOptions o(s);
                o.keep_in(at.string(), built);
                CHECK(o.get("worlds", *world) == 1 && o.get("lockdown", *fire) == 0);
            }
            // As large as one may be: read.
            write((at / "worlds.conf").string(), "world: 0\n" + std::string(4096 - 10, '#') + "\n");
            Settings s;
            s.load(conf);
            ArGameOptions o(s);
            o.keep_in(at.string(), built);
            CHECK(fs::file_size(at / "worlds.conf") == 4096 && o.get("worlds", *world) == 0);
        }
    }

    // 3. A kept value that is not one of the option's values any more - the mod was changed, the file
    // written by hand - counts as not chosen.
    {
        write(conf, "mod_test-rings_pace: 4\nmod_test-rings_rings: 12\nmod_test-rings_rest: 2x\nmod_test-rings_wind: 7\n"
                    "ar_air_race_level: 9\nar_race_gap_pct: 75\nar_canyon_no: 5000\nar_rabbit: 4\nar_lines: 2\n");
        Settings s;
        s.load(conf);
        ArGameOptions o(s);
        CHECK(o.get("test-rings", *opt(rings, "pace")) == 1 && o.get("test-rings", *opt(rings, "rings")) == 10);
        CHECK(o.get("test-rings", *opt(rings, "rest")) == 0 && o.get("test-rings", *opt(rings, "wind")) == 0);
        CHECK(o.get("air-race", *opt(race, "race_level")) == 0 && o.get("air-race", *opt(race, "race_gap")) == 100);
        CHECK(o.get("worlds", *opt(worlds, "canyon")) == 0 && o.get("ar-gates", *opt(gates, "rabbit")) == 0 && o.get("ar-gates", *opt(gates, "lines")) == 0);
    }

    // 3b. A second mod put on by hand with the id of another (a game that came with the goggles, or one of the
    // pilot's): it is listed and never played, and its options - other values, other defaults - are not read
    // in the place of the real game's.
    {
        const std::string twice = root + "/twice";
        mkdir(twice.c_str(), 0755);
        for (const char* n : { "a-rings", "b-rings-again", "c-race-again" }) mkdir((twice + "/" + n).c_str(), 0755);
        write(twice + "/a-rings/mod.json", mod_json("test-rings", "TEST RINGS", kRings));
        write(twice + "/b-rings-again/mod.json", mod_json("test-rings", "TEST RINGS AGAIN",
              R"({"id":"pace","name":"PACE","choices":["CRAWL","SLOW","NORMAL","FAST","MAD"],"default":4,"help":"How fast the rings come."},)"
              R"({"id":"rings","name":"RINGS","kind":"number","from":500,"to":900,"step":100,"default":900,"help":"How many rings a run is."})"));
        write(twice + "/c-race-again/mod.json", mod_json("air-race", "AIR RACE AGAIN",
              R"({"id":"race_gap","name":"GATE DISTANCE","kind":"number","from":9000,"to":9999,"step":1,"default":9999,"unit":"%","help":"How far apart the gates are."},)"
              R"({"id":"race_level","name":"LEVEL","choices":["A","B","C","D","E","F"],"default":5,"help":"How hard."})"));
        for (const char* n : { "a-rings", "b-rings-again", "c-race-again" }) write(twice + "/" + n + "/main.luau", "return {}");
        armod::Library two;
        two.load_builtin();
        two.scan(twice);
        int same = 0;
        for (const armod::Mod& m : two.mods()) same += m.pkg && m.problem == "THE SAME AS ANOTHER";
        CHECK(same == 2);
        const armod::Mod* real = two.find("air-race");
        CHECK(real && real->pkg->builtin && two.find("test-rings") && two.find("test-rings")->name == "TEST RINGS");
        write(conf, "");
        Settings s;
        s.load(conf);
        ArGameOptions o(s);
        ArGameOptions::Values v = o.all(two);
        CHECK(v["air-race.race_gap"] == 100 && v["air-race.race_level"] == 0 && v["test-rings.pace"] == 1 && v["test-rings.rings"] == 10);
        CHECK(o.all(*lib) == v);   // (as with neither of the two there)
        if (real) CHECK(o.set("air-race", *real->pkg->m.setting("race_gap"), 120) && o.set("test-rings", *opt(rings, "rings"), 15));
        v = o.all(two);
        CHECK(v["air-race.race_gap"] == 120 && v["air-race.race_level"] == 0 && v["test-rings.pace"] == 1 && v["test-rings.rings"] == 15);
        CHECK(ArGameOptions::of(v, &two, "air-race", "race_gap") == 120);
    }

    // 4. What is chosen for a picture (the live one's, a recording's): a game's page changes that game's
    // own, the session is given them by id, and AR Gates' ghost, lines and rabbit fly with AR Gates alone.
    {
        ArChoice c;
        c.mods = lib;
        CHECK(!c.mod_on());
        ar::Extras x;
        c.extras(&x);
        CHECK(x.options.empty() && x.race_level == 0 && x.race_gap == 1.0 && x.canyon == 0 && !x.ghost && x.rabbit == 0 && x.lines == 0);

        CHECK(c.set("mod:test-rings", 1) && c.game == armod::Library::kModSlot && c.mod == "test-rings" && c.mod_on() == rings);
        CHECK(c.set("opt.pace", 2) && c.set("opt.rings", 15) && c.set("opt.wind", 1));
        CHECK(c.set("opt.pace", 7) && c.set("opt.rings", 12) && c.set("opt.nothing", 1));   // (taken as keys, changing nothing)
        CHECK(c.option("test-rings", "pace") == 2 && c.option("test-rings", "rings") == 15 && c.option("test-rings", "wind") == 1);
        c.extras(&x);
        std::map<std::string, double> got(x.options.begin(), x.options.end());
        CHECK(x.options.size() == 4 && got["pace"] == 2 && got["rings"] == 15 && got["wind"] == 1 && got["rest"] == 0);

        // The panel's page of it: a row an option, with what Left, Right and OK make it.
        ArLauncher a = kestrel_ui::ar_launcher_base();
        ar_choice_cards(&a, c);
        ar_choice_options(&a, c);
        if (a.cards.size() != size_t(ArLauncher::kCards) + 2) std::printf("%zu cards, %d chosen\n", a.cards.size(), a.chosen);
        CHECK(a.cards.size() == size_t(ArLauncher::kCards) + 2 && a.chosen >= ArLauncher::kCards && a.cards[size_t(a.chosen)].id == "mod:test-rings");
        CHECK(a.cards[size_t(a.chosen)].name == "TEST RINGS" && a.cards[size_t(a.chosen)].sign == -1 && !a.cards[size_t(a.chosen)].off);
        CHECK(a.options.size() == 5);
        if (a.options.size() == 5) {   // (its four, and to take it off: a mod's that did not come with the goggles)
            CHECK(a.options[4].id == "remove" && a.options[4].open && a.options[4].set == "ar_mods" && !a.options[4].changed);
            const auto& pace = a.options[0];
            const auto& wind = a.options[1];
            const auto& n = a.options[2];
            const auto& rest = a.options[3];
            CHECK(pace.id == "pace" && pace.name == "PACE" && pace.set == "opt.pace" && pace.value == "FAST" && pace.now == 2 && pace.less == 1 && pace.more == 2 && pace.ok == 0 && pace.changed);
            CHECK(wind.value == "ON" && wind.now == 1 && wind.less == 0 && wind.more == 1 && wind.ok == 0 && wind.changed);
            CHECK(n.value == "15" && n.less == 10 && n.more == 20 && n.ok == 20 && n.changed && n.help == "How many rings a run is.");
            CHECK(rest.value == "NONE" && rest.less == 0 && rest.more == 10 && !rest.changed && !rest.open && !rest.off);
        }
        CHECK(c.set("opt.rest", 20));
        ar_choice_options(&a, c);
        CHECK(a.options.size() == 5 && a.options[3].value == "20 S");

        // Back as it came, all of them.
        CHECK(c.set("opt.defaults", 1));
        CHECK(c.option("test-rings", "pace") == 1 && c.option("test-rings", "rings") == 10 && c.option("test-rings", "wind") == 0 && c.option("test-rings", "rest") == 0);
        ar_choice_options(&a, c);
        for (const auto& o : a.options) CHECK(!o.changed);

        // A mod with no options: a page all the same, with who made it and the way to take it off.
        CHECK(c.set("mod:no-options", 1) && c.mod == "no-options");
        ar_choice_options(&a, c);
        CHECK(a.options.size() == 1 && a.options[0].id == "remove");
        CHECK(c.set("mod:not-there", 1) && c.game == 0 && c.mod.empty());

        // Air Race: its level and its gates' distance; its page is not Worlds'.
        CHECK(c.set("ar_air_race", 1) && c.mod_on() == race);
        CHECK(c.set("opt.race_level", 2) && c.set("opt.race_gap", 160) && c.set("opt.number", 5));
        c.extras(&x);
        CHECK(x.game == ar::GameId::kAirRace && x.race_level == 2 && x.race_gap == 1.6 && x.canyon == 0);
        got = std::map<std::string, double>(x.options.begin(), x.options.end());
        CHECK(x.options.size() == 2 && got["race_level"] == 2 && got["race_gap"] == 160);
        ar_choice_options(&a, c);
        CHECK(a.options.size() == 2 && a.options[0].value == "HARD" && a.options[1].value == "160 %" && a.options[1].more == 160 && a.options[1].less == 150);

        // Worlds: one card and one mod, whatever its option World says (another one would start it over in the
        // middle of a flight), and only that world's options are on the page.
        auto card = [&]() -> const ArLauncher::Card& {
            a = kestrel_ui::ar_launcher_base();
            ar_choice_cards(&a, c);
            ar_choice_world(&a, c);
            ar_choice_options(&a, c);
            return a.cards[7];
        };
        auto rows = [&] { std::string ids; for (const auto& o : a.options) ids += (ids.empty() ? "" : " ") + o.id; return ids; };
        CHECK(c.set("ar_worlds", 1) && c.mod_on() == worlds && c.game == kWorlds);
        c.extras(&x);
        CHECK(x.game == ar::GameId::kSkyRock && x.mod && x.mod == worlds->source && x.race_level == 2 && x.canyon == 0 && c.game_name() == "FLOATING ISLAND");   // (Air Race's is kept while another game is on)
        CHECK(card().name == "WORLDS: ISLAND" && card().sign == ArLauncher::kSignIsland && rows() == "world art_style");
        CHECK(c.set("opt.world", 1) && c.set("opt.canyon", 417));
        c.extras(&x);
        CHECK(x.game == ar::GameId::kSkyRock && x.mod == worlds->source && x.canyon == 417 && c.game_name() == "SKY CANYON");
        CHECK(card().name == "WORLDS: CANYON" && card().sign == ArLauncher::kSignCanyon && rows() == "world canyon");
        // Surprise: the mod draws which it is, each flight; what each world was set to stays.
        CHECK(c.set("opt.world", 2) && card().name == "WORLDS: SURPRISE" && card().sign == ArLauncher::kSignSurprise && rows() == "world art_style" && c.game_name() == "WORLDS");
        c.extras(&x);
        got = std::map<std::string, double>(x.options.begin(), x.options.end());
        CHECK(x.game == ar::GameId::kSkyRock && x.mod == worlds->source && got["world"] == 2);
        CHECK(c.set("opt.world", 1) && c.option("worlds", "canyon") == 417);

        // The art style: Worlds' own, low poly as it comes; every other game is neon, and has no option to ask for more.
        CHECK(c.style() == 1 && c.set("opt.art_style", 0) && c.style() == 0 && c.set("opt.art_style", 1) && c.style() == 1);
        CHECK(c.set("ar_air_race", 1) && c.set("opt.art_style", 1) && c.style() == 0 && c.set("ar_lockdown", 1) && c.style() == 0);
        CHECK(c.set("ar_none", 1) && c.style() == 0 && !c.set("ar_style", 1));

        // Lockdown: who fires, and who aims. The built-in one is told by name, the script by the option's id.
        CHECK(c.set("ar_lockdown", 1) && c.mod_on() && c.mod_on()->id == "lockdown");
        c.extras(&x);
        CHECK(x.lockdown_fire == 0 && x.lockdown_aim == 0 && x.options.size() == 2 && x.options[0].first == "fire" && x.options[0].second == 0 && x.options[1].first == "aim" && x.options[1].second == 0);
        CHECK(c.set("opt.fire", 1));
        c.extras(&x);
        CHECK(x.lockdown_fire == 1 && x.options[0].second == 1 && x.lockdown_aim == 0);
        CHECK(c.set("opt.aim", 1));
        c.extras(&x);
        CHECK(x.lockdown_fire == 1 && x.lockdown_aim == 1 && x.options[1].second == 1);
        ar_choice_options(&a, c);
        CHECK(a.options.size() == 3 && a.options[2].name == "ARENA" && a.options[2].value == "NONE" && a.options[2].off);   // (its maps: none made yet)
        CHECK(a.options[0].name == "FIRE" && a.options[0].value == "USER1" && a.options[0].ok == 0 && a.options[0].changed);
        CHECK(a.options[1].name == "AUTO AIM" && a.options[1].value == "ON" && a.options[1].ok == 0 && a.options[1].changed);

        // AR Gates: its courses' page as a row, the ghost, the lines and the rabbit; they are not flown with another game.
        CHECK(c.set("ar_gates", 1) && c.gates && c.mod_on() == gates);
        CHECK(c.set("opt.ghost", 1) && c.set("opt.rabbit", 4) && c.set("opt.lines", 2));
        c.extras(&x);
        // (the script asks for them, over the course: Game::mates)
        got = std::map<std::string, double>(x.options.begin(), x.options.end());
        CHECK(c.courses() && x.game == ar::GameId::kMod && x.mod && x.mod == gates->source && got["ghost"] == 1 && got["rabbit"] == 4 && got["lines"] == 2 && !got.count("courses"));
        {
            const auto g = x.mod->make();
            for (const auto& opt : x.options) g->set_option(0, opt.first.c_str(), opt.second);
            CHECK(g->on_course() && !g->speaks(0));   // (its ghost, its lines and its rabbit are the script's own drawing)
        }
        ar_choice_options(&a, c);
        CHECK(a.options.size() == 5 && a.options[0].id == "course" && a.options[1].open && a.options[1].set == "ar_courses" && a.options[2].value == "ON" && a.options[3].value == "LAST 3" && a.options[4].value == "5 %");
        CHECK(c.set("ar_air_race", 1));
        c.extras(&x);
        CHECK(!c.courses() && !x.ghost && x.rabbit == 0 && x.lines == 0 && c.option("ar-gates", "ghost") == 1 && c.option("ar-gates", "lines") == 2);
        // A pilot's own mod over the course: a copy of AR Gates by another name is the same to the session and the page.
        {
            const std::string own = root + "/own";
            std::filesystem::create_directories(own);
            std::filesystem::copy(std::string(ARMOD_MODS_DIR) + "/ar-gates", own + "/my-gates");
            std::ifstream in(own + "/my-gates/mod.json");
            std::string text((std::istreambuf_iterator<char>(in)), {});
            text.replace(text.find("\"ar-gates\""), 10, "\"my-gates\"");
            write(own + "/my-gates/mod.json", text);
            auto more = std::make_shared<armod::Library>();
            more->load_builtin();
            more->scan(own);
            const armod::Mod* mine = more->find("my-gates");
            CHECK(mine && mine->ok() && mine->slot < 0);
            ArChoice d;
            d.mods = more;
            CHECK(d.set("mod:my-gates", 1) && !d.gates && d.courses() && d.set("opt.ghost", 1));
            ar::Extras y;
            d.extras(&y);
            CHECK(y.game == ar::GameId::kMod && y.mod && mine && y.mod == mine->source);
            ArLauncher p = kestrel_ui::ar_launcher_base();
            ar_choice_options(&p, d);
            CHECK(p.options.size() == 6 && p.options[1].set == "ar_courses" && p.options[1].open && !p.options[1].off && p.options[2].value == "ON" && p.options[5].id == "remove");
        }
        CHECK(!c.set("ar_lines", 1));   // (not a setting of AR's own any more)
        CHECK(c.set("ar_gates", 1));
        c.extras(&x);
        // (the script asks for them, over the course: Game::mates)
        got = std::map<std::string, double>(x.options.begin(), x.options.end());
        CHECK(c.courses() && x.game == ar::GameId::kMod && x.mod && x.mod == gates->source && got["ghost"] == 1 && got["rabbit"] == 4 && got["lines"] == 2 && !got.count("courses"));
        {
            const auto g = x.mod->make();
            for (const auto& opt : x.options) g->set_option(0, opt.first.c_str(), opt.second);
            CHECK(g->on_course() && !g->speaks(0));   // (its ghost, its lines and its rabbit are the script's own drawing)
        }
    }

    // 5. The Companion's AR page: a group for each game with options, made from the same list - the
    // pilot's mods too - under "Each game"; AR's own under "AR engine". Nothing of a game's while armed.
    {
        write(conf, "ar_quads_dir: " + root + "/quads\n");
        Settings s;
        s.load(conf);
        ArSettings page(s);
        std::string on = "test-rings", armed;
        std::string why;
        // (without the mods: AR's own alone, as before)
        auto bare = lines(page.text());
        CHECK(!bare.count("group.game.air-race") && bare.count("group.games") && bare["part.games"] == "AR engine" && bare["part.look"] == "AR engine");
        CHECK(!bare.count("item.ar_air_race_level") && !bare.count("item.ar_canyon_no") && !bare.count("item.ar_race_gap_pct"));
        CHECK(page.check("game.air-race.race_level", "1", why) == Check::Bad);

        page.mods = [&] { return std::shared_ptr<const armod::Library>(lib); };
        page.game_on = [&] { return on; };
        page.busy = [&] { return armed; };
        auto m = lines(page.text());
        for (const char* g : { "game.air-race", "game.worlds", "game.ar-gates", "game.test-rings" }) {
            CHECK(m.count(std::string("group.") + g) && m[std::string("part.") + g] == "Each game");
        }
        CHECK(m["group.game.air-race"] == "AIR RACE" && m["group.game.test-rings"] == "TEST RINGS" && !m.count("group.game.no-options") && !m.count("group.game.snake"));
        CHECK(m["badge.game.test-rings"] == "On now" && !m.count("badge.game.air-race") && has(m["about.game.test-rings"], "Nobody") && !m.count("about.game.air-race"));
        CHECK(m["part.quads"] == "Quads and tuning" && m["part.advanced"] == "Quads and tuning");
        // Each option as the mod has it.
        CHECK(m["item.game.air-race.race_level"] == "game.air-race choice" && m["choices.game.air-race.race_level"] == "0=EASY|1=MEDIUM|2=HARD");
        CHECK(m["game.air-race.race_level"] == "0" && m["default.game.air-race.race_level"] == "0" && m["label.game.air-race.race_level"] == "RACE LEVEL");
        CHECK(m["item.game.air-race.race_gap"] == "game.air-race number" && m["range.game.air-race.race_gap"] == "70,160,10" && m["unit.game.air-race.race_gap"] == "%");
        CHECK(m["item.game.worlds.canyon"] == "game.worlds number" && m["range.game.worlds.canyon"] == "1,999,1" && m["special.game.worlds.canyon"] == "0=NEW EACH FLIGHT");
        CHECK(m["item.game.ar-gates.ghost"] == "game.ar-gates switch" && m["game.ar-gates.ghost"] == "off" && m["default.game.ar-gates.ghost"] == "off");
        CHECK(!m.count("item.game.ar-gates.courses"));   // (a page of the goggles' own)
        CHECK(m["choices.game.ar-gates.rabbit"] == "0=OFF|1=1 %|2=2 %|3=3 %|4=5 %|5=10 %");
        CHECK(m["item.game.test-rings.wind"] == "game.test-rings switch" && m["range.game.test-rings.rings"] == "5,20,5" && m["game.test-rings.rings"] == "10");
        CHECK(m["special.game.test-rings.rest"] == "0=NONE" && m["range.game.test-rings.rest"] == "10,30,10" && m["unit.game.test-rings.rest"] == "S");
        CHECK(m["shown.game.worlds.canyon"] == "game.worlds.world=1" && !m.count("shown.game.worlds.world"));
        CHECK(m["help.game.test-rings.pace"] == "How fast the rings come.");
        int items = 0;
        for (const auto& [key, v] : m) {
            if (key.rfind("item.game.", 0) != 0) continue;
            items++;
            const std::string k = key.substr(5);
            CHECK(m.count("group." + v.substr(0, v.find(' '))) && m.count(k) && !m["label." + k].empty() && !m["help." + k].empty());
            CHECK(m[k] == m["default." + k]);
            CHECK(page.check(k, m[k], why) == Check::Ok && page.check(k, "default", why) == Check::Ok);
            CHECK(page.check(k, "x", why) == Check::Bad && page.check(k, "", why) == Check::Bad && page.check(k, "9999", why) == Check::Bad);
        }
        CHECK(items == 18);   // (2 of Air Race, 3 of Worlds, 5 of AR Gates, 2 of Lockdown, 2 of Freestyle Playground, 4 of the test's)

        // Taken, kept, and shown; what is not one of its values, or of a game that is not there, refused.
        auto taken = [&](const char* k, const char* v) { return page.check(k, v, why) == Check::Ok && page.take(k, v); };
        auto refused = [&](const char* k, const char* v) { why.clear(); return page.check(k, v, why) == Check::Bad && !why.empty() && why.size() < 80; };
        CHECK(taken("game.air-race.race_level", "2") && taken("game.air-race.race_gap", "130") && taken("game.worlds.canyon", "417"));
        CHECK(taken("game.ar-gates.ghost", "on") && taken("game.ar-gates.rabbit", "4") && taken("game.ar-gates.lines", "2") && taken("game.test-rings.pace", "0") && taken("game.test-rings.wind", "on"));
        CHECK(taken("game.test-rings.rings", "20") && taken("game.test-rings.rest", "30"));
        CHECK(s.get(hud::setting::ar_air_race_level) == 2 && s.get(hud::setting::ar_race_gap_pct) == 130 && s.get(hud::setting::ar_canyon_no) == 417);
        CHECK(s.get(hud::setting::ar_ghost) && s.get(hud::setting::ar_rabbit) == 5 && s.get(hud::setting::ar_lines) == 3 && has(s.all_text(), "mod_test-rings_rings: 20"));
        std::set<std::string> quads;
        CHECK(page.changed(&quads) && !page.changed(&quads));
        m = lines(page.text());
        CHECK(m["game.air-race.race_level"] == "2" && m["game.air-race.race_gap"] == "130" && m["game.worlds.canyon"] == "417" && m["game.ar-gates.ghost"] == "on");
        CHECK(m["game.ar-gates.rabbit"] == "4" && m["game.test-rings.pace"] == "0" && m["game.test-rings.wind"] == "on" && m["game.test-rings.rest"] == "30");
        CHECK(m["custom.game.worlds.canyon"] == "417=Set the number");
        CHECK(refused("game.air-race.race_level", "3") && refused("game.air-race.race_gap", "75") && refused("game.worlds.canyon", "1000") && refused("game.worlds.canyon", "-1"));
        CHECK(refused("game.ar-gates.ghost", "1") && refused("game.ar-gates.courses", "1") && refused("game.test-rings.rings", "12") && refused("game.test-rings.nothing", "1"));
        CHECK(refused("game.not-there.pace", "1") && refused("game.no-options.pace", "1") && refused("game.", "1") && refused("game.air-race", "1"));
        CHECK(taken("game.test-rings.rings", "default") && !has(s.all_text(), "mod_test-rings_rings") && taken("game.ar-gates.ghost", "off") && !s.get(hud::setting::ar_ghost));

        // Armed: nothing of a game's is changed, and why is said. AR's own are as before.
        armed = "not while the aircraft is armed";
        CHECK(refused("game.test-rings.pace", "2") && why == armed && refused("game.air-race.race_level", "0") && refused("game.air-race.race_level", "default"));
        CHECK(!page.take("game.test-rings.pace", "2") && lines(page.text())["game.test-rings.pace"] == "0");
        CHECK(page.check("ar_gyro", "1", why) == Check::Ok);
        armed.clear();
        CHECK(taken("game.test-rings.pace", "2"));

        // The list of mods an option was found in is held for as long as the option is used: the goggles may
        // read their mods anew meanwhile, and let the old list go. Here each asking gives a list nobody else holds.
        {
            int lists = 0, asked = 0, without = 0;
            page.mods = [&] {
                lists++;
                auto* all = new armod::Library();
                all->load_builtin();
                all->scan(dir);
                return std::shared_ptr<const armod::Library>(all, [&lists](const armod::Library* gone) { lists--; delete gone; });
            };
            page.busy = [&] { asked++; without += lists != 1; return std::string(); };   // (asked with the option in hand)
            CHECK(page.check("game.test-rings.rings", "15", why) == Check::Ok && page.check("game.test-rings.rings", "12", why) == Check::Bad);
            CHECK(page.take("game.test-rings.rings", "15") && page.take("game.test-rings.wind", "default"));
            CHECK(asked == 4 && without == 0 && lists == 0);
            CHECK(lines(page.text())["game.test-rings.rings"] == "15" && lists == 0);
            CHECK(page.take("game.test-rings.rings", "default") && page.take("game.test-rings.wind", "on"));
            page.mods = [&] { return std::shared_ptr<const armod::Library>(lib); };
            page.busy = [&] { return armed; };
        }

        // A mod's words cannot break the page's lists.
        mkdir((dir + "/odd-words").c_str(), 0755);
        write(dir + "/odd-words/mod.json", mod_json("odd-words", "A=B|C", R"({"id":"way","name":"UP|DOWN","choices":["A=1","B|2"],"default":0,"help":"Which way."})"));
        write(dir + "/odd-words/main.luau", "return {}");
        auto lib2 = std::make_shared<armod::Library>();
        lib2->load_builtin();
        lib2->scan(dir);
        page.mods = [&] { return std::shared_ptr<const armod::Library>(lib2); };
        m = lines(page.text());
        if (const armod::Mod* odd = lib2->find("odd-words"); odd && odd->ok()) {
            CHECK(m["choices.game.odd-words.way"] == "0=A/1|1=B/2" && m["label.game.odd-words.way"] == "UP/DOWN" && m["group.game.odd-words"] == "A/B/C");
        } else {
            CHECK(!m.count("group.game.odd-words"));   // (the manifest refuses such words: then it is not listed)
        }
    }

    // 6. What the Companion set of a game is in the game's own file by the time the page says the request is done
    // (it is told "ok" after that, and says the goggles can be switched off): not 200 ms later. A request with
    // nothing of a game's writes none of their files.
    {
        namespace fs = std::filesystem;
        const fs::path at = fs::path(root) / "partition-6" / "fpvos" / "mod-settings";
        const auto file = [&](const char* id) {
            std::ifstream f(at / (std::string(id) + ".conf"));
            return std::string(std::istreambuf_iterator<char>(f), {});
        };
        write(conf, "ar_quads_dir: " + root + "/quads\n");
        Settings s;
        s.load(conf);
        ArGameOptions o(s);
        o.keep_in(at.string(), *lib);
        ArSettings page(s, &o);
        page.mods = [&] { return std::shared_ptr<const armod::Library>(lib); };
        std::string why;
        CHECK(page.check("ar_gyro", "1", why) == Check::Ok && page.take("ar_gyro", "1") && page.done().empty());
        CHECK(!fs::exists(at / "test-rings.conf") && !fs::exists(at / "air-race.conf"));
        CHECK(page.check("game.test-rings.rings", "15", why) == Check::Ok && page.take("game.test-rings.rings", "15"));
        CHECK(page.check("game.air-race.race_level", "2", why) == Check::Ok && page.take("game.air-race.race_level", "2"));
        CHECK(page.done().empty());
        CHECK(file("test-rings") == "rings: 15\n" && file("air-race") == "race_level: 2\n");   // (read at once)
        CHECK(page.take("game.test-rings.rings", "default") && page.done().empty() && fs::exists(at / "test-rings.conf") && file("test-rings").empty());
        // Armed: nothing of a game's is taken, and nothing is written.
        page.busy = [] { return std::string("not while the aircraft is armed"); };
        CHECK(!page.take("game.air-race.race_level", "1") && page.done().empty() && file("air-race") == "race_level: 2\n");
    }

    std::printf(fails ? "ar_options_test: %d FAILED\n" : "ar_options_test: ok\n", fails);
    return fails ? 1 : 0;
}
