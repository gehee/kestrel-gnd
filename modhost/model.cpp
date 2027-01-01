#include "modhost/model.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <unordered_map>

#include "nlohmann/json.hpp"

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_MAX_DIMENSIONS 4096
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "stb/stb_image.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace modhost {

using armod::wire::Vertex;
using nlohmann::json;
namespace wire = armod::wire;

namespace {

bool fail(std::string* why, const std::string& s) { if (why) *why = s; return false; }

int side_for(int n) {                                  // the power of two nearest under or at it
    int s = 1;
    while (s * 2 <= n && s * 2 <= wire::kMostSide) s *= 2;
    return s;
}

// ---- a 4 x 4 matrix, by columns, as glTF has it

using Mat = std::array<double, 16>;
Mat unit() { return { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 }; }
Mat times(const Mat& a, const Mat& b) {
    Mat o{};
    for (int c = 0; c < 4; c++)
        for (int r = 0; r < 4; r++)
            for (int k = 0; k < 4; k++) o[c * 4 + r] += a[k * 4 + r] * b[c * 4 + k];
    return o;
}

struct Glb {
    Glb(const json& js, const uint8_t* b, size_t n, Model* o, std::string* w) : j(js), bin(b), bin_n(n), out(o), why(w) {}
    const json& j;
    const uint8_t* bin;
    size_t bin_n;
    Model* out;
    std::string* why;
    std::map<int, int> image_of;                       // a texture of the file: the number of its picture here
    std::map<int, Part> part_of;                       // by material (-1: none)
    size_t triangles = 0, nodes = 0;
    bool moves = false, second_uv = false, keys = false;


    bool no(const std::string& s) { return fail(why, s); }

    static const json* get(const json& o, const char* k) {
        if (!o.is_object()) return nullptr;
        const auto it = o.find(k);
        return it == o.end() ? nullptr : &*it;
    }
    static const json* at(const json& root, const char* list, long long i) {
        const json* a = get(root, list);
        return a && a->is_array() && i >= 0 && (size_t)i < a->size() ? &(*a)[(size_t)i] : nullptr;
    }
    static long long whole(const json& o, const char* k, long long def) {
        const json* v = get(o, k);
        if (!v || !v->is_number()) return def;
        const double d = v->get<double>();
        return d >= -1 && d <= 4e9 ? (long long)d : -1;
    }
    static double num(const json& o, const char* k, double def) {
        const json* v = get(o, k);
        return v && v->is_number() && std::isfinite(v->get<double>()) ? v->get<double>() : def;
    }
    static bool nums(const json& o, const char* k, int n, double* to) {
        const json* v = get(o, k);
        if (!v || !v->is_array() || v->size() != (size_t)n) return false;
        for (int i = 0; i < n; i++) {
            if (!(*v)[(size_t)i].is_number()) return false;
            const double d = (*v)[(size_t)i].get<double>();
            if (!std::isfinite(d)) return false;
            to[i] = d;
        }
        return true;
    }
    static bool flag(const json& o, const char* k) { const json* v = get(o, k); return v && v->is_boolean() && v->get<bool>(); }
    static std::string text(const json& o, const char* k) { const json* v = get(o, k); return v && v->is_string() ? v->get<std::string>() : std::string(); }

    bool view(long long i, const uint8_t** p, size_t* n, size_t* stride) {
        const json* v = at(j, "bufferViews", i);
        if (!v) return no("it names a piece of data that is not there");
        if (whole(*v, "buffer", 0) != 0) return no("its data is in another file: export it as one .glb");
        const json* ex = get(*v, "extensions");
        if (ex && ex->is_object() && !ex->empty()) return no("its data is compressed: export it without compression");
        const long long off = whole(*v, "byteOffset", 0), len = whole(*v, "byteLength", -1), st = whole(*v, "byteStride", 0);
        if (off < 0 || len < 0 || st < 0 || st > 252 || (size_t)off > bin_n || (size_t)len > bin_n - (size_t)off) return no("a piece of its data lies outside of the file");
        *p = bin + off;
        *n = (size_t)len;
        *stride = (size_t)st;
        return true;
    }

    struct Reader {                                    // one list of figures in the file, looked at within its bounds only
        const uint8_t* p = nullptr;
        size_t n = 0, stride = 0;
        int type = 0, comps = 0;
        bool normal = false;
        double get(size_t i, int c) const {
            const uint8_t* q = p + i * stride;
            switch (type) {
            case 5120: { const double v = (int8_t)q[c]; return normal ? std::max(-1.0, v / 127) : v; }
            case 5121: { const double v = q[c]; return normal ? v / 255 : v; }
            case 5122: { int16_t v; std::memcpy(&v, q + 2 * c, 2); return normal ? std::max(-1.0, v / 32767.0) : v; }
            case 5123: { uint16_t v; std::memcpy(&v, q + 2 * c, 2); return normal ? v / 65535.0 : v; }
            case 5125: { uint32_t v; std::memcpy(&v, q + 4 * c, 4); return v; }
            default: { float v; std::memcpy(&v, q + 4 * c, 4); return v; }
            }
        }
    };
    bool list(long long i, Reader* r) {
        const json* a = at(j, "accessors", i);
        if (!a) return no("it names a list of figures that is not there");
        if (get(*a, "sparse")) return no("it has \"sparse\" data, which is not read: export it without shape keys");
        const std::string kind = text(*a, "type");
        r->comps = kind == "SCALAR" ? 1 : kind == "VEC2" ? 2 : kind == "VEC3" ? 3 : kind == "VEC4" ? 4 : kind == "MAT4" ? 16 : 0;
        r->type = (int)whole(*a, "componentType", 0);
        const size_t one = r->type == 5120 || r->type == 5121 ? 1 : r->type == 5122 || r->type == 5123 ? 2 : r->type == 5125 || r->type == 5126 ? 4 : 0;
        if (!r->comps || !one) return no("a list of figures in it is of a kind that is not read");
        r->normal = flag(*a, "normalized");
        const long long n = whole(*a, "count", -1), off = whole(*a, "byteOffset", 0);
        if (n < 0 || n > 4000000 || off < 0) return no("a list of figures in it has no length");
        size_t len = 0;
        if (get(*a, "bufferView") == nullptr) return no("a list of figures in it has no data");
        if (!view(whole(*a, "bufferView", -1), &r->p, &len, &r->stride)) return false;
        const size_t item = one * (size_t)r->comps;
        if (!r->stride) r->stride = item;
        r->n = (size_t)n;
        if (r->stride < item || (size_t)off > len || (r->n && (len - (size_t)off < item || (len - (size_t)off - item) / r->stride < r->n - 1)))
            return no("a list of figures in it is longer than its data");
        r->p += off;
        return true;
    }

