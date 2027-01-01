#include "ar/sky_rock.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "ar/scene.hpp"
#include "ar/solid.hpp"

namespace ar {

using namespace solid;

namespace {
constexpr int kMostColumns = 16;                 // of stone, round it
constexpr double kStepM = 1.0;                    // along a tunnel while it is looked for
constexpr double kFirstPieceM = 3.8;              // of a tunnel's walls
const double kFlat = std::cos(kPi / Island::kSides);   // from a side's middle to its corner

// Its half width and its height, how many tunnels it is to have and has at least.
struct Size { double r, h; int want, least; };
constexpr Size kSizes[] = { { 38, 28, 4, 3 }, { 30, 26, 4, 3 }, { 23, 24, 3, 3 }, { 17.5, 20, 3, 2 }, { 15, 16, 2, 2 } };
constexpr double kLeastHigh = 16;
constexpr int kMostBores = 160, kMostAsked = 3000;   // a shape is given up after so many; and so much work for one picture

// ---- drawing

// A tunnel's wall in the low-poly look: warm rock, a sandy floor, darker the deeper it is.
Rgb cave_rock(const Vec3& n, double day, double cut) {
    const double up = dot(n, kUp);
    const Rgb c = mix(mix(lowpoly::kDeepRock, lowpoly::kRock, 0.35f), lowpoly::kClay, (float)std::clamp(up * 1.3 - 0.2, 0.0, 0.8));
    return mix({ 0.05f, 0.05f, 0.09f }, c, (float)std::clamp((0.62 + 0.2 * up + 1.3 * cut) * (0.35 + 0.65 * day), 0.0, 1.0));
}

// A straight edge, in as many pieces as the lens bends it from here.
void edge(const Pen& pen, const Vec3& a, const Vec3& b, double width_m, float min_px, float max_px, const Rgb& c, float alpha, Pen::Mode mode) {
    const double d = near_segment(a, b, pen.eye());
    if (d > Island::kFarM) return;
    constexpr int kMost = 12;
    const int n = std::clamp((int)std::ceil(norm(b - a) / std::clamp(0.3 * d, 1.0, 16.0)), 1, kMost);
    Vec3 p[kMost + 1];
    float k[kMost + 1];
    for (int i = 0; i <= n; i++) {
        p[i] = a + (b - a) * ((double)i / n);
        k[i] = shown(norm(p[i] - pen.eye()));
    }
    pen.line(p, n + 1, false, width_m, min_px, max_px, c, alpha, mode, k);
}
// The pen for light and for what is seen through, among models drawn by the chip: over what is solid there, if it is not behind it.
Pen glass(const Pen& pen, float nearer = 0.01f) { return pen.mesh()->deep ? pen.onto(&pen.stage()->clear, nearer) : pen; }

// The same all the way round a mouth or a guide ring, its corners joined.
void loop(const Pen& pen, const Vec3* q, double width_m, float min_px, float max_px, const Rgb& c, float alpha, Pen::Mode mode) {
    constexpr int kMost = 5;
    Vec3 p[Island::kSides * kMost];
    float k[Island::kSides * kMost];
    int n = 0;
    for (int i = 0; i < Island::kSides; i++) {
        const Vec3 &a = q[i], &b = q[(i + 1) % Island::kSides];
        const int m = std::clamp((int)std::ceil(norm(b - a) / std::clamp(0.25 * near_segment(a, b, pen.eye()), 0.5, 10.0)), 1, kMost);
        for (int j = 0; j < m; j++, n++) {
            p[n] = a + (b - a) * ((double)j / m);
            k[n] = shown(norm(p[n] - pen.eye()));
        }
    }
    pen.line(p, n, true, width_m, min_px, max_px, c, alpha, mode, k);
}
}  // namespace

// ---- its shape

// Where the ray from a along d meets the triangle, in lengths of d; negative: nowhere ahead.
double Island::meets(const Vec3& a, const Vec3& d, const Vec3& p, const Vec3& q, const Vec3& r) {
    const Vec3 e = q - p, f = r - p, h = cross(d, f);
    const double k = dot(e, h);
    if (std::fabs(k) < 1e-9) return -1;
    const Vec3 s = a - p;
    const double u = dot(s, h) / k;
    if (u < 0 || u > 1) return -1;
    const Vec3 g = cross(s, e);
    const double v = dot(d, g) / k;
    return v < 0 || u + v > 1 ? -1 : dot(f, g) / k;
}

void Island::shape(double r, double h) {
    Rng& dice = host().dice();
    // Columns of stone side by side all the way round, each broken off at a depth of its own: a corner in the cleft between
    // two of them, and two on its face. In from those, on top and underneath, a ring with a corner for each column, and
    // underneath a second one and the lowest point, off to a side.
    const int n = std::clamp((int)std::lround(r / 2.4), 9, kMostColumns);
    const double f2 = dice.in(0, 2 * kPi), f3 = dice.in(0, 2 * kPi), turn = dice.in(0, 2 * kPi);
    auto outline = [&](double a) { return r * (1 + 0.08 * std::cos(2 * a + f2) + 0.06 * std::cos(3 * a + f3)); };
    auto spot = [&](double a, double q, double down) { Vec3 v = along(a) * (outline(a) * q); v.z = h * down; return v; };
    double at[kMostColumns + 1], deep[kMostColumns];
    for (int i = 0; i < n; i++) {
        at[i] = turn + 2 * kPi * (i + dice.in(-0.2, 0.2)) / n;
        deep[i] = dice.in(0.62, 0.86);
    }
    at[n] = at[0] + 2 * kPi;
    const Vec3 hang = along(dice.in(0, 2 * kPi)) * (r * dice.in(0.1, 0.3));
    // On so many levels: 0 the top's ring, 1 its edge, 2 the columns' feet, 3 and 4 underneath; and the top's middle and the lowest point.
    const int top = 0, edge = n, foot = edge + 3 * n, under = foot + 3 * n, last = under + n, hub = last + n, tip = hub + 1;
    vert_.assign((size_t)(tip + 1), Vec3());
    double wide = 0;
    for (int i = 0; i < n; i++) {
        const int before = (i + n - 1) % n;
        const double w = at[i + 1] - at[i], out = dice.in(0.96, 1.05), lean = dice.in(0.90, 0.99), high = dice.in(0.025, 0.075);
        const double cleft = std::min(deep[i], deep[before]) - dice.in(0.03, 0.08);
        const double a[3] = { at[i], at[i] + w * dice.in(0.12, 0.26), at[i] + w * dice.in(0.72, 0.88) };
        for (int k = 0; k < 3; k++) {
            const double q = k ? out + dice.in(-0.015, 0.015) : dice.in(0.89, 0.93);
            vert_[(size_t)(edge + 3 * i + k)] = spot(a[k], q, k ? high + dice.in(-0.012, 0.012) : 0.085);
            vert_[(size_t)(foot + 3 * i + k)] = spot(a[k], k ? out * lean : q * 0.95, k ? deep[i] + dice.in(-0.02, 0.02) : cleft);
        }
        vert_[(size_t)(top + i)] = spot(at[i], dice.in(0.58, 0.72), dice.in(0.0, 0.045));
        vert_[(size_t)(under + i)] = spot(at[i], dice.in(0.56, 0.72), dice.in(0.78, 0.93)) + hang * 0.2;
        vert_[(size_t)(last + i)] = spot(at[i], dice.in(0.2, 0.34), dice.in(0.86, 0.97)) + hang * 0.6;
    }
    vert_[(size_t)hub] = { 0, 0, h * dice.in(0.0, 0.03) };
    vert_[(size_t)tip] = { hang.x, hang.y, h };
    double high = 1e9;
    for (Vec3& v : vert_) { v.z = std::min(v.z, h); wide = std::max(wide, std::hypot(v.x, v.y)); high = std::min(high, v.z); }
    for (Vec3& v : vert_) { v.x *= r / wide; v.y *= r / wide; }   // no wider than asked for
    for (int i = 0; i < foot; i++) vert_[(size_t)i].z -= high;        // the highest of it is its top
    vert_[(size_t)hub].z = std::max(0.0, vert_[(size_t)hub].z - high);

    tri_.clear();
    auto add = [&](int a, int b, int c) {
        Tri t;
        t.v[0] = (uint16_t)a; t.v[1] = (uint16_t)b; t.v[2] = (uint16_t)c;
        const Vec3 &p = vert_[(size_t)a], &q = vert_[(size_t)b], &s = vert_[(size_t)c];
        t.normal = unit(cross(q - p, s - p));
        t.mid = (p + q + s) * (1 / 3.0);
        tri_.push_back(t);
    };
    for (int i = 0; i < n; i++) {
        const int m = (i + 1) % n;
        const int e[4] = { edge + 3 * i, edge + 3 * i + 1, edge + 3 * i + 2, edge + 3 * m }, f[4] = { foot + 3 * i, foot + 3 * i + 1, foot + 3 * i + 2, foot + 3 * m };
        add(hub, top + m, top + i);
        add(top + i, e[1], e[0]); add(top + i, e[2], e[1]); add(top + i, top + m, e[2]); add(top + m, e[3], e[2]);
        for (int k = 0; k < 3; k++) { add(e[k], e[k + 1], f[k + 1]); add(e[k], f[k + 1], f[k]); }
        add(f[0], f[1], under + i); add(f[1], f[2], under + i); add(f[2], under + m, under + i); add(f[2], f[3], under + m);
        add(under + i, under + m, last + m); add(under + i, last + m, last + i);
        add(last + i, last + m, tip);
    }
    bound();
    const Vec3 heart{ 0, 0, h * 0.3 };
    double sense = 0;
    for (const Tri& t : tri_) sense += dot(t.normal, t.mid - heart);
    if (sense < 0)
        for (Tri& t : tri_) t.normal = t.normal * -1.0;
}

void Island::bound() {
    box_.clear();
    for (const Tri& t : tri_) {
        const Vec3 &a = vert_[t.v[0]], &b = vert_[t.v[1]], &c = vert_[t.v[2]];
        const double e = 1e-3;
        box_.push_back({ (float)(std::min({ a.x, b.x, c.x }) - e), (float)(std::max({ a.x, b.x, c.x }) + e), (float)(std::min({ a.y, b.y, c.y }) - e),
                         (float)(std::max({ a.y, b.y, c.y }) + e), (float)(std::min({ a.z, b.z, c.z }) - e) });
    }
}

bool Island::within(const Vec3& p) const {
    // So many of its faces over p: an odd number, and p is in it.
    bool in = false;
    asked_++;
    for (size_t i = 0; i < tri_.size(); i++) {
        const Box& x = box_[i];
        if (p.x < x.x0 || p.x > x.x1 || p.y < x.y0 || p.y > x.y1 || p.z < x.z0) continue;
        const Tri& t = tri_[i];
        const Vec3 &a = vert_[t.v[0]], &b = vert_[t.v[1]], &c = vert_[t.v[2]];
        bool over = false;
        const Vec3* e[4] = { &a, &b, &c, &a };
        for (int i = 0; i < 3; i++)
            if ((e[i]->y > p.y) != (e[i + 1]->y > p.y) && p.x < e[i]->x + (e[i + 1]->x - e[i]->x) * (p.y - e[i]->y) / (e[i + 1]->y - e[i]->y)) over = !over;
        if (!over || std::fabs(t.normal.z) < 1e-9) continue;
        const double z = a.z - ((p.x - a.x) * t.normal.x + (p.y - a.y) * t.normal.y) / t.normal.z;
        if (z < p.z) in = !in;
    }
    return in;
}

// One more tunnel, somewhere through it: where the stone round it is whole but at its two ends,
// clear of the others, and with nothing before its mouths. False: not this one.
bool Island::bore(Kind kind, double r, double h, double over_top) {
    Rng& dice = host().dice();
    if (kind == kShaft && over_top < kOverTopM) return false;
    constexpr int kMost = 128;
    Vec3 p[kMost], d[kMost];
    int n = 0, from = 0;
    const double wide = kind == kShaft ? kShaftM : kTunnelM;
    Vec3 flat;                               // across it, level: the shaft's is the same all along
    // Clear of the others first, which is quickly asked: many places are, about its middle, and once its ends are known all along the one there is.
    auto apart = [&](int a, int b, int step) {
        for (int o = 0; o < n_; o++) {
            const Tunnel& u = tun_[o];
            const double least = wide + u.r + kWallM + 2 * u.r * (1 / kFlat - 1);
            for (int i = std::max(0, a); i <= std::min(n - 1, b); i += step) {
                for (int k = 0; k + 1 < u.n; k++)
                    if (near_segment(u.at[k], u.at[k + 1], p[i]) < least) return false;
                for (int m = 0; m < 2; m++)
                    if (near_segment(u.mouth(m), u.mouth(m) + u.out[m] * 7, p[i]) < least) return false;
            }
        }
        return true;
    };
    bool room = false;
    for (int ask = 0; ask < 40 && !room; ask++) {
        if (kind == kShaft) {
            const double a = dice.in(0, 2 * kPi), bend = dice.in(7.5, 9.0), straight = dice.in(3.0, 5.0);
            const Vec3 way = along(a), side{ -way.y, way.x, 0 };
            flat = side;
            Vec3 at = way * (dice.in(-0.2, 0.55) * r) + side * (dice.in(-0.4, 0.4) * r);
            at.z = -12;
            for (n = 0; n < kMost; n++) {        // down, round, and out a little under level
                const double s = n * kStepM - 12 - straight, k = std::clamp(s / bend, 0.0, kPi / 2 * 0.96);
                d[n] = way * std::sin(k) - kUp * std::cos(k);
                p[n] = at;
                at = at + d[n] * kStepM;
            }
            from = 12 + (int)straight;
        } else {
            double a = dice.in(0, 2 * kPi);
                const double bend = kind == kCurved ? dice.in(45, 75) * kDeg * (dice.next() & 1 ? 1 : -1) : 0, round = dice.in(11, 11 + 0.4 * r);
                if (n_ && dice.unit() < 0.7) {   // beside another, rather than across its way
                    const Tunnel& u = tun_[dice.next() % (uint32_t)n_];
                    const Vec3 w = u.mouth(1) - u.mouth(0);
                    a = std::atan2(w.y, w.x) + dice.in(-0.4, 0.4);
                }
            const double slope = (kind == kSloping ? dice.in(14, 24) : dice.in(0, 5)) * kDeg * (dice.next() & 1 ? 1 : -1);
            const Vec3 way = along(a), side{ -way.y, way.x, 0 };
            Vec3 at = side * (dice.in(-0.62, 0.62) * r) + way * (dice.in(-0.1, 0.1) * r);
            at.z = dice.in(5.0, std::max(5.5, 0.45 * h));
            n = kMost;
            from = kMost / 2;
            const double half = std::fabs(bend) * round / 2;
            auto dir = [&](double s) {
                const Vec3 v = along(a + bend * (half > 0 ? std::clamp(s / half, -1.0, 1.0) : 0.0) / 2) * std::cos(slope);
                return Vec3{ v.x, v.y, -std::sin(slope) };
            };
            p[from] = at;
            d[from] = dir(0);
            for (int i = from + 1; i < n; i++) { p[i] = p[i - 1] + dir((i - 0.5 - from) * kStepM) * kStepM; d[i] = dir((i - from) * kStepM); }
            for (int i = from - 1; i >= 0; i--) { p[i] = p[i + 1] - dir((i + 0.5 - from) * kStepM) * kStepM; d[i] = dir((i - from) * kStepM); }
        }
        room = apart(from - 6, from + 6, 3);
        asked_ += 4 * n_;
    }
    if (!room) return false;
    auto across = [&](int i) { return kind == kShaft ? flat : unit(cross(d[i], kUp)); };
    auto corner = [&](int i, int k, double q) {
        const Vec3 x = across(i), y = cross(x, d[i]);
        const double a = (k + 0.5) * 2 * kPi / kSides;
        return p[i] + x * (std::cos(a) * q) + y * (std::sin(a) * q);
    };
    auto round = [&](int i, double q) { int in = 0; for (int k = 0; k < kSides; k++) in += within(corner(i, k, q)); return in; };
    const double thick = wide / kFlat + 1.1, collar = wide / kFlat + kCollarM;
    if (round(from, thick) < kSides) return false;
    int whole[2] = { from, from }, end[2];
    for (int e = 0; e < 2; e++) {
        const int go = e ? 1 : -1;
        int i = from;
        while (i + go >= 0 && i + go < n && round(i + go, thick) == kSides) i += go;
        whole[e] = i;
        int far = i;
        while (far >= 0 && far < n && (round(far, collar) || within(p[far]))) far += go;
        if (far < 1 || far >= n - 1 || std::abs(far - i) > 6) return false;     // too long a way through its side
        if (dot(d[far], d[i]) < std::cos(2 * kDeg)) return false;                // straight there
        end[e] = far;
        for (int k = far; k >= 0 && k < n && std::abs(k - far) <= 12; k += 2 * go)
            if (within(p[k]) || round(k, wide)) return false;                    // and nothing before its mouth
        for (int k = 0; k < kSides; k++) {
            const Vec3 c = corner(far, k, collar);
            if (std::hypot(c.x, c.y) > r + kReachM || c.z > h || c.z < -std::clamp(over_top, 0.0, kOverTopM - 0.5)) return false;
        }
    }
    if (end[1] - end[0] < 12 || !apart(end[0] - 6, end[1] + 6, 1)) return false;
    Tunnel& u = tun_[n_];
    u = Tunnel();
    u.kind = kind;
    u.r = wide;
    const int steps = end[1] - end[0];
    u.n = std::clamp((int)std::lround(steps * kStepM / kFirstPieceM) + 1, 4, kMostAt);
    for (int i = 0; i < u.n; i++) {
        const double at = end[0] + (double)steps * i / (u.n - 1);
        const int a = std::min(n - 2, (int)at);
        u.at[i] = lerp(p[a], p[a + 1], at - a);
        const Vec3 way = unit(lerp(d[a], d[a + 1], at - a)), x = kind == kShaft ? flat : unit(cross(way, kUp)), y = cross(x, way);
        const bool mouth = i == 0 || i == u.n - 1;
        for (int k = 0; k < kSides; k++) {   // hewn: no nearer than its clear radius, but not even
            const double an = (k + 0.5) * 2 * kPi / kSides, q = wide / kFlat * (mouth ? 1.0 : dice.in(1.0, 1.1));
            u.wall[i][k] = u.at[i] + x * (std::cos(an) * q) + y * (std::sin(an) * q);
        }
    }
    for (int e = 0; e < 2; e++) {
        u.out[e] = d[end[e]] * (e ? 1.0 : -1.0);
        inner_[n_][e] = p[whole[e]];
        for (int k = 0; k < kSides; k++) {
            u.rim[e][k] = corner(end[e], k, collar);
            // Wider towards the rock, as if it had been left standing when the rest was hewn away; straight back where that would miss it.
            // (Where the way back goes in and out of it, as over its edge, straight back to where it is in for good: that is cut out, below.)
            const double deep = std::abs(end[e] - whole[e]) * kStepM + 0.5;
            for (const double flare : { 0.6, 0.3, 0.0 }) {
                const Vec3 back = unit(unit(u.rim[e][k] - u.mouth(e)) * flare - u.out[e]);
                double s = 0;
                int met = 0;
                for (const Tri& t : tri_) {
                    const double m = meets(u.rim[e][k], back, vert_[t.v[0]], vert_[t.v[1]], vert_[t.v[2]]);
                    if (m < 0 || m > deep * 1.2) continue;
                    met++;
                    s = std::max(s, m);
                }
                u.foot[e][k] = u.rim[e][k] + back * (met ? s : deep);
                if (met == 1) break;
            }
        }
    }
    n_++;
    return true;
}

// Round a mouth's collar, and behind it.
void Island::mouth_planes(int which, int e, Vec3 at[kSides + 1], Vec3 out[kSides + 1]) const {
    const Tunnel& u = tun_[which];
    const Vec3 m = u.mouth(e);
    for (int k = 0; k < kSides; k++) {
        at[k] = u.rim[e][k];
        out[k] = unit(cross(u.rim[e][(k + 1) % kSides] - u.rim[e][k], u.out[e]));
        if (dot(at[k] - m, out[k]) < 0) out[k] = out[k] * -1.0;
    }
    at[kSides] = inner_[which][e];
    out[kSides] = u.out[e] * -1.0;
}

// The mouths out of its faces: each face in the pieces that are left of it, each edge likewise.
void Island::cut() {
    piece_.clear();
    piece_v_.clear();
    edge_.clear();
    std::vector<Shape> now, next;
    for (Tri& t : tri_) {
        Shape whole;
        whole.n = 3;
        for (int i = 0; i < 3; i++) whole.v[i] = vert_[t.v[i]];
        now.assign(1, whole);
        for (int w = 0; w < n_; w++)
            for (int e = 0; e < 2; e++) {
                Vec3 at[kSides + 1], out[kSides + 1];
                mouth_planes(w, e, at, out);
                bool beside = false;         // (most faces are nowhere near it)
                for (int k = 0; k <= kSides && !beside; k++) {
                    beside = true;
                    for (int i = 0; i < 3 && beside; i++) beside = dot(whole.v[i] - at[k], out[k]) >= 0;
                }
                if (beside) continue;
                next.clear();
                for (const Shape& s : now) {
                    const size_t before = next.size();
                    Shape rest = s, part;
                    for (int k = 0; k <= kSides && rest.n; k++) {
                        clip(rest, at[k], out[k], 1, &part);
                        if (part.n) next.push_back(part);
                        clip(rest, at[k], out[k], -1, &part);
                        rest = part;
                    }
                    if (!rest.n) { next.resize(before); next.push_back(s); }   // (it is not in the mouth at all)
                }
                now.swap(next);
            }
        t.first = (uint16_t)piece_.size();
        for (const Shape& s : now) {
            piece_.push_back({ (uint32_t)piece_v_.size(), (uint8_t)s.n });
            piece_v_.insert(piece_v_.end(), s.v, s.v + s.n);
        }
        t.n = (uint16_t)(piece_.size() - t.first);
    }
    join();
    std::vector<std::pair<uint32_t, int>> side;    // every face's three, the two of one edge next to each other
    for (int a = 0; a < (int)tri_.size(); a++)
        for (int i = 0; i < 3; i++) {
            const uint32_t p = tri_[(size_t)a].v[i], q = tri_[(size_t)a].v[(i + 1) % 3];
            side.push_back({ std::min(p, q) << 16 | std::max(p, q), a });
        }
    std::sort(side.begin(), side.end());
    for (size_t z = 0; z + 1 < side.size(); z++) {
        if (side[z].first != side[z + 1].first) continue;
        const int a = side[z].second, b = side[z + 1].second;
        const uint32_t p = side[z].first >> 16, q = side[z].first & 0xffff;
        std::vector<std::pair<double, double>> left{ { 0, 1 } }, still;
        const Vec3 A = vert_[(size_t)p], D = vert_[(size_t)q] - A;
        for (int w = 0; w < n_; w++)
            for (int e = 0; e < 2; e++) {
                Vec3 at[kSides + 1], out[kSides + 1];
                mouth_planes(w, e, at, out);
                double lo = 0, hi = 1;
                for (int k = 0; k <= kSides; k++) {
                    const double f = dot(A - at[k], out[k]), g = dot(D, out[k]);
                    if (std::fabs(g) < 1e-12) { if (f > 0) hi = -1; continue; }
                    if (g > 0) hi = std::min(hi, -f / g); else lo = std::max(lo, -f / g);
                }
                if (hi <= lo) continue;
                still.clear();
                for (const auto& s : left) {
                    if (lo > s.first) still.push_back({ s.first, std::min(lo, s.second) });
                    if (hi < s.second) still.push_back({ std::max(hi, s.first), s.second });
                }
                left = still;
            }
        for (const auto& s : left)
            if (s.second - s.first > 1e-3) edge_.push_back({ A + D * s.first, A + D * s.second, { (int16_t)a, (int16_t)b } });
    }
    by_face_.clear();
    for (int a = 0; a < (int)tri_.size(); a++) {
        Tri& t = tri_[(size_t)a];
        t.edge = (uint16_t)by_face_.size();
        for (size_t e = 0; e < edge_.size(); e++)
            if (edge_[e].f[0] == a || edge_[e].f[1] == a) by_face_.push_back((uint16_t)e);
        t.edges = (uint16_t)(by_face_.size() - t.edge);
    }
    order_.reserve(tri_.size());
    cone_.reserve(tri_.size());
    drawn_.assign(tri_.size(), 0);
}

// A corner of one piece on the side of another becomes a corner of that one too: bent by the lens, they would part there.
void Island::join() {
    std::vector<Piece> piece;
    std::vector<Vec3> v;
    for (Tri& t : tri_) {
        int with[4] = { (int)(&t - tri_.data()), -1, -1, -1 }, n = 1;
        for (int b = 0; b < (int)tri_.size() && n < 4; b++) {   // itself and its neighbours, where either is cut
            if (tri_[(size_t)b].n < 2 && t.n < 2) continue;
            int same = 0;
            for (int i = 0; i < 9; i++) same += tri_[(size_t)b].v[i / 3] == t.v[i % 3];
            if (same == 2) with[n++] = b;
        }
        const uint16_t first = (uint16_t)piece.size();
        for (int k = t.first; k < t.first + t.n; k++) {
            const Piece& p = piece_[(size_t)k];
            Shape s;
            for (int i = 0; i < p.n; i++) {
                const Vec3 a = piece_v_[p.first + (size_t)i], d = piece_v_[p.first + (size_t)((i + 1) % p.n)] - a;
                const double l = norm(d);
                double on[16];
                int m = 0;
                for (int w = 0; w < n && l > 1e-6; w++) {
                    const Tri& o = tri_[(size_t)with[w]];
                    if (o.n < 2 && t.n < 2) continue;
                    for (uint32_t q = piece_[o.first].first, end = piece_[(size_t)(o.first + o.n - 1)].first + piece_[(size_t)(o.first + o.n - 1)].n; q < end && m < 16; q++) {
                        const Vec3 r = piece_v_[q] - a;
                        const double g = dot(r, d) / l;
                        if (g < 1e-4 || g > l - 1e-4 || norm(r - d * (g / l)) > 1e-4) continue;
                        bool known = false;
                        for (int z = 0; z < m; z++) known |= std::fabs(on[z] - g) < 1e-4;
                        if (!known) on[m++] = g;
                    }
                }
                std::sort(on, on + m);
                if (s.n < kMostSides) s.v[s.n++] = a;
                for (int z = 0; z < m && s.n < kMostSides; z++) s.v[s.n++] = a + d * (on[z] / l);
            }
            piece.push_back({ (uint32_t)v.size(), (uint8_t)s.n });
            v.insert(v.end(), s.v, s.v + s.n);
        }
        t.first_new = first;
    }
    for (Tri& t : tri_) t.first = t.first_new;
    piece_.swap(piece);
    piece_v_.swap(v);
}

// ---- where a place is

int Island::tunnel_at(const Vec3& p, double wider) const {
    for (int i = 0; i < n_; i++) {
        const Tunnel& u = tun_[i];
        if (dot(p - u.mouth(0), u.out[0]) > 0 || dot(p - u.mouth(1), u.out[1]) > 0) continue;
        for (int k = 0; k + 1 < u.n; k++)
            if (near_segment(u.at[k], u.at[k + 1], p) <= u.r + wider) return i;
    }
    return -1;
}

bool Island::in_stone(const Vec3& p) const { return up_ && within(p) && tunnel_at(p) < 0; }

// ---- the play

void Island::none() {
    models_.reset();
    host().rise().none();
    up_ = low_field_ = stuck_ = placed_ = crowded_ = false;
    n_ = 0;
    lit_ = run_ = last_ = -1;
    hit_t_ = pull_t_ = -1e9;
}

Island::Put Island::put(const Step& s, const Field& f, bool* no_room) {
    WorldHost& game = host();
    Rng& dice = game.dice();
    indoors_ = f.room.on;
    if (indoors_) return kNoPlace;
    // Never round the quad, nor right before it: that place again when it is clear of it, or another.
    auto by_quad = [&](const Vec3& c, double half) { return near_segment(s.b, s.b + Vec3{ s.v.x, s.v.y, 0 }, { c.x, c.y, s.b.z }) < half + kClearM; };
    if (placed_ && by_quad(o_, half_)) placed_ = false;
    if (!placed_) {
        dress_ = -1;
        crowded_ = false;
        const double least = f.low + kOverLowM;
        low_field_ = f.top() - least < kLeastHigh;
        *no_room = false;
        if (low_field_) return kNoPlace;
        const double ahead = Game::way_of(s);
        double best = -1e9, floor = 0;
        Vec3 at;
        for (int k = big_; k < (int)std::size(kSizes) && best < -1e8 && !crowded_; k++) {
            const double half = kSizes[k].r + kReachM;
            auto high = [&](const Vec3& c, double* low) {   // over the highest ground under it, as far as that is known
                double rise = f.rise(c);
                for (int i = 0; i < 8; i++) rise = std::max(rise, f.rise(c + along(i * kPi / 4) * half));
                *low = least + rise;
                return f.top() - *low >= kSizes[k].h;
            };
            auto better = [&](const Vec3& c, double q) {
                double low;
                if (q <= best || !high(c, &low)) return;
                if (by_quad(c, half)) crowded_ = true;           // (rather that than a smaller one)
                else { best = q; at = c; floor = low; size_ = k; half_ = half; }
            };
            if (f.bounded()) {
                Vec3 spot[60];
                const int n = f.play.spots(dice, half + Area::kFenceM, f.home, kHomeM + half, spot, 60);
                for (int i = 0; i < n; i++) better(spot[i], game.rate(s, f, spot[i], 35 + half, 65 + half, last_at_));
            }
            for (int i = 0; i < 60 && !f.bounded(); i++) {
                const double off = dice.in(-1, 1) * (i < 30 ? 60 * kDeg : kPi);
                const Vec3 c = s.b + along(ahead + off) * dice.in(30 + half, 70 + half);
                if (!f.inside(c, half + 2) || f.out(c) < kHomeM + half) continue;
                double lo, hi;
                better(c, (f.flown.at(c, &lo, &hi) ? 3 : 0) - std::fabs(off) + dice.unit());
            }
        }
        if (best < -1e8) {
            *no_room = f.bounded() && !crowded_;
            return kNoPlace;
        }
        high_ = kSizes[size_].h;
        o_ = { at.x, at.y, -(floor + high_) };
        last_at_ = { at.x, at.y, 0 };
        placed_ = true;
        tries_ = bores_ = 0;
    }
    // Shapes, and in each tunnel after tunnel until it has all it is to have; no more of that for one picture than it has time for.
    const Size& z = kSizes[size_];
    const double over = f.top() - -o_.z;
    for (asked_ = 0; dress_ < 0;) {
        if (asked_ > kMostAsked) return kNotYet;
        if (!bores_) {
            n_ = 0;
            bent_ = false;
            shape(z.r, z.h);
        }
        const Kind kind = size_ < 3 && bores_ < 20 && !n_ ? kShaft : bores_ % 4 == 0 ? kSloping : bores_ % 4 == 1 && bent_ ? kStraight : kCurved;
        if (bore(kind, z.r, z.h, over)) bent_ |= kind == kSloping || kind == kCurved;
        const bool all = n_ == z.want;
        if (++bores_ < kMostBores && !all) continue;
        bores_ = 0;
        // (Asking for less the longer it takes.)
        const int least = std::max(tries_ < 60 ? z.least : 2, z.want - tries_ / 3);
        tries_++;
        if (n_ < least || !bent_) continue;
        cut();
        over_m_ = over;
        dress_ = 0;
        art_rng_ = dice;
        return kNotYet;
    }
    if (!dress()) return kNotYet;
    dress_ = -1;
    // From here on where it hangs.
    const Vec3 sun = unit({ -0.35, 0.5, -0.8 });
    for (Vec3& v : vert_) v = v + o_;
    bound();
    for (Vec3& v : piece_v_) v = v + o_;
    move_art(o_);
    for (Edge& e : edge_) { e.a = e.a + o_; e.b = e.b + o_; }
    for (Tri& t : tri_) {
        t.mid = t.mid + o_;
        t.light = (float)std::clamp(0.34 + 0.6 * dot(t.normal, sun) + dice.in(-0.07, 0.07), 0.03, 0.9);
    }
    for (int i = 0; i < n_; i++) {
        Tunnel& u = tun_[i];
        for (int k = 0; k < u.n; k++) {
            u.at[k] = u.at[k] + o_;
            for (Vec3& v : u.wall[k]) v = v + o_;
        }
        for (int e = 0; e < 2; e++)
            for (int k = 0; k < kSides; k++) { u.rim[e][k] = u.rim[e][k] + o_; u.foot[e][k] = u.foot[e][k] + o_; }
    }
    lit_ = run_ = last_ = -1;
    stuck_ = false;
    up_ = true;
    models_.reset();
    game.rise().put(s.t, middle(), half_, -bottom(), -top());
    quad_ = s.b;
    return kDone;
}

// Another entrance: not of the tunnel just flown, and rather one that is seen from here. The shaft is flown down.
void Island::light_next() {
    Rng& dice = host().dice();
    int pick = -1, end = 0;
    double best = -1e9;
    for (int i = 0; i < n_; i++)
        for (int e = 0; e < (tun_[i].kind == kShaft ? 1 : 2); e++) {
            if (n_ > 1 && i == lit_) continue;
            const double q = dice.unit() * (lit_ < 0 ? 0.3 : 1.6) + (tun_[i].kind == kShaft && lit_ >= 0 ? 0.5 : dot(unit(quad_ - tun_[i].mouth(e)), tun_[i].out[e])) - (i == last_ ? 1 : 0);
            if (q > best) { best = q; pick = i; end = e; }
        }
    lit_ = pick;
    lit_end_ = end;
}

void Island::watch(const Step& s, const Field&) {
    quad_ = s.b;
    if (!rising().there(s.b)) { stuck_ = true; run_ = -1; return; }   // (it is still coming up here; and round a quad that is there is no hit)
    // Into stone: in the rock, and by the GPS's margin in no tunnel nor before a mouth.
    const Vec3 mid = middle(), d = s.b - s.a;
    const double len = norm(d);
    if (std::hypot(s.b.x - mid.x, s.b.y - mid.y) < half_ + len + 2 && std::fabs(s.b.z - mid.z) < high_ / 2 + len + 8) {
        auto clear = [&](const Vec3& p) {
            if (tunnel_at(p, Game::kMarginM) >= 0) return true;
            for (int i = 0; i < n_; i++)
                for (int e = 0; e < 2; e++)
                    if (near_segment(tun_[i].mouth(e), tun_[i].mouth(e) + tun_[i].out[e] * 6, p) < tun_[i].r + Game::kMarginM) return true;
            return false;
        };
        const int n = std::clamp((int)std::ceil(len / 0.5), 1, 24);
        bool stone = false;
        for (int i = 1; i <= n && !stone; i++) {
            const Vec3 p = s.a + d * ((double)i / n);
            if (!within(p) || clear(p)) continue;
            stone = true;
            if (stuck_) continue;
            hit_t_ = s.t;
            hit_p_ = p;
            run_ = -1;
            into_rock(s);
        }
        stuck_ = stone;
    } else {
        stuck_ = false;
    }
    // In at a mouth, and out at one.
    for (int i = 0; i < n_ && !stuck_; i++) {
        const Tunnel& u = tun_[i];
        for (int e = 0; e < 2; e++) {
            double k;
            if (!through(u.mouth(e), u.out[e], u.r + Game::kMarginM, s.a, s.b, &k)) continue;
            const double tc = s.t0 + (s.t - s.t0) * k;
            if (dot(d, u.out[e]) < 0) { run_ = i; run_end_ = e; continue; }
            const bool whole = run_ == i && run_end_ != e;
            run_ = -1;
            if (!whole) continue;            // turned round in it
            const bool lit = i == lit_ && e != lit_end_;
            last_ = i;
            through_tunnel(s, i, lit, tc);
        }
    }
    // Down the shaft so fast that the bend out of it is missed (0.3 s to start, then 2 g).
    if (run_ >= 0 && tun_[run_].kind == kShaft && run_end_ == 0) {
        const double sink = s.v.z, left = tun_[run_].mouth(1).z - s.b.z;
        if (sink > 6 && left < sink * 0.3 + sink * sink / (2 * 2 * 9.81)) pull_t_ = s.t;
    }
}

int Island::ways_on(Vec3* out, int max) const {
    if (!up_ || max < 1 || lit_ < 0) return 0;
    if (rising().waiting()) { out[0] = middle(); return 1; }
    out[0] = run_ >= 0 ? tun_[run_].mouth(1 - run_end_) : tun_[lit_].mouth(lit_end_);
    if (max < 2) return 1;
    out[1] = middle();
    return 2;
}

// ---- the picture

Rgb Island::stone(const SceneState& st, double light, const Vec3& at, double t, float warm) const {
    const Rgb dark = mix({ 0.014f, 0.016f, 0.02f }, st.pal.ground, 0.25f), pale = mix({ 0.62f, 0.64f, 0.66f }, st.pal.other, 0.5f);
    const Rgb c = mix(dark, mix(pale, { 0.70f, 0.58f, 0.38f }, warm), (float)std::clamp(light, 0.0, 1.0) * 0.72f);
    const double since = t - hit_t_;
    if (since > 0.8 || since < 0) return c;
    const double k = (1 - since / 0.8) * std::clamp(1.4 - norm(at - hit_p_) / 9, 0.0, 0.85);
    return mix(c, kWarn, (float)k);
}

// A stretch of a tunnel's walls, those that face the camera.
void Island::walls(double t, const Pen& pen, const SceneState& st, const Tunnel& u, int seg, const Clip* c) const {
    const Vec3 eye = pen.eye(), mid = (u.at[seg] + u.at[seg + 1]) * 0.5;
    const double deep = std::min(norm(mid - u.mouth(0)), norm(mid - u.mouth(1)));   // daylight comes in at both ends
    const double day = 0.34 + 0.66 * std::exp(-deep / 7);
    for (int k = 0; k < kSides; k++) {
        const int m = (k + 1) % kSides;
        const Vec3 q[4] = { u.wall[seg][k], u.wall[seg][m], u.wall[seg + 1][m], u.wall[seg + 1][k] };
        const Vec3 face = (q[0] + q[1] + q[2] + q[3]) * 0.25;
        for (int half = 0; half < 2; half++) {
            Shape s;
            s.n = 3;
            s.v[0] = q[0]; s.v[1] = q[half + 1]; s.v[2] = q[half + 2];
            Vec3 n = unit(cross(s.v[1] - s.v[0], s.v[2] - s.v[0]));
            if (dot(mid - s.v[0], n) < 0) n = n * -1.0;
            if (dot(eye - s.v[0], n) <= 0) continue;
            if (c) {
                Shape part;
                for (int i = 0; i < c->n && s.n; i++) { clip(s, c->eye, c->normal[i], 1, &part); s = part; }
                if (!s.n) continue;
            }
            const double cut = 0.07 * ((k * 5 + seg * 3 + half) % 4 - 1.5);
            float light_at[kMostSides];                       // (not one flat colour each: worn, and darker by turns)
            for (int i = 0; i < s.n && st.low_poly(); i++) {
                const Vec3 p = s.v[i] - u.mouth(0);
                light_at[i] = 1 + 0.17f * (float)(std::sin(p.x * 1.1 + p.z * 0.7) * std::cos(p.y * 1.3 - p.z * 0.5));
            }
            const double light = (0.4 + 0.32 * dot(n, kUp) + cut) * day;
            Paint{ pen, st.low_poly() ? struck(cave_rock(n, day, cut), face, t) : stone(st, light, face, t), st.covers(st.low_poly() ? 0.92f : 0.8f) }.shape(s.v, s.n, st.low_poly() ? light_at : nullptr);
        }
    }
}

// The same as a part of a model, but for what hit it (stone's and struck()'s).
void Island::wall_model(const Tunnel& u, int seg, const SceneState& st, bool low, Parts* out) const {
    const Vec3 mid = (u.at[seg] + u.at[seg + 1]) * 0.5;
    const double deep = std::min(norm(mid - u.mouth(0)), norm(mid - u.mouth(1))), day = 0.34 + 0.66 * std::exp(-deep / 7);
    for (int k = 0; k < kSides; k++) {
        const int m = (k + 1) % kSides;
        const Vec3 q[4] = { u.wall[seg][k], u.wall[seg][m], u.wall[seg + 1][m], u.wall[seg + 1][k] };
        for (int half = 0; half < 2; half++) {
            const Vec3 v[3] = { q[0], q[half + 1], q[half + 2] };
            Vec3 n = unit(cross(v[1] - v[0], v[2] - v[0]));
            if (dot(mid - v[0], n) < 0) n = n * -1.0;
            const double cut = 0.07 * ((k * 5 + seg * 3 + half) % 4 - 1.5);
            float light_at[3];
            for (int i = 0; i < 3; i++) {
                const Vec3 p = v[i] - u.mouth(0);
                light_at[i] = 1 + 0.17f * (float)(std::sin(p.x * 1.1 + p.z * 0.7) * std::cos(p.y * 1.3 - p.z * 0.5));
            }
            out->shape(v, 3, n, { low ? cave_rock(n, day, cut) : stone(st, (0.4 + 0.32 * dot(n, kUp) + cut) * day, v[0], -1e9), 1, low ? light_at : nullptr });
        }
    }
}

// The guide ring there: bright ones run on through the lit tunnel, the way it is to be flown.
void Island::rings(double t, const Pen& pen, const SceneState& st, int which, int seg, const Clip* c) const {
    const Tunnel& u = tun_[which];
    if (seg < 1 || seg > u.n - 2 || seg % 2) return;
    const bool run = which == run_, on = run || which == lit_;
    if (c && !on) return;                    // (another tunnel's are seen from inside it)
    const int from = run ? run_end_ : lit_end_, at = from ? u.n - 1 - seg : seg;
    const double wave = std::fmod(t * 1.6 - at * 0.16 + 100, 1.0);
    const float light = on ? 0.5f + 0.5f * (float)std::max(0.0, 1 - wave * 2.5) : 0.35f;
    if (st.low_poly()) {                     // a rib of stone round it, painted in the lit one
        if (!on) return;
        Vec3 q[kSides], r[kSides];
        for (int k = 0; k < kSides; k++) { q[k] = u.at[seg] + (u.wall[seg][k] - u.at[seg]) * 0.99; r[k] = u.at[seg] + (u.wall[seg][k] - u.at[seg]) * 0.92; }
        for (int k = 0; k < kSides; k++) {
            const int m = (k + 1) % kSides;
            Shape s, part;
            s.n = 4;
            s.v[0] = q[k]; s.v[1] = q[m]; s.v[2] = r[m]; s.v[3] = r[k];
            for (int i = 0; c && i < c->n && s.n; i++) { clip(s, c->eye, c->normal[i], 1, &part); s = part; }
            const Rgb tone = mix(st.pal.next, { 0, 0, 0 }, 0.55f - 0.5f * light + 0.08f * (float)(k * 3 % 4));
            Paint{ pen, tone, 0.95f }.shape(s.v, s.n);
        }
        return;
    }
    if (!c) {
        Vec3 q[kSides];
        for (int k = 0; k < kSides; k++) q[k] = u.at[seg] + (u.wall[seg][k] - u.at[seg]) * 0.96;
        const Pen g = glass(pen);
        if (on && st.day) loop(g, q, 0.16, 2.6f, 14, st.pal.ground, 0.55f, Pen::kOver);
        loop(g, q, on ? 0.08 : 0.04, on ? 1.8f : 1.2f, on ? 9 : 4, on ? st.pal.next : st.pal.other, light, Pen::kAdd);
        return;
    }
    for (int k = 0; k < kSides; k++) {
        Vec3 a = u.at[seg] + (u.wall[seg][k] - u.at[seg]) * 0.96, b = u.at[seg] + (u.wall[seg][(k + 1) % kSides] - u.at[seg]) * 0.96;
        bool in = true;
        for (int i = 0; i < c->n && in; i++) {
            const double da = dot(a - c->eye, c->normal[i]), db = dot(b - c->eye, c->normal[i]);
            if (da < 0 && db < 0) in = false;
            else if (da < 0) a = a + (b - a) * (da / (da - db));
            else if (db < 0) b = b + (a - b) * (db / (db - da));
        }
        if (!in) continue;
        if (on && st.day) edge(pen, a, b, 0.16, 2.6f, 14, st.pal.ground, 0.55f, Pen::kOver);
        edge(pen, a, b, on ? 0.08 : 0.04, on ? 1.8f : 1.2f, on ? 9 : 4, on ? st.pal.next : st.pal.other, light, Pen::kAdd);
    }
}

// The rock is between them.
bool Island::hidden(const Vec3& eye, const Vec3& p) const {
    const Vec3 d = p - eye;
    const double l = norm(d);
    const float x = (float)d.x, y = (float)d.y, z = (float)d.z, far = (float)l;
    for (size_t i = 0; i < cones_.size(); i++) {   // (the faces this side of it, each seen from here as a round one: most are elsewhere)
        const Cones& c = cones_[i];
        const I4 in = c.x * x + c.y * y + c.z * z >= c.cosine * far;
        if (!any4(in)) continue;
        for (size_t j = 0; j < 4 && i * 4 + j < cone_.size(); j++) {
            if (!in[j]) continue;
            const Tri& t = tri_[(size_t)cone_[i * 4 + j].what];
            const double k = meets(eye, d, vert_[t.v[0]], vert_[t.v[1]], vert_[t.v[2]]);
            if (k > 0 && k < 0.99) return true;
        }
    }
    return false;
}

// One side of the cut stone round a mouth.
void Island::collar(double t, const Pen& pen, const SceneState& st, int which, int end, int k) const {
    const Tunnel& u = tun_[which];
    const int m = (k + 1) % kSides;
    const Vec3 q[4] = { u.rim[end][k], u.rim[end][m], u.foot[end][m], u.foot[end][k] };
    const Vec3 mid = (q[0] + q[1]) * 0.5;
    const Vec3 n = unit(mid - u.mouth(end));
    if (dot(pen.eye() - mid, n) <= 0) return;
    if (hidden(pen.eye(), mid)) return;
    if (st.low_poly()) {
        const Rgb made = mix(lowpoly::kCut, mouth_colour(st, which, end), 0.12f);
        Paint{ pen, struck(mix(lowpoly::shade(made, n), lowpoly::kHaze, lowpoly::haze(norm(mid - pen.eye()))), mid, t), st.covers(0.94f) }.shape(q, 4);
        return;
    }
    Paint{ pen, stone(st, 0.34 + 0.4 * dot(n, kUp) + 0.05 * (k % 3 - 1), mid, t), st.covers(0.86f) }.shape(q, 4);
    edge(glass(pen), q[0], q[3], 0.03, 1.0f, 3, st.pal.after, 0.35f, Pen::kAdd);
}

// The light round a mouth.
void Island::frame(double t, const Pen& pen, const SceneState& st, int which, int end, float seen) const {
    if (st.low_poly()) { paint_frame(t, pen, st, which, end, seen); return; }
    const Tunnel& u = tun_[which];
    const Vec3* in = u.wall[end ? u.n - 1 : 0];
    const bool lit = run_ < 0 && which == lit_ && end == lit_end_;
    const bool exit = run_ >= 0 ? which == run_ && end != run_end_ : which == lit_ && end != lit_end_;
    const Rgb c = lit || (exit && run_ >= 0) ? st.pal.next : exit ? st.pal.after : st.pal.other;
    const float beat = lit ? 0.85f + 0.15f * (float)std::sin(t * 6) : exit ? 0.9f : 0.55f;
    const bool strong = lit || (exit && run_ >= 0);
    const Pen g = glass(pen);
    if (strong && st.day) loop(g, in, 0.4, 4.5f, 22, st.pal.ground, 0.6f * seen, Pen::kOver);
    loop(g, in, strong ? 0.2 : 0.09, strong ? 2.8f : 1.5f, strong ? 14 : 6, c, beat * seen, Pen::kAdd);
    if (seen >= 1) loop(g, u.rim[end], strong ? 0.07 : 0.04, 1.2f, strong ? 6 : 4, c, beat * 0.6f, Pen::kAdd);
}

// A mouth from before it: what is seen of its tunnel through it, and the stone and the light round it.
void Island::mouth(double t, const Pen& pen, const SceneState& st, int which, int end) const {
    const Tunnel& u = tun_[which];
    const Vec3 eye = pen.eye(), m = u.mouth(end);
    const Vec3* in = u.wall[end ? u.n - 1 : 0];
    if (dot(eye - m, u.out[end]) <= 0) return;
    const Vec3 cam = pen.to_camera(m);
    if (cam.z < 0 && norm(cam) > 12) return;             // behind the camera
    Clip c;
    c.eye = eye;
    c.n = kSides;
    for (int k = 0; k < kSides; k++) {
        c.normal[k] = unit(cross(in[k] - eye, in[(k + 1) % kSides] - eye));
        if (dot(m - eye, c.normal[k]) < 0) c.normal[k] = c.normal[k] * -1.0;
    }
    for (int i = u.n - 2; i >= 0; i--) {
        const int seg = end ? u.n - 2 - i : i;
        walls(t, pen, st, u, seg, &c);
        rings(t, pen, st, which, end ? seg + 1 : seg, &c);
    }
    if (st.low_poly()) {
        paint_frame(t, pen, st, which, end, 1);
        return;
    }
    const bool lit = run_ < 0 && which == lit_ && end == lit_end_;
    const Rgb face = stone(st, 0.42 + 0.3 * dot(u.out[end], kUp) + (lit ? 0.1 : 0), m, t);
    const Paint paint{ pen, lit ? mix(face, st.pal.next, 0.3f) : face, 0.88f };
    for (int k = 0; k < kSides; k++) {
        const int o = (k + 1) % kSides;
        const Vec3 q[4] = { in[k], in[o], u.rim[end][o], u.rim[end][k] };
        paint.shape(q, 4);
    }
    frame(t, pen, st, which, end, 1);
}

Vec3 Island::over(int which, int end) const {
    const Tunnel& u = tun_[which];
    const double side = std::hypot(u.out[end].x, u.out[end].y);   // 0: it opens upwards
    return u.mouth(end) + u.out[end] * 0.6 + kUp * (0.6 + (u.r + kCollarM) * side);
}

// The arrow over the lit entrance, down at it.
void Island::pointer(double t, const Pen& pen, const SceneState& st, float seen) const {
    const double d = norm(over(lit_, lit_end_) - pen.eye());
    const float near = (float)std::clamp((d - 6) / 6, 0.0, 1.0) * seen;
    if (near <= 0) return;
    const double s = std::clamp(d * 0.05, 2.4, 7.0);
    const Vec3 tip = over(lit_, lit_end_) + kUp * (0.18 * s * (1 + std::sin(t * 5)));
    Vec3 x = cross(kUp, pen.eye() - tip);
    if (norm(x) < 1e-6) return;
    x = unit(x);
    for (int pass = 0; pass < 2; pass++) {   // dark, and the light on it
        const double g = pass ? 0 : 0.09 * s;
        const Paint p{ pen, pass ? st.pal.next : st.pal.ground, (pass ? 0.95f : 0.7f) * near };
        const Vec3 head[3] = { tip - kUp * (g * 1.6), tip + kUp * (0.5 * s + g) + x * (0.46 * s + g * 1.8), tip + kUp * (0.5 * s + g) - x * (0.46 * s + g * 1.8) };
        const Vec3 stem[4] = { tip + kUp * (0.5 * s) + x * (0.16 * s + g), tip + kUp * (s + g) + x * (0.16 * s + g), tip + kUp * (s + g) - x * (0.16 * s + g), tip + kUp * (0.5 * s) - x * (0.16 * s + g) };
        p.shape(head, 3);
        p.shape(stem, 4);
        if (pass && st.low_poly()) {         // cut: its far half in the shade
            const Paint dark{ pen, mix(st.pal.next, { 0, 0, 0 }, 0.32f), 0.95f * near };
            const Vec3 h2[3] = { head[0], tip + kUp * (0.5 * s), head[2] }, s2[4] = { tip + kUp * (0.5 * s), tip + kUp * s, stem[2], stem[3] };
            dark.shape(h2, 3);
            dark.shape(s2, 4);
        }
    }
}

void Island::draw_island(double t, const Pen& bare, const SceneState& st) const {
    if (!up_) return;
    if (rising().waiting()) {
        rising().marker(bare, t, st);
        if (bare.stage()) modelled(bare, st);                // (they are made meanwhile)
        return;
    }
    const Pen pen = rising().pen(bare, t, st);
    const Vec3 eye = pen.eye();
    if (norm(middle() - eye) < kFarM) {
        int in = tunnel_at(eye, 0.2);
        const bool deep = within(eye);
        if (in < 0 && deep) in = tunnel_at(eye, Game::kMarginM);
        if (pen.stage() && modelled(pen, st) && (in >= 0 || !deep)) {   // (until they are made, as without)
            draw_models(t, bare, pen, st, in);
        } else if (in >= 0) {
            // In a tunnel: nothing but its walls is in the way of the picture.
            const Tunnel& u = tun_[in];
            int here = 0;
            double least = 1e9;
            for (int k = 0; k + 1 < u.n; k++) {
                const double d = near_segment(u.at[k], u.at[k + 1], eye);
                if (d < least) { least = d; here = k; }
            }
            frame(t, pen, st, in, 0, 1);
            frame(t, pen, st, in, 1, 1);
            for (int k = 0; k < here; k++) { walls(t, pen, st, u, k, nullptr); rings(t, pen, st, in, k + 1, nullptr); }
            for (int k = u.n - 2; k > here; k--) { walls(t, pen, st, u, k, nullptr); rings(t, pen, st, in, k, nullptr); }
            walls(t, pen, st, u, here, nullptr);
        } else if (deep) {
            // In the stone: only its edges, so that the way out is seen.
            for (const Edge& e : edge_) edge(pen, e.a, e.b, 0.05, 1.2f, 4, kWarn, 0.35f, Pen::kAdd);
            for (int i = 0; i < n_; i++)
                for (int e = 0; e < 2; e++) frame(t, pen, st, i, e, 0.6f);
        } else {
            order_.clear();
            cone_.clear();
            for (int i = 0; i < (int)tri_.size(); i++) {
                const Tri& f = tri_[(size_t)i];
                drawn_[(size_t)i] = kAway;
                if (dot(eye - f.mid, f.normal) <= 0) continue;
                Cone c;
                c.way = unit(f.mid - eye);
                c.what = (int16_t)i;
                c.cosine = 1;
                for (uint16_t v : f.v) c.cosine = std::min(c.cosine, dot(c.way, unit(vert_[v] - eye)));
                c.cosine -= 1e-5;
                cone_.push_back(c);
            }
            cones_.assign((cone_.size() + 3) / 4, Cones{ all4(0), all4(0), all4(0), all4(2) });
            for (size_t i = 0; i < cone_.size(); i++) {
                Cones& c = cones_[i / 4];
                c.x[i % 4] = (float)cone_[i].way.x;
                c.y[i % 4] = (float)cone_[i].way.y;
                c.z[i % 4] = (float)cone_[i].way.z;
                c.cosine[i % 4] = (float)cone_[i].cosine;
            }
            // Those of them that a nearer column is before are left out.
            for (const Cone& c : cone_) {
                const Tri& f = tri_[(size_t)c.what];
                if (st.low_poly()) {                 // (out of the picture: the water down one of them hangs out over it)
                    double r2 = 0;
                    for (uint16_t v : f.v) r2 = std::max(r2, dot(vert_[v] - f.mid, vert_[v] - f.mid));
                    if (pen.misses(f.mid, std::sqrt(r2) + (c.what == fall_ || c.what == fall_ - 1 ? 7.0 : 1.0))) { drawn_[(size_t)c.what] = kBehind; continue; }
                }
                bool seen = !hidden(eye, f.mid);
                for (int k = 0; k < 3 && !seen; k++) seen = !hidden(eye, lerp(vert_[f.v[k]], f.mid, 0.12)) || !hidden(eye, lerp(lerp(vert_[f.v[k]], vert_[f.v[(k + 1) % 3]], 0.5), f.mid, 0.12));
                drawn_[(size_t)c.what] = seen ? kSeen : kBehind;
                if (seen) order_.push_back({ norm(f.mid - eye), c.what });
            }
            std::sort(order_.begin(), order_.end(), [](const Item& a, const Item& b) { return a.far > b.far; });
            // The mouths: those behind the rock before its faces, those on this side after them.
            Item at[kTunnels * 2];
            bool behind[kTunnels * 2];
            int m = 0;
            for (int i = 0; i < n_ * 2; i++) {
                const Vec3 c = tun_[i / 2].mouth(i % 2);
                behind[i] = dot(eye - c, tun_[i / 2].out[i % 2]) <= 0 || hidden(eye, c);   // (or its stone goes away from here)
                at[m++] = { norm(c - eye), (int16_t)i };
            }
            std::sort(at, at + m, [](const Item& a, const Item& b) { return a.far > b.far; });
            auto mouths = [&](bool which) {
                for (int i = 0; i < m; i++) {
                    const int w = at[i].what;
                    if (behind[w] != which) continue;
                    for (int k = 0; k < kSides; k++) collar(t, pen, st, w / 2, w % 2, k);
                    if (!which) mouth(t, pen, st, w / 2, w % 2);
                }
            };
            mouths(true);
            // (On its top: seen from over it after its faces, from under its edge before them: those hide their feet.)
            const bool over_it = st.low_poly() && -eye.z > top() - 0.06 * high_;
            if (st.low_poly() && !over_it) paint_props(t, pen, st);
            const bool lit_hides = run_ < 0 && lit_ >= 0 && behind[lit_ * 2 + lit_end_];
            for (const Item& o : order_) {
                const Tri& f = tri_[(size_t)o.what];
                if (st.low_poly()) { paint_face(t, pen, st, o.what); drawn_[(size_t)o.what] = kDrawn; continue; }
                const Paint paint{ pen, stone(st, f.light, f.mid, t, (float)std::clamp((dot(f.normal, kUp) - 0.5) * 1.6, 0.0, 0.7)), st.covers(0.86f) };
                for (int k = 0; k < f.n; k++) {
                    const Piece& p = piece_[(size_t)(f.first + k)];
                    paint.shape(&piece_v_[p.first], p.n);
                }
                drawn_[(size_t)o.what] = kDrawn;
                // Its edges, each once both its faces are there: brighter where the rock ends against what is behind it.
                for (int k = 0; k < f.edges; k++) {
                    const Edge& e = edge_[by_face_[(size_t)(f.edge + k)]];
                    const int other = e.f[0] == o.what ? e.f[1] : e.f[0];
                    const bool rim = drawn_[(size_t)other] == kAway;
                    if (drawn_[(size_t)other] == kSeen || (!rim && norm((e.a + e.b) * 0.5 - eye) > 50)) continue;   // (from afar the light on them is enough)
                    edge(pen, e.a, e.b, rim ? 0.07 : 0.035, rim ? 1.5f : 1.0f, rim ? 6 : 3, rim ? st.pal.after : mix(st.pal.other, st.pal.after, 0.4f), rim ? 0.6f : 0.16f, Pen::kAdd);
                }
            }
            if (over_it) paint_top(t, pen, st);
            mouths(false);
            if (over_it) paint_props(t, pen, st);
            if (lit_hides) frame(t, pen, st, lit_, lit_end_, 0.4f);   // on its other side: seen through it, faintly
            if (run_ < 0 && lit_ >= 0) pointer(t, pen, st, lit_hides ? 0.45f : 1);
        }
        if (lit_ >= 0 && (run_ < 0 || in < 0)) {
            const Vec3 to = run_ < 0 ? tun_[lit_].mouth(lit_end_) : tun_[run_].mouth(1 - run_end_);
            if (!pen.sees(to, 40) && !rising().running()) pen.arrow(pen.to_camera(to), st.pal.next, st.pal.ground, 70, 40);
        }
    }
}

bool Island::label_lit(const Pen& pen, const SceneState& st, Scene* out, const char* text) const {
    if (!up_ || lit_ < 0 || run_ >= 0 || out->labels >= Scene::kLabels || !rising().over()) return false;
    const Vec3 tip = over(lit_, lit_end_);
    const double far = norm(tip - pen.eye());
    double u, v;
    if (far < 14 || far > 160 || !pen.point(tip + kUp * (std::clamp(far * 0.05, 2.4, 7.0) * 1.55), &u, &v) || !pen.lens().inside(u, v)) return false;
    if (v < 215 * pen.scale() && std::fabs(u - pen.lens().w / 2.0) < 420 * pen.scale()) return false;   // (the score is there)
    Label& l = out->label[out->labels++];
    l.x = (float)u;
    l.y = (float)(v - 14 * pen.scale());
    l.colour = st.pal.text;
    l.alpha = (float)std::clamp((far - 14) / 6, 0.0, 1.0);
    std::snprintf(l.text, sizeof(l.text), "%s", text);
    return true;
}

// ---- the game

void SkyRock::begin(double) {
    none();
    far_ = false;
    last_through_ = -1;
    last_t_ = lit_t_ = rock_t_ = pass_t_ = -1e9;
    score_ = chain_ = passed_ = lit_passed_ = hits_ = 0;
}

void SkyRock::end(double) {
    best_ = std::max(best_, score_);
    take_down();
}

std::string SkyRock::best_text() const { return best_ ? std::to_string(best_) + " POINTS" : std::string(); }

void SkyRock::fly(const Step& s, const Field& f) {
    far_ = f.far(s.b);
    if (up_) { watch(s, f); return; }
    if (far_ || s.t < look_t_) return;
    const Put did = put(s, f, &no_room_);
    if (did == kDone) light_next();
    else if (did == kNoPlace) look_t_ = s.t + kLookS;
}

void SkyRock::into_rock(const Step& s) {
    if (s.t - rock_t_ > 1) {
        hits_++;
        cue(Cue::kCrash);
        flash(s.t, false, "INTO THE ROCK");
    }
    rock_t_ = s.t;
    chain_ = 0;
}

void SkyRock::through_tunnel(const Step& s, int which, bool lit, double tc) {
    if (!lit && which == last_through_ && tc - last_t_ < kSameS) { last_t_ = tc; return; }
    last_through_ = which;
    last_t_ = pass_t_ = tc;
    passed_++;
    const Kind kind = tunnel(which).kind;
    int points = kOtherPoints;
    if (lit) {
        chain_ = tc - lit_t_ <= kChainS ? std::min(chain_ + 1, kMostChain) : 1;
        lit_t_ = tc;
        lit_passed_++;
        points = points_of(kind) * chain_;
        light_next();
    }
    const bool best = best_ > 0 && score_ <= best_ && score_ + points > best_;
    score_ += points;
    cue(best ? Cue::kBest : lit && chain_ > 1 ? Cue::kBonus : lit ? Cue::kPoint : Cue::kPass);
    static const char* const kName[4] = { "TUNNEL", "SLOPE", "CURVE", "SHAFT" };
    if (lit && chain_ > 1) flash(s.t, true, "%s +%d  x%d", kName[kind], points, chain_);
    else flash(s.t, true, "%s +%d", lit ? kName[kind] : "TUNNEL", points);
}

int SkyRock::targets(Vec3* out, int max) const { return ways_on(out, max); }

void SkyRock::draw(double t, const Pen& pen, const SceneState& st) const {
    draw_island(t, pen, st);
    if (!up_ || !wave_.waiting()) draw_streaks(wave_.pen(pen, t, st), t - pass_t_, st);
}

void SkyRock::labels(double t, const Pen& pen, const SceneState& st, Scene* out) const {
    if (lit_ < 0) return;
    static const char* const kName[4] = { "STRAIGHT", "SLOPING", "CURVED", "SHAFT" };
    const int times = chain_ > 0 && t - lit_t_ < kChainS ? std::min(chain_ + 1, kMostChain) : 1;
    const Kind kind = tunnel(lit_).kind;
    char text[sizeof(Label::text)];
    std::snprintf(text, sizeof(text), "%s %d", kName[kind], points_of(kind) * times);
    label_lit(pen, st, out, text);
}

void SkyRock::say(double t, GameText* o) const {
    if (!flying_) {
        if (summing(t)) {
            std::snprintf(o->title, sizeof(o->title), "FLOATING ISLAND %d", score_);
            std::snprintf(o->sub, sizeof(o->sub), "%d %s  %d LIT  %d %s   BEST %d", passed_, passed_ == 1 ? "TUNNEL" : "TUNNELS", lit_passed_, hits_, hits_ == 1 ? "HIT" : "HITS",
                          std::max(best_, score_));
        } else {
            std::snprintf(o->title, sizeof(o->title), "FLOATING ISLAND");
            std::snprintf(o->sub, sizeof(o->sub), "TAKE OFF: AN ISLAND WITH TUNNELS COMES UP AHEAD");
        }
        return;
    }
    if (pull_out(t)) {
        std::snprintf(o->title, sizeof(o->title), "PULL OUT");
        std::snprintf(o->sub, sizeof(o->sub), "THE SHAFT BENDS OUT TO THE SIDE");
        o->warn = true;
        return;
    }
    std::snprintf(o->title, sizeof(o->title), up_ ? "FLOATING ISLAND %d" : "FLOATING ISLAND", score_);
    if (indoors()) {
        std::snprintf(o->sub, sizeof(o->sub), "NOT INDOORS");
        o->warn = true;
    } else if (low_field()) {
        std::snprintf(o->sub, sizeof(o->sub), "NO ROOM UNDER THE CEILING SET");
        o->warn = true;
    } else if (say_place(far_, o)) {
    } else if (!up_) {
        std::snprintf(o->sub, sizeof(o->sub), crowded() ? "FLY CLEAR: IT COMES UP WHERE YOU ARE" : "LOOKING FOR ROOM");
    } else if (running() >= 0) {
        std::snprintf(o->sub, sizeof(o->sub), "%s", running() == lit_ && run_end() == lit_end_ ? "ON THROUGH TO THE EXIT" : "NOT THE LIT WAY: ON THROUGH");
    } else if (lit_ >= 0) {
        static const char* const kName[4] = { "STRAIGHT TUNNEL", "SLOPING TUNNEL", "CURVED TUNNEL", "SHAFT, FROM THE TOP" };
        const double left = kChainS - (t - lit_t_);
        const Kind k = tunnel(lit_).kind;
        if (chain_ > 0 && left > 0) {
            std::snprintf(o->sub, sizeof(o->sub), "LIT: %s   x%d NOW", kName[k], std::min(chain_ + 1, kMostChain));
            o->bar = (float)std::clamp(left / kChainS, 0.0, 1.0);
        } else {
            std::snprintf(o->sub, sizeof(o->sub), "LIT: %s", kName[k]);
        }
    }
}

}  // namespace ar
