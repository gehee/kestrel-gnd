#pragma once
// What the AR gates are missing, said in the picture instead of gates drawn wrong.
#include <string>

namespace ar {

enum class Need {
    kNone = 0,
    kAirUnit,      // the air unit does not send the flight controller's answers with the video
    kBetaflight,   // another firmware on the flight controller
    kFc,           // nothing from the flight controller
    kAcc,          // its accelerometer off or missing: no level
    kGps,          // no GPS on it
    kBaro,         // no barometer: a height from the GPS wanders metres
    kGpsSlow,      // under 4 fixes a second
    kSats,         // no fix yet, or too few satellites
    // By the picture, without a GPS (ar/vio):
    kStill,        // it has not stood still before it was armed
    kLost,         // it lost its way in the air
};

// What is known, as the goggles see it.
struct Facts {
    bool unit_known = false, unit_takes_ar = false;   // the air unit's info came; it says ar=1
    char variant[5] = "";          // MSP_FC_VARIANT ("": not said yet)
    bool fc_alive = false;         // the flight controller answered in the last seconds
    bool have_sensors = false;     // MSP_STATUS came: its sensor bits
    unsigned sensors = 0;          // 1 accelerometer, 2 barometer, 4 compass, 8 GPS
    bool have_gps = false, fix = false;
    int sats = 0;
    double gps_period_s = 0;       // as learned (0: not known, or as often as asked)
    // What is on can do without a GPS and a barometer, and follows the picture (by_picture):
    // how that goes then, VioFlight::Word.
    bool by_picture = false;
    int word = 0;
};

constexpr int kMinSats = 6;
constexpr double kSlowestGpsS = 0.26;

// Whether this quad has to go by the picture: Betaflight says it has no GPS, or no barometer.
inline bool no_gps(const Facts& f) { return f.have_sensors && (f.sensors & (8 | 2)) != (8 | 2); }
// Which it goes by. The picture, unless Betaflight has a GPS and a barometer. With those too in a room whose
// size is set, for as long as the GPS has no fix there. That is settled on the ground, never in the air.
class PlaceBy {
public:
    static constexpr double kHoldS = 3;
    // mode: ar_no_gps. plays: what is on can go by the picture. room: a size is set. was: as it goes now.
    bool picture(double t, const Facts& f, int mode, bool plays, bool room, bool armed, bool was);
    bool fixed() const { return fixed_; }
    // The same for any other game, as things are.
    static bool picture(const Facts& f, int mode, bool plays, bool room, bool fixed) {
        return mode == 2 ? plays : mode == 1 && f.have_sensors && (no_gps(f) || (plays && room && !fixed));
    }
private:
    bool fixed_ = false;
    double since_ = 1e18;                             // the fix has been as fixed_ says up to then
};
// The room's side in metres (AR panel > Room Size): 0, a room whose size is not known; -1, outdoors. The one
// kept is for quads without a GPS. A quad with one is outdoors by itself; a size chosen for it is for a room it
// is in now, so it is not kept: gone once the GPS has a fix, and when the goggles are turned off.
class RoomSize {
public:
    void load(int kept) { kept_ = kept < -1 ? -1 : kept > 100 ? 100 : kept; }
    // Which quad it is, settled on the ground. fixed: PlaceBy's.
    void heard(const Facts& f, bool fixed, bool armed) {
        if (f.have_sensors && (!armed || !known_)) { gps_ = f.sensors & 8; known_ = true; }
        if (fixed && !fixed_) with_gps_ = -1;
        fixed_ = fixed;
    }
    // Chosen. True: it is to be kept in the settings. With no quad linked it is for the next, whichever that is.
    bool choose(int m, bool linked) {
        if (gps_) with_gps_ = m;
        if (gps_ && linked) return false;
        kept_ = m;
        return true;
    }
    int now() const { return gps_ ? with_gps_ : kept_; }
    bool gps() const { return gps_; }
private:
    int kept_ = 0, with_gps_ = -1;
    bool gps_ = false, known_ = false, fixed_ = false;
};
// The first of them that stops the gates, in the order one would put them right.
Need need_of(const Facts& f);
// As the race's panel says it.
std::string need_text(Need n, int sats);

}  // namespace ar
