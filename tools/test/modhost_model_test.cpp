// A mod's .glb and .png as modhost reads them: where the corners are, which way they face, how long
// edges are cut; then thousands of damaged files, each read or refused and none a crash (run with
// -fsanitize=address,undefined to be sure of it).
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#include "stb/stb_image_write.h"

#include "modhost/model.hpp"
#include "tools/test/glb_dragon.hpp"

using namespace modhost;
using armod::wire::Vertex;
namespace wire = armod::wire;

static int bad_n = 0;
#define CHECK(x) do { if (!(x)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); bad_n++; } } while (0)

static std::string png(int w, int h, bool clear) {
    std::vector<uint8_t> px((size_t)(w * h) * 4);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint8_t* p = &px[(size_t)(y * w + x) * 4];
            p[0] = x < w / 2 ? 255 : 0; p[1] = y < h / 2 ? 255 : 0; p[2] = 40; p[3] = clear && x < w / 2 ? 0 : 255;
        }
    std::string out;
    stbi_write_png_to_func([](void* c, void* d, int n) { ((std::string*)c)->append((const char*)d, (size_t)n); }, &out, w, h, 4, px.data(), w * 4);
    return out;
}
static bool read(const std::string& f, Model* m, std::string* why) { why->clear(); return read_glb((const uint8_t*)f.data(), f.size(), m, why); }

// Each triangle faces the way its corners say.
static bool faces(const Model& m, int level = 0) {
    for (const Part& p : m.level[level])
        for (size_t i = 0; i < p.index.size(); i += 3) {
            const Vertex &a = p.v[p.index[i]], &b = p.v[p.index[i + 1]], &c = p.v[p.index[i + 2]];
            double u[3], w[3];
            for (int k = 0; k < 3; k++) { u[k] = b.p[k] - a.p[k]; w[k] = c.p[k] - a.p[k]; }
            const double n[3] = { u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0] };
            if (n[0] * a.n[0] + n[1] * a.n[1] + n[2] * a.n[2] <= 0) return false;
        }
    return true;
}
static double area(const Model& m, int level) {
    double all = 0;
    for (const Part& p : m.level[level])
        for (size_t i = 0; i < p.index.size(); i += 3) {
            const Vertex &a = p.v[p.index[i]], &b = p.v[p.index[i + 1]], &c = p.v[p.index[i + 2]];
            double u[3], w[3];
            for (int k = 0; k < 3; k++) { u[k] = b.p[k] - a.p[k]; w[k] = c.p[k] - a.p[k]; }
            all += 0.5 * std::sqrt(std::pow(u[1] * w[2] - u[2] * w[1], 2) + std::pow(u[2] * w[0] - u[0] * w[2], 2) + std::pow(u[0] * w[1] - u[1] * w[0], 2));
        }
    return all;
}
// Every edge is there once each way: nothing gapes where a long edge was cut.
static bool closed(const Model& m, int level) {
    std::map<std::pair<std::array<int, 3>, std::array<int, 3>>, int> e;
    const auto key = [](const Vertex& v) { return std::array<int, 3>{ (int)std::lround(v.p[0] * 1e4), (int)std::lround(v.p[1] * 1e4), (int)std::lround(v.p[2] * 1e4) }; };
    for (const Part& p : m.level[level])
        for (size_t i = 0; i < p.index.size(); i += 3)
            for (size_t k = 0; k < 3; k++) {
                const auto a = key(p.v[p.index[i + k]]), b = key(p.v[p.index[i + (k + 1) % 3]]);
                e[{ a, b }]++;
                e[{ b, a }]--;
            }
    for (const auto& x : e) if (x.second) return false;
    return true;
}

static std::string sample() {
    glb::Maker g;
    const int t = g.picture(png(64, 64, false));
    const double a[3] = { -1, 0, -3 }, b[3] = { 2, 1, 5 };   // x from -1 to 2, up 0 to 1, front 5
    g.box(a, b, g.material({ 1, 1, 1, 1 }, t));
    const double c[3] = { 0, 1, 0 }, d[3] = { 1, 2, 1 };
    const int kid = g.box(c, d, g.material({ 0.5, 0, 0, 0.5 }, -1, "BLEND", true), false);
    g.j["nodes"].push_back({ { "children", { kid } }, { "translation", { 0, 1, 0 } }, { "scale", { -2, 1, 1 } } });   // mirrored
    g.j["scenes"][0]["nodes"].push_back(g.j["nodes"].size() - 1);
    return g.file();
}

