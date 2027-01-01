// The mods' folders and the line to a mod's own program (armod/library, armod/program), given what an
// honest card and an honest program never give them.
//
//   armod_box_test            every part
//   armod_box_test words      one of: folders, many, slow, hello, wire, words
//
// Everything in it is made up: no flight, no place, nobody's name.
#include <sys/resource.h>
#include <unistd.h>

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "armod/program.hpp"
#include "lua.h"
#include "tools/test/armod_same.hpp"

namespace fs = std::filesystem;

static std::string slurp(const std::string& f) { std::ifstream in(f, std::ios::binary); return std::string((std::istreambuf_iterator<char>(in)), {}); }
static void write_file(const fs::path& f, const std::string& s) { fs::create_directories(f.parent_path()); std::ofstream(f, std::ios::binary) << s; }
static bool has(const std::string& s, const std::string& what) { return s.find(what) != std::string::npos; }
static std::string fixture(const std::string& name) { return slurp(std::string(ARMOD_PROG_DIR) + "/armod_prog_" + name); }
static std::string scratch() {
    char tmp[] = "/tmp/armod_box_XXXXXX";
    return mkdtemp(tmp) ? std::string(tmp) : std::string("/tmp/armod_box_test");
}

// ---- the folders mods are moved between (move_mods, adopt_mods): as before

static void folders() {
    const std::string root = scratch(), own = root + "/own", card = root + "/card/fpvos/mods", before = root + "/card/ar-mods";
    fs::create_directories(own);
    fs::copy(fs::path(ARMOD_MODS_DIR) / "popup-gates", fs::path(own) / "my-gates", fs::copy_options::recursive);
    write_file(own + "/other.zip", "not a zip, but a mod's file all the same");
    write_file(own + "/.programs", "kept where it is");
    CHECK(move_mods(own, card) == 2);
    CHECK(fs::exists(card + "/my-gates/mod.json") && fs::exists(card + "/other.zip") && !fs::exists(own + "/my-gates") && !fs::exists(own + "/other.zip"));
    CHECK(fs::exists(own + "/.programs") && !fs::exists(card + "/.programs"));
    CHECK(move_mods(own, card) == 0 && move_mods(root + "/nothing", card) == 0 && move_mods(own + "/.programs", card) == 0);
    int left = -1;
    CHECK(move_mods(card, own, 100, &left) == 1 && left == 1 && fs::exists(own + "/other.zip") && fs::exists(card + "/my-gates/mod.json"));
    // What an older fpvOS kept: taken over, but for one whose name is here already.
    write_file(before + "/old-one/mod.json", "{}");
    write_file(before + "/my-gates/mod.json", "{}");
    write_file(before + "/.hidden", "x");
    CHECK(adopt_mods(before, card) == 1);
    CHECK(fs::exists(card + "/old-one/mod.json") && fs::exists(before + "/my-gates/mod.json") && fs::file_size(card + "/my-gates/mod.json") > 2);
    CHECK(adopt_mods(root + "/nothing", card) == 0 && adopt_mods(card, card) == 0);
    fs::remove_all(root);
}

// ---- a folder with more mods than are listed: the ones past the last place are not read at all

static void many() {
    const std::string root = scratch();
    fs::copy(fs::path(ARMOD_MODS_DIR) / "popup-gates", fs::path(root) / "000-gates", fs::copy_options::recursive);
    char name[32];
    for (int i = 1; i < 90; i++) {
        std::snprintf(name, sizeof(name), "%03d-mod.zip", i);
        write_file(root + "/" + name, "not a zip");
    }
    armod::Library lib;
    lib.scan(root);
    CHECK((int)lib.mods().size() == armod::Library::kMost);
    CHECK(lib.find("popup-gates") && lib.find("popup-gates")->ok());
    CHECK(lib.mods()[1].id == "001-mod.zip" && lib.mods()[1].problem == "CANNOT BE READ" && lib.mods().back().id == "063-mod.zip");
    if (lib.read() != armod::Library::kMost) { std::printf("  of 90 in the folder %d were read, for %d places\n", lib.read(), armod::Library::kMost); fails++; }
    // (and a second folder, with every place taken: none of it)
    lib.scan(root);
    CHECK(lib.read() == armod::Library::kMost && (int)lib.mods().size() == armod::Library::kMost);
    fs::remove_all(root);
}

