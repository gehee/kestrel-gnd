// Floating Island in the low-poly look: its faces painted - grass that hangs over its edge, a band of
// earth, rock that darkens towards its foot - and what is on top: groves, a few houses, a stream that
// falls over the side. All of it made once, when the island comes up (dress), and only drawn after.
#include "ar/scene.hpp"
#include "ar/sky_rock.hpp"
#include "ar/solid.hpp"

namespace ar {

using namespace solid;

namespace {
constexpr double kEarthM = 1.9;                  // the band of earth under the grass
constexpr double kClearTopM = 3.5;               // nothing stands nearer to a mouth than this, over its collar
constexpr double kDiveM = 14.0;                  // and nothing tall so near to the shaft's

// Where an edge is halved: a little off its middle, for whichever of its two faces asks.
Vec3 halfway(const Vec3& a, const Vec3& b) {
    const Vec3 s = a + b;
    const double h = std::sin(s.x * 12.9898 + s.y * 78.233 + s.z * 37.719) * 43758.5453;
    const double k = 0.5 + 0.26 * (h - std::floor(h) - 0.5);
    const bool first = a.x < b.x || (a.x == b.x && (a.y < b.y || (a.y == b.y && a.z < b.z)));
    return first ? lerp(a, b, k) : lerp(b, a, k);
}
}  // namespace

bool Island::dress() {
    constexpr int kFaces = 14;                      // so many of its faces, or
    const int all = (int)tri_.size(), parts = (all + kFaces - 1) / kFaces;
    if (!dress_) art_rng_.next();
    if (dress_ < parts) dress_faces(art_rng_, dress_ * kFaces, std::min(all, (dress_ + 1) * kFaces));
    else dress_top(art_rng_);
    return dress_++ == parts;
}

void Island::dress_faces(Rng& rng, int from, int to) {
    const int n = ((int)vert_.size() - 2) / 9;      // columns, as shape() laid its corners out
    const int edge = n, foot = 4 * n, under = 7 * n, hub = 9 * n;
    // How far under the grass's hem a corner is, m: the same for every face it is in, so the hem runs on.
    if (!from) {
        art_.clear();
        art_v_.clear();
        art_k_.clear();
        hem_.resize(vert_.size());
        double hang[3 * 16];
        for (int k = 0; k < 3 * n; k++) hang[k] = k % 3 ? rng.in(0.6, 2.6) : rng.in(2.2, 4.6);
        for (int i = 0; i < (int)vert_.size(); i++)
            hem_[(size_t)i] = i < edge || i == hub ? -50 : i < foot ? -hang[i - edge] : i < under ? vert_[(size_t)i].z - vert_[(size_t)(i - 3 * n)].z - hang[i - foot] : 60;
    }
    std::vector<Shape> now, next;
    struct Leaf { Vec3 p, q, r; };
    std::vector<Leaf> todo;
    for (int i = from; i < to; i++) {
        Tri& t = tri_[(size_t)i];
        t.art = (uint16_t)art_.size();
        const Vec3 &a = vert_[t.v[0]], &b = vert_[t.v[1]], &c = vert_[t.v[2]];
        const bool top = dot(t.normal, kUp) > 0.5, side = !top && t.v[0] < under && t.v[1] < under && t.v[2] < under;
        const double most = top ? std::clamp(half_ * 0.12, 2.8, 4.4) : 4.8;
        // The hem as a slope along the face.
        const Vec3 x = unit(b - a), y = cross(t.normal, x);
        const double bx = dot(b - a, x), cx = dot(c - a, x), cy = dot(c - a, y), ha = hem_[t.v[0]], hb = hem_[t.v[1]] - ha, hc = hem_[t.v[2]] - ha;
        const double gx = bx > 1e-9 ? hb / bx : 0, gy = std::fabs(cy) > 1e-9 ? (hc - gx * cx) / cy : 0, g2 = gx * gx + gy * gy;
        const Vec3 slope = x * gx + y * gy;
        todo.assign(1, { a, b, c });
        while (!todo.empty()) {
            const Leaf l = todo.back();
            todo.pop_back();
            const double pq = norm(l.q - l.p), qr = norm(l.r - l.q), rp = norm(l.p - l.r);
            if (std::max({ pq, qr, rp }) > most) {           // its longest side first; an edge asks for the same in both its faces
                if (pq >= qr && pq >= rp) { const Vec3 m = halfway(l.p, l.q); todo.push_back({ l.p, m, l.r }); todo.push_back({ m, l.q, l.r }); }
                else if (qr >= rp) { const Vec3 m = halfway(l.q, l.r); todo.push_back({ l.q, m, l.p }); todo.push_back({ m, l.r, l.p }); }
                else { const Vec3 m = halfway(l.r, l.p); todo.push_back({ l.r, m, l.q }); todo.push_back({ m, l.p, l.q }); }
                continue;
            }
            Shape s;
            s.n = 3;
            s.v[0] = l.p; s.v[1] = l.q; s.v[2] = l.r;
            // As if it leaned a little its own way: cut by hand, though the rock under it is flat.
            const double by = top ? 0.12 : 0.36;
            const Vec3 lean = unit(t.normal + Vec3{ rng.in(-by, by), rng.in(-by, by), rng.in(-by, by) });
            const Vec3 mid = (l.p + l.q + l.r) * (1 / 3.0);
            const float deep = (float)std::clamp(mid.z / high_, 0.0, 1.0);
            const float field = (float)(0.5 + 0.34 * std::sin(mid.x * 0.16 + 1) * std::cos(mid.y * 0.13) + 0.26 * std::sin(mid.x * 0.47 + mid.y * 0.22) * std::cos(mid.y * 0.51));
            const Rgb tone[3] = { mix(lowpoly::kGrass, lowpoly::kMeadow, side ? 0.1f : field), mix(lowpoly::kClay, lowpoly::kEarth, (float)rng.unit()),
                                  mix(lowpoly::kRock, lowpoly::kDeepRock, std::min(1.0f, deep * 1.15f)) };
            // Beds in the rock, a little warmer and paler by turns, that dip as they go round.
            const float bed = (float)std::sin(mid.z * 1.15 + 1.6 * std::sin(mid.x * 0.10) + 1.4 * std::sin(mid.y * 0.12));
            for (int part = 0; part < 3; part++) {
                Shape kept = s, cut;
                if (!side) { if (part != (top ? 0 : 2)) continue; }
                else if (g2 > 1e-9) {
                    const Vec3 h0 = a + slope * ((0 - ha) / g2), h1 = a + slope * ((kEarthM - ha) / g2);
                    if (part > 0) { clip(kept, part == 1 ? h0 : h1, slope, 1, &cut); kept = cut; }
                    if (part < 2 && kept.n) { clip(kept, part == 0 ? h0 : h1, slope, -1, &cut); kept = cut; }
                } else if (part != 2) continue;
                if (kept.n < 3) continue;
                // What the mouths leave of it.
                now.assign(1, kept);
                for (int w = 0; w < n_; w++)
                    for (int e = 0; e < 2; e++) {
                        Vec3 at[kSides + 1], out[kSides + 1];
                        mouth_planes(w, e, at, out);
                        bool beside = false;
                        for (int k = 0; k <= kSides && !beside; k++) {
                            beside = true;
                            for (int m = 0; m < kept.n && beside; m++) beside = dot(kept.v[m] - at[k], out[k]) >= 0;
                        }
                        if (beside) continue;
                        next.clear();
                        for (const Shape& z : now) {
                            const size_t before = next.size();
                            Shape rest = z, piece;
                            for (int k = 0; k <= kSides && rest.n; k++) {
                                clip(rest, at[k], out[k], 1, &piece);
                                if (piece.n) next.push_back(piece);
                                clip(rest, at[k], out[k], -1, &piece);
                                rest = piece;
                            }
                            if (!rest.n) { next.resize(before); next.push_back(z); }
                        }
                        now.swap(next);
                    }
                const Rgb c3 = lowpoly::shade(lowpoly::vary(part == 2 ? mix(tone[2], bed > 0 ? lowpoly::kCut : lowpoly::kClay, 0.20f * std::fabs(bed)) : tone[part], rng, part == 2 ? 0.07 : 0.05), lean);
                for (const Shape& z : now) {
                    double far = 0;
                    for (int i = 1; i < z.n; i++) far = std::max(far, norm(z.v[i] - z.v[0]));
                    art_.push_back({ (uint32_t)art_v_.size(), (uint8_t)z.n, c3, (float)(far * 1.0001) });
                    art_v_.insert(art_v_.end(), z.v, z.v + z.n);
                    // The light goes on from one to the next: worn hollows, and shade under the turf that hangs over.
                    for (int m = 0; m < z.n; m++) {
                        const Vec3& p = z.v[m];
                        const double worn = std::sin(p.x * 0.43 + p.z * 0.31 + 0.7) * std::cos(p.y * 0.39 - p.z * 0.27), under_hem = side ? ha + dot(p - a, slope) : 9;
                        const double k = part == 0 ? (top ? 1 + 0.10 * worn : 1.08 - 0.16 * std::clamp(1 + under_hem / 2.5, 0.0, 1.0))
                                       : part == 1 ? 0.70 + 0.34 * std::clamp(under_hem / kEarthM, 0.0, 1.0)
                                                   : (1 + 0.15 * worn) * (side ? 0.80 + 0.20 * std::clamp((under_hem - kEarthM) / 3.5, 0.0, 1.0) : 1.0);
                        art_k_.push_back((float)k);
                    }
                }
            }
        }
        t.arts = (uint16_t)(art_.size() - t.art);
    }
}

bool Island::top_at(double x, double y, double* z) const {
    for (const Tri& t : tri_) {
        if (dot(t.normal, kUp) < 0.5) continue;
        const Vec3* e[4] = { &vert_[t.v[0]], &vert_[t.v[1]], &vert_[t.v[2]], &vert_[t.v[0]] };
        bool in = false;
        for (int i = 0; i < 3; i++)
            if ((e[i]->y > y) != (e[i + 1]->y > y) && x < e[i]->x + (e[i + 1]->x - e[i]->x) * (y - e[i]->y) / (e[i + 1]->y - e[i]->y)) in = !in;
        if (!in) continue;
        *z = e[0]->z - ((x - e[0]->x) * t.normal.x + (y - e[0]->y) * t.normal.y) / t.normal.z;
        return true;
    }
    return false;
}

void Island::dress_top(Rng& rng) {
    props_.clear();
    shadow_.clear();
    path_.clear();
    fleck_.clear();
    stream_.clear();
    fall_ = -1;
    const double r = half_ - kReachM, room = std::max(0.0, over_m_ - 0.4);     // (nor over the ceiling set)
    const int n = ((int)vert_.size() - 2) / 9;
    auto off_mouths = [&](const Vec3& p) {           // so far from the collar of the nearest
        double least = 1e9;
        for (int w = 0; w < n_; w++)
            for (int e = 0; e < 2; e++) {
                const Vec3 m = tun_[w].mouth(e), o = tun_[w].out[e];
                if (dot(o, kUp) < 0.5 && m.z > 9) continue;      // (far under its edge)
                const Vec3 q{ m.x, m.y, p.z }, far = q + Vec3{ o.x, o.y, 0 } * 8.0;
                least = std::min(least, near_segment(q, far, p) - tun_[w].r - kCollarM);
            }
        return least;
    };
    auto off_shaft = [&](const Vec3& p) {
        double least = 1e9;
        for (int w = 0; w < n_; w++)
            for (int e = 0; e < 2; e++)
                if (dot(tun_[w].out[e], kUp) > 0.5) least = std::min(least, std::hypot(p.x - tun_[w].mouth(e).x, p.y - tun_[w].mouth(e).y));
        return least;
    };
    auto stands = [&](double x, double y, double wide, Vec3* at) {   // room for something so wide there, its whole foot on it
        double z, most = -1e9;
        for (int i = 0; i <= 6; i++) {
            const Vec3 o = i ? along(i * kPi / 3) * wide : Vec3();
            if (!top_at(x + o.x, y + o.y, &z)) return false;
            most = std::max(most, z);
        }
        *at = { x, y, most };
        return off_mouths(*at) > kClearTopM + wide;
    };

    // The stream: from a spring to the middle of a column's edge with no mouth under it, and down that.
    double best = 0;
    int column = -1;
    for (int i = 0; i < n; i++) {
        const Vec3 a = (vert_[(size_t)(n + 3 * i + 1)] + vert_[(size_t)(n + 3 * i + 2)]) * 0.5, b = (vert_[(size_t)(4 * n + 3 * i + 1)] + vert_[(size_t)(4 * n + 3 * i + 2)]) * 0.5;
        double least = 1e9;
        for (int w = 0; w < n_; w++)
            for (int e = 0; e < 2; e++) least = std::min(least, near_segment(a, b, tun_[w].mouth(e)) - tun_[w].r - kCollarM);
        least = std::min(least, off_mouths(a * 0.7)) + rng.unit();
        if (least > best) { best = least; column = i; }
    }
    Vec3 way[9];
    int steps = 0;
    const double wide = std::clamp(r * 0.038, 0.7, 1.35);
    if (column >= 0 && best > wide + 2.5) {
        const Vec3 a = vert_[(size_t)(n + 3 * column + 1)], b = vert_[(size_t)(n + 3 * column + 2)], c = vert_[(size_t)(4 * n + 3 * column + 1)], d = vert_[(size_t)(4 * n + 3 * column + 2)];
        const Vec3 mouth = (a + b) * 0.5, side = unit(b - a), foot = (c + d) * 0.5;
        const double out = std::atan2(mouth.y, mouth.x), len = std::hypot(mouth.x, mouth.y), bow = rng.in(-1, 1);
        for (int i = 0; i <= 8; i++) {
            const double k = i / 8.0, s = len * (0.34 + 0.66 * k), w = std::sin(k * kPi * 1.6 + 0.5) * (1 - k) * (0.10 * r) * (bow > 0 ? 1 : -1);
            Vec3 p = along(out) * s + along(out + kPi / 2) * w;
            if (i == 8) p = mouth;
            else if (!top_at(p.x, p.y, &p.z)) p = lerp(way[std::max(0, steps - 1)], mouth, 0.5);
            if (off_mouths(p) < wide + 1.5) { steps = 0; continue; }   // (it begins past a mouth)
            way[steps++] = p;
        }
        if (steps >= 3) {
            Vec3 l0, r0;
            for (int i = 0; i < steps; i++) {
                const Vec3 d2 = unit(way[std::min(i + 1, steps - 1)] - way[std::max(i - 1, 0)]), across = i == steps - 1 ? side : unit(cross(d2, kUp));
                const double w = wide * (i ? 0.75 + 0.25 * i / (steps - 1) : 0.3) * rng.in(0.9, 1.12);
                Vec3 l1 = way[i] + across * w, r1 = way[i] - across * w;
                if (i == steps - 1 && dot(l1 - r1, l0 - r0) < 0) std::swap(l1, r1);
                if (i < steps - 1) { top_at(l1.x, l1.y, &l1.z); top_at(r1.x, r1.y, &r1.z); }
                if (i) {
                    const Vec3 m0 = lerp(l0, r0, rng.in(0.35, 0.65)), m1 = lerp(l1, r1, rng.in(0.35, 0.65)), bank = (l1 - r1) * 0.22;
                    const Rgb sand = lowpoly::shade(lowpoly::kClay, kUp);
                    stream_.push_back({ { l0 + bank, r0 - bank, r1 - bank, l1 + bank }, lowpoly::vary(sand, rng, 0.05) });
                    stream_.push_back({ { l0, m0, m1, l1 }, lowpoly::shade(lowpoly::vary(lowpoly::kWater, rng, 0.14), kUp) });
                    stream_.push_back({ { m0, r0, r1, m1 }, lowpoly::shade(lowpoly::vary(lowpoly::kWater, rng, 0.14), kUp) });
                }
                l0 = l1;
                r0 = r1;
            }
            for (int i = 0; i < (int)tri_.size() && fall_ < 0; i++) {   // (the second of the two that face is made of)
                const Tri& t = tri_[(size_t)i];
                if (t.v[0] == n + 3 * column + 1 && t.v[1] == 4 * n + 3 * column + 2 && t.v[2] == 4 * n + 3 * column + 1) fall_ = i;
            }
            fall_out_ = unit(cross(side, foot - mouth));
            if (dot(fall_out_, mouth) < 0) fall_out_ = fall_out_ * -1.0;
            fall_side_ = side * wide;
            fall_top_ = mouth;
            fall_foot_ = foot;
        }
    }
    auto off_stream = [&](const Vec3& p) {
        double least = 1e9;
        for (int i = 0; i + 1 < steps; i++) least = std::min(least, near_segment(way[i], way[i + 1], p));
        return least - wide;
    };
    auto apart = [&](const Vec3& p, double wide2) {
        for (int i = 0; i < props_.count(); i++) if (std::hypot(p.x - props_[i].at.x, p.y - props_[i].at.y) < (props_[i].r + wide2) * 0.92) return false;
        return off_stream(p) > wide2 + 0.6;
    };
    auto shadow = [&](const Vec3& at, double w, double h) {      // on the grass, away from the sun
        const Vec3 s = lowpoly::sun(), to = unit(Vec3{ -s.x, -s.y, 0 }), side{ -to.y, to.x, 0 };
        Patch p;
        double z;
        double len = h * 1.05;
        for (int i = 0; i < 4 && !top_at(at.x + to.x * len, at.y + to.y * len, &z); i++) len *= 0.6;
        p.v[0] = at + side * w; p.v[1] = at + to * len; p.v[2] = at - side * w; p.v[3] = at - to * (w * 0.8);
        for (Vec3& v : p.v) if (!top_at(v.x, v.y, &v.z)) return;
        p.c = { 0.09f, 0.15f, 0.17f };
        shadow_.push_back(p);
    };

    auto fits = [&](const Vec3& at, double h) { return h * 1.12 <= over_m_ + at.z; };   // under the ceiling set, chimney and all

    // A hamlet, where there is the most room for it.
    Vec3 green;
    double q = -1e9;
    if (room > 3.2)
        for (int i = 0; i < 60; i++) {
            Vec3 p = along(rng.in(0, 2 * kPi)) * (r * rng.in(0.15, 0.62)), at;
            if (!stands(p.x, p.y, 4, &at)) continue;
            const double w = std::min(off_mouths(at), 16.0) + std::min(off_stream(at), 9.0) + rng.unit();
            if (w > q) { q = w; green = at; }
        }
    const double size = std::clamp(r * 0.078, 1.7, 2.6), tall = std::min(size * 1.75, room / 1.12);
    const int houses = q < -1e8 ? 0 : r > 34 ? 6 : r > 26 ? 5 : r > 20 ? 4 : 3;
    for (int i = 0, made = 0; i < 160 && made < houses; i++) {
        Vec3 p = green + along(rng.in(0, 2 * kPi)) * (made ? rng.in(2.6, 6.5) * size : 0.0), at;
        if (!stands(p.x, p.y, size * 1.25, &at) || off_shaft(at) < kDiveM || !apart(at, size * 1.95) || !fits(at, tall)) continue;
        props_.add(lowpoly::Props::kHouse, at, size, tall * rng.in(0.94, 1.0), std::atan2(green.y, green.x) + kPi / 2 + rng.in(-0.7, 0.7), rng);
        shadow(at, size * 0.95, tall * 1.1);
        if (made++) {
            // A trodden path to it from the first.
            const Vec3 &from = props_[0].at, way2 = at - from, side = unit(cross(way2, kUp));
            const double bow = rng.in(-0.16, 0.16) * norm(way2);
            Vec3 l0, r0;
            for (int k = 0; k <= 6; k++) {
                const Vec3 c = from + way2 * (k / 6.0) + side * (bow * std::sin(k * kPi / 6));
                Vec3 l1 = c + side * (0.42 * rng.in(0.8, 1.2)), r1 = c - side * (0.42 * rng.in(0.8, 1.2));
                if (!top_at(l1.x, l1.y, &l1.z) || !top_at(r1.x, r1.y, &r1.z)) break;
                if (k) path_.push_back({ { l0, r0, r1, l1 }, lowpoly::shade(lowpoly::vary(mix(lowpoly::kClay, lowpoly::kMeadow, 0.25f), rng, 0.07), kUp) });
                l0 = l1;
                r0 = r1;
            }
        }
    }
    // Pines in groves and some alone, bushes and boulders between them; near the shaft only what is low.
    Vec3 grove[5];
    for (Vec3& g : grove) g = along(rng.in(0, 2 * kPi)) * (r * rng.in(0.35, 0.85));
    const int most = (int)std::clamp(r * 1.25, 16.0, 46.0);
    for (int i = 0, made = 0; i < most * 14 && made < most; i++) {
        const bool alone = i % 4 == 0;
        const Vec3 p = alone ? along(rng.in(0, 2 * kPi)) * (r * std::sqrt(rng.in(0.02, 0.92))) : grove[i % 5] + along(rng.in(0, 2 * kPi)) * (r * 0.22 * std::sqrt(rng.unit()));
        const double kind = rng.unit();
        Vec3 at;
        const bool pine = kind < 0.74 && room > 3 && std::hypot(p.x, p.y) > 0;
        const bool round = pine && (alone ? kind < 0.44 : i % 5 == 1 && kind < 0.5);   // (a broad-leaved one)
        const double h = pine ? (round ? 0.78 : 1.0) * std::min(rng.in(0.62, 1.0) * std::clamp(r * 0.24, 4.6, 8.0), room) : std::min(rng.in(0.7, 1.4), std::max(0.4, room));
        const double w = pine ? h * (round ? rng.in(0.36, 0.44) : rng.in(0.25, 0.31)) : h * rng.in(0.7, 1.0);
        if (!stands(p.x, p.y, w * 0.8, &at) || !apart(at, w * 0.85) || (pine && off_shaft(at) < kDiveM) || !fits(at, h)) continue;
        props_.add(round ? lowpoly::Props::kRoundTree : pine ? lowpoly::Props::kPineTree : kind < 0.87 ? lowpoly::Props::kBush : lowpoly::Props::kBoulder, at, w, h, rng.in(0, 2 * kPi), rng);
        shadow(at, w * 0.7, pine ? h : h * 0.7);
        made++;
    }
    // Tufts and flowers, in drifts.
    const int flecks = (int)std::clamp(r * 7, 90.0, 260.0);
    for (int i = 0; i < flecks; i++) {
        const Vec3 p = along(rng.in(0, 2 * kPi)) * (r * std::sqrt(rng.unit()));
        const double drift = std::sin(p.x * 0.31 + 2) * std::cos(p.y * 0.27), a = rng.in(0, 2 * kPi), h = rng.in(0.22, 0.5);
        const bool flower = drift > 0.35 && i % 3;
        Vec3 at = p;
        if (!top_at(p.x, p.y, &at.z) || off_mouths(at) < 1 || off_stream(at) < 0.3 || !fits(at, h)) continue;
        const Vec3 side = along(a) * (flower ? 0.13 : 0.16);
        const Rgb c = flower ? (i % 2 ? Rgb{ 0.95f, 0.88f, 0.62f } : Rgb{ 0.80f, 0.62f, 0.84f }) : lowpoly::shade(lowpoly::vary(i % 2 ? lowpoly::kMeadow : lowpoly::kGrass, rng, 0.22), kUp);
        fleck_.push_back({ { at - side, at + side, at + kUp * h + along(a + 1.3) * (0.3 * h) }, c });
    }
}

void Island::move_art(const Vec3& by) {
    for (Vec3& v : art_v_) v = v + by;
    for (Fleck& f : fleck_) for (Vec3& v : f.v) v = v + by;
    for (auto* l : { &path_, &shadow_, &stream_ })
        for (Patch& p : *l) for (Vec3& v : p.v) v = v + by;
    props_.move(by);
    fall_top_ = fall_top_ + by;
    fall_foot_ = fall_foot_ + by;
}

// ---- the picture

// Where the quad has just gone into it, amber for a moment.
Rgb Island::struck(const Rgb& c, const Vec3& at, double t) const {
    const double since = t - hit_t_;
    if (since > 0.8 || since < 0) return c;
    return mix(c, kWarn, (float)((1 - since / 0.8) * std::clamp(1.4 - norm(at - hit_p_) / 9, 0.0, 0.85)));
}

void Island::paint_face(double t, const Pen& pen, const SceneState& st, int which) const {
    const Tri& f = tri_[(size_t)which];
    const float a = st.covers(0.94f);
    for (int k = f.art; k < f.art + f.arts; k++) {
        const Facet& p = art_[(size_t)k];
        const Vec3* v = &art_v_[p.first];
        Paint{ pen, struck(mix(p.c, lowpoly::kHaze, lowpoly::haze(norm(v[0] - pen.eye()))), v[0], t), a }.shape(v, p.n, &art_k_[p.first], p.far);
    }
    // Its water, once both halves of the face it falls down are there.
    if ((which == fall_ || which == fall_ - 1) && drawn_[(size_t)(which == fall_ ? fall_ - 1 : fall_)] != kSeen) paint_fall(t, pen, st);
}

void Island::paint_top(double, const Pen& pen, const SceneState& st) const {
    const float far = lowpoly::haze(norm(o_ - pen.eye()));
    for (const Patch& p : path_) Paint{ pen, mix(p.c, lowpoly::kHaze, far), st.covers(0.9f) }.shape(p.v, 4);
    for (const Patch& p : stream_) Paint{ pen, mix(p.c, lowpoly::kHaze, far), st.covers(0.94f) }.shape(p.v, 4);
    for (const Patch& p : shadow_) Paint{ pen, p.c, 0.34f }.shape(p.v, 4);
    for (const Fleck& f : fleck_) {
        const float a = (float)std::clamp((60 - norm(f.v[0] - pen.eye())) / 20, 0.0, 1.0);
        if (a > 0) Paint{ pen, f.c, a * st.covers(0.94f) }.shape(f.v, 3);
    }
}

void Island::paint_props(double t, const Pen& pen, const SceneState& st) const {
    props_.draw(pen, st.covers(0.95f));
    paint_smoke(t, pen);
}

void Island::paint_smoke(double t, const Pen& pen) const {
    // Smoke from every other chimney, thin, and gone 4 m up.
    int n = 0;
    for (int i = 0; i < props_.count(); i++) {
        const lowpoly::Props::Prop& p = props_[i];
        if (p.kind != lowpoly::Props::kHouse || n++ % 2) continue;
        const Vec3 from = lowpoly::Props::chimney(p);
        const double d = norm(from - pen.eye());
        if (d < 8 || d > 110) continue;
        const Vec3 x = unit(cross(from - pen.eye(), kUp)), y = unit(cross(x, from - pen.eye()));
        for (int k = 0; k < 5; k++) {
            const double s = std::fmod(t * 0.16 + k * 0.2 + i * 0.37, 1.0), r = 0.16 + 0.55 * s;
            const Vec3 at = from + kUp * (4.0 * s) + along(0.7) * (1.5 * s * s) + along(p.turn) * (0.18 * std::sin(s * 9 + k));
            Vec3 v[6];
            for (int m = 0; m < 6; m++) v[m] = at + x * (r * std::cos(m * kPi / 3 + k)) + y * (r * std::sin(m * kPi / 3 + k));
            Paint{ pen, { 0.82f, 0.82f, 0.86f }, (float)(0.34 * std::min(1.0, s * 6) * (1 - s) * std::min(1.0, (d - 8) / 6)) }.shape(v, 6);
        }
    }
}

// Water down its side, and a little farther, where it is gone in the air.
void Island::paint_fall(double t, const Pen& pen, const SceneState& st) const {
    const double far = norm((fall_top_ + fall_foot_) * 0.5 - pen.eye());
    const Vec3 down = fall_foot_ - fall_top_;
    const double len = norm(down), all = len + 4.5, piece = std::max(1.5, all / 14);
    const float haze = lowpoly::haze(far), cover = st.covers(0.88f);
    auto at = [&](double s, double side) {
        const double k = std::clamp(s, 0.0, all), out = 0.12 + 0.9 * (1 - std::exp(-k / 3));
        return fall_top_ + down * (k / len) + fall_out_ * out + fall_side_ * (side * (1 - 0.02 * k));
    };
    // Strands of it, each running at its own pace, light and dark one after the other without a seam.
    constexpr int kStrands = 5;
    static const double kEdge[kStrands + 1] = { -1, -0.62, -0.18, 0.22, 0.66, 1 };
    static const float kFoamy[kStrands] = { 0.72f, 0.30f, 0.55f, 0.22f, 0.66f };
    const int pieces = (int)(all / piece) + 1;
    for (int h = 0; h < kStrands; h++) {
        auto light = [&](double s) {
            const double w = s * 0.9 - t * (5.0 + 0.5 * (h * 2 % 5)) + h * 2.1;
            return (float)(1 + 0.13 * std::sin(w) + 0.09 * std::sin(w * 2.3 + h));
        };
        const double ragged = h == 0 || h == kStrands - 1 ? 1 : 0;       // (its two sides fray)
        auto fray = [&](double s) { return 1 + ragged * 0.10 * std::sin(s * 1.7 - t * 4 + h); };
        const Rgb c = mix(mix(lowpoly::kWater, lowpoly::kFoam, kFoamy[h]), lowpoly::kHaze, haze);
        for (int i = 0; i < pieces; i++) {
            const double s0 = i * piece, s1 = std::min(all, (i + 1) * piece);
            if (s1 - s0 < 0.01) continue;
            const float gone = (float)std::clamp((all - (s0 + s1) / 2) / 5.0, 0.0, 1.0);
            const double a0 = kEdge[h] * (h ? 1 : fray(s0)), a1 = kEdge[h] * (h ? 1 : fray(s1)), b0 = kEdge[h + 1] * (h ? fray(s0) : 1), b1 = kEdge[h + 1] * (h ? fray(s1) : 1);
            const Vec3 q[4] = { at(s0, a0), at(s0, b0), at(s1, b1), at(s1, a1) };
            const float k[4] = { light(s0), light(s0), light(s1), light(s1) };
            Paint{ pen, c, cover * gone }.shape(q, 4, k);
        }
    }
}

Rgb Island::mouth_colour(const SceneState& st, int which, int end) const {
    const bool lit = run_ < 0 && which == lit_ && end == lit_end_;
    const bool exit = run_ >= 0 ? which == run_ && end != run_end_ : which == lit_ && end != lit_end_;
    return lit || (exit && run_ >= 0) ? st.pal.next : exit ? st.pal.after : lowpoly::kCut;
}

// The hewn stones round a mouth: the lit one's in the accent all over, with a little light round them.
void Island::paint_frame(double t, const Pen& pen, const SceneState& st, int which, int end, float seen) const {
    const Tunnel& u = tun_[which];
    const Vec3 *in = u.wall[end ? u.n - 1 : 0], *rim = u.rim[end];
    const bool strong = run_ < 0 ? which == lit_ && end == lit_end_ : which == run_ && end != run_end_;
    const bool plain = !strong && !(which == lit_ && run_ < 0);
    const float beat = strong ? 0.92f + 0.08f * (float)std::sin(t * 6) : 1;
    Rgb c = mix({ 0, 0, 0 }, mouth_colour(st, which, end), beat);
    if (plain) c = mix(lowpoly::shade(c, u.out[end]), lowpoly::kHaze, lowpoly::haze(norm(u.mouth(end) - pen.eye())));
    // (among models: just behind the stones, which cover the half of it that is on them)
    if (strong) (pen.mesh()->deep ? pen.onto(&pen.stage()->clear, -0.02f) : pen).line(rim, kSides, true, 0.9, 6, 44, c, 0.40f * seen, Pen::kAdd);
    if (dot(pen.eye() - u.mouth(end), u.out[end]) < 0) {   // from inside: a rim round the way out
        Vec3 lip[kSides];
        for (int k = 0; k < kSides; k++) lip[k] = u.mouth(end) + (in[k] - u.mouth(end)) * (plain ? 0.97 : 0.90);
        lowpoly::band(pen, lip, in, kSides, c, 0.95f * seen, 0.14);
        return;
    }
    lowpoly::band(pen, in, rim, kSides, c, (plain ? 0.94f : 0.96f) * seen, plain ? 0.14 : 0.20);
}

}  // namespace ar
