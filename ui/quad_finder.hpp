#pragma once
// SYSTEM > Lost Quad Finder: where the aircraft last said it was. The flight
// controller's GPS, as the air unit polls it (system/flight_telemetry.hpp), is
// followed while it comes; the last fix is what is left when the quad goes
// quiet. No drawing here: the VRX Pro's is hud/hud_finder.cpp.
//
// The fix is kept in a file of its own beside the settings, never in the
// settings file: every recording's header carries all of the settings
// (app/recording_header.hpp), and where somebody flies is not to go out with a
// shared clip. For the same reason nothing here logs the coordinates.
#include "base/settings.hpp"
#include "system/flight_telemetry.hpp"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace kestrel_ui {

class QuadFinder {
public:
    struct Fix {
        int lat_e7 = 0, lon_e7 = 0;   // degrees x 1e7, as MSP_RAW_GPS sends them
        int sats = 0;
        int home_m = -1;              // from home, -1: not known
        int home_deg = 0;             // the quad's bearing seen from home, 0 north
        uint64_t mono_us = 0;         // when it came, 0: from the file (an earlier run)
        long long wall_s = 0;         // the same by the clock, 0: the clock was not set
        bool valid() const { return lat_e7 != 0 || lon_e7 != 0; }
    };

    // Past this from home a quad that went quiet disarmed is lost too: it was
    // disarmed where it fell, not where the pilot stands.
    static constexpr int kFarM = 50;
    // Not seen for this long: gone (a dropout in flight is shorter).
    static constexpr uint64_t kQuietUs = 5000000;
    // While armed the file follows this often, for a receiver that loses its
    // own power or restarts in the flight.
    static constexpr uint64_t kSaveEveryUs = 30000000;

    // The file beside the settings file ("" or no directory: kept in memory only).
    static std::string path_beside(const std::string& settings_file) {
        const size_t slash = settings_file.rfind('/');
        return slash == std::string::npos ? std::string() : settings_file.substr(0, slash + 1) + "last-position.yaml";
    }
    // Reads the fix an earlier run left. Before the first update().
    void load(const std::string& path) {
        if (path.empty()) return;
        file_.load(path);
        Fix f;
        f.lat_e7 = file_.get(kLat); f.lon_e7 = file_.get(kLon);
        f.sats = file_.get(kSats);
        f.home_m = file_.get(kHomeM); f.home_deg = ((file_.get(kHomeDeg) % 360) + 360) % 360;
        f.wall_s = std::strtoll(file_.get(kWall).c_str(), nullptr, 10);
        if (in_range(f.lat_e7 / 1e7, f.lon_e7 / 1e7)) fix_ = f;
    }

    // t: the telemetry as the HUD has it (have_pos goes with its age). linked:
    // the radio hears the air unit. wall_s: the clock, 0 if it is not set.
    // True when what lost() says has changed.
    bool update(uint64_t now_us, const BfTelem& t, bool linked, long long wall_s) {
        const bool was = lost_;
        if (linked) { heard_us_ = now_us; lost_ = false; }
        // Betaflight's fix is 1 (it has a 3D one or none), INAV's 1 or 2.
        const bool good = linked && t.have_pos && t.have_gps && t.gps_fix > 0 && in_range(t.lat, t.lon);
        if (good) {
            fix_.lat_e7 = (int)std::lround(t.lat * 1e7);
            fix_.lon_e7 = (int)std::lround(t.lon * 1e7);
            fix_.sats = t.sats;
            // 0 m at 0 degrees is what Betaflight sends with no home set.
            const bool home = t.have_home && (t.home_dist_m != 0 || t.home_dir_deg != 0);
            fix_.home_m = home ? t.home_dist_m : -1;
            // It sends the way from the quad to home; the pilot walks the other.
            fix_.home_deg = home ? (t.home_dir_deg + 180) % 360 : 0;
            fix_.mono_us = now_us ? now_us : 1;
            fix_.wall_s = wall_s;
            this_flight_ = true;
        }
        if (linked && t.arm >= 0) {
            if (arm_ == 1 && t.arm == 0) save();
            // Another flight, maybe another quad's: one with no GPS is not to
            // be looked for where the last one was.
            if (arm_ != 1 && t.arm == 1) { this_flight_ = good; saved_us_ = now_us; }
            arm_ = t.arm;
        }
        if (arm_ == 1 && good && now_us - saved_us_ >= kSaveEveryUs) { save(); saved_us_ = now_us; }
        if (!linked && !lost_ && heard_us_ && now_us - heard_us_ >= kQuietUs) {
            lost_ = this_flight_ && (arm_ == 1 || fix_.home_m > kFarM);
            if (lost_) save();
            heard_us_ = 0;   // decided, until it is heard again
            arm_ = -1;
            this_flight_ = false;
        }
        return lost_ != was;
    }

