// The gate of Pop-up Gates (mods2/popup-gates/assets/gate.glb), made of figures. make_popup-gates <folder>
//   c++ -std=c++17 -O1 -I. -Ithird_party tools/mods2/make_popup-gates.cpp -o make_popup-gates
//   ./make_popup-gates mods2/popup-gates/assets
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#include "stb/stb_image_write.h"

#include <algorithm>
#include <cstdio>

#include "tools/test/glb_maker.hpp"

namespace {

constexpr double kPi = 3.14159265358979, kR = 3;        // the gate's opening, its radius: 6 m across
constexpr double kOut = 3.4;                            // and how far its glow goes
// White: the script gives it the theme's colour. The dark rim under the line takes the tint too, and stays dark.
const double kLight[3] = { 1, 1, 1 }, kDark[3] = { 0.03, 0.125, 0.2 };

double line(double r, double at, double half) { return std::max(0.0, 1 - std::fabs(r - at) / half); }

struct Shape {
    std::vector<float> p, n, u, c, w;
    std::vector<uint8_t> j;
    std::vector<uint16_t> ix;
    uint16_t corner(double x, double y, double z) { p.insert(p.end(), { (float)x, (float)y, (float)z }); n.insert(n.end(), { 0, 0, 1 }); return (uint16_t)(p.size() / 3 - 1); }
    void quad(int a, int b, int c_, int d) { for (int q : { a, b, c_, a, c_, d }) ix.push_back((uint16_t)q); }
};

int unlit(glb::Maker* m, int material) { m->j["materials"][(size_t)material]["extensions"]["KHR_materials_unlit"] = nlohmann::json::object(); return material; }
void more(glb::Maker* m, int node, const char* name, int list) { m->j["meshes"][m->j["nodes"][(size_t)node]["mesh"].get<size_t>()]["primitives"][0]["attributes"][name] = list; }
void name(glb::Maker* m, int node, const char* n) { m->j["nodes"][(size_t)node]["name"] = n; }

// The gate seen from the front, as a picture: a thin bright line with a glow round it and a dark rim under it, a pane
// brighter towards the line, and a small ring in the middle.
std::string front() {
    const int N = 512;
    std::vector<uint8_t> px;
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            const double r = std::hypot((x + 0.5) / N * 2 - 1, (y + 0.5) / N * 2 - 1) * kOut, in = r / kR;
            double light[3] = { 0, 0, 0 }, through = 1;  // the light it gives, and what is let through of what is behind it
            const auto over = [&](const double* c, double a, double covers) {
                for (int k = 0; k < 3; k++) light[k] = light[k] * (1 - a * covers) + c[k] * a;
                through *= 1 - a * covers;
            };
            if (in < 0.97) { const double e = std::max(0.0, (in - 0.7) / 0.3); over(kLight, 0.19 * (0.12 + 0.88 * e * e), 0.5); }
            over(kLight, 0.5 * line(r, 0.12 * kR, 0.04), 0.5);
            over(kDark, 0.6 * line(r, kR, 0.22), 1);
            over(kLight, 0.5 * line(r, kR, 0.38), 0.5);
            over(kLight, line(r, kR, 0.09), 0.5);
            const double a = std::min(1.0, std::max({ 1 - through, light[0], light[1], light[2] }));
            for (int k = 0; k < 3; k++) px.push_back((uint8_t)std::lround(255 * (a > 0.002 ? std::min(1.0, light[k] / a) : kLight[k])));
            px.push_back((uint8_t)std::lround(255 * a));
        }
    std::string png;
    stbi_write_png_to_func([](void* to, void* p, int n) { ((std::string*)to)->append((const char*)p, (size_t)n); }, &png, N, N, 4, px.data(), N * 4);
    return png;
}

// A flat ring or disc: circles at these radii, joined.
Shape disc(const std::vector<double>& radii, int sides) {
    Shape s;
    for (double r : radii)
        for (int k = 0; k <= sides; k++) {
            const double a = 2 * kPi * k / sides, x = r * std::sin(a), y = r * std::cos(a);
            s.corner(x, y, 0);
            s.u.insert(s.u.end(), { (float)(0.5 + 0.5 * x / kOut), (float)(0.5 - 0.5 * y / kOut) });
        }
    for (int i = 0; i + 1 < (int)radii.size(); i++)
        for (int k = 0; k < sides; k++) {
            const int a = i * (sides + 1) + k, b = a + sides + 1;
            s.quad(a, a + 1, b + 1, b);
        }
    return s;
}

