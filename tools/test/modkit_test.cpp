// fpvOS ModKit: the kinds of mod (armod/mod_kinds), what an older fpvOS left behind taken over, and the
// goggles' page of them for the Companion (hud/ar_mods_page).
//
//   modkit_test            every part
//   modkit_test kinds      one of: kinds, library, carry, page, update
//   modkit_test --text     the page's list as the goggles send it, with made-up mods on (the Companion's test reads it)
//
// Everything in it is made up: no flight, no place, nobody's name.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

#include "armod/library.hpp"
#include "armod/mod_kinds.hpp"
#include "armod/package.hpp"
#include "armod/sha256.hpp"
#include "armod/unzip.hpp"
#include "hud/ar_mods_page.hpp"
#include "ui/model.hpp"

namespace fs = std::filesystem;

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static std::string slurp(const std::string& f) { std::ifstream in(f, std::ios::binary); return std::string((std::istreambuf_iterator<char>(in)), {}); }
static void write(const std::string& f, const std::string& s) { fs::create_directories(fs::path(f).parent_path()); std::ofstream(f, std::ios::binary) << s; }
static bool has(const std::string& s, const std::string& what) { return s.find(what) != std::string::npos; }

// A zip with its files stored as they are.
static void p16(std::string& s, uint32_t v) { s += (char)(v & 255); s += (char)(v >> 8 & 255); }
static void p32(std::string& s, uint32_t v) { p16(s, v & 0xFFFF); p16(s, v >> 16); }
static std::string zip_of(const std::vector<std::pair<std::string, std::string>>& files) {
    std::string z, dir;
    for (const auto& [name, data] : files) {
        const uint32_t crc = armod::crc32((const uint8_t*)data.data(), data.size()), at = (uint32_t)z.size();
        p32(z, 0x04034b50); p16(z, 20); p16(z, 0); p16(z, 0); p32(z, 0); p32(z, crc); p32(z, (uint32_t)data.size()); p32(z, (uint32_t)data.size());
        p16(z, (uint32_t)name.size()); p16(z, 0);
        z += name + data;
        p32(dir, 0x02014b50); p16(dir, 3 << 8 | 20); p16(dir, 20); p16(dir, 0); p16(dir, 0); p32(dir, 0); p32(dir, crc);
        p32(dir, (uint32_t)data.size()); p32(dir, (uint32_t)data.size()); p16(dir, (uint32_t)name.size()); p16(dir, 0); p16(dir, 0); p16(dir, 0); p16(dir, 0);
        p32(dir, 0); p32(dir, at);
        dir += name;
    }
    const uint32_t at = (uint32_t)z.size();
    z += dir;
    p32(z, 0x06054b50); p16(z, 0); p16(z, 0); p16(z, (uint32_t)files.size()); p16(z, (uint32_t)files.size()); p32(z, (uint32_t)dir.size()); p32(z, at); p16(z, 0);
    return z;
}

static std::string base64(const std::string& in) {
    static const char* k = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (size_t i = 0; i < in.size(); i += 3) {
        const uint32_t n = (uint8_t)in[i] << 16 | (i + 1 < in.size() ? (uint8_t)in[i + 1] << 8 : 0) | (i + 2 < in.size() ? (uint8_t)in[i + 2] : 0);
        out += k[n >> 18];
        out += k[n >> 12 & 63];
        out += i + 1 < in.size() ? k[n >> 6 & 63] : '=';
        out += i + 2 < in.size() ? k[n & 63] : '=';
        if (out.size() % 77 == 76) out += '\n';
    }
    return out;
}

// mod.json: what every mod has, then `more` (an AR game's own keys, or none). kind "": none said.
static std::string shared(const std::string& kind, const std::string& id, const std::string& more = "", const std::string& version = "1.0.0",
                          const std::string& devices = "\"soc:pc\"") {
    return "{\"format\":1," + (kind.empty() ? std::string() : "\"kind\":\"" + kind + "\",") + "\"id\":\"" + id + "\",\"name\":\"" +
           (kind == "theme" ? "NIGHT GLASS" : "HOVER TEST") + "\",\"version\":\"" + version + "\",\"author\":\"Nobody\",\"licence\":\"MIT\",\"devices\":[" + devices + "]" + more + "}";
}
static const char* kGame = ",\"engine\":\"luau\",\"api\":\"2.0\",\"plays\":[\"gps\"]";
static const char* kScript = "local mode = {}\nfunction mode.show() hud.title('HOVER') end\nreturn mode\n";
static std::string game(const std::string& kind, const std::string& id, const std::string& version = "1.0.0") { return shared(kind, id, kGame, version); }

