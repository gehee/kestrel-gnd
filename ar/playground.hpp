#pragma once
// Freestyle Playground (AR panel): stations up at once, flown in any order for one score.
//
//   the dive tower   three rings to dive through (ar/games: DiveTower, as it was)
//   the trick box    a cube in the air that asks for a move; any trick read with the quad in it
//                    scores its points (motion/tricks), the one asked for twice
//   the loop gate    a ring flown through, looped over the top of and flown through again
//
// A station scored soon after another one counts double, then three times. Like the other games
// it knows nothing of trees, wires or people, and puts nothing where the quad would have to
// fly low.
#include <vector>

#include "ar/games.hpp"
#include "motion/trick_moves.hpp"

namespace ar {

class Playground : public DiveTower {
public:
    enum Station { kNoStation = -1, kTower, kBox, kGate };
    static constexpr double kBoxM = 12.0;        // the box's side,
    static constexpr double kBoxLeastM = 8.0;    // under a low ceiling less, down to this
    static constexpr double kBoxMidM = 16.0;     // its middle over the take-off
    static constexpr double kBoxSlackM = 2.0;    // out of it by this much is still in it
    static constexpr double kBoxLateS = 1.0;     // a trick is read a moment after it ends
    static constexpr double kDeepM = 8.0;        // moves that end lower are asked for with the box's foot this high
    static constexpr double kGateRadiusM = 3.0, kGateMidM = 9.0;
    static constexpr double kLoopRoomM = 10.0;   // over the gate's middle, under the ceiling
    static constexpr double kLoopSideM = 12.0;   // over the top no farther to a side than this
    static constexpr double kLoopS = 6.0;        // through, over and through again within this
    static constexpr double kApartM = 28.0;      // from one station to the next
    static constexpr double kChainS = 12.0;      // another station within this: its points times 2, then 3
    static constexpr int kMostMult = 3;

    Playground() { alone_ = false; }
    void trick(double t, const motion::Trick& tr) override;
    void draw(double t, const Pen& pen, const SceneState& st) const override;
    void labels(double t, const Pen& pen, const SceneState& st, Scene* out) const override;
    int targets(Vec3* out, int max) const override;
    std::string best_text() const override;

    bool box_up() const { return box_up_; }
    const Vec3& box() const { return box_; }
    double box_side() const { return side_; }
    int asked() const { return asked_; }             // the move asked for (motion::trick_moves), -1: none
    bool gate_up() const { return gate_up_; }
    const Hoop& gate() const { return gate_; }
    Vec3 gate_normal() const { return normal_; }
    bool looping() const { return loop_dir_ != 0; }
    int score() const { return score_; }             // this flight's
    int best_score() const { return best_score_; }
    int tricks() const { return tricks_; }
    int loops() const { return loops_; }
    int last_points() const { return last_points_; } // the last station's, with what it was multiplied by
    int mult() const { return 1 + chain_; }

protected:
    void begin(double t) override;
    void fly(const Step& s, const Field& f) override;
    void end(double t) override;
    void say(double t, GameText* out) const override;

private:
    bool find(const Step& s, const Field& f, double room, Vec3* at);
    void place(const Step& s, const Field& f);
    void ask();
    int add(double t, Station from, int points);
    void fly_gate(const Step& s);

    // The box.
    bool box_up_ = false, in_box_ = false, angle_ = false;
    Vec3 box_;
    double side_ = kBoxM, box_yaw_ = 0, foot_ = 0;   // foot: how high its lowest side is over the ground
    double in_box_t_ = -1e9, box_t_ = -1e9;          // in it last; scored in it last
    int asked_ = -1, asked_n_ = 0;
    char asked_name_[32] = "";
    std::vector<motion::MovePose> show_;             // the move asked for, flown: 30 poses a second
    double show_scale_ = 1;
    // The gate.
    bool gate_up_ = false, over_ = false;
    Hoop gate_;
    Vec3 normal_{ 1, 0, 0 };
    int loop_dir_ = 0;                               // through it this way, the loop not closed yet
    double loop_t0_ = 0, loop_off_ = 0, gate_t_ = -1e9;
    // The score.
    int score_ = 0, best_score_ = 0, tricks_ = 0, loops_ = 0, chain_ = 0, last_points_ = 0;
    Station last_from_ = kNoStation;
    double last_t_ = -1e9, place_t_ = -1e9;
};

}  // namespace ar