std::string gate() {
    glb::Maker m;
    m.j["extensionsUsed"] = { "KHR_materials_unlit" };
    const int look = unlit(&m, m.material({ 1, 1, 1, 1 }, m.picture(front()), "BLEND", true));
    const Shape d = disc({ 0, 0.3, 0.42, 1.4, 2.1, 2.45, 2.65, 2.8, 2.91, 3.0, 3.09, 3.2, kOut }, 48);
    name(&m, m.object(d.p, d.n, d.u, d.ix, look), "gate");

    // Three rings that run from the gate to its middle, over and over ("pull"). Each hangs on two bones, for its inner
    // and its outer edge, which are only made larger and smaller: so it can be a thin line at every size.
    const int light = unlit(&m, m.material({ 1, 1, 1, 1 }, -1, "BLEND", true));
    const int kRings = 3, kSides = 40, kFrames = 120;    // 4 s
    std::vector<int> bone;
    std::vector<float> stands;
    for (int i = 0; i < 2 * kRings; i++) {
        m.j["nodes"].push_back({ { "name", "edge" } });
        bone.push_back((int)m.j["nodes"].size() - 1);
        m.j["scenes"][0]["nodes"].push_back(bone.back());
        for (int k = 0; k < 16; k++) stands.push_back(k % 5 == 0);
    }
    m.j["skins"].push_back({ { "joints", bone }, { "inverseBindMatrices", m.list(stands, 16, 5126, "MAT4") } });
    Shape s;
    for (int i = 0; i < kRings; i++)
        for (int row = 0; row < 3; row++)                // the inner edge, the middle, the outer edge
            for (int k = 0; k <= kSides; k++) {
                const double a = 2 * kPi * k / kSides;
                const int at = s.corner(std::sin(a), std::cos(a), 0);
                s.c.insert(s.c.end(), { 1, 1, 1, row == 1 ? 0.385f : 0.0f });
                s.j.insert(s.j.end(), { (uint8_t)(2 * i), (uint8_t)(2 * i + 1), 0, 0 });
                s.w.insert(s.w.end(), { 1 - 0.5f * (float)row, 0.5f * (float)row, 0, 0 });
                if (row < 2 && k < kSides) s.quad(at, at + 1, at + kSides + 2, at + kSides + 1);
            }
    const int rings = m.object(s.p, s.n, {}, s.ix, light);
    name(&m, rings, "rings");
    more(&m, rings, "COLOR_0", m.list(s.c, 4, 5126, "VEC4"));
    more(&m, rings, "JOINTS_0", m.list(s.j, 4, 5121, "VEC4"));
    more(&m, rings, "WEIGHTS_0", m.list(s.w, 4, 5126, "VEC4"));
    m.j["nodes"][(size_t)rings]["skin"] = 0;

    std::vector<float> time;
    for (int f = 0; f <= kFrames; f++) time.push_back((float)f / 30);
    const int times = m.list(time, 1, 5126, "SCALAR");
    nlohmann::json clip = { { "name", "pull" } };
    for (int b = 0; b < 2 * kRings; b++) {
        std::vector<float> size;
        for (int f = 0; f <= kFrames; f++) {
            double far = std::fmod((double)(b / 2) / kRings - (double)f / kFrames + 2, 1.0);   // 1: at the gate, 0: in the middle
            const double thick = far < 0.12 ? 0 : 0.05 * std::sin(far * kPi);                  // (nothing at both ends)
            const float k = (float)(std::max(far, 0.12) * 0.95 * kR + (b % 2 ? thick : -thick));
            size.insert(size.end(), { k, k, 1 });
        }
        clip["samplers"].push_back({ { "input", times }, { "output", m.list(size, 3, 5126, "VEC3") } });
        clip["channels"].push_back({ { "sampler", b }, { "target", { { "node", bone[(size_t)b] }, { "path", "scale" } } } });
    }
    m.j["animations"].push_back(clip);
    return m.file();
}

bool write(const std::string& to, const std::string& f) {
    FILE* o = std::fopen(to.c_str(), "wb");
    if (!o) { std::printf("could not write %s\n", to.c_str()); return false; }
    const bool ok = std::fwrite(f.data(), 1, f.size(), o) == f.size();
    std::printf("%s: %zu bytes\n", to.c_str(), f.size());
    return std::fclose(o) == 0 && ok;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const std::string to = argv[1];
    return write(to + "/gate.glb", gate()) ? 0 : 1;
}
