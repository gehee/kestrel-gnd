#pragma once
// The low-battery alarm, as every receiver sounds it: its supply and the
// quad's, each debounced (BatteryAlarm), the louder of the two played
// (BatteryAlarms). The AR9311s' panel thread runs it in ascent_main, the VRX
// Pro's front buttons' thread in app/input.cpp.
#include "system/flight_telemetry.hpp"
#include "ui/beeps.hpp"
#include "ui/hud_battery.hpp"
#include <algorithm>
#include <cstdint>
#include <cstdio>

namespace kestrel_ui {

// Debounces low-battery alert levels (0 = ok, 1 = warning, 2 = critical, <0 = no data)
// and schedules periodic beep triggers (warning every 10 s, critical every 3 s)
// after the condition holds continuously for 3 s.
struct BatteryAlarm {
    static constexpr uint64_t kConfirmUs = 3'000'000;
    static constexpr uint64_t kWarnRepeatUs = 10'000'000;
    static constexpr uint64_t kCritRepeatUs = 3'000'000;

    int confirmed = 0;
    int pending = 0;
    bool has_pending = false;
    uint64_t pending_since_us = 0;
    bool beeped = false;
    uint64_t last_beep_us = 0;

    void reset() {
        confirmed = 0;
        pending = 0;
        has_pending = false;
        pending_since_us = 0;
        beeped = false;
        last_beep_us = 0;
    }

    int update(int level, uint64_t now_us) {
        if (level < 0) {
            reset();
            return 0;
        }
        if (level > 2) level = 2;

        if (level != confirmed) {
            if (!has_pending || pending != level) {
                has_pending = true;
                pending = level;
                pending_since_us = now_us;
            } else if (now_us >= pending_since_us && now_us - pending_since_us >= kConfirmUs) {
                const int prev = confirmed;
                confirmed = level;
                has_pending = false;
                if (confirmed == 0) {
                    reset();
                    return 0;
                }
                if (confirmed > prev) {
                    beeped = true;
                    last_beep_us = now_us;
                    return confirmed;
                }
            }
        } else {
            has_pending = false;
        }

        if (confirmed == 0 || level == 0) return 0;

        const uint64_t repeat_us = (confirmed == 2) ? kCritRepeatUs : kWarnRepeatUs;
        if (!beeped || (now_us >= last_beep_us && now_us - last_beep_us >= repeat_us)) {
            beeped = true;
            last_beep_us = now_us;
            return confirmed;
        }
        return 0;
    }
};

// Both batteries: this receiver's supply, calibrated (Voltage Offset), as
// RX SUPPLY is coloured (supply_alert: Battery Type and Cells), and the
// quad's as its flight controller judges it (batt_alert), while its
// telemetry is fresh (2 s) and says a voltage.
class BatteryAlarms {
public:
    // supply_mv: the calibrated supply, 0 with no fresh reading. beeps: which
    // of the two ALERTS sounds (kBeepReceiverBattery, kBeepCraftBattery); each
    // is still judged, and logged, with its sound off. The tone to play now:
    // 0 none, 1 low, 2 critical. charge_pct: a pack that says its charge
    // instead (the DJI goggles'), -1 none.
    int update(uint64_t now_us, int supply_mv, int cells, bool li_ion, const BfTelem& flight, int beeps = kBeepAll,
               int charge_pct = -1) {
        const int vrx = supply_.update(charge_pct >= 0 ? charge_alert(charge_pct) : supply_alert(supply_mv, cells, li_ion), now_us);
        if (vrx > 0 && charge_pct >= 0) std::printf("battery: VRX low %d%% level %d\n", charge_pct, vrx);
        else if (vrx > 0) std::printf("battery: VRX low %.2f V level %d\n", supply_mv / 1000.0f, vrx);
        const bool fresh = flight.stamp_us && (now_us <= flight.stamp_us || now_us - flight.stamp_us < 2000000);
        int level = -1;
        float volts = 0.0f;
        if (fresh && (flight.have_cell_v || flight.have_pack_v)) {
            volts = flight.have_cell_v ? flight.cell_v : flight.pack_v;
            level = std::clamp(flight.batt_alert, 0, 2);
        }
        const int quad = quad_.update(level, now_us);
        if (quad > 0) std::printf("battery: quad low %.2f V level %d (FC)\n", volts, quad);
        return std::max(beep_on(beeps, kBeepReceiverBattery) ? vrx : 0, beep_on(beeps, kBeepCraftBattery) ? quad : 0);
    }
private:
    BatteryAlarm supply_, quad_;
};

} // namespace kestrel_ui
