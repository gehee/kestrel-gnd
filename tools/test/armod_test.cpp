// Host test of AR mods (armod/): a zip that means harm is refused, a mod.json is read as it is written,
// a mod's options ("settings") are given to its script and keep a best for each value that makes the
// game harder, its pictures, and the library of the mods there are. What a script may do, and what is
// done about one that misbehaves, is armod_scene_test's.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <string>
#include <time.h>
#include <vector>

#include "lua.h"
#include "ar/scene.hpp"
#include "armod/devices.hpp"
#include "armod/library.hpp"
#include "armod/package.hpp"
#include "armod/script_game.hpp"
#include "armod/unzip.hpp"
#include "tools/test/armod_helpers.hpp"   // fails, CHECK, field()
#include "tools/test/armod_zips.inc"   // kGoodZip: a small mod, deflated; kZeros1M: a megabyte of zeros, deflated

using namespace ar;
using namespace armod;


// ---- a zip, made by hand: whatever a zip can say, true or not

struct Entry {
    std::string name, data;       // data: as it is in the zip
    uint32_t size = 0;            // what it says it unpacks to (0: data's own)
    uint16_t method = 0, flags = 0;
    uint32_t attr = 0;            // unix mode << 16
    uint32_t crc = 0;             // 0: worked out
    std::string local_name;       // "": the same
};

static void p16(std::string& s, uint32_t v) { s += (char)(v & 255); s += (char)(v >> 8 & 255); }
static void p32(std::string& s, uint32_t v) { p16(s, v & 0xFFFF); p16(s, v >> 16); }

static std::string zip_of(const std::vector<Entry>& es, int say_count = -1) {
    std::string z, dir;
    for (const Entry& e : es) {
        const uint32_t size = e.size ? e.size : (uint32_t)e.data.size();
        const uint32_t crc = e.crc ? e.crc : (e.method == 0 ? armod::crc32((const uint8_t*)e.data.data(), e.data.size()) : 0);
        const std::string ln = e.local_name.empty() ? e.name : e.local_name;
        const uint32_t at = (uint32_t)z.size();
        p32(z, 0x04034b50); p16(z, 20); p16(z, e.flags); p16(z, e.method); p32(z, 0); p32(z, crc); p32(z, (uint32_t)e.data.size()); p32(z, size);
        p16(z, (uint32_t)ln.size()); p16(z, 0);
        z += ln + e.data;
        p32(dir, 0x02014b50); p16(dir, 3 << 8 | 20); p16(dir, 20); p16(dir, e.flags); p16(dir, e.method); p32(dir, 0); p32(dir, crc);
        p32(dir, (uint32_t)e.data.size()); p32(dir, size); p16(dir, (uint32_t)e.name.size()); p16(dir, 0); p16(dir, 0); p16(dir, 0); p16(dir, 0);
        p32(dir, e.attr); p32(dir, at);
        dir += e.name;
    }
    const uint32_t at = (uint32_t)z.size(), n = say_count < 0 ? (uint32_t)es.size() : (uint32_t)say_count;
    z += dir;
    p32(z, 0x06054b50); p16(z, 0); p16(z, 0); p16(z, n); p16(z, n); p32(z, (uint32_t)dir.size()); p32(z, at); p16(z, 0);
    return z;
}

static const char* const kManifest = R"({"format":1,"kind":"ar-game","id":"test-mod","name":"TEST MOD","version":"1.0.0","engine":"luau","api":"2.0","devices":["soc:rk3568"]})";

static std::string refused(const std::string& zip, const ZipLimits& lim = ZipLimits()) {
    std::vector<ZipFile> out;
    std::string why;
    if (unzip((const uint8_t*)zip.data(), zip.size(), lim, &out, &why)) return "";
    CHECK(out.empty() && !why.empty());
    return why;
}
static bool has(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }

static void zips() {
    // A real one, deflated, in a folder as a git host's zip is.
    {
        std::vector<ZipFile> out;
        std::string why;
        CHECK(unzip(kGoodZip, sizeof(kGoodZip), ZipLimits(), &out, &why));
        CHECK(out.size() == 3 && out[0].name == "mod.json" && out[1].name == "main.luau" && out[2].name == "assets/readme.txt");
        CHECK(has(out[1].data, "hud.title") && out[2].data.size() == 47);
        Package p;
        CHECK(load_zip(kGoodZip, sizeof(kGoodZip), PackageLimits(), &p, &why) && p.m.id == "zip-mod" && p.file("main.luau"));
        // No date of its making in it: every member says 1980-01-01 00:00:00, the first a zip can say,
        // in its own header and in the directory at the end (the day and hour a test file was made are
        // nobody's business; one rebuilt from a zip tool's output is caught here).
        {
            auto u16 = [](size_t at) { return (unsigned)kGoodZip[at] | (unsigned)kGoodZip[at + 1] << 8; };
            auto u32 = [&](size_t at) { return (size_t)u16(at) | (size_t)u16(at + 2) << 16; };
            const unsigned kMidnight = 0, kFirstDay = 0 << 9 | 1 << 5 | 1;
            const size_t end = sizeof(kGoodZip) - 22;   // no comment: the end record is the last 22 bytes
            CHECK(u32(end) == 0x06054b50 && u16(end + 20) == 0 && u16(end + 10) == 3);
            size_t at = u32(end + 16);
            int members = 0;
            for (unsigned k = 0; k < u16(end + 10) && at + 46 <= end && u32(at) == 0x02014b50; k++) {
                const size_t local = u32(at + 42);
                CHECK(u16(at + 12) == kMidnight && u16(at + 14) == kFirstDay);
                CHECK(local + 30 <= end && u32(local) == 0x04034b50 && u16(local + 10) == kMidnight && u16(local + 12) == kFirstDay);
                CHECK(u16(at + 30) == 0 && u16(at + 32) == 0 && u16(local + 28) == 0);   // and no extra field or comment to carry one
                at += 46 + u16(at + 28) + u16(at + 30) + u16(at + 32);
                members++;
            }
            CHECK(members == 3 && at == end);
        }
        // Cut short anywhere, or with any one byte wrong: refused, or what comes out is what went in.
        for (size_t cut = 0; cut < sizeof(kGoodZip); cut += 7) CHECK(!unzip(kGoodZip, cut, ZipLimits(), &out, &why));
        for (size_t i = 0; i < sizeof(kGoodZip); i++) {
            std::string z((const char*)kGoodZip, sizeof(kGoodZip));
            z[i] = (char)(z[i] ^ 0x5A);
            std::vector<ZipFile> o2;
            if (unzip((const uint8_t*)z.data(), z.size(), ZipLimits(), &o2, &why))
                for (const ZipFile& f : o2) CHECK(f.data.size() <= 4096 && safe_name(f.name, &why));
        }
    }
    const Entry man{ "mod.json", kManifest }, main{ "main.luau", "return {}" };
    CHECK(refused(zip_of({ man, main })).empty());
    // Out of its folder.
    CHECK(has(refused(zip_of({ man, { "../evil.luau", "x" } })), "outside the mod"));
    CHECK(has(refused(zip_of({ man, { "a/../../evil", "x" } })), "outside the mod"));
    CHECK(has(refused(zip_of({ man, { "/etc/passwd", "x" } })), "outside the mod"));
    CHECK(has(refused(zip_of({ man, { "a\\..\\evil", "x" } })), "backslash"));
    CHECK(has(refused(zip_of({ man, { "C:evil", "x" } })), "names may have only"));
    CHECK(has(refused(zip_of({ man, { std::string("a\0b", 3), "x" } })), "zero byte"));
    CHECK(has(refused(zip_of({ man, { "a//b", "x" } })), "//"));
    CHECK(!refused(zip_of({ man, { "./a", "x" } })).empty());
    {
        Entry link{ "link", "/etc/passwd" };
        link.attr = 0120777u << 16;
        CHECK(has(refused(zip_of({ man, link })), "is a link"));
    }
    // Twice, and twice but for the case.
    CHECK(has(refused(zip_of({ man, main, main })), "twice"));
    CHECK(has(refused(zip_of({ man, main, { "MAIN.luau", "x" } })), "twice"));
    // What a mod has no need of.
    {
        Entry e = main;
        e.flags = 1;
        CHECK(has(refused(zip_of({ man, e })), "password"));
        e = main;
        e.method = 12;
        CHECK(has(refused(zip_of({ man, e })), "not allowed"));
        e = main;
        e.local_name = "evil.luau";
        CHECK(has(refused(zip_of({ man, e })), "another name"));
        e = main;
        e.crc = 0x12345678;
        CHECK(has(refused(zip_of({ man, e })), "checksum"));
    }
    // More than it says, more than it may, and a megabyte out of a kilobyte.
    {
        Entry bomb{ "assets/big", std::string((const char*)kZeros1M, sizeof(kZeros1M)) };
        bomb.method = 8;
        bomb.size = 1 << 20;
        bomb.crc = 0xA738EA1C;   // (a megabyte of zeros')
        CHECK(has(refused(zip_of({ man, bomb })), "times its size"));
        ZipLimits wide;
        wide.most_ratio = 100000;
        CHECK(refused(zip_of({ man, bomb }), wide).empty());
        bomb.size = 4096;        // it says 4 KB
        CHECK(has(refused(zip_of({ man, bomb }), wide), "more than it says"));
        bomb.size = 3u << 20;
        CHECK(has(refused(zip_of({ man, bomb }), wide), "is over"));
        ZipLimits small;
        small.most_all = 1000;
        CHECK(has(refused(zip_of({ man, { "a", std::string(600, 'a') }, { "b", std::string(600, 'b') } }), small), "unpacks to over"));
        small = ZipLimits();
        small.most_files = 2;
        CHECK(has(refused(zip_of({ man, main, { "a", "x" } }), small), "files"));
        small = ZipLimits();
        small.most_zip = 100;
        CHECK(has(refused(zip_of({ man, main }), small), "the zip is over"));
    }
    // Not a zip, and one whose list lies.
    CHECK(has(refused("hello"), "not a zip") && has(refused(std::string(5000, 'x')), "not a zip"));
    CHECK(!refused(zip_of({ man, main }, 7)).empty());
    {
        std::string z = zip_of({ man, main });
        z[z.size() - 6] = (char)0xFF;   // the list is "at" far past the end
        z[z.size() - 5] = (char)0xFF;
        CHECK(!refused(z).empty());
    }
    // A package: no mod.json, no main.luau, too much script.
    Package p;
    std::string why;
    std::string z = zip_of({ main });
    CHECK(!load_zip((const uint8_t*)z.data(), z.size(), PackageLimits(), &p, &why) && has(why, "no mod.json"));
    z = zip_of({ man });
    CHECK(!load_zip((const uint8_t*)z.data(), z.size(), PackageLimits(), &p, &why) && has(why, "no main.luau"));
    z = zip_of({ man, { "main.luau", std::string(300 << 10, ' ') } });
    CHECK(!load_zip((const uint8_t*)z.data(), z.size(), PackageLimits(), &p, &why) && has(why, "KB of script"));
}

