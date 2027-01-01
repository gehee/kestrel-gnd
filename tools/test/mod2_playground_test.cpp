// Freestyle Playground (mods2/freestyle-playground) at each HEIGHT and LEVEL: where its stations stand, that a dive, a
// trick and a loop are judged the same up there, and that each line at a structure counts and nothing else does. Flown by a made-up quad: no flight, no place, nobody's name.
//
//   mod2_playground_test            every part
//   mod2_playground_test dives      one of: heights, dives, tricks, ceiling, hill, change, button, room, levels, lines, wrong, raised, little, in_world
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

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
static bool near(double a, double b) { return std::fabs(a - b) < 0.02; }
static bool has(const char* s, const char* w) { return std::strstr(s, w) != nullptr; }

constexpr int kHeights[] = { 30, 40, 50, 60 };
constexpr int kDefault = 50;
// The stations' own heights, before all of it is lifted.
constexpr double kTop = 26, kLowRing = 8, kBox = 16, kGate = 9, kFloor = 3;

static Field open_field(double ceiling = 0) {
    Field f;
    f.known = true;
    f.radius = 120;
    f.limit = ceiling;
    return f;
}

// The mod and a quad that flies it.
struct Flight {
    std::unique_ptr<ScriptGame> script;
    Game& g;
    Field f;
    ar_pilot::Pilot q;
    Vec3 tower, box, gate;                             // the top ring, and the middles (NED)
    int up = 0;                                        // stations
    std::string flash;                                 // the last thing said large
    bool pull_out = false;

    static std::unique_ptr<ScriptGame> make() {
        static const std::shared_ptr<Package> p = [] {
            auto o = std::make_shared<Package>();
            std::string why;
            if (!load_path(std::string(ARMOD_MODS2_DIR) + "/freestyle-playground", PackageLimits(), o.get(), &why)) { std::printf("  %s\n", why.c_str()); std::exit(1); }
            return o;
        }();
        ProgramRun run;
        run.all_walls = false;
        run.wait_load = true;
        run.box.answer_ms = 2000;
        run.box.late_s = 4;
        VmLimits slow;                                 // (what is looked at is what it says, not how fast this computer is)
        slow.frame_ms = 500;
        return std::unique_ptr<ScriptGame>(new ScriptGame(p, slow, run));
    }
    // height 0: what the pilot has who never chose.
    explicit Flight(int height, const Field& field = open_field(), int level = 0) : script(make()), g(*script), f(field) {
        if (level) script->set_setting("level", level);
        if (height) script->set_setting("height", height);
        for (int i = 0; i < 20; i++) stand();
        take_off();
    }
    void stand() { q.to({ q.p.x, q.p.y, 0 }, 1, true); g.rest(q.t, q.pose(), f); }
    void step() {
        g.step(q.t, q.pose(), f);
        GameText s;
        g.text(q.t, true, &s);
        if (s.flash[0]) flash = s.flash;
        pull_out = pull_out || !std::strcmp(s.title, "PULL OUT");
    }
    void take_off() {
        for (int i = 0; i < 300; i++) { q.to({ 0, 0, -12 }, 6, true); step(); }
        look();
    }
    void land() {
        q.p.z = 0;
        g.landed(q.t);
        for (int i = 0; i < 20; i++) stand();
    }
    // The stations are the dots on the map; from the highest: tower, box, gate.
    void look() {
        Vec3 at[8];
        up = g.targets(at, 8);
        std::sort(at, at + up, [](const Vec3& a, const Vec3& b) { return a.z < b.z; });
        if (up > 0) tower = at[0];
        if (up > 1) box = at[1];
        if (up > 2) gate = at[2];
    }
    // At once somewhere else, and long enough that no two stations are one chain.
    void put(const Vec3& p) {
        for (int i = 0; i < 1300; i++) { q.p = p; q.v = Vec3(); q.t = ++q.k * 0.01; step(); }
        flash.clear();
        pull_out = false;
    }
    void move(const Vec3& to, double speed) {
        const Vec3 d = to - q.p;
        const int n = std::max(1, (int)std::ceil(norm(d) / speed * 100));
        const Vec3 from = q.p;
        for (int i = 1; i <= n; i++) { q.p = from + d * ((double)i / n); q.v = d * (speed / norm(d)); q.t = ++q.k * 0.01; step(); }
    }
    void stay(double secs) { q.v = Vec3(); for (int i = 0; i < secs * 100; i++) { q.t = ++q.k * 0.01; step(); } }
    // From 5 m over the top ring straight down to so far under it.
    void dive(double under, double speed) {
        put(tower - Vec3{ 0, 0, 5 });
        move(tower + Vec3{ 0, 0, under }, speed);
        stay(0.3);
    }
    void loop() {
        // Its opening is across the line from the take-off: through it along that line's side.
        const double out = std::hypot(gate.x, gate.y), r = 5;
        const Vec3 way{ -gate.y / out, gate.x / out, 0 };
        put(gate - way * 4);
        move(gate, 12);
        for (int i = 1; i <= 160; i++) {
            const double a = 2 * kPi * i / 150;
            q.p = gate + way * (r * std::sin(a)) - Vec3{ 0, 0, r * (1 - std::cos(a)) };
            q.v = (way * std::cos(a) - Vec3{ 0, 0, std::sin(a) }) * (r * 2 * kPi / 1.5);
            q.t = ++q.k * 0.01;
            step();
        }
    }
    void trick() {
        motion::Trick t;
        t.kind = motion::TrickKind::kRoll;
        t.dir = t.turns = 1;
        t.secs = 0.5;
        t.points = 100;
        g.trick(q.t, t);
        step();
    }
    bool fine() const {
        if (script->stopped()) std::printf("  %s\n", script->vm().why_text().c_str());
        return !script->stopped();
    }
    bool stands(double lift) const { return up == 3 && near(-tower.z, kTop + lift) && near(-box.z, kBox + lift) && near(-gate.z, kGate + lift); }
};