static std::string scratch() {
    char tmp[] = "/tmp/modkit_XXXXXX";
    return mkdtemp(tmp);
}

// ---- "kind" in mod.json: what is read for each, and what is said of one this fpvOS does not use
static void kinds() {
    using armod::Manifest;
    auto read = [](const std::string& json, Manifest* m, std::vector<std::string>* notes, std::string* why) { return armod::read_manifest(json, m, notes, why); };
    Manifest m;
    std::vector<std::string> notes;
    std::string why;
    auto noted = [&](const char* what) {
        for (const std::string& n : notes)
            if (has(n, what)) return true;
        return false;
    };

    // An AR game by its word: nothing to say about it.
    CHECK(read(game("ar-game", "hover-test"), &m, &notes, &why) && m.kind == "ar-game" && m.engine == "luau" && m.licence == "MIT" && notes.empty());
    CHECK(armod::runs_here(m, &why) && armod::kind_refusal(m).empty());
    // The older word, and none: the same game, and the checker says which word to write.
    notes.clear();
    CHECK(read(game("mode", "hover-test"), &m, &notes, &why) && m.kind == "ar-game" && armod::runs_here(m, &why) && noted("older word") && noted("\"ar-game\""));
    notes.clear();
    CHECK(read(game("", "hover-test"), &m, &notes, &why) && m.kind == "ar-game" && armod::runs_here(m, &why) && noted("\"kind\" is missing"));
    // What every kind must have is asked of every kind.
    CHECK(!read("{\"format\":1,\"kind\":\"theme\",\"id\":\"night-glass\",\"name\":\"NIGHT GLASS\",\"version\":\"1.0.0\"}", &m, nullptr, &why) && has(why, "\"devices\" is missing"));
    CHECK(!read("{\"format\":1,\"kind\":\"theme\",\"name\":\"NIGHT GLASS\",\"version\":\"1.0.0\",\"devices\":[\"soc:pc\"]}", &m, nullptr, &why) && has(why, "\"id\" is missing"));
    CHECK(!read(shared("theme", "night-glass", "", "one"), &m, nullptr, &why) && has(why, "\"version\""));

    // A theme: known by name, read as far as what is shared, and not used yet - in plain words, not as a mistake.
    notes.clear();
    CHECK(read(shared("theme", "night-glass", ",\"accent\":\"#40c0ff\""), &m, &notes, &why) && m.kind == "theme" && m.id == "night-glass" && m.name == "NIGHT GLASS" &&
          m.version == "1.0.0" && m.author == "Nobody" && m.engine.empty() && notes.empty());
    why.clear();
    CHECK(!armod::runs_here(m, &why) && why == "THEMES COME WITH A LATER fpvOS");
    CHECK(armod::kind_refusal(m) == "this is a theme: this fpvOS does not take themes yet");
    // A theme runs no code: neither a key that asks for an engine, nor a script in its folder.
    CHECK(!read(shared("theme", "night-glass", ",\"engine\":\"luau\""), &m, nullptr, &why) && has(why, "a theme runs no code"));
    {
        armod::Package p;
        CHECK(!armod::make_package({ { "mod.json", shared("theme", "night-glass") }, { "main.luau", kScript } }, armod::PackageLimits(), &p, &why) &&
              has(why, "a theme runs no code") && has(why, "main.luau"));
        CHECK(!armod::make_package({ { "mod.json", shared("theme", "night-glass") }, { "extra/tick.luau", "return 1\n" } }, armod::PackageLimits(), &p, &why) &&
              has(why, "extra/tick.luau"));
        CHECK(armod::make_package({ { "mod.json", shared("theme", "night-glass") }, { "index.html", "<p>made up</p>" } }, armod::PackageLimits(), &p, &why) && p.m.kind == "theme");
        // An AR game still needs its script.
        CHECK(!armod::make_package({ { "mod.json", game("ar-game", "hover-test") } }, armod::PackageLimits(), &p, &why) && has(why, "no main.luau"));
    }

    // A kind this fpvOS has never heard of (a later one's): read, named, not used; the receivers it lists
    // and its own keys are not judged.
    notes.clear();
    CHECK(read(shared("sound-pack", "soft-beeps", ",\"sounds\":{\"lap\":\"lap.wav\"}", "2.1.0", "\"soc:pc\",\"some-later-goggles\""), &m, &notes, &why) &&
          m.kind == "sound-pack" && m.id == "soft-beeps" && m.version == "2.1.0" && notes.empty());
    why.clear();
    CHECK(!armod::runs_here(m, &why) && why == "NEEDS A NEWER fpvOS");
    CHECK(has(armod::kind_refusal(m), "of the kind \"sound-pack\"") && has(armod::kind_refusal(m), "it knows: ar-game") && has(armod::kind_refusal(m), "newer fpvOS"));
    // But an AR game that names a receiver nobody knows is a mistake, as before.
    CHECK(!read(shared("ar-game", "hover-test", kGame, "1.0.0", "\"some-later-goggles\""), &m, nullptr, &why) && has(why, "no receiver we know"));
    // "kind" is one plain word.
    CHECK(!read(shared("Sound Pack", "soft-beeps"), &m, nullptr, &why) && has(why, "\"kind\" must be a word"));
    CHECK(!read("{\"format\":1,\"kind\":7,\"id\":\"soft-beeps\"}", &m, nullptr, &why) && has(why, "\"kind\""));

    // A mod's mark, which the Companion works out too, to tell "the goggles have exactly this" (its test has the same figure).
    {
        armod::Package p;
        p.files = { { "mod.json", "{}" }, { "main.luau", "x" } };
        CHECK(p.mark() == "a92ccf11");
    }
    // The kinds there are: one that is used here, one that is to come; each by its word and its older one.
    CHECK(armod::mod_kind("ar-game") && armod::mod_kind("ar-game")->here && armod::mod_kind("mode") == armod::mod_kind("ar-game"));
    CHECK(armod::mod_kind("theme") && !armod::mod_kind("theme")->here && !armod::mod_kind("sound-pack") && !armod::mod_kind(""));
    std::printf("kinds: %s\n", fails ? "FAILED" : "ok");
}

