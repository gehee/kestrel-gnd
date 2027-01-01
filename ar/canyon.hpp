#pragma once
// Sky Canyon (AR panel): a gorge of floating land all about the pilot, with a river in it.
//
// Water falls out of the sky, runs down a bed of rock that hangs in the air and winds between two
// walls of land, and goes over an edge. Arches and covered stretches span it, tunnels cut through
// the necks between two of its bends, and spires and islets stand about. In at the falling water and out over the
// edge is a run against the clock; narrows flown without touching the sides, arches and tunnels found, and rock
// passed close by, score by themselves; and flying about in it with no aim at all is as good.
//
// It is made from a number (number()) and the field alone, so the same number at the same field is the same canyon
// (with no play area, from the same place to take off; in one, from about it).
// All that is solid is inside the play area, or the distance set from the take-off; never nearer to the
// take-off than home_m(), nor lower than kLowestM over the least the field asks for, nor over its top. The river's course
// is clear of rock for Way::half to each side all the way: pools width() across, and between them narrows that wind, kTightM
// across between high walls. A smaller field has a shorter one, down to kSizes' last.
//
// How it is built, which is also what makes it cheap and right where there is no depth buffer: the ground
// is laid out in cells, each all that is nearest to a point of its own (Voronoi's). What is solid in a cell is a slab of
// it, or two (a floor and a roof), and all that is drawn of a slab stays inside its cell. Cells in the order of
// their points' distance from the eye, along the ground, are then in the right order to be painted,
// from any place; and from the nearest on, what they hide of those behind them is known before those are worked out.
// What is hit is what is drawn: the very same facets (in_rock).
#include <memory>
#include <unordered_map>
#include <vector>

#include "ar/games.hpp"
#include "ar/lowpoly.hpp"

namespace ar {

// What happens in the canyon, to the game that is played in it: told as it is found.
struct GorgeEvents {
    virtual ~GorgeEvents() = default;
    virtual void stands(const Step& s) = 0;                              // it is up
    virtual void into_rock(const Step& s) = 0;                           // once for each time
    virtual void by_rock(const Step& s, double m) = 0;                   // so near to rock, and past it without touching it
    virtual void under(const Step& s, int find, bool first, double t) = 0;   // through a find; the first time in this flight
    virtual void out_of_narrows(const Step& s, double since) = 0;        // a stretch of narrows from end to end, in it since then
    virtual void run_begins(const Step& s, double t) = 0;                // in at the falling water,
    virtual void run_ends(const Step& s, double t, double secs) = 0;     // out over the edge, so long after,
    virtual void run_lost(const Step& s) = 0;                            // or out of the gorge for too long
};

// The canyon itself: laid out, put up, drawn, and what the way flown goes into, by and through. What that is worth, and
// what rock costs, is the game's.
class Gorge {
public:
    virtual ~Gorge() = default;
    static constexpr double kLowestM = 3.0;       // the lowest rock, over the least the field asks for (so 6 m over the ground)
    static constexpr double kSpaceM = 4.6;        // from one cell's point to the next, about
    static constexpr double kTightM = 5.0;        // the river's clear width in the narrows, at the least,
    static constexpr double kBendM = 9.5;         // and their tightest bend, along the middle
    static constexpr double kWallM = 11.0;        // rock between one bend and the next
    static constexpr double kArchM = 10.0;        // clear height over the river under an arch,
    static constexpr double kCaveM = 8.0;         // over it under a long covered stretch,
    static constexpr double kCutM = 3.8;          // and a tunnel's clear width to each side,
    static constexpr double kCutHighM = 7.5;      // and its height
    static constexpr double kThickM = 4.0;        // the least rock over an arch or a tunnel
    static constexpr double kLeastHighM = 19.0;   // from its lowest rock to the field's top, at the least
    static constexpr double kMostHighM = 44.0;    // and no higher than this, trees and all
    static constexpr double kEndM = 10.0;         // free way before the falling water and past the edge
    static constexpr double kMostLongM = 330.0;   // the whole way, ends and all,
    static constexpr double kLeastLongM = 52.0;   // and the least of it
    static constexpr double kHomeOffM = 5.0;      // the take-off may be so far from what it was laid out round, and it is the same one still
    static constexpr double kClearM = 8.0;        // it does not come up with rock nearer to the quad than this
    static constexpr double kFarM = 420.0;        // farther than this it is not drawn
    static constexpr double kTouchM = 1.0;        // so far into the rock, all round: a hit (the place is a metre or two off)
    static constexpr double kOverM = 17.0;        // higher over the river than this is not in the gorge
    static constexpr double kOutS = 5.0;          // out of the gorge for longer than this: the run is over
    static constexpr double kCloseM = 3.5, kCloserM = 2.0;   // rock this near, to the side: close
    static constexpr int kMostNumber = 999;