    const Fix& fix() const { return fix_; }
    // The quad went quiet armed, or far from home, and has not come back.
    bool lost() const { return lost_; }

    // "47.3977419, 8.5455938": as every map app takes it typed in.
    static std::string coordinates(const Fix& f) { return degrees(f.lat_e7) + ", " + degrees(f.lon_e7); }
    // What the QR code opens: a web address, which every phone's camera takes
    // (geo: is not offered by all of them).
    static std::string map_url(const Fix& f) {
        return "https://maps.google.com/?q=" + degrees(f.lat_e7) + "," + degrees(f.lon_e7);
    }
    // "340 m NE of home", "" where home is not known.
    static std::string from_home(const Fix& f) {
        if (f.home_m < 0) return {};
        static const char* const kPoints[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
        char b[48];
        const char* point = kPoints[((f.home_deg * 2 + 45) / 90) % 8];
        if (f.home_m < 1000) std::snprintf(b, sizeof b, "%d m %s of home", f.home_m, point);
        else std::snprintf(b, sizeof b, "%.1f km %s of home", f.home_m / 1000.0, point);
        return b;
    }
    // "12 s ago"; "" where it cannot be told (an earlier run, no clock).
    static std::string age(const Fix& f, uint64_t now_us, long long wall_s) {
        long long s = -1;
        if (f.mono_us) s = now_us > f.mono_us ? (long long)((now_us - f.mono_us) / 1000000) : 0;
        else if (f.wall_s > 0 && wall_s >= f.wall_s) s = wall_s - f.wall_s;
        if (s < 0) return {};
        char b[32];
        if (s < 60) std::snprintf(b, sizeof b, "%lld s ago", s);
        else if (s < 3600) std::snprintf(b, sizeof b, "%lld min ago", s / 60);
        else if (s < 48 * 3600) std::snprintf(b, sizeof b, "%lld h ago", s / 3600);
        else std::snprintf(b, sizeof b, "%lld days ago", s / 86400);
        return b;
    }

private:
    static constexpr Setting<int> kLat{"lat_e7", 0};
    static constexpr Setting<int> kLon{"lon_e7", 0};
    static constexpr Setting<int> kSats{"sats", 0};
    static constexpr Setting<int> kHomeM{"home_m", -1};
    static constexpr Setting<int> kHomeDeg{"home_deg", 0};
    static constexpr Setting<std::string> kWall{"time", "0"};   // past an int in 2038

    static bool in_range(double lat, double lon) {
        return std::fabs(lat) <= 90.0 && std::fabs(lon) <= 180.0 && (lat != 0.0 || lon != 0.0);
    }
    // In whole numbers: a float has not the digits, and the text does not
    // follow the locale's decimal comma.
    static std::string degrees(int e7) {
        const long long a = std::llabs((long long)e7);
        char b[24];
        std::snprintf(b, sizeof b, "%s%lld.%07lld", e7 < 0 ? "-" : "", a / 10000000, a % 10000000);
        return b;
    }
    // Queued: Settings writes it from a thread of its own.
    void save() {
        file_.set(kLat, fix_.lat_e7); file_.set(kLon, fix_.lon_e7);
        file_.set(kSats, fix_.sats);
        file_.set(kHomeM, fix_.home_m); file_.set(kHomeDeg, fix_.home_deg);
        file_.set(kWall, std::to_string(fix_.wall_s));
    }

    Settings file_;   // not the settings': its own small file
    Fix fix_;
    int arm_ = -1;
    bool lost_ = false, this_flight_ = false;
    uint64_t heard_us_ = 0, saved_us_ = 0;
};

} // namespace kestrel_ui