// ---- the list: every kind in one folder, each told apart; only a game is a game
static void library() {
    const std::string root = scratch(), dir = root + "/mods";
    write(dir + "/hover-test/mod.json", game("ar-game", "hover-test"));
    write(dir + "/hover-test/main.luau", kScript);
    write(dir + "/night-glass/mod.json", shared("theme", "night-glass"));
    write(dir + "/night-glass/index.html", "<p>made up</p>");
    write(dir + "/soft-beeps/mod.json", shared("sound-pack", "soft-beeps"));
    write(dir + "/notes.txt", "not a mod");
    armod::Library l;
    l.load_builtin();
    l.scan(dir);
    const armod::Mod *g = l.find("hover-test"), *t = l.find("night-glass"), *s = l.find("soft-beeps");
    CHECK(g && g->ok() && g->game() && g->kind == "ar-game" && l.source(armod::Library::kModSlot, "hover-test"));
    CHECK(t && !t->ok() && !t->game() && t->kind == "theme" && t->problem == "THEMES COME WITH A LATER fpvOS" && has(t->detail, "this is a theme") &&
          !l.source(armod::Library::kModSlot, "night-glass"));
    CHECK(s && !s->ok() && !s->game() && s->kind == "sound-pack" && s->problem == "NEEDS A NEWER fpvOS" && !l.source(armod::Library::kModSlot, "soft-beeps"));
    CHECK(l.installed().size() == 4);   // (and the file that is no mod: listed, with why)
    int unread = 0;
    for (const armod::Mod* m : l.installed())
        if (!m->pkg) { unread++; CHECK(m->kind.empty() && m->problem == "CANNOT BE READ" && !m->game()); }
    CHECK(unread == 1);
    // The games that came with the goggles are AR games, every one.
    int own = 0;
    for (const armod::Mod& m : l.mods())
        if (m.pkg && m.pkg->builtin) { own++; CHECK(m.game() && m.ok()); }
    CHECK(own == 9);
    fs::remove_all(root);
    std::printf("library: %s\n", fails ? "FAILED" : "ok");
}

