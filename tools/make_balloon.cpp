// The model of the kit's example (modkit/examples/balloons/assets/balloon.glb): a hot-air balloon with a striped
// picture on it, made of figures. make_balloon <out.glb>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#include "stb/stb_image_write.h"

#include <cstdio>

#include "tools/test/glb_maker.hpp"

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    // The picture: twelve gores, white and coloured, with a band of diamonds round the middle.
    const int W = 256, H = 128;
    std::vector<uint8_t> px;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            const double u = (x + 0.5) / W * 12, v = (y + 0.5) / H, in = std::fabs(u - std::floor(u) - 0.5) * 2, band = std::fabs(v - 0.45) / 0.09;
            const bool odd = (int)u & 1;
            int c[3] = { odd ? 214 : 244, odd ? 48 : 240, odd ? 40 : 228 };
            if (band < 1) { const bool d = in + band < 1; c[0] = d ? 250 : 28; c[1] = d ? 196 : 52; c[2] = d ? 40 : 110; }
            for (int k : c) px.push_back((uint8_t)(in > 0.94 ? k * 3 / 4 : k));
        }
    std::string png;
    stbi_write_png_to_func([](void* to, void* p, int n) { ((std::string*)to)->append((const char*)p, (size_t)n); }, &png, W, H, 3, px.data(), W * 3);

    glb::Maker m;
    const int skin = m.material({ 1, 1, 1, 1 }, m.picture(png)), wicker = m.material({ 0.45, 0.28, 0.13, 1 }), rope = m.material({ 0.2, 0.17, 0.14, 1 });
    // The envelope, turned about y (up): a ball above, drawn in to its mouth below. 6 m high in all.
    const int A = 24, R = 14;
    std::vector<float> p, n, u;
    std::vector<uint16_t> ix;
    const auto at = [](double v, double* r, double* y) {      // v: 0 the top, 1 the mouth
        const double a = v * 3.14159265 * 0.86;
        *r = 2.1 * std::sin(a) * (1 - 0.10 * v * v);
        *y = 3.9 + 2.1 * std::cos(a) - 0.55 * v * v * v;
    };
    for (int i = 0; i <= R; i++)
        for (int k = 0; k <= A; k++) {
            const double v = (double)i / R, a = 2 * 3.14159265358979 * k / A;
            double r, y, r1, y1, r0, y0;
            at(v, &r, &y);
            at(v + 0.01, &r1, &y1);
            at(v - 0.01, &r0, &y0);
            double nr = y0 - y1, ny = r1 - r0;
            const double l = std::hypot(nr, ny);
            nr /= l; ny /= l;
            p.insert(p.end(), { (float)(r * std::sin(a)), (float)y, (float)(r * std::cos(a)) });
            n.insert(n.end(), { (float)(nr * std::sin(a)), (float)ny, (float)(nr * std::cos(a)) });
            u.insert(u.end(), { (float)k / A, (float)v });
        }
    for (int i = 0; i < R; i++)
        for (int k = 0; k < A; k++) {
            const uint16_t a = (uint16_t)(i * (A + 1) + k), b = (uint16_t)(a + 1), c = (uint16_t)(a + A + 1), d = (uint16_t)(c + 1);
            if (i) for (uint16_t q : { a, c, b }) ix.push_back(q);
            for (uint16_t q : { b, c, d }) ix.push_back(q);
        }
    m.object(p, n, u, ix, skin);
    const double a0[3] = { -0.45, 0, -0.45 }, b0[3] = { 0.45, 0.6, 0.45 };
    m.box(a0, b0, wicker);
    for (int sx = -1; sx <= 1; sx += 2)
        for (int sz = -1; sz <= 1; sz += 2) {
            const double a1[3] = { sx * 0.42 - 0.03, 0.6, sz * 0.42 - 0.03 }, b1[3] = { sx * 0.42 + 0.03, 1.65, sz * 0.42 + 0.03 };
            m.box(a1, b1, rope);
        }
    const std::string f = m.file();
    FILE* o = std::fopen(argv[1], "wb");
    if (!o) return 1;
    std::fwrite(f.data(), 1, f.size(), o);
    std::fclose(o);
    std::printf("%s: %zu bytes, %zu triangles in the envelope\n", argv[1], f.size(), ix.size() / 3);
}
