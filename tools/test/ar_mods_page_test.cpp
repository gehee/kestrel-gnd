// The Companion's mods (hud/ar_mods_page): a zip sent in parts through the files the updater uses, checked
// and put on; listed, chosen, taken off; and what is refused - a zip that is too large, not whole, not a
// mod, with a path out of its place, for another receiver, with an id of the goggles' own, or with a
// script that would be stopped. All of it made up here.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

#include "armod/sha256.hpp"
#include "armod/unzip.hpp"
#include "hud/ar_mods_page.hpp"
#include "ui/model.hpp"

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static std::string slurp(const std::string& f) { std::ifstream in(f, std::ios::binary); return std::string((std::istreambuf_iterator<char>(in)), {}); }
static void write(const std::string& f, const std::string& s) { std::ofstream(f, std::ios::binary) << s; }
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

static std::string manifest(const std::string& id, const std::string& version = "1.0.0", const std::string& devices = "\"soc:pc\"") {
    return "{\"format\":1,\"kind\":\"mode\",\"id\":\"" + id + "\",\"name\":\"HOVER TEST\",\"version\":\"" + version + "\",\"author\":\"Nobody\",\"engine\":\"luau\",\"api\":\"0.1\",\"devices\":[" +
           devices + "],\"plays\":[\"gps\"]}";
}
static const char* kScript = "local mode = {}\nfunction mode.show() hud.title('HOVER') end\nreturn mode\n";

