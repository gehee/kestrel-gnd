#pragma once
// The low-poly look (Worlds' ART STYLE): things cut from flat facets, each of one colour, lit
// by one low, warm sun and a cool sky. The light is worked out once, when a thing is put up; a
// picture only turns, sorts and projects its facets.
#include <cstdint>
#include <vector>

#include "ar/draw.hpp"
#include "ar/field.hpp"
#include "ar/solid.hpp"
#include "ar/stage.hpp"

namespace ar {
namespace lowpoly {

// What it is all painted with.
constexpr Rgb kGrass{ 0.34f, 0.47f, 0.26f }, kMeadow{ 0.53f, 0.57f, 0.32f };
constexpr Rgb kEarth{ 0.46f, 0.31f, 0.22f }, kClay{ 0.62f, 0.45f, 0.32f };
constexpr Rgb kRock{ 0.63f, 0.57f, 0.55f }, kDeepRock{ 0.36f, 0.33f, 0.40f };
constexpr Rgb kCut{ 0.88f, 0.83f, 0.74f };                      // dressed stone
constexpr Rgb kWater{ 0.29f, 0.58f, 0.77f }, kFoam{ 0.86f, 0.95f, 1.0f };
constexpr Rgb kPine{ 0.23f, 0.48f, 0.31f }, kTrunk{ 0.42f, 0.28f, 0.19f };
constexpr Rgb kPlaster{ 0.94f, 0.90f, 0.84f }, kRoof{ 0.52f, 0.25f, 0.20f }, kWood{ 0.38f, 0.25f, 0.18f }, kLamp{ 1.0f, 0.80f, 0.42f };
constexpr Rgb kHaze{ 0.62f, 0.66f, 0.76f };

Vec3 sun();                                       // towards it
Rgb shade(const Rgb& base, const Vec3& normal);   // a facet's colour in that light
Rgb vary(const Rgb& c, Rng& rng, double by);      // a little lighter or darker: no two facets the same
// How much of the haze is before something so far away.
inline float haze(double d) { return (float)(0.42 * std::clamp((d - 45) / 230, 0.0, 1.0)); }

// Small things that stand on something: a pine, a house, a boulder, a bush. Each is made once, in
// the world, its facets in layers from its foot up; from above they are drawn in that order, from
// below the other way round.
class Props {
public:
    enum Kind : uint8_t { kPineTree, kHouse, kBoulder, kBush, kRoundTree };
    struct Prop {
        Kind kind = kPineTree;
        Vec3 at;                                  // the middle of its foot
        double r = 1, h = 1, turn = 0;            // so wide (half) and so high
        uint32_t vert = 0, face = 0;
        uint8_t verts = 0, faces = 0, layers = 0;
        uint8_t layer[6] = {};                    // where each layer's faces start
    };
    static constexpr double kGoneM = 2.0, kFadeM = 6.0;   // nearer than the second it fades, nearer than the first it is not there

    void clear() { prop_.clear(); vert_.clear(); tone_.clear(); face_.clear(); }
    static Vec3 chimney(const Prop& p);           // the top of a house's
    void add(Kind k, const Vec3& at, double r, double h, double turn, Rng& rng);
    void move(const Vec3& by);
    int count() const { return (int)prop_.size(); }
    const Prop& operator[](int i) const { return prop_[(size_t)i]; }
    // All of them, the farthest first; from: only those farther from here than that, to: no farther.
    void draw(const Pen& pen, float alpha, double nearest = 0, double farthest = 1e9) const;
    // One of them, alone and whatever its distance (for those who sort it among other things themselves), and its colour from afar.
    void draw_one(const Pen& pen, int i, float alpha) const;
    Rgb tone(int i) const;
    int facets() const { return (int)face_.size(); }
    // All of them as a model's parts (ar/stage): count() of them, then as many more with what is only seen from near.
    // One at a time, in that order, from which on: false when there is no more.
    bool model(int which, Parts* out) const;
    // How they are drawn of it: solid, but for those near enough to fade.
    void draw(const Parts& p, const Pen& pen, float alpha, scene3d::List* l, double nearest = 0, double farthest = 1e9, const uint8_t* seen = nullptr) const;   // seen: one for each, 0 where it is not

private:
    struct Face { uint8_t v[4]; bool fine; uint8_t over; Vec3 normal; Rgb c; };   // v[3] == v[0]: three corners; fine: only seen from near; over: lies on what it is part of, so many deep
    void face(int a, int b, int c, int d, const Rgb& base, const Vec3& heart, Rng& rng, double by = 0.05);
    static constexpr int kCorners = 200;          // of one, at most
    int corner(const Vec3& v, float tone = 1) { vert_.push_back(v); tone_.push_back(tone); return (int)(vert_.size() - prop_.back().vert) - 1; }
    void layer();
    std::vector<Prop> prop_;
    std::vector<Vec3> vert_;
    std::vector<float> tone_;                     // how light each corner is: darker where little of the sky is seen
    std::vector<Face> face_;
    mutable std::vector<std::pair<double, int>> order_;   // (kept, not to allocate while drawing)
    mutable std::vector<int8_t> level_;
};

// Round q's corners (n of them) and r's, the flat band between: each piece a shade of its own.
void band(const Pen& pen, const Vec3* q, const Vec3* r, int n, const Rgb& c, float alpha, double contrast = 0.16);

// The rest of the games' things, each drawn as it stands, nothing kept.
// A gate: a ring of twelve solid pieces round the opening, which is the hoop's own or a little more
// (its sides touch the circle). lit, 0..1, how much it shines by itself; flash: just passed; thin: as draw_hoop's.
void hoop(const Pen& pen, const Hoop& h, const Rgb& c, float lit, float flash, double thin);
// A six-sided coin with a raised rim, and a cut stone standing on its point; r: half as wide.
void coin(const Pen& pen, const Hoop& h, const Rgb& c, float lit);
void gem(const Pen& pen, const Vec3& at, double r, double turn, const Rgb& c, float lit);
// A bar of light and shade from which no two neighbours have the same, for a number: -1..1.
inline float uneven(int n) { return (float)((n * 7 + n / 3 * 5) % 11 - 5) / 5.0f; }

}  // namespace lowpoly
}  // namespace ar
