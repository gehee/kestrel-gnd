// Maps for mods, from the declaration in a mod.json to the game that is played on one: what is read of both and what
// is refused (armod/content), where they are kept (hud/ar_maps), the Companion's page (hud/ar_maps_page), and what a
// script is given of a map, moved to this take-off and with nothing of where that is.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <thread>

#include "ar/session.hpp"
#include "armod/script_game.hpp"
#include "hud/ar_maps_page.hpp"
#include "hud/ar_view.hpp"
#include "tools/test/armod_helpers.hpp"
#include "ui/model.hpp"

namespace fs = std::filesystem;

static bool has(const std::string& s, const std::string& what) { return s.find(what) != std::string::npos; }
static std::string slurp(const std::string& f) { std::ifstream in(f); return std::string((std::istreambuf_iterator<char>(in)), {}); }
static void write(const std::string& f, const std::string& s) { fs::create_directories(fs::path(f).parent_path()); std::ofstream(f) << s; }

static const char* const kContent = R"([
 {"id":"arenas","name":"ARENAS","kind":"map","most":3,
  "fields":[{"id":"waves","name":"WAVES","kind":"number","from":1,"to":10,"default":3},{"id":"night","kind":"switch"},
            {"id":"mood","kind":"choice","choices":["CALM","WILD"],"default":1},{"id":"motto","kind":"text","most":12,"default":"GO"}],
  "items":[{"id":"turret","name":"TURRET","shape":"point","most":3,"height":[4,40],"turns":true,"fields":[{"id":"harm","kind":"number","from":1,"to":50,"default":8}]},
           {"id":"ring","shape":"gate","most":4,"size":[4,10]},{"id":"patrol","shape":"path"},{"id":"safe","shape":"zone","size":[5,60]}]},
 {"id":"tunes","kind":"sounds"},{"id":"empty","kind":"map","items":[{"id":"x1","shape":"cube"}]},{"id":"arenas","kind":"map","items":[{"id":"aa","shape":"point"}]}])";

static std::string manifest(const char* content, const char* id = "test-maps", const char* api = "2.0") {
    return std::string(R"({"format":1,"kind":"ar-game","id":")") + id + R"(","name":"TEST MAPS","version":"1.0.0","engine":"luau","api":")" + api + R"(","uses":["content"],"devices":["soc:rk3568"],"plays":["gps","indoor"],"content":)" + content + "}";
}
// (made up: a field in the sea)
static std::string map_text(const std::string& start, const std::string& things, const std::string& more = "") {
    return R"({"format":1,"mod":"test-maps","content":"arenas","name":"Barn yard",)" + (start.empty() ? "" : "\"start\":" + start + ",") + more + "\"things\":[" + things + "]}";
}
static const char* const kStart = R"({"lat":10.0,"lon":20.0})";
static const char* const kThings = R"({"item":"turret","x":30,"y":40,"z":12,"facing":90,"values":{"harm":20}},{"item":"turret","x":1,"y":0,"z":1},
 {"item":"ring","x":0,"y":0,"z":1,"facing":-90,"size":6},{"item":"patrol","points":[[20,20,10],[2,0,10],[40,0,99]]},{"item":"safe","x":0,"y":0,"radius":15,"bottom":0,"top":30},{"item":"gone","x":0,"y":0,"z":9})";

