#pragma once
// A flight over again on the goggles, for how long the AR takes there: Floating Island drawn over a
// video file as the program draws it over the live picture, along poses worked out beforehand; or
// AR Gates, round a course that is made up.
// Built with KESTREL_AR_REPLAY only (tools/bench/ar_replay_goggles.md).
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

#include "ar/scene.hpp"
#include "ar/session.hpp"
#include "ar/sky_rock.hpp"
#include "armod/script_game.hpp"
#include "tools/test/ar_pilot.hpp"
#include "tools/test/ar_world_flight.hpp"

namespace hud {

class ArReplay {
public:
    // "FPS SEED FOV", then a line per picture: p v q, in the island's own frame.
    // "gates": a course and a quad round it, both made up, and AR Gates' parts by turns (kParts).
    // "island", "canyon", or "island:SEED": that world and a flight through it, both made up; 100 pictures a second.
    bool load(const char* path) {
        if (!std::strncmp(path, "island", 6) || !std::strncmp(path, "canyon", 6)) {
            const uint32_t seed = path[6] == ':' ? (uint32_t)std::atoi(path + 7) : 3;
            world_ = path[0] == 'i' ? "ISLAND" : "CANYON";
            flight_ = std::make_unique<ar_pilot::WorldFlight>(path[0] == 'i' ? ar::GameId::kSkyRock : ar::GameId::kCanyon, seed, 60);
            fps_ = ar_pilot::WorldFlight::kFps;
            std::printf("ar replay: %s %u and a flight of %d pictures, made up: %s\n", world_, seed, flight_->size(), flight_->up() ? "up" : "NOT UP");
            return flight_->up();
        }
        if (!std::strncmp(path, "mod:", 4)) {      // "mod:FOLDER": a mod's script, flown live by a made-up pilot
            auto p = std::make_shared<armod::Package>();
            std::string why;
            if (!armod::load_path(path + 4, armod::PackageLimits(), p.get(), &why)) { std::printf("ar replay: %s\n", why.c_str()); return false; }
            mod_ = p;
            fps_ = 100;
            return true;
        }
        if (!std::strcmp(path, "gates")) return load_gates();
        FILE* f = std::fopen(path, "r");
        if (!f) return false;
        if (std::fscanf(f, "%lf %u %lf", &fps_, &seed_, &fov_) != 3) { std::fclose(f); return false; }
        ar::Pose p;
        p.att = p.north = p.pos = true;
        while (std::fscanf(f, "%lf %lf %lf %lf %lf %lf %lf %lf %lf %lf", &p.p.x, &p.p.y, &p.p.z, &p.v.x, &p.v.y, &p.v.z, &p.q.w, &p.q.x, &p.q.y, &p.q.z) == 10) pose_.push_back(p);
        std::fclose(f);
        if (pose_.empty() || !(fps_ > 0)) return false;
        begin();
        std::printf("ar replay: %zu poses at %.0f a second, island %u %s\n", pose_.size(), fps_, seed_, rock().up() ? "up" : "NOT UP");
        return rock().up();
    }
    // The scene for picture n of that pass.
    void frame(uint32_t pass, int n, int w, int h, const ar::SceneState& st, ar::Scene* out) {
        using Clock = std::chrono::steady_clock;
        out->clear();
        if (mod_) { frame_mod(pass, n, w, h, st, out); return; }
        if (flight_) { frame_world(pass, n, w, h, st, out); return; }
        if (!gates_.empty()) { frame_gates(pass, n, w, h, st, out); return; }
        if (pass != pass_ || n < at_ - 5) { pass_ = pass; begin(); }
        n = std::min(n, (int)pose_.size() - 1);
        if (n < 0) return;
        const auto a = Clock::now();
        for (; at_ <= n; at_++) rock().step(time(at_), pose_[(size_t)at_], field_);
        const auto b = Clock::now();
        const ar::Pen pen(ar::Lens::fisheye_hfov(w, h, fov_), pose_[(size_t)n], st.add_alpha, &out->mesh);
        rock().draw(time(n), pen, st);
        rock().labels(time(n), pen, st, out);
        rock().text(time(n), true, &out->game);
        out->world = true;
        const double us = std::chrono::duration<double, std::micro>(Clock::now() - b).count(), step = std::chrono::duration<double, std::micro>(b - a).count();
        n_++; sum_ += us; step_ += step;
        most_ = std::max(most_, us);
        verts_ += out->mesh.vertices();
        most_verts_ = std::max(most_verts_, out->mesh.vertices());
        if ((int)(n / fps_ / 5) != span_) {
            std::printf("AR REPLAY %s pass %u to %.0f s: %d drawn, %.0f us mean %.0f most, game %.0f us, vertices %ld mean %d most, passed %d hits %d\n",
                        st.low_poly() ? "lowpoly" : "neon", pass, n / fps_, n_, sum_ / n_, most_, step_ / n_, verts_ / n_, most_verts_, rock().passed(), rock().hits());
            span_ = (int)(n / fps_ / 5);
            n_ = most_verts_ = 0; sum_ = most_ = step_ = 0; verts_ = 0;
        }
    }