// All of it goes up by the same, and the default is well over what it was.
static void heights() {
    for (int h : kHeights) {
        Flight a(h);
        CHECK(a.fine() && a.stands(h - kTop));
        // From under all of it the pilot is told how high it is; up there no more, and never where it stands low.
        const auto climb = [&] { GameText s; a.g.text(a.q.t, true, &s); return has(s.sub, ("CLIMB TO " + std::to_string(h) + " M").c_str()); };
        a.put({ 0, 0, -5 });
        CHECK(climb() == (h > 30));
        a.put({ 0, 0, -(double)h });
        CHECK(!climb());
        std::printf("  height %d: tower %.0f, box %.0f, gate %.0f m\n", h, -a.tower.z, -a.box.z, -a.gate.z);
    }
    Flight a(0);
    CHECK(a.fine() && a.stands(kDefault - kTop));
}

// The same dive scores the same at every height; one that ends under the floor scores nothing there either.
static void dives() {
    std::string first;
    for (int h : kHeights) {
        Flight a(h);
        const double floor = h - kTop + kFloor;
        a.dive(kTop - kLowRing + 2, 10);
        CHECK(a.fine() && (has(a.flash.c_str(), "DIVE ") && !has(a.flash.c_str(), "MISSED")));
        if (first.empty()) first = a.flash;
        CHECK(a.flash == first);
        a.dive(kTop - kFloor + 1, 10);
        CHECK(has(a.flash.c_str(), "BELOW THE FLOOR") && a.pull_out);
        CHECK(near(-a.q.p.z, floor - 1));              // (and is so far over the ground)
        a.put(a.tower - Vec3{ 0, 0, 5 });              // by the side of the second ring
        a.move(a.tower + Vec3{ 0, 0, 3 }, 10);
        a.move(a.tower + Vec3{ 8, 0, 4 }, 10);
        a.move(a.tower + Vec3{ 8, 0, 8 }, 10);
        CHECK(has(a.flash.c_str(), "MISSED THE RING"));
        std::printf("  height %d: %s, floor %.0f m\n", h, first.c_str(), floor);
    }
}

