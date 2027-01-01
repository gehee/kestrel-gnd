// What the kit's example modkit/examples/dragon brings: the dragon with its bones and two animations
// (tools/test/glb_dragon.hpp), and the picture its lava skin is made from. make_dragon <folder>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#include "stb/stb_image_write.h"

#include <cstdio>
#include <string>

#include "tools/test/glb_dragon.hpp"

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const std::string to = argv[1], f = glb::Dragon().file();
    FILE* o = std::fopen((to + "/dragon.glb").c_str(), "wb");
    if (!o) return 1;
    std::fwrite(f.data(), 1, f.size(), o);
    std::fclose(o);
    // Cracks between plates of rock, the same at each edge: how near a place is to being as far from two of forty points.
    const int N = 256, P = 40;
    double at[P][2];
    uint32_t r = 5;
    for (auto& p : at) for (double& x : p) { r ^= r << 13; r ^= r >> 17; r ^= r << 5; x = (r % 1000) / 1000.0; }
    std::string px;
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            double a = 9, b = 9;
            for (const auto& p : at) {
                double dx = std::fabs((x + 0.5) / N - p[0]), dy = std::fabs((y + 0.5) / N - p[1]);
                dx = std::min(dx, 1 - dx); dy = std::min(dy, 1 - dy);
                const double d = std::hypot(dx, dy);
                if (d < a) { b = a; a = d; } else b = std::min(b, d);
            }
            px += (char)(uint8_t)std::lround(255 * std::exp(-(b - a) * 28));
        }
    if (!stbi_write_png((to + "/lava.png").c_str(), N, N, 1, px.data(), N)) return 1;
    std::printf("dragon.glb: %zu bytes\n", f.size());
}
