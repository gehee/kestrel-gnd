#pragma once
// The box's own supply voltage, from what its BSP names (bsp/bsp.hpp): a raw
// ADC channel behind a divider (the VRX Pro), or a hwmon input the kernel
// already scales to millivolts (the AR9311 receivers). One reader for every
// target; each target's module says only where its supply is.
#include "bsp/bsp.hpp"
#include <cstdint>
#include <string>

namespace platform {

class SupplyReader {
  public:
    // sysfs: where /sys is (a test's own tree).
    explicit SupplyReader(const bsp::Board &board, std::string sysfs = "/sys");
    // The supply in millivolts, or 0 while there is none: the box has no
    // supply reading, the kernel has not got the device (yet), or the value
    // is out of range. The ADC is read at most every 400 ms, the hwmon input
    // every second; a hwmon device not found is looked for again every 10 s.
    int millivolts(uint64_t now_ms);
    // The BSP names a supply for this box (its unit may still lack it).
    bool fitted() const;

  private:
    std::string rooted(const char *path) const;
    int read_adc();
    int read_hwmon(uint64_t now_ms);

    const bsp::Board &board_;
    std::string sysfs_;
    int mv_ = 0;
    uint64_t read_ms_ = 0;
    bool read_once_ = false;
    // ADC: the last `average` pin voltages.
    int samples_[16] = {};
    int count_ = 0, head_ = 0;
    // hwmon: the input found, and when to look again.
    std::string input_;
    int which_ = 0;             // the supply_hwmon entry input_ is
    uint64_t search_ms_ = 0;
    bool searched_ = false;
};

}  // namespace platform