// The box and the gate are where they are drawn, and not where they were.
static void tricks() {
    std::string first;
    for (int h : kHeights) {
        Flight a(h);
        a.put(a.box);
        a.trick();
        CHECK(a.fine() && has(a.flash.c_str(), "+"));
        a.put({ a.box.x, a.box.y, a.box.z + 9 });      // under it by more than its 2 m
        a.trick();
        CHECK(!has(a.flash.c_str(), "+"));
        a.loop();
        CHECK(has(a.flash.c_str(), "LOOP +"));
        if (first.empty()) first = a.flash;
        CHECK(a.flash == first);
        std::printf("  height %d: %s\n", h, a.flash.c_str());
    }
}

// A ceiling that is lower than the choice: as high as there is room for, all of it by the same; and with none at all, as at 20.
static void ceiling() {
    struct { double limit, lift; } const all[] = { { 120, 34 }, { 50, 19 }, { 35, 4 }, { 31, 0 } };
    for (const auto& c : all) {
        Flight a(60, open_field(c.limit));
        CHECK(a.fine() && a.stands(c.lift));
        CHECK(-a.box.z + 6 <= c.limit - 5 + 0.02);      // (and the top ring is)
        a.dive(kTop - kLowRing + 2, 10);
        CHECK(has(a.flash.c_str(), "DIVE "));
    }
    for (const double limit : { 27.0, 22.0, 15.0, 10.0 }) {   // (the tower without its fourth ring, then smaller, then none)
        Flight low(30, open_field(limit)), high(60, open_field(limit));
        CHECK(!low.up || near(-low.tower.z, std::min(20.0, limit - 5)));
        CHECK(low.fine() && high.fine() && low.up == high.up);
        for (const auto& p : { std::make_pair(low.tower, high.tower), std::make_pair(low.box, high.box), std::make_pair(low.gate, high.gate) }) CHECK(near(p.first.z, p.second.z));
        std::printf("  ceiling %.0f: %d stations, the highest %.1f m\n", limit, low.up, low.up ? -low.tower.z : 0.0);
    }
}

// Ground 10 m over the take-off: there is as much air under it all as the height says, and it stays under the ceiling.
static void hill() {
    for (int h : kHeights)
        for (const double limit : { 0.0, 50.0 }) {
            Field f = open_field(limit);
            f.ground.ok = true;
            f.ground.a = f.ground.b = 0;
            f.ground.z = -10;
            Flight a(h, f);
            CHECK(a.fine() && a.up == 3);
            const double lift = std::min(h - kTop, f.top() - kTop), top = std::min(10 + kTop + lift, f.top());
            CHECK(near(-a.tower.z, top));
            CHECK(-a.box.z + 6 <= f.top() + 0.02 && -a.gate.z + 10 <= f.top() + 0.02);
            CHECK(-a.box.z - 6 - 10 >= std::min(kFloor + lift, f.top() - 12 - 10) - 0.02);
            CHECK(-a.gate.z - 3 - 10 >= std::min(kFloor + lift, f.top() - 13 - 10) - 0.02);
        }
}

// Another height chosen on the ground, the goggles left on: what stood comes down, and the next flight has it there.
static void change() {
    Flight a(30);
    CHECK(a.stands(4));
    a.land();
    CHECK(a.script->scene()->count() > 0);              // (what was up stays in the picture on the ground)
    a.script->set_setting("height", 60);
    a.stand();
    a.stand();
    CHECK(a.fine() && a.script->scene()->count() == 0);
    GameText s;
    a.g.text(a.q.t, true, &s);
    CHECK(has(s.title, "PLAYGROUND"));                  // (how the flight went is still said)
    a.take_off();
    CHECK(a.fine() && a.stands(34));
    a.land();
    a.script->set_setting("height", 30);
    a.take_off();
    CHECK(a.fine() && a.stands(4));
}

