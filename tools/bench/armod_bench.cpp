// armod_bench: what a game costs a picture as a mod's script, against the same game built in.
//
// Each game that is both (Pop-up Gates, Snake) is flown by a made-up quad for some minutes, once
// as the C++ game and once as its mod; each picture's step (the rules), draw (its things, into a
// mesh) and text are timed. Run on the receiver itself (from /tmp: it changes nothing there):
//   armod_bench [seconds, 180] [folder of another mod, flown too]
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "ar/draw.hpp"
#include "ar/field.hpp"
#include "ar/games.hpp"
#include "ar/scene.hpp"
#include "armod/library.hpp"
#include "armod/package.hpp"
#include "armod/script_game.hpp"
#include "tools/test/ar_pilot.hpp"

using namespace ar;
using ar_pilot::Pilot;

namespace {
double now_us() { return std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

struct Cost {
    std::vector<float> us;
    void add(double v) { us.push_back((float)v); }
    void say(const char* what) {
        std::sort(us.begin(), us.end());
        double sum = 0;
        for (float v : us) sum += v;
        const size_t n = us.size();
        std::printf("    %-6s mean %7.2f   median %7.2f   99%% %7.2f   worst %8.2f us\n", what, sum / n, us[n / 2], us[n * 99 / 100], us[n - 1]);
    }
    double mean() const { double s = 0; for (float v : us) s += v; return s / us.size(); }
};

// One game flown: to its targets for most of it, then staying, then out of the field and back.
double fly(const char* what, Game& g, double seconds, uint32_t seed, int* passed) {
    Field f;
    f.known = true;
    f.radius = 120;
    f.limit = 120;
    const Lens lens = Lens::fisheye_hfov(1920, 1080, 150);
    SceneState st;
    Pilot q;
    Cost step, draw, text, all;
    Mesh2D mesh;
    GameText said;
    (void)seed;
    int seen = 0;
    Vec3 last{ 1e9, 0, 0 };
    size_t verts = 0;
    while (q.t < seconds) {
        Vec3 to;
        const bool has = g.targets(&to, 1) > 0;
        if (has && norm(to - last) > 1e-9) { last = to; seen++; }
        const double part = std::fmod(q.t, 60);
        if (-q.p.z < 9.5 && q.t < 4) q.to({ q.p.x, q.p.y, -10 }, 6);
        else if (part < 40 && has) q.to(to, 12);
        else if (part < 48) q.to(q.p, 1, true);
        else if (part < 54) q.to({ f.radius + 60, 0, -10 }, 15);
        else q.to({ 0, 0, -10 }, 12);
        f.flown.add(q.p);
        const Pose pose = q.pose();
        const double t0 = now_us();
        g.step(q.t, pose, f);
        const double t1 = now_us();
        mesh.v.clear();
        g.draw(q.t, Pen(lens, pose, 0.5f, &mesh), st);
        const double t2 = now_us();
        g.text(q.t, true, &said);
        const double t3 = now_us();
        step.add(t1 - t0); draw.add(t2 - t1); text.add(t3 - t2); all.add(t3 - t0);
        verts = std::max(verts, mesh.v.size() / 6);
    }
    std::printf("  %s: %zu pictures, %d targets, %zu corners drawn at the most\n", what, all.us.size(), seen, verts);
    step.say("rules"); draw.say("draw"); text.say("text"); all.say("all");
    if (passed) *passed = seen;
    return all.mean();
}
}  // namespace

int main(int argc, char** argv) {
    const double seconds = argc > 1 ? std::atof(argv[1]) : 180;
    armod::Library lib;
    lib.load_builtin();
    struct Both { const char* id; GameId game; };
    for (const Both& b : { Both{ "popup-gates", GameId::kPopup }, Both{ "snake", GameId::kSnake }, Both{ "coin-run", GameId::kCoins },
                           Both{ "freestyle-playground", GameId::kTower }, Both{ "air-race", GameId::kAirRace }, Both{ "lockdown", GameId::kLockdown } }) {
        const armod::Mod* m = lib.find(b.id);
        if (!m || !m->source) { std::printf("%s: not a script in this build\n", b.id); continue; }
        std::printf("%s\n", b.id);
        Games built, mod;
        built.set(b.game, 7);
        mod.set(GameId::kMod, 7, m->source);
        int ta = 0, tb = 0;
        const double a = fly("built in (C++)", *built.game(), seconds, 7, &ta);
        const double s = fly("as a mod (Luau)", *mod.game(), seconds, 7, &tb);
        armod::ScriptGame& sg = static_cast<armod::ScriptGame&>(*mod.game());
        std::printf("  the mod: %+.2f us a picture (%.4f%% of a 60 Hz picture's 16 667 us); %d steps at the most of %d; %zu KB at the most%s%s\n", s - a, (s - a) / 16667 * 100,
                    sg.vm().worst(), sg.vm().limits().frame_steps, sg.vm().peak() >> 10, sg.stopped() ? "; STOPPED" : "", ta == tb ? "" : "; NOT THE SAME FLIGHT");
    }
    if (argc > 2) {
        auto pkg = std::make_shared<armod::Package>();
        std::string why;
        if (!armod::load_path(argv[2], armod::PackageLimits(), pkg.get(), &why)) { std::printf("%s: %s\n", argv[2], why.c_str()); return 1; }
        const armod::Mod m = armod::Library::make(pkg, false, armod::VmLimits());
        if (!m.source) { std::printf("%s: %s\n", argv[2], m.detail.c_str()); return 1; }
        std::printf("%s\n", m.id.c_str());
        Games mod;
        mod.set(GameId::kMod, 7, m.source);
        fly("as a mod (Luau)", *mod.game(), seconds, 7, nullptr);
        armod::ScriptGame& sg = static_cast<armod::ScriptGame&>(*mod.game());
        std::printf("  %d steps at the most of %d; %zu KB at the most%s\n", sg.vm().worst(), sg.vm().limits().frame_steps, sg.vm().peak() >> 10, sg.stopped() ? "; STOPPED" : "");
    }
    return 0;
}
