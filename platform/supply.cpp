#include "platform/supply.hpp"
#include <cstdio>
#include <filesystem>
#include <fstream>

namespace platform {

SupplyReader::SupplyReader(const bsp::Board &board, std::string sysfs)
    : board_(board), sysfs_(std::move(sysfs)) {}

bool SupplyReader::fitted() const {
    return *board_.supply.adc.path || *board_.supply_hwmon[0].name || *board_.supply_hwmon[1].name;
}

// A BSP path under /sys, under this reader's sysfs.
std::string SupplyReader::rooted(const char *path) const {
    const std::string p(path);
    if (sysfs_ != "/sys" && p.rfind("/sys/", 0) == 0) return sysfs_ + p.substr(4);
    return p;
}

int SupplyReader::millivolts(uint64_t now_ms) {
    if (*board_.supply.adc.path) {
        if (read_once_ && now_ms - read_ms_ <= 400) return mv_;
        read_ms_ = now_ms; read_once_ = true;
        mv_ = read_adc();
        return mv_;
    }
    if (*board_.supply_hwmon[0].name || *board_.supply_hwmon[1].name) {
        if (read_once_ && now_ms - read_ms_ < 1000) return mv_;
        read_ms_ = now_ms; read_once_ = true;
        mv_ = read_hwmon(now_ms);
        return mv_;
    }
    return 0;
}

// supply_mV = mean(pin_mV over `average` samples) * divider - offset_mv. Stock
// discards the first conversion of each read; so does this, as a steep
// divider turns one bad count into many millivolts. The mean is live from
// the first sample.
int SupplyReader::read_adc() {
    const bsp::SupplyAdc &s = board_.supply;
    const int average = s.average > 0 && s.average <= 16 ? s.average : 1;
    FILE *f = fopen(rooted(s.adc.path).c_str(), "r");
    if (!f) return mv_;
    int raw = -1, first = -1;
    if (fscanf(f, "%d", &first) == 1) {
        rewind(f);
        if (fscanf(f, "%d", &raw) != 1) raw = first;
    }
    fclose(f);
    if (raw < 0) return mv_;
    samples_[head_] = bsp::adc_mv(s.adc, raw);
    head_ = (head_ + 1) % average;
    if (count_ < average) count_++;
    int sum = 0;
    for (int i = 0; i < count_; i++) sum += samples_[i];
    const int supply = bsp::supply_mv(s, sum / count_);
    return supply > 0 ? supply : 0;
}

// The first of the BSP's hwmon inputs the kernel has, in the BSP's order.
int SupplyReader::read_hwmon(uint64_t now_ms) {
    if (input_.empty() && (!searched_ || now_ms - search_ms_ >= 10000)) {
        searched_ = true; search_ms_ = now_ms;
        std::string found[2];
        std::error_code ec;
        for (const auto &entry : std::filesystem::directory_iterator(sysfs_ + "/class/hwmon", ec)) {
            std::ifstream name(entry.path() / "name");
            std::string text;
            if (!std::getline(name, text)) continue;
            for (int i = 0; i < 2; i++) {
                const auto &h = board_.supply_hwmon[i];
                if (*h.name && text == h.name && std::filesystem::exists(entry.path() / h.input, ec))
                    found[i] = (entry.path() / h.input).string();
            }
        }
        for (int i = 0; i < 2 && input_.empty(); i++) {
            input_ = found[i];
            which_ = i;
        }
    }
    if (input_.empty()) return 0;
    const int offset = board_.supply_hwmon[which_].offset_mv;
    std::ifstream input(input_);
    long millivolts = 0;
    if ((input >> millivolts) && millivolts > 0 && millivolts < 60000) {
        const long supply = millivolts - offset;
        return supply > 0 ? int(supply) : 0;
    }
    // Gone (a driver unbound): looked for again.
    input_.clear();
    return 0;
}

}  // namespace platform
