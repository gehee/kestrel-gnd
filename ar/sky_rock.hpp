#pragma once
// Floating Island (AR panel): an island of cut stone hanging in the air, with tunnels to fly through.
//
// A broad slab, up to 76 m across: flat on top, its sides cliffs of columns each broken off at a
// depth of its own, ragged underneath; no two are alike. Two to four tunnels go through it: straight,
// sloping or curved ones from side to side, and in a big one a shaft that drops in from the top
// and bends out of its side. One entrance is lit: in there and out at the other end scores, the
// harder the tunnel and the sooner after the one before the more. Into the stone scores nothing
// and ends the chain.
//
// Its lowest point is over the ground by what the field asks (Field::low) and more, and its
// tunnels are far over that: nothing of it asks for low flying. Like the other games it knows
// nothing of trees, wires or people. Not indoors.
//
// Two looks (SceneState::look) of the one island: cut stone under lines of light, and low-poly - grass, earth
// and rock on those very faces, and pines, houses, a stream and its fall on top (ar/sky_rock_art.cpp).
// What is hit is the rock, the same in both; what stands on it is not, and keeps clear of every mouth.
#include <memory>
#include <vector>

#include "ar/games.hpp"
#include "ar/lowpoly.hpp"

namespace ar {

// The island: its shape and its tunnels, where it hangs, how it is drawn, and which tunnel the way flown goes through
// or where it runs into the stone. What that is worth is the game's.
class Island {
public:
    static constexpr int kTunnels = 4;            // at most
    static constexpr double kTunnelM = 3.0;       // a tunnel's clear radius,
    static constexpr double kShaftM = 3.5;        // the shaft's
    static constexpr double kWallM = 2.0;         // the least stone between two of them (and rather more than half of it over one)
    static constexpr double kCollarM = 1.0;       // the cut stone round an entrance: so wide
    static constexpr double kReachM = 3.0;        // and no farther than this out of the rock
    static constexpr double kOverLowM = 1.0;      // its lowest point, over the least the field asks for
    static constexpr double kOverTopM = 5.0;      // under the ceiling over a shaft, to drop into it
    static constexpr double kHomeM = 30.0;        // its nearest side from the take-off
    static constexpr double kClearM = 10.0;       // none comes up nearer to the quad than this, nor to where it is in a second
    static constexpr double kFarM = 300.0;        // farther than this it is not drawn

    enum Kind : uint8_t { kStraight, kSloping, kCurved, kShaft };

    static constexpr int kSides = 8, kMostAt = 28;
    struct Tunnel {
        Kind kind = kStraight;
        double r = kTunnelM;
        int n = 0;                                // its axis: at[0] and at[n - 1] in the planes of its two mouths
        Vec3 at[kMostAt];
        Vec3 wall[kMostAt][kSides];               // its walls' corners round each of those
        Vec3 out[2];                              // the way out of each mouth
        Vec3 rim[2][kSides], foot[2][kSides];     // a mouth's collar: its outer edge, and where that meets the rock
        Vec3 mouth(int end) const { return end ? at[n - 1] : at[0]; }
    };

    virtual ~Island() = default;

    bool up() const { return up_; }
    Vec3 middle() const { return { o_.x, o_.y, o_.z + high_ / 2 }; }
    double half() const { return half_; }         // all of it is within this of its middle, along the ground
    double top() const { return -o_.z; }          // its highest and
    double bottom() const { return top() - high_; }   // its lowest, over the take-off
    int size() const { return size_; }            // 0 the biggest
    int tunnels() const { return n_; }
    const Tunnel& tunnel(int i) const { return tun_[i]; }
    int lit() const { return lit_; }
    int lit_end() const { return lit_end_; }      // the mouth to go in by
    int running() const { return run_; }          // the tunnel being flown (-1: none),
    int run_end() const { return run_end_; }      // from this mouth
    bool in_stone(const Vec3& p) const;           // in the rock and in none of its tunnels, as they are drawn
    int tunnel_at(const Vec3& p, double wider = 0) const;   // -1: in none
    const lowpoly::Props& props() const { return props_; }   // what stands on it, in the low-poly look
    // The faces that look has painted, each a flat one with n corners.
    int painted() const { return (int)art_.size(); }
    int painted(int i, const Vec3** v) const { *v = &art_v_[art_[(size_t)i].first]; return art_[(size_t)i].n; }
    int corners() const { return (int)vert_.size(); }
    const Vec3& corner(int i) const { return vert_[(size_t)i]; }