    // A world's: every 5 s of the flight what it took, and how it was drawn.
    void frame_world(uint32_t pass, int n, int w, int h, const ar::SceneState& st, ar::Scene* out) {
        using Clock = std::chrono::steady_clock;
        if (pass != pass_ || n < flight_->at() - 5) { pass_ = pass; flight_->begin(); span_ = 0; }
        n = std::min(n, flight_->size() - 1);
        if (n < 0) return;
        if (n / 500 != span_) {
            if (n_) std::printf("AR REPLAY %s %s %s, pass %u, %d-%d s: %d drawn, %.0f us mean %.0f most, worked out %ld triangles, models %ld in %.1f draws\n", world_, st.low_poly() ? "lowpoly" : "neon",
                                out->stage.on ? "models" : "as it was", pass, span_ * 5, span_ * 5 + 5, n_, sum_ / n_, most_, verts_ / 3 / n_, tris_ / n_, (double)calls_ / n_);
            span_ = n / 500;
            n_ = 0; sum_ = most_ = 0; verts_ = tris_ = calls_ = 0;
        }
        flight_->to(n);
        const auto a = Clock::now();
        ar::Pen pen(ar::Lens::fisheye_hfov(w, h, 128), flight_->pose(n), st.add_alpha, &out->mesh);
        if (out->stage.on) pen.set_stage(&out->stage);
        flight_->game().draw(flight_->time(n), pen, st);
        const double us = std::chrono::duration<double, std::micro>(Clock::now() - a).count();
        flight_->game().labels(flight_->time(n), pen, st, out);
        flight_->game().text(flight_->time(n), true, &out->game);
        out->world = true;
        n_++; sum_ += us; most_ = std::max(most_, us);
        verts_ += out->mesh.vertices();
        if (out->stage.on) {
            const auto& l = out->stage.whole();
            tris_ += (long)l.triangles();
            calls_ += (long)l.draw.size();
        }
        picture_ = n;
    }