// The pilot's button: held for a second it is the next height, where the stations are; a short press puts them elsewhere.
static void button() {
    Flight a(50);
    const auto hold = [&](double secs) { a.g.trigger(true); a.stay(secs); a.g.trigger(false); a.stay(0.3); a.look(); };
    a.dive(kTop - kLowRing + 2, 10);                    // (some points, to see that they stay)
    a.stay(3);
    GameText s;
    a.g.text(a.q.t, true, &s);
    const std::string score = s.title;
    CHECK(has(s.title, "PLAYGROUND ") && !has(s.title, "PLAYGROUND 0"));
    const Vec3 tower = a.tower, box = a.box, gate = a.gate;
    for (const int h : { 60, 30, 40, 50, 60 }) {
        a.flash.clear();
        hold(1.6);
        CHECK(a.fine() && a.stands(h - kTop) && a.flash == "HEIGHT " + std::to_string(h) + " M");
        CHECK(near(a.tower.x, tower.x) && near(a.tower.y, tower.y) && near(a.box.x, box.x) && near(a.box.y, box.y) && near(a.gate.x, gate.x) && near(a.gate.y, gate.y));
        CHECK(!a.script->scene()->hidden());
    }
    a.stay(3);
    a.g.text(a.q.t, true, &s);
    CHECK(score == s.title);
    a.loop();                                          // (what is flown up there counts up there)
    CHECK(has(a.flash.c_str(), "LOOP +"));
    // It is kept: over a landing, and until the option is another.
    a.land();
    a.take_off();
    CHECK(a.stands(60 - kTop));
    a.put({ 0, 0, -12 });
    hold(0.4);
    CHECK(a.fine() && a.stands(60 - kTop) && std::hypot(a.tower.x - tower.x, a.tower.y - tower.y) > 1);
    a.land();
    a.script->set_setting("height", 40);
    a.take_off();
    CHECK(a.stands(40 - kTop));
    // In the middle of a dive: that one is over, and nothing is scored or lost for it.
    a.put(a.tower - Vec3{ 0, 0, 5 });
    a.move(a.tower + Vec3{ 0, 0, 8 }, 10);
    a.flash.clear();
    hold(1.6);
    CHECK(a.stands(50 - kTop) && a.flash == "HEIGHT 50 M");
    // Under a ceiling: what would stand no higher than now is passed over; with no other height at all it says so.
    Flight b(60, open_field(40));                      // room for 35 m: 60, 50 and 40 are the same
    CHECK(b.stands(35 - kTop));
    b.g.trigger(true); b.stay(1.6); b.g.trigger(false); b.stay(0.3); b.look();
    CHECK(b.stands(4) && b.flash == "HEIGHT 30 M");
    Flight c(30, open_field(27));
    c.g.trigger(true); c.stay(1.6); c.g.trigger(false); c.stay(0.3);
    CHECK(c.fine() && has(c.flash.c_str(), "NO OTHER HEIGHT"));
}

// The goggles do not offer it in a room; flown there all the same, no height changes a thing.
static void room() {
    Field f;
    f.known = true;
    f.room.on = true;
    Flight low(30, f), high(60, f);
    CHECK(low.fine() && high.fine() && low.up == high.up);
    if (low.up) CHECK(near(low.tower.z, high.tower.z));
}

// What it draws is all with the chip's models, none of it in the mesh: it hangs in the world all the same, and the HUD
// is drawn for every picture of the video by that (flown 12-31: 62 times a second under 100 pictures, it moved in steps).
static void in_world() {
    Flight a(50);
    a.put({ 0, 0, -20 });
    a.q.p = a.tower - Vec3{ 25, 0, 0 };
    a.stay(0.5);
    const Lens lens = Lens::fisheye_hfov(1920, 1080, 127);
    Scene s;
    s.stage.on = true;
    CHECK(!s.in_world());
    SceneState st;
    bool seen = false;
    for (int k = 0; k < 400 && !seen; k++) {               // (its models go to the chip over the first pictures)
        a.q.yaw = k * 7 % 360;
        a.stay(0.01);
        s.clear();
        Pen pen(lens, a.q.pose(), 0.5f, &s.mesh);
        pen.set_stage(&s.stage);
        a.g.draw(a.q.t, pen, st);
        seen = s.mesh.v.empty() && s.stage.any();          // nothing of it in the mesh
    }
    CHECK(seen && s.in_world());
    s.stage.on = false;
    CHECK(!s.in_world());
    s.clear();
    CHECK(!s.stage.any());
}

