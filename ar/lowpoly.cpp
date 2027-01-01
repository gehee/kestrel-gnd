#include "ar/lowpoly.hpp"

#include <cmath>

namespace ar {
namespace lowpoly {

using namespace solid;

Vec3 sun() {
    static const Vec3 s = unit({ -0.52, 0.60, -0.62 });
    return s;
}

Rgb shade(const Rgb& c, const Vec3& n) {
    const Rgb cool{ 0.44f, 0.47f, 0.60f }, warm{ 1.20f, 1.05f, 0.84f };
    const float k = (float)std::clamp(dot(n, sun()) * 0.78 + 0.24, 0.0, 1.0), up = (float)std::max(0.0, dot(n, kUp)) * 0.10f;
    const Rgb l = mix(cool, warm, k);
    return { std::min(1.0f, c.r * (l.r + up)), std::min(1.0f, c.g * (l.g + up)), std::min(1.0f, c.b * (l.b + up)) };
}

Rgb vary(const Rgb& c, Rng& rng, double by) {
    const float k = 1 + (float)rng.in(-by, by), w = (float)rng.in(-by, by) * 0.3f;
    return { std::clamp(c.r * (k + w), 0.0f, 1.0f), std::clamp(c.g * k, 0.0f, 1.0f), std::clamp(c.b * (k - w), 0.0f, 1.0f) };
}

void Props::layer() {
    Prop& p = prop_.back();
    p.layer[p.layers++] = p.faces;
}

// A flat piece between three or four corners, facing away from the heart of what it is part of.
void Props::face(int a, int b, int c, int d, const Rgb& base, const Vec3& heart, Rng& rng, double by) {
    Prop& p = prop_.back();
    const Vec3 *v = &vert_[p.vert], &q = v[a];
    Face f;
    f.v[0] = (uint8_t)a; f.v[1] = (uint8_t)b; f.v[2] = (uint8_t)c; f.v[3] = (uint8_t)(d < 0 ? a : d);
    f.fine = false;
    f.over = 0;
    f.normal = unit(cross(v[b] - q, v[c] - q));
    if (dot(f.normal, q - heart) < 0) f.normal = f.normal * -1.0;
    f.c = shade(vary(base, rng, by), f.normal);
    face_.push_back(f);
    p.faces++;
}

void Props::add(Kind k, const Vec3& at, double r, double h, double turn, Rng& rng) {
    prop_.push_back(Prop());
    {
        Prop& p = prop_.back();
        p.kind = k; p.at = at; p.r = r; p.h = h; p.turn = turn;
        p.vert = (uint32_t)vert_.size();
        p.face = (uint32_t)face_.size();
    }
    const Vec3 x = along(turn), y = along(turn + kPi / 2);
    auto spot = [&](double u, double v, double up) { return at + x * u + y * v + kUp * up; };
    if (k == kHouse) {
        // Plaster between timbers on a stone foot, a door and two windows in each long side, a roof laid in rows
        // with eaves, a chimney. Its ridge along x.
        const double l = r, w = r * 0.78, wall = h * 0.50, eave = h * 0.46;
        const Vec3 heart = spot(0, 0, wall / 2);
        const Rgb roof = vary(kRoof, rng, 0.12), plaster = vary(kPlaster, rng, 0.05), wood = vary(kWood, rng, 0.08), foot = mix(kRock, kDeepRock, 0.3f);
        layer();
        int b[8];
        for (int i = 0; i < 8; i++) b[i] = corner(spot(i & 1 ? l : -l, i & 2 ? w : -w, i & 4 ? wall : -0.6), i & 4 ? 0.82f : 1.03f);   // (under the eaves)
        const int g0 = corner(spot(-l, 0, h * 0.93), 0.9f), g1 = corner(spot(l, 0, h * 0.93), 0.9f);   // the gables' tips
        face(b[0], b[1], b[5], b[4], plaster, heart, rng); face(b[2], b[3], b[7], b[6], plaster, heart, rng);
        face(b[0], b[2], b[6], b[4], plaster, heart, rng); face(b[1], b[3], b[7], b[5], plaster, heart, rng);
        face(b[4], b[6], g0, -1, plaster, heart, rng); face(b[5], b[7], g1, -1, plaster, heart, rng);
        double off = 0.03;
        auto pane = [&](int side, double u0, double u1, double z0, double z1, const Rgb& c, bool lit, bool fine) {   // on a long side (0, 1) or a gable (2, 3)
            const double o = (side < 2 ? w : l) + off, s = side & 1 ? 1 : -1;
            auto on = [&](double u, double z) { return corner(side < 2 ? spot(u, o * s, z) : spot(o * s, u, z)); };
            const int p0 = on(u0, z0), p1 = on(u1, z0), p2 = on(u1, z1), p3 = on(u0, z1);
            face(p0, p1, p2, p3, c, heart, rng, 0.03);
            if (lit) face_.back().c = c;
            face_.back().fine = fine;
            face_.back().over = (uint8_t)std::lround((off - 0.01) / 0.02);
        };
        auto window = [&](int side, double u0, double u1, double z0, double z1) {
            const double e = 0.045 * r, m = (u0 + u1) / 2, t = 0.018 * r;
            off = 0.05;
            pane(side, u0 - e, u1 + e, z0 - e, z1 + e, wood, false, true);
            off = 0.07;
            pane(side, u0, u1, z0, z1, kLamp, true, false);
            off = 0.09;
            pane(side, m - t, m + t, z0, z1, wood, false, true);
        };
        for (int s = 0; s < 2; s++) {
            const double post = 0.06 * r;
            off = 0.03;
            pane(s, -l, l, -0.5, wall * 0.15, foot, false, true);
            pane(s + 2, -w, w, -0.5, wall * 0.15, foot, false, true);
            pane(s, -l, -l + post, wall * 0.15, wall, wood, false, true);
            pane(s, l - post, l, wall * 0.15, wall, wood, false, true);
            pane(s + 2, -w, -w + post, wall * 0.15, wall, wood, false, true);
            pane(s + 2, w - post, w, wall * 0.15, wall, wood, false, true);
            pane(s + 2, -w, w, wall * 0.95, wall * 1.05, wood, false, true);
            off = 0.05;
            pane(s, -l * 0.17, l * 0.17, 0, wall * 0.73, mix(kCut, kRock, 0.4f), false, true);
            off = 0.07;
            pane(s, -l * 0.12, l * 0.12, 0, wall * 0.67, kWood, false, false);
            window(s, -l * 0.72, -l * 0.38, wall * 0.38, wall * 0.76);
            window(s, l * 0.38, l * 0.72, wall * 0.38, wall * 0.76);
            window(s + 2, -w * 0.24, w * 0.24, wall * 0.40, wall * 0.82);
        }
        layer();
        constexpr int kRows = 4;
        const double el = l * 1.16, ew = w * 1.24;
        const Vec3 under = spot(0, 0, eave + 0.3 * (h - eave));
        for (int s = -1; s <= 1; s += 2)
            for (int i = 0; i < kRows; i++) {
                const double k0 = i / (double)kRows, k1 = (i + 1) / (double)kRows;      // from the eaves up, each a little over the one below
                auto on = [&](double u, double k, double lift, float tone) { return corner(spot(u, s * ew * (1 - k), eave + (h - eave) * k + lift), tone); };
                const int e0 = on(-el, k0, 0.05, 1.10f), e1 = on(el, k0, 0.05, 1.10f), r1 = on(el, i + 1 < kRows ? k1 + 0.05 : 1, 0, 0.80f), r0 = on(-el, i + 1 < kRows ? k1 + 0.05 : 1, 0, 0.80f);
                face(e0, e1, r1, r0, roof, under, rng, 0.09);
                face_.back().over = (uint8_t)i;
            }
        layer();
        const double cx = l * 0.45, cw = r * 0.13, cy = -w * 0.12;
        int c[8];
        for (int i = 0; i < 8; i++) c[i] = corner(spot(cx + (i & 1 ? cw : -cw), cy + (i & 2 ? cw : -cw), i & 4 ? h * 1.12 : h * 0.86), i & 4 ? 1.05f : 0.75f);
        const Vec3 in = spot(cx, cy, h);
        for (int i = 0; i < 4; i++) {
            static const int kQ[4][4] = { { 0, 1, 5, 4 }, { 2, 3, 7, 6 }, { 0, 2, 6, 4 }, { 1, 3, 7, 5 } };
            face(c[kQ[i][0]], c[kQ[i][1]], c[kQ[i][2]], c[kQ[i][3]], mix(kRock, kClay, 0.4f), in, rng);
        }
        face(c[4], c[5], c[7], c[6], kWood, in, rng);
    } else {
        // Skirts of branches one over the other on a trunk: a pine. A round crown on one: a broad-leaved tree.
        // Two low domes are a bush, one a boulder.
        constexpr int n = 8;
        const bool pine = k == kPineTree, round = k == kRoundTree;
        const Rgb leaf = mix(kPine, kGrass, (float)rng.in(0.45, 1.0));
        const Rgb base = vary(k == kBoulder ? kRock : k == kBush ? mix(kPine, kGrass, 0.45f) : round ? mix(leaf, kMeadow, (float)rng.in(0, 0.45)) : mix(kPine, kGrass, (float)rng.in(0, 0.25)), rng, 0.10);
        const double lean = pine ? 0.02 * h : 0;
        const Vec3 off = x * rng.in(-lean, lean) + y * rng.in(-lean, lean);
        if (pine || round) {
            layer();
            int t[8];
            const double thick = (pine ? 0.055 : 0.065) * h, high = (pine ? 0.24 : 0.42) * h;
            for (int i = 0; i < 8; i++) {
                const double a = i % 4 * kPi / 2, q = i < 4 ? thick : thick * 0.7;
                t[i] = corner(spot(q * std::cos(a), q * std::sin(a), i < 4 ? -0.5 : high), i < 4 ? 1.05f : 0.65f);
            }
            for (int i = 0; i < 4; i++) face(t[i], t[(i + 1) % 4], t[4 + (i + 1) % 4], t[4 + i], kTrunk, spot(0, 0, 0.1 * h), rng);
        }
        if (round) {
            layer();
            constexpr int kAt = 5, kOf = 11;
            static const double kUpAt[kAt] = { 0.30, 0.42, 0.58, 0.75, 0.90 }, kWide[kAt] = { 0.50, 0.90, 1.0, 0.84, 0.50 };
            static const float kTone[kAt] = { 0.60f, 0.74f, 0.92f, 1.04f, 1.12f };
            const Vec3 heart = spot(0, 0, h * 0.62);
            int at_[kAt][kOf];
            const double p0 = rng.in(0, 6), p1 = rng.in(0, 6);
            for (int c = 0; c < kAt; c++)
                for (int i = 0; i < kOf; i++) {
                    // Boughs: it swells and draws in as it goes round and up, and the hollows are darker.
                    const double a = turn + 2 * kPi * (i + 0.5 * (c & 1) + rng.in(-0.2, 0.2)) / kOf, swell = std::sin(3 * a + p0 + 1.9 * c) * 0.6 + std::sin(2 * a + p1 - 1.4 * c) * 0.4;
                    const double q = r * kWide[c] * (1 + 0.17 * swell) * rng.in(0.93, 1.07);
                    at_[c][i] = corner(spot(q * std::cos(a), q * std::sin(a), h * (kUpAt[c] + rng.in(-0.035, 0.035))), kTone[c] * (float)(1 + 0.17 * swell));
                }
            const int low = corner(spot(0, 0, h * 0.27), 0.6f), tip = corner(spot(0, 0, h), 1.14f);
            for (int i = 0; i < kOf; i++) {
                const int m = (i + 1) % kOf;
                face(at_[0][i], at_[0][m], low, -1, base, heart, rng, 0.05);
                for (int c = 0; c + 1 < kAt; c++) {
                    const int *q = at_[c], *o = at_[c + 1];      // (each ring half a step round from the one below)
                    if (c & 1) {
                        face(q[i], q[m], o[m], -1, base, heart, rng, 0.07);
                        face(q[i], o[m], o[i], -1, base, heart, rng, 0.07);
                    } else {
                        face(q[i], q[m], o[i], -1, base, heart, rng, 0.07);
                        face(q[m], o[m], o[i], -1, base, heart, rng, 0.07);
                    }
                }
                face(at_[kAt - 1][i], at_[kAt - 1][m], tip, -1, base, heart, rng, 0.05);
            }
        }
        const int cones = round ? 0 : pine ? 5 : k == kBush ? 2 : 1;
        for (int c = 0; c < cones; c++) {
            layer();
            const double from = pine ? 0.13 + 0.155 * c : k == kBush ? -0.05 + 0.32 * c : -0.12;
            const double to = pine ? from + 0.29 : k == kBush ? from + 0.72 : 0.85, wide = pine ? 1 - 0.165 * c : 1 - 0.30 * c;
            const double a0 = rng.in(0, 2 * kPi);
            int f[n], g[n];
            for (int i = 0; i < n; i++) {
                const bool in = pine && i & 1;           // (branches, and the gaps between them)
                const double a = a0 + 2 * kPi * (i + rng.in(-0.12, 0.12)) / n, q = r * wide * rng.in(0.92, 1.06) * (in ? 0.74 : 1);
                f[i] = corner(spot(q * std::cos(a), q * std::sin(a), h * from + (pine ? (in ? 0.03 : rng.in(-0.025, 0.0)) * h : 0)) + off * (double)c, pine ? (in ? 0.72f : 1.10f) + 0.02f * (float)c : 0.76f);
            }
            const Vec3 heart = spot(0, 0, h * (from + 0.3 * (to - from)));
            if (!pine) {
                const double flat = k == kBoulder ? 0.62 : 0.6;
                for (int i = 0; i < n; i++) {
                    const double a = a0 + 2 * kPi * (i + 0.5 + rng.in(-0.2, 0.2)) / n, q = r * wide * flat * rng.in(0.8, 1.1);
                    g[i] = corner(spot(q * std::cos(a), q * std::sin(a), h * (from + (to - from) * rng.in(0.66, 0.86))), 1.03f);
                }
                const int tip = corner(spot(rng.in(-0.2, 0.2) * r, rng.in(-0.2, 0.2) * r, h * to), 1.08f);
                for (int i = 0; i < n; i++) {
                    const int m = (i + 1) % n;
                    face(f[i], f[m], g[i], -1, base, heart, rng, 0.07);
                    face(f[m], g[m], g[i], -1, base, heart, rng, 0.07);
                    face(g[i], g[m], tip, -1, base, heart, rng, 0.07);
                }
            } else {
                const int tip = corner(spot(0, 0, h * std::min(1.0, to)) + off * (c + 1.5), c == cones - 1 ? 1.12f : 0.66f);   // (dark under the skirt above)
                for (int i = 0; i < n; i++) face(f[i], f[(i + 1) % n], tip, -1, mix(base, kGrass, 0.07f * (float)c), heart, rng, 0.06);
                const Rgb below = shade(mix(base, kTrunk, 0.25f), kUp * -1.0);      // what is seen of it from below
                for (int i = 1; i < n - 1; i += 2) {
                    face(f[0], f[i], f[i + 1], i + 2 < n ? f[i + 2] : -1, base, heart, rng);
                    face_.back().normal = kUp * -1.0;
                    face_.back().c = below;
                }
            }
        }
    }
    prop_.back().verts = (uint8_t)(vert_.size() - prop_.back().vert);
    order_.reserve(prop_.size());
}

Vec3 Props::chimney(const Prop& p) {
    return p.at + along(p.turn) * (p.r * 0.45) - along(p.turn + kPi / 2) * (p.r * 0.78 * 0.12) + kUp * (p.h * 1.12);
}

void Props::move(const Vec3& by) {
    for (Prop& p : prop_) p.at = p.at + by;
    for (Vec3& v : vert_) v = v + by;
}

void Props::draw(const Pen& pen, float alpha, double nearest, double farthest) const {
    order_.clear();
    const double w = pen.lens().w, h = pen.lens().h;
    for (int i = 0; i < (int)prop_.size(); i++) {
        const Prop& p = prop_[(size_t)i];
        const Vec3 mid = p.at + kUp * (p.h / 2);
        const double d = norm(mid - pen.eye()), size = std::max(p.r, p.h / 2);
        if (d <= nearest || d > farthest || d - size < kGoneM) continue;
        double u, v;
        const Vec3 cam = pen.to_camera(mid);
        if (d > 3 * size && (cam.z < -0.2 * d || !pen.lens().project(cam, &u, &v))) continue;
        const double wide = 1.6 * pen.lens().f * size / d;
        if (d > 3 * size && (u < -wide || u > w + wide || v < -wide || v > h + wide)) continue;
        order_.push_back({ d, i });
    }
    std::sort(order_.begin(), order_.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (const auto& o : order_) draw_one(pen, o.second, alpha);
}

Rgb Props::tone(int i) const {
    const Prop& p = prop_[(size_t)i];
    Rgb c{ 0, 0, 0 };
    int n = 0;
    for (int k = p.layers > 1 ? p.layer[1] : 0; k < p.faces; k++, n++) {
        const Rgb& f = face_[p.face + (uint32_t)k].c;
        c = { c.r + f.r, c.g + f.g, c.b + f.b };
    }
    const float w = 1.0f / (float)std::max(1, n);
    return { c.r * w, c.g * w, c.b * w };
}

void Props::draw_one(const Pen& pen, int which, float alpha) const {
    Dot dot_[kCorners];
    Paint::Spots<kCorners> spot;
    {
        const Prop& p = prop_[(size_t)which];
        const std::pair<double, int> o{ norm(p.at + kUp * (p.h / 2) - pen.eye()), which };
        const double d = o.first - std::max(p.r, p.h / 2);
        if (d < kGoneM) return;
        const Front* wave = pen.front();     // (small: all of it comes up at once behind the front, ar/wave)
        const Vec3 mid = p.at + kUp * (p.h / 2);
        const float up = wave ? (float)wave->seen(mid) : 1, lit = wave ? 0.7f * (float)wave->glow(mid) : 0;
        if (up <= 0) return;
        const float a = alpha * up * (float)std::clamp((d - kGoneM) / (kFadeM - kGoneM), 0.0, 1.0), far = haze(o.first);
        const Paint at{ pen, {}, a };
        const int n = std::min<int>(p.verts, kCorners);
        const bool near = pen.lens().f * p.r > 24 * pen.scale() * o.first;
        const int deep = o.first < 5 * std::max(p.r, p.h / 2) ? 4 : 0;   // (from farther the lens does not bend it)
        const bool flat = deep == 0 && at.spots(&vert_[p.vert], &tone_[p.vert], n, &spot);
        if (!flat) for (int i = 0; i < n; i++) dot_[i] = at.dot_at(vert_[p.vert + (uint32_t)i], tone_[p.vert + (uint32_t)i]);
        const bool above = -pen.eye().z > -p.at.z + p.h * 0.4;
        for (int l = 0; l < p.layers; l++) {
            const int which = above ? l : p.layers - 1 - l, end = which + 1 < p.layers ? p.layer[which + 1] : p.faces;
            for (int i = p.layer[which]; i < end; i++) {
                const Face& f = face_[p.face + (uint32_t)i];
                if (f.fine && !near) continue;
                if (dot(pen.eye() - vert_[p.vert + f.v[0]], f.normal) <= 0) {
                    if (p.kind != kHouse || which != 1) continue;     // (a roof is seen from under its eaves as well)
                }
                const Paint paint{ pen, wave ? mix(mix(f.c, kHaze, far), wave->light, lit) : mix(f.c, kHaze, far), a };
                if (flat) {
                    paint.three(spot, f.v[0], f.v[1], f.v[2]);
                    if (f.v[3] != f.v[0]) paint.three(spot, f.v[0], f.v[2], f.v[3]);
                    continue;
                }
                paint.tri(dot_[f.v[0]], dot_[f.v[1]], dot_[f.v[2]], deep);
                if (f.v[3] != f.v[0]) paint.tri(dot_[f.v[0]], dot_[f.v[2]], dot_[f.v[3]], deep);
            }
        }
    }
}

bool Props::model(int which, Parts* out) const {
    if (which >= 2 * count()) return false;
    const bool fine = which >= count();
    const Prop& p = prop_[(size_t)(which % count())];
    out->next();
    for (int l = 0; l < p.layers; l++) {
        const int end = l + 1 < p.layers ? p.layer[l + 1] : p.faces;
        for (int i = p.layer[l]; i < end; i++) {
            const Face& f = face_[p.face + (uint32_t)i];
            if (f.fine != fine) continue;
            Vec3 v[4];
            float k[4];
            const int n = f.v[3] != f.v[0] ? 4 : 3;
            for (int c = 0; c < n; c++) { v[c] = vert_[p.vert + f.v[c]]; k[c] = tone_[p.vert + f.v[c]]; }
            Parts::Look how{ f.c, 1, k };
            how.layer = f.over;
            out->shape(v, n, f.normal, how);
            if (p.kind == kHouse && l == 1) { how.layer = 0; out->shape(v, n, f.normal * -1.0, how); }   // (a roof is seen from under its eaves as well)
        }
    }
    return true;
}

void Props::draw(const Parts& parts, const Pen& pen, float alpha, scene3d::List* l, double nearest, double farthest, const uint8_t* seen) const {
    const int n = count();
    level_.assign((size_t)(2 * n), Parts::kNot);
    scene3d::Draw d;
    order_.clear();
    for (int i = 0; i < n; i++) {
        if (seen && !seen[i]) continue;
        const Prop& p = prop_[(size_t)i];
        const Vec3 mid = p.at + kUp * (p.h / 2);
        const double far = norm(mid - pen.eye()), size = std::max(p.r, p.h / 2), off = far - size;
        int8_t &base = level_[(size_t)i], &fine = level_[(size_t)(n + i)];
        if (far <= nearest || far > farthest || off < kGoneM) { base = fine = Parts::kHidden; continue; }
        if (pen.misses(mid, size * 1.6)) continue;
        const int8_t at = (int8_t)Parts::level(off);
        const bool near = pen.lens().f * p.r > 24 * pen.scale() * far;
        if (off < kFadeM) { order_.push_back({ off, i }); base = fine = Parts::kHidden; continue; }
        base = at;
        fine = near ? at : (int8_t)Parts::kNot;
    }
    d.alpha = alpha;
    parts.draw(l, pen.eye(), level_.data(), d);
    // Those that fade, one by one, the farthest first.
    std::sort(order_.begin(), order_.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    d.pass = scene3d::Draw::kFading;
    for (const auto& o : order_) {
        std::fill(level_.begin(), level_.end(), (int8_t)Parts::kHidden);
        level_[(size_t)o.second] = level_[(size_t)(n + o.second)] = (int8_t)Parts::level(o.first);
        d.alpha = alpha * (float)std::clamp((o.first - kGoneM) / (kFadeM - kGoneM), 0.0, 1.0);
        parts.draw(l, pen.eye(), level_.data(), d);
    }
}

void band(const Pen& pen, const Vec3* q, const Vec3* r, int n, const Rgb& c, float alpha, double contrast) {
    for (int k = 0; k < n; k++) {
        const int m = (k + 1) % n;
        const float s = (float)(contrast * (k * 3 % 4 - 1.5) / 1.5);   // cut like a stone: lighter and darker by turns
        const Rgb tone = s > 0 ? mix(c, { 1, 1, 1 }, s) : mix(c, { 0, 0, 0 }, -s);
        const Vec3 p[4] = { q[k], q[m], r[m], r[k] };
        Paint{ pen, tone, alpha }.shape(p, 4);
    }
}

namespace {
Rgb glowing(const Rgb& base, const Vec3& normal, float lit) { return mix(shade(base, normal), base, lit); }
// Flat pieces of something round its middle: those that face the pilot.
void facing(const Pen& pen, const Vec3* v, int n, const Vec3& heart, const Rgb& c, float lit, float a) {
    Vec3 mid = v[0];
    for (int i = 1; i < n; i++) mid = mid + v[i];
    mid = mid * (1.0 / n);
    Vec3 normal = unit(cross(v[1] - v[0], v[2] - v[0]));
    if (dot(normal, mid - heart) < 0) normal = normal * -1.0;
    if (dot(normal, pen.eye() - mid) <= 0) return;
    Paint{ pen, mix(glowing(c, normal, lit), kHaze, haze(norm(mid - pen.eye()))), a }.shape(v, n);
}
}  // namespace

void hoop(const Pen& pen, const Hoop& h, const Rgb& c, float lit, float flash, double thin) {
    constexpr int kN = 12;
    const double d = norm(h.c - pen.eye());
    if (d > 600) return;
    // (never thinner than four pixels, nor so thick that it is a wall)
    const double wide = std::clamp(4.0 * pen.scale() * d / pen.lens().f, 0.55 * thin, 0.35 * h.r), deep = wide * 0.6;
    const double in = h.r / std::cos(kPi / kN), out = in + wide, half = in + wide * 0.45;
    const Vec3 n = unit(cross(h.x, h.y));
    Vec3 v[kN][4];   // each corner's inner edge, front, outer edge, back
    double off[kN];
    int order[kN];
    for (int i = 0; i < kN; i++) {
        const double a = (i + 0.5) * 2 * kPi / kN;
        const Vec3 o = h.x * std::cos(a) + h.y * std::sin(a);
        v[i][0] = h.c + o * in;
        v[i][1] = h.c + o * half + n * deep;
        v[i][2] = h.c + o * out;
        v[i][3] = h.c + o * half - n * deep;
    }
    for (int i = 0; i < kN; i++) {
        order[i] = i;
        off[i] = norm((v[i][2] + v[(i + 1) % kN][2]) * 0.5 - pen.eye());
    }
    std::sort(order, order + kN, [&](int a, int b) { return off[a] > off[b]; });
    const Rgb base = mix(c, { 1, 1, 1 }, 0.6f * flash);
    for (int i : order) {
        const int m = (i + 1) % kN;
        const Vec3 heart = (v[i][1] + v[i][3] + v[m][1] + v[m][3]) * 0.25;
        const Rgb own = mix(base, i & 1 ? Rgb{ 1, 1, 1 } : Rgb{ 0, 0, 0 }, 0.07f);
        for (int s = 0; s < 4; s++) {
            const Vec3 q[4] = { v[i][s], v[m][s], v[m][(s + 1) & 3], v[i][(s + 1) & 3] };
            facing(pen, q, 4, heart, own, lit, 0.96f);
        }
    }
}

void coin(const Pen& pen, const Hoop& h, const Rgb& c, float lit) {
    const Vec3 n = unit(cross(h.x, h.y));
    const double thick = h.r * 0.16, side = dot(pen.eye() - h.c, n) > 0 ? 1 : -1;
    Vec3 f[6], b[6], in[6];
    for (int i = 0; i < 6; i++) {
        const double a = i * kPi / 3;
        f[i] = h.at(std::cos(a), std::sin(a)) + n * (thick * side);
        b[i] = f[i] - n * (2 * thick * side);
        in[i] = h.at(0.70 * std::cos(a), 0.70 * std::sin(a)) + n * (thick * 0.6 * side);
    }
    const Vec3 up = kUp;
    for (int i = 0; i < 6; i++) {
        const int m = (i + 1) % 6;
        const Vec3 q[4] = { f[i], f[m], b[m], b[i] };
        facing(pen, q, 4, h.c, mix(c, { 0, 0, 0 }, 0.25f), lit, 0.96f);
    }
    // Its rim turned to the light piece by piece, and the face sunk in it.
    for (int i = 0; i < 6; i++) {
        const int m = (i + 1) % 6;
        const Vec3 q[4] = { f[i], f[m], in[m], in[i] }, o = unit((f[i] + f[m]) * 0.5 - h.c);
        Paint{ pen, glowing(c, unit(n * side + o * 0.8), lit), 0.96f }.shape(q, 4);
    }
    Paint{ pen, glowing(mix(c, { 1, 1, 1 }, 0.10f), unit(n * side + up * 0.4), lit), 0.96f }.shape(in, 6);
}

void gem(const Pen& pen, const Vec3& at, double r, double turn, const Rgb& c, float lit) {
    Vec3 e[5];
    for (int i = 0; i < 5; i++) e[i] = at + along(turn + i * 2 * kPi / 5) * r + kUp * (0.18 * r);
    const Vec3 tip = at + kUp * (1.0 * r), foot = at - kUp * (1.35 * r);
    for (int i = 0; i < 5; i++) {
        const int m = (i + 1) % 5;
        const Vec3 u[3] = { e[i], e[m], tip }, l[3] = { e[i], e[m], foot };
        facing(pen, u, 3, at, mix(c, { 1, 1, 1 }, i & 1 ? 0.22f : 0.10f), lit, 0.95f);
        facing(pen, l, 3, at, mix(c, { 0, 0, 0 }, i & 1 ? 0.10f : 0.22f), lit, 0.95f);
    }
}

}  // namespace lowpoly
}  // namespace ar
