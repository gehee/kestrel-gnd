#pragma once
// A list in a menu row, wrapped onto lines where ", " allows ("imu, tricks,
// osd, ..."), as every receiver draws AIR UNIT > CAPABILITIES. Each engine
// measures its own text: width(s) is s's width in its units, room the line's.
#include <string>
#include <vector>

namespace kestrel_ui {
template <class Width>
std::vector<std::string> wrap_list(const std::string& text, float room, Width width) {
    std::vector<std::string> lines(1);
    for (size_t p = 0; p < text.size();) {
        const size_t e = text.find(", ", p);
        const std::string part = text.substr(p, e == std::string::npos ? std::string::npos : e + 1 - p);   // its comma kept
        p = e == std::string::npos ? text.size() : e + 2;
        const std::string trial = lines.back().empty() ? part : lines.back() + " " + part;
        if (!lines.back().empty() && width(trial) > room) lines.push_back(part);
        else lines.back() = trial;
    }
    return lines;
}
}  // namespace kestrel_ui