// ---- what an older fpvOS kept (ar-mods on the card, ar_mods in the goggles): taken over by itself
static void carry() {
    const std::string root = scratch(), before = root + "/card/ar-mods", now = root + "/card/fpvos/mods";
    // As the first mod kit wrote them: "kind": "mode", or none; a folder and a zip.
    write(before + "/ten-rings/mod.json", game("mode", "ten-rings"));
    write(before + "/ten-rings/main.luau", kScript);
    write(before + "/slow-loop.zip", zip_of({ { "mod.json", game("", "slow-loop", "1.2.0") }, { "main.luau", kScript } }));
    write(before + "/.DS_Store", "x");
    CHECK(armod::adopt_mods(before, now) == 2);
    CHECK(fs::exists(now + "/ten-rings/main.luau") && fs::exists(now + "/slow-loop.zip") && !fs::exists(before + "/ten-rings") && !fs::exists(before + "/slow-loop.zip"));
    {
        armod::Library l;
        l.scan(now);
        const armod::Mod *a = l.find("ten-rings"), *b = l.find("slow-loop");
        CHECK(a && a->ok() && a->game() && b && b->ok() && b->game() && b->pkg->m.version == "1.2.0" && l.installed().size() == 2);
    }
    // Nothing to take a second time; a folder that is not there is nothing either.
    CHECK(armod::adopt_mods(before, now) == 0 && armod::adopt_mods(root + "/none", now) == 0 && armod::adopt_mods(now, now) == 0);

    // One of that name is in the new place already: the old one is left as it is, and is not read twice.
    const std::string b2 = root + "/card2/ar-mods", n2 = root + "/card2/fpvos/mods";
    write(b2 + "/ten-rings/mod.json", game("mode", "ten-rings", "1.0.0"));
    write(b2 + "/ten-rings/main.luau", kScript);
    write(b2 + "/old-only/mod.json", game("mode", "old-only"));
    write(b2 + "/old-only/main.luau", kScript);
    write(n2 + "/ten-rings/mod.json", game("ar-game", "ten-rings", "1.1.0"));
    write(n2 + "/ten-rings/main.luau", kScript);
    CHECK(armod::adopt_mods(b2, n2) == 1 && fs::exists(b2 + "/ten-rings/mod.json") && fs::exists(n2 + "/old-only/mod.json"));
    CHECK(has(slurp(n2 + "/ten-rings/mod.json"), "1.1.0"));
    {
        armod::Library l;
        l.scan(n2);
        l.scan(b2, armod::VmLimits(), true);
        CHECK(l.installed().size() == 2 && l.find("ten-rings") && l.find("ten-rings")->ok() && l.find("ten-rings")->pkg->m.version == "1.1.0");
    }
    // While the card cannot be written, what is still in the old place is read from there.
    {
        const std::string b3 = root + "/card3/ar-mods";
        write(b3 + "/ten-rings/mod.json", game("mode", "ten-rings"));
        write(b3 + "/ten-rings/main.luau", kScript);
        armod::Library l;
        l.scan(root + "/card3/fpvos/mods");
        l.scan(b3, armod::VmLimits(), true);
        CHECK(l.installed().size() == 1 && l.find("ten-rings") && l.find("ten-rings")->ok());
    }

    // Where a mod was got from is kept beside it, goes with it from the goggles' memory to the card, and is
    // nothing when it is not as the Companion writes it.
    const std::string own = root + "/own", card = root + "/card4/fpvos/mods";
    write(own + "/slow-loop.zip", zip_of({ { "mod.json", game("ar-game", "slow-loop") }, { "main.luau", kScript } }));
    armod::write_from(own + "/slow-loop.zip", "github:example-pilot/slow-loop@0123456789abcdef0123456789abcdef01234567 v1.0.0");
    CHECK(armod::read_from(own + "/slow-loop.zip") == "github:example-pilot/slow-loop@0123456789abcdef0123456789abcdef01234567 v1.0.0");
    {
        armod::Library l;
        l.scan(own);
        CHECK(l.installed().size() == 1 && has(l.find("slow-loop")->from, "example-pilot/slow-loop@0123"));   // (the note beside it is no mod)
    }
    CHECK(armod::move_mods(own, card) == 1 && armod::read_from(card + "/slow-loop.zip") == "github:example-pilot/slow-loop@0123456789abcdef0123456789abcdef01234567 v1.0.0" &&
          armod::read_from(own + "/slow-loop.zip").empty() && !fs::exists(own + "/.slow-loop.zip.from"));
    write(card + "/.slow-loop.zip.from", "github:x/y@1 <script>\n");
    CHECK(armod::read_from(card + "/slow-loop.zip").empty());
    armod::write_from(card + "/slow-loop.zip", "");
    CHECK(!fs::exists(card + "/.slow-loop.zip.from") && armod::read_from(root + "/none.zip").empty());
    fs::remove_all(root);
    std::printf("carry: %s\n", fails ? "FAILED" : "ok");
}