    bool indoors() const { return indoors_; }     // it is not put up: not in a room,
    bool low_field() const { return low_field_; } // or there is no height for it,
    bool crowded() const { return crowded_; }     // or where it would come up is where the quad is
    bool pull_out(double t) const { return t - pull_t_ < 0.4; }   // down the shaft so fast that the bend out of it is missed

protected:
    virtual WorldHost& host() = 0;
    // The way flown goes through a tunnel, in at one mouth and out at the other: lit, the lit one the way it is lit.
    // And into the stone, once for each time. Told as it is found: another may be lit before the next is looked at.
    virtual void through_tunnel(const Step& s, int which, bool lit, double t) = 0;
    virtual void into_rock(const Step& s) = 0;

    void none();                                  // it is gone, and all there was of it
    void take_down() { up_ = placed_ = false; run_ = -1; host().rise().none(); }
    enum Put { kNoPlace, kNotYet, kDone };
    Put put(const Step& s, const Field& f, bool* no_room);   // up in kDone: light_next then
    void watch(const Step& s, const Field& f);    // each picture while it is up
    void light_next();
    void draw_island(double t, const Pen& bare, const SceneState& st) const;
    // Words over the lit mouth: false, that is not to be seen now.
    bool label_lit(const Pen& pen, const SceneState& st, Scene* out, const char* text) const;
    int ways_on(Vec3* out, int max) const;

    int big_ = 0;                                 // the largest size it may be
    bool up_ = false;
    int lit_ = -1, lit_end_ = 0;
    Vec3 last_at_{ 1e9, 1e9, 0 };

private:
    struct Tri { uint16_t v[3]; uint16_t first = 0, n = 0, first_new = 0, edge = 0, edges = 0, art = 0, arts = 0; Vec3 normal, mid; float light = 0; };   // its pieces: what the mouths leave of it
    struct Piece { uint32_t first; uint8_t n; };
    struct Edge { Vec3 a, b; int16_t f[2]; };     // between two of them
    struct Item { double far; int16_t what; };    // drawn from the farthest to the nearest

    const Wave& rising() const { return const_cast<Island*>(this)->host().rise(); }
    void shape(double r, double h);
    void bound();
    bool within(const Vec3& p) const;             // the rock as if whole
    bool bore(Kind k, double r, double h, double over_top);
    void cut();
    void join();
    void mouth_planes(int which, int e, Vec3 at[kSides + 1], Vec3 out[kSides + 1]) const;

    // The low-poly look (ar/sky_rock_art.cpp).
    // Made a part for each picture before it comes up; false: there is more to do. By numbers of its own, begun
    // from the game's: those go on as if it were not there.
    bool dress();
    void dress_faces(Rng& rng, int from, int to);
    void dress_top(Rng& rng);
    bool top_at(double x, double y, double* z) const;
    void move_art(const Vec3& by);
    Rgb struck(const Rgb& c, const Vec3& at, double t) const;
    void paint_face(double t, const Pen& pen, const SceneState& st, int which) const;
    void paint_top(double t, const Pen& pen, const SceneState& st) const;
    void paint_props(double t, const Pen& pen, const SceneState& st) const;
    void paint_fall(double t, const Pen& pen, const SceneState& st) const;
    void paint_smoke(double t, const Pen& pen) const;
    void paint_frame(double t, const Pen& pen, const SceneState& st, int which, int end, float seen) const;
    Rgb mouth_colour(const SceneState& st, int which, int end) const;

    struct Facet { uint32_t first; uint8_t n; Rgb c; float far; };   // far: all of it within this of its first corner
    struct Patch { Vec3 v[4]; Rgb c; };           // flat, lying on its top
    int dress_ = -1;                              // the next part of it (-1: not begun)
    Rng art_rng_;
    std::vector<double> hem_;                     // how far under the grass's hem each corner is
    std::vector<Facet> art_;                      // each face's, in the order of the faces
    std::vector<Vec3> art_v_;
    std::vector<float> art_k_;                    // how light each of those corners is
    std::vector<Patch> path_, shadow_, stream_;
    struct Fleck { Vec3 v[3]; Rgb c; };           // blades of grass and flowers, seen from near
    std::vector<Fleck> fleck_;
    lowpoly::Props props_;
    int fall_ = -1;                               // the face its water falls down (-1: none),
    Vec3 fall_top_, fall_foot_, fall_side_, fall_out_;   // from here to here, so wide to each side, and the way out of it

