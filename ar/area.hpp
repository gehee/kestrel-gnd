#pragma once
// The play area (AR panel > Play Area): a polygon the pilot has flown round, inside which the games
// (ar/games) put everything they put up. The goggles know nothing of trees, wires or people;
// the pilot does, and says it once for a field with a button in the air.
//
// Its corners are where the quad was, NED metres; along the ground it is what counts, and the
// height of a corner is only where it is drawn. It is kept by place (AreaFiles).
#include <cstdint>
#include <string>
#include <vector>

#include "ar/geom.hpp"

namespace ar {

class Pen;
struct Rng;
struct SceneState;

struct Area {
    static constexpr int kMax = 16;           // corners
    static constexpr double kFenceM = 2.0;    // the least between anything put up and an edge
    int n = 0;
    Vec3 c[kMax];

    bool ok() const { return n >= 3; }
    // How far p is from the nearest edge along the ground, m: less than 0 outside.
    double room(const Vec3& p) const;
    double square_m() const;
    // Whether the way a->b along the ground crosses no edge.
    bool clear(const Vec3& a, const Vec3& b) const;
};

// The area with how much room there is all over it, worked out once: what is asked of it
// afterwards mostly costs a look into a table.
class PlayArea {
public:
    static constexpr int kN = 32;             // its cells each way
    void set(const Area& a);
    const Area& area() const { return a_; }
    bool ok() const { return a_.ok(); }
    // Whether p has at least so much room (Area::room).
    bool at_least(const Vec3& p, double m) const;
    // The most room there is anywhere in it: half its width at the widest.
    double widest() const { return widest_; }
    // Up to want places, anywhere in it alike, each with that much room and clear_m or more from
    // home. 0: there is no such place.
    int spots(Rng& rng, double room, const Vec3& home, double clear_m, Vec3* out, int want) const;

private:
    Vec3 middle(int i) const { return { x0_ + (i / kN + 0.5) * dx_, y0_ + (i % kN + 0.5) * dy_, 0 }; }
    Area a_;
    double x0_ = 0, y0_ = 0, dx_ = 1, dy_ = 1, reach_ = 0, widest_ = 0;   // reach: a cell's middle to its corner
    float room_[kN * kN] = {};
};

// One being made: a corner at a time, in the order it is flown round.
class AreaMaker {
public:
    static constexpr double kApartM = 5.0;    // a corner from every other
    static constexpr double kFarM = 500.0;    // from the take-off: past this a fix is taken to be wrong
    static constexpr double kWideM = 10.0;    // an area has somewhere at least this wide (a ring and its margins)
    bool on() const { return on_; }
    const Area& area() const { return a_; }
    void start() { on_ = true; a_ = Area(); }
    void cancel() { on_ = false; a_ = Area(); }
    // Each says what happened, for the picture; false: nothing was changed.
    bool put(const Vec3& p, const Vec3* home, std::string* say);
    bool undo(std::string* say);
    bool finish(Area* out, std::string* say);
    // Closed as it is now, two of its edges would cross.
    bool crossed() const;

private:
    bool on_ = false;
    Area a_;
};

// The areas kept, a file for each field: "<unix seconds>.txt", as the coins are, and like
// theirs with a latitude and longitude in it.
class AreaFiles {
public:
    struct Kept {
        double lat = 0, lon = 0;              // the first corner
        Area a;                               // metres from there
    };
    static constexpr double kNearM = 100.0;   // the quad this near to an area is at its field
    static constexpr int kKeep = 20;          // files; the oldest go
    explicit AreaFiles(std::string dir) : dir_(std::move(dir)) {}
    // The one of here: around the quad, or the nearest. False: none.
    bool load(double lat, double lon, Kept* k) const;
    // In the place of another (nullptr: of none).
    bool save(const Kept& k, const Kept* instead, int64_t now_s) const;
    bool remove(const Kept& k) const;

private:
    std::string file_of(const Kept& k) const;
    std::string dir_;
};

// Posts and a line from corner to corner, at the heights the quad was there. open: it is being
// made, and the edge that would close it is only hinted at - in amber if it would cross another.
// foot: how high the ground is at each corner (NED z), where the posts stand; none: as the take-off.
void draw_area(const Pen& pen, const Area& a, bool open, bool crossed, const SceneState& st, const double* foot = nullptr);

}  // namespace ar
