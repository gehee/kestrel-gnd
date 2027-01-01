// A mod whose rules are a program of its own (armod/program): the box it runs in, the line to it,
// the same game written as a script and as a program played side by side, programs that do what
// they must not, and the goggles' rules for taking one (a release named by its SHA-256, put on by
// the Companion; never one copied by hand).
//
//   armod_program_test            every part
//   armod_program_test hostile    one of: sums, wire, package, same, hostile, library, page
//
// Everything in it is made up: no flight, no place, nobody's name.
#include <sched.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <chrono>
#include <iterator>
#include <thread>

#include "armod/sha256.hpp"
#include "armod/unzip.hpp"
#include "hud/ar_mods_page.hpp"
#include "lua.h"
#include "tools/test/armod_same.hpp"
#include "ui/model.hpp"

namespace fs = std::filesystem;

static std::string slurp(const std::string& f) { std::ifstream in(f, std::ios::binary); return std::string((std::istreambuf_iterator<char>(in)), {}); }
static void write_file(const std::string& f, const std::string& s) { fs::create_directories(fs::path(f).parent_path()); std::ofstream(f, std::ios::binary) << s; }
static bool has(const std::string& s, const std::string& what) { return s.find(what) != std::string::npos; }
static std::string fixture(const std::string& name) { return slurp(std::string(ARMOD_PROG_DIR) + "/armod_prog_" + name); }

static std::string manifest(const std::string& id, const char* engine = "program", const char* api = "1.0") {
    return "{\"format\":1,\"kind\":\"ar-game\",\"id\":\"" + id + "\",\"name\":\"RING TEST\",\"version\":\"1.0.0\",\"author\":\"Nobody\",\"licence\":\"MIT\",\"engine\":\"" + engine +
           "\",\"api\":\"" + api + "\",\"devices\":[\"soc:rk3568\"],\"plays\":[\"gps\"],\"best\":{\"unit\":\"POINTS\",\"one\":\"POINT\"}}";
}
static std::shared_ptr<Package> mod_of(const std::vector<ZipFile>& files, std::string* why = nullptr) {
    auto p = std::make_shared<Package>();
    std::string w;
    if (!make_package(files, PackageLimits(), p.get(), &w)) {
        if (why) *why = w; else { std::printf("  mod_of: %s\n", w.c_str()); fails++; }
        return nullptr;
    }
    return p;
}
static std::shared_ptr<Package> program_mod(const std::string& elf) { return mod_of({ { "mod.json", manifest("ring-test") }, { "bin/rk3568/main", elf } }); }

// (in a test every answer is waited for: the same flight then plays the same way)
static ProgramRun patient() {
    ProgramRun r;
    r.all_walls = false;
    r.box.answer_ms = 2000;
    r.box.late_s = 4;
    return r;
}

struct Flight {
    bool stopped = false;
    Vm::Why why = Vm::kRunning;
    std::string text, title, sub, walls;
    std::vector<std::string> log;
    int late = 0;
};
static Flight fly(std::shared_ptr<Package> pkg, double secs, const ProgramRun& run = patient()) {
    Flight r;
    if (!pkg) return r;
    ScriptGame g(pkg, VmLimits(), run);
    g.keep_log(true, 4000);
    Field f = field();
    Pilot q;
    while (q.t < secs) {
        Vec3 to;
        if (g.targets(&to, 1)) q.to(to, 12); else q.to({ 40 * std::cos(q.t / 5), 40 * std::sin(q.t / 5), -12 }, 10);
        f.flown.add(q.p);
        g.step(q.t, q.pose(), f);
    }
    static_cast<Game&>(g).landed(q.t);
    GameText x;
    g.text(q.t + 1, true, &x);
    r.stopped = g.stopped();
    r.why = g.vm().why();
    r.text = g.vm().why_text();
    r.title = x.title;
    r.sub = x.sub;
    r.walls = g.walls();
    r.late = g.late();
    r.log = g.log();
    return r;
}
static bool logged(const Flight& f, const std::string& what) {
    for (const std::string& l : f.log)
        if (has(l, what)) return true;
    return false;
}

// ---- SHA-256

