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
// The first of them that stops the gates, in the order one would put them right.
Need need_of(const Facts& f);
// As the race's panel says it.
std::string need_text(Need n, int sats);

}  // namespace ar