    // Its objects, those above one before it; and the shapes that hang on them.
    struct Node { long long i; int above; double t[3], q[4], s[3]; bool fixed; Mat own, all; bool turns, moved = false; };   // (moved: by a curve of its own; turns: by that or one above it)
    std::vector<Node> node_;
    std::map<long long, int> node_at;
    struct Hung { const json* mesh; int node; long long skin; int hull; };   // hull: from 0, of out->hull; -1: it is drawn
    std::vector<Hung> hung;
    // What a corner of a model that moves hangs on: an object, and where the corner is as that object sees it.
    struct Joint { int node; Mat from; };              // node -1: it never moves
    std::vector<Joint> joint;
    std::map<std::pair<long long, int>, int> joint_at; // (a skin and which of its bones; -1: an object by itself)
    struct Bones { bool ok = false; std::vector<int> node; std::vector<Mat> from; };
    std::map<long long, Bones> bones_of;
    struct Curve { int node, path; bool step, cubic; Reader t, v; };
    struct Play { std::string name; double from = 0, to = 0; std::vector<Curve> curve; };
    std::vector<Play> play;

    int picture(long long texture) {                   // -1: none (noted)
        const auto had = image_of.find((int)texture);
        if (had != image_of.end()) return had->second;
        int mine = -1;
        const json* t = at(j, "textures", texture);
        const json* im = t ? at(j, "images", whole(*t, "source", -1)) : nullptr;
        const uint8_t* p = nullptr;
        size_t n = 0, stride = 0;
        std::string bad;
        std::string* const keep = why;
        why = &bad;
        Image got;
        if (!im || !get(*im, "bufferView")) bad = "it is not in the file: export it as one .glb with its pictures in it";
        else if (view(whole(*im, "bufferView", -1), &p, &n, &stride) && read_image(p, n, &got, &bad)) {
            // (the same picture behind two textures is kept once)
            for (const auto& o : image_of) {
                const json* ot = at(j, "textures", o.first);
                if (o.second >= 0 && ot && whole(*ot, "source", -1) == whole(*t, "source", -2)) mine = o.second;
            }
            if (mine < 0) { mine = (int)out->image.size(); out->image.push_back(std::move(got)); }
        }
        why = keep;
        if (mine < 0) out->notes.push_back("one of its pictures is left out: " + (bad.empty() ? "it cannot be read" : bad));
        image_of[(int)texture] = mine;
        return mine;
    }

    static double srgb(double x) { x = std::clamp(x, 0.0, 1.0); return x <= 0.0031308 ? 12.92 * x : 1.055 * std::pow(x, 1 / 2.4) - 0.055; }

    struct Look { double c[4] = { 1, 1, 1, 1 }; };
    std::map<int, Look> look_of;
    Part& part(int material, Look* look) {
        const auto it = part_of.find(material);
        if (it != part_of.end()) { *look = look_of[material]; return it->second; }
        Part p;
        Look l;
        if (const json* m = at(j, "materials", material)) {
            double e[3] = { 0, 0, 0 };
            if (const json* pbr = get(*m, "pbrMetallicRoughness")) {
                nums(*pbr, "baseColorFactor", 4, l.c);
                if (const json* t = get(*pbr, "baseColorTexture")) {
                    if (whole(*t, "texCoord", 0) != 0) second_uv = true;
                    else p.image = picture(whole(*t, "index", -1));
                }
            }
            const std::string mode = text(*m, "alphaMode");
            if (mode == "BLEND") p.flags |= wire::kBlend;
            else if (mode == "MASK") p.flags |= wire::kMask;
            else l.c[3] = 1;
            if (flag(*m, "doubleSided")) p.flags |= wire::kBothSides;
            const json* ex = get(*m, "extensions");
            if (ex && get(*ex, "KHR_materials_unlit")) p.flags |= wire::kUnlit;
            if (nums(*m, "emissiveFactor", 3, e) && e[0] + e[1] + e[2] > 0.02 && !get(*m, "emissiveTexture")) {   // it shines
                p.flags |= wire::kUnlit;
                for (int i = 0; i < 3; i++) l.c[i] = std::min(1.0, l.c[i] + e[i]);
            }
        }
        for (int i = 0; i < 3; i++) l.c[i] = srgb(l.c[i]);
        l.c[3] = std::clamp(l.c[3], 0.0, 1.0);
        look_of[material] = l;
        *look = l;
        return part_of[material] = std::move(p);
    }

    static bool even(const Mat& m, double* cof, double* sign) {   // its cofactors, and whether it mirrors
        const double a = m[0], b = m[4], c = m[8], d = m[1], e = m[5], f = m[9], g = m[2], h = m[6], i = m[10];
        const double o[9] = { e * i - f * h, f * g - d * i, d * h - e * g, c * h - b * i, a * i - c * g, b * g - a * h, b * f - c * e, c * d - a * f, a * e - b * d };
        std::copy(o, o + 9, cof);
        *sign = a * o[0] + b * o[1] + c * o[2] < 0 ? -1 : 1;
        return true;
    }
    // The bones of a skin, in the order its corners name them.
    const Bones& bones(long long i) {
        Bones& b = bones_of[i];
        if (b.ok || !bad_skin.empty()) return b;
        const json* s = at(j, "skins", i);
        const json* js = s ? get(*s, "joints") : nullptr;
        if (!js || !js->is_array() || js->size() > 1000) { bad_skin = "its bones cannot be read"; return b; }
        Reader ib;
        const bool has = get(*s, "inverseBindMatrices");
        if (has && (!list(whole(*s, "inverseBindMatrices", -1), &ib) || ib.comps != 16 || ib.type != 5126 || ib.n < js->size())) { bad_skin = "its bones cannot be read"; return b; }
        for (size_t k = 0; k < js->size(); k++) {
            const double d = (*js)[k].is_number() ? (*js)[k].get<double>() : -1;
            const auto n = node_at.find(d >= 0 && d < 1e6 ? (long long)d : -1);
            if (n == node_at.end()) { bad_skin = "a bone of it is not in the scene"; return b; }
            Mat m = unit();
            if (has) for (int c = 0; c < 16; c++) m[(size_t)c] = ib.get(k, c);
            for (double c : m) if (!std::isfinite(c)) { bad_skin = "its bones cannot be read"; return b; }
            b.node.push_back(n->second);
            b.from.push_back(m);
        }
        b.ok = true;
        return b;
    }
    std::string bad_skin;
    int joint_of(long long skin, int k, int node, const Mat& from) {   // its number
        const auto key = std::make_pair(skin, skin < 0 ? node : k);
        const auto it = joint_at.find(key);
        if (it != joint_at.end()) return it->second;
        joint.push_back({ node, from });
        return joint_at[key] = (int)joint.size() - 1;
    }