int main(int argc, char** argv) {
    std::string why;
    Model m;
    const std::string good = sample();
    CHECK(read(good, &m, &why));
    if (!why.empty()) std::printf("%s\n", why.c_str());
    CHECK(m.level[0].size() == 2 && m.image.size() == 1 && m.triangles == 24);
    // front (z) is x here, up is -z, and glTF's +x is its left: -y.
    CHECK(m.hi[0] == 5 && m.lo[0] == -3 && m.lo[2] == -3 && m.hi[2] == 0 && m.lo[1] == -2 && m.hi[1] == 2);
    CHECK(faces(m));
    CHECK(m.level[0][0].image == 0 && !(m.level[0][0].flags & wire::kBlend));
    CHECK(m.level[0][1].image == -1 && m.level[0][1].flags == (wire::kBlend | wire::kBothSides));
    CHECK(m.level[0][1].v[0].c[0] == 188 && m.level[0][1].v[0].c[3] == 128);   // (0.5 of light is 188 on a screen)
    make_levels(&m);
    for (int k = 1; k < wire::kLevels; k++) {
        CHECK(!m.level[k].empty() && faces(m, k) && closed(m, k) && std::fabs(area(m, k) - area(m, 0)) < 1e-3);
        std::printf("level %d: %zu triangles\n", k, [&] { size_t n = 0; for (const Part& p : m.level[k]) n += p.index.size() / 3; return n; }());
    }

    // A picture: smaller, a power of two; its clear half stays without a rim of the other's colour.
    Image im;
    const std::string wide = png(300, 100, true);
    CHECK(read_image((const uint8_t*)wide.data(), wide.size(), &im, &why) && im.w == 256 && im.h == 64);
    CHECK(im.rgba[3] == 0 && im.rgba[(256 * 10 + 200) * 4 + 3] == 255);
    card(std::move(im), &m);
    CHECK(faces(m) && m.hi[1] - m.lo[1] == 4 && m.hi[2] - m.lo[2] == 1 && (m.level[0][0].flags & wire::kBlend));

    // Refused, each with a word to its author.
    const auto refused = [&](const std::string& f, const char* says) {
        Model x;
        const bool no = !read(f, &x, &why) && why.find(says) != std::string::npos;
        if (!no) std::printf("said: \"%s\"\n", why.c_str());
        return no;
    };
    CHECK(refused("", ".glb"));
    CHECK(refused(good.substr(0, 200), "cut off"));
    {
        glb::Maker g;
        const double a[3] = { 0, 0, 0 }, b[3] = { 1, 1, 1 };
        g.box(a, b, -1);
        glb::Maker h = g;
        h.j["nodes"][0]["children"] = { 0 };           // hangs on itself
        CHECK(refused(h.file(), "without end"));
        h = g; h.j["accessors"][0]["count"] = 1000000; CHECK(refused(h.file(), "longer"));
        h = g; h.j["accessors"][0]["byteOffset"] = 4000000000u; CHECK(refused(h.file(), "longer"));
        h = g; h.j["bufferViews"][0]["byteLength"] = 4000000000u; CHECK(refused(h.file(), "outside"));
        h = g; h.j["extensionsRequired"] = { "KHR_draco_mesh_compression" }; CHECK(refused(h.file(), "compress"));
        h = g; h.j["scenes"] = nlohmann::json::array(); CHECK(refused(h.file(), "no scene"));
        h = g; h.j["nodes"][0]["scale"] = { 0, 0, 0 }; CHECK(refused(h.file(), "no size"));
        h = g; h.j["buffers"] = 1; h.j["images"] = { { { "uri", "x.png" } } }; h.j["textures"] = { { { "source", 0 } } };
        h.j["meshes"][0]["primitives"][0]["material"] = h.material({ 1, 1, 1, 1 }, 0);
        Model x;
        CHECK(read(h.file(), &x, &why) && x.notes.size() == 1);
        h = g; h.bin[0] = h.bin[1] = h.bin[2] = h.bin[3] = '\x7f'; h.bin[2] = '\xc0'; CHECK(refused(h.file(), "no place"));
    }

    // One with bones: it moves, and stands as it stood. Without its animations: the same shape, and nothing to move it.
    const std::string dragon = glb::Dragon(true).file();
    {
        Model x, still;
        CHECK(read(dragon, &x, &why));
        if (!why.empty()) std::printf("%s\n", why.c_str());
        CHECK(x.notes.empty() && x.joints == 11 && x.clip.size() == 2 && x.clip[0].name == "fly" && std::fabs(x.clip[0].seconds - 1.2) < 0.04 && x.clip[1].at.first == 1 + x.clip[0].at.count);
        CHECK(x.frames.size() == (size_t)x.joints * 12 * (1 + x.clip[0].at.count + x.clip[1].at.count));
        const auto off = [&](int frame) {                 // how far from where it stands its corners are there, at the most
            double most = 0;
            for (const Part& p : x.level[0]) {
                CHECK(p.skin.size() == p.v.size() && p.rest.size() == p.v.size());
                for (size_t i = 0; i < p.v.size(); i++) {
                    float o[12];
                    double q[3], at[3] = { p.v[i].p[0], p.v[i].p[1], p.v[i].p[2] };
                    int w = 0;
                    for (uint8_t k : p.skin[i].w) w += k;
                    if (w != 255) { CHECK(!"it hangs on less than all"); break; }
                    armod::skin::at(p.skin[i], x.frames.data(), x.joints, frame, frame, 0, o);
                    armod::skin::put(o, at, q);
                    for (int k = 0; k < 3; k++) most = std::max(most, std::fabs(q[k] - p.rest[i].p[k]));
                }
            }
            return most;
        };
        std::printf("a dragon: %zu triangles, %d joints; from where it stands: %.3f m in its first frame, %.2f m in the 10th of \"fly\"\n", x.triangles, x.joints, off(0), off(10));
        CHECK(off(0) < 0.01 && off(10) > 0.8 && off(10) < 4);
        CHECK(read(glb::Dragon(false).file(), &still, &why) && !still.joints && still.triangles == x.triangles);
        for (int k = 0; k < 3; k++) CHECK(std::fabs(still.lo[k] - x.lo[k]) < 0.01 && std::fabs(still.hi[k] - x.hi[k]) < 0.01);
        make_levels(&x);
        CHECK(!x.level[2].empty());
        for (const auto& l : x.level) for (const Part& p : l) CHECK(p.skin.size() == p.v.size() && p.rest.size() == p.v.size());
        CHECK(off(0) < 0.01);
        // What cannot be: a bone that is not there, too many, time that goes backwards.
        glb::Dragon d(true);
        auto bad = d.m;
        bad.j["skins"][0]["joints"][3] = 999; CHECK(refused(bad.file(), "not in the scene"));
        bad = d.m; bad.j["skins"][0].erase("inverseBindMatrices"); CHECK(read(bad.file(), &x, &why));
        bad = d.m; bad.j["animations"][0]["samplers"][0]["input"] = bad.list(std::vector<float>{ 3, 2, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, 1, 5126, "SCALAR"); CHECK(refused(bad.file(), "backwards"));
        bad = d.m; bad.j["animations"][0]["samplers"][0]["output"] = 0; CHECK(refused(bad.file(), "cannot be read"));
        bad = d.m;
        for (int i = 0; i < 70; i++) { auto a = bad.j["animations"][0]; const double p[3] = { (double)i, 0, 0 }, q[3] = { i + 0.5, 1, 1 };
            const int n = bad.box(p, q, -1); auto c = a["channels"][0]; c["target"]["node"] = n; bad.j["animations"][0]["channels"].push_back(c); }
        CHECK(refused(bad.file(), "bones and objects that move"));
        // An object that turns by itself, with no bones.
        glb::Maker g;
        const double a[3] = { 0, 0, 0 }, b[3] = { 1, 1, 1 };
        const int box = g.box(a, b, -1);
        const int t = g.list(std::vector<float>{ 0, 1 }, 1, 5126, "SCALAR"), v = g.list(std::vector<float>{ 0, 0, 0, 0, 4, 0 }, 3, 5126, "VEC3");
        g.j["animations"].push_back({ { "samplers", { { { "input", t }, { "output", v } } } }, { "channels", { { { "sampler", 0 }, { "target", { { "node", box }, { "path", "translation" } } } } } } });
        CHECK(read(g.file(), &x, &why) && x.joints == 1 && x.clip.size() == 1 && x.clip[0].name == "clip 1");
        CHECK(std::fabs(x.frames[(size_t)(x.clip[0].at.first + x.clip[0].at.count - 1) * 12 + 11] + 4) < 1e-4);   // (4 m up: down is its z)
    }

    // Damaged ones.
    const int many = argc > 1 ? std::atoi(argv[1]) : 4000;
    uint32_t s = argc > 2 ? 12345 + 7919 * (uint32_t)std::atoi(argv[2]) : 12345;   // (a second figure: others, to run several at once)
    const auto dice = [&](uint32_t n) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s % n; };
    const std::string pictures[2] = { png(33, 20, true), wide };
    int taken = 0;
    for (int i = 0; i < many; i++) {
        const std::string& whole = i % 8 < 4 ? good : dragon;
        std::string f = i % 4 == 3 ? pictures[i / 4 % 2] : whole;
        const size_t text = i % 4 == 1 ? std::min<size_t>(f.size(), 3000) : f.size();   // (rather in its description than in its pixels)
        for (uint32_t k = dice(6) + 1; k; k--) {
            const size_t in = std::min(text, f.size()), at = dice((uint32_t)in);
            // (half of them only a figure in its description changed: those are read furthest)
            if (i % 4 < 2) { if (f[at] >= '0' && f[at] <= '9') f[at] = (char)('0' + dice(10)); else if (dice(4) == 0) f[at] = (char)dice(256); continue; }
            switch (dice(4)) {
            case 0: f[at] = (char)dice(256); break;
            case 1: f[at] = "0123456789-eE.[]{},\"tfn"[dice(23)]; break;
            case 2: f.erase(at, dice(8)); break;
            default: f.insert(at, f.substr(dice((uint32_t)in), dice(40)));
            }
            if (f.empty()) f = " ";
        }
        if (i % 4 != 3 && f.size() >= 20) {            // (its lengths put right: so that more than its head is read)
            const uint32_t all = (uint32_t)f.size(), jn = *(const uint32_t*)(whole.data() + 12);
            std::memcpy(&f[0], good.data(), 8);
            std::memcpy(&f[8], &all, 4);
            if (dice(3)) std::memcpy(&f[12], &jn, 4);
            std::memcpy(&f[16], good.data() + 16, 4);
        }
        Model x;
        Image y;
        if (i % 4 == 3) { taken += read_image((const uint8_t*)f.data(), f.size(), &y, &why); continue; }
        if (!read(f, &x, &why)) { if (why.empty()) { CHECK(!"refused without a word"); } continue; }
        taken++;
        make_levels(&x);
        for (const auto& l : x.level) for (const Part& p : l) {
            CHECK(p.v.size() <= wire::kMostCorners && p.index.size() <= wire::kMostIndex && p.image < (int)x.image.size());
            for (uint32_t k : p.index) if (k >= p.v.size()) { CHECK(!"a corner that is not there"); break; }
            CHECK(p.skin.size() == (x.joints ? p.v.size() : 0));
            for (const wire::Skin& k : p.skin) for (int q = 0; q < 4; q++) if (k.w[q] && k.j[q] >= x.joints) { CHECK(!"a joint that is not there"); break; }
        }
    }
    std::printf("%d damaged files, %d still read\n%s\n", many, taken, bad_n ? "FAILED" : "ok");
    return bad_n != 0;
}
