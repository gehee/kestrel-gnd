#pragma once
// A made-up quad that flies to where it is told: for the games of ar/games, whose targets are
// put up as it goes. Its pose as it is, and what the goggles would receive of it.
#include <algorithm>
#include <cmath>

#include "ar/air_race.hpp"
#include "ar/lockdown.hpp"
#include "ar/canyon.hpp"
#include "ar/session.hpp"
#include "ar/sky_rock.hpp"
#include "ar/snake.hpp"

namespace ar_pilot {

using namespace ar;

struct Pilot {
    double t = 0, yaw = 0, pitch = 0, tilt = 25;   // degrees; pitch: nose up
    double roll = 0, bank = 0;                     // right side down; and what it is rolling to
    double nose = 0, spin = 0;                     // turned about its own upright from the way it flies; and what it is turning to
    Vec3 p, v;
    int k = 0;                                     // steps of 10 ms

    // One step towards goal (NED) at speed, arriving slowly only if it is to stay there.
    void to(const Vec3& goal, double speed, bool stay = false) {
        const Vec3 d = goal - p;
        const double l = norm(d);
        const Vec3 want = l > 1e-6 ? d * ((stay ? std::min(speed, l * 1.5) : speed) / l) : Vec3();
        steer(want);
    }
    void steer(const Vec3& want) {
        const double dt = 0.01;
        Vec3 a = (want - v) * 4;
        const double al = norm(a);
        if (al > 30) a = a * (30 / al);
        v = v + a * dt;
        p = p + v * dt;
        const double along = std::hypot(v.x, v.y);
        if (along > 1) yaw += std::max(-3.0, std::min(3.0, angle_diff(std::atan2(v.y, v.x) / kDeg, yaw)));
        const double want_pitch = v.z > 4 && along < v.z ? -75 : -std::min(35.0, along * 1.8);
        pitch += std::max(-2.0, std::min(2.0, want_pitch - pitch));
        roll += std::max(-4.0, std::min(4.0, bank - roll));
        nose += std::max(-6.0, std::min(6.0, spin - nose));
        t = ++k * dt;
    }
    Quat body() const { return motion::qmul(from_euler(roll, pitch, yaw), axis_angle(0, 0, 1, nose * kDeg)); }
    Pose pose() const {
        Pose o;
        o.q = motion::qmul(body(), camera_mount(tilt));
        o.p = p;
        o.v = v;
        o.att = o.north = o.pos = true;
        return o;
    }
    // What a session gets of this step: the gyro, and at their own pace the attitude, the
    // fixes and the height.
    void feed(Session& s) const {
        s.gyro(t, pose().q);
        if (k % 20 == 0) {   // as the flight controller has it: the body's own roll, pitch and heading
            const Vec3 x = rotate(body(), { 1, 0, 0 }), y = rotate(body(), { 0, 1, 0 }), z = rotate(body(), { 0, 0, 1 });
            s.fc_attitude(t + 0.03, std::atan2(y.z, z.z) / kDeg, -std::asin(std::max(-1.0, std::min(1.0, x.z))) / kDeg, std::fmod(std::atan2(x.y, x.x) / kDeg + 360, 360));
        }
        if (k % 10 == 0) {
            const double c = std::atan2(v.y, v.x) / kDeg;
            s.gps_ned(t + 0.08, p - v * 0.0 + Vec3{ 0, 0, -p.z }, 2, 14, std::hypot(v.x, v.y), c < 0 ? c + 360 : c);
        }
        if (k % 15 == 0) s.height(t + 0.03, -p.z, -v.z);
    }
};

// Into the race's next gate as it asks, off by so many degrees more.
inline void bank_for(Pilot& q, const AirRace& g, double off = 0) {
    q.bank = q.spin = 0;
    if (!g.count()) return;
    const double ahead = dot(g.gate(0).c - q.p, g.gate(0).normal());
    if (ahead > -0.5 && norm(g.gate(0).c - q.p) < 6 + 0.25 * norm(q.v)) (g.gate(0).spun() ? q.spin : q.bank) = g.gate(0).ask() + off;
}

// To the nearest pellet the way to which is clear of the tail; with the tail in the way, over it.
inline void fly_snake(Pilot& q, const Snake& g, double speed) {
    Vec3 at[Snake::kPellets];
    const int n = g.targets(at, Snake::kPellets);
    if (!n) { q.to({ q.p.x + 10 * std::cos(q.yaw * kDeg), q.p.y + 10 * std::sin(q.yaw * kDeg), std::min(q.p.z, -8.0) }, speed); return; }
    const double clear = Snake::kHitM + 1.5;
    Vec3 goal = at[0];
    for (int i = n - 1; i >= 0; i--) if (g.off_tail(q.p, q.p, at[i], clear) >= clear) goal = at[i];
    const Vec3 d = goal - q.p;
    const double l = norm(d);
    const Vec3 on = l > 20 ? q.p + d * (20 / l) : goal;
    const bool over_it = std::hypot(d.x, d.y) < 2;   // (straight down to it, whatever is near)
    if (!over_it && std::min(g.off_tail(q.p, q.p, on, clear), g.off_tail(q.p, q.p, q.p + q.v * 0.8, clear)) < clear) q.to(on - Vec3{ 0, 0, 8 }, speed);
    else q.to(goal, speed);
}

// Round the rock to before one mouth of a tunnel, in at it and out at the other.
inline void fly_tunnel(Pilot& q, const SkyRock& g, int which, int end, double speed) {
    const bool in = g.running() == which;
    const SkyRock::Tunnel& u = g.tunnel(which);
    const Vec3 m = u.mouth(end), out = u.out[end], off = q.p - m;
    const double ahead = dot(off, out), aside = norm(off - out * ahead);
    const double slow = std::min(speed, 9.0);
    if (in || (ahead > -1 && ahead < 16 && aside < 1.3)) {      // along its middle, a little ahead of where it is
        const int n = u.n;
        auto at = [&](int i) { return u.at[end ? n - 1 - i : i]; };
        int near = 0;
        double best = 1e9, along = 0;
        for (int i = 0; i + 1 < n; i++) {
            const Vec3 d = at(i + 1) - at(i);
            const double k = std::max(0.0, std::min(1.0, dot(q.p - at(i), d) / dot(d, d))), o = norm(at(i) + d * k - q.p);
            if (o < best) { best = o; near = i; along = k * norm(d); }
        }
        double go = 3.0 + (ahead > 0 ? 0 : along);
        Vec3 to = m - out * 2.0;
        if (ahead <= 1) {
            int i = near;
            while (i + 1 < n && go > norm(at(i + 1) - at(i))) { go -= norm(at(i + 1) - at(i)); i++; }
            to = i + 1 < n ? at(i) + (at(i + 1) - at(i)) * (go / norm(at(i + 1) - at(i))) : at(n - 1) + u.out[1 - end] * (go + 1);
        }
        q.to(to, slow);
        return;
    }
    for (int i = 0; i < g.tunnels(); i++)                       // just out of a mouth: on, away from the rock, first
        for (int e = 0; e < 2; e++) {
            const Vec3 w = g.tunnel(i).out[e], o = q.p - g.tunnel(i).mouth(e);
            const double on = dot(o, w);
            if (on > -1 && on < 9 && norm(o - w * on) < 3) { q.to(g.tunnel(i).mouth(e) + w * 14, slow); return; }
        }
    const Vec3 s = m + out * 11.0, c = g.middle();
    const double r = g.half() + 7, dx = q.p.x - c.x, dy = q.p.y - c.y, d = std::hypot(dx, dy), here = std::atan2(dy, dx);
    if (u.kind == SkyRock::kShaft && end == 0) {
        if (-q.p.z > -s.z - 3) q.to(s, speed, true);                        // over it: across to it
        else if (d < g.half() + 3) q.to({ c.x + std::cos(here) * (r + 4), c.y + std::sin(here) * (r + 4), q.p.z }, slow);
        else q.to({ c.x + std::cos(here) * r, c.y + std::sin(here) * r, s.z }, speed);
        return;
    }
    const double turn = std::remainder(std::atan2(s.y - c.y, s.x - c.x) - here, 2 * kPi);
    if (d < g.half() + 1 && std::fabs(turn) > 0.15) q.to({ c.x + std::cos(here) * r, c.y + std::sin(here) * r, q.p.z }, slow);
    else if (std::fabs(turn) > 0.25) q.to({ c.x + std::cos(here + (turn > 0 ? 0.35 : -0.35)) * r, c.y + std::sin(here + (turn > 0 ? 0.35 : -0.35)) * r, s.z }, speed);
    else q.to(s, speed, true);
}
inline void fly_rock(Pilot& q, const SkyRock& g, double speed) {
    if (!g.up() || g.lit() < 0) q.to({ 0, 0, -12 }, std::min(speed, 6.0));
    else if (g.running() >= 0) fly_tunnel(q, g, g.running(), g.run_end(), speed);
    else fly_tunnel(q, g, g.lit(), g.lit_end(), speed);
}

// Standing in the air where it is told to, and turning to the machine that takes aim, or else to the nearest one
// round: as fast as so many degrees a second, off by so many.
inline void fly_lockdown(Pilot& q, const Lockdown& g, const Vec3& stand, double dps = 150, double off = 0) {
    q.to(stand, 1.0, true);
    const Vec3 fw = q.pose().forward();
    const double now = std::atan2(fw.y, fw.x) / kDeg;
    double best = 1e9, turn = 0;
    for (int i = 0; i < g.machines(); i++) {
        const Lockdown::Machine& m = g.machine(i);
        const double a = angle_diff(std::atan2(m.c.y - q.p.y, m.c.x - q.p.x) / kDeg, now), cost = std::fabs(a) - (m.aims >= 0 ? 400 : 0);
        if (cost < best) { best = cost; turn = a; }
    }
    turn += off;
    q.yaw += std::max(-dps * 0.01, std::min(dps * 0.01, turn * 0.08));
}

// Over the canyon to before the falling water, down to the river, along it and out over the edge.
inline void fly_canyon(Pilot& q, const Canyon& g, double speed, double over = 3.6) {
    if (!g.up()) { q.to({ 6 * std::cos(q.t * 0.6), 6 * std::sin(q.t * 0.6), -10 }, std::min(speed, 5.0)); return; }   // (its heading is found from the way it flies)
    double off;
    const double at = g.along_way(q.p, &off), h = -q.p.z - g.way_at(at).bed;
    if (g.running() || (at < g.head() + 1 && std::fabs(off) < 2.5 && h < over + 1.5)) {
        const double on = at + std::max(2.5, speed * 0.45);
        Vec3 to = g.way_at(on).p;
        to.z = -g.way_at(on).bed - over;
        q.to(to, speed);
        return;
    }
    const double top = g.high() + 2;
    const Vec3 s = g.way_at(std::max(0.0, g.head() - 8)).p;
    const double far = std::hypot(s.x - q.p.x, s.y - q.p.y);
    if (far < 1.5) q.to({ s.x, s.y, -g.way_at(g.head() - 8).bed - over }, 6, true);
    else if (-q.p.z < top - 1) q.to({ q.p.x, q.p.y, -top - 1 }, 6);
    else q.to({ s.x, s.y, -top }, 11, true);
}

// Where to fly for the game that is out: to its first target and on through it.
inline void fly_game(Pilot& q, const Session& s, double speed) {
    const Game* g = s.games().game();
    Vec3 to[2];
    int n = g ? g->targets(to, 2) : 0;
    if (g && (g->wave().waiting() || g->wave().running())) { q.to({ 0, 0, -10 }, std::min(speed, 5.0), true); return; }   // a world comes up: seen from where it is
    if (s.games().id() == GameId::kCoins && static_cast<const CoinRun*>(g)->set() < CoinRun::kCoins) n = 0;   // still setting them
    if (s.games().id() == GameId::kTower) {
        const DiveTower* d = static_cast<const DiveTower*>(g);
        if (d->up()) {
            const Vec3 top = d->ring(0).c - Vec3{ 0, 0, 8 };
            if (d->next() || q.v.z > 6) {                       // diving: straight down, and out of it in time
                const double h = -q.p.z;
                const Vec3 c = d->ring(2).c;
                q.steer({ (c.x - q.p.x) * 2, (c.y - q.p.y) * 2, h > -c.z + 5 ? 14.0 : h > -c.z ? 9.0 : 0.0 });
            } else if (std::hypot(q.p.x - top.x, q.p.y - top.y) < 0.7 && q.p.z < top.z + 2) q.steer({ 0, 0, 14 });
            else if (-q.p.z < -top.z - 3 && std::hypot(q.p.x - top.x, q.p.y - top.y) < 12) q.steer({ (q.p.x - top.x) * 2, (q.p.y - top.y) * 2 + 3, -8 });
            else q.to(top, speed, true);
            return;
        }
    }
    if (s.games().id() == GameId::kSnake) { fly_snake(q, *static_cast<const Snake*>(g), speed); return; }
    if (s.games().id() == GameId::kSkyRock && static_cast<const SkyRock*>(g)->up()) { fly_rock(q, *static_cast<const SkyRock*>(g), speed); return; }
    if (s.games().id() == GameId::kLockdown) { fly_lockdown(q, *static_cast<const Lockdown*>(g), { 25, 0, -10 }); return; }
    if (s.games().id() == GameId::kCanyon) { fly_canyon(q, *static_cast<const Canyon*>(g), std::min(speed, 7.0)); return; }
    if (s.games().id() == GameId::kAirRace) bank_for(q, *static_cast<const AirRace*>(g));
    if (n) { q.to(to[0], speed); return; }
    const double a = q.t * speed / 40;                          // nothing to fly to: round the field
    q.to({ 45 * std::cos(a), 45 * std::sin(a), -10 - 6 * std::sin(a * 0.7) }, speed);
}

// A made-up course for a game that is flown over the pilot's own ("uses": ["courses"]): five gates round the
// take-off, told to the game as the goggles do it (ar/session).
struct MadeUpCourse {
    std::vector<ar::GateNed> gates;
    ar::Race race;
    ar::SceneState st;
    int laps = 0;                       // of this flight
    MadeUpCourse() {
        for (int i = 0; i < 5; i++) {
            const double a = 2 * ar::kPi * i / 5;
            ar::GateNed g;
            g.c = { 45 * std::cos(a), 45 * std::sin(a), -10.0 - i };
            g.heading = a / ar::kDeg + 90;   // (along the way round)
            gates.push_back(g);
        }
        race.set_gates(gates);
        st.pass_t.assign(gates.size(), -1e9);
        st.pass_p.assign(gates.size(), ar::Vec3{});
    }
    // Where to fly: through the next gate, and on; from beside it, to where it is straight ahead first.
    ar::Vec3 next(const ar::Vec3& p) const {
        const ar::GateNed& g = gates[(size_t)race.next_gate()];
        const double along = dot(p - g.c, g.normal()), off = std::fabs(dot(p - g.c, g.right()));
        return along < 0 && off < 2 - along ? g.c + g.normal() * 6 : g.c - g.normal() * 14;
    }
    void step(ar::Game& game, double t, const ar::Vec3& p) {
        const double before = race.has_best() ? race.best() : 0;
        std::vector<ar::RaceEvent> ev;
        race.step(t, p, &ev);
        std::vector<ar::CourseEvent> told;
        bool lap = false;
        for (const ar::RaceEvent& e : ev) lap = lap || e.kind == ar::RaceEvent::kLap;
        for (const ar::RaceEvent& e : ev) {
            ar::CourseEvent c;
            c.kind = e.kind == ar::RaceEvent::kPass ? ar::CourseEvent::kGate : e.kind == ar::RaceEvent::kLap ? ar::CourseEvent::kLap : ar::CourseEvent::kLapStart;
            c.gate = e.gate + 1;
            c.t = e.t;
            c.lap_s = e.lap_s;
            c.before_s = before;
            c.best = e.kind == ar::RaceEvent::kLapStart ? !lap : e.best;
            laps += e.kind == ar::RaceEvent::kLap;
            st.pass_t[(size_t)e.gate] = e.t;
            st.pass_p[(size_t)e.gate] = p;
            told.push_back(c);
        }
        if (game.own_course()) told.clear();   // (it flies one of its own: the goggles count no laps on this one)
        ar::CourseNow n;
        n.at = &gates;
        n.name = "MADE UP";
        n.gates = (int)gates.size();
        n.next = race.next_gate() % n.gates + 1;
        n.dist = norm(gates[(size_t)(n.next - 1)].c - p);
        n.in_lap = race.in_lap();
        n.lap = race.lap_number();
        n.laps = laps;
        n.lap_s = race.lap_time(t);
        n.last_s = race.last();
        n.best_s = race.has_best() ? race.best() : 0;
        n.have_delta = race.delta(&n.delta_s);
        game.course(t, n, told);
    }
    void draw(const ar::Lens& lens, const ar::Pose& p, double t, ar::Scene* out) const { ar::build_scene(lens, p, gates, race, t, st, out); }
    // What the goggles' own panel says of it, where the game says nothing itself.
    void says(double t, const ar::Vec3& p, ar::GameText* o) const {
        if (race.in_lap()) std::snprintf(o->title, sizeof(o->title), "LAP %d   %s", race.lap_number(), ar::format_time(race.lap_time(t)).c_str());
        else std::snprintf(o->title, sizeof(o->title), "GATE 1 TO START");
        std::snprintf(o->sub, sizeof(o->sub), "BEST %s    GATE %d/%d  %.0f M", race.has_best() ? ar::format_time(race.best()).c_str() : "--.--", race.next_gate() + 1, (int)gates.size(),
                      norm(gates[(size_t)race.next_gate()].c - p));
    }
};

}  // namespace ar_pilot
