#pragma once
// Bando (AR panel): a building of light to fly into, the way an abandoned one is flown.
//
// It stands in the air on a grid of bays, one to three storeys high: walls and floors that
// tint the picture, windows and blown-out bays to fly through, holes in the floors and the
// roof one over the other to dive down, columns inside. One gap is lit: through it scores, the
// more the sooner after the one before, and another is lit. Any other gap scores a little.
// Through a wall or a floor scores nothing and ends the chain.
//
// Its lowest floor is over the ground by what the field asks (Field::low) and more, so nothing
// of it asks for low flying; and like the other games it knows nothing of trees, wires or
// people. Not indoors.
#include "ar/games.hpp"

namespace ar {

class Bando : public Game {
public:
    static constexpr int kBaysX = 5, kBaysY = 3, kStoreys = 3;   // at most
    static constexpr double kBayM = 8.0, kStoreyM = 7.0;
    static constexpr double kWindowM = 6.0, kWindowHighM = 4.5;  // a window, in the middle of its bay
    static constexpr double kOverLowM = 1.0;     // the lowest floor, over the least the field asks for
    static constexpr double kHomeM = 30.0;       // its nearest corner from the take-off
    static constexpr double kGapPoints = 25, kLitPoints = 100, kDivePoints = 250;
    static constexpr int kMostChain = 5;
    static constexpr double kChainS = 15.0;      // the next lit gap within this: once more its points
    static constexpr double kSameS = 3.0;        // the same gap again sooner than this: nothing
    static constexpr double kDiveS = 8.0;        // from the roof down through every floor's hole
    static constexpr double kFarM = 300.0;       // farther than this it is not drawn

    enum Kind : uint8_t { kSolid, kWindow, kOpen };
    enum Face : int8_t { kNoFace = -1, kFront, kBack, kLeft, kRight, kSlab };   // front: towards the take-off
    struct Gap {
        int8_t face = kNoFace, level = 0, i = 0, j = 0;   // a wall's: its storey and bay; a slab's: its level (0 the lowest floor) and bay each way
        bool operator==(const Gap& o) const { return face == o.face && level == o.level && i == o.i && j == o.j; }
    };

    void draw(double t, const Pen& pen, const SceneState& st) const override;
    int targets(Vec3* out, int max) const override;
    std::string best_text() const override;

    bool up() const { return up_; }
    int bays_x() const { return nx_; }
    int bays_y() const { return ny_; }
    int storeys() const { return n_; }
    double base() const { return base_; }                       // its lowest floor, over the take-off
    double length() const { return nx_ * kBayM; }
    double depth() const { return ny_ * kBayM; }
    double height() const { return n_ * kStoreyM; }
    // A place in it: along its front, into it, over its lowest floor.
    Vec3 world(double x, double y, double h) const { return { o_.x + u_.x * x + v_.x * y, o_.y + u_.y * x + v_.y * y, -(base_ + h) }; }
    Kind wall(int face, int storey, int bay) const { return (Kind)wall_[face][storey][bay]; }
    bool hole(int level, int i, int j) const { return slab_[level][i][j]; }
    int gaps() const { return gaps_n_; }
    const Gap& gap(int i) const { return gap_[i]; }
    int lit() const { return lit_; }
    Vec3 middle(const Gap& g) const;                             // of a gap,
    Vec3 normal(const Gap& g) const;                             // and the way through it (out of the building, or up)
    bool inside() const { return inside_; }
    int score() const { return score_; }
    int best() const { return best_; }
    int chain() const { return chain_; }
    int passed() const { return passed_; }
    int lit_passed() const { return lit_passed_; }
    int walls() const { return walls_; }
    int dives() const { return dives_; }

protected:
    void begin(double t) override;
    void fly(const Step& s, const Field& f) override;
    void end(double t) override;
    void say(double t, GameText* out) const override;

private:
    bool put(const Step& s, const Field& f);
    void build();
    void light(bool first);
    void crossed(const Step& s, const Gap& where, double u, double v, bool down, double tc);
    void corners(const Gap& g, Vec3 out[4]) const;
    int bays(int face) const { return face < kLeft ? nx_ : ny_; }
    Vec3 on_wall(int face, double s, double h) const;

    bool up_ = false, low_field_ = false, far_ = false, inside_ = false, indoors_ = false;
    int nx_ = 0, ny_ = 0, n_ = 0;
    Vec3 o_, u_{ 1, 0, 0 }, v_{ 0, 1, 0 }, last_at_{ 1e9, 1e9, 0 };
    double base_ = 0;
    uint8_t wall_[4][kStoreys][kBaysX] = {};
    bool slab_[kStoreys + 1][kBaysX][kBaysY] = {};
    int shaft_i_ = 0, shaft_j_ = 0;
    Gap gap_[2 * (kBaysX + kBaysY) * kStoreys + 3 * kStoreys + 2];
    int gaps_n_ = 0, lit_ = -1;
    Gap last_gap_, hit_;
    double last_gap_t_ = -1e9, lit_t_ = -1e9, hit_t_ = -1e9, pull_t_ = -1e9, dive_t0_ = 0;
    int dive_next_ = -1;
    int score_ = 0, best_ = 0, chain_ = 0, passed_ = 0, lit_passed_ = 0, walls_ = 0, dives_ = 0;
};

}  // namespace ar
