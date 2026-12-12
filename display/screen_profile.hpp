#pragma once
// What calibration learnt of one screen (by the ID in its EDID), read and
// written here only: which modes it was seen to show, which showed nothing,
// which it showed but converted to its own refresh, whether it kept its
// picture through FOLLOW - and the questions it answers for Screen Mode,
// Refresh Sync and their help. Stored as before: screen_cal_ok_/no_/conv_
// <ID> (comma lists of Screen Mode's keys), screen_cal_sync_<ID> (bits),
// screen_cal_offered_<ID> (bits).

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "display/settings.hpp"
#include "display/sync_verified.hpp"

namespace display {

// A refresh in step with a camera rate: a whole multiple of it, to 1%.
inline bool in_step(double hz, double fps) {
    if (hz <= 0 || fps <= 0) return false;
    const double k = std::round(hz / fps);
    return k >= 1 && std::fabs(hz - k * fps) <= 0.01 * hz;
}

// A Screen Mode key for a mode the screen does not list: "@100!" standard,
// "@100F" / "@100F120" FAST (display/mode_key.h).
inline bool key_unlisted(const std::string& key) {
    const size_t at = key.find('@');
    return at != std::string::npos && key.find_first_of("!F", at) != std::string::npos;
}

struct ScreenProfile {
    std::string id;                        // "" for a screen with no EDID ID: nothing kept
    std::vector<std::string> ok, no, conv; // Screen Mode's keys
    int sync = 0;                          // sync_verified's bits
    int offered = 0;                       // a bit a camera rate (offered_bit)

    static ScreenProfile load(Settings& s, const std::string& id) {
        ScreenProfile p;
        p.id = id;
        if (id.empty()) return p;
        p.ok = split(s.get(setting::screen_cal_ok(id)));
        p.no = split(s.get(setting::screen_cal_no(id)));
        p.conv = split(s.get(setting::screen_cal_conv(id)));
        p.sync = s.get(setting::screen_cal_sync(id));
        p.offered = s.get(setting::screen_cal_offered(id));
        return p;
    }
    void save(Settings& s) const {
        if (id.empty()) return;
        s.set(setting::screen_cal_ok(id), join(ok));
        s.set(setting::screen_cal_no(id), join(no));
        s.set(setting::screen_cal_conv(id), join(conv));
        s.set(setting::screen_cal_sync(id), sync);
        s.set(setting::screen_cal_offered(id), offered);
    }

    bool calibrated() const { return !ok.empty() || !no.empty(); }
    bool seen(const std::string& key) const { return has(ok, key); }
    bool said_no(const std::string& key) const { return has(no, key); }
    bool converted(const std::string& key) const { return has(conv, key); }
    bool follow_ok() const { return (sync & sync_verified::kFollowOk) != 0; }

    // Screen Mode may offer it: one the screen lists unless calibration saw
    // it show nothing; any other only once seen. "" (Auto): yes.
    bool usable(const std::string& key) const {
        if (key.empty()) return true;
        return key_unlisted(key) ? seen(key) : !said_no(key);
    }
    // Usable and shown natively: what LEAD and Auto count as in step.
    bool native(const std::string& key) const { return usable(key) && !converted(key); }

    // Calibration offered for a camera rate (Refresh Sync LEAD with nothing
    // in step): the camera modes' own (50, 60, 100, 120, 144), then one for
    // any other. Bit 0 is an old "offered" that names no rate.
    static int offered_bit(int fps) {
        switch (fps) {
        case 50: return 1 << 1;
        case 60: return 1 << 2;
        case 100: return 1 << 3;
        case 120: return 1 << 4;
        case 144: return 1 << 5;
        default: return 1 << 6;
        }
    }
    bool was_offered(int fps) const { return (offered & offered_bit(fps)) != 0; }

    static std::vector<std::string> split(const std::string& s) {
        std::vector<std::string> v;
        for (size_t a = 0; a < s.size();) {
            size_t b = s.find(',', a);
            if (b == std::string::npos) b = s.size();
            if (b > a) v.push_back(s.substr(a, b - a));
            a = b + 1;
        }
        return v;
    }
    static std::string join(const std::vector<std::string>& v) {
        std::string r;
        for (const std::string& x : v) r += (r.empty() ? "" : ",") + x;
        return r;
    }

private:
    static bool has(const std::vector<std::string>& v, const std::string& k) {
        return std::find(v.begin(), v.end(), k) != v.end();
    }
};

}  // namespace display
