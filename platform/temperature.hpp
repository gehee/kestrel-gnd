#pragma once
// The box's SoC temperature, from what its BSP names (bsp/bsp.hpp): a thermal
// zone file (the VRX Pro, a PC), or a hwmon input found by its device's name
// (the AR9311 receivers' ar9311_temp). One reader for every target; each
// target's module says only where its sensor is.
#include "bsp/bsp.hpp"
#include <climits>
#include <cstdint>
#include <string>

namespace platform {

class TemperatureReader {
  public:
    static constexpr int none = INT_MIN;
    // sysfs: where /sys is (a test's own tree).
    explicit TemperatureReader(const bsp::Board &board, std::string sysfs = "/sys");
    // The temperature in millidegrees C, or `none` while there is none: the
    // box names no sensor, the kernel has not got it (yet), or the value is
    // out of range (-40 to 150 C). Read at most once a second; a hwmon device
    // not found is looked for again every 10 s.
    int millidegrees(uint64_t now_ms);
    // The BSP names a sensor for this box (its unit may still lack it).
    bool fitted() const;

  private:
    std::string path(uint64_t now_ms);

    const bsp::Board &board_;
    std::string sysfs_;
    int value_ = none;
    uint64_t read_ms_ = 0, search_ms_ = 0;
    bool read_once_ = false, searched_ = false;
    std::string input_;         // the hwmon input found
};

}  // namespace platform