// ---- the Companion's page: kinds, where a mod is from, and what is refused in plain words
static void page(bool text_only) {
    const std::string root = scratch(), dir = root + "/mods", rc = root + "/rc", card = root + "/card/fpvos/mods";
    write(root + "/conf", "");
    Settings s;
    s.load(root + "/conf");
    std::shared_ptr<const armod::Library> lib;
    auto read = [&] {
        auto l = std::make_shared<armod::Library>();
        l->load_builtin();
        l->scan(card);
        l->scan(dir);
        lib = l;
    };
    read();
    ArModsPage pg(dir);
    std::string why_not, now;
    pg.card = [&] { return card; };
    pg.busy = [&] { return why_not; };
    pg.mods = [&] { return lib; };
    pg.chosen = [&] { return now; };
    pg.changed = [&] { read(); };
    pg.choose = [&](const std::string& id) {
        if (!id.empty() && !lib->source(armod::Library::kModSlot, id)) return false;
        now = id;
        return true;
    };
    kestrel_ui::remote_config::Watcher w(s, rc);
    w.add_files(&pg);
    w.publish(kestrel_ui::UiPreferences());
    uint64_t at = 1000000;
    auto ask = [&](const std::string& req) {
        unlink((rc + "/result").c_str());
        write(rc + "/set", req);
        at += 300000;
        w.poll(at);
        return slurp(rc + "/result");
    };
    auto list = [&] {
        std::string all;
        for (int part = 1, of = 1; part <= of; part++) {
            if (ask("show: mods " + std::to_string(part) + "\n") != "ok\n") return std::string("?");
            const std::string cur = slurp(rc + "/current"), head = "format: 1\npage: mods " + std::to_string(part) + " ";
            of = std::atoi(cur.c_str() + head.size());
            all += cur.substr(cur.find('\n', head.size()) + 1);
        }
        return all;
    };
    // As the Companion sends one: begin, its parts, where it is from if that is known, install.
    auto send = [&](const std::string& zip, const std::string& from = "") {
        char head[64];
        std::snprintf(head, sizeof(head), "mods: begin %zu %08x\n", zip.size(), armod::crc32((const uint8_t*)zip.data(), zip.size()));
        std::string said = ask(head);
        if (said != "ok\n") return said;
        int n = 0;
        for (size_t i = 0; i < zip.size(); i += 2700) {
            said = ask("mods: part " + std::to_string(++n) + "\n" + base64(zip.substr(i, 2700)) + "\n");
            if (said != "ok\n") return said;
        }
        if (!from.empty() && (said = ask("mods: from " + from + "\n")) != "ok\n") return said;
        return ask("mods: install\n");
    };
    const std::string commit = "0123456789abcdef0123456789abcdef01234567", commit2 = "89abcdef0123456789abcdef0123456789abcdef";
    const std::string hover = zip_of({ { "mod.json", game("ar-game", "hover-test") }, { "main.luau", kScript } });

    if (text_only) {
        CHECK(send(hover, "github:example-pilot/hover-test@" + commit + " v1.0.0") == "ok\n");
        CHECK(send(zip_of({ { "mod.json", game("mode", "slow-loop", "0.3.0") }, { "main.luau", kScript } })) == "ok\n");
        {   // one from a release: its tag and its zip's SHA-256
            const std::string rel = zip_of({ { "mod.json", game("ar-game", "ring-release", "1.2.0") }, { "main.luau", kScript } });
            CHECK(send(rel, "github:example-pilot/ring-release@v1.2.0 sha256:" + armod::sha256_hex(rel)) == "ok\n");
        }
        write(card + "/night-glass/mod.json", shared("theme", "night-glass"));
        write(card + "/soft-beeps/mod.json", shared("sound-pack", "soft-beeps", "", "2.1.0"));
        read();
        CHECK(ask("mods: choose hover-test\n") == "ok\n");
        std::fputs(list().c_str(), stdout);
        fs::remove_all(root);
        return;
    }

    // The kinds these goggles take, and the one to come, with the headings a page puts over them.
    std::string l = list();
    CHECK(has(l, "takes.ar-game: AR games\n") && has(l, "later.theme: Themes\n") && !has(l, "takes.theme") && !has(l, "of.") && !has(l, "from."));

    // An AR game from a repository: its kind and where it is from are in the list, as it was said.
    CHECK(send(hover, "github:example-pilot/hover-test@" + commit + " v1.0.0") == "ok\n");
    l = list();
    CHECK(has(l, "mod.hover-test: 1.0.0 ") && has(l, "of.hover-test: ar-game\n") && has(l, "from.hover-test: github:example-pilot/hover-test@" + commit + " v1.0.0\n") &&
          has(l, "at.hover-test: card\n"));
    CHECK(fs::exists(card + "/hover-test.zip") && fs::exists(card + "/.hover-test.zip.from"));
    // A newer one from there, by its commit alone (a branch's): the place is the new one.
    CHECK(send(zip_of({ { "mod.json", game("ar-game", "hover-test", "1.1.0") }, { "main.luau", kScript } }), "github:example-pilot/hover-test@" + commit2) == "ok\n");
    l = list();
    CHECK(has(l, "mod.hover-test: 1.1.0 ") && has(l, "from.hover-test: github:example-pilot/hover-test@" + commit2 + "\n") && !has(l, commit));
    // Then the same mod from a zip: where the one before came from is no longer true of it, and is gone.
    CHECK(send(hover) == "ok\n");
    l = list();
    CHECK(has(l, "mod.hover-test: 1.0.0 ") && !has(l, "from.hover-test") && !fs::exists(card + "/.hover-test.zip.from"));
    // "from" is taken only as the Companion writes it, and only for a zip that is on its way.
    CHECK(has(ask("mods: from github:example-pilot/hover-test@" + commit + "\n"), "error: the goggles do not know that request"));
    {
        char head[64];
        std::snprintf(head, sizeof(head), "mods: begin %zu %08x\n", hover.size(), armod::crc32((const uint8_t*)hover.data(), hover.size()));
        CHECK(ask(head) == "ok\n" && ask("mods: part 1\n" + base64(hover) + "\n") == "ok\n");
        CHECK(has(ask("mods: from https://example.org/x.zip\n"), "error: ") && has(ask("mods: from github:a/b@1;rm\n"), "error: ") &&
              has(ask("mods: from github:" + std::string(170, 'a') + "\n"), "error: "));
        CHECK(ask("mods: install\n") == "ok\n" && !has(list(), "from.hover-test"));
    }

    // A theme: refused in plain words, nothing written, and nothing of the game there is disturbed.
    const std::string theme = zip_of({ { "mod.json", shared("theme", "night-glass") }, { "index.html", "<p>made up</p>" } });
    CHECK(has(send(theme), "error: this is a theme: this fpvOS does not take themes yet"));
    l = list();
    CHECK(has(l, "last: this is a theme: this fpvOS does not take themes yet\n") && !has(l, "night-glass") && !fs::exists(card + "/night-glass.zip") && has(l, "mod.hover-test: "));
    // A theme with a script in it: said to be that.
    CHECK(has(send(zip_of({ { "mod.json", shared("theme", "night-glass") }, { "main.luau", kScript } })), "error: a theme runs no code"));
    // A kind from a later fpvOS: its own word is said back.
    CHECK(has(send(zip_of({ { "mod.json", shared("sound-pack", "soft-beeps") }, { "lap.wav", "RIFF" } })), "error: this is a mod of the kind \"sound-pack\""));
    CHECK(has(list(), "which this fpvOS does not know (it knows: ar-game): it may need a newer fpvOS") && !fs::exists(card + "/soft-beeps.zip"));

    // Ones of other kinds copied to the card by hand: listed with their kind and why, and they can be taken off.
    write(card + "/night-glass/mod.json", shared("theme", "night-glass"));
    write(card + "/soft-beeps/mod.json", shared("sound-pack", "soft-beeps", "", "2.1.0"));
    read();
    l = list();
    CHECK(has(l, "of.night-glass: theme\n") && has(l, "why.night-glass: THEMES COME WITH A LATER fpvOS\n") && has(l, "name.night-glass: NIGHT GLASS\n"));
    CHECK(has(l, "of.soft-beeps: sound-pack\n") && has(l, "why.soft-beeps: NEEDS A NEWER fpvOS\n") && has(l, "mod.soft-beeps: 2.1.0 "));
    CHECK(has(ask("mods: choose night-glass\n"), "error: ") && now.empty());   // (a theme is no game to play)
    {
        const size_t a = l.find("mod.night-glass: 1.0.0 ");
        const std::string mark = a == std::string::npos ? "" : l.substr(a + 23, 8);
        CHECK(ask("mods: delete night-glass " + mark + "\n") == "ok\n" && !fs::exists(card + "/night-glass") && !has(list(), "night-glass"));
    }
    // Taking a mod off takes the note of where it was from with it.
    CHECK(send(hover, "github:example-pilot/hover-test@" + commit + " main") == "ok\n" && fs::exists(card + "/.hover-test.zip.from"));
    {
        l = list();
        const size_t a = l.find("mod.hover-test: 1.0.0 ");
        CHECK(a != std::string::npos && ask("mods: delete hover-test " + l.substr(a + 22, 8) + "\n") == "ok\n");
        CHECK(!fs::exists(card + "/hover-test.zip") && !fs::exists(card + "/.hover-test.zip.from"));
    }

    // A receiver without AR knows of AR games and takes none.
    for (const armod::Device& d : armod::kDevices)
        if (!d.ar) { pg.device = &d; break; }
    l = list();
    CHECK(has(l, "later.ar-game: AR games\n") && !has(l, "takes.ar-game") && has(l, "later.theme: Themes\n"));
    CHECK(has(send(hover), "error: this is an AR game: this receiver has no AR"));
    fs::remove_all(root);
    std::printf("page: %s\n", fails ? "FAILED" : "ok");
}

