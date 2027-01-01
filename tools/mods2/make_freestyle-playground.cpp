// What Freestyle Playground (mods2/freestyle-playground) is drawn from, made of figures: rings and lines of light, the
// box, the quad that shows a move and its animations, and moves.luau, the moves the box may ask for. The moves are those
// of the goggles' Trick Library (motion/trick_moves), so the box shows what the Trick Score reads.
//   c++ -std=c++17 -O1 -I. -Ithird_party tools/mods2/make_freestyle-playground.cpp motion/trick_moves.cpp motion/tricks.cpp -o make
//   (on a Mac: -Imodkit/compat as well)
//   ./make mods2/freestyle-playground
#include <algorithm>
#include <cstdio>

#include "motion/trick_moves.hpp"
#include "tools/test/glb_maker.hpp"

namespace {

constexpr double kPi = 3.14159265358979;
constexpr double kSide = 12, kShowM = 3;                  // the box's side here, and how far from its middle a move may go
constexpr int kHz = 30;
// A line far off is drawn thicker, or it would be thinner than a point of the picture; one very near is drawn thinner.
constexpr double kThick[] = { 0.5, 1, 1.7, 2.8 };

struct V { double x, y, z; };
V operator+(V a, V b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
V operator-(V a, V b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
V operator*(V a, double k) { return { a.x * k, a.y * k, a.z * k }; }
V cross(V a, V b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
V unit(V a) { return a * (1 / std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z)); }

struct Rgba { float r, g, b, a; };
float linear(double c) { return (float)(c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4)); }
Rgba white(double a) { return { 1, 1, 1, (float)a }; }    // (the script gives it its colour)
Rgba dark(double a) { return { linear(0.024), linear(0.125), linear(0.2), (float)a }; }

// Triangles, each corner with its colour. What comes first is drawn first.
struct Shape {
    std::vector<float> p, n, c;
    std::vector<uint16_t> ix;
    int corner(V v, Rgba k) {
        p.insert(p.end(), { (float)v.x, (float)v.y, (float)v.z });
        n.insert(n.end(), { 0, 1, 0 });
        c.insert(c.end(), { k.r, k.g, k.b, k.a });
        return (int)(p.size() / 3) - 1;
    }
    void quad(int a, int b, int d, int e) { for (int i : { a, b, d, a, d, e }) ix.push_back((uint16_t)i); }

    // A bar with three sides through these points; r: half its thickness. inside: only its far sides are seen, which
    // makes a dark one round a bright one an edge about it.
    void bar(const std::vector<V>& at, bool closed, double r, Rgba k, bool inside = false, V up = { 0, 0, 1 }) {
        const int m = (int)at.size(), first = (int)(p.size() / 3);
        for (int i = 0; i < m; i++) {
            const V way = unit(at[closed ? (i + 1) % m : std::min(i + 1, m - 1)] - at[closed ? (i + m - 1) % m : std::max(i - 1, 0)]);
            const V a = unit(cross(way, std::fabs(way.x * up.x + way.y * up.y + way.z * up.z) > 0.9 ? V{ up.y, up.z, up.x } : up)), b = cross(way, a);
            for (V o : { a, a * -0.5 + b * 0.87, a * -0.5 - b * 0.87 }) corner(at[i] + o * (1.15 * r), k);
        }
        for (int i = 0; i + (closed ? 0 : 1) < m; i++)
            for (int s = 0; s < 3; s++) {
                const int j = (i + 1) % m, a = first + 3 * i + s, b = first + 3 * i + (s + 1) % 3, d = first + 3 * j + (s + 1) % 3, e = first + 3 * j + s;
                if (inside) quad(a, e, d, b); else quad(a, b, d, e);
            }
    }
    // Light about a ring, brightest at the ring: a flat band and an upright one, so that it is seen from every side.
    void glow(double r, double half, int sides, double a) {
        for (int upright = 0; upright < 2; upright++) {
            const int first = (int)(p.size() / 3);
            for (int i = 0; i < sides; i++)
                for (int row = -1; row <= 1; row++) {
                    const double an = 2 * kPi * i / sides, q = r + (upright ? 0 : row * half);
                    corner({ q * std::cos(an), q * std::sin(an), upright ? row * half : 0 }, white(row ? 0 : a));
                }
            for (int i = 0; i < sides; i++)
                for (int row = 0; row < 2; row++) {
                    const int j = (i + 1) % sides;
                    quad(first + 3 * i + row, first + 3 * i + row + 1, first + 3 * j + row + 1, first + 3 * j + row);
                }
        }
    }
};

std::vector<V> circle(double r, int sides, V mid = { 0, 0, 0 }, V x = { 1, 0, 0 }, V y = { 0, 1, 0 }) {
    std::vector<V> v;
    for (int i = 0; i < sides; i++) v.push_back(mid + x * (r * std::cos(2 * kPi * i / sides)) + y * (r * std::sin(2 * kPi * i / sides)));
    return v;
}

int put(glb::Maker* m, const Shape& s, const char* name, bool both = false) {
    m->j["extensionsUsed"] = { "KHR_materials_unlit" };
    const int look = m->material({ 1, 1, 1, 1 }, -1, "BLEND", both);
    m->j["materials"][(size_t)look]["extensions"]["KHR_materials_unlit"] = nlohmann::json::object();
    const int node = m->object(s.p, s.n, {}, s.ix, look);
    m->j["nodes"][(size_t)node]["name"] = name;
    m->j["meshes"][m->j["nodes"][(size_t)node]["mesh"].get<size_t>()]["primitives"][0]["attributes"]["COLOR_0"] = m->list(s.c, 4, 5126, "VEC4");
    return node;
}

bool write(const std::string& to, const std::string& text) {
    FILE* o = std::fopen(to.c_str(), "wb");
    if (!o) { std::printf("could not write %s\n", to.c_str()); return false; }
    const bool ok = std::fwrite(text.data(), 1, text.size(), o) == text.size();
    return std::fclose(o) == 0 && ok;
}

std::string g_to;
bool g_ok = true;
void save(const std::string& name, const glb::Maker& m, size_t corners) {
    const std::string f = m.file();
    std::printf("%s.glb: %zu triangles, %zu bytes\n", name.c_str(), corners / 3, f.size());
    g_ok = write(g_to + "/assets/" + name + ".glb", f) && g_ok;
}
void save(const std::string& name, const Shape& s, bool both = false) {
    glb::Maker m;
    put(&m, s, name.c_str(), both);
    save(name, m, s.ix.size());
}

// ---- the moves

const char* kind_word(motion::TrickKind k) {              // as mode.trick has it
    static const char* const w[] = { "flip", "roll", "yaw_spin", "inverted_yaw_spin", "power_loop", "barrel_roll", "trippy_spin", "split_s", "half_matty", "immelmann", "orbit", "side_flip" };
    return w[(int)k];
}

struct Shown {
    const motion::TrickMove* m;
    std::vector<motion::MovePose> pose;
    double k = 1;                                         // times its own size, so that it stays in the box
};
std::vector<Shown> shown() {
    std::vector<Shown> all;
    for (const motion::TrickMove& m : motion::trick_moves()) {
        if (m.kind == motion::TrickKind::kOrbit) continue;   // (an orbit is none of the box's)
        Shown s{ &m, motion::fly_move(m, kHz) };
        double far = 0.1;
        for (const motion::MovePose& p : s.pose) for (float x : p.p) far = std::max(far, (double)std::fabs(x));
        s.k = std::min(1.0, kShowM / far);
        all.push_back(std::move(s));
    }
    return all;
}

// The quad's turn, from its axes (x right, y up, z ahead) to glTF's, where x is to the left of what faces +z.
void turn_of(const float R[9], float q[4]) {
    double m[3][3];
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) m[i][j] = R[i * 3 + j] * ((i == 0) != (j == 0) ? -1 : 1);
    const double w = 1 + m[0][0] + m[1][1] + m[2][2], x = 1 + m[0][0] - m[1][1] - m[2][2], y = 1 - m[0][0] + m[1][1] - m[2][2], z = 1 - m[0][0] - m[1][1] + m[2][2];
    double o[4];                                          // x, y, z, w, from the largest of them
    if (w >= x && w >= y && w >= z) { o[0] = m[2][1] - m[1][2]; o[1] = m[0][2] - m[2][0]; o[2] = m[1][0] - m[0][1]; o[3] = w; }
    else if (x >= y && x >= z) { o[0] = x; o[1] = m[0][1] + m[1][0]; o[2] = m[0][2] + m[2][0]; o[3] = m[2][1] - m[1][2]; }
    else if (y >= z) { o[0] = m[0][1] + m[1][0]; o[1] = y; o[2] = m[1][2] + m[2][1]; o[3] = m[0][2] - m[2][0]; }
    else { o[0] = m[0][2] + m[2][0]; o[1] = m[1][2] + m[2][1]; o[2] = z; o[3] = m[1][0] - m[0][1]; }
    const double l = std::sqrt(o[0] * o[0] + o[1] * o[1] + o[2] * o[2] + o[3] * o[3]);
    for (int i = 0; i < 4; i++) q[i] = (float)(o[i] / l);
}

// A quad in lines of light: two arms, four propellers, and a line to its front. Each move is an animation of it.
void quad(const std::vector<Shown>& moves, double thick, const std::string& name) {
    const double arm = kSide * 0.1;
    Shape s;
    for (int bright = 0; bright < 2; bright++) {
        const auto line = [&](const std::vector<V>& p, bool closed, double w) { s.bar(p, closed, 0.72 * w * thick * (bright ? 1 : 1.9), bright ? white(1) : dark(0.55), !bright, { 0, 1, 0 }); };
        for (int side = -1; side <= 1; side += 2) {
            const V tip = V{ (double)side, 0, 1 } * arm;
            line({ tip, tip * -1 }, false, 0.07);
            for (V hub : { tip, tip * -1 }) line(circle(arm * 0.55, 8, hub, { 0, 0, 1 }, { 1, 0, 0 }), true, 0.05);
        }
        line({ { 0, 0, 0 }, { 0, 0, arm * 1.1 } }, false, 0.09);
    }
    glb::Maker m;
    const int node = put(&m, s, "quad");
    for (const Shown& o : moves) {
        std::vector<float> time, turn, way;
        float last[4] = { 0, 0, 0, 1 };
        for (size_t i = 0; i < o.pose.size(); i++) {
            float q[4];
            turn_of(o.pose[i].R, q);
            if (q[0] * last[0] + q[1] * last[1] + q[2] * last[2] + q[3] * last[3] < 0) for (float& x : q) x = -x;
            std::copy(q, q + 4, last);
            time.push_back((float)i / kHz);
            turn.insert(turn.end(), q, q + 4);
            way.insert(way.end(), { (float)(-o.pose[i].p[0] * o.k), (float)(o.pose[i].p[1] * o.k), (float)(o.pose[i].p[2] * o.k) });
        }
        const int times = m.list(time, 1, 5126, "SCALAR");
        nlohmann::json clip = { { "name", o.m->id } };
        clip["samplers"].push_back({ { "input", times }, { "output", m.list(turn, 4, 5126, "VEC4") } });
        clip["samplers"].push_back({ { "input", times }, { "output", m.list(way, 3, 5126, "VEC3") } });
        clip["channels"].push_back({ { "sampler", 0 }, { "target", { { "node", node }, { "path", "rotation" } } } });
        clip["channels"].push_back({ { "sampler", 1 }, { "target", { { "node", node }, { "path", "translation" } } } });
        m.j["animations"].push_back(clip);
    }
    save(name, m, s.ix.size());
}

std::string moves_file(const std::vector<Shown>& moves) {
    std::string f =
        "-- The moves the box may ask for. Made by a program (make_freestyle-playground.cpp) from the goggles' Trick Library:\n"
        "-- do not change it by hand.\n"
        "--   clip    its animation in quad.glb          kind, dir   as mode.trick tells of it (dir only matters for a flip)\n"
        "--   level   0 easy, 1 harder, 2 the hardest    deep        it ends lower than it began\n"
        "--   path    where the quad is, 30 times a second: metres to its right, up and ahead, in a box of 12 m\n"
        "return {\n";
    for (const Shown& s : moves) {
        char name[32], b[256];
        motion::trick_move_name(*s.m, name, sizeof(name));
        const bool deep = s.m->kind == motion::TrickKind::kSplitS || s.m->kind == motion::TrickKind::kPowerLoop || s.m->kind == motion::TrickKind::kHalfMatty;
        std::snprintf(b, sizeof(b), "    { clip = \"%s\", kind = \"%s\", dir = %d, name = \"%s\", level = %d, deep = %s, path = {", s.m->id, kind_word(s.m->kind), s.m->dir, name,
                      motion::trick_move_level(*s.m), deep ? "true" : "false");
        f += b;
        for (size_t i = 0; i < s.pose.size(); i++) {
            if (i % 8 == 0) f += "\n        ";
            for (float x : s.pose[i].p) { std::snprintf(b, sizeof(b), "%.4g,", std::round(x * s.k * 1000) / 1000 + 0.0); f += b; }
            f += ' ';
        }
        f += "\n    } },\n";
    }
    return f + "}\n";
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    g_to = argv[1];
    const std::vector<Shown> moves = shown();
    g_ok = write(g_to + "/moves.luau", moves_file(moves));

    // A ring, 6 m across: the light round it on a dark edge, a pane in it, and by itself the bright line.
    Shape glow;
    glow.bar(circle(3, 40), true, 0.16, dark(0.5), true);
    glow.glow(3, 0.38, 40, 0.4);
    save("ring-glow", glow, false);
    Shape pane;
    const double far[] = { 0, 0.7, 0.85, 0.97 };
    for (double q : far)
        for (int i = 0; i < 32; i++) {
            const double e = std::max(0.0, (q - 0.7) / 0.3);
            pane.corner({ 3 * q * std::cos(2 * kPi * i / 32), 3 * q * std::sin(2 * kPi * i / 32), 0 }, white(0.12 + 0.88 * e * e));
        }
    for (int row = 0; row < 3; row++)
        for (int i = 0; i < 32; i++) {
            const int a = row * 32 + i, b = row * 32 + (i + 1) % 32;
            if (row) pane.quad(a, a + 32, b + 32, b); else for (int k : { a, a + 32, b + 32 }) pane.ix.push_back((uint16_t)k);
        }
    save("pane", pane, true);
    // The thin rings that slide to its middle, and the small one that stays there. (One unit; the script sizes them.)
    for (int small = 0; small < 2; small++) {
        Shape s;
        const double r = small ? 0.36 : 1, half = small ? 0.03 : 0.022;
        const int sides = small ? 12 : 28;
        for (int i = 0; i < sides; i++)
            for (int e = -1; e <= 1; e += 2) s.corner({ (r + e * half) * std::cos(2 * kPi * i / sides), (r + e * half) * std::sin(2 * kPi * i / sides), 0 }, white(1));
        for (int i = 0; i < sides; i++) { const int j = (i + 1) % sides; s.quad(2 * i, 2 * i + 1, 2 * j + 1, 2 * j); }
        save(small ? "heart" : "hair", s, true);
    }
    // A point of light, for the way a shown quad has just been; and unseen, for what has words over it.
    Shape spark;
    const int mid = spark.corner({ 0, 0, 0 }, white(1));
    for (int row = 0; row < 2; row++)
        for (int i = 0; i < 8; i++) spark.corner({ (row ? 0.5 : 0.28) * std::cos(kPi * i / 4), (row ? 0.5 : 0.28) * std::sin(kPi * i / 4), 0 }, white(row ? 0 : 1));
    for (int i = 0; i < 8; i++) {
        const int a = mid + 1 + i, b = mid + 1 + (i + 1) % 8;
        for (int k : { mid, a, b }) spark.ix.push_back((uint16_t)k);
        spark.quad(a, a + 8, b + 8, b);
    }
    save("spark", spark, true);

    for (int t = 0; t < 4; t++) {
        const double k = kThick[t], h = kSide / 2;
        const std::string n = "-" + std::to_string(t + 1);
        // The bright line of a ring, and its opening: that is only a name for the goggles, never seen.
        Shape core;
        core.bar(circle(3, 40), true, 0.065 * k, white(1));
        glb::Maker m;
        put(&m, core, "ring");
        Shape o;
        o.corner({ 0, 0, 0 }, white(0));
        for (V v : circle(3, 24)) o.corner(v, white(0));
        for (int i = 0; i < 24; i++) for (int c : { 0, 1 + i, 1 + (i + 1) % 24 }) o.ix.push_back((uint16_t)c);
        put(&m, o, "gate_opening", true);
        save("ring" + n, m, core.ix.size());
        // The tower's floor: three rings in one another.
        Shape floor;
        for (int bright = 0; bright < 2; bright++)
            for (int i = 1; i <= 3; i++) floor.bar(circle(2 * i, 12 + 8 * i), true, 0.072 * k * (bright ? 1 : 1.9), bright ? white(1) : dark(0.4), !bright);
        save("floor" + n, floor);
        // The box: its edges, and three short strokes at each of its corners.
        Shape edge, strokes;
        for (int i = 0; i < 8; i++)
            for (int b = 1; b < 8; b <<= 1) {
                const auto at = [&](int c) { return V{ c & 1 ? h : -h, c & 2 ? h : -h, c & 4 ? h : -h }; };
                const V from = at(i), to = at(i ^ b), end = from + (to - from) * 0.16;
                if (!(i & b)) edge.bar({ from, to }, false, 0.036 * k, white(1));
                strokes.bar({ from, end }, false, 0.135 * k, dark(0.55), true);
            }
        for (int i = 0; i < 8; i++)
            for (int b = 1; b < 8; b <<= 1) {
                const auto at = [&](int c) { return V{ c & 1 ? h : -h, c & 2 ? h : -h, c & 4 ? h : -h }; };
                strokes.bar({ at(i), at(i) + (at(i ^ b) - at(i)) * 0.16 }, false, 0.072 * k, white(1));
            }
        save("edges" + n, edge);
        save("corners" + n, strokes);
        // A piece of the loop over the gate: 32 of them go round 0.8 of a circle 10 m across. It lies along its front.
        Shape part;
        const double l = 5 * 2 * std::sin(0.8 * kPi / 32) / 2;
        part.bar({ { 0, 0, -l }, { 0, 0, l } }, false, 0.11 * k, dark(0.5), true, { 0, 1, 0 });
        part.bar({ { 0, 0, -l }, { 0, 0, l } }, false, 0.058 * k, white(1), false, { 0, 1, 0 });
        save("part" + n, part);
        quad(moves, k, "quad" + n);
    }
    return g_ok ? 0 : 1;
}