// ---- the structures

struct Built { std::string name; Vec3 at; double facing; };   // at: its middle, on the height its own metres count from

// Which structures stand where: a dot 14 m up each, and its name read there.
static std::vector<Built> built(Flight& a) {
    Vec3 at[16];
    const int n = a.g.targets(at, 16);
    std::vector<Built> all;
    for (int i = 0; i < n; i++) {
        if (norm(at[i] - a.tower) < 0.1) continue;
        a.put({ 0, 0, -100 });
        a.q.p = { at[i].x + 10, at[i].y, -100 };       // (down beside it: through its top a line would begin)
        a.stay(0.02);
        a.q.p = at[i] + Vec3{ 10, 0, -5 };
        a.stay(0.1);
        GameText s;
        a.g.text(a.q.t, true, &s);
        for (const char* name : { "CHIMNEY", "CRANE", "BLOCK", "BRIDGE", "CORKSCREW" })
            if (!std::strcmp(s.title, name)) {
                const double way = std::atan2(at[i].y, at[i].x);
                all.push_back({ name, at[i] + Vec3{ 0, 0, 14 }, way + (std::strcmp(name, "BRIDGE") ? kPi / 2 : 0) });
            }
    }
    a.put({ 0, 0, -100 });
    return all;
}
static const Built* find(const std::vector<Built>& all, const char* name) {
    for (const Built& b : all) if (b.name == name) return &b;
    return nullptr;
}
// Its own metres (to its right, the way it faces, up) as a place.
static Vec3 there(const Built& b, const Vec3& p) {
    const double c = std::cos(b.facing), s = std::sin(b.facing);
    return b.at + Vec3{ p.y * c - p.x * s, p.y * s + p.x * c, -p.z };
}
static std::vector<Vec3> hoops(bool down, int skip = -1) {
    std::vector<Vec3> all;
    for (int i = 0; i < 8; i++) {
        const double t = i * kPi / 3;
        const Vec3 c{ 9.5 * std::sin(t), 9.5 * std::cos(t), 22.3 - 2.25 * i }, way{ std::cos(t), -std::sin(t), -0.24 };
        if (i == skip) { const Vec3 out{ std::sin(t), std::cos(t), 0 }; all.push_back(c - way * 2 + out * 6); all.push_back(c + way * 2 + out * 6); continue; }
        all.push_back(c - way * 2);
        all.push_back(c + way * 2);
    }
    if (!down) std::reverse(all.begin(), all.end());
    return all;
}
struct Line { const char* at; const char* says; std::vector<Vec3> way; };
static std::vector<Line> right_lines() {
    std::vector<Line> all = {
        { "CHIMNEY", "CHIMNEY DIVE +400", { { 0, 0, 30 }, { 0, 0, 8 }, { 0, 12, 8 } } },
        { "CHIMNEY", "CHIMNEY DIVE +400", { { 0, 0, 30 }, { 0, 0, 8 }, { 0, -12, 8 } } },
        { "CHIMNEY", "UP THE CHIMNEY +500", { { 0, 12, 8 }, { 0, 0, 8 }, { 0, 0, 30 } } },
        { "CRANE", "CRANE LOOP +350", { { 7, -6, 11 }, { 7, 6, 11 }, { 7, 6, 24 }, { 7, -6, 24 }, { 7, -6, 11 }, { 7, 6, 11 } } },
        { "CRANE", "CRANE LOOP +350", { { 7, 6, 11 }, { 7, -6, 11 }, { 7, -6, 24 }, { 7, 6, 24 }, { 7, 6, 11 }, { 7, -6, 11 } } },
        { "CRANE", "ROUND THE MAST +250", { { 7, -5, 11 }, { 7, 5, 11 }, { -15, 5, 11 }, { -15, -5, 11 }, { 7, -5, 11 }, { 7, 5, 11 } } },
        { "BLOCK", "SHAFT DROP +450", { { 0, 0, 30 }, { 0, 0, 7 }, { 0, 14, 7 } } },
        { "BLOCK", "SHAFT DROP +450", { { 0, 0, 30 }, { 0, 0, 7 }, { -14, 0, 7 } } },
        { "BLOCK", "CUT THROUGH +200", { { 0, -14, 14.5 }, { 0, 14, 14.5 } } },
        { "BLOCK", "CUT THROUGH +200", { { 0, 14, 14.5 }, { 0, -14, 14.5 } } },
        { "BRIDGE", "BOTH WINDOWS +350", { { -6, 0, 15.8 }, { 6, 0, 15.8 }, { 6, 0, 22.5 }, { -6, 0, 22.5 } } },
        { "BRIDGE", "BOTH WINDOWS +350", { { -6, 0, 22.5 }, { 6, 0, 22.5 }, { 6, 0, 15.8 }, { -6, 0, 15.8 } } },
        { "BRIDGE", "ROUND THE DECK +300", { { 12, -6, 6.8 }, { 12, 6, 6.8 }, { 12, 6, 18 }, { 12, -6, 18 }, { 12, -6, 6.8 }, { 12, 6, 6.8 } } },
        { "BRIDGE", "ROUND THE DECK +300", { { -12, 6, 6.8 }, { -12, -6, 6.8 }, { -12, -6, 18 }, { -12, 6, 18 }, { -12, 6, 6.8 }, { -12, -6, 6.8 } } },
        { "CORKSCREW", "CORKSCREW +600", hoops(true) },
    };
    return all;
}
static void fly(Flight& a, const Built& b, const std::vector<Vec3>& way, double speed = 15) {
    a.put(there(b, way[0]));
    for (size_t i = 1; i < way.size(); i++) a.move(there(b, way[i]), speed);
    a.stay(0.1);
}