    // A mod's: to its targets, or round in a circle where it has none. Every 5 s what its picture took on the processor.
    void frame_mod(uint32_t pass, int n, int w, int h, const ar::SceneState& st, ar::Scene* out) {
        using Clock = std::chrono::steady_clock;
        if (!game_ || pass != pass_ || n < at_ - 5) {
            pass_ = pass; at_ = 0; span_ = 0; said_stop_ = false;
            game_ = std::make_unique<armod::ScriptGame>(mod_);
            course_.reset(game_->on_course() ? new ar_pilot::MadeUpCourse : nullptr);
            q_ = ar_pilot::Pilot();
            q_.p = { 0, 0, -10 };
            t0_ = q_.t;
            field_ = ar::Field();
            field_.known = true;
            field_.radius = 200;
            field_.limit = 120;
        }
        if (n / 500 != span_) {
            if (n_) std::printf("AR REPLAY mod %s, pass %u, %d-%d s: %d drawn, step %.0f us mean %.0f most, draw %.0f us mean %.0f most, %d things up, models %ld triangles in %.1f draws, worked out %ld, answer %.2f ms slowest, late %d\n",
                                mod_->m.id.c_str(), pass, span_ * 5, span_ * 5 + 5, n_, step_ / n_, most_step_, sum_ / n_, most_, game_->count(), tris_ / n_, (double)calls_ / n_, verts_ / 3 / n_, game_->slowest_ms(), game_->late());
            span_ = n / 500;
            n_ = 0; sum_ = most_ = step_ = most_step_ = 0; verts_ = tris_ = calls_ = 0;
        }
        const auto a = Clock::now();
        while (q_.t < t0_ + n / fps_) {
            ar::Vec3 to[4];
            const double c = (q_.t - t0_) * 0.25;
            if (!game_->targets(to, 4)) to[0] = { 25 * std::cos(c), 25 * std::sin(c), -12 };
            q_.to(to[0], 9);
        }
        if (course_) course_->step(*game_, q_.t, q_.p);
        static_cast<ar::Game&>(*game_).step(q_.t, q_.pose(), field_);
        const auto b = Clock::now();
        ar::Pen pen(ar::Lens::fisheye_hfov(w, h, 128), q_.pose(), st.add_alpha, &out->mesh);
        if (out->stage.on) pen.set_stage(&out->stage);
        static_cast<const ar::Game&>(*game_).draw(q_.t, pen, st);
        const auto c = Clock::now();
        static_cast<const ar::Game&>(*game_).labels(q_.t, pen, st, out);
        static_cast<const ar::Game&>(*game_).text(q_.t, true, &out->game);
        out->world = true;
        const double us = std::chrono::duration<double, std::micro>(c - b).count(), step = std::chrono::duration<double, std::micro>(b - a).count();
        n_++; sum_ += us; most_ = std::max(most_, us); step_ += step; most_step_ = std::max(most_step_, step);
        verts_ += out->mesh.vertices();
        if (out->stage.on) { const auto& l = out->stage.whole(); tris_ += (long)l.triangles(); calls_ += (long)l.draw.size(); }
        if (game_->stopped() && !said_stop_) { said_stop_ = true; std::printf("AR REPLAY mod stopped at %.2f s: %s\n", n / fps_, game_->vm().why_text().c_str()); }
        at_ = n;
        picture_ = n;
    }

public:
    int picture() const { return picture_; }     // the one drawn last

private:
    std::unique_ptr<ar_pilot::WorldFlight> flight_;
    std::shared_ptr<const armod::Package> mod_;
    std::unique_ptr<armod::ScriptGame> game_;
    std::unique_ptr<ar_pilot::MadeUpCourse> course_;   // (for one that is flown over the pilot's own)
    ar_pilot::Pilot q_;
    double most_step_ = 0;
    bool said_stop_ = false;
    const char* world_ = "";
    int picture_ = -1;
    long tris_ = 0, calls_ = 0;
    static constexpr const char* kPart(int k) {
        constexpr const char* n[] = { "nothing", "all", "no text", "no line", "no ghost", "next gate alone", "built, not drawn", "text alone" };
        return n[k];
    }
    static constexpr int kParts = 8;
    bool load_gates() {
        const char* fps = std::getenv("KESTREL_REPLAY_FPS");
        fps_ = fps ? std::atof(fps) : 100;
        fov_ = 134;
        for (int i = 0; i < 8; i++) {   // round an oval, some 150 m in all
            const double a = 2 * ar::kPi * i / 8;
            ar::GateNed g;
            g.c = { 30 * std::cos(a), 18 * std::sin(a), -6 - 2 * std::sin(2 * a) };
            g.size = 6;
            gates_.push_back(g);
        }
        ar::smooth_headings(&gates_);
        race_.set_gates(gates_);
        ar_pilot::Pilot q;
        q.p = { 30, -20, -6 };
        int next = 0;
        double due = 0;
        for (int i = 0; i < 100 * 180 && pose_.size() < 100000; i++) {
            const ar::GateNed& g = gates_[(size_t)next];
            if (ar::norm(g.c - q.p) < 2.0) next = (next + 1) % 8;
            q.to(gates_[(size_t)next].c, 10);
            for (; due <= q.t; due += 1 / fps_) pose_.push_back(q.pose());
        }
        std::printf("ar replay: %zu poses round a made-up course\n", pose_.size());
        return true;
    }
    void frame_gates(uint32_t pass, int n, int w, int h, const ar::SceneState& st0, ar::Scene* out) {
        using Clock = std::chrono::steady_clock;
        if (pass != pass_ || n < at_ - 5) { pass_ = pass; at_ = 0; race_.set_gates(gates_); pass_t_.assign(gates_.size(), -1e9); }
        n = std::min(n, (int)pose_.size() - 1);
        if (n < 0) return;
        const int part = (int)(n / fps_ / 10) % kParts;
        if (part != part_) {
            if (part_ >= 0 && n_) std::printf("AR GATES %s, %s: %d drawn, %.0f us mean %.0f most, vertices %ld mean %d most\n", st0.low_poly() ? "lowpoly" : "neon", kPart(part_), n_, sum_ / n_, most_, verts_ / n_, most_verts_);
            part_ = part;
            n_ = most_verts_ = 0; sum_ = most_ = 0; verts_ = 0;
            std::printf("AR GATES now: %s\n", kPart(part));
        }
        std::vector<ar::RaceEvent> ev;
        for (; at_ <= n; at_++) {
            ev.clear();
            race_.step(at_ / fps_, pose_[(size_t)at_].p, &ev);
            for (const ar::RaceEvent& e : ev) if (e.gate >= 0 && e.gate < (int)pass_t_.size()) pass_t_[(size_t)e.gate] = e.t;
        }
        if (part == 0) return;
        ar::SceneState st = st0;
        st.pass_t = pass_t_;
        st.ghost = false;
        st.line = part != 3 && part != 5;
        const double t = n / fps_;
        const ar::Pose& p = pose_[(size_t)n];
        const ar::Lens lens = ar::Lens::fisheye_hfov(w, h, fov_);
        const auto b = Clock::now();
        ar::build_scene(lens, p, part == 5 ? std::vector<ar::GateNed>{ gates_[(size_t)race_.next_gate()] } : gates_, race_, t, st, out);
        if (part != 4 && part != 5) { const ar::Pen pen(lens, p, st.add_alpha, &out->mesh); ar::build_mate(pen, race_, t, 0, st.pal.text, st, out); }
        const double us = std::chrono::duration<double, std::micro>(Clock::now() - b).count();
        out->world = true;
        out->race.course = "MADE UP";
        n_++; sum_ += us; most_ = std::max(most_, us);
        verts_ += out->mesh.vertices();
        most_verts_ = std::max(most_verts_, out->mesh.vertices());
        if (part == 2) { out->race.show = false; out->labels = 0; out->plates.clear(); }
        if (part == 6 || part == 7) out->mesh.clear();
        if (part == 6) { out->race.show = false; out->labels = 0; out->plates.clear(); }
    }
    std::vector<ar::GateNed> gates_;
    std::vector<double> pass_t_;
    ar::Race race_;
    int part_ = -1;
    ar::SkyRock& rock() { return static_cast<ar::SkyRock&>(*games_->game()); }
    double time(int n) const { return t0_ + n / fps_; }
    void begin() {
        games_ = std::make_unique<ar::Games>();
        games_->set(ar::GameId::kSkyRock, seed_);
        ar_pilot::Pilot q;
        field_ = ar::Field();
        field_.known = true;
        field_.radius = 200;
        field_.limit = 120;
        while (-q.p.z < 9.5) { q.to({ 0, 0, -10 }, 6); if (-q.p.z < 2.9) rock().step(q.t, q.pose(), field_); }
        for (int i = 0; i < 1500 && !rock().up(); i++) { q.to({ 0, 0, -10 }, 3, true); rock().step(q.t, q.pose(), field_); }
        field_.radius = 1e5;
        t0_ = q.t + 5;
        at_ = 0;
        span_ = 0;
    }
    std::vector<ar::Pose> pose_;
    std::unique_ptr<ar::Games> games_;
    ar::Field field_;
    double fps_ = 0, fov_ = 128, t0_ = 0;
    uint32_t seed_ = 1, pass_ = 0;
    int at_ = 0, span_ = 0, n_ = 0, most_verts_ = 0;
    double sum_ = 0, most_ = 0, step_ = 0;
    long verts_ = 0;
};

}  // namespace hud
