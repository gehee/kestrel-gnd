#pragma once
// A world (Floating Island, Sky Canyon) with a quad flown through it, all of it made up: the same one every time, to
// draw it one way and another and compare (hud/ar_replay on the goggles, tools/ar_models_shot on a PC).
#include <memory>
#include <vector>

#include "tools/test/ar_pilot.hpp"

namespace ar_pilot {

class WorldFlight {
public:
    static constexpr double kFps = 100;
    // Flown for so long from where the world is up, its rise with it.
    WorldFlight(GameId id, uint32_t seed, double seconds) : id_(id), seed_(seed) {
        begin();
        Pilot q = q_;
        for (int i = 0; i < (int)(seconds * kFps); i++) {
            pose_.push_back(q.pose());
            game().step(time(i), q.pose(), field_);
            if (!game().wave().over()) {                 // it comes up: looked at from where it is
                const Vec3 to = id_ == GameId::kCanyon ? Vec3{ 6 * std::cos(q.t * 0.6), 6 * std::sin(q.t * 0.6), -10 } : Vec3{ 0, 0, -10 };
                q.to(to, 3, id_ != GameId::kCanyon);
                if (id_ == GameId::kSkyRock) {
                    const Vec3 m = static_cast<SkyRock&>(game()).middle();
                    q.yaw += std::clamp(angle_diff(std::atan2(m.y - q.p.y, m.x - q.p.x) / kDeg, q.yaw), -2.0, 2.0);
                }
            } else if (id_ == GameId::kCanyon) fly_canyon(q, static_cast<const Canyon&>(game()), 9);
            else fly_rock(q, static_cast<const SkyRock&>(game()), 9);
        }
        begin();
    }
    Game& game() { return *games_->game(); }
    int size() const { return (int)pose_.size(); }
    const Pose& pose(int n) const { return pose_[(size_t)n]; }
    double time(int n) const { return t0_ + n / kFps; }
    // The game as it is at picture n (only on from there).
    void to(int n) { for (; at_ <= n && at_ < size(); at_++) game().step(time(at_), pose_[(size_t)at_], field_); }
    int at() const { return at_; }
    // From its start again.
    void begin() {
        games_ = std::make_unique<Games>();
        games_->set(id_, seed_);
        if (id_ == GameId::kCanyon) static_cast<Canyon&>(game()).ask((int)seed_);
        field_ = Field();
        field_.known = true;
        field_.radius = id_ == GameId::kCanyon ? 120 : 200;
        field_.limit = 120;
        Pilot q;
        auto up = [&] { return id_ == GameId::kCanyon ? static_cast<Canyon&>(game()).up() : static_cast<SkyRock&>(game()).up(); };
        for (int i = 0; i < 6000 && !up(); i++) {
            const bool round = id_ == GameId::kCanyon && -q.p.z > 9;
            q.to(round ? Vec3{ 6 * std::cos(q.t * 0.6), 6 * std::sin(q.t * 0.6), -10 } : Vec3{ 0, 0, -10 }, round ? 5 : 3, !round);
            if (!up()) game().step(q.t, q.pose(), field_);
        }
        up_ = up();
        if (id_ == GameId::kSkyRock) field_.radius = 1e5;
        q_ = q;
        t0_ = q.t + 0.01;
        at_ = 0;
    }
    bool up() const { return up_; }

private:
    GameId id_;
    uint32_t seed_;
    std::unique_ptr<Games> games_;
    Field field_;
    Pilot q_;
    std::vector<Pose> pose_;
    double t0_ = 0;
    int at_ = 0;
    bool up_ = false;
};

}  // namespace ar_pilot