// How many there are at each level, clear of each other and of the take-off, and under the ceiling.
static void levels() {
    for (int level = 0; level < 3; level++)
        for (int h : { 30, 60 }) {
            Flight a(h, open_field(), level);
            CHECK(a.fine());
            CHECK(a.up == (level == 0 ? 3 : level == 1 ? 5 : 8));
            const std::vector<Built> all = built(a);
            CHECK((int)all.size() == a.up - 3);
            for (const Built& b : all) {
                CHECK(near(-b.at.z, h - kTop));
                CHECK(std::hypot(b.at.x, b.at.y) > 37 && std::hypot(b.at.x, b.at.y) < 113);
                CHECK(std::hypot(b.at.x - a.tower.x, b.at.y - a.tower.y) > 20);
                for (const Built& o : all) CHECK(&o == &b || std::hypot(b.at.x - o.at.x, b.at.y - o.at.y) > 28);
            }
        }
    // Another level chosen on the ground is there at the next take-off, and another height with it.
    Flight a(50, open_field(), 2);
    a.land();
    a.script->set_setting("level", 0);
    a.take_off();
    CHECK(a.fine() && a.stands(24));
    a.land();
    a.script->set_setting("level", 1);
    a.take_off();
    CHECK(a.fine() && a.up == 5);
}

