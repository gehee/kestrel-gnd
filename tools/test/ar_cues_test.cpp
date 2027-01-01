// The pilot's button as Lockdown's trigger, by the session as the goggles drive it; and what the games are heard to
// do (ar/cue): each thing that happens once, in the C++ games and in AR Gates. (The games that are scripts: armod_scene_test
// and armod_test.) Made-up presses and flights.
//
//   ar_cues_test [sounds | trigger | rate | gates | bando | rock | canyon | script]
#include <cstdlib>
#include <unistd.h>

#include "ar/bando.hpp"
#include "ar/user_button.hpp"
#include "tools/test/armod_helpers.hpp"

namespace {

constexpr CueSet bits() { return 0; }
template <class... C> constexpr CueSet bits(Cue a, C... more) { return cue_bit(a) | bits(more...); }
int count(CueSet s) { return __builtin_popcount(s); }

void sounds() {
    for (int i = 0; i < kCueCount; i++) {
        CHECK(cue_named(kCueNames[i]) == i);
    }
    CHECK(cue_named("nothing") < 0 && cue_first(0) < 0 && cue_first(bits(Cue::kShot, Cue::kHit)) == (int)Cue::kHit);
}

// The session as the goggles drive it: the button's state, the fixes, the picture (hud/osd_ar.cpp).
struct Rig {
    Session s;
    Pilot q;
    Scene scene;
    UserButton button;
    Extras x;
    bool down = false, heard = true, was_held = false;
    std::string reply;
    CueSet cues = 0;                  // of the last step
    int n[kCueCount] = {};            // of all
    // Who fires, as the panel gives it: the built-in game by name, the mod's script by its option's id.
    void choose(int fire) { x.lockdown_fire = fire; x.options = { { "fire", (double)fire } }; }
    explicit Rig(GameId game, bool script = false, int fire = 0) {
        SessionConfig c;
        c.lens = Lens::fisheye_hfov(1920, 1080, 127);
        s.configure(c);
        s.set_layers(false, false, false);
        x.game = game;
        choose(fire);
        if (script) {
            auto src = std::make_shared<ScriptSource>();
            src->pkg = builtin("lockdown");
            src->key = "lockdown";
            src->run.wait_load = true;      // (a test waits for the script: no picture is owed here)
            src->run.box.answer_ms = 2000;
            x.mod = src;
        }
        s.set_extras(x);
        s.set_need(0, Need::kNone, 14);
    }
    void run(const char* cmd) { std::string r; s.command(q.t, cmd, &r); if (!r.empty()) reply = r; }
    void step(bool draw = false) {
        q.feed(s);
        switch (button.step(heard, down, (uint64_t)(q.t * 1e6))) {
        case UserButton::kDown: run("user1 down"); break;
        case UserButton::kPress: run("user1 press"); break;
        case UserButton::kHold: run("user1 hold"); break;
        default: break;
        }
        if (was_held && !button.held()) run("user1 up");
        was_held = button.held();
        s.frame(q.t, draw ? &scene : nullptr);
        cues = s.take_cues();
        {   // the same is said as sounds to be played, each once, by the cue's own name
            base::SoundList l;
            s.take_sounds(&l);
            CueSet same = 0;
            for (const base::SoundCmd& c : l)
                if (c.op == base::SoundCmd::kPlay) same |= cue_bit((Cue)std::max(0, cue_named(c.name)));
            CHECK(same == cues);
        }
        for (int i = 0; i < kCueCount; i++) n[i] += cues >> i & 1;
    }
    int heard_of(Cue c) const { return n[(int)c]; }
    void rest(double sec) { for (const double to = q.t + sec; q.t < to;) { q.to(q.p, 1, true); step(); } }
    void hold(double sec) { down = true; rest(sec); down = false; }
    void take_off() {
        for (int i = 0; i < 300; i++) { q.to({}, 1, true); step(); }
        s.set_armed(q.t, true);
        while (-q.p.z < 9) { q.to({ 0, 0, -10 }, 5); step(); }
        rest(1);
    }
    GameText says() { step(true); return scene.game; }
};

// The button with the script Lockdown is on the goggles, and with the built-in game.
void trigger() {
    for (const bool script : { true, false }) {
        {   // It fires by itself, as ever: the button puts everything up anew, and fires nothing.
            Rig r(GameId::kLockdown, script);
            CHECK(!r.s.games().game()->takes_trigger());
            r.take_off();
            CHECK(!std::strstr(r.says().sub, "USER1"));
            r.reply.clear();
            const int shots = r.heard_of(Cue::kShot);
            r.hold(0.3);
            r.rest(0.2);
            CHECK(!r.reply.empty() && r.heard_of(Cue::kShot) == shots);
            r.reply.clear();
            r.hold(2.5);
            r.rest(0.2);
            CHECK(r.reply.empty());
        }
        Rig r(GameId::kLockdown, script, 1);
        CHECK(r.s.games().game()->takes_trigger());
        CHECK(std::strstr(r.says().sub, "HOLD USER1"));
        r.s.set_button(false);                               // Betaflight has none: said, and in amber
        CHECK(std::strstr(r.says().sub, "NO USER1") && r.scene.game.warn);
        r.s.set_button(true);
        CHECK(std::strstr(r.says().sub, "HOLD USER1") && !r.scene.game.warn);
        r.take_off();
        // Not pressed, nothing is fired, with a machine in the sight or not.
        for (int i = 0; i < 1500; i++) { r.q.yaw += 1; r.q.to(r.q.p, 1, true); r.step(); }
        CHECK(!r.heard_of(Cue::kShot));
        r.reply.clear();
        // A press is a shot, at the picture after it.
        const int before = r.heard_of(Cue::kShot);
        r.down = true;
        r.rest(0.005);
        CHECK(r.cues & cue_bit(Cue::kShot));
        r.down = false;
        r.rest(0.5);
        CHECK(r.heard_of(Cue::kShot) == before + 1);
        // One that is let go of before there was a picture is one too.
        r.run("user1 down");
        r.run("user1 up");
        r.rest(0.5);
        CHECK(r.heard_of(Cue::kShot) == before + 2);
        // Held it goes on, every 0.14 s and into 0.15 of the pictures', and no longer than it is held.
        r.hold(1.0);
        r.rest(0.5);
        const int held = r.heard_of(Cue::kShot) - before - 2;
        CHECK(held == 7 || held == 8);
        // Held for as long as finishes a course elsewhere: nothing but shots, and nothing put up anew.
        r.rest(3);                                           // (loaded again)
        const int more = r.heard_of(Cue::kShot);
        r.hold(2.6);
        r.rest(0.3);
        CHECK(r.heard_of(Cue::kShot) - more >= 17 && r.reply.empty());
        // The link lost with it down: it is let go.
        r.rest(3);
        r.down = true;
        r.rest(0.5);
        r.heard = false;
        r.step();
        const int lost = r.heard_of(Cue::kShot);
        r.rest(1);
        CHECK(r.heard_of(Cue::kShot) == lost);
        r.heard = true;                                      // and heard again, still down: no press
        r.rest(1);
        CHECK(r.heard_of(Cue::kShot) == lost);
        r.down = false;
        r.rest(0.3);
        // The panel: by itself again while it is held. The button is what it was once it is let go.
        r.down = true;
        r.rest(0.2);
        r.choose(0);
        r.s.set_extras(r.x);
        r.down = false;
        r.reply.clear();
        r.rest(0.3);
        CHECK(!r.s.games().game()->takes_trigger() && r.reply.empty());
        r.hold(0.3);
        r.rest(0.2);
        CHECK(!r.reply.empty());
        // A play area being made has the button first.
        r.choose(1);
        r.s.set_extras(r.x);
        CHECK(r.s.command(r.q.t, "area new", &r.reply));
        const int shots = r.heard_of(Cue::kShot);
        r.hold(0.3);
        r.rest(0.2);
        CHECK(r.reply == "corner 1" && r.heard_of(Cue::kShot) == shots);
    }
    // Another game has the button as it always did.
    Rig p(GameId::kPopup, false, 1);
    CHECK(!p.s.games().game()->takes_trigger());
    p.take_off();
    p.reply.clear();
    p.hold(0.3);
    p.rest(0.2);
    CHECK(!p.reply.empty());
    // What was recorded with it plays back the same.
    char path[] = "/tmp/ar_cues_XXXXXX";
    const int fd = mkstemp(path);
    CHECK(fd >= 0);
    int fired = 0;
    {
        Rig r(GameId::kLockdown, false, 1);
        FILE* o = fdopen(fd, "w");
        r.s.record(o);
        r.take_off();
        r.hold(0.3);                                         // (the heading is not known yet: nothing is out, and no shot is kept for later)
        CHECK(!r.heard_of(Cue::kShot));
        for (int i = 0; i < 1500; i++) { r.q.to({ 25 * std::cos(i * 0.004), 25 * std::sin(i * 0.004), -10 }, 8); r.step(); }
        CHECK(!r.heard_of(Cue::kShot));
        r.hold(0.8);
        r.rest(0.4);
        fired = r.heard_of(Cue::kShot);
        r.s.record(nullptr);
        std::fclose(o);
    }
    Session s;
    FILE* in = std::fopen(path, "r");
    char l[1024];
    double t;
    int ons = 0, offs = 0;
    while (std::fgets(l, sizeof(l), in)) {
        ons += std::strstr(l, "trigger on") != nullptr;
        offs += std::strstr(l, "trigger off") != nullptr;
        if (l[0] != '#') CHECK(s.play(l, &t));
    }
    std::fclose(in);
    std::remove(path);
    if (fired < 5 || ons != 2 || offs != 2) std::printf("  recorded: %d shots, %d on, %d off\n", fired, ons, offs);
    CHECK(fired >= 5 && ons == 2 && offs == 2);
}

// The gun by itself: how fast, when it is empty, what a shot at nothing costs, and AUTO not touched by the button.
void rate() {
    auto fly = [](int fire, bool held, int* shots, int* empty, double secs) {
        Games gs;
        gs.set(GameId::kLockdown, 3);
        Lockdown& g = static_cast<Lockdown&>(*gs.game());
        g.set_option(0, "fire", fire);
        Field f = field();
        Pilot q;
        std::string trace;
        double last = -1;
        for (bool was = false; q.t < secs;) {
            ar_pilot::fly_lockdown(q, g, { 20, 0, -10 });
            g.trigger(held);
            g.step(q.t, q.pose(), f);
            const CueSet c = g.take_cues();
            if (c & cue_bit(Cue::kShot)) {
                CHECK(last < 0 || q.t - last >= Lockdown::kEveryS - 1e-9);
                CHECK(!was || !g.reloading());               // (none while it reloads)
                last = q.t;
                (*shots)++;
            }
            if (g.reloading() && !was) (*empty) += g.shots() == 0;
            was = g.reloading();
            char b[80];
            std::snprintf(b, sizeof(b), "%x %d %d %d;", c, g.shots(), g.score(), g.health());
            trace += b;
        }
        return trace;
    };
    int a = 0, ae = 0, b = 0, be = 0, c = 0, ce = 0, d = 0, de = 0;
    CHECK(fly(0, false, &a, &ae, 60) == fly(0, true, &b, &be, 60) && a > 30);
    fly(1, false, &c, &ce, 60);
    CHECK(c == 0);
    fly(1, true, &d, &de, 60);
    CHECK(d > a && de >= 10);                                // held all the time: 20 shots, 1.5 s, 20 shots
    std::printf("  lockdown, 60 s: %d shots by itself, %d with the button held (%d times empty)\n", a, d, de);
}

void gates() {
    Rig r(GameId::kNone);
    r.s.set_layers(true, false, false);
    std::vector<GateNed> g(5);
    for (int i = 0; i < 5; i++) {
        const double a = 2 * kPi * i / 5;
        g[(size_t)i].c = { 45 * std::cos(a), 45 * std::sin(a), -10 };
        g[(size_t)i].size = 6;
    }
    smooth_headings(&g);
    r.s.set_gates(g, 0);
    r.take_off();
    double speed = 7;
    while (r.s.race().laps() < 5 && r.q.t < 400) {
        const int lap = r.s.race().laps();
        speed = lap == 0 ? 7 : lap == 1 ? 9.5 : lap == 2 ? 6 : 7.5;   // the first; better; two that are not
        r.q.to(r.s.gates()[(size_t)r.s.race().next_gate()].c, speed);
        r.step();
        CHECK(count(r.cues) <= 1);
    }
    std::printf("  AR Gates: %d laps: %d go, %d gates, %d laps heard, %d best\n", r.s.race().laps(), r.heard_of(Cue::kGo), r.heard_of(Cue::kPass), r.heard_of(Cue::kLap), r.heard_of(Cue::kBest));
    CHECK(r.s.race().laps() == 5 && r.heard_of(Cue::kGo) == 1 && r.heard_of(Cue::kBest) == 1 && r.heard_of(Cue::kLap) == 4);
    CHECK(r.heard_of(Cue::kPass) == 5 * 4);   // (the first is the line)
}

// A C++ game flown through a session: `happened` says, a picture at a time, how many sounds of which there should be.
template <class G, class Fly>
void bando_or_rock(GameId id, const char* name, Fly fly, int (G::*walls)() const) {
    int passed = 0, hit = 0, best = 0, bonus = 0;
    const CueSet good = bits(Cue::kPass, Cue::kPoint, Cue::kBonus, Cue::kBest);
    for (uint32_t seed = 1; seed <= 3; seed++) {
        Games gs;
        gs.set(id, seed);
        G& g = static_cast<G&>(*gs.game());
        g.show_at_once();   // (the wave it comes up with is ar_wave_test's)
        Field f = field();
        Pilot q;
        for (int flight = 0; flight < 2; flight++) {
            int bests = 0;
            const int had = g.best();
            for (const double until = q.t + 130; q.t < until;) {
                fly(q, g, until - q.t);
                const int p0 = g.passed(), w0 = (g.*walls)(), s0 = g.score();
                f.flown.add(q.p);
                g.step(q.t, q.pose(), f);
                const CueSet c = g.take_cues();
                const int p = g.passed() - p0, w = (g.*walls)() - w0;
                if (p < 0 || w < 0) { CHECK(!c); continue; }  // (a flight begins)
                CHECK(count(c & good) == std::min(p, 1) || p > 1);
                CHECK(((c & cue_bit(Cue::kCrash)) != 0) == (w > 0) && !(c & ~(good | cue_bit(Cue::kCrash))));
                if (c & cue_bit(Cue::kBest)) { bests++; CHECK(had > 0 && s0 <= had && g.score() > had); }
                passed += p;
                hit += w;
                bonus += (c & cue_bit(Cue::kBonus)) != 0;
            }
            CHECK(bests == (had > 0 && g.score() > had));
            best += bests;
            g.landed(q.t);
            CHECK(!g.take_cues());
            q = Pilot{ q.t };
            q.k = (int)std::lround(q.t * 100);
        }
    }
    std::printf("  %s: %d through (%d with more), %d into it, a best beaten %d times\n", name, passed, bonus, hit, best);
    CHECK(passed > 10 && hit > 0);
}

void bando() {
    bando_or_rock<Bando>(GameId::kBando, "Bando", [](Pilot& q, const Bando& g, double) {
        // Before the lit gap, in through it and on through the building: out again by an opening or not.
        static int leg = 0;
        static Vec3 at, way;
        if (!g.up() || g.lit() < 0) { leg = 0; q.to({ 0, 0, -10 }, 6); return; }
        const Bando::Gap& gap = g.gap(g.lit());
        if (!leg) { at = g.middle(gap); way = g.normal(gap); leg = 1; }
        const Vec3 to = leg == 1 ? at + way * 9 : leg == 2 ? at - way * 3 : at - way * 30;
        q.to(to, leg == 1 ? 8 : 5, leg == 1);
        if (norm(q.p - to) < 1) leg = leg == 3 ? 0 : leg + 1;
    }, &Bando::walls);
}
void rock() {
    bando_or_rock<SkyRock>(GameId::kSkyRock, "Floating Island", [](Pilot& q, const SkyRock& g, double left) {
        if (left < 15 && g.up()) q.to(g.middle(), 9); else ar_pilot::fly_rock(q, g, 11);   // (and into it, at the end)
    }, &SkyRock::hits);
}

void canyon() {
    Games gs;
    gs.set(GameId::kCanyon, 3);
    Canyon& g = static_cast<Canyon&>(*gs.game());
    g.set_option(0, "canyon", 21);
    Field f = field();
    Pilot q;
    int n[kCueCount] = {}, hits = 0, found = 0, runs = 0, clean = 0, off = 0;
    while (q.t < 260) {
        ar_pilot::fly_canyon(q, g, q.t > 90 && q.t < 150 ? 8 : 6);
        if (q.t > 235) q.to(q.p + Vec3{ 3, 0, 4 }, 8);       // down into it
        const int h0 = g.hits(), f0 = g.found(), r0 = g.runs(), c0 = g.clean_narrows();
        const double best = g.best_s();
        f.flown.add(q.p);
        g.step(q.t, q.pose(), f);
        const CueSet c = g.take_cues();
        for (int i = 0; i < kCueCount; i++) n[i] += c >> i & 1;
        if (g.hits() < h0 || g.runs() < r0) continue;
        const bool ran = g.runs() > r0;
        off += ((c & cue_bit(Cue::kCrash)) != 0) != (g.hits() > h0);
        off += ((c & bits(Cue::kDone, Cue::kBest)) != 0) != ran;
        off += ((c & cue_bit(Cue::kBest)) != 0) != (ran && best > 0 && g.last_s() < best);
        off += (g.found() > f0) && !(c & cue_bit(Cue::kBonus));
        off += (g.clean_narrows() > c0) && !(c & bits(Cue::kPoint, Cue::kBonus));
        hits += g.hits() - h0; found += g.found() - f0; runs += g.runs() - r0; clean += g.clean_narrows() - c0;
    }
    auto of = [&](Cue c) { return n[(int)c]; };
    std::printf("  Sky Canyon: %d runs (%d go, %d done, %d best, %d over), %d hits, %d found, %d narrows clean\n", runs, of(Cue::kGo), of(Cue::kDone), of(Cue::kBest), of(Cue::kOver), hits, found, clean);
    CHECK(!off && runs >= 2 && hits > 0 && of(Cue::kGo) >= runs && of(Cue::kGo) <= runs + of(Cue::kOver) + 1);
}

// A mod's own: the names there are, one that is not, and the button.
void script() {
    auto game = [](const std::string& lua, Games* gs) {
        auto p = std::make_shared<Package>();
        std::string why;
        const std::string json = R"({"format":1,"kind":"ar-game","id":"noise","name":"NOISE","version":"1.0.0","author":"T","licence":"MIT","engine":"luau","api":"2.0",)"
                                 R"("devices":["soc:rk3568"],"plays":["gps"],"card":{"help":"Made up."},"uses":["sound","button"],"ready":"GO","how":["GO"]})";
        char d[] = "/tmp/ar_cues_XXXXXX";
        const std::string dir = mkdtemp(d);
        for (const auto& [name, text] : { std::pair<std::string, std::string>{ "/mod.json", json }, { "/main.luau", lua } }) {
            FILE* o = std::fopen((dir + name).c_str(), "w");
            std::fputs(text.c_str(), o);
            std::fclose(o);
        }
        CHECK(load_folder(dir, PackageLimits(), p.get(), &why));
        if (!why.empty()) std::printf("  %s\n", why.c_str());
        for (const char* n : { "/mod.json", "/main.luau", "" }) std::remove((dir + n).c_str());
        auto src = std::make_shared<ScriptSource>();
        src->pkg = p;
        src->key = "noise";
        src->run.wait_load = true;      // (a test waits for the script: no picture is owed here)
        src->run.box.answer_ms = 2000;
        gs->set(GameId::kMod, 1, src);
        return static_cast<ScriptGame*>(gs->game());
    };
    Games gs;
    ScriptGame* g = game("local m, was = {}, false\nsound.play(\"go\")\nbutton.claim(true)\n"
                         "function m.start() sound.play(\"go\") end\n"
                         "function m.update() if button.down and not was then sound.play(\"shot\") sound.play(\"shot\") end was = button.down end\n"
                         "function m.settings_changed() if button.missing then button.claim(false) end end\nreturn m\n", &gs);
    CHECK(!g->stopped() && g->takes_trigger() && !g->take_cues());   // (as it loads nothing has happened)
    Pilot q;
    const Field f = field();
    int go = 0, shot = 0;
    for (int i = 0; i < 1000; i++) {
        q.to({ 0, 0, -10 }, 5);
        if (i == 600) g->trigger(true);
        if (i == 700) g->trigger(false);
        if (i == 800) { g->trigger(true); g->trigger(false); }
        g->step(q.t, q.pose(), f);
        const CueSet c = g->take_cues();
        go += c == cue_bit(Cue::kGo);
        shot += c == cue_bit(Cue::kShot);
    }
    CHECK(go == 1 && shot == 2);
    g->set_button(q.t, false);
    CHECK(!g->takes_trigger() && !g->stopped());
    Games other;
    g = game("local m = {}\nfunction m.start() sound.play(\"moo\") end\nreturn m\n", &other);
    for (int i = 0; i < 600; i++) { q.to({ 0, 0, -10 }, 5); g->step(q.t, q.pose(), f); }
    CHECK(g->stopped() && g->vm().why_text().find("there is no sound \"moo\"") != std::string::npos && !g->takes_trigger());
}

}  // namespace

int main(int argc, char** argv) {
    const std::string only = argc > 1 ? argv[1] : "";
    const std::pair<const char*, void (*)()> all[] = { { "sounds", sounds }, { "trigger", trigger }, { "rate", rate }, { "gates", gates }, { "bando", bando }, { "rock", rock }, { "canyon", canyon }, { "script", script } };
    for (const auto& [name, fn] : all) {
        if (!only.empty() && only != name) continue;
        const int before = fails;
        fn();
        std::printf("%s: %s\n", name, fails == before ? "ok" : "FAILED");
    }
    return fails != 0;
}
