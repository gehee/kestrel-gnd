#include "canopy_wedge.hpp"
#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
void le32(std::ostream& out, uint32_t v) {
    const char p[] = {char(v), char(v >> 8), char(v >> 16), char(v >> 24)};
    out.write(p, 4);
}
void bake(int width, int height, bool left, const std::string& directory) {
    const auto m = kestrel_ui::bake_wedge(width, height, left);
    const int x0 = m.x, y0 = m.y, w = m.width, h = m.height;
    const auto& mask = m.alpha;
    const std::string path = directory + (left ? "/canopy-left.kui" : "/canopy-right.kui");
    std::ofstream out(path, std::ios::binary);
    out.write("KUIA", 4);
    for (uint32_t v : {uint32_t(width), uint32_t(height), uint32_t(x0), uint32_t(y0), uint32_t(w), uint32_t(h)}) le32(out, v);
    out.write(reinterpret_cast<const char*>(mask.data()), mask.size());
    if (!out) throw std::runtime_error("Asset write failed: " + path);
    std::printf("%s: %dx%d A8 crop at %d,%d (%zu bytes)\n", path.c_str(), w, h, x0, y0, mask.size());
}
}
int main(int argc, char** argv) {
    try {
        if (argc != 4) throw std::runtime_error("Usage: kestrel-ui-assetgen WIDTH HEIGHT OUTPUT_DIRECTORY");
        const int w = std::stoi(argv[1]), h = std::stoi(argv[2]);
        if (w < 640 || w > 4096 || h < 360 || h > 2160) throw std::runtime_error("Unsupported asset resolution");
        std::filesystem::create_directories(argv[3]);
        bake(w, h, true, argv[3]); bake(w, h, false, argv[3]);
        return 0;
    } catch (const std::exception& e) { std::fprintf(stderr, "%s\n", e.what()); return 1; }
}