    struct Size { double wide, home, wall, least; };   // the clear width of its pools, clear round the take-off, a wall at its thickest, how long it has to be at least
    static constexpr int kSizes = 4;
    static constexpr Size size_of(int k) {
        return k == 0 ? Size{ 16, 20, 13, 170 } : k == 1 ? Size{ 14, 16, 10, 120 } : k == 2 ? Size{ 12, 13, 8, 80 } : Size{ 10, 10, 6, kLeastLongM };
    }

    enum Kind : uint8_t { kArch, kCave, kNeck };   // over the river; over a long stretch of it; a tunnel from one bend to another
    struct Find {                                 // something to fly under or through
        Kind kind = kArch;
        double s = 0, s2 = 0, half = 4;           // where on the river (a tunnel: both its ends), and half its length along it
        Vec3 a, b;                                // a tunnel's axis, on its floor
        Vec3 at, way;                             // its middle, and the way through it, level
        double wide = 0, floor = 0, roof = 0;     // clear there: to each side, and the heights (over the take-off)
        bool found = false;                       // this flight
    };
    struct Way { Vec3 p; double s = 0, bed = 0, half = 0; };   // along the river's middle: how far, how high the bed is there (over the take-off), and how far to each side it is clear
    struct Narrow { double s0, s1; };             // a stretch where it is kTightM wide

    bool up() const { return up_; }
    int number() const { return number_; }
    int size() const { return size_; }
    double width() const { return size_of(size_).wide; }
    double home_m() const { return size_of(size_).home; }
    double low() const { return low_; }           // nothing solid is lower (over the take-off)
    double high() const { return high_; }         // nor higher
    int ways() const { return (int)way_.size(); }
    const Way& way(int i) const { return way_[(size_t)i]; }
    double head() const { return head_; }         // where on the way the water comes down,
    double edge() const { return edge_; }         // and where it goes over the edge
    Way way_at(double s) const;
    double half_at(double s) const;
    int narrows() const { return (int)narrow_.size(); }
    const Narrow& narrow(int i) const { return narrow_[(size_t)i]; }
    // The nearest of the way to p, along the ground: how far along it; and off, to the right of it.
    double along_way(const Vec3& p, double* off) const;
    int finds() const { return (int)find_.size(); }
    const Find& find(int i) const { return find_[(size_t)i]; }

    bool in_rock(const Vec3& p) const;            // in what is drawn as solid
    bool deep_in_rock(const Vec3& p) const;       // and by the GPS's margin: a hit
    double beside(const Vec3& p) const;           // how far to the nearest rock to a side, m; up to kCloseM
    int slabs() const { return (int)slab_.size(); }
    int facets() const { return (int)facet_.size(); }
    const Vec3* facet(int i) const { return facet_[(size_t)i].v; }   // its three corners
    const lowpoly::Props& props() const { return props_; }

    int found() const { return found_; }          // of its finds, in this flight
    bool running() const { return running_; }     // on a run
    double run_at() const { return t0_; }         // since then,
    double done() const { return done_; }         // and so much of the river behind, 0..1
    double away(double t) const { return running_ ? t - out_t_ : 0; }   // out of the gorge for so long on it
    bool indoors() const { return indoors_; }     // it is not put up: not in a room,
    bool low_field() const { return low_field_; } // or there is no height for it,
    bool crowded() const { return crowded_; }     // or the quad is where its rock would be
    struct Drawn { int cells = 0, seen = 0, facets = 0; };
    const Drawn& drawn() const { return drawn_; }   // of the last picture