    // One of those: its corners as they stand in the file.
    size_t hull_triangles = 0;
    bool solid(const json& pr, const Hung& on) {
        const Mat& m = node_[(size_t)on.node].all;
        const json* at_ = get(pr, "attributes");
        if (whole(pr, "mode", 4) != 4 || !at_ || !get(*at_, "POSITION")) return no("an object named gate_ or hit_ is not made of triangles");
        const json* ex = get(pr, "extensions");
        if (ex && (get(*ex, "KHR_draco_mesh_compression") || get(*ex, "EXT_meshopt_compression"))) return no("its shapes are compressed (Draco): export it without compression");
        Reader pos, idx;
        const bool has_i = get(pr, "indices");
        if (!list(whole(*at_, "POSITION", -1), &pos)) return false;
        if (pos.comps != 3 || pos.type != 5126) return no("its corners are not plain figures (export it without quantization)");
        if (has_i && (!list(whole(pr, "indices", -1), &idx) || idx.comps != 1 || idx.type == 5126)) return no("its list of triangles cannot be read");
        const size_t n = (has_i ? idx.n : pos.n) / 3 * 3;
        hull_triangles += n / 3;
        if (hull_triangles > kMostHullTriangles) return no("what is named gate_ or hit_ has over " + std::to_string(kMostHullTriangles) + " triangles: a few flat sides do");
        std::vector<float>& to = out->hull[(size_t)on.hull].corner;
        for (size_t i = 0; i < n; i++) {
            const size_t k = has_i ? (size_t)idx.get(i, 0) : i;
            if (k >= pos.n) return no("a triangle in it has a corner that is not there");
            const double x = pos.get(k, 0), y = pos.get(k, 1), z = pos.get(k, 2);
            const double w[3] = { m[0] * x + m[4] * y + m[8] * z + m[12], m[1] * x + m[5] * y + m[9] * z + m[13], m[2] * x + m[6] * y + m[10] * z + m[14] };
            for (double q : { w[2], -w[0], -w[1] }) {  // (as a corner that is drawn)
                if (!(std::fabs(q) < 1e5)) return no("a corner of it is no place (or farther than 100 km away)");
                to.push_back((float)q);
            }
        }
        return true;
    }

