#pragma once
// Where a game may put something for the pilot to fly to: about the take-off, above a floor,
// under a top, and rather where the quad has flown already - or, once the pilot has flown
// round one, inside the play area (ar/area) and nowhere else. The goggles know nothing of
// trees, wires, buildings or people: where the quad has been is all they know to be open.
#include <algorithm>
#include <cmath>
#include <cstdint>

#include "ar/area.hpp"
#include "ar/geom.hpp"

namespace ar {

// The games' own random numbers: the same from the same seed on every machine.
struct Rng {
    uint32_t s = 1;
    void seed(uint32_t v) { s = v ? v : 1; for (int i = 0; i < 4; i++) next(); }
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    double unit() { return (next() >> 8) / 16777216.0; }                     // 0..1
    double in(double a, double b) { return a + (b - a) * unit(); }
};

// Where the quad has flown: columns of 8 m, each with the lowest and the highest it was there.
class Flown {
public:
    static constexpr int kN = 48;            // columns each way about the first place: 190 m out
    static constexpr double kCellM = 8.0;
    void clear() { *this = Flown(); }
    void add(const Vec3& p) {
        if (!finite(p)) return;
        if (!have_) { have_ = true; c_ = p; }
        Cell* c = cell(p);
        if (!c) return;
        const uint8_t h = (uint8_t)std::min(250.0, std::max(0.0, -p.z));
        if (c->hi < c->lo) { c->lo = c->hi = h; return; }
        c->lo = std::min(c->lo, h);
        c->hi = std::max(c->hi, h);
    }
    // The heights flown over p; false: it was not flown there.
    bool at(const Vec3& p, double* lo, double* hi) const {
        const Cell* c = have_ ? const_cast<Flown*>(this)->cell(p) : nullptr;
        if (!c || c->hi < c->lo) return false;
        *lo = c->lo;
        *hi = c->hi;
        return true;
    }

private:
    struct Cell { uint8_t lo = 255, hi = 0; };
    Cell* cell(const Vec3& p) {
        const double x = std::floor((p.x - c_.x) / kCellM) + kN / 2, y = std::floor((p.y - c_.y) / kCellM) + kN / 2;
        return x >= 0 && y >= 0 && x < kN && y < kN ? &cells_[(int)y * kN + (int)x] : nullptr;
    }
    bool have_ = false;
    Vec3 c_;
    Cell cells_[kN * kN];
};

// In a room (by the picture, unless AR panel > Room Size says outdoors): whoop-sized gates close ahead, for a quad that goes by the picture.
// The walls are not seen. With a size given the room is a square that wide, the quad taking off
// in the middle of one side with its nose to the other.
struct Room {
    static constexpr double kRadiusM = 0.5;           // a gate's
    static constexpr double kNearM = 3.0, kFarM = 5.0;   // from the quad,
    static constexpr double kLeastM = 1.5;            // and where the room has no place for that
    static constexpr double kOnM = 2.0, kOnFarM = 2.5;   // Sky Runner's second, from its first
    static constexpr double kLowM = 1.0, kHighM = 1.7;   // the middle of a gate over the floor,
    static constexpr double kStepM = 0.4;             // but no farther than this up or down from where the quad is
    static constexpr double kWallM = 1.0;             // the middle of a gate from a wall
    static constexpr double kHomeM = 2.0;             // from the take-off, with no size given: the pilot is about there
    static constexpr double kFlyingM = 0.4;
    static constexpr double kMarginM = 0.25;          // a pass's, past the ring
    static constexpr float kThin = 0.2f;              // its lines, of a big gate's

    bool on = false;
    double size = 0;                                  // 0: not known
    Vec3 moved;                                       // the room, by as much as the place has wandered