// ---- an update of a game that came with the goggles: in its place, only from its own repository and only by the Companion
static void update() {
    const std::string root = scratch(), dir = root + "/card", list = root + "/own/.programs";
    fs::create_directories(root + "/own");
    const std::string id = "popup-gates", home = "github:gehee/fpvOS_mod_ar_popup_gates@v";
    CHECK(armod::home_repo(id) == "gehee/fpvOS_mod_ar_popup_gates" && armod::home_repo("ar-gates") == "gehee/fpvOS_mod_ar_gates");
    CHECK(armod::version_order("1.10.0", "1.9.9") > 0 && armod::version_order("1.0.0", "1.0.0") == 0 && armod::version_order("0.9.9", "1.0.0") < 0);
    const std::string zip = zip_of({ { "mod.json", game("ar-game", id, "9.1.0") }, { "main.luau", kScript } }), file = dir + "/" + id + ".zip", sum = armod::sha256_hex(zip);
    const std::string from = home + "9.1.0 sha256:" + sum;
    CHECK(armod::from_home(id, from) && armod::from_home(id, "github:Gehee/FPVOS_mod_ar_popup_gates@v9.1.0 sha256:" + sum));
    CHECK(!armod::from_home("snake", from) && !armod::from_home(id, "github:somebody/fpvOS_mod_ar_popup_gates@v9.1.0 sha256:" + sum));
    CHECK(!armod::from_home(id, "github:gehee/fpvOS_mod_ar_popup_gates_@v9.1.0 sha256:" + sum) && !armod::from_home(id, "") &&
          !armod::from_home(id, "github:gehee/fpvOS_mod_ar_popup_gates@0123456789abcdef0123456789abcdef01234567 v9.1.0"));
    armod::Library l;
    auto read = [&] { l = armod::Library(); l.load_builtin(); l.read_programs(list); l.scan(dir); };
    read();
    const int slot = l.came(id)->slot;
    const std::string came = l.came(id)->pkg->m.version;
    const size_t place = size_t(l.came(id) - l.mods().data()), n = l.mods().size();
    auto plays = [&](const std::string& version) {
        const armod::Mod* m = l.slot(slot);
        return m && m->id == id && m->ok() && m->pkg->m.version == version && l.source(slot, "") == m->source && m->source && l.find(id) == m && size_t(m - l.mods().data()) == place;
    };
    CHECK(plays(came) && l.removable().empty() && !l.put_on(id));
    // On the card by hand: somebody's mod under that id, whatever it says of itself. The game that came is played.
    write(file, zip);
    read();
    CHECK(plays(came) && l.installed().size() == 1 && l.installed()[0]->problem == "THE SAME AS ANOTHER" && l.put_on(id) && !l.put_on(id)->source);
    // With the repository's name beside it, but not in the goggles' own list: still the one that came; and no card of its own.
    armod::write_from(file, from);
    read();
    CHECK(plays(came) && l.installed().empty() && l.removable().size() == 1 && l.put_on(id)->problem == "PUT IT ON WITH THE COMPANION" && l.put_on(id)->included == came && !l.put_on(id)->source);
    // Put on by the Companion: in its place, and one of the goggles' own.
    CHECK(armod::allow_program(list, id, sum));
    read();
    CHECK(plays("9.1.0") && l.mods().size() == n && l.slot(slot)->included == came && l.slot(slot)->pkg->builtin && l.installed().empty() && l.removable().size() == 1);
    CHECK(!l.source(armod::Library::kModSlot, id));
    // A copy of it under another name: the first one is played.
    write(dir + "/zz.zip", zip);
    armod::write_from(dir + "/zz.zip", from);
    read();
    CHECK(plays("9.1.0") && l.removable().size() == 2 && l.mods().back().problem == "THE SAME AS ANOTHER");
    fs::remove(dir + "/zz.zip");
    // Listed, but its file is another one now: the one that came.
    write(file, zip_of({ { "mod.json", game("ar-game", id, "9.2.0") }, { "main.luau", kScript } }));
    read();
    CHECK(plays(came) && l.put_on(id)->problem == "PUT IT ON WITH THE COMPANION");
    // An fpvOS that came with as new a one, or a newer: that is played.
    for (const std::string& v : { came, std::string("0.9.0") }) {
        const std::string old = zip_of({ { "mod.json", game("ar-game", id, v) }, { "main.luau", kScript } });
        write(file, old);
        CHECK(armod::allow_program(list, id, armod::sha256_hex(old)));
        read();
        CHECK(plays(came) && l.put_on(id)->problem == "NOT NEEDED ANY MORE");
    }
    // One that cannot be read, or needs a newer fpvOS: the same.
    write(file, "no zip");
    read();
    CHECK(plays(came));
    std::string later = game("ar-game", id, "9.3.0");
    const size_t api = later.find("\"api\":\"");
    if (api != std::string::npos) {
        later.replace(api + 7, later.find('"', api + 7) - api - 7, "1.99");
        const std::string z = zip_of({ { "mod.json", later }, { "main.luau", kScript } });
        write(file, z);
        CHECK(armod::allow_program(list, id, armod::sha256_hex(z)));
        read();
        CHECK(plays(came) && l.put_on(id) && !l.put_on(id)->ok() && l.put_on(id)->included == came);
    } else CHECK(!"the made-up manifest has its api");
    // Taken off: as it came.
    fs::remove(file);
    read();
    CHECK(plays(came) && l.removable().empty());
    fs::remove_all(root);
    std::printf("update: %s\n", fails ? "FAILED" : "ok");
}