    wire::Skin skin_now{};
    Part::At rest_now{};
    bool shape(const json& pr, const Hung& on) {
        const Mat m = node_[(size_t)on.node].all;
        const long long mode = whole(pr, "mode", 4);
        if (mode < 4 || mode > 6) return true;         // (points and lines are not drawn)
        const json* ex = get(pr, "extensions");
        if (ex && (get(*ex, "KHR_draco_mesh_compression") || get(*ex, "EXT_meshopt_compression"))) return no("its shapes are compressed (Draco): export it without compression");
        const json* at_ = get(pr, "attributes");
        if (!at_ || !get(*at_, "POSITION")) return true;
        if (get(pr, "targets")) keys = true;
        Reader pos, nor, uv, col, idx, jo, we;
        if (!list(whole(*at_, "POSITION", -1), &pos)) return false;
        if (pos.comps != 3 || pos.type != 5126) return no("its corners are not plain figures (export it without quantization)");
        const bool has_n = get(*at_, "NORMAL"), has_uv = get(*at_, "TEXCOORD_0"), has_c = get(*at_, "COLOR_0"), has_i = get(pr, "indices");
        if (has_n && (!list(whole(*at_, "NORMAL", -1), &nor) || nor.comps != 3 || nor.n < pos.n)) return no("the ways its corners face are not one for each corner");
        if (has_uv && (!list(whole(*at_, "TEXCOORD_0", -1), &uv) || uv.comps != 2 || uv.n < pos.n)) return no("its places in the picture are not one for each corner");
        if (has_c && (!list(whole(*at_, "COLOR_0", -1), &col) || col.comps < 3 || col.comps > 4 || col.n < pos.n)) return no("its colours are not one for each corner");
        if (has_i && (!list(whole(pr, "indices", -1), &idx) || idx.comps != 1 || idx.type == 5126)) return no("its list of triangles cannot be read");
        // On bones, with an animation: its corners stay as they are, and the bones' places go with them. With none: put
        // where the bones have them. On an object that moves: as a bone of its own.
        const bool boned = on.skin >= 0 && get(*at_, "JOINTS_0") && get(*at_, "WEIGHTS_0");
        const Bones* bo = nullptr;
        if (boned) {
            bo = &bones(on.skin);
            if (!bo->ok) return no(bad_skin);
            if (!list(whole(*at_, "JOINTS_0", -1), &jo) || !list(whole(*at_, "WEIGHTS_0", -1), &we) || jo.comps != 4 || we.comps != 4 || jo.n < pos.n || we.n < pos.n || (jo.type != 5121 && jo.type != 5123))
                return no("what its corners hang on is not there for each of them");
        }
        const size_t n = has_i ? idx.n : pos.n;
        const size_t tris = mode == 4 ? n / 3 : n < 3 ? 0 : n - 2;
        triangles += tris;
        if (triangles > kMostTriangles) return no("it has over " + std::to_string(kMostTriangles) + " triangles: make it simpler (in Blender: Decimate)");
        Look look;
        Part& to = part((int)whole(pr, "material", -1), &look);
        // The way corners go: the matrix. The way they face: its cofactors, which are right for one that is not even too.
        double cof0[9], sign = 1;
        even(m, cof0, &sign);
        if (boned && !bo->node.empty()) { double c[9]; even(times(node_[(size_t)bo->node[0]].all, bo->from[0]), c, &sign); }
        const bool turns = node_[(size_t)on.node].turns;
        // Which of its joints a corner hangs on, the heaviest four and no more.
        // (an object that is moved from above hangs on that one: many of them are one joint)
        int mover = on.node;
        Mat under = unit();
        if (turns) while (!node_[(size_t)mover].moved) { under = times(node_[(size_t)mover].own, under); mover = node_[(size_t)mover].above; }
        const auto hangs = [&](size_t k, int* which, double* w) {
            double all = 0;
            int n4 = 0;
            for (int q = 0; q < 4; q++) {
                const double x = we.get(k, q), b = jo.get(k, q);
                if (!(x > 0) || !std::isfinite(x)) continue;
                if (b >= (double)bo->node.size()) return -1;
                which[n4] = (int)b;
                w[n4++] = x;
                all += x;
            }
            if (!n4) { which[0] = 0; w[0] = 1; return bo->node.empty() ? -1 : 1; }
            for (int q = 0; q < n4; q++) w[q] /= all;
            return n4;
        };
        bool lost = false;
        const auto matrix = [&](size_t k) {            // where this corner stands
            if (!boned) return m;
            int which[4];
            double w[4];
            const int c = hangs(k, which, w);
            if (c < 0) { lost = true; return m; }
            Mat o{};
            for (int q = 0; q < c; q++) {
                const Mat x = times(node_[(size_t)bo->node[(size_t)which[q]]].all, bo->from[(size_t)which[q]]);
                for (size_t z = 0; z < 16; z++) o[z] += w[q] * x[z];
            }
            return o;
        };
        bool bad = false;
        const auto corner = [&](size_t k) {
            Vertex v{};
            const double x = pos.get(k, 0), y = pos.get(k, 1), z = pos.get(k, 2);
            const Mat stands = matrix(k);
            const auto put = [&](const Mat& t, float* o) {
                const double w[3] = { t[0] * x + t[4] * y + t[8] * z + t[12], t[1] * x + t[5] * y + t[9] * z + t[13], t[2] * x + t[6] * y + t[10] * z + t[14] };
                // glTF: y up, and it faces z. Here: x the way it faces, y to its right, z down.
                o[0] = (float)w[2]; o[1] = (float)-w[0]; o[2] = (float)-w[1];
            };
            Part::At rest;
            put(stands, rest.p);
            for (float q : rest.p) bad = bad || !(std::fabs(q) < 1e5f);
            double cof[9], s_ = 1;
            if (!moves) { put(stands, v.p); even(stands, cof, &s_); }
            else {
                wire::Skin hang{};
                Mat from = unit();                     // (it moves with its joints from here)
                if (boned) {
                    int which[4], left = 255;
                    double w[4];
                    const int c = hangs(k, which, w);
                    if (c < 0) lost = true;
                    for (int q = 0; q < c; q++) {
                        const int a = q == c - 1 ? left : std::min(left, (int)std::lround(w[q] * 255));
                        left -= a;
                        const int jn = joint_of(on.skin, which[q], bo->node[(size_t)which[q]], bo->from[(size_t)which[q]]);
                        if (jn > 255) { lost = true; break; }
                        hang.j[q] = (uint8_t)jn;
                        hang.w[q] = (uint8_t)a;
                    }
                } else {
                    from = turns ? under : m;
                    const int jn = joint_of(-1, 0, turns ? mover : -1, unit());
                    if (jn > 255) lost = true;
                    hang.j[0] = (uint8_t)std::min(255, jn);
                    hang.w[0] = 255;
                }
                put(from, v.p);
                even(from, cof, &s_);
                for (float q : v.p) bad = bad || !(std::fabs(q) < 1e5f);
                skin_now = hang;
            }
            rest_now = rest;
            if (has_n) {
                const double nx = nor.get(k, 0), ny = nor.get(k, 1), nz = nor.get(k, 2);
                double o[3] = { cof[0] * nx + cof[1] * ny + cof[2] * nz, cof[3] * nx + cof[4] * ny + cof[5] * nz, cof[6] * nx + cof[7] * ny + cof[8] * nz };
                const double l = std::sqrt(o[0] * o[0] + o[1] * o[1] + o[2] * o[2]) * s_;
                if (std::isfinite(l) && std::fabs(l) > 1e-12) {
                    const double t[3] = { o[2] / l, -o[0] / l, -o[1] / l };
                    for (int q = 0; q < 3; q++) v.n[q] = (int8_t)std::lround(std::clamp(t[q], -1.0, 1.0) * 127);
                }
            }
            if (has_uv) {
                v.uv[0] = (float)uv.get(k, 0); v.uv[1] = (float)uv.get(k, 1);
                for (float& q : v.uv) if (!(std::fabs(q) < 1e4f)) q = 0;
            }
            for (int q = 0; q < 4; q++) {
                double s = look.c[q];
                if (has_c && q < col.comps) { const double t = col.get(k, q); s *= q < 3 ? srgb(std::isfinite(t) ? t : 1) : std::clamp(std::isfinite(t) ? t : 1, 0.0, 1.0); }
                v.c[q] = (uint8_t)std::lround(std::clamp(s, 0.0, 1.0) * 255);
            }
            return v;
        };
        const auto add = [&](const Vertex& v) {
            to.v.push_back(v);
            if (moves) { to.skin.push_back(skin_now); to.rest.push_back(rest_now); }
        };
        const auto pick = [&](size_t k) { return has_i ? (size_t)idx.get(k, 0) : k; };
        std::unordered_map<size_t, uint32_t> have;
        for (size_t t = 0; t < tris; t++) {
            size_t k[3] = { mode == 4 ? 3 * t : mode == 5 ? t : 0, mode == 4 ? 3 * t + 1 : t + 1, mode == 4 ? 3 * t + 2 : t + 2 };
            if (mode == 5 && (t & 1)) std::swap(k[0], k[1]);
            for (size_t& q : k) { q = pick(q); if (q >= pos.n) return no("a triangle in it has a corner that is not there"); }
            if (k[0] == k[1] || k[1] == k[2] || k[0] == k[2]) continue;
            if (sign < 0) std::swap(k[1], k[2]);       // (a mirrored part)
            if (has_n) {
                for (size_t q : k) {
                    const auto it = have.find(q);
                    if (it != have.end()) { to.index.push_back(it->second); continue; }
                    const uint32_t at_i = (uint32_t)to.v.size();
                    have[q] = at_i;
                    add(corner(q));
                    to.index.push_back(at_i);
                }
            } else {                                   // no way it faces: each triangle flat
                Vertex v[3];
                wire::Skin sk[3];
                Part::At re[3];
                for (int q = 0; q < 3; q++) { v[q] = corner(k[q]); sk[q] = skin_now; re[q] = rest_now; }
                double u[3], w[3];
                for (int q = 0; q < 3; q++) { u[q] = v[1].p[q] - v[0].p[q]; w[q] = v[2].p[q] - v[0].p[q]; }
                const double o[3] = { u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0] };
                // (kept with its joints, whose matrices mirror it back)
                const double l = std::sqrt(o[0] * o[0] + o[1] * o[1] + o[2] * o[2]) * (moves ? sign : 1);
                for (int c = 0; c < 3; c++) {
                    if (std::fabs(l) > 1e-12 && std::isfinite(l)) for (int s = 0; s < 3; s++) v[c].n[s] = (int8_t)std::lround(o[s] / l * 127);
                    to.index.push_back((uint32_t)to.v.size());
                    skin_now = sk[c];
                    rest_now = re[c];
                    add(v[c]);
                }
            }
        }
        if (lost) return no("a corner of it hangs on a bone that is not there");
        if (bad) return no("a corner of it is no place (or farther than 100 km away)");
        return true;
    }

