#pragma once
// A hwmon device found by its "name", and an input file in it: the full path
// of /sys/class/hwmon/hwmonN/<input>, or empty while the kernel has none. The
// N moves between boots and kernels, so the name is what a BSP gives.
#include <filesystem>
#include <fstream>
#include <string>

namespace platform {

inline std::string find_hwmon_input(const std::string &sysfs, const char *name, const char *input) {
    if (!name || !*name || !input || !*input) return {};
    std::error_code ec;
    for (const auto &entry : std::filesystem::directory_iterator(sysfs + "/class/hwmon", ec)) {
        std::ifstream file(entry.path() / "name");
        std::string text;
        if (std::getline(file, text) && text == name && std::filesystem::exists(entry.path() / input, ec))
            return (entry.path() / input).string();
    }
    return {};
}

}  // namespace platform
