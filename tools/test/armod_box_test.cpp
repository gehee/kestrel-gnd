// The mods' folders and the values on the line to a mod's process (armod/library, armod/program), given
// what an honest card and an honest script never give them.
//
//   armod_box_test            every part
//   armod_box_test wire       one of: folders, many, wire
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
#include "tools/test/armod_helpers.hpp"

namespace fs = std::filesystem;

static std::string slurp(const std::string& f) { std::ifstream in(f, std::ios::binary); return std::string((std::istreambuf_iterator<char>(in)), {}); }
static void write_file(const fs::path& f, const std::string& s) { fs::create_directories(f.parent_path()); std::ofstream(f, std::ios::binary) << s; }
static bool has(const std::string& s, const std::string& what) { return s.find(what) != std::string::npos; }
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

int main(int argc, char** argv) {
    const std::string only = argc > 1 ? argv[1] : "";
    std::vector<std::pair<const char*, void (*)()>> parts = { { "folders", folders }, { "many", many }, { "wire", wire } };
    for (const auto& p : parts)
        if (only.empty() || only == p.first) {
            const int before = fails;
            p.second();
            std::printf("%-8s %s\n", p.first, fails == before ? "ok" : "FAILED");
        }
    std::printf(fails ? "armod_box_test: %d FAILED\n" : "armod_box_test: ok\n", fails);
    return fails ? 1 : 0;
}