    static Mat put_together(const double* t, const double* q, const double* s) {
        const double x = q[0], y = q[1], z = q[2], w = q[3];
        return { (1 - 2 * (y * y + z * z)) * s[0], 2 * (x * y + z * w) * s[0], 2 * (x * z - y * w) * s[0], 0,
                 2 * (x * y - z * w) * s[1], (1 - 2 * (x * x + z * z)) * s[1], 2 * (y * z + x * w) * s[1], 0,
                 2 * (x * z + y * w) * s[2], 2 * (y * z - x * w) * s[2], (1 - 2 * (x * x + y * y)) * s[2], 0, t[0], t[1], t[2], 1 };
    }
    static void level_out(double* q) {
        const double l = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
        if (l > 1e-9 && std::isfinite(l)) for (int c = 0; c < 4; c++) q[c] /= l;
        else { q[0] = q[1] = q[2] = 0; q[3] = 1; }
    }
    bool node(long long i, int above, int deep) {
        const json* n = at(j, "nodes", i);
        if (!n) return no("it names an object that is not there");
        if (deep > 64 || ++nodes > 10000 || node_at.count(i)) return no("its objects hang on one another without end");
        Node o{ i, above, { 0, 0, 0 }, { 0, 0, 0, 1 }, { 1, 1, 1 }, false, unit(), unit(), false };
        double v[16];
        if (nums(*n, "matrix", 16, v)) { std::copy(v, v + 16, o.own.begin()); o.fixed = true; }
        else {
            nums(*n, "translation", 3, o.t);
            nums(*n, "rotation", 4, o.q);
            nums(*n, "scale", 3, o.s);
            level_out(o.q);
            o.own = put_together(o.t, o.q, o.s);
        }
        o.all = above < 0 ? o.own : times(node_[(size_t)above].all, o.own);
        for (double c : o.all) if (!std::isfinite(c)) return no("an object in it is nowhere");
        const int me = (int)node_.size();
        node_.push_back(o);
        node_at[i] = me;
        if (get(*n, "mesh")) {
            const json* me_ = at(j, "meshes", whole(*n, "mesh", -1));
            const json* ps = me_ ? get(*me_, "primitives") : nullptr;
            if (!ps || !ps->is_array()) return no("it names a shape that is not there");
            int hull = -1;
            const std::string named = text(*n, "name");
            for (const char* w : { "gate_", "hit_" }) {
                if (named.compare(0, std::strlen(w), w)) continue;
                std::string own = named.substr(std::strlen(w), 40);
                const size_t dot = own.rfind('.');     // (Blender's "gate_ring.001": the same name again)
                if (dot != std::string::npos && dot + 4 == own.size() && own.find_first_not_of("0123456789", dot + 1) == std::string::npos) own.resize(dot);
                for (char& c : own) if ((unsigned char)c < 32) c = '_';
                if (out->hull.size() >= kMostHulls) return no("over " + std::to_string(kMostHulls) + " objects named gate_ or hit_");
                hull = (int)out->hull.size();
                out->hull.push_back({ own, w[0] == 'g', {} });
            }
            hung.push_back({ ps, me, get(*n, "skin") ? whole(*n, "skin", -1) : -1, hull });
        }
        if (const json* kids = get(*n, "children"))
            if (kids->is_array())
                for (const json& k : *kids) {
                    if (!k.is_number()) return no("it names an object that is not there");
                    const double d = k.get<double>();
                    if (!node(d >= 0 && d < 1e6 ? (long long)d : -1, me, deep + 1)) return false;
                }
        return true;
    }

    // ---- what moves

