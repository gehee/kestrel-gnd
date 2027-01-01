/*
 * course.hpp - a made-up course and a flight round it, for fpvOS's AR Gates (kestrel-gnd ar/): ten gates, the racing line and
 * the ghost of the lap before, as in a race. The same pictures every time.
 *
 * (made-up figures: no real place or flight)
 */
#pragma once
#include <cmath>
#include <vector>

#include "ar/race.hpp"
#include "ar/scene.hpp"

class Course {
public:
    static constexpr double kLapS = 20;

    // lean: as it is drawn where the processor does it.
    Course(int w, int h, bool lean = true) : lens_(ar::Lens::fisheye_hfov(w, h, 134)) {
        state_.lean = lean;
        for (int i = 0; i < kGates; i++) {
            const double a = 2 * ar::kPi * i / kGates;
            ar::GateNed g;
            g.c = { 48 * std::cos(a) + 9 * std::cos(3 * a), 32 * std::sin(a), -(5 + 2.5 * std::sin(2 * a + 1)) };
            gates_.push_back(g);
        }
        for (int i = 0; i < kGates; i++) {
            const ar::Vec3 d = place(i + 0.01) - place(i - 0.01);
            gates_[i].heading = std::atan2(d.y, d.x) / ar::kDeg;
        }
        race_.set_gates(gates_);
        state_.pass_t.assign(kGates, -1e9);
        for (double t = -1.2 * kLapS; t < 0; t += 0.02) step(t);   // a lap already flown: it has a ghost
    }

    // The scene at t, seconds into the lap; t only goes up. The mesh is out->mesh.
    void scene(double t, ar::Scene* out) {
        const ar::Pose p = step(t);
        out->clear();
        ar::build_scene(lens_, p, gates_, race_, t, state_, out);
    }

private:
    static constexpr int kGates = 10;

    ar::Vec3 place(double u) const {   // through gate i at u = i
        const int i = (int)std::floor(u);
        const double f = u - i;
        auto g = [&](int k) { return gates_[((i + k) % kGates + kGates) % kGates].c; };
        return (g(0) * 2 + (g(1) - g(-1)) * f + (g(-1) * 2 - g(0) * 5 + g(1) * 4 - g(2)) * (f * f) +
                (g(0) * 3 - g(-1) - g(1) * 3 + g(2)) * (f * f * f)) * 0.5;
    }

    ar::Pose step(double t) {
        const double u = t / kLapS * kGates - 0.5;
        const ar::Vec3 a = place(u) - place(u - 0.1), b = place(u + 0.1) - place(u);
        const double heading = std::atan2(b.y, b.x) / ar::kDeg;
        const double turn = ar::angle_diff(heading, std::atan2(a.y, a.x) / ar::kDeg);
        ar::Pose p;
        p.att = p.north = p.pos = true;
        p.p = place(u) + ar::Vec3{ 0, 0, 0.6 * std::sin(1.7 * t) };
        p.v = b * (10 * kGates / kLapS);
        p.q = motion::qmul(ar::from_euler(3 * turn, -20 + 3 * std::sin(2.3 * t), heading), ar::camera_mount(25));
        events_.clear();
        race_.step(t, p.p, &events_);
        for (const ar::RaceEvent& e : events_)
            if (e.gate >= 0 && e.gate < kGates) state_.pass_t[e.gate] = e.t;
        return p;
    }

    ar::Lens lens_;
    std::vector<ar::GateNed> gates_;
    ar::Race race_;
    ar::SceneState state_;
    std::vector<ar::RaceEvent> events_;
};
