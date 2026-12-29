#pragma once
// A flight over again on the goggles, for how long the AR takes there: Floating Island drawn over a
// video file as the program draws it over the live picture, along poses worked out beforehand.
// Built with KESTREL_AR_REPLAY only (tools/bench/ar_replay_goggles.md).
#include <chrono>
#include <cstdio>
#include <memory>
#include <vector>

#include "ar/scene.hpp"
#include "ar/session.hpp"
#include "ar/sky_rock.hpp"
#include "tools/test/ar_pilot.hpp"

namespace hud {

class ArReplay {
public:
    // "FPS SEED FOV", then a line per picture: p v q, in the island's own frame.
    bool load(const char* path) {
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

private:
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