    bool animations() {
        const json* all = get(j, "animations");
        if (!all || !all->is_array()) return true;
        for (const json& a : *all) {
            Play p;
            p.name = text(a, "name").substr(0, 40);
            if (p.name.empty()) p.name = "clip " + std::to_string(play.size() + 1);
            p.from = 1e18;
            const json* cs = get(a, "channels");
            if (cs && cs->is_array())
                for (const json& c : *cs) {
                    const json* to = get(c, "target");
                    const json* sm = at(a, "samplers", whole(c, "sampler", -1));
                    if (!to || !sm) return no("an animation in it cannot be read");
                    const std::string path = text(*to, "path"), how = text(*sm, "interpolation");
                    if (path == "weights") { keys = true; continue; }
                    const auto n = node_at.find(whole(*to, "node", -1));
                    if (n == node_at.end() || node_[(size_t)n->second].fixed) continue;
                    Curve q{};
                    q.node = n->second;
                    q.path = path == "translation" ? 0 : path == "rotation" ? 1 : path == "scale" ? 2 : 3;
                    if (q.path == 3) continue;
                    q.step = how == "STEP";
                    q.cubic = how == "CUBICSPLINE";
                    if (!list(whole(*sm, "input", -1), &q.t) || !list(whole(*sm, "output", -1), &q.v)) return false;
                    if (q.t.comps != 1 || q.t.type != 5126 || q.v.comps != (q.path == 1 ? 4 : 3) || !q.t.n || q.v.n < q.t.n * (q.cubic ? 3 : 1)) return no("an animation in it cannot be read");
                    double was = -1e18;
                    for (size_t k = 0; k < q.t.n; k++) { const double t = q.t.get(k, 0); if (!(t >= was) || !(std::fabs(t) < 1e6)) return no("an animation in it goes backwards in time"); was = t; }
                    p.from = std::min(p.from, q.t.get(0, 0));
                    p.to = std::max(p.to, was);
                    p.curve.push_back(q);
                }
            if (p.curve.empty()) continue;
            if (play.size() >= (size_t)wire::kMostClips) { out->notes.push_back("it has over " + std::to_string(wire::kMostClips) + " animations: the rest are left out"); break; }
            for (const Curve& c : p.curve) node_[(size_t)c.node].turns = node_[(size_t)c.node].moved = true;
            play.push_back(std::move(p));
        }
        for (Node& n : node_) if (n.above >= 0 && node_[(size_t)n.above].turns) n.turns = true;   // (those above come first)
        moves = !play.empty();
        return true;
    }
    static void figure(const Curve& c, double t, double* o) {
        const int n = c.path == 1 ? 4 : 3;
        size_t lo = 0, hi = c.t.n - 1;
        const auto at_ = [&](size_t k, int part, double* v) { for (int q = 0; q < n; q++) { v[q] = c.v.get(c.cubic ? 3 * k + (size_t)part : k, q); if (!std::isfinite(v[q])) v[q] = 0; } };
        if (t <= c.t.get(0, 0)) at_(0, 1, o);
        else if (t >= c.t.get(hi, 0)) at_(hi, 1, o);
        else {
            while (hi - lo > 1) { const size_t mid = (lo + hi) / 2; (c.t.get(mid, 0) <= t ? lo : hi) = mid; }
            const double t0 = c.t.get(lo, 0), dt = std::max(1e-9, c.t.get(hi, 0) - t0), u = std::clamp((t - t0) / dt, 0.0, 1.0);
            double a[4], b[4], x[4], y[4];
            at_(lo, 1, a);
            at_(hi, 1, b);
            if (c.step) std::copy(a, a + n, o);
            else if (c.cubic) {
                at_(lo, 2, x);
                at_(hi, 0, y);
                const double u2 = u * u, u3 = u2 * u;
                for (int q = 0; q < n; q++) o[q] = (2 * u3 - 3 * u2 + 1) * a[q] + (u3 - 2 * u2 + u) * dt * x[q] + (3 * u2 - 2 * u3) * b[q] + (u3 - u2) * dt * y[q];
            } else {
                double side = 1, dot = 0;
                if (n == 4) { for (int q = 0; q < 4; q++) dot += a[q] * b[q]; side = dot < 0 ? -1 : 1; dot = std::fabs(dot); }
                double wa = 1 - u, wb = u;
                if (n == 4 && dot < 0.9995) { const double g = std::acos(std::min(1.0, dot)), sn = std::sin(g); wa = std::sin(wa * g) / sn; wb = std::sin(u * g) / sn; }
                for (int q = 0; q < n; q++) o[q] = wa * a[q] + wb * side * b[q];
            }
        }
        if (n == 4) level_out(o);
    }
    void frame(const Play* p, double t) {              // every joint's place at that time, at the end of the frames
        std::vector<Mat> all(node_.size());
        std::vector<Node> now(node_);
        if (p) for (const Curve& c : p->curve) {
            Node& n = now[(size_t)c.node];
            figure(c, t, c.path == 0 ? n.t : c.path == 1 ? n.q : n.s);
        }
        for (size_t i = 0; i < now.size(); i++) {
            const Mat own = now[i].fixed ? now[i].own : put_together(now[i].t, now[i].q, now[i].s);
            all[i] = now[i].above < 0 ? own : times(all[(size_t)now[i].above], own);
        }
        for (const Joint& k : joint) {
            const Mat m = k.node < 0 ? unit() : times(all[(size_t)k.node], k.from);
            // From the file's axes to the goggles': (x, y, z) there is (z, -x, -y) here, on both sides.
            static const int from[3] = { 2, 0, 1 };
            static const double side[3] = { 1, -1, -1 };
            for (int r = 0; r < 3; r++) {
                for (int c = 0; c < 3; c++) out->frames.push_back((float)(side[r] * side[c] * m[(size_t)(from[c] * 4 + from[r])]));
                out->frames.push_back((float)(side[r] * m[(size_t)(12 + from[r])]));
            }
        }
    }
    bool bake() {
        if (joint.size() > (size_t)wire::kMostJoints) return no("it has " + std::to_string(joint.size()) + " bones and objects that move: " + std::to_string(wire::kMostJoints) + " is the most");
        out->joints = (int)joint.size();
        frame(nullptr, 0);
        int have = 1;
        for (const Play& p : play) {
            const double s = std::max(0.0, p.to - p.from);
            const int n = std::max(1, (int)std::ceil(s * wire::kFramesS)) + 1;
            if (n > wire::kMostFrames - have) { out->notes.push_back("its animations are over " + std::to_string((int)(wire::kMostFrames / wire::kFramesS)) + " s together: \"" + p.name + "\" is left out"); continue; }
            for (int i = 0; i < n; i++) frame(&p, p.from + s * i / (n - 1));
            out->clip.push_back({ p.name, (n - 1) / wire::kFramesS, { (uint32_t)have, (uint32_t)n } });
            have += n;
        }
        for (float f : out->frames) if (!(std::fabs(f) < 1e5f)) return no("an animation in it goes nowhere");
        return true;
    }

    bool all() {
        if (const json* need = get(j, "extensionsRequired"))
            if (need->is_array())
                for (const json& e : *need) {
                    const std::string s = e.is_string() ? e.get<std::string>() : "";
                    if (s == "KHR_draco_mesh_compression" || s == "EXT_meshopt_compression" || s == "KHR_mesh_quantization") return no("it is compressed (" + s + "): export it without compression");
                    if (s == "KHR_texture_basisu") return no("its pictures are in a format that is not read (" + s + "): export them as PNG or JPEG");
                    if (s != "KHR_materials_unlit") out->notes.push_back("\"" + s.substr(0, 40) + "\" is not used here: it may look different");
                }
        const json* sc = at(j, "scenes", whole(j, "scene", 0));
        const json* roots = sc ? get(*sc, "nodes") : nullptr;
        if (!roots || !roots->is_array()) return no("there is nothing in it (no scene)");
        for (const json& r : *roots) {
            const double d = r.is_number() ? r.get<double>() : -1;
            if (!node(d >= 0 && d < 1e6 ? (long long)d : -1, -1, 0)) return false;
        }
        if (!animations()) return false;
        for (const Hung& h : hung) for (const json& p : *h.mesh) if (!(h.hull < 0 ? shape(p, h) : solid(p, h))) return false;
        if (moves && !bake()) return false;
        for (auto& p : part_of) if (!p.second.index.empty()) out->level[0].push_back(std::move(p.second));
        if (out->level[0].empty()) return no("there are no triangles in it");
        if (keys) out->notes.push_back("its shape keys are not used: bones and objects that move are");
        if (second_uv) out->notes.push_back("a picture that uses the second set of places (UV map) is left out");
        return true;
    }
};

