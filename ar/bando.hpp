#pragma once
// Bando (AR panel): a building of light to fly into, the way an abandoned one is flown.
//
// It stands on the ground on a grid of bays, one to three storeys high: dark walls and floors
// with a little of the picture left in them, windows and blown-out bays to fly through, holes in the floors and the
// roof one over the other to dive down, columns inside. One gap is lit: through it scores, the
// more the sooner after the one before, and another is lit. Any other gap scores a little.
// Through a wall or a floor scores nothing and ends the chain.
//
// Its lowest floor is over the ground by what the field asks (Field::low) and more, and under it
// the walls go down to the ground closed all round, so nothing of it asks for low flying. The
// floors are level and the foot follows the ground's slope (GroundPlane), or is as high as the
// take-off where the ground is not known. Like the other games it knows nothing of trees, wires or people. Not indoors.
#include "ar/games.hpp"

namespace ar {

// The building: its shape, where it stands, how it is drawn, and which of its gaps the way flown goes through or what
// it runs into. What that is worth is the game's.
class Building {
public:
    static constexpr int kBaysX = 5, kBaysY = 3, kStoreys = 3;   // at most
    static constexpr double kBayM = 8.0, kStoreyM = 7.0;
    static constexpr double kWindowM = 6.0, kWindowHighM = 4.5;  // a window, in the middle of its bay
    static constexpr double kOverLowM = 1.0;     // the lowest floor, over the least the field asks for
    static constexpr double kPlinthM = 0.5;      // the least of the closed foot, however near the ground is
    static constexpr double kUnderM = 1.0, kFadeM = 1.0;   // its walls go on into the ground, which may be lower than thought; then fade
    static constexpr double kFootingM = 0.6;     // the line over the one where it meets the ground
    static constexpr double kSettledM = 0.15;    // the foot this near to the ground is left
    static constexpr double kCreep = 0.01, kCreepLeastMs = 0.1, kCreepMostMs = 0.6;   // else, seen, it goes there by so much of its distance a second
    static constexpr double kLiftM = 0.3;        // too near to the ground by more: up with it, once it is not seen
    static constexpr double kHomeM = 30.0;       // its nearest corner from the take-off
    static constexpr double kDiveS = 8.0;        // from the roof down through every floor's hole
    static constexpr double kFarM = 300.0;       // farther than this it is not drawn

    enum Kind : uint8_t { kSolid, kWindow, kOpen };
    enum Face : int8_t { kNoFace = -1, kFront, kBack, kLeft, kRight, kSlab };   // front: towards the take-off
    struct Gap {
        int8_t face = kNoFace, level = 0, i = 0, j = 0;   // a wall's: its storey and bay; a slab's: its level (0 the lowest floor) and bay each way
        bool operator==(const Gap& o) const { return face == o.face && level == o.level && i == o.i && j == o.j; }
    };

    struct Through { Gap gap; bool lit = false, dive = false; double t = 0; };   // dive: the last of the shaft's holes, down from the roof

    virtual ~Building() = default;

    bool up() const { return up_; }
    int bays_x() const { return nx_; }
    int bays_y() const { return ny_; }
    int storeys() const { return n_; }
    double base() const { return base_; }                       // its lowest floor, over the take-off
    double length() const { return nx_ * kBayM; }
    double depth() const { return ny_ * kBayM; }
    double height() const { return n_ * kStoreyM; }
    // Where the ground is under it, as it stands on it, over its lowest floor (so below 0).
    double foot(double x, double y) const;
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
    bool indoors() const { return indoors_; }                    // it is not put up: not in a room,
    bool low_field() const { return low_field_; }                // or there is no height for it
    bool pull_out(double t) const { return t - pull_t_ < 0.5; }  // sinking so fast that levelling out ends under its lowest floor
    std::string where(const Gap& g) const;                       // "FRONT, FLOOR 1", "IN THE ROOF"

protected:
    virtual WorldHost& host() = 0;
    // The way flown goes through a gap; and through what is not open. Told as it is found: the lit gap may be another
    // before the next is looked at.
    virtual void through(const Step& s, const Through& g) = 0;
    virtual void struck(const Step& s, const Gap& g) = 0;

    void none();                                                 // it is gone, and all there was of it
    bool put(const Step& s, const Field& f, bool* no_room);
    void watch(const Step& s, const Field& f);                   // each picture while it is up
    void light(bool first);
    void draw_building(double t, const Pen& bare, const SceneState& st) const;
    int middle_of_it(Vec3* out, int max) const;

    int big_ = 0, most_storeys_ = kStoreys;                      // the largest of kSizes it may be, and the most storeys
    bool lights_ = true;                                         // one gap is lit: another as soon as it is too near the ground
    bool up_ = false, inside_ = false;
    int lit_ = -1;
    Vec3 last_at_{ 1e9, 1e9, 0 };

private:
    void settle(const Step& s, const Field& f);
    void survey(const Field& f);
    bool clear(const Gap& g) const;
    bool unseen(const Pose& p) const;
    void build();
    void strike(const Step& s, const Gap& g);
    void crossed(const Step& s, const Gap& where, double u, double v, bool down, double tc);
    void corners(const Gap& g, Vec3 out[4]) const;
    int bays(int face) const { return face < kLeft ? nx_ : ny_; }
    Vec3 on_wall(int face, double s, double h) const;

    const Wave& rising() const { return const_cast<Building*>(this)->host().rise(); }

    bool low_field_ = false, indoors_ = false;
    int nx_ = 0, ny_ = 0, n_ = 0;
    Vec3 o_, u_{ 1, 0, 0 }, v_{ 0, 1, 0 };
    double base_ = 0;
    double ground_[4] = {};      // the ground at its corners over the take-off, as it is known: front left, front right, back left, back right;
    double foot_[4] = {};        // and as it stands on it
    bool found_ = false;         // that it is known, not only as high as the take-off
    double low_ = 0;             // Field::low
    uint8_t wall_[4][kStoreys][kBaysX] = {};
    bool slab_[kStoreys + 1][kBaysX][kBaysY] = {};
    int shaft_i_ = 0, shaft_j_ = 0;
    Gap gap_[2 * (kBaysX + kBaysY) * kStoreys + 3 * kStoreys + 2];
    int gaps_n_ = 0;
    Gap hit_;
    double hit_t_ = -1e9, pull_t_ = -1e9, dive_t0_ = 0;
    int dive_next_ = -1;
};

class Bando : public Game, public Building, private WorldHost {
public:
    static constexpr double kGapPoints = 25, kLitPoints = 100, kDivePoints = 250;
    static constexpr int kMostChain = 5;
    static constexpr double kChainS = 15.0;      // the next lit gap within this: once more its points
    static constexpr double kSameS = 3.0;        // the same gap again sooner than this: nothing

    void draw(double t, const Pen& pen, const SceneState& st) const override;
    int targets(Vec3* out, int max) const override;
    std::string best_text() const override;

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
    WorldHost& host() override { return *this; }
    Rng& dice() override { return rng_; }
    Wave& rise() override { return wave_; }
    double rate(const Step& s, const Field& f, const Vec3& c, double near_m, double far_m, const Vec3& last) override { return worth(s, f, c, near_m, far_m, last); }
    void through(const Step& s, const Through& g) override;
    void struck(const Step& s, const Gap& g) override;

    bool far_ = false;
    Gap last_gap_;
    double last_gap_t_ = -1e9, lit_t_ = -1e9, struck_t_ = -1e9;
    int score_ = 0, best_ = 0, chain_ = 0, passed_ = 0, lit_passed_ = 0, walls_ = 0, dives_ = 0;
};

}  // namespace ar
