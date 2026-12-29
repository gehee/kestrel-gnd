#pragma once
// The gates of a course: where each is in the world, and the file that keeps them.
//
// The file has one gate a line, in degrees and metres:
//     lat lon height heading [size [over]]
// height above take-off (the barometer's zero), heading the way you fly through it
// (clockwise from north), size the side of the square (default 5 m). over: the height over the
// ground under it, where the goggles knew that when it was dropped (ar/vio's plane); goggles
// from before it leave it unread. '#' starts a
// comment. Up to 32 gates; they are flown in the file's order.
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "ar/geom.hpp"
#include "ar/pose.hpp"

namespace ar {

struct Gate {                       // as the file keeps it
    double lat = 0, lon = 0;
    double height = 0, heading = 0, size = 6;
    double over = 0;                // 0: not known
};

struct MarkerGeo {                  // a printed marker by the course (ar/marker), as the file keeps it
    int id = 0;
    double size = 0, lat = 0, lon = 0, height = 0;
    Quat q;                         // world (NED) from marker
};

struct GateNed {                    // as the scene and the race use it
    Vec3 c;                         // the centre, NED metres
    double heading = 0, size = 6;   // degrees, metres
    double over = 0;                // the centre over the ground, m; 0: not known
    double stand = NAN;             // the centre's z by the take-off's height: where it is with no ground known
                                    // (c.z is where it is drawn: Session::seat_all). Not given: c.z
    // Across the gate (to the right, flying through) and its normal (the way through).
    Vec3 right() const { return { -std::sin(heading * kDeg), std::cos(heading * kDeg), 0 }; }
    Vec3 normal() const { return { std::cos(heading * kDeg), std::sin(heading * kDeg), 0 }; }
};

constexpr int kMaxGates = 32;
constexpr double kMaxGateTopM = 120.0;   // the usual drone ceiling: nothing is put above it
constexpr double kMinGateHeightM = 2.0;
constexpr double kGateClearM = 0.5;      // the least room under a gate's bottom edge

// The lowest a gate's centre goes: 2 m, or high enough that its bottom clears the ground.
inline double min_gate_centre(double size_m) { return std::max(kMinGateHeightM, size_m / 2 + kGateClearM); }

// Its markers are comment lines ("# marker id size lat lon height w x y z"): goggles from before
// them read the gates alone.
bool load_course(const std::string& path, std::vector<Gate>* gates, std::vector<MarkerGeo>* markers = nullptr);
// Written to path.tmp, then renamed over path: a cut-off write leaves the old file.
// header: comment lines to start it with ("# name ...\n"), as ar/library writes them.
bool save_course(const std::string& path, const std::vector<Gate>& gates, const std::string& header = "",
                 const std::vector<MarkerGeo>& markers = {});

// A marker's line, "# marker id size lat lon ...". False: it is none, or not one to use.
bool read_marker(const char* line, MarkerGeo* m);
// Whether the file keeps the two alike: the same gates, for a best lap.
bool same_gates(const std::vector<Gate>& a, const std::vector<Gate>& b);

// A gate kept lower than min_gate_centre (dropped before gates grew) is drawn that high.
GateNed to_ned(const Geo& geo, const Gate& g);
Gate to_gate(const Geo& geo, const GateNed& g);

// A gate dist_m ahead of the camera, level with the aircraft (at least
// min_gate_centre up), facing
// the way the camera looks; 0 m puts it where the aircraft is. False, with why, when it
// cannot be placed: no attitude or position, the camera straight up or down, the top
// above 120 m, or the course full. ground: the least height is over that there, and out->over said.
bool drop_gate(const Pose& pose, double dist_m, double size_m, int n_gates, GateNed* out, const char** why,
               const GroundPlane& ground = GroundPlane());

}  // namespace ar