// What does not fit into one piece becomes several.
void fit(std::vector<Part>* parts) {
    std::vector<Part> all;
    for (Part& p : *parts) {
        if (p.v.size() <= wire::kMostCorners && p.index.size() <= wire::kMostIndex) { all.push_back(std::move(p)); continue; }
        Part q;
        std::unordered_map<uint32_t, uint32_t> at;
        const auto next = [&] { q = Part(); q.image = p.image; q.flags = p.flags; at.clear(); };
        next();
        for (size_t i = 0; i + 2 < p.index.size(); i += 3) {
            if (q.v.size() + 3 > wire::kMostCorners || q.index.size() + 3 > wire::kMostIndex) { all.push_back(std::move(q)); next(); }
            for (int k = 0; k < 3; k++) {
                const uint32_t o = p.index[i + k];
                const auto it = at.find(o);
                if (it == at.end()) { at[o] = (uint32_t)q.v.size(); q.index.push_back((uint32_t)q.v.size()); q.v.push_back(p.v[o]); if (!p.skin.empty()) { q.skin.push_back(p.skin[o]); q.rest.push_back(p.rest[o]); } }
                else q.index.push_back(it->second);
            }
        }
        if (!q.index.empty()) all.push_back(std::move(q));
    }
    *parts = std::move(all);
}

bool bounds(Model* m, std::string* why) {
    bool first = true;
    m->triangles = 0;
    for (const Part& p : m->level[0]) {
        m->triangles += p.index.size() / 3;
        for (size_t i = 0; i < p.v.size(); i++) {
            const float* v = p.rest.empty() ? p.v[i].p : p.rest[i].p;
            for (int k = 0; k < 3; k++) {
                m->lo[k] = first ? v[k] : std::min(m->lo[k], v[k]);
                m->hi[k] = first ? v[k] : std::max(m->hi[k], v[k]);
            }
            first = false;
        }
    }
    const float most = std::max({ m->hi[0] - m->lo[0], m->hi[1] - m->lo[1], m->hi[2] - m->lo[2] });
    return most > 1e-6f ? true : fail(why, "it has no size");
}

}  // namespace

bool read_image(const uint8_t* p, size_t n, Image* out, std::string* why) {
    if (n > (32u << 20)) return fail(why, "the picture is too large");
    int w = 0, h = 0, c = 0;
    if (!stbi_info_from_memory(p, (int)n, &w, &h, &c)) return fail(why, "it is not a PNG or JPEG that can be read");
    if (w < 1 || h < 1 || w > 4096 || h > 4096) return fail(why, "it is " + std::to_string(w) + " x " + std::to_string(h) + ": 4096 x 4096 is the most");
    stbi_uc* px = stbi_load_from_memory(p, (int)n, &w, &h, &c, 4);
    if (!px) return fail(why, "it is not a PNG or JPEG that can be read");
    const int tw = side_for(w), th = side_for(h);
    out->w = tw;
    out->h = th;
    out->rgba.resize((size_t)tw * (size_t)th * 4);
    if (tw == w && th == h) std::memcpy(out->rgba.data(), px, out->rgba.size());
    else
        for (int y = 0; y < th; y++)                   // each new one the mean of all it stands for, weighed by how much they cover
            for (int x = 0; x < tw; x++) {
                const int x0 = (int)((long long)x * w / tw), x1 = std::max(x0 + 1, (int)((long long)(x + 1) * w / tw));
                const int y0 = (int)((long long)y * h / th), y1 = std::max(y0 + 1, (int)((long long)(y + 1) * h / th));
                double s[4] = { 0, 0, 0, 0 }, plain[3] = { 0, 0, 0 };
                for (int v = y0; v < y1; v++)
                    for (int u = x0; u < x1; u++) {
                        const stbi_uc* q = px + 4 * ((size_t)v * (size_t)w + (size_t)u);
                        for (int k = 0; k < 3; k++) { s[k] += q[k] * (double)q[3]; plain[k] += q[k]; }
                        s[3] += q[3];
                    }
                const double many = (double)(x1 - x0) * (y1 - y0);
                uint8_t* o = &out->rgba[4 * ((size_t)y * (size_t)tw + (size_t)x)];
                for (int k = 0; k < 3; k++) o[k] = (uint8_t)std::lround(s[3] > 0 ? s[k] / s[3] : plain[k] / many);
                o[3] = (uint8_t)std::lround(s[3] / many);
            }
    stbi_image_free(px);
    return true;
}

bool read_glb(const uint8_t* p, size_t n, Model* out, std::string* why) {
    *out = Model();
    const auto u32 = [&](size_t at) { uint32_t v; std::memcpy(&v, p + at, 4); return v; };
    if (n < 20 || u32(0) != 0x46546c67) return fail(why, "it is not a .glb (in Blender: Export, glTF 2.0, Format: glTF Binary)");
    if (u32(4) != 2) return fail(why, "it is not a glTF 2.0 file");
    const size_t all = std::min<size_t>(n, u32(8));
    if (all < 20) return fail(why, "it is cut off");
    const size_t jn = u32(12);
    if (u32(16) != 0x4e4f534a || jn > all - 20) return fail(why, "it is cut off");
    const uint8_t* bin = nullptr;
    size_t bn = 0;
    for (size_t at = 20 + jn; at <= all && all - at >= 8;) {
        const size_t len = u32(at);
        if (len > all - at - 8) return fail(why, "it is cut off");
        if (u32(at + 4) == 0x004e4942 && !bin) { bin = p + at + 8; bn = len; }
        at += 8 + len;
        at = (at + 3) & ~(size_t)3;
    }
    const json j = json::parse(p + 20, p + 20 + jn, nullptr, false);
    if (!j.is_object()) return fail(why, "what is in it cannot be read");
    Glb g(j, bin, bn, out, why);
    if (!g.all()) return false;
    fit(&out->level[0]);
    if (out->level[0].size() > (size_t)wire::kMostParts) return fail(why, "it has " + std::to_string(out->level[0].size()) + " materials: " + std::to_string(wire::kMostParts) + " is the most");
    return bounds(out, why);
}

void card(Image&& image, Model* out) {
    *out = Model();
    const float half = image.h > 0 ? 0.5f * (float)image.w / (float)image.h : 0.5f;
    bool clear = false;
    for (size_t i = 3; i < image.rgba.size() && !clear; i += 4) clear = image.rgba[i] < 250;
    Part p;
    p.image = 0;
    p.flags = wire::kBothSides | wire::kUnlit | (clear ? wire::kBlend : 0);
    // Seen from where it faces: the picture's left is on its right hand.
    const float x[4] = { half, -half, -half, half }, z[4] = { -0.5f, -0.5f, 0.5f, 0.5f };
    for (int i = 0; i < 4; i++) {
        Vertex v{};
        v.p[1] = x[i];
        v.p[2] = z[i];
        v.n[0] = 127;
        for (uint8_t& c : v.c) c = 255;
        v.uv[0] = i == 0 || i == 3 ? 0.0f : 1.0f;
        v.uv[1] = i < 2 ? 0.0f : 1.0f;
        p.v.push_back(v);
    }
    p.index = { 0, 2, 1, 0, 3, 2 };
    out->image.push_back(std::move(image));
    out->level[0].push_back(std::move(p));
    bounds(out, nullptr);
}

