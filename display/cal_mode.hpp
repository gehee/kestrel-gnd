#pragma once
#include <string>

namespace display {
// A mode Calibrate Screen tries (display/calibration.hpp): its Screen Mode key
// ("1920x1080@100F120", display/mode_key.h) and how the menu names it.
struct CalMode {
    std::string key, label;
    int hz = 0;
    bool fast = false;
};
}  // namespace display
