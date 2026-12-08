#include "platform/temperature.hpp"
#include "platform/hwmon.hpp"
#include <fstream>

namespace platform {

TemperatureReader::TemperatureReader(const bsp::Board &board, std::string sysfs)
    : board_(board), sysfs_(std::move(sysfs)) {}

bool TemperatureReader::fitted() const {
    const bsp::Temperature &t = board_.temperature;
    return (t.path && *t.path) || (t.hwmon && *t.hwmon);
}

// The file to read: the BSP's own path (under this reader's sysfs), or the
// hwmon input, looked for while it is not there.
std::string TemperatureReader::path(uint64_t now_ms) {
    const bsp::Temperature &t = board_.temperature;
    if (t.path && *t.path) {
        const std::string p(t.path);
        if (sysfs_ != "/sys" && p.rfind("/sys/", 0) == 0) return sysfs_ + p.substr(4);
        return p;
    }
    if (input_.empty() && (!searched_ || now_ms - search_ms_ >= 10000)) {
        searched_ = true; search_ms_ = now_ms;
        input_ = find_hwmon_input(sysfs_, t.hwmon, t.input);
    }
    return input_;
}

int TemperatureReader::millidegrees(uint64_t now_ms) {
    if (!fitted()) return none;
    if (read_once_ && now_ms - read_ms_ < 1000) return value_;
    read_ms_ = now_ms; read_once_ = true;
    const std::string file = path(now_ms);
    long md = 0;
    std::ifstream input(file);
    if (!file.empty() && (input >> md) && md > -40000 && md < 150000) {
        value_ = int(md);
    } else {
        value_ = none;
        input_.clear();         // gone (a driver unbound): looked for again
    }
    return value_;
}

}  // namespace platform
