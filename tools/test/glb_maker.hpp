#pragma once
// A small .glb made of figures, for the tests and for the kit's example: no file of anybody's.
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "nlohmann/json.hpp"

namespace glb {

struct Maker {
    nlohmann::json j = { { "asset", { { "version", "2.0" } } }, { "scene", 0 } };
    std::string bin;

    int view(const void* p, size_t n) {
        while (bin.size() & 3) bin += '\0';
        j["bufferViews"].push_back({ { "buffer", 0 }, { "byteOffset", bin.size() }, { "byteLength", n } });
        bin.append((const char*)p, n);
        return (int)j["bufferViews"].size() - 1;
    }
    template <class T> int list(const std::vector<T>& v, int comps, int type, const char* kind) {
        const int at = view(v.data(), v.size() * sizeof(T));
        j["accessors"].push_back({ { "bufferView", at }, { "componentType", type }, { "count", v.size() / (size_t)comps }, { "type", kind } });
        return (int)j["accessors"].size() - 1;
    }
    int picture(const std::string& png) {
        const int at = view(png.data(), png.size());
        j["images"].push_back({ { "bufferView", at }, { "mimeType", "image/png" } });
        j["textures"].push_back({ { "source", j["images"].size() - 1 } });
        return (int)j["textures"].size() - 1;
    }
    int material(const std::vector<double>& rgba, int texture = -1, const char* alpha = nullptr, bool both = false) {
        nlohmann::json m = { { "pbrMetallicRoughness", { { "baseColorFactor", rgba } } } };
        if (texture >= 0) m["pbrMetallicRoughness"]["baseColorTexture"] = { { "index", texture } };
        if (alpha) m["alphaMode"] = alpha;
        if (both) m["doubleSided"] = true;
        j["materials"].push_back(m);
        return (int)j["materials"].size() - 1;
    }
    // Triangles with their ways and places in the picture (either may be empty) as an object of its own.
    int object(const std::vector<float>& pos, const std::vector<float>& nor, const std::vector<float>& uv, const std::vector<uint16_t>& index, int mat, bool root = true) {
        nlohmann::json p = { { "attributes", { { "POSITION", list(pos, 3, 5126, "VEC3") } } } };
        if (!nor.empty()) p["attributes"]["NORMAL"] = list(nor, 3, 5126, "VEC3");
        if (!uv.empty()) p["attributes"]["TEXCOORD_0"] = list(uv, 2, 5126, "VEC2");
        if (!index.empty()) p["indices"] = list(index, 1, 5123, "SCALAR");
        if (mat >= 0) p["material"] = mat;
        j["meshes"].push_back({ { "primitives", nlohmann::json::array({ p }) } });
        j["nodes"].push_back({ { "mesh", j["meshes"].size() - 1 } });
        const int n = (int)j["nodes"].size() - 1;
        if (root) j["scenes"][0]["nodes"].push_back(n);
        return n;
    }
    // A box from a to b (glTF's axes: y up, it faces z).
    int box(const double a[3], const double b[3], int mat, bool root = true) {
        std::vector<float> p, n, u;
        std::vector<uint16_t> ix;
        for (int axis = 0; axis < 3; axis++)
            for (int side = 0; side < 2; side++) {
                const int s = (axis + 1) % 3, t = (axis + 2) % 3;
                const uint16_t at = (uint16_t)(p.size() / 3);
                for (int k = 0; k < 4; k++) {
                    const bool ks = k == 1 || k == 2, kt = k >= 2;
                    float c[3], w[3] = { 0, 0, 0 };
                    c[axis] = (float)(side ? b[axis] : a[axis]);
                    c[s] = (float)(ks ? b[s] : a[s]);
                    c[t] = (float)(kt ? b[t] : a[t]);
                    w[axis] = side ? 1.f : -1.f;
                    p.insert(p.end(), c, c + 3);
                    n.insert(n.end(), w, w + 3);
                    u.insert(u.end(), { ks ? 1.f : 0.f, kt ? 0.f : 1.f });
                }
                for (int k : { 0, 1, 2, 0, 2, 3 }) ix.push_back((uint16_t)(at + (side ? k : (k ? 4 - k : 0))));
            }
        return object(p, n, u, ix, mat, root);
    }
    std::string file() const {
        nlohmann::json o = j;
        std::string b = bin;
        while (b.size() & 3) b += '\0';
        o["buffers"] = nlohmann::json::array({ { { "byteLength", b.size() } } });
        std::string t = o.dump();
        while (t.size() & 3) t += ' ';
        const auto u32 = [](uint32_t v) { return std::string((const char*)&v, 4); };
        return u32(0x46546c67) + u32(2) + u32((uint32_t)(28 + t.size() + b.size())) + u32((uint32_t)t.size()) + u32(0x4e4f534a) + t + u32((uint32_t)b.size()) + u32(0x004e4942) + b;
    }
};

}  // namespace glb