// ---- a mod's own program

static std::string manifest(const std::string& id) {
    return "{\"format\":1,\"kind\":\"ar-game\",\"id\":\"" + id + "\",\"name\":\"BOX TEST\",\"version\":\"1.0.0\",\"author\":\"Nobody\",\"licence\":\"MIT\",\"engine\":\"program\","
           "\"api\":\"1.0\",\"devices\":[\"soc:rk3568\"],\"plays\":[\"gps\"],\"best\":{\"unit\":\"POINTS\",\"one\":\"POINT\"}}";
}
static std::shared_ptr<Package> program_mod(const std::string& elf) {
    auto p = std::make_shared<Package>();
    std::string why;
    if (!make_package({ { "mod.json", manifest("box-test") }, { "bin/rk3568/main", elf } }, PackageLimits(), p.get(), &why)) { std::printf("  program_mod: %s\n", why.c_str()); fails++; return nullptr; }
    return p;
}
static ProgramRun run_of() {
    ProgramRun r;
    r.all_walls = false;
    r.box.hello_ms = 2000;
    r.box.answer_ms = 2000;   // (in a test every answer is waited for: a busy computer stops no honest program)
    r.box.late_s = 4;
    return r;
}
struct Flight {
    bool stopped = false;
    std::string text;
    double all_ms = 0, worst_ms = 0;   // the goggles' side: the whole flight, and its longest picture
    int pictures = 0;
};
static Flight fly(std::shared_ptr<Package> pkg, double secs, const ProgramRun& run) {
    Flight r;
    if (!pkg) return r;
    const double t0 = Process::now_ms();
    ScriptGame g(pkg, VmLimits(), run);
    Field f = field();
    Pilot q;
    while (q.t < secs) {
        q.to({ 40 * std::cos(q.t / 5), 40 * std::sin(q.t / 5), -12 }, 10);
        f.flown.add(q.p);
        const double t = Process::now_ms();
        g.step(q.t, q.pose(), f);
        GameText x;
        g.text(q.t, true, &x);
        r.worst_ms = std::max(r.worst_ms, Process::now_ms() - t);
        r.pictures++;
    }
    r.stopped = g.stopped();
    r.text = g.vm().why_text();
    r.all_ms = Process::now_ms() - t0;
    return r;
}

// One that is done with every event ahead of time, so that no answer of its is ever late, and reads
// what the goggles tell it a line every few ms: it is not listening, and is stopped as one that does
// not answer is. The goggles never wait for it to read.
static void slow() {
    const Flight f = fly(program_mod(fixture("slowread")), 10, run_of());
    const bool ok = f.stopped && has(f.text, "does not listen") && f.all_ms < 3000;
    if (!ok) { std::printf("  slowread: stopped %d, \"%s\"\n", f.stopped, f.text.c_str()); fails++; }
    std::printf("  slowread: %d pictures in %.0f ms on the goggles' side, the longest %.1f ms\n", f.pictures, f.all_ms, f.worst_ms);
    // The kit's own game, which reads as it is told: not one line of its is refused.
    const Flight t = fly(program_mod(fixture("template")), 10, run_of());
    CHECK(!t.stopped);
    if (t.stopped) std::printf("  template: \"%s\"\n", t.text.c_str());
}