int main() {
    armod::Library::old_ways = true;                 // (mods as an older fpvOS had them: they are still in here, and still tested)
    char tmp[] = "/tmp/ar_mods_XXXXXX";
    const std::string root = mkdtemp(tmp), dir = root + "/mods", rc = root + "/rc", card = root + "/card/fpvos/mods";
    bool card_in = false;
    write(root + "/conf", "");
    Settings s;
    s.load(root + "/conf");
    std::shared_ptr<const armod::Library> lib;
    auto read = [&] {
        auto l = std::make_shared<armod::Library>();
        l->load_builtin();
        l->read_programs(dir + "/.programs");
        if (card_in) armod::move_mods(dir, card);   // (as the goggles do, each time they read them)
        l->scan(card);
        l->scan(dir);
        lib = l;
    };
    read();
    ArModsPage page(dir);
    std::string why_not, now;
    int changes = 0;
    page.card = [&] { return card_in ? card : std::string(); };
    page.busy = [&] { return why_not; };
    page.mods = [&] { return lib; };
    page.chosen = [&] { return now; };
    page.changed = [&] { changes++; read(); };
    page.choose = [&](const std::string& id) {
        if (!id.empty() && !lib->source(armod::Library::kModSlot, id)) return false;
        now = id;
        return true;
    };
    kestrel_ui::remote_config::Watcher w(s, rc);
    w.add_files(&page);
    w.publish(kestrel_ui::UiPreferences());
    CHECK(has(slurp(rc + "/current"), "\npages: mods\n"));
    uint64_t at = 1000000;
    auto ask = [&](const std::string& req) {
        unlink((rc + "/result").c_str());
        CHECK(req.size() <= 4000);
        write(rc + "/set", req);
        at += 300000;
        CHECK(!w.poll(at));
        const std::string a = slurp(rc + "/result");
        CHECK(a.size() > 2 && a.size() < 64 + 8);
        return a;
    };
    auto list = [&] {
        std::string all;
        for (int part = 1, of = 1; part <= of; part++) {
            if (ask("show: mods " + std::to_string(part) + "\n") != "ok\n") return std::string("?");
            const std::string cur = slurp(rc + "/current"), head = "format: 1\npage: mods " + std::to_string(part) + " ";
            CHECK(cur.size() <= 4000 && cur.compare(0, head.size(), head) == 0);
            of = std::atoi(cur.c_str() + head.size());
            all += cur.substr(cur.find('\n', head.size()) + 1);
        }
        return all;
    };
    // As the Companion sends one: begin, its parts, install. What the last of them answered.
    std::string from;   // said before install, when there is one
    auto send = [&](const std::string& zip, size_t part = 2700) {
        char head[64];
        std::snprintf(head, sizeof(head), "mods: begin %zu %08x\n", zip.size(), armod::crc32((const uint8_t*)zip.data(), zip.size()));
        std::string said = ask(head);
        if (said != "ok\n") return said;
        int n = 0;
        for (size_t i = 0; i < zip.size(); i += part) {
            said = ask("mods: part " + std::to_string(++n) + "\n" + base64(zip.substr(i, part)) + "\n");
            if (said != "ok\n") return said;
        }
        if (!from.empty() && (said = ask("mods: from " + from + "\n")) != "ok\n") return said;
        return ask("mods: install\n");
    };
    auto mark_of = [&](const std::string& id) {
        const std::string l = list(), key = "mod." + id + ": ";
        const size_t at = l.find(key);
        if (at == std::string::npos) return std::string();
        const std::string line = l.substr(at + key.size(), l.find('\n', at) - at - key.size());
        const size_t a = line.find(' '), b = line.find(' ', a + 1);
        return line.substr(a + 1, b - a - 1);
    };

    // Nothing of the pilot's yet: the goggles' own, which receiver this is, and how much it takes.
    std::string l = list();
    CHECK(has(l, "api: 2.0\n") && has(l, "device: pc\n") && has(l, "soc: pc\n") && has(l, "most: 4194304\n") && has(l, "engines: luau"));
    CHECK(has(l, "own.popup-gates: ") && has(l, "name.popup-gates: POP-UP GATES\n") && !has(l, "mod.") && !has(l, "now:"));

    // One put on, in three parts: it is there, and can be chosen.
    const std::string good = zip_of({ { "hover-test/mod.json", manifest("hover-test") }, { "hover-test/main.luau", kScript }, { "hover-test/README.md", std::string(5000, 'x') } });
    CHECK(send(good) == "ok\n" && changes == 1);
    l = list();
    CHECK(has(l, "mod.hover-test: 1.0.0 ") && has(l, " ok\n") && has(l, "name.hover-test: HOVER TEST\n") && has(l, "by.hover-test: Nobody\n") && !has(l, "last:"));
    CHECK(slurp(dir + "/hover-test.zip") == good);
    CHECK(ask("mods: choose hover-test\n") == "ok\n" && now == "hover-test" && has(list(), "now: hover-test\n"));
    CHECK(has(ask("mods: choose no-such-mod\n"), "error: ") && now == "hover-test");
    CHECK(has(ask("mods: choose popup-gates\n"), "error: "));   // (the goggles' own are chosen by their cards)
    // A newer one in its place: the list's mark is another, the file is the new one.
    const std::string mark1 = mark_of("hover-test");
    const std::string newer = zip_of({ { "mod.json", manifest("hover-test", "1.1.0") }, { "main.luau", kScript } });
    CHECK(send(newer) == "ok\n" && changes == 2 && has(list(), "mod.hover-test: 1.1.0 ") && mark_of("hover-test") != mark1 && mark1.size() == 8);
    CHECK(slurp(dir + "/hover-test.zip") == newer);

    // Refused, each for what it is - and the one that is on stays as it was.
    auto refused = [&](const std::string& zip, const char* why) {
        const int before = changes;
        const std::string said = send(zip);
        const std::string whole = list();
        const bool ok = said.compare(0, 7, "error: ") == 0 && has(whole, why) && changes == before && slurp(dir + "/hover-test.zip") == newer;
        if (!ok) std::printf("  answered %s  list: %s\n", said.c_str(), whole.substr(whole.find("last:") == std::string::npos ? 0 : whole.find("last:")).c_str());
        return ok;
    };
    CHECK(refused("this is not a zip at all, whatever its name", "zip"));
    CHECK(refused(zip_of({ { "mod.json", manifest("evil-mod") }, { "main.luau", kScript }, { "../../etc/passwd", "x" } }), ".."));
    CHECK(refused(zip_of({ { "mod.json", manifest("evil-mod") }, { "main.luau", kScript }, { "/etc/kestrel/x", "x" } }), "/"));
    CHECK(refused(zip_of({ { "main.luau", kScript } }), "mod.json"));
    CHECK(refused(zip_of({ { "mod.json", manifest("Bad Id") }, { "main.luau", kScript } }), "id"));
    page.device = armod::device_named("caddx-ascent-vrx-pro");   // (the preview on a computer takes every mod)
    CHECK(refused(zip_of({ { "mod.json", manifest("other-chip", "1.0.0", "\"soc:ar9311\"") }, { "main.luau", kScript } }), "not for this receiver"));
    CHECK(refused(zip_of({ { "mod.json", manifest("other-chip", "1.0.0", "\"p1-goggles\",\"caddx-ascent-vrx\"") }, { "main.luau", kScript } }), "not for this receiver"));
    CHECK(has(list(), "device: caddx-ascent-vrx-pro\nsoc: rk3568\n"));
    page.device = &armod::this_device();
    CHECK(refused(zip_of({ { "mod.json", manifest("popup-gates") }, { "main.luau", kScript } }), "came with the goggles"));
    CHECK(refused(zip_of({ { "mod.json", manifest("broken-mod") }, { "main.luau", "local mode = {}\nfunction mode.shwo() end\nreturn mode\n" } }), "shwo"));
    CHECK(refused(zip_of({ { "mod.json", manifest("broken-mod") }, { "main.luau", "while true do end\n" } }), "does not load"));
    CHECK(refused(zip_of({ { "mod.json", manifest("broken-mod") }, { "main.luau", "local t = {}\nfor i = 1, 1e9 do t[i] = string.rep('x', 1000) .. i end\n" } }), "does not load"));
    {   // native code is not a mod's to ask for
        std::string m = manifest("native-mod");
        m.replace(m.find("\"luau\""), 6, "\"native\",\"native\":\"snake\"");
        CHECK(refused(zip_of({ { "mod.json", m } }), "native"));
    }
    // Too large to send; parts out of order; not all of it; another CRC.
    CHECK(has(ask("mods: begin 4200000 00000000\n"), "error: ") && has(list(), "SD card"));
    CHECK(ask("mods: begin 100 0badf00d\n") == "ok\n" && has(ask("mods: part 2\nAAAA\n"), "error: ") && has(ask("mods: install\n"), "error: "));
    CHECK(ask("mods: begin 100 0badf00d\n") == "ok\n" && ask("mods: part 1\nAAAA\n") == "ok\n" && has(ask("mods: install\n"), "error: "));
    CHECK(ask("mods: begin 3 0badf00d\n") == "ok\n" && ask("mods: part 1\nAAAA\n") == "ok\n" && has(ask("mods: install\n"), "error: "));
    CHECK(ask("mods: begin 3 0badf00d\n") == "ok\n" && has(ask("mods: part 1\n!!!!\n"), "error: "));
    CHECK(has(ask("mods: install\n"), "error: ") && has(ask("mods: nonsense\n"), "error: ") && has(ask("mods: delete hover-test\n"), "error: "));
    CHECK(changes == 2 && slurp(dir + "/hover-test.zip") == newer);
    // Not while the aircraft is armed.
    why_not = "not while the aircraft is armed";
    CHECK(has(send(good), "armed") && has(ask("mods: delete hover-test " + mark_of("hover-test") + "\n"), "armed") && changes == 2);
    why_not.clear();

    // Taken off: only with the mark the list has now; the one that was on is then none.
    CHECK(has(ask("mods: delete hover-test " + mark1 + "\n"), "error: ") && changes == 2);
    CHECK(has(ask("mods: delete popup-gates 00000000\n"), "error: "));
    CHECK(ask("mods: delete hover-test " + mark_of("hover-test") + "\n") == "ok\n" && changes == 3 && now.empty());
    l = list();
    CHECK(!has(l, "mod.hover-test") && !has(l, "now:") && access((dir + "/hover-test.zip").c_str(), F_OK) != 0);

    // With no SD card to write on, a mod is put in the goggles' own memory, and the list says so.
    CHECK(has(list(), "\nkeeps: goggles\n"));
    CHECK(send(good) == "ok\n" && access((dir + "/hover-test.zip").c_str(), F_OK) == 0 && !has(list(), "at.hover-test"));
    // A card: the next time the mods are read it is moved there, whole, and nothing of it is left behind.
    card_in = true;
    read();
    l = list();
    CHECK(has(l, "\nkeeps: card\n") && has(l, "mod.hover-test: 1.0.0") && has(l, "at.hover-test: card"));
    CHECK(slurp(card + "/hover-test.zip") == good && access((dir + "/hover-test.zip").c_str(), F_OK) != 0);
    // Put on now, a mod goes to the card - in the place of the one there, and of one in the goggles' memory.
    CHECK(send(newer) == "ok\n" && slurp(card + "/hover-test.zip") == newer && access((dir + "/hover-test.zip").c_str(), F_OK) != 0);
    CHECK(send(zip_of({ { "mod.json", manifest("second-mod") }, { "main.luau", kScript } })) == "ok\n" && access((card + "/second-mod.zip").c_str(), F_OK) == 0);
    // The card away (given to a computer as a drive): its mods cannot be changed, and are not lost.
    card_in = false;
    CHECK(has(ask("mods: delete second-mod " + mark_of("second-mod") + "\n"), "error: ") && has(list(), "cannot be written now"));
    CHECK(has(send(good), "error: ") && slurp(card + "/hover-test.zip") == newer);
    // Back: taken off the card from here.
    card_in = true;
    {   // One that stops coming half way (the cable pulled): the card is not held on to, and can be unmounted for USB Storage.
        const std::string coming = card + "/.coming.zip.new";
        CHECK(ask("mods: begin 100 0badf00d\n") == "ok\n" && ask("mods: part 1\nAAAA\n") == "ok\n" && slurp(coming).size() == 3);
        int held = 0;
        std::error_code ec;
        for (const auto& fd : std::filesystem::directory_iterator("/proc/self/fd", ec)) held += has(std::filesystem::read_symlink(fd.path(), ec).string(), ".coming");
        CHECK(held == 0);
        // Another card in by now, without it: the rest of it is not written there as if it were all of it.
        unlink(coming.c_str());
        CHECK(has(ask("mods: part 2\nAAAA\n"), "error: ") && access(coming.c_str(), F_OK) != 0);
        CHECK(ask("mods: begin 100 0badf00d\n") == "ok\n" && has(ask("mods: part 2\nAAAA\n"), "error: "));   // (put away)
    }
    CHECK(ask("mods: delete second-mod " + mark_of("second-mod") + "\n") == "ok\n" && access((card + "/second-mod.zip").c_str(), F_OK) != 0);
    CHECK(ask("mods: delete hover-test " + mark_of("hover-test") + "\n") == "ok\n" && access((card + "/hover-test.zip").c_str(), F_OK) != 0);
    // A folder of the pilot's own moves as one, and one of the same name on the card is replaced by it.
    std::filesystem::create_directories(dir + "/my-mod");
    std::filesystem::create_directories(card + "/my-mod");
    write(dir + "/my-mod/mod.json", manifest("my-mod", "2.0.0"));
    write(dir + "/my-mod/main.luau", kScript);
    write(card + "/my-mod/mod.json", manifest("my-mod", "1.0.0"));
    write(card + "/my-mod/main.luau", kScript);
    write(card + "/my-mod/old.txt", "from before");
    read();
    l = list();
    CHECK(has(l, "mod.my-mod: 2.0.0") && has(l, "at.my-mod: card") && access((dir + "/my-mod").c_str(), F_OK) != 0 && access((card + "/my-mod/old.txt").c_str(), F_OK) != 0);
    CHECK(armod::move_mods(dir, card) == 0 && armod::move_mods(root + "/nothing", card) == 0);
    // Before the card is formatted: back into the goggles' own memory, the smallest first, as many as fit.
    {
        std::filesystem::create_directories(card + "/large");
        std::ofstream(card + "/large/mod.json") << std::string(200000, ' ');
        int left = -1;
        CHECK(armod::move_mods(card, dir, 100000, &left) == 1 && left == 1);
        CHECK(access((dir + "/my-mod/mod.json").c_str(), F_OK) == 0 && access((card + "/my-mod").c_str(), F_OK) != 0 && access((card + "/large/mod.json").c_str(), F_OK) == 0);
        std::filesystem::remove_all(card + "/large");
        CHECK(armod::move_mods(dir, card) >= 1 && access((card + "/my-mod/mod.json").c_str(), F_OK) == 0);   // and to the card again
    }
    // A newer one of a game that came with the goggles: from its own repository's release only, in its place, and off again.
    {
        CHECK(has(list(), "\nupdates: own\n"));
        const std::string came = "own.popup-gates: " + lib->came("popup-gates")->pkg->m.version + "\n", home = "github:gehee/fpvOS_mod_ar_popup_gates@v9.0.0 sha256:";
        const std::string update = zip_of({ { "mod.json", manifest("popup-gates", "9.0.0") }, { "main.luau", kScript } }), to = card + "/popup-gates.zip";
        const int before = changes;
        auto no = [&](const std::string& zip, const std::string& f, const char* why) {
            from = f;
            const bool ok = has(send(zip), "error: ") && has(list(), why) && changes == before && access(to.c_str(), F_OK) != 0;
            from.clear();
            return ok;
        };
        CHECK(no(update, "", "came with the goggles"));
        CHECK(no(update, "github:somebody/fpvOS_mod_ar_popup_gates@v9.0.0 sha256:" + armod::sha256_hex(update), "came with the goggles"));
        CHECK(no(update, "github:gehee/fpvOS_mod_ar_popup_gates@0123456789abcdef0123456789abcdef01234567 v9.0.0", "came with the goggles"));
        CHECK(no(update, home + std::string(64, 'a'), "not the one that release names"));
        const std::string old = zip_of({ { "mod.json", manifest("popup-gates", "0.1.0") }, { "main.luau", kScript } });
        CHECK(no(old, home + armod::sha256_hex(old), "these goggles came with "));
        from = home + armod::sha256_hex(update);
        CHECK(send(update) == "ok\n" && changes == before + 1 && slurp(to) == update);
        from.clear();
        l = list();
        CHECK(has(l, came) && has(l, "mod.popup-gates: 9.0.0 ") && has(l, "from.popup-gates: " + home) && lib->slot(1)->pkg->m.version == "9.0.0" && lib->installed().size() == 1);
        CHECK(ask("mods: delete popup-gates " + mark_of("popup-gates") + "\n") == "ok\n" && access(to.c_str(), F_OK) != 0 && !has(slurp(dir + "/.programs"), "popup-gates"));
        CHECK(has(list(), came) && !has(list(), "mod.popup-gates") && lib->slot(1)->pkg->m.version != "9.0.0");
    }
    {   // Armed while the mod was being tried: not put on, and the one there stays.
        const std::string first = zip_of({ { "mod.json", manifest("late-mod") }, { "main.luau", kScript } }), second = zip_of({ { "mod.json", manifest("late-mod", "1.0.1") }, { "main.luau", kScript } });
        CHECK(send(first) == "ok\n");
        const int before = changes;
        const auto was = page.busy;
        char head[64];
        std::snprintf(head, sizeof(head), "mods: begin %zu %08x\n", second.size(), armod::crc32((const uint8_t*)second.data(), second.size()));
        CHECK(ask(head) == "ok\n" && ask("mods: part 1\n" + base64(second) + "\n") == "ok\n");
        int asked = 0;
        page.busy = [&] { return std::string(asked++ ? "not while the aircraft is armed" : ""); };
        CHECK(has(ask("mods: install\n"), "armed") && asked == 2 && changes == before && slurp(card + "/late-mod.zip") == first && access((card + "/.coming.zip.new").c_str(), F_OK) != 0);
        page.busy = was;
        // What a transfer left when the goggles were switched off in the middle of it goes when the list is asked for; one on its way stays.
        write(card + "/.coming.zip.new", "half of one");
        write(dir + "/.coming.zip.new", "half of one");
        list();
        CHECK(access((card + "/.coming.zip.new").c_str(), F_OK) != 0 && access((dir + "/.coming.zip.new").c_str(), F_OK) != 0);
        CHECK(ask("mods: begin 100 0badf00d\n") == "ok\n" && !list().empty() && access((card + "/.coming.zip.new").c_str(), F_OK) == 0 && has(ask("mods: part 2\nAAAA\n"), "error: "));
        // The sum of an update is kept between two readings, and worked out again when the file is another one of the same size.
        const std::string id = "popup-gates", to = card + "/popup-gates.zip";
        std::string a = zip_of({ { "mod.json", manifest(id, "9.0.0") }, { "main.luau", kScript } }), b = zip_of({ { "mod.json", manifest(id, "9.0.1") }, { "main.luau", kScript } });
        CHECK(a.size() == b.size());
        auto sum = [&] { read(); for (const armod::Mod& m : lib->mods()) if (m.path == to) return m.pkg->sum; return std::string(); };
        write(to, a);
        CHECK(sum() == armod::sha256_hex(a) && sum() == armod::sha256_hex(a));
        write(to, b);
        CHECK(sum() == armod::sha256_hex(b));
        unlink(to.c_str());
        read();
    }
    // Nothing was written anywhere but the mods' own two folders.
    CHECK(access((root + "/etc").c_str(), F_OK) != 0 && access("/etc/kestrel/x", F_OK) != 0);

    std::printf(fails ? "%d FAILED\n" : "ar_mods_page: ok\n", fails);
    return fails ? 1 : 0;
}
