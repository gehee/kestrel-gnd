// What Lockdown looks like: its machines and the quad's own gun, made once out of flat pieces,
// and drawn lit from over the pilot's shoulder; and the sight, the shots and what is left of them.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <vector>

#include "ar/lockdown.hpp"
#include "ar/scene.hpp"

namespace ar {

namespace {

constexpr Rgb kSteel{ 0.30f, 0.33f, 0.37f }, kDark{ 0.085f, 0.095f, 0.11f }, kGunmetal{ 0.16f, 0.175f, 0.20f };
constexpr Rgb kSand{ 0.52f, 0.50f, 0.46f }, kRust{ 0.62f, 0.30f, 0.10f }, kOxide{ 0.42f, 0.10f, 0.075f };
constexpr Rgb kRed{ 1.0f, 0.16f, 0.06f }, kHot{ 1.0f, 0.85f, 0.70f }, kOrange{ 1.0f, 0.42f, 0.10f }, kJet{ 0.25f, 0.60f, 1.0f }, kBolt{ 0.35f, 0.80f, 1.0f };
constexpr Rgb kWhite{ 0.95f, 0.97f, 1.0f }, kQuiet{ 0.35f, 0.38f, 0.42f };

Vec3 cross(const Vec3& a, const Vec3& b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
Vec3 unit(const Vec3& a) { const double l = norm(a); return l > 1e-12 ? a * (1 / l) : Vec3{ 0, 0, 1 }; }
Rgb times(const Rgb& c, float k) { return { c.r * k, c.g * k, c.b * k }; }
double ease(double x) { x = std::clamp(x, 0.0, 1.0); return x * x * (3 - 2 * x); }

// ---- the pieces. A model's own axes: right, down, and away from who looks at it (its face is at -z).

struct Face {
    Vec3 v[4];
    int n = 4;
    Vec3 out, mid;
    Rgb c;
    float shine = 0.35f;
    bool lit = false;      // alight by itself
    int part = 0;
};
struct Model {
    std::vector<Face> f;
    std::vector<Vec3> part;   // the middle of each piece that flies off by itself
};
using Ring = std::vector<Vec3>;

struct Maker {
    Model m;
    Rgb c;
    bool lit = false;
    int at = -1;

    void piece() { at++; }
    void face(const Vec3* v, int n, const Vec3& from) {   // facing away from a point within
        Face f;
        f.n = n;
        std::copy(v, v + n, f.v);
        Vec3 nn = cross(v[1] - v[0], v[2] - v[0]);
        if (n == 4) nn = nn + cross(v[2] - v[0], v[3] - v[0]);
        if (norm(nn) < 1e-12) return;
        for (int i = 0; i < n; i++) f.mid = f.mid + v[i] * (1.0 / n);
        f.out = unit(nn);
        if (dot(f.out, f.mid - from) < 0) f.out = f.out * -1;
        f.c = c;
        f.lit = lit;
        f.part = std::max(at, 0);
        m.f.push_back(f);
    }
    void quad(const Vec3& a, const Vec3& b, const Vec3& d, const Vec3& e, const Vec3& from) { const Vec3 v[4] = { a, b, d, e }; face(v, 4, from); }
    static Vec3 middle(const Ring& r) { Vec3 s; for (const Vec3& p : r) s = s + p * (1.0 / r.size()); return s; }
    void cap(const Ring& r, const Vec3& from) {
        for (size_t i = 1; i + 2 < r.size() + (r.size() & 1); i += 2) quad(r[0], r[i], r[i + 1], r[std::min(i + 2, r.size() - 1)], from);
    }
    void between(const Ring& a, const Ring& b) {
        const Vec3 in = (middle(a) + middle(b)) * 0.5;
        for (size_t i = 0, n = a.size(); i < n; i++) quad(a[i], a[(i + 1) % n], b[(i + 1) % n], b[i], in);
    }
    static Ring circle(const Vec3& o, const Vec3& along, double r, int n) {
        const Vec3 x = unit(cross(along, std::fabs(along.y) < 0.9 ? Vec3{ 0, 1, 0 } : Vec3{ 1, 0, 0 })), y = cross(along, x);
        Ring q;
        for (int i = 0; i < n; i++) q.push_back(o + (x * std::cos(2 * kPi * i / n + 0.2) + y * std::sin(2 * kPi * i / n + 0.2)) * r);
        return q;
    }
    void tube(const Vec3& a, const Vec3& b, double r0, double r1, int n, bool front, bool back) {
        const Vec3 d = unit(b - a);
        const Ring p = circle(a, d, r0, n), q = circle(b, d, r1, n);
        between(p, q);
        if (front) cap(p, b);
        if (back) cap(q, a);
    }
    // A plate of a ball round the middle: th from its nose, az round it (degrees), r to r + thick.
    void plate(double r, double th0, double th1, double az0, double az1, double thick, double bevel, int nu, int nv) {
        th0 *= kDeg; th1 *= kDeg; az0 *= kDeg; az1 *= kDeg;
        auto at_ = [](double a, double b, double q) { return Vec3{ std::sin(a) * std::cos(b) * q, std::sin(a) * std::sin(b) * q, -std::cos(a) * q }; };
        const double ba = bevel / std::max(0.25, std::sin((th0 + th1) / 2)), top = r + thick, low = r + thick * 0.55;
        auto A = [&](double k, bool in) { return in ? th0 + bevel + (th1 - th0 - 2 * bevel) * k : th0 + (th1 - th0) * k; };
        auto B = [&](double k, bool in) { return in ? az0 + ba + (az1 - az0 - 2 * ba) * k : az0 + (az1 - az0) * k; };
        const Rgb own = c, edge{ std::min(1.f, own.r * 1.35f), std::min(1.f, own.g * 1.35f), std::min(1.f, own.b * 1.35f) };
        const Vec3 o, mid = at_((th0 + th1) / 2, (az0 + az1) / 2, r);
        for (int i = 0; i < nu; i++)
            for (int j = 0; j < nv; j++) {
                const double i0 = double(i) / nu, i1 = double(i + 1) / nu, j0 = double(j) / nv, j1 = double(j + 1) / nv;
                quad(at_(A(i0, 1), B(j0, 1), top), at_(A(i0, 1), B(j1, 1), top), at_(A(i1, 1), B(j1, 1), top), at_(A(i1, 1), B(j0, 1), top), o);
            }
        for (int side = 0; side < 2; side++) {
            for (int i = 0; i < nu; i++) {
                const double i0 = double(i) / nu, i1 = double(i + 1) / nu;
                c = edge;
                quad(at_(A(i0, 1), B(side, 1), top), at_(A(i1, 1), B(side, 1), top), at_(A(i1, 0), B(side, 0), low), at_(A(i0, 0), B(side, 0), low), o);
                c = ar::times(own, 0.6f);
                quad(at_(A(i0, 0), B(side, 0), low), at_(A(i1, 0), B(side, 0), low), at_(A(i1, 0), B(side, 0), r), at_(A(i0, 0), B(side, 0), r), mid);
            }
            for (int j = 0; j < nv; j++) {
                const double j0 = double(j) / nv, j1 = double(j + 1) / nv;
                c = edge;
                quad(at_(A(side, 1), B(j0, 1), top), at_(A(side, 1), B(j1, 1), top), at_(A(side, 0), B(j1, 0), low), at_(A(side, 0), B(j0, 0), low), o);
                c = ar::times(own, 0.6f);
                quad(at_(A(side, 0), B(j0, 0), low), at_(A(side, 0), B(j1, 0), low), at_(A(side, 0), B(j1, 0), r), at_(A(side, 0), B(j0, 0), r), mid);
            }
        }
        c = own;
    }
    void eye(double z, double r) {
        c = kDark; tube({ 0, 0, z }, { 0, 0, z + 0.06 }, r * 1.55, r * 1.75, 16, false, false);
        c = kSteel; tube({ 0, 0, z - 0.012 }, { 0, 0, z }, r * 1.32, r * 1.5, 16, true, false);
        lit = true;
        c = ar::times(kRed, 0.45f); cap(circle({ 0, 0, z - 0.016 }, { 0, 0, 1 }, r * 1.1, 14), { 0, 0, 1 });
        c = kRed; cap(circle({ 0, 0, z - 0.020 }, { 0, 0, 1 }, r * 0.7, 12), { 0, 0, 1 });
        c = kHot; cap(circle({ 0, 0, z - 0.024 }, { 0, 0, 1 }, r * 0.34, 10), { 0, 0, 1 });
        lit = false;
    }
    Model done() {
        std::vector<int> n(std::max(at, 0) + 1);
        m.part.assign(n.size(), Vec3());
        for (const Face& f : m.f) { m.part[f.part] = m.part[f.part] + f.mid; n[f.part]++; }
        for (size_t i = 0; i < n.size(); i++) if (n[i]) m.part[i] = m.part[i] * (1.0 / n[i]);
        return std::move(m);
    }
};

// A quick one: an arrow of a body and three blades.
Model scout() {
    Maker k;
    auto sec = [](double z, double r) { Ring q; for (int i = 0; i < 10; i++) q.push_back({ r * std::cos(i * kPi / 5 + 0.3), 0.8 * r * std::sin(i * kPi / 5 + 0.3), z }); return q; };
    k.piece();
    const Ring s[5] = { sec(0.26, 0.03), sec(0.16, 0.085), sec(0, 0.125), sec(-0.12, 0.10), sec(-0.155, 0.07) };
    const Rgb col[4] = { kGunmetal, kRust, kSteel, kGunmetal };
    for (int i = 0; i < 4; i++) { k.c = col[i]; k.between(s[i], s[i + 1]); }
    k.cap(s[4], s[0][0]);
    k.piece();
    k.eye(-0.15, 0.036);
    for (int a : { -90, 30, 150 }) {
        const Vec3 d{ std::cos(a * kDeg), std::sin(a * kDeg), 0 }, n{ -d.y, d.x, 0 }, z{ 0, 0, 1 };
        auto cut = [&](double q) {
            const double w = 0.10 - 0.14 * (q - 0.1), sw = 0.55 * (q - 0.1), th = 0.016 * (1 - 0.7 * (q - 0.1) / 0.36);
            return Ring{ d * q + z * (sw - w), d * q + z * sw + n * th, d * q + z * (sw + w), d * q + z * sw - n * th };
        };
        k.piece();
        k.c = kGunmetal; k.between(cut(0.10), cut(0.24)); k.cap(cut(0.24), d * 0.1);
        k.piece();
        k.c = kRust; k.between(cut(0.25), cut(0.46)); k.cap(cut(0.25), d); k.cap(cut(0.46), d * 0.2);
        const Vec3 p = d * 0.47 + z * 0.2;
        k.c = kSteel; k.tube(p - z * 0.09, p + z * 0.05, 0.008, 0.012, 6, false, true);
        k.lit = true; k.c = kRed; k.tube(p - z * 0.105, p - z * 0.09, 0.008, 0.009, 6, true, false); k.lit = false;
    }
    return k.done();
}

// A heavy one: a ball of plates round one eye, and two pairs of guns. An overseer has a crown of vanes besides.
Model warden(const Rgb& paint, bool crown) {
    Maker k;
    k.piece();
    k.c = kDark;
    const double r0[6] = { 0.0, 0.147, 0.238, 0.238, 0.147, 0.0 }, z0[6] = { -0.24, -0.20, -0.077, 0.077, 0.20, 0.25 };
    for (int i = 1; i < 4; i++) k.between(Maker::circle({ 0, 0, z0[i] }, { 0, 0, 1 }, r0[i], 12), Maker::circle({ 0, 0, z0[i + 1] }, { 0, 0, 1 }, r0[i + 1], 12));
    k.cap(Maker::circle({ 0, 0, z0[1] }, { 0, 0, 1 }, r0[1], 12), { 0, 0, 1 });
    for (int a = 0; a < 4; a++) {
        const double q = 45 + 90 * a;
        k.piece();
        k.c = kGunmetal; k.plate(0.255, 24, 31, q - 33, q + 33, 0.05, 0.02, 1, 4);
        k.c = paint; k.plate(0.262, 34, 78, q - 38, q + 38, 0.045, 0.05, 3, 5);
        for (int b : { -22, 22 }) {
            const Vec3 p{ std::sin(70 * kDeg) * std::cos((q + b) * kDeg), std::sin(70 * kDeg) * std::sin((q + b) * kDeg), -std::cos(70 * kDeg) };
            k.c = kDark; k.tube(p * 0.316, p * 0.306, 0.009, 0.011, 6, true, false);
        }
        const Vec3 p{ std::sin(56 * kDeg) * std::cos(q * kDeg), std::sin(56 * kDeg) * std::sin(q * kDeg), -std::cos(56 * kDeg) }, t{ -std::sin(q * kDeg), std::cos(q * kDeg), 0 }, e = cross(p, t);
        k.lit = true; k.c = kRed; k.quad(p * 0.311 + t * 0.05 + e * 0.008, p * 0.311 - t * 0.05 + e * 0.008, p * 0.311 - t * 0.05 - e * 0.008, p * 0.311 + t * 0.05 - e * 0.008, {}); k.lit = false;
        k.piece();
        k.c = kSteel; k.plate(0.262, 84, 122, q - 40, q + 40, 0.03, 0.04, 2, 4);
    }
    k.piece();
    k.eye(-0.245, 0.062);
    for (double s : { -1.0, 1.0 }) {
        k.piece();
        k.c = kGunmetal;
        k.between({ { s * 0.29, -0.05, 0.06 }, { s * 0.29, 0.05, 0.06 }, { s * 0.29, 0.05, -0.06 }, { s * 0.29, -0.05, -0.06 } },
                  { { s * 0.40, -0.035, 0.05 }, { s * 0.40, 0.035, 0.05 }, { s * 0.40, 0.035, -0.05 }, { s * 0.40, -0.035, -0.05 } });
        auto sec = [&](double z, double w, double h) {
            Ring q;
            for (const auto& p : { std::pair<double, double>{ -1, -0.5 }, { -0.5, -1 }, { 0.5, -1 }, { 1, -0.5 }, { 1, 0.5 }, { 0.5, 1 }, { -0.5, 1 }, { -1, 0.5 } })
                q.push_back({ s * 0.44 + p.first * w, p.second * h + 0.01, z });
            return q;
        };
        const Ring g[4] = { sec(0.17, 0.03, 0.04), sec(0.12, 0.055, 0.07), sec(-0.08, 0.055, 0.07), sec(-0.13, 0.04, 0.05) };
        k.between(g[0], g[1]); k.cap(g[0], g[3][0]);
        k.c = paint; k.between(g[1], g[2]);
        k.c = kGunmetal; k.between(g[2], g[3]); k.cap(g[3], g[0][0]);
        for (double y : { -0.022, 0.042 }) {
            k.c = kDark; k.tube({ s * 0.44, y, -0.27 }, { s * 0.44, y, -0.12 }, 0.015, 0.017, 8, false, false);
            k.c = kSteel; k.tube({ s * 0.44, y, -0.305 }, { s * 0.44, y, -0.27 }, 0.023, 0.023, 8, true, true);
            k.c = kDark; k.cap(Maker::circle({ s * 0.44, y, -0.307 }, { 0, 0, 1 }, 0.013, 6), {});
        }
    }
    k.piece();
    for (const auto& p : { std::pair<double, double>{ -0.09, 0.16 }, { 0, 0.216 }, { 0.09, 0.16 } }) {
        const double x = p.first, h = p.second;
        k.c = kGunmetal;
        k.between({ { x - 0.012, -0.27, 0.04 }, { x + 0.012, -0.27, 0.04 }, { x + 0.012, -0.27, 0.16 }, { x - 0.012, -0.27, 0.16 } },
                  { { x - 0.004, -0.27 - h, 0.16 }, { x + 0.004, -0.27 - h, 0.16 }, { x + 0.004, -0.27 - h, 0.20 }, { x - 0.004, -0.27 - h, 0.20 } });
    }
    k.piece();
    k.c = kGunmetal; k.tube({ 0, 0.29, 0.02 }, { 0, 0.35, 0.02 }, 0.09, 0.06, 12, false, true);
    k.lit = true; k.c = kJet; k.cap(Maker::circle({ 0, 0.353, 0.02 }, { 0, 1, 0 }, 0.045, 12), {}); k.lit = false;
    if (crown)
        for (int i = 0; i < 6; i++) {
            const double a = (30 + 60 * i) * kDeg;
            if (std::fabs(std::sin(a)) < 0.1) continue;
            const Vec3 d{ std::cos(a), std::sin(a), 0 }, n{ -d.y, d.x, 0 };
            k.piece();
            auto cut = [&](double q, double w, double th, double z) { return Ring{ d * q - n * w + Vec3{ 0, 0, z }, d * q + Vec3{ 0, 0, z - th }, d * q + n * w + Vec3{ 0, 0, z }, d * q + Vec3{ 0, 0, z + th } }; };
            const Ring a0 = cut(0.34, 0.05, 0.03, 0.02), a1 = cut(0.46, 0.075, 0.035, -0.04), a2 = cut(0.66, 0.006, 0.006, -0.16);
            k.c = kGunmetal; k.between(a0, a1); k.cap(a0, a2[0]);
            k.c = paint; k.between(a1, a2);
            k.lit = true; k.c = kOrange;
            const Vec3 g0 = d * 0.47 + Vec3{ 0, 0, -0.077 }, g1 = d * 0.60 + Vec3{ 0, 0, -0.135 };
            k.quad(g0 - n * 0.008, g0 + n * 0.008, g1 + n * 0.003, g1 - n * 0.003, { 0, 0, 1 });
            k.lit = false;
        }
    return k.done();
}

// The quad's own, seen from over it: right, down, ahead.
Model cannon() {
    Maker k;
    auto sec = [](double z, double w, double h) {
        Ring q;
        for (const auto& p : { std::pair<double, double>{ -1, -0.45 }, { -0.55, -1 }, { 0.55, -1 }, { 1, -0.45 }, { 1, 0.6 }, { 0.6, 1 }, { -0.6, 1 }, { -1, 0.6 } })
            q.push_back({ p.first * w, p.second * h, z });
        return q;
    };
    const Ring s[4] = { sec(-0.10, 0.075, 0.05), sec(0.05, 0.075, 0.05), sec(0.12, 0.055, 0.04), sec(0.30, 0.04, 0.032) };
    const Rgb col[3] = { kSand, kGunmetal, kSand };
    for (int i = 0; i < 3; i++) { k.c = col[i]; k.between(s[i], s[i + 1]); }
    k.cap(s[3], s[0][0]);
    for (double x : { -0.075, 0.075 }) {
        k.c = kGunmetal; k.tube({ x, 0, -0.05 }, { x, 0, 0.30 }, 0.022, 0.018, 10, false, false);
        k.c = kSteel; k.tube({ x, 0, 0.24 }, { x, 0, 0.34 }, 0.027, 0.025, 10, true, true);
        k.lit = true; k.c = kBolt; k.tube({ x, 0, 0.10 }, { x, 0, 0.13 }, 0.0262, 0.0262, 10, false, false); k.lit = false;
    }
    return k.done();
}

struct Models { Model m[Lockdown::kKinds], gun; };
const Models& models() {
    static const Models all{ { scout(), warden(kSand, false), warden(kOxide, true) }, cannon() };
    return all;
}
double model_size(Lockdown::Kind k) { return k == Lockdown::kScout ? 1.1 : k == Lockdown::kWarden ? 1.1 : 1.4; }   // of a model, indoors

// ---- drawing them

struct Stand { Vec3 o, x, y, z; };   // where a model stands, and its axes in the world

// How its pieces are strewn: 0 together; and how solid it is.
struct Strew { double off = 0; double turn = 0; float alpha = 1; float hot = 0; Vec3 fall; };

void draw_model(const Pen& pen, const Model& m, const Stand& s, double size, double near_m, const Strew& w) {
    struct Cut { float d; int face; };
    static thread_local std::vector<Cut> order;
    static thread_local std::vector<std::array<Vec3, 4>> at;   // its pieces: where they are, and their axes
    at.resize(m.part.size());
    for (size_t i = 0; i < m.part.size(); i++) {
        const Vec3 p = m.part[i], to = s.x * p.x + s.y * p.y + s.z * p.z;
        std::array<Vec3, 4>& a = at[i];
        a = { s.o + (to + unit(to) * w.off * (0.7 + 0.13 * double(i % 5)) + w.fall) * size, s.x, s.y, s.z };
        if (w.turn == 0) continue;
        const Vec3 u = unit(Vec3{ std::sin(i * 2.1), std::cos(i * 1.3), std::sin(i * 0.7 + 1) });
        const double c = std::cos(w.turn), sn = std::sin(w.turn);
        for (int j = 1; j < 4; j++) a[j] = a[j] * c + cross(u, a[j]) * sn + u * (dot(u, a[j]) * (1 - c));
    }
    auto place = [&](const Face& f, const Vec3& v) {
        const std::array<Vec3, 4>& a = at[f.part];
        const Vec3 q = (v - m.part[f.part]) * size;
        return a[0] + a[1] * q.x + a[2] * q.y + a[3] * q.z;
    };
    order.clear();
    for (size_t i = 0; i < m.f.size(); i++) {
        const Face& f = m.f[i];
        const std::array<Vec3, 4>& a = at[f.part];
        const Vec3 to = place(f, f.mid) - pen.eye(), out = a[1] * f.out.x + a[2] * f.out.y + a[3] * f.out.z;
        if (w.turn == 0 && dot(out, to) > 0) continue;   // (its far side)
        order.push_back({ (float)norm(to), (int)i });
    }
    std::sort(order.begin(), order.end(), [](const Cut& a, const Cut& b) { return a.d > b.d; });
    // Lit from the upper left, over the shoulder; a cold light from behind along the edges.
    const Vec3 key = unit(s.x * -0.45 + s.y * -0.8 + s.z * -0.4), rim = unit(s.x * 0.6 + s.y * -0.1 + s.z * 0.75);
    for (const Cut& q : order) {
        const Face& f = m.f[q.face];
        const std::array<Vec3, 4>& a = at[f.part];
        Rgb c = f.c;
        if (!f.lit) {
            Vec3 n = a[1] * f.out.x + a[2] * f.out.y + a[3] * f.out.z;
            const Vec3 v = unit(pen.eye() - place(f, f.mid));
            if (dot(n, v) < 0) n = n * -1;
            const float d = (float)std::max(0.0, dot(n, key)), r = (float)std::max(0.0, dot(n, rim)), g = (float)std::pow(1 - std::fabs(dot(n, v)), 3);
            float h = (float)std::max(0.0, dot(n, unit(key + v)));
            h *= h; h *= h; h *= h; h *= h * h;   // (to the 24th)
            h *= f.shine;
            c = { c.r * (0.24f + 0.95f * d + 0.19f * r) + h + g * 0.12f, c.g * (0.24f + 0.92f * d + 0.30f * r) + h * 0.97f + g * 0.19f, c.b * (0.24f + 0.86f * d + 0.44f * r) + h * 0.9f + g * 0.28f };
        }
        if (w.hot > 0) c = mix(c, kHot, w.hot);
        c = { std::min(1.f, c.r), std::min(1.f, c.g), std::min(1.f, c.b) };
        const float al = w.alpha * (float)std::clamp((q.d - 0.55 * near_m) / (0.8 * near_m), 0.0, 1.0);   // (come very near, it is seen through)
        if (al <= 0.01f) continue;
        double x[4], y[4];
        float up[4] = { 1, 1, 1, 1 }, lit[4] = {};
        const Front* const wave = pen.front();
        bool ok = true;
        for (int i = 0; i < f.n && ok; i++) {
            const Vec3 at3 = place(f, f.v[i]);
            ok = pen.point(at3, &x[i], &y[i]);
            if (wave) { up[i] = (float)wave->seen(at3); lit[i] = 0.8f * (float)wave->glow(at3); }
        }
        if (!ok) continue;
        auto put = [&](int i) { pen.vtx((float)x[i], (float)y[i], wave ? mix(c, wave->light, lit[i]) : c, al * up[i], Pen::kOver); };
        for (int i = 1; i + 1 < f.n; i++) { put(0); put(i); put(i + 1); }
    }
}

void glow_at(const Pen& pen, const Vec3& w, double r_m, const Rgb& c, float a) {
    double u, v, d;
    if (pen.point(w, &u, &v, &d) && pen.lens().inside(u, v, -300)) pen.glow((float)u, (float)v, (float)(pen.lens().f * r_m / d), c, a);
}

// Part of a circle, in the picture: degrees, clockwise from the right.
void arc(const Pen& pen, float x, float y, float r, double from, double to, float w, const Rgb& c, float a) {
    const int n = std::max(1, (int)std::ceil(std::fabs(to - from) / 9));
    float ix = 0, iy = 0, ox = 0, oy = 0;
    for (int i = 0; i <= n; i++) {
        const double q = (from + (to - from) * i / n) * kDeg;
        const float cs = (float)std::cos(q), sn = (float)std::sin(q), ax = x + (r - w / 2) * cs, ay = y + (r - w / 2) * sn, bx = x + (r + w / 2) * cs, by = y + (r + w / 2) * sn;
        if (i) {
            pen.vtx(ix, iy, c, a, Pen::kOver); pen.vtx(ox, oy, c, a, Pen::kOver); pen.vtx(bx, by, c, a, Pen::kOver);
            pen.vtx(ix, iy, c, a, Pen::kOver); pen.vtx(bx, by, c, a, Pen::kOver); pen.vtx(ax, ay, c, a, Pen::kOver);
        }
        ix = ax; iy = ay; ox = bx; oy = by;
    }
}

// Turned to who looks, and leaning.
Stand facing(const Vec3& o, const Vec3& eye, double yaw, double pitch, double roll) {
    const Vec3 z0 = unit(o - eye), x0 = unit(cross({ 0, 0, 1 }, z0)), y0 = cross(z0, x0);
    const Vec3 x1 = x0 * std::cos(yaw) - z0 * std::sin(yaw), z1 = z0 * std::cos(yaw) + x0 * std::sin(yaw);
    const Vec3 y2 = y0 * std::cos(pitch) + z1 * std::sin(pitch), z2 = z1 * std::cos(pitch) - y0 * std::sin(pitch);
    return { o, x1 * std::cos(roll) + y2 * std::sin(roll), y2 * std::cos(roll) - x1 * std::sin(roll), z2 };
}

}  // namespace

Lockdown::Squad Lockdown::squad() const {
    return { m_, n_, wreck_, wrecks_, shot_, coming_, aimed_, scale(), aim_s(), { most_hp(kScout), most_hp(kWarden), most_hp(kOverseer) } };
}

Lockdown::Sight Lockdown::sight() const {
    return { heading_, rise_, shot_t_, hit_at_, core_, aimed_ >= 0, state_ == kOver, health_, shots_, kShots, reload_t_, kReloadS, hurt_t_, missed_ };
}

void Lockdown::draw(double t, const Pen& pen, const SceneState& st) const {
    if (!flying_) return;
    draw_squad(t, pen, st, squad());
    draw_sight(t, pen, st, sight());
}

void Lockdown::draw_squad(double t, const Pen& pen, const SceneState& st, const Squad& sq) {
    const Models& all = models();
    const double k = sq.scale;
    const float px = pen.scale();
    const Machine* const m_ = sq.m;
    const Wreck* const wreck_ = sq.wreck;
    const Shot* const shot_ = sq.shot;
    const int n_ = sq.n, wrecks_ = sq.wrecks, coming_ = sq.coming, aimed_ = sq.aimed;

    // The machines and what is left of others, the farthest first.
    struct Out { double d; const Machine* m; double gone; };
    Out out[2 * kMostUp];
    int n = 0;
    for (int i = 0; i < n_; i++) out[n++] = { norm(m_[i].c - pen.eye()), &m_[i], -1 };
    for (int i = 0; i < wrecks_; i++) if (t - wreck_[i].t < kGoneS) out[n++] = { norm(wreck_[i].m.c - pen.eye()), &wreck_[i].m, std::max(0.0, t - wreck_[i].t) };
    std::sort(out, out + n, [](const Out& a, const Out& b) { return a.d > b.d; });
    for (int i = 0; i < n; i++) {
        const Machine& m = *out[i].m;
        const double age = std::max(0.0, t - m.born), size = model_size(m.kind) * k, r = radius(m.kind) * k, slow = m.kind == kScout ? 1 : 0.5;
        Strew w;
        // It hangs in the air, swaying a little: less than what can be hit is wide.
        const Vec3 c = m.c + Vec3{ 0, 0, 0.025 * k * std::sin(1.7 * slow * age + m.side) };
        const Stand s = facing(c, pen.eye(), slow * m.side * 0.45 * std::sin(0.8 * age * slow + 1), 0.08 * std::sin(1.1 * age), slow * m.side * (0.12 + 0.2 * std::sin(0.9 * age)));
        const Vec3 eye = c + s.z * ((m.kind == kScout ? -0.19 : -0.30) * size);
        if (out[i].gone >= 0) {
            const double g = out[i].gone / kGoneS;
            w.off = (m.kind == kScout ? 0.7 : 0.5) * (1 - std::pow(1 - g, 3));
            w.turn = 0.1 + 2.6 * g;
            w.fall = Vec3{ 0, 0, 0.7 * g * g };
            w.alpha = (float)(1 - ease((g - 0.15) / 0.65));
            w.hot = (float)std::max(0.0, 0.8 - 4 * g);
            draw_model(pen, all.m[m.kind], s, size, kNearM * 0.35 * k, w);
            const float f = (float)std::max(0.0, 1 - g * 2.2);
            glow_at(pen, c, r * (2.2 + 3 * g), kOrange, 0.85f * f);
            glow_at(pen, c, r * (1.0 + 1.4 * g), kHot, 0.95f * f * f);
            continue;
        }
        const double come = m.away >= 0 ? 1 - std::min(1.0, (t - m.away) / 0.5) : age / kComeS;
        w.off = 0.35 * (1 - ease(come));
        w.turn = come < 1 ? 1.2 * (1 - ease(come)) : 0;
        w.alpha = (float)ease(come * 3);
        w.hot = (float)std::max(0.0, 0.22 - (t - m.hit) * 2);
        if (m.kind == kScout) glow_at(pen, c + s.z * (0.30 * size), 0.16 * size, kJet, 0.6f * w.alpha);
        else glow_at(pen, c + s.y * (0.39 * size), 0.15 * size, kJet, 0.55f * w.alpha);
        Pen up = pen;
        if (come < 1) {                               // a front of light from one side of it to the other (ar/wave)
            Front f;
            f.o = c - s.x * (0.8 * size);
            f.n = s.x;
            f.soft = 0.5 * size;
            f.at = come * 2.4 * size;
            f.lean = f.rise = 0;
            f.light = kJet;
            up.set_front(f);
        }
        draw_model(up, all.m[m.kind], s, size, kNearM * 0.35 * k, w);
        const float charge = m.aims >= 0 ? (float)std::clamp((t - m.aims) / sq.aim_s, 0.0, 1.0) : 0;
        const double er = (m.kind == kScout ? 0.036 : 0.062) * size;
        glow_at(pen, eye, er * (3.8 + 3 * charge), kRed, 0.60f * w.alpha);
        glow_at(pen, eye, er * (1.6 + 1.6 * charge), kHot, (0.45f + 0.5f * charge) * w.alpha);
        if (come < 1) glow_at(pen, c, r * 2.4, kJet, (float)(0.5 * std::sin(kPi * std::clamp(come, 0.0, 1.0))));
        double u, v, d;
        if (!pen.point(c, &u, &v, &d)) continue;
        const float rp = (float)(pen.lens().f * r / d);
        if (m.aims >= 0) {   // it takes aim: a ring that closes on it, until it fires
            const float q = rp * (1.25f + 1.9f * (1 - charge)), a = 0.35f + 0.6f * charge;
            for (int j = 0; j < 4; j++) arc(pen, (float)u, (float)v, q, 90 * j + 12, 90 * j + 78, 3.5f * px, kRed, a);
        }
        if (out[i].m == (aimed_ >= 0 && aimed_ < n_ ? &m_[aimed_] : nullptr)) {   // in the sight: held in four corners, and what is left of it
            const float q = std::max(rp * 1.35f, 34 * px), l = q * 0.38f, x = (float)u, y = (float)v, wd = 3 * px;
            for (int a : { -1, 1 })
                for (int b : { -1, 1 }) {
                    pen.stroke(x + a * q, y + b * q, x + a * (q - l), y + b * q, wd, kOrange, 0.95f);
                    pen.stroke(x + a * q, y + b * q, x + a * q, y + b * (q - l), wd, kOrange, 0.95f);
                }
            const float part = (float)std::clamp((double)m.hp / sq.most_hp[m.kind], 0.0, 1.0);
            pen.rect(x - q * 0.7f - 1 * px, y - q - 16 * px, q * 1.4f + 2 * px, 8 * px, st.pal.ground, 0.7f);
            pen.rect(x - q * 0.7f, y - q - 15 * px, q * 1.4f * part, 6 * px, kOrange, 1);
        }
    }

    // Their shots.
    for (int i = 0; i < coming_; i++) {
        const double g = std::clamp((t - shot_[i].t) / kFlyS, 0.0, 1.0);
        const Vec3 to = pen.eye() + (shot_[i].from - pen.eye()) * (0.5 * kNearM * k / std::max(0.1, norm(shot_[i].from - pen.eye()))) + Vec3{ 0, 0, 0.12 * k };
        for (int j = 3; j >= 0; j--) {
            const Vec3 p = lerp(shot_[i].from, to, std::max(0.0, g - 0.07 * j));
            glow_at(pen, p, 0.16 * k * (1 - 0.18 * j), kRed, 0.8f - 0.18f * j);
            if (!j) glow_at(pen, p, 0.07 * k, kHot, 1);
        }
    }

    // One out of the picture that takes aim: which way. With none in it, the nearest.
    const Machine* near = nullptr;
    bool any = false;
    for (int i = 0; i < n_; i++) {
        const bool in = pen.sees(m_[i].c, 40);
        any = any || in;
        if (!in && m_[i].aims >= 0) pen.arrow(pen.to_camera(m_[i].c), kRed, st.pal.ground, 70, 52 * px);
        if (!near || norm(m_[i].c - pen.eye()) < norm(near->c - pen.eye())) near = &m_[i];
    }
    if (!any && near && near->aims < 0) pen.arrow(pen.to_camera(near->c), kOrange, st.pal.ground, 70, 40 * px);

}

void Lockdown::draw_sight(double t, const Pen& pen, const SceneState&, const Sight& sg) {
    const Models& all = models();
    const float px = pen.scale();
    const double heading_ = sg.heading, rise_ = sg.rise, shot_t_ = sg.shot_t, reload_t_ = sg.reload_t, hurt_t_ = sg.hurt_t;
    const Vec3 hit_at_ = sg.hit_at;
    const bool core_ = sg.core, over = sg.over, reloading = sg.reload_t > 0;
    const int health_ = sg.health, shots_ = sg.shots, aimed_ = sg.aimed ? 0 : -1;

    // The sight, where the gun points.
    const Vec3 aim{ std::cos(heading_) * std::cos(rise_), std::sin(heading_) * std::cos(rise_), -std::sin(rise_) };
    double sx, sy;
    const bool seen = pen.point(pen.eye() + aim * 5, &sx, &sy) && pen.lens().inside(sx, sy, 0);
    const Vec3 ac = pen.to_camera(pen.eye() + aim);
    // The gun: under the picture's lower edge, turned a little to where it points, and thrown back by a shot.
    const Lens& L = pen.lens();
    const Vec3 at = L.ray(L.cx, L.h * 1.026) * 1.7;
    const double back = 0.10 * std::max(0.0, 1 - (t - shot_t_) / 0.12);
    const Vec3 fz = unit(Vec3{ ac.x * 0.35, ac.y * 0.35 - 0.10, 1 }), fx = unit(cross({ 0, 1, 0 }, fz)), fy = cross(fz, fx);
    auto world = [&](const Vec3& c) { return pen.from_camera(c) - pen.eye(); };
    const Vec3 go = at - fz * back;
    const Stand gs{ pen.from_camera(go), world(fx), world(fy), world(fz) };
    if (!over) draw_model(pen, all.gun, gs, 1.24, 0.1, Strew());
    if (!over && t - shot_t_ < 0.10) {
        const float g = (float)std::clamp((t - shot_t_) / 0.10, 0.0, 1.0);
        double hx, hy;
        if (pen.point(hit_at_, &hx, &hy)) {
            for (double s : { -1.0, 1.0 }) {
                const Vec3 mz = pen.from_camera(go + (fx * (s * 0.075) + fz * 0.35) * 1.24);
                double x, y;
                if (!pen.point(mz, &x, &y)) continue;
                const float ex = (float)(hx + s * 7 * px), ey = (float)hy, f0 = std::max(0.f, g * 1.3f - 0.3f), f1 = std::min(1.f, 0.55f + g);
                const P2 p[2] = { { (float)x + (ex - (float)x) * f0, (float)y + (ey - (float)y) * f0, 15 * px * (1 - 0.6f * f0), 1 }, { (float)x + (ex - (float)x) * f1, (float)y + (ey - (float)y) * f1, 6 * px, 1 } };
                pen.strip(p, 2, false, kBolt, 0.75f * (1 - 0.5f * g), Pen::kAdd);
                const P2 q[2] = { { p[0].x, p[0].y, 5 * px * (1 - 0.6f * f0), 1 }, { p[1].x, p[1].y, 2.2f * px, 1 } };
                pen.strip(q, 2, false, kWhite, 0.95f, Pen::kOver);
                pen.glow((float)x, (float)y, 55 * px * (1 - 0.6f * g), kBolt, 0.9f * (1 - g));
            }
            if (!sg.missed) pen.glow((float)hx, (float)hy, (core_ ? 60 : 38) * px, core_ ? kHot : kBolt, 0.8f * (1 - 0.6f * g));
        }
    }
    if (seen && !over) {
        const float x = (float)sx, y = (float)sy, R = 96 * px, wd = 7 * px;
        const bool low = health_ <= 30;
        const float blink = low ? 0.6f + 0.4f * (float)std::sin(t * 9) : 1;
        for (int i = 0; i < 10; i++) {
            const bool on = health_ > i * 10;
            arc(pen, x, y, R, 216 - i * 7.6, 210.6 - i * 7.6, wd, on ? low ? kRed : kWhite : kQuiet, on ? blink : 0.45f);
        }
        const float full = reloading ? (float)std::clamp(1 - (reload_t_ - t) / sg.reload_s, 0.0, 1.0) : 1;
        for (int i = 0; i < kShots; i++) {
            const bool on = reloading ? i < full * sg.most : i < shots_;
            arc(pen, x, y, R, -36 + i * 3.8, -33.2 + i * 3.8, wd, on ? kOrange : kQuiet, on ? reloading ? 0.55f : 1 : 0.45f);
        }
        const Rgb& c = aimed_ >= 0 ? kOrange : kWhite;
        for (int a = 0; a < 4; a++) {
            const float cx = (float)std::cos((90 * a + 45) * kDeg), cy = (float)std::sin((90 * a + 45) * kDeg), in = (aimed_ >= 0 ? 12 : 17) * px;
            pen.stroke(x + cx * in, y + cy * in, x + cx * (in + 17 * px), y + cy * (in + 17 * px), 3 * px, c, 0.95f);
        }
        pen.disc(x, y, 3.2f * px, kWhite, 1, 8);
    }

    // Hit: red at the picture's edges for a moment. Its middle stays clear.
    const double since = t - hurt_t_;
    if (since >= 0 && since < 0.6) {
        const float a = 0.5f * (float)(1 - since / 0.6), w = (float)L.w, h = (float)L.h, d = 150 * px;
        const float e[4][8] = { { 0, 0, w, 0, w - d, d, d, d }, { w, 0, w, h, w - d, h - d, w - d, d }, { w, h, 0, h, d, h - d, w - d, h - d }, { 0, h, 0, 0, d, d, d, h - d } };
        for (const float* q : e) {
            pen.vtx(q[0], q[1], kRed, a, Pen::kOver); pen.vtx(q[2], q[3], kRed, a, Pen::kOver); pen.vtx(q[4], q[5], kRed, 0, Pen::kOver);
            pen.vtx(q[0], q[1], kRed, a, Pen::kOver); pen.vtx(q[4], q[5], kRed, 0, Pen::kOver); pen.vtx(q[6], q[7], kRed, 0, Pen::kOver);
        }
    }
}

// Beside the sight: its health on the left, its shots on the right.
void Lockdown::labels(double, const Pen& pen, const SceneState&, Scene* out) const {
    if (!flying_) return;
    label_sight(pen, sight(), out);
}

void Lockdown::label_sight(const Pen& pen, const Sight& sg, Scene* out) {
    if (sg.over || out->labels + 2 > Scene::kLabels) return;
    const double heading_ = sg.heading, rise_ = sg.rise;
    const int health_ = sg.health, shots_ = sg.shots;
    const Vec3 aim{ std::cos(heading_) * std::cos(rise_), std::sin(heading_) * std::cos(rise_), -std::sin(rise_) };
    double x, y;
    if (!pen.point(pen.eye() + aim * 5, &x, &y) || !pen.lens().inside(x, y, 0)) return;
    const float px = pen.scale();
    for (int i = 0; i < 2; i++) {
        Label& l = out->label[out->labels++];
        l = Label();
        l.x = (float)x + (i ? 140 : -140) * px;
        l.y = (float)y;
        l.size = 26;
        l.colour = i ? kOrange : health_ <= 30 ? kRed : kWhite;
        if (i && sg.reload_t > 0) std::snprintf(l.text, sizeof(l.text), "--");
        else std::snprintf(l.text, sizeof(l.text), "%d", i ? shots_ : health_);
    }
}

}  // namespace ar
