#pragma once
// The receivers a mod can name in "devices", and the processor each is built on. A mod runs on a
// receiver only if it lists the receiver, or "soc:<its processor>". The names are ours: the
// checker refuses one that is not here.
#include <cstring>
#include <string>
#include <vector>

#include "kestrel_gnd_features.h"

namespace armod {

struct Device {
    const char* id;
    const char* soc;
    const char* name;
    bool ar;              // fpvOS has AR on it today
};

inline constexpr Device kDevices[] = {
    { "caddx-ascent-vrx-pro", "rk3568", "Caddx Ascent VRX Pro", true },
    { "caddx-ascent-vrx", "ar9311", "Caddx Ascent VRX", false },
    { "caddx-ascent-goggles", "ar9311", "Caddx Ascent goggles", false },
    { "p1-goggles", "ar9311", "P1 goggles", false },
    { "p1-nano-vrx", "ar9311", "P1 Nano VRX", false },
    { "pc", "pc", "The kit's preview on a computer", true },
    { "dji-goggles-3", "zv902", "DJI Goggles 3", true },
};

// The one this program was built for.
inline const Device& this_device() {
#if KESTREL_BOARD_VRXPRO
    return kDevices[0];
#elif KESTREL_BOARD_GOGGLES3
    return kDevices[6];
#else
    return kDevices[5];
#endif
}

inline const Device* device_named(const std::string& id) {
    for (const Device& d : kDevices)
        if (id == d.id) return &d;
    return nullptr;
}

inline bool soc_known(const std::string& soc) {
    for (const Device& d : kDevices)
        if (soc == d.soc) return true;
    return false;
}

// Whether a mod's list allows it here. The preview on a computer runs every mod: it is where
// they are written.
inline bool allowed_on(const std::vector<std::string>& devices, const Device& here) {
    if (!std::strcmp(here.id, "pc")) return true;
    for (const std::string& d : devices)
        if (d == here.id || d == std::string("soc:") + here.soc) return true;
    return false;
}

}  // namespace armod