// Each line down the middle of its openings: all its points, the same at every height, and the word of the next step on the way.
static void lines() {
    for (int h : { 30, 50, 60 }) {
        Flight a(h, open_field(), 2);
        const std::vector<Built> all = built(a);
        for (const Line& l : right_lines()) {
            const Built* b = find(all, l.at);
            CHECK(b);
            if (!b) continue;
            fly(a, *b, l.way);
            if (a.flash != l.says) { std::printf("  height %d, %s: read \"%s\"\n", h, l.says, a.flash.c_str()); fails++; }
        }
        CHECK(a.fine());
    }
    Flight a(50, open_field(), 1);
    const std::vector<Built> all = built(a);
    for (const Line& l : right_lines()) if (const Built* b = find(all, l.at)) { fly(a, *b, l.way); CHECK(a.flash == l.says); }
    const Built* b = find(all, "CHIMNEY");
    CHECK(b);
    if (!b) return;
    a.put(there(*b, { 0, 0, 30 }));
    a.move(there(*b, { 0, 0, 22 }), 10);
    GameText s;
    a.g.text(a.q.t, true, &s);
    CHECK(!std::strcmp(s.title, "CHIMNEY DIVE  2 OF 3") && !std::strcmp(s.sub, "DOWN THE MIDDLE"));
}

// What is no line: past the side, through a wall, the wrong way, one left out, or too slow.
static void wrong() {
    const Line no[] = {
        { "CHIMNEY", "beside it", { { 9, 0, 30 }, { 9, 0, 8 }, { 9, 12, 8 } } },
        { "CHIMNEY", "out through the wall", { { 0, 0, 30 }, { 0, 0, 8 }, { 12, 0, 8 } } },
        { "CHIMNEY", "in through the wall", { { 0, 0, 30 }, { 0, 0, 22 }, { 12, 0, 22 }, { 12, 0, 8 }, { 0, 0, 8 }, { 0, 12, 8 } } },
        { "CRANE", "the frame, back round its side", { { 7, -6, 11 }, { 7, 6, 11 }, { 22, 6, 11 }, { 22, -6, 11 }, { 7, -6, 11 }, { 7, 6, 11 } } },
        { "CRANE", "the frame there and back", { { 7, -6, 11 }, { 7, 6, 11 }, { 7, -6, 11 } } },
        { "BLOCK", "out a floor too soon", { { 0, 0, 30 }, { 0, 0, 14.5 }, { 0, 14, 14.5 } } },
        { "BLOCK", "in and out at the same side", { { 0, -14, 14.5 }, { 0, 0, 14.5 }, { 0, -14, 14.5 } } },
        { "BRIDGE", "the same window twice", { { -6, 0, 15.8 }, { 6, 0, 15.8 }, { -6, 0, 15.8 } } },
        { "BRIDGE", "both the same way", { { -6, 0, 15.8 }, { 6, 0, 15.8 }, { 6, 14, 15.8 }, { -6, 14, 22.5 }, { -6, 0, 22.5 }, { 6, 0, 22.5 } } },
        { "BRIDGE", "under the deck twice", { { 12, -6, 6.8 }, { 12, 6, 6.8 }, { 12, -6, 6.8 }, { 12, 6, 6.8 } } },
        { "CORKSCREW", "from below", hoops(false) },
        { "CORKSCREW", "one left out", hoops(true, 3) },
    };
    Flight a(50, open_field(), 2);
    const std::vector<Built> all = built(a);
    for (const Line& l : no) {
        const Built* b = find(all, l.at);
        CHECK(b);
        if (!b) continue;
        fly(a, *b, l.way);
        if (has(a.flash.c_str(), "+")) { std::printf("  %s, %s: read \"%s\"\n", l.at, l.says, a.flash.c_str()); fails++; }
    }
    if (const Built* b = find(all, "CHIMNEY")) {
        a.put(there(*b, { 0, 0, 30 }));
        a.move(there(*b, { 0, 0, 14 }), 10);
        a.stay(9);
        CHECK(has(a.flash.c_str(), "CHIMNEY DIVE: TOO LATE"));
        a.move(there(*b, { 0, 0, 8 }), 10);
        a.move(there(*b, { 0, 12, 8 }), 10);
        CHECK(!has(a.flash.c_str(), "+"));
    }
    CHECK(a.fine());
    // HARD gives less room past an opening's edge than MEDIUM; and at the edge a line is worth less than down the middle.
    for (int level = 1; level < 3; level++) {
        Flight c(50, open_field(), level);
        const std::vector<Built> some = built(c);
        if (const Built* b = find(some, "CRANE")) {
            fly(c, *b, { { 14, -6, 11 }, { 14, 6, 11 }, { 14, 6, 24 }, { 14, -6, 24 }, { 14, -6, 11 }, { 14, 6, 11 } });
            CHECK(has(c.flash.c_str(), "CRANE LOOP +") == (level == 1) && c.flash != "CRANE LOOP +350");
        }
    }
}