    // Whose dice and wave it has, and who is told.
    void belongs(WorldHost* h, GorgeEvents* e) { host_ = h; told_ = e; }
    void ask(int number) { asked_ = number; }     // this one from now on, in place of the one there is; 0: the one there is, or if there is none one by chance
    void from_the_start(double t);                // nothing found, no run: what is up stays up
    void another() { number_ = 0; lay_anew(); }   // the next is another one
    void lay_anew() { stage_ = -1; made_ = false; }   // (the same number, but the field is another)
    void take_down() { up_ = false; }
    void end_run() { running_ = false; }
    // Each picture. True: no room for it, looked for again later.
    bool fly_in(const Step& s, const Field& f, bool look, bool* no_room);
    void draw_gorge(double t, const Pen& bare, const SceneState& st) const;   // (not the streaks)
    // Words over what there is to fly to, while no run is on; each find's, by its kind.
    void label_gorge(const Pen& pen, const SceneState& st, Scene* out, const char* run, const char* const find[3]) const;
    int ways_on(Vec3* out, int max) const;

private:
    static constexpr int kMostCorners = 14;
    // What is solid: Land from the top down to its underside or to a roof's; Low a tunnel's floor, or the river's bed.
    enum Fill : uint8_t { kNone = 0, kMass, kSpan, kTunnel, kSpire };   // (a roof, a tunnel's roof: over something)
    struct Cell {
        double x = 0, y = 0;
        int16_t n = 0;                            // corners (0: not worked out)
        int16_t corner[kMostCorners], next[kMostCorners];   // and the cell across the side from each to the one after it (-1: none)
        Fill fill = kNone;
        bool bed = false, barred = false;         // barred: nothing solid here
        float s = 0, off = 0, least = 0, room = 0;   // of its point; how near to the way any of it is; and to where that is clear
        float top = 0, roof = 0, floor = 0, under = 0, bed_top = 0, bed_under = 0;
        int16_t stack = -1, more = -1;            // more: another in the same bin
        bool land() const { return fill != kNone; }
        bool roofed() const { return fill == kSpan || fill == kTunnel; }
    };
    struct Corner {
        double x = 0, y = 0;
        float s = 0, off = 0;
        int16_t cell[3] = { -1, -1, -1 };
        float h[6] = {};                          // as Cell's six,
        uint8_t have = 0;                         // those there are, a bit each
        // Its rock from the top down, and the river's bed: the points a wall's facets have here.
        int32_t first = -1;
        int8_t points = 0, at[6] = { -1, -1, -1, -1, -1, -1 };   // where among them each of the six is
    };
    enum { kTop, kRoofAt, kFloorAt, kUnder, kBedTop, kBedUnder };
    struct Facet { Vec3 v[3]; Vec3 normal; float k[3]; Rgb c; float far; uint8_t water; };   // water: 1 it runs, 2 it falls
    struct Slab { uint32_t first = 0; uint16_t n = 0; int16_t cell = -1; float z0 = 0, z1 = 0, in0 = 0, in1 = 0; float px[kMostCorners], py[kMostCorners], lo[kMostCorners], hi[kMostCorners]; };   // in0..in1: solid all over it; and the least of it at each corner: where, from and to
    struct Stack { float x, y, r, z0, z1; int16_t cell, slab[2] = { -1, -1 }, prop[3] = { -1, -1, -1 }, find = -1; bool fall = false, lip = false; };

    enum Put { kNoPlace, kNotYet, kDone };
    Put make(const Field& f, bool* no_room);
    void plan(const Field& f);
    double edge_room(const Field& f, double x, double y) const;
    void walk(const Field& f);
    void lay_way();
    void lay_finds(const Field& f);
    bool lay_cell(double x, double y, double apart);
    void lay_cells(const Field& f);
    void shape_cell(int c);
    bool allowed(const Field& f, const Cell& c) const;
    void fill_cells(const Field& f);
    void more_rock(const Field& f);
    void close_slits(const Field& f);
    void raise_corners();
    void line_corner(const Field& f, int k);
    void build(int from, int to);
    void plant();
    int cell_at(double x, double y) const;
    double knot(const std::vector<float>& k, double s) const;
    double bed_at(double s) const;
    Wave& rising() const { return host_->rise(); }
    bool clear_of(const Vec3& a, const Vec3& b, double m) const;

    // The picture (ar/canyon_art.cpp).
    Rgb struck(const Rgb& c, const Vec3& at, double t) const;
    void paint_slab(double t, const Pen& pen, const SceneState& st, const Slab& s, float seen) const;
    void paint_fall(double t, const Pen& pen, const SceneState& st) const;
    void paint_lip(double t, const Pen& pen, const SceneState& st) const;
    void paint_find(double t, const Pen& pen, const SceneState& st, const Find& f) const;
    void paint_far(const Pen& pen, const SceneState& st, int prop, double d) const;
    // And drawn by the graphics chip, where the pen has a stage (ar/canyon_3d.cpp).
    struct Models;
    bool make_models(Models& m) const;
    bool modelled(const Pen& pen) const;          // its models are there; if not, a little more of them is now
    void draw_models(double t, const Pen& pen, const SceneState& st) const;
    mutable std::shared_ptr<Models> models_;
    void water(const Pen& pen, const SceneState& st, double t, const Vec3& top, const Vec3& down, const Vec3& out, const Vec3& side, double wide, double in_m, double out_m) const;