// A hello is a short line: the events the program has a function for, each once. One that is not
// short is not read to its end, and nothing is made of it.
static void hello() {
    rusage before, after;
    getrusage(RUSAGE_SELF, &before);
    const double t0 = Process::now_ms();
    const auto pkg = program_mod(fixture("longhello"));
    if (!pkg) return;
    ScriptGame g(pkg, VmLimits(), run_of());
    const double took = Process::now_ms() - t0;
    getrusage(RUSAGE_SELF, &after);
    const long grew_kb = after.ru_maxrss - before.ru_maxrss;
    const bool ok = g.stopped() && has(g.vm().why_text(), "hello") && grew_kb < (16 << 10);
    if (!ok) fails++;
    std::printf("  longhello: stopped %d, \"%.80s\", %.0f ms, the test grew %ld KB\n", g.stopped(), g.vm().why_text().c_str(), took, grew_kb);
    // (the kit's own game says hello in a few words)
    ScriptGame t(program_mod(fixture("template")), VmLimits(), run_of());
    CHECK(!t.stopped());
    // The line itself: a first answer over the hello's length ends the program; later lines may be long.
    Process p;
    std::string why, ln;
    BoxLimits lim;
    CHECK(p.start(fixture("longhello"), Process::kCan, lim, &why));
    CHECK(p.send("H fpvos-mod 1") && p.line(&ln, 2000) == Process::kGone && !p.running() && has(p.why(), "hello") && p.held() <= lim.most_hello + (16u << 10));
}

// ---- a thing's number on the line: @7. One that no int can hold is the number of no thing.

static void wire() {
    struct Seen : Wire::Things {
        std::vector<int> all;
        void push(lua_State* L, int handle) override { all.push_back(handle); lua_pushnil(L); }
        int handle_of(lua_State*, int) override { return 0; }
    } seen;
    Vm vm{ VmLimits() };
    CHECK(vm.seal());
    lua_State* L = vm.L();
    for (const char* in : { "@7", "@2.9", "@-3", "@1e300", "@-1e300", "@nan", "@inf", "@-inf", "@2147483648", "@4e9" }) {
        std::string why;
        CHECK(Wire::read(L, in, in + std::strlen(in), &seen, &why) == 1 && why.empty());
        lua_settop(L, 0);
    }
    const std::vector<int> want = { 7, 2, -3, 0, 0, 0, 0, 0, 0, 0 };
    CHECK(seen.all == want);
    if (seen.all != want) { std::printf("  read as:"); for (int h : seen.all) std::printf(" %d", h); std::printf("\n"); }
}

// ---- a program's own words in why it was stopped: letters only

static void words() {
    const Flight f = fly(program_mod(fixture("rawbytes")), 1, run_of());
    CHECK(f.stopped && has(f.text, "door"));
    int raw = 0;
    for (const unsigned char c : f.text) raw += c < 32 || c == 127;
    if (raw) { std::printf("  why it was stopped has %d bytes that are no letters\n", raw); fails++; }
    // (the line itself, as the goggles' side is handed it)
    Process p;
    std::string why, ln;
    CHECK(p.start(fixture("rawbytes"), Process::kCan, BoxLimits(), &why));
    CHECK(p.send("H fpvos-mod 1") && p.line(&ln, 2000) == Process::kLine && ln == "H 1 load");
    CHECK(p.send("E load") && p.line(&ln, 2000) == Process::kLine);
    CHECK(ln == "A 1 ?[31mdoor??? {}");
}

int main(int argc, char** argv) {
    armod::Library::old_ways = true;                 // (mods as an older fpvOS had them: they are still in here, and still tested)
    const std::string only = argc > 1 ? argv[1] : "";
    std::vector<std::pair<const char*, void (*)()>> parts = { { "folders", folders }, { "many", many }, { "wire", wire } };
    if (Process::possible()) {
        parts.push_back({ "slow", slow });
        parts.push_back({ "hello", hello });
        parts.push_back({ "words", words });
    } else std::printf("armod_box_test: programs are not run on this kind of machine: the rest only\n");
    for (const auto& p : parts)
        if (only.empty() || only == p.first) {
            const int before = fails;
            p.second();
            std::printf("%-8s %s\n", p.first, fails == before ? "ok" : "FAILED");
        }
    std::printf(fails ? "armod_box_test: %d FAILED\n" : "armod_box_test: ok\n", fails);
    return fails ? 1 : 0;
}
