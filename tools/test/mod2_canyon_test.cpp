// Worlds' canyon (mods2/worlds), which is laid out on the ground before the take-off: what is known only after that -
// the field's number, a play area, a lower ceiling, a shorter Distance - is still kept to, and does not stop the mod.
// Flown by a made-up quad: no flight, no place.
//
//   mod2_canyon_test [number|area|ceiling|distance|same]
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

#ifdef __APPLE__
#include <mach-o/dyld.h>
#include "modhost/host.hpp"
#endif
#include "armod/library.hpp"
#include "armod/scene.hpp"
#include "armod/script_game.hpp"
#include "tools/test/ar_pilot.hpp"

using namespace armod;
using namespace ar;

static int fails = 0;
#define CHECK(x) do { if (!(x)) { std::printf("  %s:%d: %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)

static Area square(double half, double x, double y) {
    Area a;
    a.n = 4;
    a.c[0] = { x - half, y - half }; a.c[1] = { x - half, y + half }; a.c[2] = { x + half, y + half }; a.c[3] = { x + half, y - half };
    return a;
}

struct Flight {
    std::unique_ptr<ScriptGame> script;
    Field f;
    ar_pilot::Pilot q;

    explicit Flight(int number) {
        static const std::shared_ptr<Package> p = [] {
            auto o = std::make_shared<Package>();
            std::string why;
            if (!load_path(std::string(ARMOD_MODS2_DIR) + "/worlds", PackageLimits(), o.get(), &why)) { std::printf("  %s\n", why.c_str()); std::exit(1); }
            return o;
        }();
        ProgramRun run;
        run.all_walls = false;
        run.wait_load = true;
        run.box.answer_ms = 2000;
        run.box.late_s = 4;
        VmLimits slow;                                 // (what is looked at is what it does, not how fast this computer is)
        slow.frame_ms = 500;
        script.reset(new ScriptGame(p, slow, run));
        script->set_setting("world", 1);
        script->set_setting("canyon", number);
        f.known = true;
        f.radius = 120;
        script->moved(0, f);
    }
    void stand(double secs) { for (int i = 0; i < secs * 100; i++) { q.to({ q.p.x, q.p.y, 0 }, 1, true); script->rest(q.t, q.pose(), f); } }
    void fly(double secs) { for (int i = 0; i < secs * 100 && !script->stopped(); i++) { q.to({ 0, 0, -30 }, 6, true); script->step(q.t, q.pose(), f); } }
    void land() { q.p.z = 0; q.v = Vec3(); script->landed(q.t); stand(0.2); }
    // Up, and long enough for one that is laid out in the air.
    bool up() {
        const bool there = !script->stopped() && script->scene()->count() > 10;
        if (script->stopped()) std::printf("  %s\n", script->vm().why_text().c_str());
        return there;
    }
    // What stands farthest: from the take-off, over it, and out of the play area (0: all of it is in).
    void reach(double* out, double* high, double* past) {
        *out = *high = *past = 0;
        Scene s;
        const Lens lens = Lens::fisheye_hfov(1920, 1080, 170);
        for (int yaw = 0; yaw < 360; yaw += 60)
            for (int tip = -60; tip <= 60; tip += 60) {
                ar_pilot::Pilot eye = q;
                eye.yaw = yaw;
                eye.pitch = tip;
                Pen pen(lens, eye.pose(), 0.5f, &s.mesh);
                for (const ModScene::Placed& p : script->scene()->place(q.t, pen, 1 << 30)) {
                    if (p.model->part.empty()) continue;
                    for (const auto& part : p.model->part)
                        for (const auto& v : part.v) {
                            const Vec3 at = p.pos + rotate(p.turn, Vec3{ v.p[0], v.p[1], v.p[2] } * p.size);
                            *out = std::max(*out, std::hypot(at.x, at.y));
                            *high = std::max(*high, -at.z);
                            if (f.bounded()) *past = std::max(*past, f.play.at_least(at, 0) ? 0.0 : 1.0);
                        }
                }
            }
    }
};

// The field gets its number some pictures after the take-off, the canyon standing already.
static void number() {
    for (double after : { 0.05, 1.0, 3.0, 12.0 }) {
        Flight a(3);
        a.stand(8);
        a.fly(after);
        a.script->set_place(a.q.t, 7, Vec3());
        a.fly(8);
        CHECK(a.up());
    }
}

static void area() {
    Flight a(3);
    a.stand(8);                                            // laid out for open ground
    a.f.play.set(square(70, 40, 0));
    a.script->moved(a.q.t, a.f);                           // (made, or read from the card)
    a.fly(14);
    CHECK(a.up());
    double out, high, past;
    a.reach(&out, &high, &past);
    CHECK(past == 0);
    // And in the air, the first one standing: another in the area.
    Flight b(3);
    b.stand(8);
    b.fly(6);
    CHECK(b.up());
    b.f.play.set(square(70, 40, 0));
    b.script->moved(b.q.t, b.f);
    b.fly(14);
    CHECK(b.up());
    b.reach(&out, &high, &past);
    CHECK(past == 0);
}

static void ceiling() {
    Flight a(3);
    a.stand(8);
    a.fly(8);
    double out, high, past;
    a.reach(&out, &high, &past);
    CHECK(a.up() && high > 30);
    for (int kept = 0; kept < 2; kept++) {                 // laid out on the ground; and kept from the flight before
        Flight b(3);
        b.stand(8);
        if (kept) { b.fly(8); b.land(); }
        b.f.limit = high - 1;
        b.fly(14);
        const double top = b.f.top();
        if (b.script->scene()->count() > 10) { b.reach(&out, &high, &past); CHECK(high <= top + 0.5); }
        CHECK(!b.script->stopped());
        high = b.f.limit + 1;
    }
}

static void distance() {
    Flight a(3);
    a.stand(8);
    a.f.radius = 75;
    a.fly(14);
    CHECK(!a.script->stopped());
    double out, high, past;
    a.reach(&out, &high, &past);
    CHECK(out <= 75 + 1);
}

// Nothing changed: it is up at once, and it is the same one at the next flight.
static void same() {
    Flight a(3);
    a.stand(8);
    a.fly(1.5);
    CHECK(a.up());
    a.script->set_place(a.q.t, 7, Vec3());
    a.fly(5);
    a.land();
    a.stand(1);
    a.fly(1.5);
    CHECK(a.up());
}

int main(int argc, char** argv) {
#ifdef __APPLE__
    if (argc == 2 && !std::strcmp(argv[1], kModHostWord)) return modhost::run();
    char me[4096];
    uint32_t n = sizeof(me);
    if (_NSGetExecutablePath(me, &n) == 0) mod_host_file = me;
#endif
    const std::string only = argc > 1 ? argv[1] : "";
    struct { const char* name; void (*fn)(); } parts[] = { { "number", number }, { "area", area }, { "ceiling", ceiling }, { "distance", distance }, { "same", same } };
    for (const auto& p : parts) {
        if (!only.empty() && only != p.name) continue;
        const int was = fails;
        p.fn();
        std::printf("%s: %s\n", p.name, fails == was ? "ok" : "FAILED");
    }
    return fails ? 1 : 0;
}