    Rng lay_;
    WorldHost* host_ = nullptr;
    GorgeEvents* told_ = nullptr;
    int asked_ = 0, number_ = 0, stage_ = -1, part_ = 0, size_ = 0;
    bool up_ = false, made_ = false, low_field_ = false, crowded_ = false, indoors_ = false;
    Vec3 home_;                                   // what it is laid out round
    double low_ = 0, high_ = 0, reach_ = 0, river_ = 2.4;
    double x0_ = 0, y0_ = 0, x1_ = 0, y1_ = 0;
    std::vector<Way> way_, best_way_;
    double best_way_q_ = -1e9;
    int walks_ = 0;
    double head_ = 0, edge_ = 0;
    std::vector<float> thick_[2], rim_[2], shelf_[2];
    struct Gap { int side; double s; };
    std::vector<Gap> gap_;
    std::vector<Narrow> narrow_;
    std::vector<Find> find_;
    std::vector<double> rapid_;
    double drop_ = 0;

    int nx_ = 0, ny_ = 0;
    std::vector<int16_t> bin_;                    // squares of kSpaceM, each with the first of the cells whose points are in it
    std::vector<Cell> cell_;
    std::vector<Corner> corner_;
    std::unordered_map<uint64_t, int> known_;   // corners by their three cells, while they are made
    std::vector<Vec3> line_;                      // the corners' points
    std::vector<Facet> facet_;
    std::vector<Slab> slab_;
    std::vector<Stack> stack_;
    lowpoly::Props props_;
    std::vector<Rgb> prop_tone_;
    Vec3 fall_foot_, lip_;                        // where the falling water comes down, and the edge
    double fall_top_ = 0;                         // from so high

    static constexpr int kBins = 720;             // directions round the eye, for what is hidden
    mutable std::vector<std::pair<float, int>> order_;
    mutable std::vector<uint8_t> seen_;
    mutable float bin_lo_[kBins], bin_hi_[kBins];
    mutable Drawn drawn_;

    bool stuck_ = false, running_ = false;
    double t0_ = 0, out_t_ = 0, hit_t_ = -1e9, near_t_ = -1e9, near_m_ = 1e9, in_since_ = 0, done_ = 0;
    Vec3 hit_p_, quad_;
    int found_ = 0, in_narrow_ = -1, from_ = 0;
};

class Canyon : public Game, public Gorge, private WorldHost, private GorgeEvents {
public:
    static constexpr double kHitS = 3.0;          // on the clock for touching rock
    static constexpr int points_of(Kind k) { return k == kArch ? 100 : k == kCave ? 150 : 250; }
    static constexpr int kAgainPoints = 25, kClosePoints = 10, kCloserPoints = 20, kRunPoints = 200, kCleanPoints = 300, kNarrowPoints = 50, kMostChain = 5;

    Canyon() { belongs(this, this); }
    Canyon(const Canyon&) = delete;
    Canyon& operator=(const Canyon&) = delete;

    void draw(double t, const Pen& pen, const SceneState& st) const override;
    void labels(double t, const Pen& pen, const SceneState& st, Scene* out) const override;
    int targets(Vec3* out, int max) const override;
    std::string best_text() const override;
    void restart(double t) override;              // the same canyon,
    void again(double t) override;                // another one
    void moved(double t, const Field& f) override;

    // The one to be in at each flight (0: another each time). Told anew, another than the one that is up takes its place.
    void ask(int number) { if (number != kept_) { kept_ = number; Gorge::ask(number); } }

    int score() const { return score_; }
    int hits() const { return hits_; }
    int clean_narrows() const { return narrows_; }   // flown through from end to end and not touched
    int runs() const { return runs_; }
    double best_s() const { return best_s_; }     // the best run in this canyon (0: none)
    double last_s() const { return last_s_; }

protected:
    void begin(double t) override;
    void fly(const Step& s, const Field& f) override;
    void end(double t) override;
    void say(double t, GameText* out) const override;

private:
    Rng& dice() override { return rng_; }
    Wave& rise() override { return wave_; }
    double rate(const Step& s, const Field& f, const Vec3& c, double near_m, double far_m, const Vec3& last) override { return worth(s, f, c, near_m, far_m, last); }
    void stands(const Step& s) override;
    void into_rock(const Step& s) override;
    void by_rock(const Step& s, double m) override;
    void under(const Step& s, int find, bool first, double t) override;
    void out_of_narrows(const Step& s, double since) override;
    void run_begins(const Step& s, double t) override;
    void run_ends(const Step& s, double t, double secs) override;
    void run_lost(const Step& s) override;
    void again_from(double t);
    void score(double t, int points, const char* what);

    int kept_ = 0;
    bool far_ = false, clean_ = false;
    double late_ = 0, rock_t_ = -1e9, counted_t_ = -1e9, close_t_ = -1e9;
    int score_ = 0, best_ = 0, hits_ = 0, runs_ = 0, chain_ = 0, narrows_ = 0;
    double best_s_ = 0, last_s_ = 0;
};

}  // namespace ar
