#pragma once
// A dragon made of figures, with bones and two animations ("fly", "glide"): for the tests and for the kit's example.
// No file of anybody's. glTF's axes: y up, it faces z. About 7 m from nose to tail and 7 m across its wings.
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>

#include "tools/test/glb_maker.hpp"

namespace glb {

struct Dragon {
    Maker m;
    std::vector<int> bone;                         // the nodes: six of its spine, then two of each wing
    std::vector<std::array<float, 3>> at;          // where each is while it stands
    static constexpr int kSpine = 6;

    struct Shape { std::vector<float> p, n, u, w; std::vector<uint8_t> j; std::vector<uint16_t> ix; };
    static void corner(Shape* s, double x, double y, double z, double u, double v, int j0, int j1, double w1) {
        s->p.insert(s->p.end(), { (float)x, (float)y, (float)z });
        s->u.insert(s->u.end(), { (float)u, (float)v });
        s->j.insert(s->j.end(), { (uint8_t)j0, (uint8_t)j1, 0, 0 });
        s->w.insert(s->w.end(), { (float)(1 - w1), (float)w1, 0, 0 });
    }
    static void smooth(Shape* s) {
        s->n.assign(s->p.size(), 0);
        for (size_t i = 0; i < s->ix.size(); i += 3) {
            const float *a = &s->p[3 * s->ix[i]], *b = &s->p[3 * s->ix[i + 1]], *c = &s->p[3 * s->ix[i + 2]];
            const float u[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, w[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
            const float n[3] = { u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0] };
            for (int k = 0; k < 3; k++) for (int q = 0; q < 3; q++) s->n[3 * s->ix[i + (size_t)k] + (size_t)q] += n[q];
        }
        for (size_t i = 0; i < s->n.size(); i += 3) {
            const float l = std::sqrt(s->n[i] * s->n[i] + s->n[i + 1] * s->n[i + 1] + s->n[i + 2] * s->n[i + 2]);
            for (size_t q = 0; q < 3; q++) s->n[i + q] = l > 1e-9f ? s->n[i + q] / l : q == 1;
        }
    }
    void hang(const Shape& s, int mat, int skin) {
        const int n = m.object(s.p, s.n, s.u, s.ix, mat);
        auto& a = m.j["meshes"].back()["primitives"][0]["attributes"];
        a["JOINTS_0"] = m.list(s.j, 4, 5121, "VEC4");
        a["WEIGHTS_0"] = m.list(s.w, 4, 5126, "VEC4");
        if (skin >= 0) m.j["nodes"][(size_t)n]["skin"] = skin;
    }
    int node(const nlohmann::json& n) { m.j["nodes"].push_back(n); return (int)m.j["nodes"].size() - 1; }

    // moves: with its animations. scales: a picture for its skin (a .png); "": one colour.
    explicit Dragon(bool moves = true, const std::string& scales = "") {
        const int hide = m.material({ scales.empty() ? 0.05 : 1, scales.empty() ? 0.22 : 1, scales.empty() ? 0.10 : 1, 1 }, scales.empty() ? -1 : m.picture(scales));
        const int wing = m.material({ 0.45, 0.06, 0.03, 1 }, -1, nullptr, true), horn = m.material({ 0.75, 0.62, 0.35, 1 });
        // Its bones, first: the spine from the neck to the tail, a wing's two on each side of the second.
        const double z[kSpine] = { 1.6, 0.6, -0.4, -1.4, -2.4, -3.2 };
        for (int i = 0; i < kSpine; i++) {
            bone.push_back(node({ { "name", "spine" }, { "translation", { 0, i ? 0.0 : 1.5, i ? z[i] - z[i - 1] : z[0] } } }));
            at.push_back({ 0, 1.5f, (float)z[i] });
            if (i) m.j["nodes"][(size_t)bone[(size_t)i - 1]]["children"].push_back(bone[(size_t)i]);
        }
        for (int s = 1; s >= -1; s -= 2) {
            bone.push_back(node({ { "name", "arm" }, { "translation", { 0.3 * s, 0.2, 0 } } }));
            at.push_back({ 0.3f * (float)s, 1.7f, 0.6f });
            m.j["nodes"][(size_t)bone[1]]["children"].push_back(bone.back());
            bone.push_back(node({ { "name", "hand" }, { "translation", { 1.5 * s, 0, 0 } } }));
            at.push_back({ 1.8f * (float)s, 1.7f, 0.6f });
            m.j["nodes"][(size_t)bone[bone.size() - 2]]["children"].push_back(bone.back());
        }
        const int root = node({ { "name", "rig" }, { "children", { bone[0] } } });
        m.j["scenes"][0]["nodes"].push_back(root);
        std::vector<float> ibm;
        for (const auto& a : at) for (int k = 0; k < 16; k++) ibm.push_back(k % 5 == 0 ? 1.0f : k >= 12 && k < 15 ? -a[(size_t)k - 12] : 0.0f);
        m.j["skins"].push_back({ { "joints", bone }, { "inverseBindMatrices", m.list(ibm, 16, 5126, "MAT4") } });

        // The body: rings along its spine.
        Shape b;
        const int R = 26, A = 12;
        for (int i = 0; i <= R; i++) {
            const double t = (double)i / R, zz = 2.9 - 6.6 * t;
            double r = t < 0.10 ? 0.10 + 2.2 * t : t < 0.22 ? 0.32 - 1.0 * (t - 0.10) : t < 0.42 ? 0.20 + 1.6 * (t - 0.22) : 0.52 * (1 - (t - 0.42) / 0.58);
            r = std::max(0.02, r);
            int j = 0;
            while (j < kSpine - 2 && zz < z[j + 1]) j++;
            const double w = std::clamp((z[j] - zz) / (z[j] - z[j + 1]), 0.0, 1.0);
            for (int k = 0; k <= A; k++) {
                const double a = 2 * 3.14159265358979 * k / A;
                corner(&b, r * std::sin(a), 1.5 + r * 0.9 * std::cos(a) + 0.25 * std::max(0.0, 0.25 - t), zz, 4.0 * k / A, 9 * t, j, j + 1, w);
            }
        }
        for (int i = 0; i < R; i++)
            for (int k = 0; k < A; k++) {
                const uint16_t a = (uint16_t)(i * (A + 1) + k), c = (uint16_t)(a + A + 1);
                for (int q : { (int)a, a + 1, (int)c, a + 1, c + 1, (int)c }) b.ix.push_back((uint16_t)q);
            }
        smooth(&b);
        for (size_t i = 0; i < b.n.size(); i++) b.n[i] = -b.n[i];   // (wound the other way just above: turned round)
        for (size_t i = 0; i < b.ix.size(); i += 3) std::swap(b.ix[i + 1], b.ix[i + 2]);
        hang(b, hide, 0);
        // Its wings: a skin between fingers, hollowed at the back.
        for (int s = 0; s < 2; s++) {
            Shape g;
            const int U = 12, V = 5, arm = kSpine + 2 * s;
            for (int i = 0; i <= U; i++)
                for (int k = 0; k <= V; k++) {
                    const double t = (double)i / U, v = (double)k / V, x = 0.2 + 3.3 * t;
                    const double front = 1.3 + 0.7 * std::sin(t * 2.2), back = -1.1 + 1.6 * t * t + 0.35 * std::fabs(std::sin(t * 3 * 3.14159265));
                    corner(&g, s ? -x : x, 1.72 + 0.10 * std::sin(v * 3.14159265), front + (back - front) * v, t * 3, v, arm, arm + 1, std::clamp((x - 1.3) / 1.0, 0.0, 1.0));
                }
            for (int i = 0; i < U; i++)
                for (int k = 0; k < V; k++) {
                    const int a = i * (V + 1) + k, c = a + V + 1;
                    const int q[6] = { a, c, a + 1, a + 1, c, c + 1 };
                    for (int e = 0; e < 6; e++) g.ix.push_back((uint16_t)(s ? q[e < 3 ? 2 - e : 8 - e] : q[e]));
                }
            smooth(&g);
            hang(g, wing, 0);
        }
        // Horns: on the first bone, as an object of their own.
        for (int s = -1; s <= 1; s += 2) {
            const double a[3] = { s * 0.16 - 0.04, 0.32, 0.55 }, c[3] = { s * 0.16 + 0.04, 0.42, 1.0 };
            const int n = m.box(a, c, horn, false);
            m.j["nodes"][(size_t)bone[0]]["children"].push_back(n);
        }
        if (!moves) return;
        // Beating its wings, and gliding.
        for (int clip = 0; clip < 2; clip++) {
            const double secs = clip ? 3.0 : 1.2, beat = clip ? 6 : 38, wave = clip ? 4 : 9;
            const int N = 13;
            std::vector<float> t;
            for (int i = 0; i < N; i++) t.push_back((float)(secs * i / (N - 1)));
            const int in = m.list(t, 1, 5126, "SCALAR");
            nlohmann::json a = { { "name", clip ? "glide" : "fly" } };
            const auto turn = [&](int node, const std::function<double(double)>& deg, int axis) {
                std::vector<float> q;
                for (int i = 0; i < N; i++) {
                    const double h = deg(2 * 3.14159265358979 * i / (N - 1)) * 3.14159265358979 / 360;
                    float o[4] = { 0, 0, 0, (float)std::cos(h) };
                    o[axis] = (float)std::sin(h);
                    q.insert(q.end(), o, o + 4);
                }
                a["samplers"].push_back({ { "input", in }, { "output", m.list(q, 4, 5126, "VEC4") }, { "interpolation", "LINEAR" } });
                a["channels"].push_back({ { "sampler", a["samplers"].size() - 1 }, { "target", { { "node", node }, { "path", "rotation" } } } });
            };
            for (int i = 1; i < kSpine; i++) turn(bone[(size_t)i], [&](double p) { return wave * std::sin(p - 0.9 * i); }, 0);
            for (int s = 0; s < 2; s++) {
                const double side = s ? -1 : 1;
                turn(bone[(size_t)(kSpine + 2 * s)], [&](double p) { return side * (beat * std::sin(p) + 6); }, 2);
                turn(bone[(size_t)(kSpine + 2 * s + 1)], [&](double p) { return side * beat * 0.8 * std::sin(p - 0.9); }, 2);
            }
            std::vector<float> up;
            for (int i = 0; i < N; i++) up.insert(up.end(), { 0, (float)(1.5 - (clip ? 0.04 : 0.22) * std::sin(2 * 3.14159265358979 * i / (N - 1) - 0.4)), 1.6f });
            a["samplers"].push_back({ { "input", in }, { "output", m.list(up, 3, 5126, "VEC3") } });
            a["channels"].push_back({ { "sampler", a["samplers"].size() - 1 }, { "target", { { "node", bone[0] }, { "path", "translation" } } } });
            m.j["animations"].push_back(a);
        }
    }
    std::string file() const { return m.file(); }
};

}  // namespace glb
