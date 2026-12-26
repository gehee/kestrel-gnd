#pragma once
// The video link's strength over the whole flying field, as a cloud of small dots hanging in
// the air, at every height, near and far: green, amber and red where it was measured, grey
// where it was not (AR panel > Signal Map).
//
// The colour is the HUD's link warning (ui/link_warning.hpp: the screen's edge, the VIDEO
// track) where the quad was: where the edge flashed amber the dots are amber, where it flashed
// red, or the picture froze, red, until the place is flown again without. The worst of one time
// through a place counts, however short.
//
// How much the link had left there is kept with it, dB (gnd::link_left_db), in cells of 4 m;
// only estimate() uses it. The quad only measures where it flies, so the rest of the space is estimated from
// that: the signal falls 20 dB each time the pilot is ten times farther (free space), from a
// level that is what the cells near a dot say, and away from them what most cells say. A cell
// reaches farther outwards than across: what stands between it and the pilot stands between
// the pilot and what is behind it too.
//
// A dot shows its colour only near a place flown, or one where the link was lost: all of it
// within 6 m, none past 9 m, a blend between. Past that it is neutral grey, whatever the
// estimate says of it: the estimate is not drawn, estimate() gives it. No dots at all until
// ready(): grey ones alone would say nothing.
//
// Known limits: a place is one figure, whatever way the quad was turned; an obstacle not flown
// behind yet is not known; the radio's SNR stops rising close to the pilot, so what is far is
// guessed too weak rather than too strong until it is flown.
//
// The dots are a lattice about the camera, each put off its corner by a fixed amount so that no
// rows show, that goes with it: a dot left behind comes back in front, 160 m round. Coordinates:
// ar/geom's (NED, metres).
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "ar/geom.hpp"
#include "ar/lens.hpp"

namespace ar {

struct Mesh2D;
struct Pose;

class SignalMap {
public:
    // Under these, dB left: amber, red, where the HUD's warning is not told (Cell::warn).
    static constexpr float kAmberDb = 15.0f, kRedDb = 9.0f;
    static constexpr double kCellM = 4.0;
    static constexpr int kMaxCells = 3000;         // the least flown go first past it
    static constexpr int kNXY = 32, kNZ = 9;       // the lattice, and its steps, m
    static constexpr double kStepXY = 5.0, kStepZ = 4.0;

    struct Cell {
        int16_t x = 0, y = 0, z = 0;   // cells from the pilot
        float level = 0;               // dB left + 20 log10(metres from the pilot)
        float weight = 0;              // readings, up to kMaxWeight (kLostWeight: the link went)
        int8_t warn = -1;              // the HUD's link warning there, the last time through: 0 none,
                                       // 1 amber, 2 red (-1: not told, by the level)
    };
    // Kept between flights: where the pilot stood, and the cells about them.
    struct Kept {
        double lat = 0, lon = 0;
        std::vector<Cell> cells;
    };

    SignalMap();
    void clear();                      // the cells and the pilot
    bool has_pilot() const { return has_pilot_; }
    const Vec3& pilot() const { return pilot_; }
    // Where the receiver is. Only while there are no cells: they are counted from it.
    void set_pilot(const Vec3& p);
    // left_db was read at p, while the HUD's link warning was at warn (0 none, 1 amber, 2 red;
    // below 0: by left_db).
    void add(const Vec3& p, float left_db, int warn = -1) { set(p, left_db, false, warn); }
    // The link went at p: nothing left there, whatever was read there and beside it before,
    // until it is flown again.
    void lost(const Vec3& p) { set(p, 0, true, 2); }
    size_t cells() const { return cells_.size(); }
    // Something is known of the space: a few cells, not all beside the pilot.
    bool ready() const { return ready_; }
    // dB left at p, measured or not (a dot there shows it only if measured); how near a place
    // flown p is, 0..1.
    float estimate(const Vec3& p, float* measured = nullptr) const;
    // The dots, onto out, under what is drawn after.
    void draw(const Lens& lens, const Pose& pose, Mesh2D* out);

    std::vector<Cell> kept_cells() const;
    void restore(const Vec3& pilot, const std::vector<Cell>& cells);

private:
    static constexpr float kMaxWeight = 8, kLostWeight = 150;
    void set(const Vec3& p, float left_db, bool lost, int warned);
    static int warn_of(float left_db) { return left_db < kRedDb ? 2 : left_db < kAmberDb ? 1 : 0; }
    struct Known : Cell {
        float u[3] = {}, d = 0;   // from the pilot: the way, unit, and how far
        float px = 0, py = 0, pz = 0;          // and the place itself
        long last = -1000000;                  // the reading (reads_) last put here
    };
    struct Dot {
        int32_t ix = INT32_MIN, iy = 0, iz = 0;
        float x = 0, y = 0, z = 0;             // NED
        float u[3] = {}, d = 0;   // from the pilot
        float loss = 0;                        // 20 log10(d)
        float sum = 0, sum_level = 0;          // the cells' say
        float near = 0;                        // 0..1: a place flown
        int warn = 0;                          // the worst of the places flown about it
    };
    void from_pilot(float x, float y, float z, float* u, float* d) const;
    static float reach(const Dot& p, const Known& c);
    static float nearness(const Dot& p, const Known& c);
    void warn(Dot* p) const;           // its warn, from every cell
    void place(Dot* p) const;          // its figures, from every cell
    void put(const Known& c);
    void refresh();                    // the level most cells say
    void drop_least();
    static uint64_t key(int x, int y, int z) {
        return (uint64_t)(uint16_t)x | (uint64_t)(uint16_t)y << 16 | (uint64_t)(uint16_t)z << 32;
    }
    float level_at(const Dot& p) const;

    bool has_pilot_ = false, ready_ = false;
    Vec3 pilot_;
    double floor_z_ = 0;               // the lowest place flown (z down)
    float level_ = 0;
    int since_refresh_ = 0;
    long reads_ = 0;
    std::vector<Known> cells_;
    std::unordered_map<uint64_t, int> at_;
    std::vector<Dot> dots_;
};

// The maps kept, a file for each place a quad was flown from: "<quad>-<unix seconds>.txt".
class SignalFiles {
public:
    static constexpr double kSamePlaceM = 20.0;   // the pilot stood here before
    static constexpr int kKeep = 20;              // files; the oldest go
    explicit SignalFiles(std::string dir) : dir_(std::move(dir)) {}
    // The one for this quad from about here; false: none.
    bool load(const std::string& quad, double lat, double lon, SignalMap::Kept* k) const;
    // Written over the one from the same place, else a new one.
    bool save(const std::string& quad, const SignalMap::Kept& k, int64_t now_s) const;

private:
    std::string find(const std::string& quad, double lat, double lon) const;
    std::string dir_;
};

}  // namespace ar
