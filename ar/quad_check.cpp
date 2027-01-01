#include "ar/quad_check.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ar {

std::vector<QuadItem> quad_check(const QuadFacts& q) {
    using S = QuadItem;
    const Facts& f = q.f;
    std::vector<QuadItem> v;
    auto put = [&](const char* name, S::State state, std::string value, const char* help, const char* command = "") {
        v.push_back({state, name, std::move(value), help, command});
    };
    if (!q.linked) {
        put("AIR UNIT", S::kWait, "NOT LINKED", "Power the quad. What it has and what it lacks shows here as soon as it is linked.");
        return v;
    }
    const bool old = f.unit_known && !f.unit_takes_ar;
    put("AIR UNIT", old ? S::kFix : f.unit_takes_ar ? S::kOk : S::kWait, old ? "UPDATE IT" : f.unit_takes_ar ? "OK" : "CHECKING",
        "It sends what the flight controller says along with the video. One that is too old is updated with the fpvOS Companion.");

    const bool other = f.variant[0] && std::strncmp(f.variant, "BTFL", 4) != 0;
    put("BETAFLIGHT", other ? S::kFix : f.fc_alive ? S::kOk : q.asking ? S::kWait : S::kFix,
        other ? "OTHER FIRMWARE" : f.fc_alive ? "OK" : q.asking ? "CHECKING" : "NO ANSWER",
        "AR reads the quad's movement from Betaflight. No answer: check the wires to the air unit, and that MSP is on for its "
        "port in the Ports tab.");
    if (other || !f.fc_alive) return v;   // (nothing more can be asked)

    const bool slow = q.answers_hz >= 0 && q.answers_hz < kSlowestAnswersHz;
    put("ANSWER SPEED", q.answers_hz < 0 ? S::kWait : slow ? S::kFix : S::kOk,
        q.answers_hz < 0 ? "MEASURING" : (slow ? "SLOW: " : "") + std::to_string(std::lround(q.answers_hz)) + " A SECOND",
        "How often Betaflight answers. Slow answers make everything in AR lag and drift. F405 boards often need this line.",
        slow ? "set serial_update_rate_hz = 1000" : "");

    const auto sensor = [&](const char* name, unsigned bit, const char* gone, const char* help, const char* command) {
        const bool there = f.sensors & bit;
        put(name, !f.have_sensors ? S::kWait : there ? S::kOk : S::kFix, !f.have_sensors ? "CHECKING" : there ? "OK" : gone, help,
            f.have_sensors && !there ? command : "");
    };
    sensor("ACCELEROMETER", 1, "OFF", "Tells AR which way is down. Every game needs it.", "set acc_hardware = AUTO");
    sensor("BAROMETER", 2, "NONE", "Keeps heights steady for games flown by GPS. Without one, only the games that play without a GPS are offered.",
           "set baro_hardware = AUTO");
    if (f.have_sensors && !(f.sensors & 8) && v.back().state == S::kFix) { v.back().state = S::kWait; v.back().command.clear(); }   // (of use with a GPS only)
    sensor("GPS", 8, "NONE", "Places games on the field. Without one, only the games that play without a GPS are offered.", "");
    if (v.back().state == S::kFix) v.back().state = S::kWait;   // (a quad can be built so: nothing is wrong with it)
    if (f.have_sensors && (f.sensors & 8)) {
        const bool late = q.gps_measured && f.gps_period_s > kSlowestGpsS;
        put("GPS SPEED", !q.gps_measured ? S::kWait : late ? S::kFix : S::kOk,
            !q.gps_measured ? "NOT MEASURED YET" : f.gps_period_s <= 0 ? "OK" : (late ? "SLOW: " : "") + std::to_string(std::lround(1 / f.gps_period_s)) + " HZ",
            "How often the GPS gives a new position. It is measured in the air, in the first minute of flight, and kept for this quad. AR needs 5 Hz; 10 is best.",
            late ? "set gps_update_rate_hz = 10" : "");
        const bool sats = f.have_gps && f.fix && f.sats >= kMinSats;
        put("SATELLITES", sats ? S::kOk : S::kWait, sats ? std::to_string(f.sats) : "WAITING: " + std::to_string(f.sats),
            "At least 6, outside, with a clear view of the sky. The first fix of the day can take a few minutes.");
    }
    put("USER1 BUTTON", !q.have_modes ? S::kWait : q.user1 ? S::kOk : S::kFix, !q.have_modes ? "CHECKING" : q.user1 ? "OK" : "NOT SET UP",
        "Your button in the games: it fires, records a course and marks a play area. Not every game uses it. "
        "If pinio_box already holds other numbers, keep them and put 40 in a place that says 255.",
        q.have_modes && !q.user1 ? "set pinio_box = 255,255,255,40" : "");
    if (q.have_modes && q.user1) {
        const bool none = q.user1_switch == 0;
        put("USER1 SWITCH", q.user1_on || q.user1_switch < 0 ? S::kWait : none ? S::kFix : S::kOk,
            none && !q.user1_on ? "NO SWITCH" : q.user1_on ? "ON NOW" : q.user1_switch < 0 ? "CHECKING" : "OK",
            none && !q.user1_on ? "USER1 is there, but on no switch. In Betaflight's Modes tab, add a range to USER1 and choose a switch you can reach."
            : "Press it and this line says ON NOW. If it says so with the switch let go, its range in Betaflight's Modes tab covers where the switch rests.");
    }
    return v;
}

void AnswerRate::add(double t) {
    const double gap = t - last_;
    if (gap == 0) return;
    last_ = t;
    if (gap < 0 || gap > 1.5) { n_ = 0; hz_ = -1; return; }   // (another quad, or the same turned on again)
    gaps_[n_++] = gap;
    if (n_ < kGaps) return;
    n_ = 0;
    double by[kGaps];
    std::copy(gaps_, gaps_ + kGaps, by);
    std::nth_element(by, by + kGaps / 2, by + kGaps);
    const double mid = by[kGaps / 2];
    double sum = 0;
    int n = 0;
    for (double g : gaps_) if (g <= 2.5 * mid) { sum += g; n++; }   // (without the few a lost picture made long)
    hz_ = sum > 0 ? n / sum : -1;
}

int quad_to_fix(const std::vector<QuadItem>& items) {
    return int(std::count_if(items.begin(), items.end(), [](const QuadItem& i) { return i.state == QuadItem::kFix; }));
}

}  // namespace ar