static void sums() {
    CHECK(sha256_hex(std::string()) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(sha256_hex(std::string("abc")) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(sha256_hex(std::string("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")) == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    CHECK(sha256_hex(std::string(1000000, 'a')) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    CHECK(sha256_word(sha256_hex(std::string("x"))) && !sha256_word("abc") && !sha256_word(std::string(64, 'G')) && !sha256_word(std::string(64, 'A')));
    // The zip every side of the kit is held to (the contract's): mod.json first, then the names in order, all stored.
    auto p16 = [](std::string& s, uint32_t v) { s += (char)(v & 255); s += (char)(v >> 8 & 255); };
    auto p32 = [&](std::string& s, uint32_t v) { p16(s, v & 0xFFFF); p16(s, v >> 16); };
    std::string z, dir;
    for (const auto& [name, data] : std::vector<std::pair<std::string, std::string>>{ { "mod.json", "{}" }, { "assets/a.mesh", "abc" }, { "main.luau", "x" } }) {
        const uint32_t crc = crc32((const uint8_t*)data.data(), data.size()), at = (uint32_t)z.size();
        std::string same;
        p16(same, 20); p16(same, 0x0800); p16(same, 0); p16(same, 0); p16(same, 0x21); p32(same, crc); p32(same, (uint32_t)data.size()); p32(same, (uint32_t)data.size());
        p16(same, (uint32_t)name.size());
        p32(z, 0x04034b50); z += same; p16(z, 0); z += name + data;
        p32(dir, 0x02014b50); p16(dir, 20); dir += same; p16(dir, 0); p16(dir, 0); p16(dir, 0); p16(dir, 0); p32(dir, 0); p32(dir, at); dir += name;
    }
    const uint32_t at = (uint32_t)z.size();
    z += dir;
    p32(z, 0x06054b50); p16(z, 0); p16(z, 0); p16(z, 3); p16(z, 3); p32(z, (uint32_t)dir.size()); p32(z, at); p16(z, 0);
    CHECK(z.size() == 316 && sha256_hex(z) == "6936ee060241aa6a380d9f7d8a0a1fb802417409ce1c59ae137ee8541ad746c6");
    std::vector<ZipFile> files;
    std::string why;
    CHECK(unzip((const uint8_t*)z.data(), z.size(), ZipLimits(), &files, &why) && files.size() == 3);
}

// ---- the values on the line

static void wire() {
    Vm vm{ VmLimits() };
    CHECK(vm.seal());
    lua_State* L = vm.L();
    std::string why, out;
    const std::string in = "12.5, \"a \\\"b\\\" \\n\", true, false, nil, <1,2.5,-3>, { 7, \"x\", { 1, 2 }, deep = { on = true } }";
    CHECK(Wire::read(L, in.c_str(), in.c_str() + in.size(), nullptr, &why) == 7);
    CHECK(lua_gettop(L) == 7 && lua_tonumber(L, 1) == 12.5 && std::string(lua_tostring(L, 2)) == "a \"b\" \n" && lua_toboolean(L, 3) && !lua_toboolean(L, 4) && lua_isnil(L, 5));
    CHECK(lua_isvector(L, 6) && lua_tovector(L, 6)[1] == 2.5f && lua_istable(L, 7) && lua_objlen(L, 7) == 3);
    for (int i = 1; i <= 7; i++) { out += i > 1 ? "," : ""; CHECK(Wire::write(L, i, nullptr, &out)); }
    CHECK(out == "12.5,\"a \\\"b\\\" \\n\",true,false,nil,<1,2.5,-3>,{7,\"x\",{1,2},deep={on=true}}");
    lua_settop(L, 0);
    // What it writes, it reads.
    why.clear();
    CHECK(Wire::read(L, out.c_str(), out.c_str() + out.size(), nullptr, &why) == 7 && why.empty());
    lua_settop(L, 0);
    CHECK(Wire::read(L, "", "", nullptr, &why) == 0);
    for (const char* bad : { "{", "\"abc", "ring", "{ a = }", "1 2", "1,", "<1,2>", "{{{{{{{{{{1}}}}}}}}}}", "1,2,3,4,5,6,7,8,9,10,11,12,13", "@x" }) {
        why.clear();
        const int n = Wire::read(L, bad, bad + std::strlen(bad), nullptr, &why);
        if (n != -1 || why.empty() || lua_gettop(L) != 0) { std::printf("  \"%s\" was read as %d values\n", bad, n); fails++; }
        lua_settop(L, 0);
    }
    // Very many values in one line are refused, not held.
    std::string many = "{";
    for (int i = 0; i < 50000; i++) many += "1,";
    many += "}";
    why.clear();
    CHECK(Wire::read(L, many.c_str(), many.c_str() + many.size(), nullptr, &why) == -1 && has(why, "too many"));
}

// ---- what a mod with a program must be made of

static void package() {
    const std::string elf = fixture("template");
    CHECK(elf.size() > 1000 && elf.compare(0, 4, "\177ELF") == 0);
    std::string why;
    CHECK(program_mod(elf) != nullptr);
    CHECK(!mod_of({ { "mod.json", manifest("ring-test") } }, &why) && has(why, "no built program"));
    CHECK(!mod_of({ { "mod.json", manifest("ring-test", "luau") }, { "main.luau", "return {}" }, { "bin/rk3568/main", elf } }, &why) && has(why, "only a mod with \"engine\": \"program\""));
    for (const char* name : { "bin/main", "bin/rk3568/other", "bin/pc/main", "bin/z80/main", "bin/rk3568/sub/main" }) {
        why.clear();
        CHECK(!mod_of({ { "mod.json", manifest("ring-test") }, { name, elf } }, &why) && has(why, "bin/<chip>/main"));
    }
    // What was written for the first API still runs, and one from a later fpvOS says so.
    Manifest m;
    CHECK(read_manifest(manifest("old-one", "luau", "0.1"), &m, nullptr, &why) && runs_here(m, &why));
    CHECK(read_manifest(manifest("this-one", "luau", "1.0"), &m, nullptr, &why) && runs_here(m, &why));
    CHECK(read_manifest(manifest("later-one", "luau", "1.2"), &m, nullptr, &why) && !runs_here(m, &why) && why == "NEEDS A NEWER fpvOS");
    CHECK(read_manifest(manifest("later-two", "luau", "2.1"), &m, nullptr, &why) && !runs_here(m, &why) && why == "NEEDS A NEWER fpvOS");
    CHECK(read_manifest(manifest("own-process", "luau", "2.0"), &m, nullptr, &why) && runs_here(m, &why) && m.own_process());
    CHECK(std::string(kApiText) == "2.0" && std::string(kApiOldText) == "1.1");
}

// ---- the same game as a script and as a program: the same things, the same words, the same sounds

static const char* kTwin = R"(
local mode = {}
local score = 0
local ring = nil
local function next_ring() ring = world.add("ring", { place = { ahead = { 40, 80 } }, life = 30 }) end
function mode.start() score = 0; next_ring() end
function mode.pass() score += 1; hud.flash("+1", "good"); sound.play("pass"); next_ring() end
function mode.expire() hud.flash("TOO LATE", "bad"); sound.play("miss"); next_ring() end
function mode.show() hud.title("SCORE " .. score); hud.sub(string.format("RING %.0f M", ring.dist)); hud.bar(ring) end
function mode.land()
    if best.submit(score) then hud.sub("A NEW BEST") end
    hud.title(string.format("%d %s", score, score == 1 and "POINT" or "POINTS"))
end
return mode
)";

// ---- one wait a picture, however many events the picture has
#include <signal.h>
#include <map>

// Every process under this one: the program in its box, and what stands between it and the test.
static std::vector<pid_t> under_me() {
    std::map<pid_t, pid_t> parent;
    std::error_code ec;
    for (fs::directory_iterator it("/proc", ec), end; !ec && it != end; it.increment(ec)) {
        const std::string n = it->path().filename().string();
        if (n.empty() || n.find_first_not_of("0123456789") != std::string::npos) continue;
        const std::string st = slurp("/proc/" + n + "/stat");
        const size_t at = st.rfind(')');
        char state = 0;
        int of = 0;
        if (at != std::string::npos && std::sscanf(st.c_str() + at + 1, " %c %d", &state, &of) == 2) parent[(pid_t)std::atoi(n.c_str())] = (pid_t)of;
    }
    std::vector<pid_t> out;
    for (const auto& one : parent) {
        pid_t p = one.second;
        for (int hops = 0; hops < 8 && p > 1 && p != getpid(); hops++) p = parent.count(p) ? parent[p] : 0;
        if (p == getpid()) out.push_back(one.first);
    }
    return out;
}

// The goggles wait for a program once a picture ("4 ms a picture"), and waited once for each event of the
// picture. The template's program, held where it is two pictures before its ring's time runs out (SIGSTOP:
// it answers nothing): that picture has two events for it, the ring's end and what it shows.
static void one_wait() {
    ProgramRun run = patient();
    run.box.answer_ms = 150;
    run.box.late_s = 30;
    // (flown round the field, never to the ring: the picture in which the ring ran out, and how long that picture took)
    auto flown = [&](int hold_at, double* ms) {
        ScriptGame g(program_mod(fixture("template")), VmLimits(), run);
        g.keep_log(true, 100000);
        Field f = field();
        Pilot q;
        std::vector<pid_t> held;
        size_t read = 0;
        int at = -1;
        for (int k = 0; q.t < 40 && at < 0; k++) {
            q.to({ 40 * std::cos(q.t / 5), 40 * std::sin(q.t / 5), -12 }, 10);
            f.flown.add(q.p);
            if (k == hold_at) {
                held = under_me();
                for (pid_t p : held) kill(p, SIGSTOP);
            }
            const double t0 = Process::now_ms();
            g.step(q.t, q.pose(), f);
            *ms = Process::now_ms() - t0;
            for (; read < g.log().size(); read++)
                if (has(g.log()[read], "expire #")) at = k;
        }
        CHECK(!g.stopped() && (hold_at < 0 || !held.empty()));
        for (pid_t p : held) kill(p, SIGCONT);
        return at;
    };
    double free_ms = 0, held_ms = 0;
    const int at = flown(-1, &free_ms);
    CHECK(at > 100 && free_ms < run.box.answer_ms);
    CHECK(flown(at - 2, &held_ms) == at);
    // (once: 150 ms. Once for each of the two: 300)
    CHECK(held_ms > run.box.answer_ms * 0.9 && held_ms < run.box.answer_ms * 1.6);
    if (!(held_ms < run.box.answer_ms * 1.6)) std::printf("  a picture with two events for a program that does not answer: %.0f ms, of %.0f a picture\n", held_ms, run.box.answer_ms);
}

static void same() {
    const Flight a = fly(mod_of({ { "mod.json", manifest("ring-test", "luau") }, { "main.luau", kTwin } }), 45);
    const Flight b = fly(program_mod(fixture("template")), 45);
    CHECK(!a.stopped && !b.stopped);
    if (b.stopped) std::printf("  the program: %s\n", b.text.c_str());
    CHECK(a.title == b.title && a.sub == b.sub && has(b.title, "POINTS") && b.sub == "A NEW BEST");
    CHECK(has(b.walls, "memory") && has(b.walls, "calls"));
    std::vector<std::string> la, lb;
    for (const std::string& l : a.log) la.push_back(l);
    for (const std::string& l : b.log)
        if (!has(l, "program started")) lb.push_back(l);
    CHECK(la.size() > 40 && la.size() == lb.size());
    int differ = 0;
    for (size_t i = 0; i < la.size() && i < lb.size(); i++)
        if (la[i] != lb[i] && differ++ < 5) std::printf("  line %zu: script \"%s\"  program \"%s\"\n", i, la[i].c_str(), lb[i].c_str());
    CHECK(differ == 0);
    CHECK(logged(b, "pass #") && logged(b, "sound.play pass"));
    // And again: the same flight, the same game.
    const Flight c = fly(program_mod(fixture("template")), 45);
    CHECK(c.log == b.log);
    // With the goggles' own patience (1 ms a picture) it plays too; an answer that came late was used a picture later.
    ProgramRun quick;
    quick.all_walls = false;
    const Flight d = fly(program_mod(fixture("template")), 20, quick);
    CHECK(!d.stopped && has(d.title, "POINT"));
    if (d.late) std::printf("  (with 1 ms a picture: %d answers came late on this computer)\n", d.late);
    one_wait();
}

// ---- programs that do what they must not

// Started by a thread with a processor of its own (the HUD's), a program is on the others; by any other, where that one is.
static void processors() {
    const std::string elf = fixture("template");
    CHECK(!elf.empty());
    std::thread([&] {
        cpu_set_t may, got, one;
        CHECK(sched_getaffinity(0, sizeof may, &may) == 0);
        Process as_it_is, apart;
        std::string why;
        CHECK(as_it_is.start(elf, Process::kCan, BoxLimits(), &why));
        CHECK(sched_getaffinity(as_it_is.pid(), sizeof got, &got) == 0 && CPU_EQUAL(&got, &may));
        int mine = 0;
        while (!CPU_ISSET(mine, &may)) mine++;
        CPU_ZERO(&one);
        CPU_SET(mine, &one);
        CHECK(sched_setaffinity(0, sizeof one, &one) == 0);
        CHECK(apart.start(elf, Process::kCan, BoxLimits(), &why));
        // (it goes there itself, once it is there)
        for (const double until = Process::now_ms() + 2000; Process::now_ms() < until; std::this_thread::sleep_for(std::chrono::milliseconds(2)))
            if (sched_getaffinity(apart.pid(), sizeof got, &got) == 0 && !CPU_ISSET(mine, &got)) break;
        CHECK(CPU_COUNT(&may) == 1 ? CPU_EQUAL(&got, &one) : CPU_COUNT(&got) >= 1 && !CPU_ISSET(mine, &got));
    }).join();
}

static void hostile() {
    ProgramRun run = patient();
    run.box.hello_ms = 300;
    run.box.answer_ms = 4;
    run.box.late_s = 0.3;
    auto ends = [&](const char* name, double secs, Vm::Why why, const char* words) {
        const double t0 = Process::now_ms();
        const Flight f = fly(program_mod(fixture(name)), secs, run);
        const bool ok = f.stopped && f.why == why && has(f.text, words) && Process::now_ms() - t0 < 6000;
        if (!ok) { std::printf("  %s: stopped %d, why %d, \"%s\", %.0f ms\n", name, f.stopped, (int)f.why, f.text.c_str(), Process::now_ms() - t0); fails++; }
        return f;
    };
    ends("mute", 1, Vm::kTime, "did not start in time");
    ends("garbage", 1, Vm::kError, "not understood");
    ends("hang", 6, Vm::kTime, "took too long");
    ends("exits", 6, Vm::kError, "ended");
    {   // One that talks without end has used up a picture's work, or its time: whichever is seen first.
        const Flight f = fly(program_mod(fixture("flood")), 6, run);
        CHECK(f.stopped && (f.why == Vm::kSteps || f.why == Vm::kTime));
    }
    ends("nocall", 1, Vm::kError, "there is no os.exit()");
    ends("bigline", 6, Vm::kError, "too long");
    ends("nokind", 1, Vm::kError, "door");
    ends("crash", 6, Vm::kError, "crashed");
    ends("noevent", 1, Vm::kError, "which the goggles never call");
    {   // What is stopped says so to the pilot, and the plain picture stays.
        const Flight f = ends("hang", 6, Vm::kTime, "took too long");
        CHECK(f.title == "MOD STOPPED" || has(f.title, "STOPPED"));
    }
    {   // A thing's number it never gave is no thing: nothing happens.
        const Flight f = fly(program_mod(fixture("nothing")), 3, run);
        CHECK(!f.stopped && logged(f, "print dist=0"));
    }
    {   // Always a line ahead, for as long as a long flight: what was read of it is let go.
        Process p;
        std::string why, ln;
        CHECK(p.start(fixture("ahead"), Process::kCan, BoxLimits(), &why));
        size_t most = 0, lines = 0;
        for (int i = 0; i < 5000; i++) {
            if (!p.send("on") || p.line(&ln, 2000) != Process::kLine) break;
            lines += ln.size() >= 4000;
            most = std::max(most, p.held());
        }
        CHECK(lines == 5000 && most < 64u << 10);
        // Its turn at the processor is after the goggles' own.
        CHECK(p.running() && getpriority(PRIO_PROCESS, (id_t)p.pid()) == 10);
    }
    {   // One that takes its time to end is not waited for, and leaves nothing behind.
        const pid_t slow = fork();
        if (slow == 0) { usleep(400000); _exit(0); }
        const double t0 = Process::now_ms();
        Process::let_go(slow);
        CHECK(Process::now_ms() - t0 < 200 && kill(slow, 0) == 0);
        bool there = true;
        for (int i = 0; i < 300 && there; i++) { usleep(10000); there = kill(slow, 0) == 0; }
        CHECK(!there);
    }
    {   // The walls: every way out it tried was refused, and it has no more memory than it may.
        unlink("/tmp/fpvos-mod-wrote");
        // (what is not a mod's own: the pilot's settings for each mod, and another mod's folder. Made up, under /tmp.)
        const fs::path top = "/tmp/fpvos-box-test", conf = top / "fpvos/mod-settings/other-mod.conf", theirs = top / "fpvos/mods/other-mod/main.luau";
        fs::remove_all(top);
        fs::create_directories(conf.parent_path());
        fs::create_directories(theirs.parent_path());
        const std::string kept = "rings = 7\n", rules = "return {}\n";
        { std::ofstream(conf) << kept; std::ofstream(theirs) << rules; }
        const auto text_of = [](const fs::path& at) { std::ifstream in(at); return std::string(std::istreambuf_iterator<char>(in), {}); };
        const Flight f = fly(program_mod(fixture("escape")), 3, patient());
        CHECK(!f.stopped);
        // not one call with a name in it got through, and both files are as they were, with nothing beside them
        CHECK(logged(f, "print files=0"));
        CHECK(text_of(conf) == kept && text_of(theirs) == rules);
        CHECK(!fs::exists(top / "moved") && !fs::exists(top / "fpvos/mod-settings/made"));
        CHECK(std::distance(fs::recursive_directory_iterator(top), fs::recursive_directory_iterator()) == 6);
        fs::remove_all(top);
        for (const char* tried : { "open=-1,", "create=-1,", "socket=-1,", "fork=-1,", "exec=-1,", "kill=-1,", "dup=-1," })
            if (!logged(f, std::string("print ") + tried)) { std::printf("  the box let through: %s\n", tried); fails++; }
        int mb = -1;
        for (const std::string& l : f.log)
            if (has(l, "print memory=")) mb = std::atoi(l.c_str() + l.find("memory=") + 7);
        CHECK(mb >= 0 && mb <= 64);
        if (mb < 0 || mb > 64) std::printf("  it had %d MB\n", mb);
        CHECK(access("/tmp/fpvos-mod-wrote", F_OK) != 0);
        if (fails) for (const std::string& l : f.log) if (has(l, "print ")) std::printf("    %s\n", l.c_str());
    }
    // Not a program at all, and one for another machine.
    {
        ScriptGame g(program_mod("#!/bin/sh\necho hello\n" + std::string(100, ' ')), VmLimits(), run);
        CHECK(g.stopped() && has(g.vm().why_text(), "not an ELF"));
        std::string other = fixture("template");
        other[18] = 0x03;   // (the machine it says it is for: another)
        other[19] = 0x00;
        ScriptGame h(program_mod(other), VmLimits(), run);
        CHECK(h.stopped());
    }
    // On goggles every wall is needed: where one cannot be put up (a test is not root), nothing is run.
    if (geteuid() != 0) {
        ProgramRun all = run;
        all.all_walls = true;
        ScriptGame g(program_mod(fixture("template")), VmLimits(), all);
        CHECK(g.stopped() && has(g.vm().why_text(), "box"));
    }
}

// ---- the goggles' own list of the programs they run

static void allowed() {
    char tmp[] = "/tmp/armod_prog_XXXXXX";
    const std::string root = mkdtemp(tmp), dir = root + "/mods", list = root + "/own/.programs";
    fs::create_directories(root + "/own");
    const std::string elf = fixture("template");
    // (a zip of it, stored)
    auto p16 = [](std::string& s, uint32_t v) { s += (char)(v & 255); s += (char)(v >> 8 & 255); };
    auto p32 = [&](std::string& s, uint32_t v) { p16(s, v & 0xFFFF); p16(s, v >> 16); };
    std::string z, cd;
    for (const auto& [name, data] : std::vector<std::pair<std::string, std::string>>{ { "mod.json", manifest("ring-test") }, { "bin/rk3568/main", elf } }) {
        const uint32_t crc = crc32((const uint8_t*)data.data(), data.size()), at = (uint32_t)z.size();
        p32(z, 0x04034b50); p16(z, 20); p16(z, 0); p16(z, 0); p32(z, 0); p32(z, crc); p32(z, (uint32_t)data.size()); p32(z, (uint32_t)data.size()); p16(z, (uint32_t)name.size()); p16(z, 0);
        z += name + data;
        p32(cd, 0x02014b50); p16(cd, 20); p16(cd, 20); p16(cd, 0); p16(cd, 0); p32(cd, 0); p32(cd, crc); p32(cd, (uint32_t)data.size()); p32(cd, (uint32_t)data.size());
        p16(cd, (uint32_t)name.size()); p16(cd, 0); p16(cd, 0); p16(cd, 0); p16(cd, 0); p32(cd, 0); p32(cd, at);
        cd += name;
    }
    const uint32_t at = (uint32_t)z.size();
    z += cd;
    p32(z, 0x06054b50); p16(z, 0); p16(z, 0); p16(z, 2); p16(z, 2); p32(z, (uint32_t)cd.size()); p32(z, at); p16(z, 0);
    write_file(dir + "/ring-test.zip", z);
    const std::string sum = sha256_hex(z);
    auto read = [&] {
        auto l = std::make_shared<armod::Library>();
        l->read_programs(list);
        l->scan(dir);
        return l;
    };
    // Copied there by hand: listed, and not run.
    {
        const auto l = read();
        const Mod* m = l->find("ring-test");
        CHECK(m && !m->ok() && m->problem == "PUT IT ON WITH THE COMPANION" && !m->source);
    }
    // Put on by the Companion: that zip, and no other.
    CHECK(allow_program(list, "ring-test", sum));
    {
        const auto l = read();
        const Mod* m = l->find("ring-test");
        CHECK(m && m->ok() && m->source);
    }
    CHECK(allow_program(list, "other-mod", std::string(64, 'a')) && allow_program(list, "ring-test", std::string(64, 'b')));
    CHECK(!read()->find("ring-test")->ok());
    CHECK(allow_program(list, "ring-test", sum) && read()->find("ring-test")->ok());
    CHECK(!allow_program(list, "ring-test", "not-a-sum") && read()->find("ring-test")->ok());
    // The same files as a folder have no zip to be named by: not run.
    fs::remove(dir + "/ring-test.zip");
    write_file(dir + "/ring-test/mod.json", manifest("ring-test"));
    write_file(dir + "/ring-test/bin/rk3568/main", elf);
    CHECK(!read()->find("ring-test")->ok());
    // Taken off the list.
    CHECK(allow_program(list, "ring-test", "") && !has(slurp(list), "ring-test") && has(slurp(list), "other-mod"));
    // Where it is from, as it is kept.
    const std::string rel = "github:example-pilot/ring-test@v1.0.0 sha256:" + sum, old = "github:example-pilot/ring-test@0123456789abcdef0123456789abcdef01234567 v1.0.0";
    CHECK(from_ok(rel) && from_sum(rel) == sum && from_ok(old) && from_sum(old).empty());
    CHECK(!from_ok("github:aaaa") && !from_ok("github:a/b") && !from_ok("github:/b@v1") && !from_ok("github:a/b@") && !from_ok("github:a/b@v1 ") &&
          !from_ok("github:a/b@v1 sha256:" + std::string(63, 'a')) && !from_ok("github:a/b@v1;rm") && from_ok("github:a/b@v1"));
    CHECK(!from_ok("github:a/b@v1 sha256:x y") && !from_ok("http://example.org/x") && !from_ok("github:a/b@v1\nmore") && !from_ok(std::string("github:") + std::string(300, 'a')));
    CHECK(from_sum("github:a/b@v1 sha256:" + std::string(63, 'a')).empty());
    fs::remove_all(root);
}

// ---- put on through the goggles' page, as the Companion does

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
static std::string zip_of(const std::vector<std::pair<std::string, std::string>>& files) {
    auto p16 = [](std::string& s, uint32_t v) { s += (char)(v & 255); s += (char)(v >> 8 & 255); };
    auto p32 = [&](std::string& s, uint32_t v) { p16(s, v & 0xFFFF); p16(s, v >> 16); };
    std::string z, cd;
    for (const auto& [name, data] : files) {
        const uint32_t crc = crc32((const uint8_t*)data.data(), data.size()), at = (uint32_t)z.size();
        p32(z, 0x04034b50); p16(z, 20); p16(z, 0); p16(z, 0); p32(z, 0); p32(z, crc); p32(z, (uint32_t)data.size()); p32(z, (uint32_t)data.size()); p16(z, (uint32_t)name.size()); p16(z, 0);
        z += name + data;
        p32(cd, 0x02014b50); p16(cd, 20); p16(cd, 20); p16(cd, 0); p16(cd, 0); p32(cd, 0); p32(cd, crc); p32(cd, (uint32_t)data.size()); p32(cd, (uint32_t)data.size());
        p16(cd, (uint32_t)name.size()); p16(cd, 0); p16(cd, 0); p16(cd, 0); p16(cd, 0); p32(cd, 0); p32(cd, at);
        cd += name;
    }
    const uint32_t at = (uint32_t)z.size();
    z += cd;
    p32(z, 0x06054b50); p16(z, 0); p16(z, 0); p16(z, (uint32_t)files.size()); p16(z, (uint32_t)files.size()); p32(z, (uint32_t)cd.size()); p32(z, at); p16(z, 0);
    return z;
}

static void page() {
    char tmp[] = "/tmp/armod_page_XXXXXX";
    const std::string root = mkdtemp(tmp), dir = root + "/mods", rc = root + "/rc", card = root + "/card/fpvos/mods";
    write_file(root + "/conf", "");
    Settings s;
    s.load(root + "/conf");
    std::shared_ptr<const armod::Library> lib;
    auto read = [&] {
        auto l = std::make_shared<armod::Library>();
        l->load_builtin();
        l->read_programs(dir + "/.programs");
        l->scan(card);
        l->scan(dir);
        lib = l;
    };
    read();
    ArModsPage pg(dir);
    std::string now;
    pg.device = &kDevices[0];   // (the Caddx Ascent VRX Pro: AR, and the chip the program is built for)
    pg.card = [&] { return card; };
    pg.busy = [&] { return std::string(); };
    pg.mods = [&] { return lib; };
    pg.chosen = [&] { return now; };
    pg.changed = [&] { read(); };
    pg.choose = [&](const std::string& id) { now = id; return true; };
    kestrel_ui::remote_config::Watcher w(s, rc);
    w.add_files(&pg);
    w.publish(kestrel_ui::UiPreferences());
    uint64_t at = 1000000;
    auto ask = [&](const std::string& req) {
        unlink((rc + "/result").c_str());
        write_file(rc + "/set", req);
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
    auto send = [&](const std::string& zip, const std::string& from = "") {
        char head[64];
        std::snprintf(head, sizeof(head), "mods: begin %zu %08x\n", zip.size(), crc32((const uint8_t*)zip.data(), zip.size()));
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
    auto last = [&] { const std::string l = list(); const size_t a = l.find("last: "); return a == std::string::npos ? std::string() : l.substr(a + 6, l.find('\n', a) - a - 6); };

    const std::string elf = fixture("template");
    const std::string zip = zip_of({ { "mod.json", manifest("ring-test") }, { "bin/rk3568/main", elf } }), sum = sha256_hex(zip);
    const std::string rel = "github:example-pilot/ring-test@v1.0.0 sha256:";
    CHECK(has(list(), "api: 2.0\n") && has(list(), "most: 33554432\n") && has(list(), "engines: luau program\n"));

    // A program with no word of where it is from, or with only a commit's: not put on.
    CHECK(send(zip) != "ok\n" && has(last(), "from its release on GitHub"));
    CHECK(send(zip, "github:example-pilot/ring-test@0123456789abcdef0123456789abcdef01234567 v1.0.0") != "ok\n" && has(last(), "from its release"));
    // A release that names another zip.
    CHECK(send(zip, rel + std::string(64, '0')) != "ok\n" && has(last(), "not the one that release names"));
    CHECK(!fs::exists(card + "/ring-test.zip") && !fs::exists(dir + "/.programs"));
    // A sum that is not one is no request at all.
    CHECK(send(zip, rel + "abc") != "ok\n");
    // The release's own: put on, noted as one the goggles run, and there to be chosen.
    CHECK(send(zip, rel + sum) == "ok\n");
    CHECK(fs::exists(card + "/ring-test.zip") && slurp(dir + "/.programs") == "ring-test " + sum + "\n");
    {
        const std::string l = list();
        CHECK(has(l, "mod.ring-test: 1.0.0 ") && has(l, " ok\n") && has(l, "sum.ring-test: " + sum + "\n") && has(l, "from.ring-test: " + rel + sum + "\n") && has(l, "of.ring-test: ar-game\n"));
        const Mod* m = lib->find("ring-test");
        CHECK(m && m->ok() && m->source);
        if (m && m->source) {   // (and it plays)
            const std::unique_ptr<Game> g = m->source->make();
            CHECK(!static_cast<ScriptGame&>(*g).stopped());
        }
    }
    // The card in other goggles (their own list has no word of it): listed, not run.
    {
        auto other = std::make_shared<armod::Library>();
        other->read_programs(root + "/other/.programs");
        other->scan(card);
        const Mod* m = other->find("ring-test");
        CHECK(m && !m->ok() && m->problem == "PUT IT ON WITH THE COMPANION");
    }
    // The zip changed on the card by hand: no longer the one that was put on.
    {
        std::string changed = zip_of({ { "mod.json", manifest("ring-test") }, { "bin/rk3568/main", fixture("escape") } });
        write_file(card + "/ring-test.zip", changed);
        read();
        CHECK(!lib->find("ring-test")->ok());
        write_file(card + "/ring-test.zip", zip);
        read();
        CHECK(lib->find("ring-test")->ok());
    }
    // A program that does not start is not put on.
    {
        const std::string mute = zip_of({ { "mod.json", manifest("mute-test") }, { "bin/rk3568/main", fixture("mute") } });
        CHECK(send(mute, "github:example-pilot/mute-test@v1.0.0 sha256:" + sha256_hex(mute)) != "ok\n" && has(last(), "its program does not start"));
        const std::string arm = zip_of({ { "mod.json", manifest("chip-test") }, { "bin/ar9311/main", elf } });
        CHECK(send(arm, "github:example-pilot/chip-test@v1.0.0 sha256:" + sha256_hex(arm)) != "ok\n" && has(last(), "no built program for this receiver"));
    }
    // A script mod from a release: the same check of the zip, and no list to be on.
    {
        const std::string script = zip_of({ { "mod.json", manifest("twin-test", "luau") }, { "main.luau", kTwin } }), ssum = sha256_hex(script);
        CHECK(send(script, "github:example-pilot/twin-test@v1.0.0 sha256:" + std::string(64, 'f')) != "ok\n" && has(last(), "not the one that release names"));
        CHECK(send(script, "github:example-pilot/twin-test@v1.0.0 sha256:" + ssum) == "ok\n");
        CHECK(has(list(), "from.twin-test: github:example-pilot/twin-test@v1.0.0 sha256:" + ssum + "\n") && has(list(), "sum.twin-test: " + ssum + "\n"));
        CHECK(!has(slurp(dir + "/.programs"), "twin-test") && lib->find("twin-test")->ok());
        // (and as before releases: a commit, kept as it was said)
        CHECK(send(script, "github:example-pilot/twin-test@0123456789abcdef0123456789abcdef01234567 v1.0.0") == "ok\n");
        CHECK(has(list(), "from.twin-test: github:example-pilot/twin-test@0123456789abcdef0123456789abcdef01234567 v1.0.0\n"));
    }
    // Taken off: off the goggles' list too.
    {
        const std::string l = list();
        const size_t a = l.find("mod.ring-test: 1.0.0 ");
        const std::string mark = l.substr(a + 21, 8);
        CHECK(ask("mods: delete ring-test " + mark + "\n") == "ok\n");
        CHECK(!fs::exists(card + "/ring-test.zip") && !has(slurp(dir + "/.programs"), "ring-test") && !lib->find("ring-test"));
    }
    // A receiver without AR says it runs scripts only.
    pg.device = &kDevices[1];
    CHECK(has(list(), "engines: luau\n"));
    fs::remove_all(root);
}

int main(int argc, char** argv) {
    armod::Library::old_ways = true;                 // (mods as an older fpvOS had them: they are still in here, and still tested)
    const std::string only = argc > 1 ? argv[1] : "";
    if (!Process::possible()) { std::printf("armod_program_test: programs are not run on this kind of machine: nothing to test\n"); return 0; }
    const std::pair<const char*, void (*)()> parts[] = { { "sums", sums }, { "wire", wire }, { "package", package }, { "same", same },
                                                          { "processors", processors }, { "hostile", hostile }, { "library", allowed }, { "page", page } };
    for (const auto& p : parts)
        if (only.empty() || only == p.first) {
            const int before = fails;
            p.second();
            std::printf("%-8s %s\n", p.first, fails == before ? "ok" : "FAILED");
        }
    std::printf(fails ? "armod_program_test: %d FAILED\n" : "armod_program_test: ok\n", fails);
    return fails ? 1 : 0;
}