// ---- a game that came with an older fpvOS and is gone: no place in the panel, its number no other game's; and a copy of
// it the pilot has on the card is a mod like any other
static void gone() {
    const std::string root = scratch(), dir = root + "/card", id = "sky-runner";
    armod::Library l;
    auto read = [&] { l = armod::Library(); l.load_builtin(); l.scan(dir); };
    read();
    const size_t n = l.mods().size();
    CHECK(n == 9 && !l.came(id) && !l.find(id) && !l.slot(2) && !l.source(2, "") && !l.source(armod::Library::kModSlot, id));
    CHECK(l.slot(1)->id == "popup-gates" && l.slot(3)->id == "coin-run" && l.slot(9)->id == "lockdown" && !*ar::game_name((ar::GameId)2));
    const std::string file = dir + "/" + id + ".zip", zip = zip_of({ { "mod.json", game("ar-game", id, "2.0.0") }, { "main.luau", kScript } });
    write(file, zip);
    for (const std::string& from : { std::string(), "github:gehee/fpvOS_mod_ar_sky_runner@v2.0.0 sha256:" + armod::sha256_hex(zip) }) {
        armod::write_from(file, from);
        read();
        CHECK(l.mods().size() == n + 1 && l.installed().size() == 1 && l.removable().size() == 1 && l.put_on(id) && l.put_on(id)->ok());
        CHECK(l.put_on(id)->slot < 0 && l.put_on(id)->included.empty() && l.source(armod::Library::kModSlot, id) && !l.slot(2));
    }
    // One of the old way ("api": "1.0"), on the goggles: listed with why not, and not played.
    std::string older = game("ar-game", id, "2.0.0");
    older.replace(older.find("\"api\":\"2.0\""), 11, "\"api\":\"1.0\"");
    write(file, zip_of({ { "mod.json", older }, { "main.luau", kScript } }));
    armod::write_from(file, std::string());
    read();
    CHECK(l.put_on(id) && l.put_on(id)->problem == "MADE FOR AN OLDER fpvOS" && !l.source(armod::Library::kModSlot, id));
    fs::remove_all(root);
    std::printf("gone: %s\n", fails ? "FAILED" : "ok");
}

int main(int argc, char** argv) {
    const std::string only = argc > 1 ? argv[1] : "";
    if (only == "--text") { page(true); return fails ? 1 : 0; }
    if (only.empty() || only == "kinds") kinds();
    if (only.empty() || only == "library") library();
    if (only.empty() || only == "carry") carry();
    if (only.empty() || only == "page") page(false);
    if (only.empty() || only == "update") update();
    if (only.empty() || only == "gone") gone();
    std::printf(fails ? "modkit_test: %d FAILED\n" : "modkit_test: ok\n", fails);
    return fails ? 1 : 0;
}