// kManifest with options in it: what is written between the [ ] of "settings".
static std::string with_settings(const std::string& settings) {
    std::string m = kManifest;
    m.insert(m.size() - 1, ",\"settings\":[" + settings + "]");
    return m;
}

static void manifests() {
    Manifest m;
    std::string why;
    std::vector<std::string> notes;
    CHECK(read_manifest(kManifest, &m, &notes, &why) && m.id == "test-mod" && m.plays_by("gps") && notes.empty());
    auto bad = [&](const char* json, const char* part) {
        std::string w;
        Manifest x;
        const bool ok = read_manifest(json, &x, nullptr, &w);
        if (ok || !has(w, part)) std::printf("  manifest: \"%s\" gave \"%s\"\n", part, w.c_str());
        return !ok && has(w, part);
    };
    CHECK(bad("{\n \"format\": 1,\n \"id\": oops\n}", "line 3"));
    CHECK(bad("[1]", "one {"));
    // A number too large to be one is not a mistake of the writing, and was thrown as something else: past
    // whoever read the mod, and that was the goggles' program ended at every start.
    CHECK(bad(R"({"format":1e999})", "not JSON: number overflow"));
    CHECK(bad(R"({"a":[-1E400]})", "not JSON"));
    CHECK(bad(R"({"format":1,"kind":"ar-game","id":"ok","name":"X","version":"1.0.0","engine":"luau","api":"2.0","devices":["pc"],"weight":1e999})", "not JSON"));
    CHECK(bad(R"({"format":1,"kind":"ar-game","id":"ok","name":"X","version":"1.0.0","engine":"luau","api":"2.0","devices":["pc"],"settings":[{"id":"aa","name":"A","kind":"number","from":0,"to":1e999}]})", "not JSON"));
    CHECK(bad(R"({"id":"x"})", "\"format\" is missing"));
    CHECK(bad(R"({"format":2,"id":"ab"})", "NEEDS A NEWER fpvOS"));
    CHECK(bad(R"({"format":1,"kind":"ar-game","id":"Bad Id","name":"X","version":"1.0.0","engine":"luau","api":"2.0","devices":["pc"]})", "a-z 0-9"));
    CHECK(bad(R"({"format":1,"kind":"ar-game","id":"ok","name":"X","version":"1","engine":"luau","api":"2.0","devices":["pc"]})", "three numbers"));
    CHECK(bad(R"({"format":1,"kind":"ar-game","id":"ok","name":"X","version":"1.0.0","engine":"wasm","api":"2.0","devices":["pc"]})", "write \"luau\""));
    CHECK(bad(R"({"format":1,"kind":"ar-game","id":"ok","name":"X","version":"1.0.0","engine":"luau","api":"2.0"})", "\"devices\" is missing"));
    CHECK(bad(R"({"format":1,"kind":"ar-game","id":"ok","name":"X","version":"1.0.0","engine":"luau","api":"2.0","devices":[]})", "list where it runs"));
    CHECK(bad(R"({"format":1,"kind":"ar-game","id":"ok","name":"X","version":"1.0.0","engine":"luau","api":"2.0","devices":["soc:made-up"]})", "no receiver we know"));
    CHECK(bad(R"({"format":1,"kind":"ar-game","id":"ok","name":"X\nY","version":"1.0.0","engine":"luau","api":"2.0","devices":["pc"]})", "line break"));
    CHECK(bad(R"({"format":1,"kind":"ar-game","id":"ok","name":"X","version":"1.0.0","engine":"luau","api":"2.0","devices":["pc"],"plays":["wifi"]})", "\"plays\" has"));
    CHECK(bad(R"({"format":1,"kind":"ar-game","id":"ok","name":"X","version":"1.0.0","engine":"native","api":"2.0","devices":["pc"]})", "write \"luau\""));   // (AR Gates and others were once)
    // A key we do not know is said, and is no error; an API newer than ours, a feature we have not: not here.
    CHECK(read_manifest(R"({"format":1,"kind":"ar-game","id":"ok","name":"X","version":"1.0.0","engine":"luau","api":"2.0","devices":["pc"],"colour":"red","uses":["smell"]})", &m, &notes, &why));
    CHECK(notes.size() == 1 && has(notes[0], "colour"));
    CHECK(!runs_here(m, &why) && why == "NEEDS A NEWER fpvOS");
    m.uses.clear();
    CHECK(runs_here(m, &why));
    // The older ways (a script inside the goggles' program) are not played.
    for (const char* older : { "0.1", "1.0", "1.1", "1.9" }) {
        m.api = older;
        CHECK(!runs_here(m, &why) && why == "MADE FOR AN OLDER fpvOS");
    }
    for (const char* later : { "2.1", "3.0" }) {
        m.api = later;
        CHECK(!runs_here(m, &why) && why == "NEEDS A NEWER fpvOS");
    }
    m.api = "2.0";
    CHECK(runs_here(m, &why) && m.own_process());
    // Names kept for later: a wrong form is said, and refuses nothing.
    CHECK(reserved_problems("{}").empty());
    CHECK(reserved_problems("{\"page\":\"page/index.html\",\"content\":7}").empty());   // (content is read: armod/content, ar_maps_test)
    for (const char* wrong : { "{\"page\":5}", "{\"page\":\"index.html\"}", "{\"page\":\"page/../x.html\"}" })
        CHECK(!reserved_problems(wrong).empty());
    // Models and pictures under assets/ may be larger than other files.
    CHECK(ZipLimits().most("assets/a.glb") == 32u << 20 && ZipLimits().most("assets/x/b.PNG") == 32u << 20 && ZipLimits().most("a.glb") == 2u << 20 && ZipLimits().most("assets/a.txt") == 2u << 20);
    // Where it runs: the list, and nothing but the list.
    CHECK(allowed_on({ "soc:rk3568" }, kDevices[0]) && allowed_on({ "caddx-ascent-vrx-pro" }, kDevices[0]));
    CHECK(!allowed_on({ "soc:ar9311", "p1-goggles" }, kDevices[0]) && !allowed_on({ "soc:rk3568" }, kDevices[1]));

    // ---- a mod's options ("settings"): each kind read as it is written
    using S = Manifest::Setting;
    {
        Manifest o;
        notes.clear();
        why.clear();
        CHECK(read_manifest(with_settings(R"(
            {"id":"level","name":"LEVEL","help":"How hard it is.","choices":["EASY","HARD","EXPERT"],"default":1,"difficulty":true},
            {"id":"wind","name":"WIND","kind":"switch","default":true},
            {"id":"dist","name":"DISTANCE","kind":"number","from":10,"to":50,"step":10,"unit":"M","default":30,"difficulty":false},
            {"id":"gain","name":"GAIN","kind":"number","from":0,"to":100,"step":25,"unit":"%","zero":"OFF"},
            {"id":"plain","name":"PLAIN","kind":"choice","choices":["A","B"]},
            {"id":"quiet","name":"QUIET","kind":"switch"},
            {"id":"lap_2","name":"LAPS","kind":"number","from":-3,"to":3},
            {"id":"course","name":"COURSES","kind":"page","difficulty":true})"), &o, &notes, &why));
        if (!why.empty()) std::printf("  options: %s\n", why.c_str());
        for (const std::string& n : notes) std::printf("  options, a note: %s\n", n.c_str());
        CHECK(o.settings.size() == 8 && notes.empty());
        if (o.settings.size() == 8) {
            const S& level = o.settings[0];
            CHECK(level.id == "level" && level.name == "LEVEL" && level.help == "How hard it is." && level.kind == S::kChoice && !std::strcmp(level.kind_name(), "choice"));
            CHECK(level.choices.size() == 3 && level.choices[2] == "EXPERT" && level.def == 1 && level.difficulty);
            const S& wind = o.settings[1];
            CHECK(wind.kind == S::kSwitch && wind.def == 1 && !wind.difficulty && wind.help.empty() && !std::strcmp(wind.kind_name(), "switch"));
            const S& dist = o.settings[2];
            CHECK(dist.kind == S::kNumber && dist.from == 10 && dist.to == 50 && dist.step == 10 && dist.unit == "M" && dist.zero.empty() && dist.def == 30 && !dist.difficulty);
            CHECK(!std::strcmp(dist.kind_name(), "number"));
            const S& gain = o.settings[3];
            CHECK(gain.kind == S::kNumber && gain.step == 25 && gain.unit == "%" && gain.zero == "OFF" && gain.def == 0);   // (no default: "from")
            CHECK(o.settings[4].kind == S::kChoice && o.settings[4].def == 0 && o.settings[5].kind == S::kSwitch && o.settings[5].def == 0);
            CHECK(o.settings[6].from == -3 && o.settings[6].to == 3 && o.settings[6].step == 1 && o.settings[6].def == -3 && o.settings[6].unit.empty());
            CHECK(o.settings[7].kind == S::kPage && !o.settings[7].difficulty && !std::strcmp(o.settings[7].kind_name(), "page"));
            CHECK(o.setting("dist") == &o.settings[2] && o.setting("lap_2") == &o.settings[6] && !o.setting("none") && !o.setting(""));

            // What a value is: one of its own, the nearest to it, a step on or back, and how it reads.
            CHECK(level.takes(0) && level.takes(2) && !level.takes(3) && !level.takes(-1));
            CHECK(level.nearest(-5) == 0 && level.nearest(1) == 1 && level.nearest(99) == 2);
            CHECK(level.stepped(0, 1, false) == 1 && level.stepped(2, 1, false) == 2 && level.stepped(2, 1, true) == 0);
            CHECK(level.stepped(0, -1, false) == 0 && level.stepped(0, -1, true) == 2 && level.stepped(1, -1, true) == 0);
            CHECK(level.says(0) == "EASY" && level.says(2) == "EXPERT" && level.says(3).empty() && level.says(-1).empty());
            CHECK(wind.takes(0) && wind.takes(1) && !wind.takes(2) && !wind.takes(-1));
            CHECK(wind.nearest(0) == 0 && wind.nearest(1) == 1 && wind.nearest(7) == 1 && wind.nearest(-7) == 1);
            CHECK(wind.stepped(0, 1, false) == 1 && wind.stepped(1, 1, false) == 1 && wind.stepped(1, 1, true) == 0 && wind.stepped(0, -1, true) == 1 && wind.stepped(0, -1, false) == 0);
            CHECK(wind.says(1) == "ON" && wind.says(0) == "OFF");
            CHECK(dist.takes(10) && dist.takes(30) && dist.takes(50) && !dist.takes(0) && !dist.takes(60) && !dist.takes(25) && !dist.takes(11));
            CHECK(dist.nearest(-100) == 10 && dist.nearest(14) == 10 && dist.nearest(15) == 20 && dist.nearest(24) == 20 && dist.nearest(46) == 50 && dist.nearest(9999) == 50);
            CHECK(dist.stepped(30, 1, false) == 40 && dist.stepped(30, -1, false) == 20 && dist.stepped(50, 1, false) == 50 && dist.stepped(50, 1, true) == 10);
            CHECK(dist.stepped(10, -1, false) == 10 && dist.stepped(10, -1, true) == 50 && dist.stepped(33, 1, false) == 40);
            CHECK(dist.says(40) == "40 M" && dist.says(10) == "10 M");
            CHECK(gain.takes(0) && gain.takes(75) && !gain.takes(80) && gain.says(0) == "OFF" && gain.says(25) == "25 %" && gain.says(100) == "100 %");
            CHECK(o.settings[6].takes(-3) && o.settings[6].takes(0) && !o.settings[6].takes(4) && o.settings[6].says(-2) == "-2" && o.settings[6].says(0) == "0");
            CHECK(o.settings[6].nearest(-9) == -3 && o.settings[6].stepped(3, 1, true) == -3);
            CHECK(!o.settings[7].takes(0) && o.settings[7].stepped(0, 1, true) == 0 && o.settings[7].says(0).empty());
        }
        // As a mod of before had them: four, each a list of words, some with a - in their name (said, and taken).
        notes.clear();
        CHECK(read_manifest(with_settings(R"(
            {"id":"level","name":"LEVEL","choices":["EASY","MEDIUM","HARD"]},
            {"id":"ring-size","name":"RING SIZE","choices":["LARGE","SMALL"],"default":1},
            {"id":"laps","name":"LAPS","choices":["1","3","5"],"default":0},
            {"id":"ghost","name":"GHOST","choices":["OFF","ON"]})"), &o, &notes, &why));
        CHECK(o.settings.size() == 4 && o.settings[1].kind == S::kChoice && o.settings[1].def == 1 && o.settings[3].choices.size() == 2 && !o.settings[0].difficulty);
        CHECK(notes.size() == 1 && has(notes[0], "ring-size") && has(notes[0], "settings[\"ring-size\"]"));
        // A key of a setting we do not know: said, and no error.
        notes.clear();
        CHECK(read_manifest(with_settings(R"({"id":"level","name":"LEVEL","choices":["A","B"],"colour":"red"})"), &o, &notes, &why));
        CHECK(notes.size() == 1 && has(notes[0], "\"level\"") && has(notes[0], "colour"));
        // The most there can be: 8 of them, and 8 words in one.
        std::string eight, words;
        for (int i = 0; i < 8; i++) {
            eight += std::string(i ? "," : "") + "{\"id\":\"opt" + std::to_string(i) + "\",\"name\":\"OPTION\",\"kind\":\"switch\"}";
            words += std::string(i ? "," : "") + "\"W" + std::to_string(i) + "\"";
        }
        CHECK(read_manifest(with_settings(eight), &o, nullptr, &why) && o.settings.size() == 8);
        CHECK(read_manifest(with_settings("{\"id\":\"level\",\"name\":\"LEVEL\",\"choices\":[" + words + "],\"default\":7}"), &o, nullptr, &why) && o.settings[0].choices.size() == 8);

        // What is refused, each with words that name the setting and what is wrong with it.
        auto no = [&](const std::string& settings, const char* names, const char* part) {
            std::string w;
            Manifest x;
            const bool ok = read_manifest(with_settings(settings), &x, nullptr, &w);
            if (ok || !has(w, names) || !has(w, part)) std::printf("  settings: for %s, \"%s\": gave \"%s\"\n", names, part, ok ? "(taken)" : w.c_str());
            return !ok && has(w, names) && has(w, part);
        };
        CHECK(no(eight + ",{\"id\":\"opt8\",\"name\":\"OPTION\",\"kind\":\"switch\"}", "\"settings\"", "at most 8"));
        CHECK(no(R"({"id":"level","name":"LEVEL","choices":["ONLY"]})", "setting \"level\"", "at least two"));
        CHECK(no(R"({"id":"level","name":"LEVEL","choices":[]})", "setting \"level\"", "at least two"));
        CHECK(no("{\"id\":\"level\",\"name\":\"LEVEL\",\"choices\":[" + words + ",\"W8\"]}", "setting \"level\"", "over 8"));
        CHECK(no(R"({"id":"level","name":"LEVEL","choices":["EASY","THIRTEEN-LONG"]})", "setting \"level\"", "over 12"));
        CHECK(no(R"({"id":"level","name":"LEVEL","choices":["EASY",2]})", "setting \"level\"", "must be text"));
        CHECK(no(R"({"id":"level","name":"LEVEL","choices":"EASY"})", "setting \"level\"", "must be a list"));
        CHECK(no(R"({"id":"level","name":"LEVEL","kind":"choice"})", "setting \"level\"", "\"choices\" is missing"));
        CHECK(no(R"({"id":"level","name":"LEVEL","choices":["A","B","C"],"default":3})", "setting \"level\"", "not one of its choices"));
        CHECK(no(R"({"id":"level","name":"LEVEL","choices":["A","B","C"],"default":-1})", "setting \"level\"", "not one of its choices"));
        CHECK(no(R"({"id":"level","name":"LEVEL","choices":["A","B","C"],"default":"B"})", "setting \"level\"", "the number of a choice"));
        CHECK(no(R"({"id":"level","name":"LEVEL","choices":["A","B","C"],"default":true})", "setting \"level\"", "the number of a choice"));
        CHECK(no(R"({"id":"dist","name":"DISTANCE","kind":"number","from":10,"to":10})", "setting \"dist\"", "\"to\" must be more than \"from\""));
        CHECK(no(R"({"id":"dist","name":"DISTANCE","kind":"number","from":10,"to":5})", "setting \"dist\"", "\"to\" must be more than \"from\""));
        CHECK(no(R"({"id":"dist","name":"DISTANCE","kind":"number","from":10,"to":50,"step":15})", "setting \"dist\"", "\"step\""));
        CHECK(no(R"({"id":"dist","name":"DISTANCE","kind":"number","from":10,"to":50,"step":0})", "setting \"dist\"", "\"step\""));
        CHECK(no(R"({"id":"dist","name":"DISTANCE","kind":"number","from":10,"to":50,"step":-10})", "setting \"dist\"", "\"step\""));
        CHECK(no(R"({"id":"dist","name":"DISTANCE","kind":"number","from":10,"to":50,"step":10,"default":25})", "setting \"dist\"", "not one of its numbers"));
        CHECK(no(R"({"id":"dist","name":"DISTANCE","kind":"number","from":10,"to":50,"default":60})", "setting \"dist\"", "not one of its numbers"));
        CHECK(no(R"({"id":"dist","name":"DISTANCE","kind":"number","from":10,"to":50,"zero":"OFF"})", "setting \"dist\"", "\"zero\""));
        CHECK(no(R"({"id":"dist","name":"DISTANCE","kind":"number","from":-5,"to":5,"step":10,"zero":"OFF"})", "setting \"dist\"", "\"zero\""));
        CHECK(no(R"({"id":"dist","name":"DISTANCE","kind":"number","to":50})", "setting \"dist\"", "\"from\" is missing"));
        CHECK(no(R"({"id":"dist","name":"DISTANCE","kind":"number","from":10})", "setting \"dist\"", "\"to\" is missing"));
        CHECK(no(R"({"id":"dist","name":"DISTANCE","kind":"number","from":1.5,"to":50})", "setting \"dist\"", "whole number"));
        CHECK(no(R"({"id":"dist","name":"DISTANCE","kind":"number","from":"10","to":50})", "setting \"dist\"", "whole number"));
        CHECK(no(R"({"id":"dist","name":"DISTANCE","kind":"number","from":0,"to":100000})", "setting \"dist\"", "-9999 to 9999"));
        CHECK(no(R"({"id":"dist","name":"DISTANCE","kind":"number","from":0,"to":5000})", "setting \"dist\"", "over 1000 steps"));
        CHECK(no(R"({"id":"dist","name":"DISTANCE","kind":"number","from":10,"to":50,"unit":"METRES!"})", "setting \"dist\"", "over 6"));
        CHECK(no(R"({"id":"dist","name":"DISTANCE","kind":"number","from":10,"to":50,"choices":["A","B"]})", "setting \"dist\"", "only a \"choice\""));
        CHECK(no(R"({"id":"wind","name":"WIND","kind":"switch","default":1})", "setting \"wind\"", "true or false"));
        CHECK(no(R"({"id":"wind","name":"WIND","kind":"switch","default":"on"})", "setting \"wind\"", "true or false"));
        CHECK(no(R"({"id":"wind","name":"WIND","kind":"switch","choices":["OFF","ON"]})", "setting \"wind\"", "only a \"choice\""));
        CHECK(no(R"({"id":"wind","name":"WIND","kind":"slider"})", "setting \"wind\"", "\"kind\" must be"));
        CHECK(no(R"({"id":"wind","name":"WIND"})", "setting \"wind\"", "\"kind\" must be"));
        CHECK(no(R"({"id":"wind","name":"WIND","kind":7})", "setting \"wind\"", "must be text"));
        CHECK(no(R"({"id":"wind","name":"WIND","kind":"switch","difficulty":"yes"})", "setting \"wind\"", "\"difficulty\" must be true or false"));
        CHECK(no(R"({"id":"wind","name":"WIND","kind":"switch"},{"id":"wind","name":"WIND AGAIN","choices":["A","B"]})", "setting \"wind\"", "twice"));
        CHECK(no(R"({"id":"wind","name":"A NAME THAT IS FAR TOO LONG","kind":"switch"})", "setting \"wind\"", "over 20"));
        CHECK(no(R"({"id":"wind","kind":"switch"})", "setting \"wind\"", "name\" is missing"));
        CHECK(no("{\"id\":\"wind\",\"name\":\"WIND\",\"kind\":\"switch\",\"help\":\"" + std::string(121, 'x') + "\"}", "setting \"wind\"", "over 120"));
        CHECK(read_manifest(with_settings("{\"id\":\"wind\",\"name\":\"WIND\",\"kind\":\"switch\",\"help\":\"" + std::string(120, 'x') + "\"}"), &o, nullptr, &why));
        CHECK(no(R"({"id":"wind","name":"WIND","kind":"switch","help":"two\nlines"})", "setting \"wind\"", "line break"));
        // Its id: what a script can write after "settings.".
        for (const char* id : { "x", "Level", "1st", "_low", "two words", "seventeen_letters", "ends-", "defaults", "" })
            CHECK(no(std::string("{\"id\":\"") + id + "\",\"name\":\"X\",\"kind\":\"switch\"}", "id\"", std::strlen(id) > 16 ? "over 16" : "a letter first"));
        CHECK(no(R"({"name":"X","kind":"switch"})", "id\"", "is missing"));
        CHECK(read_manifest(with_settings(R"({"id":"a1","name":"X","kind":"switch"},{"id":"sixteen_letters_","name":"X","kind":"switch"})"), &o, nullptr, &why));
        // And the list itself.
        CHECK(bad(R"({"format":1,"kind":"ar-game","id":"ok","name":"X","version":"1.0.0","engine":"luau","api":"2.0","devices":["pc"],"settings":{"id":"level"}})", "\"settings\" must be a list"));
        CHECK(bad(R"({"format":1,"kind":"ar-game","id":"ok","name":"X","version":"1.0.0","engine":"luau","api":"2.0","devices":["pc"],"settings":["level"]})", "each of \"settings\""));
    }
    // A row that opens a page of the goggles' own: the courses, for a mod that is flown over them, ours or a pilot's.
    {
        const auto made = [&](const char* id, bool uses, bool builtin) {
            std::string m = with_settings(R"({"id":")" + std::string(id) + R"(","name":"COURSES","kind":"page"})");
            if (uses) m.insert(m.rfind('}'), R"(,"uses":["courses"])");
            auto p = std::make_shared<Package>();
            CHECK(make_package({ { "mod.json", m }, { "main.luau", "return {}" } }, PackageLimits(), p.get(), &why));
            return armod::Library::make(p, builtin, VmLimits());
        };
        for (const bool ours : { false, true }) {
            CHECK(made("courses", true, ours).ok() && made("courses", true, ours).source);
            for (const Mod& no : { made("courses", false, ours), made("course", true, ours), made("wifi", true, ours) })
                CHECK(no.problem == "CANNOT BE READ" && has(no.detail, "\"page\"") && !no.source);
        }
        // (and one without is taken from a pilot as it always was)
        auto plain = std::make_shared<Package>();
        CHECK(make_package({ { "mod.json", with_settings(R"({"id":"wind","name":"WIND","kind":"switch"})") }, { "main.luau", "return {}" } }, PackageLimits(), plain.get(), &why));
        CHECK(armod::Library::make(plain, false, VmLimits()).ok());
    }
}

// ---- a script in its box

static std::shared_ptr<Package> mod_of(const std::string& main, const std::vector<ZipFile>& more = {}) {
    auto p = std::make_shared<Package>();
    std::vector<ZipFile> files = more;
    files.push_back({ "mod.json", kManifest });
    files.push_back({ "main.luau", main });
    std::string why;
    if (!make_package(files, PackageLimits(), p.get(), &why)) { std::printf("  mod_of: %s\n", why.c_str()); fails++; }
    return p;
}

static GameText say(const Game& g, double t) {
    GameText x;
    g.text(t, true, &x);
    return x;
}

// A mod flown for a while by a quad that goes to whatever it puts up. How it ended.
struct Flight {
    bool stopped = false;
    Vm::Why why = Vm::kRunning;
    std::string text, title, sub;
    bool warn = false;
    int worst = 0;
    size_t peak = 0;
    std::vector<std::string> log;
};
// A test waits for a script to be read and to answer: no picture is owed here.
static ProgramRun waits() {
    ProgramRun r;
    r.wait_load = true;
    r.box.answer_ms = 2000;
    return r;
}
static Flight fly(const std::string& main, double secs = 20, const std::vector<ZipFile>& more = {}, const VmLimits& lim = VmLimits()) {
    ScriptGame g(mod_of(main, more), lim, waits());
    g.keep_log(true);
    Field f = field();
    Pilot q;
    while (q.t < secs) {
        Vec3 to;
        if (g.targets(&to, 1)) q.to(to, 12); else q.to({ 40 * std::cos(q.t / 5), 40 * std::sin(q.t / 5), -12 }, 10);
        f.flown.add(q.p);
        g.step(q.t, q.pose(), f);
    }
    Flight r;
    r.stopped = g.stopped();
    r.why = g.vm().why();
    r.text = g.vm().why_text();
    const GameText x = say(g, q.t);
    r.title = x.title;
    r.sub = x.sub;
    r.warn = x.warn;
    r.worst = g.vm().worst();
    r.peak = g.vm().peak();
    r.log = g.log();
    // Stopped: nothing of it is left in the picture.
    if (r.stopped) {
        Mesh2D mesh;
        Lens lens;
        const Pen pen(lens, q.pose(), 0.5f, &mesh);
        g.draw(q.t, pen, SceneState());
        Vec3 at[4];
        CHECK(mesh.v.empty() && g.targets(at, 4) == 0);
        CHECK(r.title == "MOD STOPPED" && r.warn);
    }
    return r;
}

static const char* const kOptions = R"(
    {"id":"level","name":"LEVEL","choices":["EASY","HARD","EXPERT"],"difficulty":true},
    {"id":"wind","name":"WIND","kind":"switch","default":true,"difficulty":true},
    {"id":"dist","name":"DISTANCE","kind":"number","from":10,"to":50,"step":10,"unit":"M","default":30},
    {"id":"cmd","name":"COMMAND","kind":"number","from":0,"to":100})";

// A mod that says what it reads each time it is told of a change, and does with its bests what "cmd" asks:
// 1 to 49 a result, 50 to 89 one by the name "lap", 90 and 91 forget them, 92 and 93 choose the one shown.
static const char* const kOptionsScript = R"(
    local mode, n, did = {}, 0, 0
    local loaded = type(settings.level) .. ":" .. tostring(settings.level) .. " " .. type(settings.wind) .. ":" .. tostring(settings.wind)
        .. " " .. type(settings.dist) .. ":" .. tostring(settings.dist) .. " " .. type(settings.cmd) .. ":" .. tostring(settings.cmd) .. " " .. tostring(best.value)
    function mode.settings_changed()
        n += 1
        local c, new = settings.cmd, "-"
        if c ~= did then   -- (told of another option: what "cmd" asked for is done already)
            did = c
            if c >= 1 and c <= 49 then new = tostring(best.submit(c)) end
            if c >= 50 and c <= 89 then new = tostring(best.submit(c, "lap")) end
            if c == 90 then best.clear() end
            if c == 91 then best.clear("lap") end
            if c == 92 then best.show("lap") end
            if c == 93 then best.show() end
        end
        print(string.format("n=%d level=%s wind=%s dist=%s new=%s best=%s plain=%s lap=%s [%s]", n, tostring(settings.level), tostring(settings.wind),
            tostring(settings.dist), new, tostring(best.value), tostring(best.of()), tostring(best.of("lap")), loaded))
    end
    return mode)";

static std::shared_ptr<Package> mod_with(const std::string& settings, const std::string& main) {
    auto p = std::make_shared<Package>();
    std::string why;
    if (!make_package({ { "mod.json", with_settings(settings) }, { "main.luau", main } }, PackageLimits(), p.get(), &why)) { std::printf("  mod_with: %s\n", why.c_str()); fails++; }
    return p;
}

// What the mod said last ("n=3 level=..."), and how many times it has been told of a change.
static std::string told(const ScriptGame& g) {
    for (size_t i = g.log().size(); i-- > 0;) {
        const size_t at = g.log()[i].find("print n=");
        if (at != std::string::npos) return g.log()[i].substr(at + 6);
    }
    return "";
}
static int tellings(const ScriptGame& g) {
    int n = 0;
    for (const std::string& l : g.log()) n += has(l, "print n=");
    return n;
}

static void options() {
    // ---- what the script reads: a choice its number, a switch true or false, a number itself
    {
        ScriptGame g(mod_with(kOptions, kOptionsScript), VmLimits(), waits());
        g.keep_log(true);
        CHECK(!g.stopped() && tellings(g) == 0);
        g.set_setting("cmd", 99);
        CHECK(tellings(g) == 1 && has(told(g), "n=1 level=0 wind=true dist=30 ") && has(told(g), "[number:0 boolean:true number:30 number:0 nil]"));
        // Told once for each change, and not at all for what it has already.
        g.set_setting("level", 2);
        CHECK(tellings(g) == 2 && has(told(g), "n=2 level=2 wind=true dist=30 "));
        g.set_setting("level", 2);
        g.set_option(1.0, "level", 2.0);
        g.set_setting("wind", 1);
        g.set_setting("dist", 30);
        g.set_setting("cmd", 99);
        CHECK(tellings(g) == 2);
        g.set_option(2.0, "dist", 40);
        CHECK(tellings(g) == 3 && has(told(g), "n=3 level=2 wind=true dist=40 "));
        g.set_setting("wind", 0);
        CHECK(tellings(g) == 4 && has(told(g), "n=4 level=2 wind=false dist=40 "));
        // What is not one of its values is brought to the nearest that is - which may be what it has.
        g.set_setting("level", 9);
        g.set_setting("dist", 44);
        g.set_option(3.0, "dist", 38.2);
        g.set_setting("wind", 0);
        CHECK(tellings(g) == 4);
        g.set_setting("level", -4);
        CHECK(tellings(g) == 5 && has(told(g), " level=0 "));
        g.set_setting("dist", 46);
        CHECK(tellings(g) == 6 && has(told(g), " dist=50 "));
        g.set_option(4.0, "dist", 1e12);
        CHECK(tellings(g) == 6);
        g.set_option(4.0, "dist", -1e12);
        CHECK(tellings(g) == 7 && has(told(g), " dist=10 "));
        g.set_option(4.0, "dist", std::nan(""));
        g.set_option(4.0, "dist", (double)INFINITY);
        CHECK(tellings(g) == 7 && has(told(g), " dist=10 "));
        g.set_setting("wind", 7);
        CHECK(tellings(g) == 8 && has(told(g), " wind=true "));
        g.set_setting("level", 1);
        CHECK(tellings(g) == 9 && has(told(g), "n=9 level=1 wind=true dist=10 ") && !g.stopped());
        // Each change is in the list of what happened, as the pilot reads it.
        int said = 0;
        for (const std::string& l : g.log()) said += has(l, "settings.level = HARD") + has(l, "settings.dist = 40 M") + has(l, "settings.wind = OFF");
        CHECK(said == 3);
    }

    // ---- a best for each value of the options that make the game harder or easier
    {
        ScriptGame g(mod_with(kOptions, kOptionsScript), VmLimits(), waits());
        g.keep_log(true);
        // (best.value is as the goggles last told the script: what a call in this very function changed is read with best.of)
        auto cmd = [&](int c) { g.set_setting("cmd", c); std::string t = told(g); const size_t b = t.find("best="); if (b != std::string::npos) t.erase(b, t.find(' ', b) + 1 - b); return t; };
        auto set = [&](const char* id, int v) { g.set_setting(id, v); return told(g); };
        CHECK(g.best_text().empty());
        CHECK(has(cmd(10), "new=true plain=10 lap=nil") && g.best_text() == "10");
        CHECK(has(cmd(5), "new=false plain=10 "));                                // (not a better one)
        CHECK(has(set("level", 1), "level=1 wind=true") && has(told(g), "best=nil plain=nil lap=nil") && g.best_text().empty());
        CHECK(has(cmd(20), "new=true plain=20 ") && g.best_text() == "20");
        CHECK(has(set("level", 0), "best=10 plain=10 ") && g.best_text() == "10");        // the first one is back
        CHECK(has(set("level", 2), "best=nil plain=nil "));
        CHECK(has(set("level", 0), "best=10 plain=10 "));
        // Two such options: a best for each pair of values.
        CHECK(has(set("wind", 0), "level=0 wind=false") && has(told(g), "best=nil plain=nil ") && g.best_text().empty());
        CHECK(has(cmd(7), "new=true plain=7 "));
        CHECK(has(set("level", 1), "best=nil plain=nil "));
        CHECK(has(set("wind", 1), "best=20 plain=20 "));
        CHECK(has(set("level", 0), "best=10 plain=10 "));
        // One that does not make it harder changes nothing of the bests.
        CHECK(has(set("dist", 20), "dist=20") && has(told(g), "best=10 plain=10 ") && g.best_text() == "10");
        // A name, and the values on top of it.
        CHECK(has(cmd(60), "new=true plain=10 lap=60"));
        CHECK(has(cmd(92), "plain=10 lap=60") && g.best_text() == "60");          // best.show("lap")
        CHECK(has(set("level", 1), "best=nil plain=20 lap=nil") && g.best_text().empty());
        CHECK(has(cmd(70), "new=true plain=20 lap=70") && g.best_text() == "70");
        CHECK(has(set("level", 0), "best=60 plain=10 lap=60") && g.best_text() == "60");
        CHECK(has(cmd(55), "new=false plain=10 lap=60"));
        CHECK(has(cmd(93), "plain=10 lap=60") && g.best_text() == "10");          // best.show()
        // best.clear: the one of the values chosen now, and no other.
        CHECK(has(cmd(90), "plain=nil lap=60") && g.best_text().empty());
        CHECK(has(set("level", 1), "best=20 plain=20 lap=70"));
        CHECK(has(cmd(91), "plain=20 lap=nil"));
        CHECK(has(set("level", 0), "best=nil plain=nil lap=60"));
        CHECK(has(set("wind", 0), "best=7 plain=7 lap=nil") && !g.stopped());
    }

    // ---- no option marked: one best, whatever is chosen (as it always was)
    {
        ScriptGame g(mod_with(R"({"id":"level","name":"LEVEL","choices":["EASY","HARD"]},{"id":"cmd","name":"COMMAND","kind":"number","from":0,"to":100})", kOptionsScript), VmLimits(), waits());
        g.keep_log(true);
        g.set_setting("cmd", 10);
        CHECK(has(told(g), "new=true ") && has(told(g), " plain=10 "));
        g.set_setting("level", 1);
        CHECK(has(told(g), "level=1 ") && has(told(g), "best=10 plain=10 ") && g.best_text() == "10");
    }

    // ---- the limits: 64 bests in all, a name of 24 letters
    Flight r = fly("for i = 1, 64 do best.submit(i, 'n' .. i) end return {}", 1);
    CHECK(!r.stopped);
    r = fly("for i = 1, 64 do best.submit(i, 'n' .. i) end best.submit(1, 'n1') best.submit(9, 'n64') return {}", 1);   // (one there is can still be bettered)
    CHECK(!r.stopped);
    r = fly("for i = 1, 65 do best.submit(i, 'n' .. i) end return {}", 1);
    CHECK(r.stopped && r.why == Vm::kError && has(r.text, "64 bests"));
    r = fly("best.submit(1, string.rep('a', 24)) return {}", 1);
    CHECK(!r.stopped);
    r = fly("best.submit(1, string.rep('a', 25)) return {}", 1);
    CHECK(r.stopped && r.why == Vm::kError && has(r.text, "24 letters"));

    // ---- a script cannot write them; one with no settings_changed is still given them; a stopped one takes nothing
    {
        ScriptGame g(mod_with(kOptions, "local mode = {} function mode.settings_changed() settings.level = 2 end return mode"), VmLimits(), waits());
        g.set_setting("dist", 20);
        CHECK(g.stopped() && g.vm().why() == Vm::kError);
        g.set_setting("dist", 40);
        g.set_option(1.0, "level", 1);
        CHECK(g.stopped());
    }
    {
        ScriptGame g(mod_with(kOptions, R"(local mode = {}
            function mode.show() hud.title(string.format("%d %s %d", settings.level, tostring(settings.wind), settings.dist)) end
            return mode)"), VmLimits(), waits());
        g.set_setting("level", 2);
        g.set_setting("wind", 0);
        g.set_setting("dist", 50);
        Field f = field();
        Pilot q;
        while (q.t < 5) { q.to({ 0, 0, -12 }, 6); g.step(q.t, q.pose(), f); }
        CHECK(!g.stopped() && std::string(say(g, q.t).title) == "2 false 50");
    }

    // ---- the kit's examples and its template, as they are in modkit/ (flown by modkit-check)
    for (const char* n : { "templates/ar-game", "examples/ring-rush", "examples/ten-rings", "examples/balloons", "examples/dragon" }) {
        Package kit;
        std::string why;
        CHECK(load_folder(std::string(ARMOD_MODS_DIR) + "/../modkit/" + n, PackageLimits(), &kit, &why) && kit.notes.empty() && kit.m.own_process());
        if (!why.empty()) std::printf("  %s: %s\n", n, why.c_str());
    }
}

// ---- a converted game against the built-in one

static void library() {
    armod::Library lib;
    lib.load_builtin();
    CHECK(!lib.mods().empty());
    for (const Mod& m : lib.mods()) {
        if (!m.ok()) std::printf("  built in %s: %s (%s)\n", m.id.c_str(), m.problem.c_str(), m.detail.c_str());
        CHECK(m.ok() && m.pkg && m.pkg->builtin && m.source);
        // Each loads, and says its name on the ground - or what it chose to say there (hud.ready: a level, the coins out, which world).
        if (!m.source) continue;
        const std::unique_ptr<Game> g = m.source->make();
        const ScriptGame& s = static_cast<const ScriptGame&>(*g);
        if (s.stopped()) std::printf("  built in %s: %s\n", m.id.c_str(), s.vm().why_text().c_str());
        const std::string title = say(*g, 0).title;
        if (title != m.name) std::printf("  built in %s says on the ground: %s\n", m.id.c_str(), title.c_str());
        CHECK(!s.stopped() && !title.empty() && (title == m.name || m.id == "air-race" || m.id == "coin-run" || m.id == "worlds"));
    }
    CHECK(lib.find("popup-gates") && !lib.find("no-such-mod"));

    // A folder of mods as a card has it: one that cannot be read is listed as that, and the ones after it are read.
    namespace fs = std::filesystem;
    char tmp[] = "/tmp/armod_scan_XXXXXX";
    const std::string dir = mkdtemp(tmp);
    const auto put = [&](const std::string& name, const std::string& text) {
        fs::create_directories(fs::path(dir + "/" + name).parent_path());
        std::ofstream(dir + "/" + name, std::ios::binary) << text;
    };
    auto manifest = [](const std::string& id, const std::string& more = "") {
        return R"({"format":1,"kind":"ar-game","id":")" + id + R"(","name":"A MOD","version":"1.0.0","engine":"luau","api":"2.0","devices":["soc:rk3568"])" + more + "}";
    };
    put("a-large-number/mod.json", manifest("a-large-number", R"(,"weight":1e999)"));
    put("a-large-number/main.luau", "return {}");
    put("b-not-a-mod.zip", "not a zip");
    put("c-good/mod.json", manifest("c-good"));
    put("c-good/main.luau", "return {}");
    lib.scan(dir);
    const std::vector<const Mod*> on = lib.installed();
    CHECK(on.size() == 3);
    if (on.size() == 3) {
        CHECK(on[0]->id == "a-large-number" && !on[0]->ok() && on[0]->problem == "CANNOT BE READ" && has(on[0]->detail, "not JSON"));
        CHECK(on[1]->id == "b-not-a-mod.zip" && !on[1]->ok() && on[1]->problem == "CANNOT BE READ");
        CHECK(on[2]->id == "c-good" && on[2]->ok() && on[2]->source && lib.find("c-good") == on[2]);
    }
    fs::remove_all(dir);
}

// A mod's picture: a JPEG's own head read, what cannot be shown left out and said, one for each value of an option.
static void test_covers() {
    // The head of a JPEG and nothing behind it, w x h: enough to say its size.
    auto jpeg = [](int w, int h, int mark = 0xc0) {
        std::string s("\xff\xd8\xff\xe0\x00\x04\x00\x00\xff\xff", 10);
        s += (char)mark; s += std::string("\x00\x11\x08", 3);
        for (int v : { h, w }) { s += (char)(v >> 8); s += (char)(v & 255); }
        return s + std::string(12, '\0');
    };
    int w = 0, h = 0;
    CHECK(jpeg_size(jpeg(1280, 720), &w, &h) && w == 1280 && h == 720);
    CHECK(jpeg_size(jpeg(640, 360, 0xc2), &w, &h) && w == 640 && h == 360);
    CHECK(!jpeg_size(jpeg(640, 360, 0xc3), &w, &h) && !jpeg_size(jpeg(0, 360), &w, &h) && !jpeg_size("", &w, &h) && !jpeg_size("\x89PNG", &w, &h));
    for (size_t n = 0; n < 19; n++) CHECK(!jpeg_size(jpeg(640, 360).substr(0, n), &w, &h));   // cut short anywhere

    const std::string man = with_settings(R"({"id":"world","name":"WORLD","choices":["A","B","C"]},{"id":"size","name":"SIZE","choices":["S","L"],"when":{"world":[1]}})");
    auto pack = [&](std::vector<ZipFile> more) {
        Package p;
        std::string why;
        more.push_back({ "mod.json", man });
        more.push_back({ "main.luau", "local mode = {}\nreturn mode\n" });
        CHECK(make_package(more, PackageLimits(), &p, &why));   // (whatever its pictures are)
        if (!why.empty()) std::printf("  covers: %s\n", why.c_str());
        return p;
    };
    auto of = [](const Package& p, int world, int size = 0) { return p.cover([&](const Manifest::Setting& s) { return s.id == "world" ? world : size; }); };
    const Package none = pack({});
    CHECK(of(none, 0).empty() && none.notes.empty());
    const Package two = pack({ { "cover.jpg", jpeg(1280, 720) }, { "cover-world-1.jpg", jpeg(1280, 720) }, { "cover-size-1.jpg", jpeg(320, 180) } });
    CHECK(two.notes.empty() && of(two, 0) == "cover.jpg" && of(two, 1) == "cover-world-1.jpg" && of(two, 2) == "cover.jpg");
    CHECK(of(two, 0, 1) == "cover.jpg");   // (an option that is not shown now has no say)
    struct { const char* name; std::string data; const char* says; } const bad[] = {
        { "cover.jpg", "not a picture", "not a JPEG" }, { "cover.jpg", jpeg(1920, 1080), "1920 x 1080" }, { "cover.jpg", jpeg(65535, 65535), "65535" },
        { "cover.jpg", jpeg(160, 90), "160 x 90" }, { "cover.png", jpeg(1280, 720), "cover.jpg" }, { "cover.jpg", jpeg(1280, 720) + std::string(500 << 10, 'x'), "over 400 KB" },
    };
    for (const auto& b : bad) {
        const Package p = pack({ { b.name, b.data } });
        CHECK(p.notes.size() == 1 && has(p.notes[0], b.says) && !p.file(b.name) && of(p, 0).empty());
    }
    // Not a picture, or not a cover: left as it is.
    const Package kept = pack({ { "cover.luau", "return 1\n" }, { "cover-up.luau", "return 1\n" }, { "coverage.jpg", "made up" }, { "docs/cover.png", "made up" } });
    CHECK(kept.notes.empty() && kept.file("cover.luau") && kept.file("cover-up.luau") && kept.file("coverage.jpg") && kept.file("docs/cover.png") && of(kept, 0).empty());
    // The ones that come with the goggles all have theirs, and nothing is wrong with any.
    std::map<std::string, int> built;
    for (int i = 0; i < kBuiltinFileCount; i++) {
        const std::string n = kBuiltinFiles[i].name;
        if (n == "mod.json") built[kBuiltinFiles[i].mod] += 0;
        if (n.compare(0, 5, "cover") != 0) continue;
        built[kBuiltinFiles[i].mod]++;
        const std::string d((const char*)kBuiltinFiles[i].data, kBuiltinFiles[i].size);
        CHECK(jpeg_size(d, &w, &h) && w == 1280 && h == 720 && d.size() < 60 << 10 && d.find("Exif") == std::string::npos);
    }
    CHECK(built.size() >= 9);
    for (const auto& b : built) if (!b.second) { std::printf("  %s has no cover\n", b.first.c_str()); CHECK(false); }
}

// What whoever writes a mod is told, and what they can count on from the first call.
static void author() {
    auto listed = [](const Flight& r, const char* what) {
        for (const std::string& l : r.log) if (has(l, what)) return true;
        return false;
    };
    // The quad and the field are known in start(), as in every other call.
    Flight r = fly("return { start = function() print('at', drone.height > 1, drone.pos ~= nil, field.indoor, field.top, time.run, time.dt > 0) end }", 3);
    CHECK(!r.stopped && listed(r, "print at true true false 60 0 true"));
    // Printed while it loads: on the list too, first.
    r = fly("print('hello') return {}", 1);
    CHECK(!r.stopped && !r.log.empty() && has(r.log[0], "print hello"));
    // A word that is no event: the one it is most like, or all of them.
    r = fly("return { udpate = function() end }", 1);
    CHECK(r.stopped && has(r.text, "Did you mean \"update\"?"));
    r = fly("return { Placed = function() end }", 1);
    CHECK(has(r.text, "Did you mean \"placed\"?"));
    r = fly("return { foo = function() end }", 1);
    CHECK(has(r.text, "They call: start, ") && !has(r.text, "Did you mean"));
    {
        ScriptGame g(mod_of("return { start = function() end }"), VmLimits(), waits());
        CHECK(g.listens("start") && !g.listens("trick") && !g.listens("nothing"));
    }
    // A folder with what its author keeps beside the mod: read as if it were not there.
    {
        const std::string dir = (std::filesystem::temp_directory_path() / ("armod-author-" + std::to_string(std::time(nullptr)))).string();
        std::filesystem::create_directories(dir + "/shots");
        std::filesystem::create_directories(dir + "/docs");
        std::ofstream(dir + "/mod.json") << kManifest;
        std::ofstream(dir + "/main.luau") << "return {}";
        std::ofstream(dir + "/shots/a.png") << std::string(3 << 20, 'x');
        std::ofstream(dir + "/docs/my notes.txt") << "x";
        std::ofstream(dir + "/fpvos-mod.zip") << std::string(3 << 20, 'x');
        Package p;
        std::string why;
        CHECK(load_folder(dir, PackageLimits(), &p, &why) && p.files.size() == 2);
        std::ofstream(dir + "/my notes.txt") << "x";
        CHECK(!load_folder(dir, PackageLimits(), &p, &why));   // (anything else is a file of the mod's)
        std::filesystem::remove_all(dir);
    }
}

int main(int argc, char** argv) {
    const std::string only = argc > 1 ? argv[1] : "";
    auto run = [&](const char* name, void (*fn)()) {
        if (!only.empty() && only != name) return;
        const int before = fails;
        fn();
        std::printf("%s: %s\n", name, fails == before ? "ok" : "FAILED");
    };
    run("zips", zips);
    run("manifests", manifests);
    run("author", author);
    run("options", options);
    run("covers", test_covers);
    run("library", library);
    if (fails) std::printf("%d failed\n", fails);
    return fails ? 1 : 0;
}