    double wall() const { return std::min(kWallM, size / 4); }
    bool inside(const Vec3& home, const Vec3& p, double margin) const {
        const double x = p.x - home.x - moved.x, y = p.y - home.y - moved.y;
        return size <= 0 || (x >= margin && x <= size - margin && std::fabs(y) <= size / 2 - margin);
    }
    // The quad is in the room, wherever its place says: the room is moved so that it is.
    void hold(const Vec3& home, const Vec3& p) {
        if (size <= 0 || !finite(p)) return;
        const double x = p.x - home.x - moved.x, y = p.y - home.y - moved.y;
        moved.x += std::max(0.0, x - size) + std::min(0.0, x);
        moved.y += std::max(0.0, y - size / 2) + std::min(0.0, y + size / 2);
    }
    // A gate's height: the quad's own is one that is surely free, whatever the height is off by.
    static double height(Rng& r, double now) {
        const double h = r.in(kLowM, kHighM);
        return std::min(now + kStepM, std::max(now - kStepM, h));
    }
};

// The room a game has.
struct Field {
    static constexpr double kClearM = 3.0;    // the least under the lowest edge of anything put up
    static constexpr double kTopM = 60.0;     // nothing higher, whatever the country allows
    static constexpr double kUnderM = 5.0;    // and this far under the country's limit, or the pilot's
    static constexpr double kFlyingM = 3.0;   // higher than this the quad is flying
    static constexpr double kBeyondM = 30.0;  // this far out of the play area the pilot is told to fly back

    bool known = false;                       // where the take-off was
    Vec3 home;
    double radius = 120;                      // from it, along the ground,
    PlayArea play;                            // but where there is an area, that instead
    double low = kClearM;                     // the least under anything here (more where the height is not sure)
    double limit = 0;                         // the ceiling set or known, m; 0: none known
    Flown flown;
    GroundPlane ground;                       // where the ground is, if it is known (else as high as the take-off)
    Room room;                                // on: this, and none of the above but home
    Quat body_from_cam = camera_mount(25);    // how the camera sits on the quad: its own attitude, from the camera's
    bool angle_mode = false;                  // Betaflight levels it: it banks no farther than its angle limit

    double flying() const { return room.on ? Room::kFlyingM : kFlyingM; }
    double top() const { return limit > 0 ? std::min(kTopM, limit - kUnderM) : kTopM; }
    double out(const Vec3& p) const { return std::hypot(p.x - home.x, p.y - home.y); }
    bool bounded() const { return play.ok() && !room.on; }
    // Something margin wide to each side has room at p.
    bool inside(const Vec3& p, double margin = 0) const {
        if (room.on) return room.inside(home, p, margin);
        return bounded() ? play.at_least(p, margin + Area::kFenceM) : out(p) <= radius - margin;
    }
    // The quad is too far out for anything to be put up. (Out of an area by a little is no matter:
    // a turn after a gate near its edge.)
    bool far(const Vec3& p) const { return room.on ? false : bounded() ? !play.at_least(p, -kBeyondM) : !inside(p); }
    // How much higher than the take-off the ground is at p. Lower ground is not counted: nothing is put up
    // nearer to it than with none known.
    double rise(const Vec3& p) const { return ground.has(p) ? std::min(20.0, std::max(0.0, home.z - ground.at(p))) : 0; }
    // A height (over the take-off) for the middle of something r high to each side, at p.
    double height(double h, double r, const Vec3& p) const {
        const double lo = rise(p) + low + r, hi = std::max(lo, top() - r);
        return std::min(hi, std::max(lo, h));
    }
};

// Where the step a->b goes through a disc (its middle, its unit normal, its radius): the
// fraction along it, and how far from the middle. False: it does not, either way.
inline bool through(const Vec3& c, const Vec3& n, double r, const Vec3& a, const Vec3& b, double* frac = nullptr, double* off = nullptr) {
    const double da = dot(a - c, n), db = dot(b - c, n);
    if ((da < 0) == (db < 0) || da == db) return false;
    const double f = da / (da - db), o = norm(lerp(a, b, f) - c);
    if (frac) *frac = f;
    if (off) *off = o;
    return o <= r;
}

}  // namespace ar