    // The same from models on the graphics chip (ar/sky_rock_3d.cpp), for a pen that has a stage.
    struct Models;
    mutable std::shared_ptr<Models> models_;      // (made when it is first drawn, some of it for each picture until it comes up)
    bool modelled(const Pen& pen, const SceneState& st) const;   // made; if not, a little more of it is now
    bool make(Models& m, const SceneState& st) const;
    void draw_models(double t, const Pen& bare, const Pen& pen, const SceneState& st, int in) const;
    bool blocked(const Vec3& eye, const Vec3& p) const;
    void clear_tunnels(const solid::Shape& whole, std::vector<solid::Shape>* out) const;
    void wall_model(const Tunnel& u, int seg, const SceneState& st, bool low, Parts* out) const;
    void fall_model(Parts* out) const;
    double near_face(const Tri& f, const Vec3& eye) const;     // no part of it is nearer
    static double meets(const Vec3& a, const Vec3& d, const Vec3& p, const Vec3& q, const Vec3& r);

    struct Clip { int n = 0; Vec3 eye, normal[kSides]; };   // what is seen through a mouth
    void walls(double t, const Pen& pen, const SceneState& st, const Tunnel& u, int seg, const Clip* clip) const;
    void rings(double t, const Pen& pen, const SceneState& st, int which, int seg, const Clip* clip) const;
    void collar(double t, const Pen& pen, const SceneState& st, int which, int end, int side) const;
    void frame(double t, const Pen& pen, const SceneState& st, int which, int end, float seen) const;
    void pointer(double t, const Pen& pen, const SceneState& st, float seen) const;
    Vec3 over(int which, int end) const;          // where the arrow to a mouth has its tip
    void mouth(double t, const Pen& pen, const SceneState& st, int which, int end) const;
    bool hidden(const Vec3& eye, const Vec3& p) const;
    Rgb stone(const SceneState& st, double light, const Vec3& at, double t, float warm = 0) const;

    bool low_field_ = false, indoors_ = false, stuck_ = false, placed_ = false, crowded_ = false;
    int size_ = 0, tries_ = 0, bores_ = 0;
    bool bent_ = false;                           // it has a tunnel that is not just straight
    double half_ = 0, high_ = 0, over_m_ = 0;     // (and what there is over it, under the ceiling)
    Vec3 o_;                                      // the middle of its top
    struct Box { float x0, x1, y0, y1, z0; };     // round each, to pass over most of them quickly
    std::vector<Vec3> vert_, piece_v_;
    std::vector<Box> box_;
    mutable int asked_ = 0;                       // how often within() was
    std::vector<Tri> tri_;
    std::vector<Piece> piece_;
    std::vector<Edge> edge_;
    std::vector<uint16_t> by_face_;               // each face's edges
    mutable std::vector<Item> order_;             // (kept, not to allocate while drawing)
    struct Cone { Vec3 way; double cosine = 1; int16_t what = 0; };
    mutable std::vector<Cone> cone_;
    struct Cones { F4 x, y, z, cosine; };         // the same, four at a time
    mutable std::vector<Cones> cones_;
    enum : uint8_t { kAway, kBehind, kSeen, kDrawn };   // a face, in this picture
    mutable std::vector<uint8_t> drawn_;
    int n_ = 0;
    Tunnel tun_[kTunnels];
    Vec3 inner_[kTunnels][2];                     // how far in from a mouth the rock is not whole round it
    int run_ = -1, run_end_ = 0, last_ = -1;
    double hit_t_ = -1e9, pull_t_ = -1e9;
    Vec3 hit_p_, quad_;
};

class SkyRock : public Game, public Island, private WorldHost {
public:
    static constexpr int kMostChain = 5;
    static constexpr double kChainS = 30.0;       // out of the next lit tunnel within this: once more its points
    static constexpr double kSameS = 3.0;         // the same tunnel again sooner than this: nothing
    static constexpr int kOtherPoints = 25;       // a tunnel, or a way through it, that is not the lit one
    static constexpr int points_of(Kind k) { return k == kStraight ? 100 : k == kSloping ? 150 : k == kCurved ? 200 : 250; }

    void draw(double t, const Pen& pen, const SceneState& st) const override;
    void labels(double t, const Pen& pen, const SceneState& st, Scene* out) const override;
    int targets(Vec3* out, int max) const override;
    std::string best_text() const override;

    int score() const { return score_; }
    int best() const { return best_; }
    int chain() const { return chain_; }
    int passed() const { return passed_; }
    int lit_passed() const { return lit_passed_; }
    int hits() const { return hits_; }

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
    void through_tunnel(const Step& s, int which, bool lit, double t) override;
    void into_rock(const Step& s) override;

    bool far_ = false;
    int last_through_ = -1;
    double last_t_ = -1e9, lit_t_ = -1e9, rock_t_ = -1e9;
    int score_ = 0, best_ = 0, chain_ = 0, passed_ = 0, lit_passed_ = 0, hits_ = 0;
};

}  // namespace ar
