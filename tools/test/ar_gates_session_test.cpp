// AR Gates (mods2/) in the goggles' whole session, over a course of the pilot's: COURSE turned to EASY, MEDIUM and HARD
// and back. While the mod flies one of its own, the goggles count no laps on the pilot's, their race panel is silent,
// the button records nothing and the map has the mod's gates; turned back, the pilot's course is raced as before.
// The flights are made up, at a made-up place.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

#include "armod/package.hpp"
#include "armod/script_game.hpp"
#include "modhost/host.hpp"
#include "tools/test/ar_pilot.hpp"

using namespace ar;
using namespace armod;
using ar_pilot::Pilot;

namespace {

int fails = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)

struct Flight {
    Session s;
    Scene scene;
    Extras x;
    Pilot q;
    std::string dir;
    int gates = 0, laps = 0, best = 0, flashed = 0, panel = 0, mapped = 0;

    explicit Flight(const std::shared_ptr<Package>& pkg) {
        char tmp[] = "/tmp/ar_gates_XXXXXX";
        dir = mkdtemp(tmp);
        SessionConfig c;
        c.lens = Lens::fisheye_hfov(1920, 1080, 127);
        c.library_dir = dir;
        s.configure(c);
        s.set_layers(true, false, true);
        auto src = std::make_shared<ScriptSource>();
        src->pkg = pkg;
        src->key = "ar-gates";
        src->run.all_walls = false;
        src->run.wait_load = true;
        src->run.box.answer_ms = 2000;
        src->run.box.late_s = 4;
        src->limits.frame_ms = 500;   // (what it does is looked at, not how fast this computer is)
        x.game = GameId::kMod;
        x.mod = src;
        x.map = true;
        course(0);
        s.set_map_box(40, 100, 200);
        s.set_need(0, Need::kNone, 14);
        s.gps(0, 12, 34, 2, 14, 0, 0);
    }
    ~Flight() { std::filesystem::remove_all(dir); }
    void course(int level) {
        x.options = { { "course", (double)level }, { "course_no", 1.0 }, { "ghost", 1.0 }, { "rabbit", 4.0 } };
        s.set_extras(x);
    }
    const ScriptGame& game() const { return static_cast<const ScriptGame&>(*s.games().game()); }
    bool run(const char* cmd) { std::string r; return s.command(q.t, cmd, &r); }
    void picture() {
        q.feed(s);
        s.frame(q.t, &scene);
        s.take_cues();
        base::SoundList l;
        s.take_sounds(&l);
        for (const base::SoundCmd& c : l)
            if (c.op == base::SoundCmd::kPlay) {
                const std::string n = c.name;
                gates += n.find("pass") != std::string::npos;
                laps += n.find("lap") != std::string::npos || n.find("best") != std::string::npos;
                best += n.find("best") != std::string::npos;
            }
        panel += scene.race.show && scene.race.gates > 0;
        flashed += !scene.race.flash.empty();
        mapped += scene.map.show;
    }
    void rest(double secs) { for (const double to = q.t + secs; q.t < to;) { q.to(q.p, 1, true); picture(); } }
    void go(const Vec3& to, double speed) { for (const double most = q.t + 40; norm(q.p - to) > 1.5 && q.t < most;) { q.to(to, speed); picture(); } }
    void up() { s.set_armed(q.t, true); go({ q.p.x, q.p.y, -10 }, 5); }
    void down() { go({ q.p.x, q.p.y, -1.6 }, 3); s.set_armed(q.t, false); rest(17); }
    // To what the mod puts up first, wherever it leads.
    void follow(int until, double speed, double most) {
        for (most += q.t; laps < until && q.t < most && !game().stopped();) {
            Vec3 at[4];
            const int n = s.games().game()->targets(at, 4);
            q.to(n ? at[0] : q.p, speed, !n);
            picture();
        }
    }
};