namespace {
float edge(const Part& p, uint32_t a, uint32_t b) {
    const float *q = p.rest.empty() ? p.v[a].p : p.rest[a].p, *r = p.rest.empty() ? p.v[b].p : p.rest[b].p;
    const float x = q[0] - r[0], y = q[1] - r[1], z = q[2] - r[2];
    return std::sqrt(x * x + y * y + z * z);
}

// Halfway between two corners, what each hangs on counts half: the heaviest four of it.
wire::Skin between(const wire::Skin& a, const wire::Skin& b) {
    int j[8], w[8], n = 0;
    for (const wire::Skin* s : { &a, &b })
        for (int k = 0; k < 4; k++) {
            if (!s->w[k]) continue;
            int at = 0;
            while (at < n && j[at] != s->j[k]) at++;
            if (at == n) { j[n] = s->j[k]; w[n++] = 0; }
            w[at] += s->w[k];
        }
    wire::Skin o{};
    int all = 0, left = 255;
    for (int i = 0; i < std::min(n, 4); i++) {
        for (int k = i + 1; k < n; k++) if (w[k] > w[i]) { std::swap(w[k], w[i]); std::swap(j[k], j[i]); }
        all += w[i];
    }
    for (int i = 0; i < std::min(n, 4); i++) {
        const int v = i == std::min(n, 4) - 1 ? left : std::min(left, (w[i] * 255 + all / 2) / all);
        o.j[i] = (uint8_t)j[i];
        o.w[i] = (uint8_t)v;
        left -= v;
    }
    return o;
}

// An edge is halved by its own length alone, so that the triangles on both its sides do the same. False: too many.
bool cut(Part* p, float most, size_t room) {
    for (int turn = 0; turn < 12; turn++) {
        std::unordered_map<uint64_t, uint32_t> mid;
        const auto half = [&](uint32_t a, uint32_t b) {
            const uint64_t key = (uint64_t)std::min(a, b) << 32 | std::max(a, b);
            const auto it = mid.find(key);
            if (it != mid.end()) return it->second;
            const Vertex x = p->v[a], y = p->v[b];
            Vertex o{};
            for (int k = 0; k < 3; k++) o.p[k] = 0.5f * (x.p[k] + y.p[k]);
            float n[3], l = 0;
            for (int k = 0; k < 3; k++) { n[k] = (float)x.n[k] + (float)y.n[k]; l += n[k] * n[k]; }
            l = std::sqrt(l);
            for (int k = 0; k < 3; k++) o.n[k] = l > 1 ? (int8_t)std::lround(n[k] / l * 127) : x.n[k];
            for (int k = 0; k < 4; k++) o.c[k] = (uint8_t)((x.c[k] + y.c[k] + 1) / 2);
            for (int k = 0; k < 2; k++) o.uv[k] = 0.5f * (x.uv[k] + y.uv[k]);
            const uint32_t at = (uint32_t)p->v.size();
            p->v.push_back(o);
            if (!p->skin.empty()) {
                p->skin.push_back(between(p->skin[a], p->skin[b]));
                Part::At r;
                for (int k = 0; k < 3; k++) r.p[k] = 0.5f * (p->rest[a].p[k] + p->rest[b].p[k]);
                p->rest.push_back(r);
            }
            return mid[key] = at;
        };
        std::vector<uint32_t> now;
        now.reserve(p->index.size());
        bool any = false;
        for (size_t i = 0; i + 2 < p->index.size(); i += 3) {
            uint32_t c[3] = { p->index[i], p->index[i + 1], p->index[i + 2] };
            const bool l[3] = { edge(*p, c[0], c[1]) > most, edge(*p, c[1], c[2]) > most, edge(*p, c[2], c[0]) > most };
            const int n = l[0] + l[1] + l[2];
            if (!n) { now.insert(now.end(), c, c + 3); continue; }
            any = true;
            if (n == 3) {
                const uint32_t a = half(c[0], c[1]), b = half(c[1], c[2]), d = half(c[2], c[0]);
                now.insert(now.end(), { c[0], a, d, a, c[1], b, d, b, c[2], a, b, d });
                continue;
            }
            int s = 0;                                 // turned so that the first edge is a long one, and with two the third is not
            while (!(l[s] && (n == 1 || l[(s + 1) % 3]))) s++;
            const uint32_t x = c[s], y = c[(s + 1) % 3], z = c[(s + 2) % 3], a = half(x, y);
            if (n == 1) now.insert(now.end(), { x, a, z, a, y, z });
            else { const uint32_t b = half(y, z); now.insert(now.end(), { x, a, z, a, b, z, a, y, b }); }
        }
        p->index = std::move(now);
        if (p->index.size() / 3 > room) return false;
        if (!any) return true;
    }
    return true;
}
}  // namespace

void make_levels(Model* m) {
    const float side = std::max({ m->hi[0] - m->lo[0], m->hi[1] - m->lo[1], m->hi[2] - m->lo[2] });
    const float part[wire::kLevels] = { 0, 0.25f, 0.08f };
    int from = 0;
    for (int k = 1; k < wire::kLevels; k++) {
        float longest = 0;
        for (const Part& p : m->level[from])
            for (size_t i = 0; i + 2 < p.index.size(); i += 3)
                for (int e = 0; e < 3; e++) longest = std::max(longest, edge(p, p.index[i + (size_t)e], p.index[i + (size_t)((e + 1) % 3)]));
        if (longest <= part[k] * side) continue;       // (short enough as it is)
        std::vector<Part> next = m->level[from];
        size_t left = kMostTriangles;
        bool ok = true;
        for (Part& p : next) {
            ok = ok && cut(&p, part[k] * side, left);
            if (!ok) break;
            left -= p.index.size() / 3;
        }
        if (!ok) break;                                // (as fine as can be had)
        fit(&next);
        if (next.size() > (size_t)wire::kMostParts) break;
        m->level[k] = std::move(next);
        from = k;
    }
}

}  // namespace modhost
