// Host test of Lockdown (ar/lockdown): where its machines come up, what a turn hits and what it does not,
// its waves, and all of it through ar::Session. Flown by a made-up pilot who stands in the air and turns.
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ar/lockdown.hpp"
#include "ar/scene.hpp"
#include "ar/session.hpp"
#include "tools/test/ar_pilot.hpp"

using namespace ar;
using ar_pilot::Pilot;

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

namespace {

struct Place { const char* name; Field f; Vec3 stand; bool roomy; };

Field room(double size) {
    Field f;
    f.known = f.room.on = true;
    f.room.size = size;
    return f;
}

Field outside(double x0 = 0, double y0 = 0, double x1 = 0, double y1 = 0) {
    Field f;
    f.known = true;
    f.radius = f.limit = 120;
    if (x1 > x0) {
        Area a;
        const Vec3 c[4] = { { x0, y0, -8 }, { x1, y0, -8 }, { x1, y1, -8 }, { x0, y1, -8 } };
        for (const Vec3& p : c) a.c[a.n++] = p;
        f.play.set(a);
    }
    return f;
}

double flat(const Vec3& a, const Vec3& b) { return std::hypot(a.x - b.x, a.y - b.y); }

struct Rig {
    Games gs;
    Lockdown& g;
    Field f;
    Pilot q;
    Rig(uint32_t seed, const Field& f) : g((gs.set(GameId::kLockdown, seed), static_cast<Lockdown&>(*gs.game()))), f(f) {}
    void step() { g.step(q.t, q.pose(), f); }
    void play(const Vec3& stand, double dps = 150) { ar_pilot::fly_lockdown(q, g, stand, dps); step(); }
    GameText says() const { GameText x; g.text(q.t, true, &x); return x; }
};

// A machine that has just come up, or come up elsewhere: is that a place for one?
void check_place(const Lockdown& g, const Lockdown::Machine& m, const Field& f, const Vec3& from) {
    const double k = g.scale(), d = flat(m.c, from), slack = 0.05 * k;
    CHECK(d > (m.kind == Lockdown::kScout ? Lockdown::kNearM : Lockdown::kHeavyM) * k * 0.75 - slack);
    CHECK(d < (f.bounded() ? Lockdown::kLostM : Lockdown::kFarM) * k + slack);
    if (f.room.on) {
        CHECK(f.room.inside(f.home, m.c, std::min(Lockdown::kWallM, f.room.size / 4) - 1e-9));
        CHECK(from.z - m.c.z > -0.3 && from.z - m.c.z < 2.2);   // about as high as the quad, and over it
    } else {
        CHECK(f.inside(m.c) && f.out(m.c) >= Lockdown::kHomeM - 1e-6);
        CHECK(-m.c.z >= Field::kClearM - 1e-6 && -m.c.z <= f.top() + 1e-6);
    }
    for (int i = 0; i < g.machines(); i++) {
        const Lockdown::Machine& o = g.machine(i);
        if (&o == &m) continue;
        CHECK(flat(o.c, m.c) >= Lockdown::kApartM * k - 1e-6);
    }
}

// Everywhere it can be played, by one who turns to what takes aim: nothing outside its place, waves done, and no harm taken.
void waves(int seeds) {
    const Place places[] = {
        { "no size", room(0), { 1.5, 0, -1.2 }, true }, { "4 m", room(4), { 1.2, 0, -1.2 }, false }, { "5 m", room(5), { 1.5, 0, -1.3 }, false },
        { "6 m", room(6), { 1.8, 0, -1.4 }, true }, { "8 m", room(8), { 4, 0, -1.2 }, true }, { "20 m", room(20), { 6, 2, -1.2 }, true },
        { "field", outside(), { 20, 0, -10 }, true }, { "area", outside(-30, -50, 90, 50), { 25, 0, -10 }, true },
        { "small area", outside(-10, -25, 50, 25), { 15, 0, -9 }, false },
    };
    size_t most = 0;
    for (const Place& p : places) {
        int waves = 0, least = 1000, hurt = 0, overseers = 0, moved = 0;
        for (uint32_t seed = 1; seed <= (uint32_t)seeds; seed++) {
            Rig r(seed, p.f);
            Mesh2D mesh;
            SceneState st;
            const Lens lens = Lens::fisheye_hfov(1920, 1080, 127);
            double born = -1;
            int reached = 0;
            while (r.q.t < 110) {
                const int up = r.g.machines();
                r.play(p.stand);
                reached = std::max(reached, r.g.wave());
                double newest = born;
                for (int i = 0; i < r.g.machines(); i++) {
                    const Lockdown::Machine& m = r.g.machine(i);
                    if (m.born <= born) continue;
                    newest = std::max(newest, m.born);
                    check_place(r.g, m, p.f, r.q.p);
                    overseers += m.kind == Lockdown::kOverseer;
                    moved += up == r.g.machines();
                }
                born = newest;
                CHECK(r.g.machines() <= Lockdown::at_once(r.g.wave()) && r.g.left() <= Lockdown::count_of(r.g.wave()));
                CHECK(r.g.shots() >= 0 && r.g.shots() <= Lockdown::kShots && r.g.health() >= 0 && r.g.health() <= Lockdown::kHealth);
                if (r.q.k % 12) continue;
                mesh.v.clear();
                const Pen pen(lens, r.q.pose(), 0.5f, &mesh);
                r.g.draw(r.q.t, pen, st);
                most = std::max(most, (size_t)mesh.vertices());
                bool good = true;
                for (const float v : mesh.v) good = good && std::isfinite(v);
                CHECK(good);
            }
            waves += reached;
            least = std::min(least, reached);
            hurt += r.g.hurt();
        }
        std::printf("  %s: wave %.1f after 110 s (least %d), hit %d times, %d overseers\n", p.name, waves / (double)seeds, least, hurt, overseers);
        CHECK(least >= (p.roomy ? 5 : 3));
        CHECK(hurt <= 2 * seeds);
        if (p.roomy) CHECK(overseers * 2 >= seeds);
    }
    std::printf("  %zu vertices at most\n", most);
    CHECK(most < 40000);
}

// The height the tracker says wanders off, the quad itself goes up and down by half a metre: the machines keep to about the
// quad's height over a flight, and stand still while it bobs.
void wandering_height() {
    for (const bool bob : { false, true }) {
        Rig r(5, room(6));
        const Vec3 stand{ 1.8, 0, -1.2 };
        while (r.q.t < 12) r.play(stand);
        double low = 1e9, high = -1e9, worst = 0, was[4] = {}, born[4] = { -1, -1, -1, -1 };
        for (int i = 0; i < 40 * 60; i++) {
            const double t = i / 60.0;
            const Vec3 off{ 0, 0, bob ? 0.5 * std::sin(2 * kPi * t / 2.5) : t < 20 ? -0.06 * t : -1.2 + 0.06 * (t - 20) };
            ar_pilot::fly_lockdown(r.q, r.g, stand, 150);
            Pose p = r.q.pose();
            p.p = p.p + off;
            r.g.step(r.q.t, p, r.f);
            for (int m = 0; m < r.g.machines(); m++) {
                const Lockdown::Machine& x = r.g.machine(m);
                low = std::min(low, p.p.z - x.c.z);
                high = std::max(high, p.p.z - x.c.z);
                if (born[m] != x.born) { born[m] = x.born; was[m] = x.c.z; }
                worst = std::max(worst, std::fabs(x.c.z - was[m]));
            }
        }
        std::printf("  %s: the machines %.2f to %.2f m over the quad, moved %.2f m at most\n", bob ? "it bobs by 0.5 m" : "its height wanders 1.2 m", low, high, worst);
        if (bob) CHECK(worst < 0.15);
        else CHECK(low > -0.3 && high < 2.0);
    }
}

// One who does not turn: shot at, overrun, and then it starts again by itself.
void idle() {
    Rig r(3, room(6));
    int over = 0, last = Lockdown::kHealth;
    double at = 0, again = 0;
    while (r.q.t < 240 && !again) {
        r.q.to({ 1.5, 0, -1.2 }, 1, true);
        r.q.yaw = 180;                                         // its back to the room
        r.step();
        if (r.g.wave() && r.g.state() == Lockdown::kWave) { CHECK(r.g.health() <= last); last = r.g.health(); }
        if (!over && r.g.state() == Lockdown::kOver) { over = 1; at = r.q.t; CHECK(!r.g.health() && std::strstr(r.says().sub, "OVERRUN")); }
        if (over && r.g.state() != Lockdown::kOver) again = r.q.t;
    }
    CHECK(over && r.g.hurt() == 0 && std::fabs(again - at - Game::kAgainS) < 0.1 && r.g.health() == Lockdown::kHealth);
}

// Up to its first machine, in the middle of the picture; then the nose is held by the test.
void face_one(Rig& r) {
    while (!(r.g.machines() && r.q.t > r.g.machine(0).born + Lockdown::kComeS)) { r.q.to({ 1.5, 0, -1.2 }, 1, true); r.step(); }
}
double bearing(const Rig& r, int i) { return std::atan2(r.g.machine(i).c.y - r.q.p.y, r.g.machine(i).c.x - r.q.p.x) / kDeg; }

// Only the heading aims: nose up or down changes nothing; beside a machine nothing is fired.
void aim() {
    for (const double pitch : { -25.0, 0.0, 12.0 })
        for (const double beside : { 0.0, 3.0, 12.0, 40.0 }) {
            Rig r(7, room(8));
            face_one(r);
            const double born = r.g.machine(0).born, half = std::atan(Lockdown::radius(r.g.machine(0).kind) / flat(r.g.machine(0).c, r.q.p)) / kDeg + Lockdown::kOnDeg;
            const int shots = Lockdown::kShots;
            int hp = r.g.machine(0).hp;
            CHECK(hp == Lockdown::most_hp(Lockdown::kScout));
            for (int i = 0; i < 40; i++) {
                r.q.to({ 1.5, 0, -1.2 }, 1, true);
                r.q.pitch = pitch;
                r.q.yaw = bearing(r, 0) + beside;
                r.step();
                if (!r.g.machines() || r.g.machine(0).born != born) break;
                hp = r.g.machine(0).hp;
            }
            if (beside < half - 0.5) CHECK(r.g.shots() < shots || r.g.downed());
            else CHECK(r.g.shots() == shots && hp == Lockdown::most_hp(Lockdown::kScout));
        }
}

// Auto Aim: the gun turns by itself to a machine in the picture, no faster than it may, and stays on it while the quad looks
// from side to side; never to one behind. No hit counts double.
void auto_aim() {
    const Place places[] = { { "a room", room(0), { 1.5, 0, -1.2 }, true }, { "a field", outside(), { 20, 0, -10 }, true } };
    for (const Place& p : places)
        for (const bool by_itself : { false, true })
            for (const bool behind : { false, true }) {
                Rig r(11, p.f);
                r.g.set_option(0, "aim", by_itself);
                int hits = 0, twice = 0, steps = 0, wave = 0, runs = 0, downed = 0;
                double most = 0, was = 0;
                Lockdown::State state = r.g.state();
                while (r.q.t < 100) {
                    // Turned to them, but looking 25 degrees to one side and the other of them; or its back to them.
                    ar_pilot::fly_lockdown(r.q, r.g, p.stand, 150, behind ? 180 : 25 * std::sin(2 * kPi * r.q.t / 3));
                    int hp[Lockdown::kMostUp], n = r.g.machines();
                    double born[Lockdown::kMostUp];
                    for (int i = 0; i < n; i++) { hp[i] = r.g.machine(i).hp; born[i] = r.g.machine(i).born; }
                    const int down = r.g.downed();
                    const Vec3 fw = r.q.pose().forward();
                    const double now = std::atan2(fw.y, fw.x) / kDeg;
                    r.step();
                    downed += std::max(0, r.g.downed() - down);
                    for (int i = 0; i < std::min(n, r.g.machines()); i++) {
                        const Lockdown::Machine& m = r.g.machine(i);
                        if (m.born != born[i] || m.hp == hp[i]) continue;
                        hits++;
                        twice += hp[i] - m.hp > 1;
                        const Vec3 to = m.c - r.q.p;
                        CHECK(dot(to, fw) > std::cos((Lockdown::kSteepDeg + 2) * kDeg) * norm(to));   // (in the picture)
                    }
                    const double at = r.g.heading() / kDeg;
                    const bool level = r.q.t > 12 && std::hypot(fw.x, fw.y) > 0.3;   // (standing: on its way up it leans too far to have a heading)
                    if (by_itself && steps++ && level) most = std::max(most, std::fabs(angle_diff(at, was)));
                    if (!by_itself && level) CHECK(std::fabs(angle_diff(at, now)) < 0.01);
                    was = at;
                    wave = std::max(wave, r.g.wave());
                    runs += r.g.state() == Lockdown::kOver && state != Lockdown::kOver;
                    state = r.g.state();
                }
                std::printf("  %s, %s%s: %d hits, %d double, %d downed, to wave %d, overrun %d times, the gun turned %.2f degrees a step at most\n", p.name,
                            by_itself ? "auto aim" : "aimed by turning", behind ? ", its back to them" : "", hits, twice, downed, wave, runs, most);
                if (by_itself) CHECK(!twice && most < Lockdown::kSwingDeg * 0.01 + 1.51);
                if (behind) CHECK(hits < 25);          // (one that comes up ahead is seen until the quad has turned away)
                else if (by_itself) CHECK(wave >= 3 && downed >= 8 && !runs);
            }
    // Turned off in the air, the gun goes back to where the nose points.
    Rig r(7, room(8));
    r.g.set_option(0, "aim", 1);
    face_one(r);
    for (int i = 0; i < 60; i++) { r.q.to({ 1.5, 0, -1.2 }, 1, true); r.q.yaw = bearing(r, 0) + 30; r.step(); if (!r.g.machines()) break; }
    CHECK(std::fabs(angle_diff(r.g.heading() / kDeg, r.q.yaw)) > 10);
    CHECK(std::strstr(r.says().sub, "WAVE"));
    r.g.set_option(0, "aim", 0);
    for (int i = 0; i < 60; i++) { r.q.to({ 1.5, 0, -1.2 }, 1, true); r.step(); }
    CHECK(std::fabs(angle_diff(r.g.heading() / kDeg, r.q.yaw)) < 0.01);
}

// A hit puts a machine off its aim: held in the sight, it never fires.
void put_off() {
    Rig r(5, room(8));
    int aims = 0, shots_out = 0;
    double empty = 0, longest = 0;
    while (r.q.t < 60) {
        r.play({ 1.5, 0, -1.2 });
        for (int i = 0; i < r.g.machines(); i++) aims += r.g.machine(i).aims >= 0;
        if (r.g.reloading()) empty += 0.01; else empty = 0;
        longest = std::max(longest, empty);
        shots_out += r.g.reloading() && !r.g.shots();
    }
    CHECK(aims > 0 && shots_out > 0 && r.g.hurt() == 0);
    CHECK(longest > Lockdown::kReloadS - 0.05 && longest < Lockdown::kReloadS + 0.05);
}

// Flown at, a machine goes and is up again elsewhere as it was: nothing is had by that.
void flown_at() {
    int went = 0;
    for (uint32_t seed = 1; seed <= 10; seed++) {
        Rig r(seed, room(0));
        face_one(r);
        const Lockdown::Machine was = r.g.machine(0);
        for (int i = 0; i < 1500 && r.g.machine(0).born == was.born; i++) {
            r.q.to({ was.c.x, was.c.y, -1.2 }, 1.5);
            r.q.yaw = bearing(r, 0) + 90;                      // (not looking at it)
            r.step();
        }
        const Lockdown::Machine& now = r.g.machine(0);
        if (now.born == was.born) continue;
        went++;
        CHECK(!r.g.score() && now.hp == was.hp && now.kind == was.kind && flat(now.c, r.q.p) > Lockdown::kNearM * 0.7);
    }
    CHECK(went == 10);
}

// The same flight is the same game; and what it says from before the take-off to after the landing.
void told() {
    Rig a(9, room(6)), b(9, room(6)), c(10, room(6));
    CHECK(std::strstr(a.says().sub, "TAKE OFF"));
    bool same = true, other = false;
    while (a.q.t < 50) {
        a.play({ 1.5, 0, -1.2 }); b.play({ 1.5, 0, -1.2 }); c.play({ 1.5, 0, -1.2 });
        same = same && a.g.score() == b.g.score() && a.g.machines() == b.g.machines();
        for (int i = 0; same && i < a.g.machines(); i++) same = norm(a.g.machine(i).c - b.g.machine(i).c) == 0;
        if (a.g.machines() && c.g.machines()) other = other || norm(a.g.machine(0).c - c.g.machine(0).c) > 0.01;
    }
    CHECK(same && other && a.g.score() > 0);
    CHECK(std::strstr(a.says().sub, "WAVE") && a.g.best_text().find("POINTS") != std::string::npos);
    const int best = a.g.best();
    a.g.landed(a.q.t);
    CHECK(!a.g.machines() && std::strstr(a.says().title, "SCORE") && std::strstr(a.says().sub, "DOWNED"));
    b.g.again(b.q.t);
    b.step();
    CHECK(!b.g.score() && !b.g.machines() && b.g.best() == best && b.g.health() == Lockdown::kHealth);
}

// As the goggles drive it, with a GPS; and in a room, where it is one of the games that go by the picture.
void session() {
    CHECK(Session::plays_by_picture(GameId::kLockdown));
    Session s;
    SessionConfig c;
    c.lens = Lens::fisheye_hfov(1920, 1080, 150);
    s.configure(c);
    s.set_layers(false, false, false);
    Extras x;
    x.game = GameId::kLockdown;
    x.map = true;
    s.set_extras(x);
    Pilot q;
    Scene scene;
    auto step = [&](bool draw) { q.feed(s); s.frame(q.t, draw ? &scene : nullptr); };
    for (int i = 0; i < 300; i++) { q.to({}, 1, true); step(i == 299); }
    CHECK(scene.game.show && std::strstr(scene.game.sub, "TAKE OFF"));
    s.set_armed(q.t, true);
    while (-q.p.z < 9) { q.to({ 0, 0, -10 }, 5); step(false); }
    const Lockdown& g = *static_cast<const Lockdown*>(s.games().game());
    int words = 0;
    for (int i = 0; i < 9000; i++) {
        ar_pilot::fly_game(q, s, 11);
        step(i % 10 == 0);
        if (i % 10 == 0) words = std::max(words, scene.labels);
    }
    CHECK(g.wave() >= 4 && g.downed() >= 10 && scene.map.show && scene.game.show && words >= 2);
    std::string reply;
    CHECK(s.command(q.t, "race", &reply) && !g.score() && g.best() > 0);
    s.set_extras(Extras());
    step(true);
    CHECK(!s.games().game() && scene.mesh.v.empty() && !scene.labels);
}

}  // namespace

// All of it, or one part: waves (and how many flights at each place), rules.
int main(int argc, char** argv) {
    const std::string only = argc > 1 ? argv[1] : "";
    if (only.empty() || only == "waves") waves(argc > 2 ? std::atoi(argv[2]) : 4);
    if (only.empty() || only == "rules") { idle(); aim(); auto_aim(); put_off(); flown_at(); told(); session(); wandering_height(); }
    std::printf(fails ? "%d failed\n" : "ar_lockdown_test: all passed\n", fails);
    return fails != 0;
}