void level(const std::shared_ptr<Package>& pkg, int which) {
    static const char* const kNames[] = { "", "EASY", "MEDIUM", "HARD" };
    Flight f(pkg);
    f.rest(2);
    f.up();
    f.run("record");
    for (int i = 0; i < 3; i++) {
        f.go({ 30 * std::cos(2.1 * i), 30 * std::sin(2.1 * i), -10.0 - i }, 8);
        f.run("user1 press");
    }
    f.run("user1 hold");
    const std::string id = f.s.course_id();
    CHECK(!id.empty() && f.s.gates().size() == 3 && !f.s.own_course());
    f.follow(1, 8, 60);
    CHECK(f.laps == 1 && f.s.course_best() > 0 && f.panel > 0);
    f.down();
    const double pilots = f.s.course_best();
    const int had = f.s.race().laps();

    // One of the mod's own.
    f.course(which);
    f.go({ 0, 0, -1.6 }, 6);
    f.rest(1);
    CHECK(f.s.own_course());
    f.gates = f.laps = f.best = f.panel = f.flashed = f.mapped = 0;
    f.up();
    f.follow(1, 9, 160);
    CHECK(f.laps == 1 && f.gates >= 6);
    f.follow(2, 12, 160);                                          // (quicker: the best)
    CHECK(f.laps == 2 && f.best == 1);
    CHECK(f.panel == 0 && f.mapped > 1000);
    CHECK(!f.run("user1 press") && !f.s.recording());
    CHECK(f.run("user1 hold") && !f.s.recording());                // (as over any mod: its things hidden, and shown again)
    CHECK(f.run("user1 hold") && !f.s.recording());
    CHECK(f.s.own_course());
    CHECK(f.s.race().laps() == had && f.s.course_best() == pilots && f.s.course_id() == id && f.s.gates().size() == 3);
    const std::string said = f.game().best_text();
    CHECK(said.find(kNames[which]) != std::string::npos);
    const int gates = f.gates;
    f.run("race");                                                 // Down in the air: back to gate 1, and on
    f.follow(3, 12, 160);
    CHECK(f.laps == 3);
    const std::string best = f.game().best_text();
    f.go({ 0, 0, -10 }, 8);                                        // (home: from under the course it would be put elsewhere)
    f.down();
    f.up();                                                        // another flight: the same course, its best kept
    f.rest(4);
    CHECK(f.game().best_text() == best);
    if (which == 1) {
        f.follow(4, 10, 160);
        CHECK(f.laps == 4);
    }
    f.down();

    // The pilot's again.
    f.course(0);
    f.rest(1);
    CHECK(!f.s.own_course() && f.s.course_best() == pilots);
    f.panel = f.laps = 0;
    f.up();
    f.follow(1, 8, 80);
    CHECK(f.laps == 1 && f.panel > 0);
    CHECK(!f.game().stopped());
    if (f.game().stopped()) std::printf("  %s\n", f.game().vm().why_text().c_str());
    std::printf("  %-6s %d gates in two laps, best \"%s\", %.0f s flown\n", kNames[which], gates, said.c_str(), f.q.t);
}

// "Distance from the take-off" shorter than a ready made course needs: a smaller one, all of it nearer than that, and
// the same one, with its best, at the next flight.
void distance(const std::shared_ptr<Package>& pkg, double metres) {
    Flight f(pkg);
    f.x.area_m = metres;
    f.course(1);
    f.rest(2);
    f.up();
    double far = 0;
    for (const double most = f.q.t + 200; f.laps < 1 && f.q.t < most && !f.game().stopped();) {
        Vec3 at[4];
        const int n = f.s.games().game()->targets(at, 4);
        for (int i = 0; i < n; i++) far = std::max(far, std::hypot(at[i].x, at[i].y));
        f.q.to(n ? at[0] : f.q.p, 9, !n);
        f.picture();
    }
    CHECK(f.laps == 1 && far > 20 && far <= metres);
    const std::string best = f.game().best_text();
    f.go({ 0, 0, -10 }, 8);
    f.down();
    f.up();
    f.rest(6);
    CHECK(!best.empty() && f.game().best_text() == best);
    CHECK(!f.game().stopped());
    std::printf("  EASY within %.0f m: its farthest is %.0f m out, best \"%s\"\n", metres, far, best.c_str());
}

}  // namespace

int main(int argc, char** argv) {
#ifdef __APPLE__
    if (argc == 2 && !std::strcmp(argv[1], kModHostWord)) return modhost::run();
    char me[4096];
    uint32_t n = sizeof(me);
    if (_NSGetExecutablePath(me, &n) == 0) mod_host_file = me;
#endif
    auto pkg = std::make_shared<Package>();
    std::string why;
    CHECK(load_folder(std::string(ARMOD_MODS_DIR) + "/ar-gates", PackageLimits(), pkg.get(), &why));
    if (!why.empty()) std::printf("  %s\n", why.c_str());
    const int only = argc > 2 && !std::strcmp(argv[1], "level") ? std::atoi(argv[2]) : 0;
    for (int l = 1; l <= 3 && !fails; l++) if (!only || only == l) level(pkg, l);
    if (!only || only == 1) for (double m : { 80.0, 100.0 }) distance(pkg, m);
    std::printf("%s\n", fails ? "FAILED" : "all good");
    return fails ? 1 : 0;
}
