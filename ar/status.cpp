#include "ar/status.hpp"

#include <cstring>

namespace ar {

Need need_of(const Facts& f) {
    if (f.unit_known && !f.unit_takes_ar) return Need::kAirUnit;
    if (!f.fc_alive) return Need::kFc;
    if (f.variant[0] && std::strncmp(f.variant, "BTFL", 4) != 0) return Need::kBetaflight;
    if (f.have_sensors) {
        if (!(f.sensors & 1)) return Need::kAcc;
        if (!(f.sensors & 8)) return Need::kGps;
        if (!(f.sensors & 2)) return Need::kBaro;
    }
    if (f.gps_period_s > kSlowestGpsS) return Need::kGpsSlow;
    if (!f.have_gps || !f.fix || f.sats < kMinSats) return Need::kSats;
    return Need::kNone;
}

std::string need_text(Need n, int sats) {
    switch (n) {
        case Need::kNone: return "";
        case Need::kAirUnit: return "UPDATE THE AIR UNIT FOR AR GATES";
        case Need::kBetaflight: return "AR GATES NEED BETAFLIGHT";
        case Need::kFc: return "NOTHING FROM THE FLIGHT CONTROLLER";
        case Need::kAcc: return "NO ACCELEROMETER IN BETAFLIGHT";
        case Need::kGps: return "NO GPS IN BETAFLIGHT";
        case Need::kBaro: return "NO BAROMETER IN BETAFLIGHT";
        case Need::kGpsSlow: return "GPS TOO SLOW: SET IT TO 5 HZ OR MORE";
        case Need::kSats: return "WAITING FOR GPS: " + std::to_string(sats) + " SATELLITES";
    }
    return "";
}

}  // namespace ar
