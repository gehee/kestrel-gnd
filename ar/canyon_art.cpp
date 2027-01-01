// Sky Canyon's picture: its cells cut into facets, each with its colour and light, once, as it is made;
// the trees and houses on it; and what is seen of all that from where the eye is, painted from the farthest on.
#include "ar/canyon.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "ar/scene.hpp"
#include "ar/solid.hpp"
#include "ar/stage.hpp"

namespace ar {

using namespace solid;
using namespace lowpoly;

namespace {
constexpr double kPropFarM = 46.0;                // from here on a tree is a few facets
constexpr Rgb kSand{ 0.74f, 0.62f, 0.46f }, kWarmRock{ 0.70f, 0.53f, 0.43f }, kShade{ 0.33f, 0.29f, 0.36f };

// A direction along the ground as a figure that goes up all the way round, 0 to 4: no angle worked out.
inline float round_of(float x, float y) {
    const float p = y / (std::fabs(x) + std::fabs(y) + 1e-12f);
    return x < 0 ? 2 - p : y < 0 ? 4 + p : p;
}
// The directions of the bins' middles, a metre long.
struct Rays {
    float x[720], y[720];
    Rays() {
        for (int i = 0; i < 720; i++) {
            const float p = (i + 0.5f) / 180.0f;
            const float u = p < 2 ? 1 - p : p - 3, v = p < 1 ? p : p < 3 ? 2 - p : p - 4, l = std::hypot(u, v);
            x[i] = u / l;
            y[i] = v / l;
        }
    }
};
const Rays& rays() { static const Rays r; return r; }
}  // namespace

// ---- made once

void Gorge::build(int from, int to) {
    Rng& rng = lay_;
    for (int which = from; which < to; which++) {
        Cell& c = cell_[(size_t)which];
        if (c.n < 3 || (!c.land() && !c.bed)) continue;
        Stack st;
        st.cell = (int16_t)which;
        st.x = (float)c.x;
        st.y = (float)c.y;
        double r = 0;
        for (int k = 0; k < c.n; k++) r = std::max(r, std::hypot(corner_[(size_t)c.corner[k]].x - c.x, corner_[(size_t)c.corner[k]].y - c.y));
        st.r = (float)r;
        st.z0 = 1e9f;
        st.z1 = -1e9f;
        auto point = [&](int k, int i) -> const Vec3& { return line_[(size_t)(corner_[(size_t)c.corner[k % c.n]].first + i)]; };
        auto at = [&](int k, int kind) { return (int)corner_[(size_t)c.corner[k % c.n]].at[kind]; };
        auto put = [&](const Vec3& a, const Vec3& b, const Vec3& d, const Vec3& way, const Rgb& base, float ka, float kb, float kd, double lean) {
            Facet f;
            f.v[0] = a; f.v[1] = b; f.v[2] = d;
            const Vec3 x = cross(b - a, d - a);
            if (norm(x) < 1e-6) return;                // (nothing of it)
            f.normal = unit(x);
            if (dot(f.normal, way) < 0) f.normal = f.normal * -1.0;
            f.k[0] = ka; f.k[1] = kb; f.k[2] = kd;
            f.c = shade(vary(base, rng, 0.055), unit(f.normal + Vec3{ rng.in(-lean, lean), rng.in(-lean, lean), rng.in(-lean, lean) }));
            f.far = (float)(std::max(norm(b - a), norm(d - a)) * 1.0001);
            f.water = 0;
            facet_.push_back(f);
        };
        const Vec3 heart{ c.x, c.y, 0 };
        auto worn = [](const Vec3& p) { return (float)(1 + 0.13 * std::sin(p.x * 0.43 + p.z * 0.31 + 0.7) * std::cos(p.y * 0.39 - p.z * 0.27)); };
        // A wall down one side of it, from one corner's points to the next one's.
        auto wall = [&](int side, int i0, int i1, int j0, int j1, float dark, bool river) {
            const Vec3 mid = (Vec3{ corner_[(size_t)c.corner[side]].x + corner_[(size_t)c.corner[(side + 1) % c.n]].x, corner_[(size_t)c.corner[side]].y + corner_[(size_t)c.corner[(side + 1) % c.n]].y, 0 }) * 0.5;
            const Vec3 out = mid - heart;
            const double top = river ? c.bed_top : (-point(side, at(side, kTop)).z - point(side + 1, at(side + 1, kTop)).z) / 2;
            auto light = [&](const Vec3& p) { return dark * worn(p) * (float)(1.04 - 0.34 * std::clamp((top + p.z) / 26, 0.0, 1.0)); };
            int i = i0, j = j0;
            while (i < i1 || j < j1) {
                const Vec3 &a = point(side, i), &b = point(side + 1, j);
                // The next of the two that is the higher one, as a part of its way down.
                const double za = point(side, i0).z, zb = point(side + 1, j0).z, la = std::max(1e-6, point(side, i1).z - za), lb = std::max(1e-6, point(side + 1, j1).z - zb);
                const bool left = j >= j1 || (i < i1 && (point(side, i + 1).z - za) / la <= (point(side + 1, j + 1).z - zb) / lb);
                const Vec3& d = left ? point(side, i + 1) : point(side + 1, j + 1);
                const double h = -(a.z + b.z + d.z) / 3, deep = top - h;
                Rgb base;
                if (!river && deep < 1.15) base = mix(kGrass, kEarth, (float)std::clamp(deep * 0.75, 0.15, 0.8));
                else {
                    // Beds in the rock, warmer and paler by turns, that dip as they go.
                    const float bed = (float)std::sin(h * 0.95 + 1.6 * std::sin(mid.x * 0.05) + 1.4 * std::sin(mid.y * 0.06));
                    base = mix(kWarmRock, kRock, (float)std::clamp(0.25 + deep / 40, 0.0, 0.7));
                    base = mix(base, bed > 0 ? kCut : kClay, 0.30f * std::fabs(bed));
                    base = mix(base, kDeepRock, (float)std::clamp((deep - 10) / 26, 0.0, 0.6));
                    if (river) base = mix(base, kDeepRock, 0.25f);
                }
                put(a, b, d, out, base, light(a), light(b), light(d), 0.30);
                left ? i++ : j++;
            }
        };
        auto close = [&](Slab* s, int kind_top, int kind_under, double z_top, double z_under) {
            s->n = (uint16_t)(facet_.size() - s->first);
            s->cell = (int16_t)which;
            s->z0 = 1e9f; s->z1 = -1e9f;
            for (uint32_t i = s->first; i < s->first + s->n; i++)
                for (const Vec3& v : facet_[i].v) { s->z0 = std::min(s->z0, (float)-v.z); s->z1 = std::max(s->z1, (float)-v.z); }
            s->in0 = (float)z_under;
            s->in1 = (float)z_top;
            for (int k = 0; k < c.n; k++) {
                const int a = at(k, kind_top), b = at(k, kind_under);
                s->in1 = std::min(s->in1, (float)-point(k, a).z);
                s->in0 = std::max(s->in0, (float)-point(k, b).z);
                Vec3 p = point(k, a);
                double least = 1e9;
                for (int i = a; i <= b; i++) {            // (the farthest in of its points)
                    const Vec3& q = point(k, i);
                    const double d = std::hypot(q.x - c.x, q.y - c.y);
                    if (d < least) { least = d; p = q; }
                }
                s->px[k] = (float)p.x;
                s->py[k] = (float)p.y;
                s->hi[k] = (float)-point(k, a).z;
                s->lo[k] = (float)-point(k, b).z;
            }
            st.z0 = std::min(st.z0, s->z0);
            st.z1 = std::max(st.z1, s->z1);
            const int16_t id = (int16_t)slab_.size();
            slab_.push_back(*s);
            (st.slab[0] < 0 ? st.slab[0] : st.slab[1]) = id;
        };
        auto mean = [&](int kind) { double h = 0; for (int k = 0; k < c.n; k++) h -= point(k, at(k, kind)).z; return h / c.n; };
        auto lid = [&](int kind, double z, bool up, auto&& paint) {   // its top or its underside: round its middle
            const Vec3 m{ c.x, c.y, -z };
            for (int k = 0; k < c.n; k++) paint(m, point(k, at(k, kind)), point(k + 1, at(k + 1, kind)), up ? kUp : kUp * -1.0);
        };
        if (c.land()) {
            Slab s;
            s.first = (uint32_t)facet_.size();
            const bool over = c.roofed();
            const int own = over ? kRoofAt : kUnder;
            for (int k = 0; k < c.n; k++) {
                const Cell& o = cell_[(size_t)c.next[k]];
                const int m = k + 1;
                if (!o.land()) wall(k, at(k, kTop), at(k, own), at(m, kTop), at(m, own), 1, false);
                else if (!over && o.roofed()) {
                    // Between the neighbour's roof and its floor, by the points the two corners have for those. A
                    // corner may have none: where four cells meet in one place (the cells along a tunnel are laid
                    // alike to both sides of it) this cell's corner there is not the neighbour's, and was never told
                    // of a roof. Then there is no wall on this side - never one from at() -1, which is the last point
                    // of some other corner, anywhere in the canyon.
                    const int to2 = o.fill == kTunnel ? kFloorAt : kUnder;
                    const int a0 = at(k, kRoofAt), a1 = at(k, to2), b0 = at(m, kRoofAt), b1 = at(m, to2);
                    if (a0 < 0 || a1 < 0 || b0 < 0 || b1 < 0) continue;
                    wall(k, a0, a1, b0, b1, o.fill == kTunnel ? 0.70f : 0.82f, false);
                }
            }
            // Underneath.
            const double low = over ? std::max((double)c.roof, mean(kRoofAt)) + 0.4 : std::max(low_, std::min((double)c.under, mean(kUnder)) - (c.fill == kSpire ? 1.5 : 0.6));
            lid(own, low, false, [&](const Vec3& a, const Vec3& b, const Vec3& d, const Vec3& way) {
                put(a, b, d, way, over ? mix(kWarmRock, kShade, 0.45f) : mix(kDeepRock, kWarmRock, 0.25f), over ? 0.80f : 0.92f, worn(b) * (over ? 0.86f : 0.9f), worn(d) * (over ? 0.86f : 0.9f), 0.22);
            });
            // And its top: grass, but where it is steep, or a spire's.
            const double peak = std::min(high_ - 0.1, 0.4 * c.top + 0.6 * mean(kTop) + 0.15);
            const double top = std::max(peak, (over ? (double)low : (double)low) + 1.5);
            lid(kTop, top, true, [&](const Vec3& a, const Vec3& b, const Vec3& d, const Vec3& way) {
                const Vec3 m = (a + b + d) * (1 / 3.0);
                const double steep = std::fabs(unit(cross(b - a, d - a)).z);
                const float field = (float)std::clamp(0.45 + 0.4 * std::sin(m.x * 0.12 + 1) * std::cos(m.y * 0.10) + 0.3 * std::sin(m.x * 0.35 + m.y * 0.2), 0.0, 1.0);
                const Rgb g = mix(kGrass, kMeadow, field);
                const Rgb base = steep < 0.70 ? mix(kWarmRock, kCut, 0.2f) : steep < 0.82 ? mix(g, kClay, 0.35f) : g;
                put(a, b, d, way, base, 1.02f, worn(b), worn(d), 0.10);
            });
            close(&s, kTop, own, top, low);
            c.top = (float)top;                          // (what stands on it stands here)
        }
        if (c.fill == kTunnel) {                         // the tunnel's floor, down to where the land ends
            Slab s;
            s.first = (uint32_t)facet_.size();
            for (int k = 0; k < c.n; k++) {
                const Cell& o = cell_[(size_t)c.next[k]];
                if (!o.land() || o.fill == kSpan) wall(k, at(k, kFloorAt), at(k, kUnder), at(k + 1, kFloorAt), at(k + 1, kUnder), 0.92f, false);
            }
            const double low = std::max(low_, std::min((double)c.under, mean(kUnder)) - 0.6), top = mean(kFloorAt);
            lid(kUnder, low, false, [&](const Vec3& a, const Vec3& b, const Vec3& d, const Vec3& way) { put(a, b, d, way, mix(kDeepRock, kWarmRock, 0.25f), 0.92f, worn(b) * 0.9f, worn(d) * 0.9f, 0.22); });
            lid(kFloorAt, top, true, [&](const Vec3& a, const Vec3& b, const Vec3& d, const Vec3& way) { put(a, b, d, way, mix(kSand, kClay, 0.5f), 0.74f, 0.74f * worn(b), 0.74f * worn(d), 0.12); });
            close(&s, kFloorAt, kUnder, top, low);
        }
        if (c.bed) {
            Slab s;
            s.first = (uint32_t)facet_.size();
            for (int k = 0; k < c.n; k++)
                if (!cell_[(size_t)c.next[k]].bed) wall(k, at(k, kBedTop), at(k, kBedUnder), at(k + 1, kBedTop), at(k + 1, kBedUnder), 0.95f, true);
            const double low = std::max(low_, mean(kBedUnder) - 0.8);
            lid(kBedUnder, low, false, [&](const Vec3& a, const Vec3& b, const Vec3& d, const Vec3& way) { put(a, b, d, way, mix(kDeepRock, kWarmRock, 0.2f), 0.92f, worn(b) * 0.9f, worn(d) * 0.9f, 0.22); });
            // Its top cut along the river's sides: water, a strip of sand, and turf.
            struct V { Vec3 p; double s, off; };
            const V mid{ { c.x, c.y, -(bed_at(c.s) + std::clamp((std::fabs(c.off) - river_ - 0.3) * 0.45, 0.0, 1.0) * 0.8) }, c.s, c.off };
            for (int k = 0; k < c.n; k++) {
                const Corner &p = corner_[(size_t)c.corner[k]], &q = corner_[(size_t)c.corner[(k + 1) % c.n]];
                const V whole[3] = { mid, { point(k, at(k, kBedTop)), p.s, p.off }, { point(k + 1, at(k + 1, kBedTop)), q.s, q.off } };
                const double edge[4] = { -river_ - 0.9, -river_, river_, river_ + 0.9 };
                for (int part = 0; part < 5; part++) {
                    V v[8], w[8];
                    int n = 3;
                    std::copy(whole, whole + 3, v);
                    for (int e = 0; e < 2; e++) {
                        if (e ? part == 4 : part == 0) continue;
                        const double cut = e ? edge[part] : edge[part - 1], keep = e ? -1 : 1;
                        int m = 0;
                        for (int i = 0; i < n; i++) {
                            const V &a = v[i], &b = v[(i + 1) % n];
                            const double da = (a.off - cut) * keep, db = (b.off - cut) * keep;
                            if (da >= 0) w[m++] = a;
                            if ((da >= 0) != (db >= 0)) { const double x = da / (da - db); w[m++] = { lerp(a.p, b.p, x), a.s + (b.s - a.s) * x, cut }; }
                        }
                        n = m;
                        std::copy(w, w + m, v);
                    }
                    for (int i = 2; i < n; i++) {
                        const size_t before = facet_.size();
                        const double s_mid = (v[0].s + v[i - 1].s + v[i].s) / 3;
                        const bool wet = part == 2 && s_mid > head_ - 2.2;
                        const Rgb base = wet ? kWater : part == 1 || part == 2 || part == 3 ? kSand : mix(kGrass, kMeadow, (float)rng.unit() * 0.6f);
                        put(v[0].p, v[i - 1].p, v[i].p, kUp, base, 0.96f, 1.0f, 0.97f, wet ? 0.03 : 0.12);
                        if (!wet || facet_.size() == before) continue;
                        Facet& f = facet_.back();
                        const double fall = -f.normal.z;                  // 1: level
                        f.water = fall < 0.93 ? 2 : 1;
                        f.c = shade(vary(f.water == 2 ? mix(kWater, kFoam, 0.62f) : mix(kWater, kFoam, (float)rng.unit() * 0.18f), rng, 0.05), kUp);
                        f.k[0] = (float)v[0].s; f.k[1] = (float)v[i - 1].s; f.k[2] = (float)v[i].s;   // (its light goes by how far down the river it is)
                    }
                }
            }
            close(&s, kBedTop, kBedUnder, -mid.p.z, low);
        }
        c.stack = (int16_t)stack_.size();
        stack_.push_back(st);
    }
}

// What stands on it: each inside its own cell. And where the water comes down and goes over.
void Gorge::plant() {
    Rng& rng = lay_;
    props_.clear();
    prop_tone_.clear();
    int houses = 0, trees = 0;
    const int most_houses = size_ == 0 ? 7 : size_ == 1 ? 5 : size_ == 2 ? 3 : 2, most_trees = 120;
    const int turn = (int)(rng.next() % (uint32_t)std::max<size_t>(1, stack_.size()));
    for (int i = 0; i < (int)stack_.size(); i++) {
        Stack& s = stack_[(size_t)((i + turn) % (int)stack_.size())];
        const Cell& c = cell_[(size_t)s.cell];
        if (!c.land()) continue;
        double wide = 1e9, steep = 0;
        Vec3 low = kUp * 1e9;
        for (int k = 0; k < c.n; k++) {
            const Vec3 &a = line_[(size_t)(corner_[(size_t)c.corner[k]].first + corner_[(size_t)c.corner[k]].at[kTop])];
            const Corner& o = corner_[(size_t)c.corner[(k + 1) % c.n]];
            const Vec3& b = line_[(size_t)(o.first + o.at[kTop])];
            wide = std::min(wide, near_segment({ a.x, a.y, 0 }, { b.x, b.y, 0 }, { c.x, c.y, 0 }));
            steep = std::max(steep, std::fabs(-a.z - c.top));
            if (-a.z < -low.z || !k) low = a;
        }
        const double room = high_ - c.top;
        const Vec3 at{ c.x, c.y, -c.top };
        auto add = [&](Props::Kind k, const Vec3& where, double r, double h, double way) {
            if (props_.count() >= 200) return;
            for (int16_t& p : s.prop)
                if (p < 0) {
                    p = (int16_t)props_.count();
                    props_.add(k, where, r, h, way, rng);
                    prop_tone_.push_back(props_.tone(props_.count() - 1));
                    s.z1 = std::max(s.z1, (float)(-where.z + h * 1.15));
                    break;
                }
        };
        const double u = rng.unit();
        if (houses < most_houses && steep < 1.3 && wide > 1.95 && room > 5 && u < 0.22) {
            const double r = std::min(1.75, wide * 0.72);
            add(Props::kHouse, at - kUp * 0.15, r, r * 1.8, rng.in(0, 2 * kPi));
            houses++;
            continue;
        }
        if (steep < 3.2 && wide > 1.2 && room > 3 && u < 0.72 && trees < most_trees) {
            const bool round = rng.unit() < 0.22;
            const double h = std::min(rng.in(3.8, 7.0) * (round ? 0.8 : 1), room - 0.4), r = std::min(h * (round ? 0.38 : 0.27), wide * 0.9);
            add(round ? Props::kRoundTree : Props::kPineTree, at - kUp * 0.2, r, h, rng.in(0, 2 * kPi));
            trees++;
        } else if (steep < 3 && wide > 1.2 && room > 1.5 && u < 0.86) add(rng.next() & 1 ? Props::kBoulder : Props::kBush, at - kUp * 0.1, std::min(1.2, wide * 0.6), rng.in(0.7, 1.4), rng.in(0, 2 * kPi));
    }
    // The falling water: onto the middle of the bed's cell there.
    const Way head = way_at(head_);
    const int c = cell_at(head.p.x, head.p.y);
    fall_foot_ = head.p;
    if (c >= 0 && cell_[(size_t)c].stack >= 0 && cell_[(size_t)c].bed) {
        const Cell& e = cell_[(size_t)c];
        fall_foot_ = { e.x, e.y, -bed_at(e.s) };
        Stack& s = stack_[(size_t)e.stack];
        s.fall = true;
        s.z1 = std::max(s.z1, (float)high_);
    }
    fall_top_ = std::min(high_, -fall_foot_.z + 34);
    // The edge: where the bed ends.
    double at = edge_ - 7;
    for (; at < edge_ + 7; at += 0.25) {
        const Way w = way_at(at);
        const int e = cell_at(w.p.x, w.p.y);
        if (e < 0 || !cell_[(size_t)e].bed) break;
    }
    const Way w = way_at(at);
    lip_ = { w.p.x, w.p.y, -bed_at(at) };
    // A place of their own among the cells for what hangs where nothing is solid.
    auto stack_at = [&](double x, double y, float z0, float z1) -> Stack* {
        const int e = cell_at(x, y);
        if (e < 0) return nullptr;
        Cell& k = cell_[(size_t)e];
        if (k.stack < 0) {
            Stack s;
            s.cell = (int16_t)e;
            s.x = (float)k.x;
            s.y = (float)k.y;
            s.r = 4.5f;
            s.z0 = z0;
            s.z1 = z1;
            k.stack = (int16_t)stack_.size();
            stack_.push_back(s);
        }
        Stack& s = stack_[(size_t)k.stack];
        s.z0 = std::min(s.z0, z0);
        s.z1 = std::max(s.z1, z1);
        return &s;
    };
    const Vec3 go = way_at(at + 1).p - way_at(at - 1).p, on = unit(Vec3{ go.x, go.y, 0 });
    if (Stack* s = stack_at(lip_.x + on.x * 0.6, lip_.y + on.y * 0.6, (float)(-lip_.z - 9), (float)(-lip_.z + 1))) s->lip = true;
    for (int i = 0; i < (int)find_.size(); i++)
        if (Stack* s = stack_at(find_[(size_t)i].at.x, find_[(size_t)i].at.y, (float)find_[(size_t)i].roof - 4, (float)find_[(size_t)i].roof)) s->find = (int16_t)i;
}

// ---- the picture

// Where the quad has just gone into it, amber for a moment.
Rgb Gorge::struck(const Rgb& c, const Vec3& at, double t) const {
    const double since = t - hit_t_;
    return mix(c, kWarn, (float)((1 - since / 0.8) * std::clamp(1.4 - norm(at - hit_p_) / 9, 0.0, 0.85)));
}

void Gorge::paint_slab(double t, const Pen& pen, const SceneState& st, const Slab& s, float seen) const {
    const Vec3 eye = pen.eye();
    const bool hot = t - hit_t_ < 0.8 && t >= hit_t_;
    const Cell& c = cell_[(size_t)s.cell];
    const double d = std::hypot(std::hypot(c.x - eye.x, c.y - eye.y), (s.z0 + s.z1) / 2 + eye.z);
    // (the farther, the more of the real sky is before it: that is its haze as well)
    const float far = haze(d), a = st.covers(0.94f) * seen * (1 - 0.30f * (float)std::clamp((d - 70) / 230, 0.0, 1.0));
    for (uint32_t i = s.first; i < s.first + s.n; i++) {
        const Facet& f = facet_[i];
        if (dot(eye - f.v[0], f.normal) <= 0) continue;
        Rgb col = mix(f.c, kHaze, far);
        if (hot) col = struck(col, f.v[0], t);
        const Paint paint{ pen, col, a };
        drawn_.facets++;
        if (!f.water) { paint.shape(f.v, 3, f.k, f.far); continue; }
        float k[3];
        const double fast = f.water == 2 ? 8.0 : 4.6, lane = (double)(i * 7 % 5);
        for (int j = 0; j < 3; j++) {                    // light and dark that run down it
            const double w = f.k[j] * 0.95 - t * fast + lane * 0.5;
            k[j] = (float)(1 + 0.15 * std::sin(w) + 0.08 * std::sin(w * 2.3 + lane));
        }
        paint.shape(f.v, 3, k, f.far);
    }
}

// Water that falls down a side, in strands, each at its own pace: from top by down, wide to each side; out: the way it faces.
void Gorge::water(const Pen& pen, const SceneState& st, double t, const Vec3& top, const Vec3& down, const Vec3& out, const Vec3& side, double wide, double in_m, double out_m) const {
    constexpr int kStrands = 7;                       // (thin at its sides: spray)
    static const double kEdge[kStrands + 1] = { -1.12, -0.9, -0.6, -0.2, 0.16, 0.56, 0.88, 1.12 };
    static const float kFoamy[kStrands] = { 0.85f, 0.62f, 0.30f, 0.55f, 0.24f, 0.60f, 0.85f };
    static const float kThick[kStrands] = { 0.32f, 0.72f, 1, 1, 1, 0.72f, 0.32f };
    const double len = norm(down), d = norm(top + down * 0.5 - pen.eye()), piece = std::max(2.2, len / 12);
    const int pieces = (int)std::ceil(len / piece);
    const float hz = haze(d), a = st.covers(0.80f) * (float)std::clamp(0.45 + (d - 3) / 16, 0.45, 1.0);   // (near, the way through it shows)
    auto at = [&](double s, double e) { return top + down * (s / len) + out * (0.15 + 0.9 * (1 - std::exp(-s / 3))) + side * (wide * (e + (0.05 + 0.05 * std::fabs(e)) * std::sin(s * 0.55 - t * 2.6 + e * 5))); };
    auto thin = [&](double s) { return (float)(std::clamp(s / in_m, 0.0, 1.0) * std::clamp((len - s) / out_m, 0.0, 1.0)); };
    for (int h = 0; h < kStrands; h++) {
        const Rgb c = mix(mix(kWater, kFoam, kFoamy[h]), kHaze, hz);
        auto light = [&](double s) {
            const double w = s * 0.8 - t * (6.5 + 0.5 * (h * 2 % 5)) + h * 2.1;
            return (float)(1 + 0.16 * std::sin(w) + 0.11 * std::sin(w * 2.3 + h));
        };
        for (int i = 0; i < pieces; i++) {
            const double s0 = i * piece, s1 = std::min(len, s0 + piece);
            const float seen = thin((s0 + s1) / 2);
            if (seen <= 0.02f) continue;
            const Vec3 q[4] = { at(s0, kEdge[h]), at(s0, kEdge[h + 1]), at(s1, kEdge[h + 1]), at(s1, kEdge[h]) };
            const float k[4] = { light(s0), light(s0), light(s1), light(s1) };
            Paint{ pen, c, a * seen * kThick[h] }.shape(q, 4, k);
        }
    }
}

// Out of the sky: nothing at its top, a column of water at its foot, and spray where it lands.
void Gorge::paint_fall(double t, const Pen& pen, const SceneState& st) const {
    const Vec3 to = pen.eye() - fall_foot_, face = unit(Vec3{ to.x, to.y, 1e-6 }), side{ -face.y, face.x, 0 };
    const double high = fall_top_ + fall_foot_.z;
    // It turns to the pilot: a column looks the same from everywhere. Its far half first, a little darker.
    const Vec3 top = fall_foot_ + kUp * high, down = kUp * -high;
    water(pen, st, t, top, down, face * 0.5, side, 1.75, high * 0.45, 0.01);
    const double d = norm(to);
    const Vec3 x = side, y = d > 1e-6 ? unit(cross(side, to)) : kUp;
    const float hz = haze(d);
    for (int k = 0; k < 9; k++) {
        const double s = std::fmod(t * 0.55 + k * 0.111, 1.0), r = 0.5 + 1.3 * s, a = k * 2.4;
        const Vec3 at = fall_foot_ + Vec3{ std::cos(a), std::sin(a), 0 } * (0.6 + 1.0 * s) + kUp * (0.3 + 1.6 * s);
        Vec3 v[6];
        for (int m = 0; m < 6; m++) v[m] = at + x * (r * std::cos(m * kPi / 3 + k)) + y * (r * std::sin(m * kPi / 3 + k));
        Paint{ pen, mix(kFoam, kHaze, hz), (float)(0.36 * std::min(1.0, s * 5) * (1 - s)) }.shape(v, 6);
    }
}

void Gorge::paint_lip(double t, const Pen& pen, const SceneState& st) const {
    double off;
    const double s = along_way(lip_, &off);
    const Vec3 go = way_at(s + 1).p - way_at(s - 1).p, on = unit(Vec3{ go.x, go.y, 0 }), side{ -on.y, on.x, 0 };
    water(pen, st, t, lip_, kUp * -8.0, on, side, river_, 0.01, 6.0);
}

// What is still to be found: a stone of light hung in the middle of it.
void Gorge::paint_find(double t, const Pen& pen, const SceneState& st, const Find& f) const {
    if (f.found) return;
    const Vec3 at{ f.at.x, f.at.y, -(f.roof - 2.0 + 0.15 * std::sin(t * 2)) };
    if (pen.front() && pen.front()->seen(at) < 1) return;
    const double d = norm(at - pen.eye());
    const float near = (float)std::clamp((d - 2) / 3, 0.0, 1.0);
    if (near <= 0) return;
    const double r = std::max(0.55, 7.0 * pen.scale() * d / pen.lens().f);
    double u, v;
    if (d > 3 && pen.point(at, &u, &v)) {
        const bool deep = pen.mesh()->deep;          // (among models: light, just behind it)
        (deep ? pen.onto(&pen.stage()->clear) : pen).glow((float)u, (float)v, (float)(pen.lens().f * r / d * 2.6), st.pal.next, 0.5f * near, deep ? scene3d::depth_of(d + r) : -1);
    }
    gem(pen, at, r, t * 1.2, st.pal.next, 0.7f);
}

// A tree or a house from afar.
void Gorge::paint_far(const Pen& pen, const SceneState& st, int which, double d) const {
    const Props::Prop& p = props_[which];
    const float hz = haze(d), a = st.covers(0.94f) * (1 - 0.30f * (float)std::clamp((d - 70) / 230, 0.0, 1.0));
    const Rgb tone = prop_tone_[(size_t)which];
    const Vec3 eye = pen.eye();
    const float up = 1.25f;
    auto lit = [&](const Vec3& n) { const Rgb l = shade({ 0.62f, 0.62f, 0.62f }, n); return mix({ std::min(1.0f, tone.r * l.r * 2.0f), std::min(1.0f, tone.g * l.g * 2.0f), std::min(1.0f, tone.b * l.b * 2.0f) }, kHaze, hz); };
    if (p.kind == Props::kHouse) {
        const Vec3 x = along(p.turn) * p.r, y = along(p.turn + kPi / 2) * (p.r * 0.78), z = kUp * (p.h * 0.5), g = kUp * (p.h * 0.95);
        for (int s = 0; s < 4; s++) {
            const Vec3 n = s < 2 ? y * (s ? 1.0 : -1.0) : x * (s == 3 ? 1.0 : -1.0), o = s < 2 ? x : y;
            const Vec3 m = p.at + n;
            if (dot(eye - m, n) <= 0) continue;
            const Vec3 q[4] = { m - o, m + o, m + o + z, m - o + z };
            Paint{ pen, mix(shade(kPlaster, unit(n)), kHaze, hz), a }.shape(q, 4);
            if (s < 2) {
                const Vec3 w[4] = { m - o * 0.62 + z * 0.35 + n * 0.03, m + o * 0.62 + z * 0.35 + n * 0.03, m + o * 0.62 + z * 0.72 + n * 0.03, m - o * 0.62 + z * 0.72 + n * 0.03 };
                Paint{ pen, kLamp, a * 0.85f }.shape(w, 4);
            }
        }
        for (int s = -1; s <= 1; s += 2) {
            const Vec3 n = unit(y * (double)s + kUp * p.r);
            const Vec3 q[4] = { p.at + x * 1.15 + y * (1.2 * s) + z * 0.95, p.at - x * 1.15 + y * (1.2 * s) + z * 0.95, p.at - x * 1.15 + g, p.at + x * 1.15 + g };
            if (dot(eye - q[0], n) > 0) Paint{ pen, mix(shade(kRoof, n), kHaze, hz), a }.shape(q, 4);
        }
        return;
    }
    const bool pine = p.kind == Props::kPineTree;
    constexpr int kN = 5;
    const double wide = pine ? 0.88 : 0.95, belly = pine ? 0.16 : p.kind == Props::kRoundTree ? 0.60 : 0.25;
    const Vec3 tip = p.at + kUp * p.h, foot = p.at + kUp * (p.h * (p.kind == Props::kRoundTree ? 0.22 : 0.0));
    Vec3 e[kN];
    for (int i = 0; i < kN; i++) e[i] = p.at + along(p.turn + i * 2 * kPi / kN) * (p.r * wide) + kUp * (p.h * belly);
    for (int i = 0; i < kN; i++) {
        const int m = (i + 1) % kN;
        const Vec3 o = along(p.turn + (i + 0.5) * 2 * kPi / kN), n = unit(o * p.h + kUp * (p.r * up)), l = unit(o * p.h - kUp * p.r);
        if (dot(eye - e[i], n) > 0) { const Vec3 q[3] = { e[i], e[m], tip }; Paint{ pen, lit(n), a }.shape(q, 3); }
        if (dot(eye - e[i], l) > 0 && (!pine || eye.z > e[i].z)) { const Vec3 q[3] = { e[i], e[m], foot }; Paint{ pen, mix(lit(l), kDeepRock, 0.3f), a }.shape(q, 3); }
    }
}

void Gorge::draw_gorge(double t, const Pen& bare, const SceneState& st) const {
    drawn_ = Drawn();
    const bool models = bare.stage() && modelled(bare);      // (until they are made, as without)
    if (up_ && rising().waiting()) { rising().marker(bare, t, st); return; }
    const Pen pen = rising().pen(bare, t, st);
    const Front* const wave = pen.front();
    if (up_) {
        const Vec3 eye = pen.eye();
        const float ex = (float)eye.x, ey = (float)eye.y, eh = (float)-eye.z;
        const bool deep = in_rock(eye), chip = models && !deep;
        order_.clear();
        for (int i = 0; i < (int)stack_.size(); i++) {
            const Stack& s = stack_[(size_t)i];
            const float dx = s.x - ex, dy = s.y - ey, d2 = dx * dx + dy * dy, half = (s.z1 - s.z0) / 2;
            if (d2 > (float)(kFarM * kFarM)) continue;
            if (wave && wave->passed({ s.x, s.y, -s.z0 }) + s.r <= 0) continue;   // (it is not there yet)
            if (pen.misses({ s.x, s.y, -(s.z0 + half) }, std::sqrt(s.r * s.r + half * half))) continue;
            order_.push_back({ d2, i });
        }
        std::sort(order_.begin(), order_.end());
        drawn_.cells = (int)order_.size();
        std::fill(bin_lo_, bin_lo_ + kBins, 1e9f);
        std::fill(bin_hi_, bin_hi_ + kBins, -1e9f);
        constexpr float kPer = kBins / 4.0f;
        // From the nearest on: whether what is before a thing covers it from its foot to its top, all across; and what it covers itself.
        auto hidden = [&](float dx, float dy, float d, float r, float z0, float z1) {
            if (d <= r + 0.5f) return false;
            const float w = r / std::sqrt(d * d - r * r), a = round_of(dx + dy * w, dy - dx * w);
            float b = round_of(dx - dy * w, dy + dx * w);
            if (b < a) b += 4;
            const float hi = (z1 - eh) / (z1 > eh ? d - r : d + r), lo = (z0 - eh) / (z0 < eh ? d - r : d + r);
            int i0 = (int)std::ceil(a * kPer - 0.5f), i1 = (int)std::floor(b * kPer - 0.5f);
            if (i1 < i0) i1 = i0;
            for (int i = i0; i <= i1; i++) {
                const int k = i % kBins;
                if (lo < bin_lo_[k] || hi > bin_hi_[k]) return false;
            }
            return true;
        };
        auto cover = [&](const Slab& s, const Stack& c, float d) {
            const float r = c.r;
            if (d <= r + 0.5f) return;
            // Side by side: how far it is in each direction goes as one over a figure that is even along a straight side.
            const int n = cell_[(size_t)c.cell].n;
            for (int k = 0; k < n; k++) {
                const int m = k + 1 < n ? k + 1 : 0;
                const float ax = s.px[k] - ex, ay = s.py[k] - ey, bx = s.px[m] - ex, by = s.py[m] - ey, dx = bx - ax, dy = by - ay;
                const float turn = ax * by - ay * bx, sense = (c.x - ex - ax) * dy - (c.y - ey - ay) * dx;   // the side's near face is to the eye:
                if (turn * sense <= 0 || std::fabs(turn) < 1e-4f) continue;
                const float hz = std::min(s.hi[k], s.hi[m]) - eh, lz = std::max(s.lo[k], s.lo[m]) - eh;
                if (hz <= lz) continue;
                float a = round_of(ax, ay), b = round_of(bx, by);
                if (turn < 0) std::swap(a, b);
                if (b < a) b += 4;
                if (b - a > 2) continue;
                const int i0 = (int)std::ceil(a * kPer - 0.5f), i1 = (int)std::floor(b * kPer - 0.5f);
                for (int i = i0; i <= i1; i++) {
                    const int q = i % kBins;
                    const float near = (rays().x[q] * dy - rays().y[q] * dx) / (ax * dy - ay * dx), hi = hz * near, lo = lz * near;
                    if (bin_hi_[q] < bin_lo_[q]) { bin_lo_[q] = lo; bin_hi_[q] = hi; }
                    else if (lo <= bin_hi_[q] + 0.01f && hi >= bin_lo_[q] - 0.01f) { bin_lo_[q] = std::min(bin_lo_[q], lo); bin_hi_[q] = std::max(bin_hi_[q], hi); }
                    else if (hi - lo > bin_hi_[q] - bin_lo_[q]) { bin_lo_[q] = lo; bin_hi_[q] = hi; }
                }
            }
        };
        for (const auto& o : order_) {
            const Stack& s = stack_[(size_t)o.second];
            const float dx = s.x - ex, dy = s.y - ey, d = std::sqrt(o.first);
            uint8_t seen = 0;
            for (int k = 0; k < 2; k++) if (s.slab[k] >= 0 && !hidden(dx, dy, d, s.r, slab_[(size_t)s.slab[k]].z0, slab_[(size_t)s.slab[k]].z1)) seen |= (uint8_t)(1 << k);
            for (int k = 0; k < 3; k++) {
                if (s.prop[k] < 0) continue;
                const Props::Prop& p = props_[s.prop[k]];
                if (s.slab[0] >= 0) {                 // behind the very rock it stands on, seen from lower down
                    const Slab& b = slab_[(size_t)s.slab[0]];
                    const float in = s.r * 0.5f, up = (float)(-p.at.z + p.h * 1.12) - eh, foot = (float)-p.at.z - eh;
                    if (b.in1 > eh && (d <= in ? b.z0 > eh : up / std::max(0.5f, d - (float)p.r) <= (b.in1 - eh) / (d - in * 0.5f) &&
                                       (b.in0 <= eh || (d > s.r && foot / (d + (float)p.r) >= (b.in0 - eh) / (d - s.r))))) continue;
                }
                if (!hidden((float)p.at.x - ex, (float)p.at.y - ey, d, (float)p.r * 1.3f, (float)-p.at.z, (float)(-p.at.z + p.h * 1.12))) seen |= (uint8_t)(4 << k);
            }
            if (s.fall || s.lip || s.find >= 0) seen |= 32;
            seen_[(size_t)o.second] = seen;
            // (what is still coming up hides nothing)
            if ((!deep || d > s.r + 6) && (!wave || wave->passed({ s.x, s.y, -s.z1 }) - s.r >= wave->whole(d - s.r)))
                for (int k = 0; k < 2; k++) if (seen >> k & 1) cover(slab_[(size_t)s.slab[k]], s, d);
        }
        if (chip) { draw_models(t, pen, st); order_.clear(); }   // (what is seen of it, by the depth)
        // And from the farthest on, painted; in one cell, what is higher up or lower down than the eye by the most, first.
        for (size_t i = order_.size(); i-- > 0;) {
            const Stack& s = stack_[(size_t)order_[i].second];
            const uint8_t seen = seen_[(size_t)order_[i].second];
            if (!seen) continue;
            const float d = std::sqrt(order_[i].first);
            if (deep && d < s.r + 6 && !(seen & 32)) continue;   // (in the rock: that is not in the way of the way out)
            drawn_.seen++;
            struct Part { float far; int what; } part[8];
            int n = 0;
            auto add = [&](int what, float z0, float z1) { part[n++] = { eh > z1 ? eh - z1 : eh < z0 ? z0 - eh : 0, what }; };
            for (int k = 0; k < 2; k++) if (seen >> k & 1) add(k, slab_[(size_t)s.slab[k]].in0, slab_[(size_t)s.slab[k]].in1);
            for (int k = 0; k < 3; k++) if (seen >> k & 4) add(2 + k, (float)-props_[s.prop[k]].at.z + 0.2f, (float)(-props_[s.prop[k]].at.z + props_[s.prop[k]].h));
            if (s.fall) add(5, (float)-fall_foot_.z + 0.1f, (float)fall_top_);
            if (s.lip) add(6, (float)-lip_.z - 9, (float)-lip_.z);
            if (s.find >= 0) add(7, (float)find_[(size_t)s.find].roof - 3, (float)find_[(size_t)s.find].roof - 1);
            for (int a = 1; a < n; a++)
                for (int b = a; b > 0 && part[b].far > part[b - 1].far; b--) std::swap(part[b], part[b - 1]);
            const float whole = deep ? 0.45f : 1;
            for (int k = 0; k < n; k++) {
                const int w = part[k].what;
                if (w < 2) paint_slab(t, pen, st, slab_[(size_t)s.slab[w]], whole);
                else if (w < 5) { if (d > kPropFarM) paint_far(pen, st, s.prop[w - 2], d); else props_.draw_one(pen, s.prop[w - 2], st.covers(0.95f) * whole); }
                else if (w == 5) paint_fall(t, pen, st);
                else if (w == 6) paint_lip(t, pen, st);
                else paint_find(t, pen, st, find_[(size_t)s.find]);
            }
        }
        Vec3 to[2];
        const bool lost = running_ && t - out_t_ > 1;
        if (!wave && ways_on(to, 2) && (!running_ || lost) && !pen.sees(to[0], 40)) pen.arrow(pen.to_camera(to[0]), st.pal.next, st.pal.ground, 70, 40);
    }
}

void Gorge::label_gorge(const Pen& pen, const SceneState& st, Scene* out, const char* run, const char* const find[3]) const {
    if (!up_ || running_ || !rising().over()) return;
    auto say_at = [&](const Vec3& at, double from, double to, const Rgb& c, const char* text) {
        const double far = norm(at - pen.eye());
        double u, v;
        if (!*text || out->labels >= Scene::kLabels || far < from || far > to || !pen.point(at, &u, &v) || !pen.lens().inside(u, v)) return;
        if (v < 215 * pen.scale() && std::fabs(u - pen.lens().w / 2.0) < 420 * pen.scale()) return;   // (the score is there)
        Label& l = out->label[out->labels++];
        l.x = (float)u;
        l.y = (float)v;
        l.colour = c;
        l.alpha = (float)std::clamp(std::min((far - from) / 6, (to - far) / 10), 0.0, 1.0);
        std::snprintf(l.text, sizeof(l.text), "%s", text);
    };
    say_at(fall_foot_ + kUp * 13.0, 14, 170, st.pal.text, run);
    for (const Find& f : find_) if (!f.found) say_at({ f.at.x, f.at.y, -(f.roof + 0.8) }, 10, 48, st.pal.next, find[f.kind]);
}

}  // namespace ar