// USER1 held: the structures go up with the rest and are flown there. And the chain goes on to five at HARD, to three before.
static void raised() {
    Flight a(50, open_field(), 2);
    std::vector<Built> all = built(a);
    a.g.trigger(true); a.stay(1.6); a.g.trigger(false); a.stay(0.3); a.look();
    CHECK(a.fine() && a.up == 8 && near(-a.tower.z, 60) && a.flash == "HEIGHT 60 M");
    for (Built& b : all) b.at.z -= 10;
    for (const Line& l : right_lines()) if (const Built* b = find(all, l.at)) { fly(a, *b, l.way); CHECK(a.flash == l.says); }
    for (int level = 1; level < 3; level++) {
        Flight c(50, open_field(), level);
        const std::vector<Built> some = built(c);
        const Built *x = find(some, "CHIMNEY"), *y = find(some, "CRANE");
        CHECK(x && y);
        if (!x || !y) continue;
        const auto all_lines = right_lines();
        c.put({ 0, 0, -100 });
        for (int i = 0; i < 6; i++) {
            const Built& b = i % 2 ? *y : *x;
            const auto& way = all_lines[i % 2 ? 3 : 0].way;
            c.q.p = there(b, way[0]) - Vec3{ 0, 0, 40 };
            c.stay(0.02);
            for (const Vec3& p : way) c.move(there(b, p), 20);
            c.stay(0.1);
            const int m = std::min(i + 1, level == 1 ? 3 : 5);
            if (m > 1) CHECK(has(c.flash.c_str(), ("  x" + std::to_string(m)).c_str()));
        }
    }
}

// Where there is little room: under a low ceiling none of them, and it says so; the rest is as it was.
static void little() {
    Flight a(30, open_field(27), 2);
    CHECK(a.fine() && a.up == 3);
    GameText s;
    a.stay(3);
    a.g.text(a.q.t, true, &s);
    CHECK(has(s.sub, "NO ROOM HERE FOR"));
    for (const double limit : { 31.0, 40.0 }) {
        Flight b(60, open_field(limit), 2);
        CHECK(b.fine() && b.up == 8);
        for (const Built& o : built(b)) CHECK(-o.at.z + kTop <= limit - 5 + 0.02);
    }
}

int main(int argc, char** argv) {
#ifdef __APPLE__
    if (argc == 2 && !std::strcmp(argv[1], kModHostWord)) return modhost::run();
    char me[4096];
    uint32_t n = sizeof(me);
    if (_NSGetExecutablePath(me, &n) == 0) mod_host_file = me;
#endif
    const std::string only = argc > 1 ? argv[1] : "";
    struct { const char* name; void (*fn)(); } parts[] = { { "heights", heights }, { "dives", dives }, { "tricks", tricks }, { "ceiling", ceiling }, { "hill", hill }, { "change", change }, { "button", button }, { "room", room }, { "levels", levels }, { "lines", lines }, { "wrong", wrong }, { "raised", raised }, { "little", little }, { "in_world", in_world } };
    for (const auto& p : parts) {
        if (!only.empty() && only != p.name) continue;
        const int was = fails;
        p.fn();
        std::printf("%s: %s\n", p.name, fails == was ? "ok" : "FAILED");
    }
    return fails ? 1 : 0;
}
