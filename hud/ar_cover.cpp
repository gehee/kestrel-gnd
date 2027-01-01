// See hud/ar_cover.hpp.
#include "hud/ar_cover.hpp"

#include <algorithm>

// JPEG alone, and this file's own: dvr/thumbnails.cpp, which has one, is only in the AR9311's build.
#define STB_IMAGE_STATIC
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_MAX_DIMENSIONS 2048
#define STB_IMAGE_IMPLEMENTATION
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "third_party/stb/stb_image.h"
#pragma GCC diagnostic pop

namespace ar_cover {

const std::string* bytes(const armod::Library& l, const std::string& name) {
    const size_t cut = name.find('/');
    if (cut == std::string::npos) return nullptr;
    const armod::Mod* m = l.find(name.substr(0, cut));
    return m && m->pkg ? m->pkg->file(name.substr(cut + 1)) : nullptr;
}

std::vector<uint32_t> unpack(const std::string& jpeg, bool small, int* w, int* h) {
    const armod::PackageLimits lim;
    int sw = 0, sh = 0, c = 0;
    const auto* d = reinterpret_cast<const unsigned char*>(jpeg.data());
    if (jpeg.size() > lim.most_cover || !stbi_info_from_memory(d, (int)jpeg.size(), &sw, &sh, &c) || sw < 1 || sh < 1 || sw > lim.most_cover_w || sh > lim.most_cover_h) return {};
    unsigned char* rgb = stbi_load_from_memory(d, (int)jpeg.size(), &sw, &sh, &c, 3);
    if (!rgb) return {};
    // Small: every pixel of it the mean of the ones it stands for.
    const int ow = small ? std::min(sw, kSmallW) : sw, oh = small ? std::min(sh, kSmallH) : sh;
    std::vector<uint32_t> px((size_t)ow * oh);
    for (int y = 0; y < oh; y++) {
        const int y0 = y * sh / oh, y1 = std::max(y0 + 1, (y + 1) * sh / oh);
        for (int x = 0; x < ow; x++) {
            const int x0 = x * sw / ow, x1 = std::max(x0 + 1, (x + 1) * sw / ow);
            uint32_t s[3] = { 0, 0, 0 };
            for (int j = y0; j < y1; j++)
                for (int i = x0; i < x1; i++) for (int k = 0; k < 3; k++) s[k] += rgb[((size_t)j * sw + i) * 3 + k];
            const uint32_t n = (uint32_t)((y1 - y0) * (x1 - x0));
            px[(size_t)y * ow + x] = 0xff000000u | s[0] / n << 16 | s[1] / n << 8 | s[2] / n;
        }
    }
    stbi_image_free(rgb);
    *w = ow;
    *h = oh;
    return px;
}

}  // namespace ar_cover
