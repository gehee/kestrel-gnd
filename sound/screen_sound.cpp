#include "sound/screen_sound.hpp"

#include <dirent.h>

#include <cstdio>
#include <cstring>

namespace sound {

ScreenSound edid_sound(const uint8_t* e, size_t n) {
    static const uint8_t kHead[8] = { 0, 255, 255, 255, 255, 255, 255, 0 };
    if (n < 128 || std::memcmp(e, kHead, 8)) return ScreenSound::kUnknown;
    const size_t more = e[126];
    if (n < 128 * (more + 1)) return ScreenSound::kUnknown;   // (not all of it was read)
    for (size_t b = 1; b <= more; b++) {
        const uint8_t* x = e + 128 * b;
        if (x[0] != 0x02 || x[1] < 2) continue;               // (the consumer screens' part)
        if (x[3] & 0x40) return ScreenSound::kTakes;          // basic audio
        for (size_t i = 4; i < x[2] && i < 127; i += size_t(x[i] & 31) + 1)
            if (x[i] >> 5 == 1 && (x[i] & 31) >= 3) return ScreenSound::kTakes;
    }
    return ScreenSound::kNone;                                // (a DVI screen has no such part at all)
}

ScreenSound screen_sound(const std::string& sysfs) {
    const std::string root = sysfs + "/class/drm";
    DIR* d = opendir(root.c_str());
    if (!d) return ScreenSound::kUnknown;
    ScreenSound got = ScreenSound::kUnknown;
    while (const dirent* e = readdir(d)) {
        if (!std::strstr(e->d_name, "HDMI")) continue;
        const std::string dir = root + "/" + e->d_name;
        char now[16] = "";
        if (FILE* f = std::fopen((dir + "/status").c_str(), "re")) {
            if (!std::fgets(now, sizeof(now), f)) now[0] = 0;
            std::fclose(f);
        }
        if (std::strncmp(now, "connected", 9)) continue;
        uint8_t b[1024];
        size_t n = 0;
        if (FILE* f = std::fopen((dir + "/edid").c_str(), "rbe")) { n = std::fread(b, 1, sizeof(b), f); std::fclose(f); }
        got = edid_sound(b, n);
        break;
    }
    closedir(d);
    return got;
}

}  // namespace sound
