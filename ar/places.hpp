#pragma once
// The fields the pilot has taken off from, for the mods: each has a number, and a mod is told that number and where that
// place is as it counts, never where on the earth it is. Kept in one file of the goggles' own.
#include <string>

namespace ar {

class Places {
public:
    static constexpr double kSamePlaceM = 150.0;
    static constexpr int kKeep = 40;                  // the oldest go
    explicit Places(std::string file) : file_(std::move(file)) {}
    struct Place { int id = 0; double lat = 0, lon = 0; };
    // The one this take-off is at; a new one if it is at none of them (written at once). id 0: it could not be kept.
    Place here(double lat, double lon) const;

private:
    std::string file_;
};

}  // namespace ar
