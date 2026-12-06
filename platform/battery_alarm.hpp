#pragma once
#include <cstdint>

namespace platform {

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

} // namespace platform