static void reading() {
    std::vector<ContentMap> maps;
    std::vector<std::string> notes;
    read_content(kContent, &maps, &notes);
    CHECK(maps.size() == 1 && notes.size() == 4);   // (the sounds, the cube, the map with nothing else in it, the second "arenas")
    if (maps.empty()) return;
    const ContentMap& d = maps[0];
    CHECK(d.fields.size() == 4 && d.items.size() == 4 && d.most == 3 && d.items[1].name == "RING" && d.items[1].large == 10 && d.items[2].most == 50);
    MapFile m;
    std::string why;
    CHECK(read_map(map_text(kStart, kThings, R"("values":{"waves":99,"night":true,"mood":7,"motto":"over twelve letters"},)"), "test-maps", d, &m, &why));
    CHECK(m.things.size() == 5 && m.placed && m.values[0].n == 10 && m.values[1].n == 1 && m.values[2].n == 1 && m.values[3].text == "over twelve");
    CHECK(m.things[0].values[0].n == 20 && m.things[1].values[0].n == 8 && m.things[1].at.z == 4 && m.things[2].at.z == 3.5 && m.things[2].facing == 270 && m.things[3].points[2].z == 60);
    // What is no map, or another's, or too much: not taken, and why.
    const auto no = [&](const std::string& text, const char* says) {
        MapFile x;
        why.clear();
        const bool ok = !read_map(text, "test-maps", d, &x, &why) && has(why, says) && why.size() < 64;
        if (!ok) std::printf("  \"%s\" and not \"%s\"\n", why.c_str(), says);
        CHECK(ok);
    };
    no("", "not a map");
    no("[1]", "not a map");
    no(std::string(50000, '['), "not a map");
    no(R"({"format":2,"mod":"test-maps","content":"arenas","things":[]})", "newer");
    no(R"({"format":1,"mod":"other","content":"arenas","things":[]})", "something else");
    no(map_text(R"({"lat":95,"lon":0})", ""), "no place");
    no(map_text("", R"({"item":"turret","x":1e9,"y":0,"z":5})"), "nowhere");
    no(map_text("", R"({"item":"turret","x":1,"y":0,"z":"5"})"), "no height");
    no(map_text("", R"({"item":"patrol","points":[]})"), "path");
    no(map_text("", R"({"item":"patrol","points":[[1,2]]})"), "no place");
    no(map_text("", R"({"item":"turret","x":1,"y":0,"z":5},{"item":"turret","x":1,"y":0,"z":5},{"item":"turret","x":1,"y":0,"z":5},{"item":"turret","x":1,"y":0,"z":5})"), "too many");
    no(map_text("", "7"), "not named");
    no(std::string(70000, ' ') + map_text("", ""), "too large");
    // Moved to where it is flown from: what is flown at stays clear of the pilot, and up.
    settle(&m, -30, -40, false);
    CHECK(std::hypot(m.things[0].at.x, m.things[0].at.y) > 9.99 && std::hypot(m.things[0].at.x, m.things[0].at.y) < 10.01);   // (it was right over it)
    CHECK(m.things[4].at.x == -30 && m.things[4].at.y == -40);
    // JSON in short lines, and nothing lost.
    const std::string lines = json_lines(map_text(kStart, kThings + std::string(R"(,{"item":"note, \" [é]"})")));
    size_t most = 0, from = 0;
    for (size_t i = 0; i < lines.size(); i++) if (lines[i] == '\n') { most = std::max(most, i - from); from = i + 1; }
    CHECK(most < 400 && has(lines, "\\u00e9") && !json_lines("{").size());
}

// The Companion's side: a file in parts, as courses/maps.js sends it.
static std::string base64(const std::string& s) {
    static const char* const k = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (size_t i = 0; i < s.size(); i += 3) {
        const uint32_t v = (uint32_t)(uint8_t)s[i] << 16 | (i + 1 < s.size() ? (uint32_t)(uint8_t)s[i + 1] << 8 : 0) | (i + 2 < s.size() ? (uint8_t)s[i + 2] : 0);
        for (int b = 0; b < 4; b++) out += (size_t)b <= s.size() - i ? k[v >> (18 - 6 * b) & 63] : '=';
    }
    return out;
}

static void page(const std::string& root) {
    const std::string dir = root + "/card/fpvos/mod-content", rc = root + "/rc";
    write(root + "/mods/test-maps/mod.json", manifest(kContent));
    write(root + "/mods/test-maps/main.luau", "return {}");
    write(root + "/mods/plain/mod.json", manifest("[]", "plain"));
    write(root + "/mods/plain/main.luau", "return {}");
    auto lib = std::make_shared<armod::Library>();
    lib->scan(root + "/mods");
    CHECK(lib->find("test-maps") && lib->find("test-maps")->ok());
    ArMaps maps;
    write(root + "/conf", "");
    Settings s;
    s.load(root + "/conf");
    ArMapsPage page(maps);
    std::string armed;
    int changes = 0;
    page.busy = [&] { return armed; };
    page.mods = [&] { return std::shared_ptr<const armod::Library>(lib); };
    page.changed = [&] { changes++; };
    kestrel_ui::remote_config::Watcher w(s, rc);
    w.add_files(&page);
    w.publish(kestrel_ui::UiPreferences());
    uint64_t now = 0;
    const auto ask = [&](const std::string& r) {
        std::ofstream(rc + "/set") << r;
        w.poll(now += 1000000);
        std::string a = slurp(rc + "/result");
        while (!a.empty() && a.back() == '\n') a.pop_back();
        return a;
    };
    const auto shown = [&](const std::string& what) { const std::string a = ask("show: " + what + " 1"); return a == "ok" ? slurp(rc + "/current") : a; };
    const auto send = [&](const std::string& text, const std::string& save) {
        char s2[64];
        std::snprintf(s2, sizeof(s2), "maps: begin %zu %08x", text.size(), armod::crc32((const uint8_t*)text.data(), text.size()));
        std::string a = ask(s2);
        int part = 1;
        for (size_t i = 0; i < text.size() && a == "ok"; i += 2400) a = ask("maps: part " + std::to_string(part++) + "\n" + base64(text.substr(i, 2400)));
        return a == "ok" ? ask("maps: save test-maps arenas " + save) : a;
    };
    const std::string good = map_text(kStart, kThings), shape = map_text("", kThings);

    maps.keep_in("", lib);
    CHECK(has(send(good, "new"), "no SD card"));
    maps.keep_in(dir, lib);
    CHECK(has(shown("maps"), "mod.test-maps: TEST MAPS\ntakes.test-maps.arenas: ARENAS\n") && !has(shown("maps"), "map.") && !has(shown("maps"), "plain"));
    CHECK(has(shown("maps/test-maps/arenas"), "\"TURRET\"") && has(shown("maps/test-maps/tunes"), "error") && has(shown("maps/plain/arenas"), "error") && has(shown("maps/../arenas"), "error"));
    CHECK(send(good, "new") == "ok" && changes == 1);
    CHECK(slurp(dir + "/test-maps/arenas/1.json") == good);
    const std::string list = shown("maps");
    CHECK(has(list, "map.test-maps.arenas.1: 5 ") && has(list, "name.test-maps.arenas.1: Barn yard\n") && has(list, "now.test-maps.arenas: 1\n"));   // the first is played on
    CHECK(!has(list, "20.0") && !has(list, "\"lat\""));
    CHECK(has(shown("maps/test-maps/arenas/1"), "\"lat\":10.0") && has(shown("maps/test-maps/arenas/2"), "error") && has(shown("maps/test-maps/arenas/1/x"), "error"));
    CHECK(send(shape, "new") == "ok" && has(shown("maps"), "now.test-maps.arenas: 1\n"));   // the second is not
    CHECK(has(send("{}", "new"), "not a map") && has(send(good, "1 00000000"), "changed") && has(send(good, "9 00000000"), "not on the goggles") && has(send(good, "../x 00000000"), "not on the goggles"));
    CHECK(has(ask("maps: save test-maps arenas new"), "whole") && has(ask("maps: part 1\nAAAA"), "order") && has(ask("maps: begin 99999999 00000000"), "too large"));
    const auto mark = [&](int i) { const ArMaps::Kind* k = ArMaps::of(maps.all().get(), "test-maps", "arenas"); return k ? k->maps[(size_t)i].mark : std::string(); };
    CHECK(send(shape, "1 " + mark(0)) == "ok" && slurp(dir + "/test-maps/arenas/1.json") == shape);
    CHECK(send(good, "new") == "ok" && has(send(good, "new"), "no room"));
    CHECK(ask("maps: choose test-maps arenas 3") == "ok" && slurp(dir + "/test-maps/arenas/chosen") == "3\n");
    CHECK(has(ask("maps: choose test-maps arenas 7"), "not on the goggles") && has(ask("maps: choose test-maps nope 1"), "not on the goggles"));
    armed = "not while the aircraft is armed";
    CHECK(has(ask("maps: choose test-maps arenas 1"), "armed") && has(ask("maps: delete test-maps arenas 3 " + mark(2)), "armed") && has(send(good, "new"), "armed"));
    armed.clear();
    // The session takes the one chosen; deleted, none is.
    CHECK(ArMaps::chosen(maps.all().get(), lib->find("test-maps")->pkg->m).size() == 1);
    CHECK(ask("maps: delete test-maps arenas 3 " + mark(2)) == "ok" && !has(shown("maps"), "now.") && ArMaps::chosen(maps.all().get(), lib->find("test-maps")->pkg->m).empty());
    CHECK(ask("maps: choose test-maps arenas 2") == "ok" && ask("maps: choose test-maps arenas none") == "ok" && !fs::exists(dir + "/test-maps/arenas/chosen"));
    // By hand on the card: one that is no map is listed with why, and cannot be chosen. Read again as the mods are.
    write(dir + "/test-maps/arenas/9.json", "what?");
    write(dir + "/test-maps/arenas/1.txt", good);
    maps.keep_in(dir, std::make_shared<armod::Library>(*lib));
    CHECK(has(shown("maps"), "why.test-maps.arenas.9: that is not a map\n") && has(ask("maps: choose test-maps arenas 9"), "not a map"));
    CHECK(ask("maps: choose test-maps arenas 2") == "ok");
    ArMaps later;
    later.keep_in(dir, lib);
    CHECK(ArMaps::of(later.all().get(), "test-maps", "arenas")->chosen == "2");   // after a restart
    // Its row on the game's own page on the goggles: OK asks for the next, by a name the HUD hands to the AR.
    ArChoice c;
    c.mods = lib;
    c.game = armod::Library::kModSlot;
    c.mod = "test-maps";
    c.maps = later.all();
    kestrel_ui::ArLauncher panel = kestrel_ui::ar_launcher_base();
    ar_choice_options(&panel, c);
    int rows = 0;
    for (const auto& o : panel.options) {
        CHECK(o.set.empty() || ar_asks(o.set));
        if (o.id != "map:arenas") continue;
        rows++;
        CHECK(o.set == "map.arenas" && o.now == 2 && o.ok != 2 && !o.off);
    }
    CHECK(rows == 1 && ar_asks("map.arenas") && !ar_asks("bg_video") && !ar_asks("maps"));
}

static std::shared_ptr<Package> package(const std::string& main, const char* api = "2.0") {
    auto p = std::make_shared<Package>();
    std::string why;
    std::vector<ZipFile> files(2);
    files[0].name = "mod.json"; files[0].data = manifest(kContent, "test-maps", api);
    files[1].name = "main.luau"; files[1].data = main;
    if (!make_package(files, PackageLimits(), p.get(), &why)) { std::printf("  %s\n", why.c_str()); fails++; }
    return p;
}

// What the script reads, on the ground and as it takes off.
static ProgramRun waits() {
    ProgramRun r;
    r.box.answer_ms = 5000;
    r.wait_load = true;
    return r;
}
static void script(const char* api) {
    auto pkg = package(R"(
        local mode = {}
        assert(content.arenas == nil)
        local function say()
            local m = content.arenas
            if not m then print("none") return end
            local t = m.turret[1]
            print(string.format("%s %d %s %d %s | %d %.0f %.0f %.0f %d %d | %d %.0f %d | %d | %.0f %.0f", m.name, m.waves, tostring(m.night), m.mood, m.motto,
                #m.turret, t.pos.x, t.pos.y, t.pos.z, t.facing, t.harm, #m.ring, m.ring[1].size, m.ring[1].facing, #m.patrol[1].points, m.safe[1].radius, m.safe[1].top))
            print(tostring(pcall(function() m.waves = 1 end)) .. tostring(pcall(function() t.pos = nil end)) .. tostring(pcall(function() content.arenas = nil end)))
            print(tostring(m.start) .. tostring(m.lat))
        end
        function mode.content_changed(id) print("changed " .. id) say() end
        function mode.start() say() end
        return mode)", api);
    auto map = std::make_shared<MapFile>();
    std::string why;
    CHECK(read_map(map_text(kStart, kThings), "test-maps", pkg->m.content[0], map.get(), &why));
    ScriptGame g(pkg, VmLimits(), waits());
    g.keep_log(true);
    CHECK(!g.stopped());
    ar::GameMap m{ "arenas", map, true, map->lat, map->lon };
    const auto last = [&](const char* what) { return std::any_of(g.log().begin(), g.log().end(), [&](const std::string& l) { return has(l, what); }); };
    g.set_map(1, m, ar::MapPlace::kNotYet, {}, false);
    CHECK(!g.stopped() && last("changed arenas") && last("Barn yard 3 false 1 GO | 2 30 40 12 90 20 | 1 6 270 | 3 | 15 30") && last("falsefalsefalse") && last("nilnil"));
    if (g.stopped()) std::printf("  %s\n", g.vm().why_text().c_str());
    // Taking off 10 m north and 5 m east of the map's own: everything is so much the other way.
    g.set_map(2, m, ar::MapPlace::kHere, { -10, -5, 0 }, true);
    Pilot pilot;
    const Field f = field();
    for (int i = 0; i < 300; i++) { pilot.to({ 0, 0, -10 }, 6, true); g.step(pilot.t + 2, pilot.pose(), f); }
    CHECK(last("| 2 25 30 12 90 20 |"));
    // For another place: none, and said.
    ScriptGame g2(pkg, VmLimits(), waits());
    g2.keep_log(true);
    g2.set_map(1, m, ar::MapPlace::kElsewhere, {}, true);
    ar::GameText say;
    g2.text(1.1, true, &say);
    CHECK(has(say.flash, "ANOTHER PLACE"));
    g2.set_map(2, { "arenas", nullptr }, ar::MapPlace::kHere, {}, false);
    CHECK(std::any_of(g2.log().begin(), g2.log().end(), [](const std::string& l) { return has(l, "print none"); }));
    g2.set_map(3, { "other", map }, ar::MapPlace::kHere, {}, false);   // (not one of its own: nothing)
    CHECK(!g2.stopped());
}

// A script in a process of its own: a map chosen while it is still being read is told of once it has been, once; the
// largest map there can be gets there whole; and the machines come up at the posts it was given.
static void apart() {
    const auto logged = [](const ScriptGame& g, const char* what) { return std::count_if(g.log().begin(), g.log().end(), [&](const std::string& l) { return has(l, what); }); };
    auto pkg = package(R"(
        local n = 0
        for i = 1, 5e6 do n += i end
        local mode = {}
        function mode.content_changed(id)
            local m, sum, points = content[id], 0, 0
            for _, p in m.patrol do for _, at in p.points do sum += at.x points += 1 end end
            print(string.format("changed %s: %s, %d ways, %d points, %.0f", id, m.name, #m.patrol, points, sum))
        end
        function mode.start() print("start") end
        return mode)", "2.0");
    std::string ways;
    int points = 0;
    double sum = 0;
    for (int i = 0; i < 100; i++) {
        ways += std::string(i ? "," : "") + R"({"item":"patrol","points":[)";
        for (int k = 0; k < 32; k++) { const int x = 20 + (i * 7 + k * 3) % 80; ways += std::string(k ? "," : "") + "[" + std::to_string(x) + ",30,9]"; sum += x; points++; }
        ways += "]}";
    }
    std::string text = map_text("", ways), why;
    const size_t name = text.find("Barn yard");
    text.replace(name, 9, "A \\\"B\\\" {<=");
    std::vector<ContentMap> decl = pkg->m.content;
    for (ContentItem& i : decl[0].items) i.most = 200;
    auto map = std::make_shared<MapFile>();
    CHECK(read_map(text, "test-maps", decl[0], map.get(), &why));
    if (!why.empty()) std::printf("  %s\n", why.c_str());
    ProgramRun run = waits();
    run.wait_load = false;
    run.box.answer_ms = 4;   // (as on the goggles: no picture waits for it to be read)
    ScriptGame g(pkg, VmLimits(), run);
    g.keep_log(true);
    g.set_map(0.1, { "arenas", map }, MapPlace::kHere, {}, false);
    const bool early = g.loading();   // (still being read, with the map there already)
    g.set_map(0.2, { "arenas", map }, MapPlace::kHere, {}, false);
    GameText said;
    for (int i = 0; i < 3000 && !g.stopped() && !logged(g, "print changed"); i++) { static_cast<const Game&>(g).text(0.3 + i * 0.01, true, &said); std::this_thread::sleep_for(std::chrono::milliseconds(2)); }
    char all[96];
    std::snprintf(all, sizeof(all), "%zu ways, %d points, %.0f", map->things.size(), points, sum);
    std::printf("  told of late: %s; %s\n", early ? "yes" : "no", all);
    CHECK(early && map->things.size() == 100 && logged(g, all) == 1 && logged(g, "print changed") == 1);
    if (g.stopped()) std::printf("  %s\n", g.vm().why_text().c_str());

    auto posts = package(R"(
        local mode, mob = {}, nil
        function mode.start()
            local one = assets.mesh({ vector.create(-1, 0, 0), vector.create(1, 0, 0), vector.create(0, 0, 2) }, { 1, 2, 3 })
            for _, t in content.arenas.turret do scene.add(one, { place = { at = t.pos }, target = true }) end
        end
        return mode)", "2.0");
    auto three = std::make_shared<MapFile>();
    CHECK(read_map(map_text("", R"({"item":"turret","x":20,"y":0,"z":10},{"item":"turret","x":0,"y":22,"z":10},{"item":"turret","x":-20,"y":3,"z":14})"), "test-maps", posts->m.content[0], three.get(), &why));
    ScriptGame p(posts, VmLimits(), waits());
    p.keep_log(true);
    p.set_map(0, { "arenas", three }, MapPlace::kHere, {}, true);
    Pilot q;
    const Field f = field();
    int up = 0, off = 0;
    for (int i = 0; i < 1500 && !p.stopped(); i++) {
        q.to({ 0, 0, -10 }, 6, true);
        q.spin = i * 0.03;
        p.step(q.t, q.pose(), f);
        Vec3 t[16];
        const int n = p.targets(t, 16);
        for (int k = 0; k < n; k++) {
            up++;
            if (std::hypot(t[k].x, t[k].y - 20) > 0.1 && std::hypot(t[k].x - 22, t[k].y) > 0.1 && std::hypot(t[k].x - 3, t[k].y + 20) > 0.1) off++;
        }
    }
    std::printf("  things at their places: %d of %d elsewhere\n", off, up);
    if (p.stopped()) std::printf("  %s\n", p.vm().why_text().c_str());
    CHECK(!p.stopped() && up > 100 && off == 0);
}

// What the pilot had chosen is there before the script has been read: it is told of it once, before its start, whether
// the quad takes off before that or after. (Lockdown fired by itself, and USER1 began it again, until its page was opened.)
static void chosen_early() {
    for (const bool off_early : { false, true }) {
        auto pkg = package(R"(
            local n = 0
            for i = 1, 5e6 do n += i end
            local mode, fire = {}, 0
            function mode.settings_changed() fire = settings.fire button.claim(fire == 1) print("told " .. fire) end
            function mode.start() print("start " .. fire) end
            return mode)", "2.0");
        armod::Manifest::Setting s;
        s.id = "fire";
        s.name = "Fire";
        s.kind = armod::Manifest::Setting::kChoice;
        s.choices = { "AUTO", "USER1" };
        pkg->m.settings.push_back(s);
        ProgramRun run = waits();
        run.wait_load = false;
        run.box.answer_ms = 4;
        ScriptGame g(pkg, VmLimits(), run);
        g.keep_log(true);
        g.set_option(0.1, "fire", 1);
        const bool early = g.loading();
        const auto at = [&](const char* what) { for (size_t i = 0; i < g.log().size(); i++) if (has(g.log()[i], what)) return (int)i; return -1; };
        const auto count = [&](const char* what) { return std::count_if(g.log().begin(), g.log().end(), [&](const std::string& l) { return has(l, what); }); };
        GameText said;
        Pilot q;
        const Field f = field();
        for (int i = 0; i < 3000 && !g.stopped() && at("print start") < 0; i++) {
            if (off_early || g.takes_trigger()) { q.to({ 0, 0, -10 }, 6, true); g.step(q.t, q.pose(), f); }
            else static_cast<const Game&>(g).text(0.3 + i * 0.01, true, &said);
            g.set_option(0.3 + i * 0.01, "fire", 1);
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        std::printf("  chosen while it was read (%s), off before that (%s): told at line %d, start at %d\n", early ? "yes" : "no", off_early ? "yes" : "no", at("print told 1"), at("print start 1"));
        CHECK(early && !g.stopped() && g.takes_trigger() && count("print told") == 1 && at("print told 1") >= 0 && at("print start 1") > at("print told 1"));
        if (g.stopped()) std::printf("  %s\n", g.vm().why_text().c_str());
    }
}

// The session: where the map's take-off is from this flight's is its to know, by the GPS.
static void session() {
    auto src = std::make_shared<ScriptSource>();
    src->pkg = package("local mode = {} function mode.start() local m = content.arenas hud.title(m and string.format('AT %.0f %.0f %.0f', m.turret[1].pos.x, m.turret[1].pos.y, m.turret[1].pos.z) or 'NO MAP') end return mode");
    auto map = std::make_shared<MapFile>();
    std::string why;
    CHECK(read_map(map_text(kStart, kThings), "test-maps", src->pkg->m.content[0], map.get(), &why));
    const auto title = [&](double lat, bool other_in_the_air) {
        Session s;
        SessionConfig c;
        c.lens = Lens::fisheye_hfov(1920, 1080, 150);
        s.configure(c);
        Extras x;
        x.game = GameId::kMod;
        x.mod = src;
        x.maps = { { "arenas", map, true, map->lat, map->lon } };
        Geo geo;
        geo.set_origin(lat, 20);
        Pilot q;
        std::string said;
        for (int i = 0; i < 4000; i++) {
            // (round and round: which way north is comes from the way flown, and the game after that)
            if (i < 600) q.to({}, 1, true);
            else if (-q.p.z < 9) q.to({ 0, 0, -10 }, 5);
            else q.to({ 30 * std::cos(q.t * 0.3), 30 * std::sin(q.t * 0.3), -10 }, 8);
            s.gyro(q.t, q.pose().q);
            if (i % 20 == 0) s.fc_attitude(q.t + 0.03, 0, 0, 0);
            if (i % 10 == 0) { double la, lo; geo.to_latlon(q.p, &la, &lo); s.gps(q.t + 0.08, la, lo, 2, 14, 0, 0); }
            if (i % 15 == 0) s.height(q.t + 0.03, -q.p.z, -q.v.z);
            if (i == 500) s.set_armed(q.t, true);
            if (other_in_the_air && i > 700) x.maps.clear();   // (not taken before it is down again)
            s.set_extras(x);
            static Scene scene;
            s.frame(q.t, &scene);
        }
        GameText t;
        if (s.games().game()) s.games().game()->text(q.t, true, &t);
        return std::string(t.title);
    };
    std::printf("  %s / %s\n", title(10.0001, false).c_str(), title(10.1, false).c_str());
    CHECK(title(10.0001, false) == "AT 30 29 12" && title(10.0, true) == "AT 30 40 12" && title(10.1, false) == "NO MAP");
}

// Two games that came with the goggles, on a map: every gate and machine comes up where the pilot put it.
static void games() {
    const auto fly = [](const char* id, const char* text, const std::vector<Vec3>& at, double radius) {
        auto pkg = builtin(id);
        CHECK(pkg->m.content.size() == 1);
        auto map = std::make_shared<MapFile>();
        std::string why;
        if (!read_map(text, id, pkg->m.content[0], map.get(), &why)) { std::printf("  %s: %s\n", id, why.c_str()); fails++; return; }
        ScriptGame g(pkg, VmLimits(), waits());
        g.keep_log(true);
        g.set_map(0, { pkg->m.content[0].id, map }, MapPlace::kHere, {}, true);
        Field f = field(radius);
        Pilot q;
        std::set<int> seen;
        int off = 0, up = 0;
        double far = 0;
        const double sway = std::strcmp(id, "popup-gates") ? 1.0 : 0.1;   // (a machine hovers about its post; a gate stands)
        for (int i = 0; i < 12000; i++) {
            Vec3 t[16];
            const int n = g.targets(t, 16);
            const bool gates = !std::strcmp(id, "popup-gates");
            q.to(gates && n ? t[0] + (t[0] - q.p) * (3 / std::max(1.0, norm(t[0] - q.p))) : Vec3{ 0, 0, -10 }, 9, !gates);
            if (!gates) q.spin = i * 0.03;
            g.step(q.t, q.pose(), f);
            for (int k = 0; k < n; k++) {
                int near = -1;
                double least = 1e9;
                for (size_t j = 0; j < at.size(); j++) { const double d = std::hypot(at[j].x - t[k].x, at[j].y - t[k].y); least = std::min(least, d); if (d < sway) near = (int)j; }
                far = std::max(far, least);
                up++;
                if (near < 0) off++; else seen.insert(near);
            }
        }
        CHECK(!g.stopped());
        if (g.stopped()) std::printf("  %s: %s\n", id, g.vm().why_text().c_str());
        std::printf("  %s: %d of %zu places used, %d of %d elsewhere, %.1f m at the most\n", id, (int)seen.size(), at.size(), off, up, far);
        CHECK(up > 1000 && off == 0 && seen.size() >= 3);
    };
    // (east, north in the file; north, east here. The last gate is out of the field: it is passed over)
    fly("popup-gates", R"({"format":1,"mod":"popup-gates","content":"fields","name":"A","things":[{"item":"gate","x":40,"y":0,"z":8,"facing":90,"size":6},
        {"item":"gate","x":0,"y":45,"z":10,"facing":0,"size":6},{"item":"gate","x":-40,"y":-10,"z":12,"facing":270,"size":8},{"item":"gate","x":300,"y":0,"z":12,"facing":0,"size":8}]})",
        { { 0, 40, 0 }, { 45, 0, 0 }, { -10, -40, 0 } }, 120);
    fly("lockdown", R"({"format":1,"mod":"lockdown","content":"arenas","name":"B","things":[{"item":"post","x":20,"y":0,"z":10},{"item":"post","x":0,"y":22,"z":10},
        {"item":"post","x":-20,"y":3,"z":14},{"item":"post","x":4,"y":-24,"z":10},{"item":"post","x":16,"y":17,"z":10}]})",
        { { 0, 20, 0 }, { 22, 0, 0 }, { 3, -20, 0 }, { -24, 4, 0 }, { 17, 16, 0 } }, 120);
}

int main() {
    char tmp[] = "/tmp/ar_maps_XXXXXX";
    const std::string root = mkdtemp(tmp);
    reading();
    page(root);
    script("2.0");
    apart();
    chosen_early();
    session();
    games();
    fs::remove_all(root);
    std::printf(fails ? "%d FAILED\n" : "ok\n", fails);
    return fails != 0;
}
