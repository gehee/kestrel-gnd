#pragma once
// Front-panel keys read straight from ADC channels, for boxes whose keys are
// not on the kernel input layer. On the VRX Pro the 7 front buttons are a
// resistor ladder that stock polls through /sys/bus/iio, which is why nothing
// shows up in /dev/input, and BIND is one key alone on its own channel
// (the device tree's "adc-keys", which InputReader does not open). The
// channels, the key voltages and the match windows are the box's own, from
// its BSP (bsp/vrx_pro.cpp, with where they were recovered from). These only
// read: the debouncing is every panel's (platform/panel_logic.hpp), the
// panel the box's (platform/adc_ladder_panel.cpp).
#include <fcntl.h>
#include <unistd.h>
#include <cstdlib>

#include "bsp/bsp.hpp"

namespace bsp {
// The channel's reading at the pin, mV; -1 where it cannot be read.
inline int read_adc_mv(const AdcChannel &adc) {
    if (!adc.path || !*adc.path) return -1;
    const int fd = open(adc.path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    char buf[32] = {0};
    const ssize_t n = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    return n > 0 ? adc_mv(adc, atoi(buf)) : -1;
}

// The ladder key a reading is (its PanelKey), or -1: nothing below the
// floor, else the nearest key within its tolerance.
inline int ladder_key(const AdcLadder &ladder, int mv) {
    if (mv <= ladder.floor_mv) return -1;
    int best = -1, bestd = ladder.tolerance_mv + 1;
    for (size_t i = 0; i < ladder.n_keys; i++) {
        const int d = std::abs(mv - ladder.keys[i].mv);
        if (d < bestd) { bestd = d; best = ladder.keys[i].key; }
    }
    return bestd <= ladder.tolerance_mv ? best : -1;
}

// BIND idles high; a press pulls it below press_max_mv.
inline bool bind_down(const AdcButton &button, int mv) { return mv >= 0 && mv < button.press_max_mv; }
}  // namespace bsp
