// "trail" and "pellets": Snake's two things. The trail is the way the quad has flown, kept behind
// it as a body so long, that can be flown into; the pellets hang in the air to be taken. Both are
// placed, watched and drawn as that game has always done it (the same draws of the dice, in the
// same order); the script keeps the run, the score and how long the trail may be.
#include <algorithm>

#include "ar/lowpoly.hpp"
#include "armod/kinds.hpp"
#include "lua.h"
#include "lualib.h"

namespace armod {

using ar::Field;
using ar::kDeg;
using ar::kPi;
using ar::kWarn;
using ar::mix;
using ar::norm;
using ar::dot;
using ar::P2;
using ar::Pen;
using ar::Rgb;
using ar::SceneState;
using ar::Vec3;
namespace lowpoly = ar::lowpoly;

namespace {

constexpr double kShownFromM = 6;                // of the tail: nothing nearer to the quad along it than this, whole from kSafeM
constexpr double kTipM = 12;                     // its end: narrowing to a point over this
constexpr double kFineM = 40;                    // every point to here, every second to twice as far, then every fourth
constexpr double kPulseM = 28, kPulseMs = 16;    // brighter stretches run along it to the head: so far apart, so fast
constexpr double kEdgeM = 70;                    // its edges are lit to here
constexpr double kSolid = 0.86;                  // its sides hide this much of what is behind them
constexpr double kTallPx = 240;                  // thicker than this in the picture (at 1080p), they hide less
const Vec3 kLight{ 0.30, 0.22, -0.93 };          // where its light comes from: above, a little from one side

// Square to both.
Vec3 square_to(const Vec3& a, const Vec3& b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }

// How far p is from the step a->b, at its nearest.
double off_step(const Vec3& a, const Vec3& b, const Vec3& p) {
    const Vec3 d = b - a;
    const double l = dot(d, d);
    return norm(a + d * (l > 1e-9 ? std::clamp(dot(p - a, d) / l, 0.0, 1.0) : 0.0) - p);
}

// How near the stretches a0->a1 and b0->b1 come to each other.
double apart(const Vec3& a0, const Vec3& a1, const Vec3& b0, const Vec3& b1) {
    const Vec3 u = a1 - a0, v = b1 - b0, r = a0 - b0;
    const double a = dot(u, u), e = dot(v, v), f = dot(v, r);
    double s = 0, t = 0;
    if (a <= 1e-12 && e <= 1e-12) return norm(r);
    if (a <= 1e-12) {
        t = std::clamp(f / e, 0.0, 1.0);
    } else {
        const double c = dot(u, r);
        if (e <= 1e-12) {
            s = std::clamp(-c / a, 0.0, 1.0);
        } else {
            const double b = dot(u, v), den = a * e - b * b;
            s = den > 1e-12 ? std::clamp((b * f - c * e) / den, 0.0, 1.0) : 0.0;
            t = (b * s + f) / e;
            if (t < 0) { t = 0; s = std::clamp(-c / a, 0.0, 1.0); }
            else if (t > 1) { t = 1; s = std::clamp((b - c) / a, 0.0, 1.0); }
        }
    }
    return norm(r + u * s - v * t);
}

// Pen::strip, each point in its own colour.
void strip(const Pen& pen, const P2* p, const Rgb* c, int n, float a, Pen::Mode mode) {
    if (n < 2) return;
    auto across = [&](int i, float* nx, float* ny) {
        const P2 &a0 = p[std::max(i - 1, 0)], &a1 = p[std::min(i + 1, n - 1)];
        float dx = a1.x - a0.x, dy = a1.y - a0.y;
        const float l = std::sqrt(dx * dx + dy * dy);
        if (l < 1e-6f) { dx = 1; dy = 0; } else { dx /= l; dy /= l; }
        *nx = -dy;
        *ny = dx;
    };
    float nxi, nyi, nxj, nyj;
    across(0, &nxi, &nyi);
    for (int s = 0; s + 1 < n; s++, nxi = nxj, nyi = nyj) {
        across(s + 1, &nxj, &nyj);
        const P2 &A = p[s], &B = p[s + 1];
        const Rgb &ca = c[s], &cb = c[s + 1];
        const float lix = A.x + nxi * A.w, liy = A.y + nyi * A.w, rix = A.x - nxi * A.w, riy = A.y - nyi * A.w;
        const float ljx = B.x + nxj * B.w, ljy = B.y + nyj * B.w, rjx = B.x - nxj * B.w, rjy = B.y - nyj * B.w;
        const float ai = std::min(1.0f, a * A.k), aj = std::min(1.0f, a * B.k);
        pen.vtx(lix, liy, ca, 0, mode); pen.vtx(A.x, A.y, ca, ai, mode); pen.vtx(ljx, ljy, cb, 0, mode);
        pen.vtx(A.x, A.y, ca, ai, mode); pen.vtx(B.x, B.y, cb, aj, mode); pen.vtx(ljx, ljy, cb, 0, mode);
        pen.vtx(A.x, A.y, ca, ai, mode); pen.vtx(rix, riy, ca, 0, mode); pen.vtx(B.x, B.y, cb, aj, mode);
        pen.vtx(rix, riy, ca, 0, mode); pen.vtx(rjx, rjy, cb, 0, mode); pen.vtx(B.x, B.y, cb, aj, mode);
    }
}


// ---- the trail

class Trail : public Kind {
public:
    static constexpr double kMostM = 600;              // never longer
    static constexpr double kHitM = 2.0;               // nearer to its middle than this is a hit, from any side
    static constexpr double kSafeM = 20;               // this much of it, behind the quad, cannot be hit
    static constexpr double kPointM = 2.0;             // from one point kept to the next
    static constexpr int kPoints = 320;                // (kMostM of them, and some to spare)
    static constexpr double kJumpM = 15;               // farther than this in one step: not flown, and no trail across it
    static constexpr double kHalfM = 1.0;              // its body: a tube of kSides flat sides, this far out from the way flown
    static constexpr int kSides = 6;
    static constexpr double kLookS = 1.5;              // the way on for so long,
    static constexpr double kWarnM = 5.0;              // and trail this near to it: amber
    static constexpr double kFadeS = 1.2;              // hit, it is gone in this time
    static constexpr double kReachM = 150;             // how far off it is drawn
    static constexpr int kMostDrawn = 300;             // points of it in one picture,
    static constexpr int kEdged = 90;                  // and the nearest stretches of it with their edges lit

    explicit Trail(double length) : start_m_(length), length_(length) {}

    const char* name() const override { return "trail"; }
    const char* keys() const override { return "length, stored, live, ahead, reset(), up, gone, kind, remove()"; }

    void sense(KindHost& h, int slot, const Step& s, const Field&) override {
        const bool joined = s.t0 < s.t;
        if (!live_ && s.t - over_t_ > kFadeS) first_ = count_ = 0, stored_ = 0;
        if (live_) {
            if (joined && off_tail(s.b, s.a, s.b, kHitM) < kHitM) {
                live_ = false;
                over_t_ = s.t;
                h.note("hit: the trail was flown into");
                h.raise("hit", slot, 0);
            } else {
                if (!joined && count_ && norm(s.b - point(0)) > kJumpM) first_ = count_ = 0, stored_ = 0;   // (no trail across a jump)
                add(s.b);
            }
        }
        head_ = s.b;
        look_ = s.b + s.v * kLookS;
        ahead_ = live_ ? off_tail(s.b, s.b, look_, kWarnM) : 1e9;
    }

    void draw(const KindHost&, double t, const Pen& pen, const SceneState& st) const override {

        if (count_ < 2) return;
        double gone = 0;   // hit: all of it amber, and going
        if (!live_) {
            gone = (t - over_t_) / kFadeS;
            if (!(gone >= 0 && gone < 1)) return;
        }
        const double start = norm(head_ - point(0)), end = start + stored_;
        Vec3 up{ 0, 0, -1 };   // across it: up, kept on where the way flown is itself up or down
        int n = 0;
        bool joined = false;
        double from = start;
        for (int j = 0; j < count_ && n < kMostDrawn; from += at(j).d, j++) {
            if (from < kShownFromM) continue;
            const Vec3 w = point(j);
            const double d = norm(w - pen.eye());
            if (d > kReachM || pen.to_camera(w).z < -(kHalfM + 3)) { joined = false; continue; }   // too far off, or behind
            const unsigned id = serial_ - 1 - (unsigned)j;   // (its own number: the same points are left out from one picture to the next)
            const unsigned every = d < kFineM ? 1 : d < 2 * kFineM ? 2 : 4;
            if (j + 1 < count_ && id % every) continue;
            const Vec3 dir = point(std::max(j - 1, 0)) - point(std::min(j + 1, count_ - 1));
            const double l = norm(dir);
            const Vec3 run = l > 1e-6 ? dir * (1 / l) : Vec3{ 1, 0, 0 };
            Vec3 u = Vec3{ 0, 0, -1 } - run * -run.z;
            if (norm(u) < 0.35) u = up - run * dot(up, run);
            const double ul = norm(u);
            up = ul > 1e-6 ? u * (1 / ul) : Vec3{ 0, 0, -1 };
            const double in = std::clamp((from - kShownFromM) / (kSafeM - kShownFromM), 0.0, 1.0), rise = in * in * (3 - 2 * in);
            const double tip = std::clamp((end - from) / kTipM, 0.0, 1.0);
            Ring& g = ring_[n];
            g.c = w;
            g.up = up;
            g.out = square_to(run, up);
            g.r = (float)(kHalfM * (0.25 + 0.75 * rise) * (0.04 + 0.96 * tip));
            bool ok = true;
            for (int s = 0; s < kSides && ok; s++) {   // (a flat side on top: the light falls on it)
                const double a = (s + 0.5) * 2 * kPi / kSides;
                double x, y;
                ok = pen.point(w + (g.up * std::cos(a) + g.out * std::sin(a)) * g.r, &x, &y);
                g.x[s] = (float)x;
                g.y[s] = (float)y;
            }
            if (!ok) { joined = false; continue; }
            double near = 0;   // 0..1: the way on goes by it
            if (!live_) near = 1;
            else if (from >= kSafeM && ahead_ < kWarnM) near = std::clamp((kWarnM - off_step(head_, look_, w)) / (kWarnM - kHitM), 0.0, 1.0);
            double s = std::fmod((flown_ - (from - start) - t * kPulseMs) / kPulseM, 1.0);
            if (s < 0) s += 1;
            const double spot = std::exp(-5 * s) + std::exp(-5 * (1 - s));
            const double far = std::clamp((kReachM - d) / (0.3 * kReachM), 0.0, 1.0);
            near = near * near * (3 - 2 * near);
            g.col = mix(st.pal.after, kWarn, (float)near);
            g.k = (float)(0.8 + 0.2 * spot + 0.15 * near);
            // (thicker than kTallPx in the picture it is soon seen through: flown by, it does not hide the way on)
            const double thin = std::min(1.0, kTallPx * pen.scale() * d / (2 * pen.lens().f * std::max(0.05f, g.r)));
            g.see = (float)(rise * std::min(1.0, tip * 4) * far * (1 - gone) * thin * thin);
            g.hot = (float)near;
            g.d = (float)d;
            g.band = (id / every) & 1;
            g.joined = joined;
            joined = true;
            n++;
        }
        // Its stretches, each from one point to the next: the farthest first.
        short order[kMostDrawn];
        int m = 0;
        for (int i = 1; i < n; i++)
            if (ring_[i].joined) order[m++] = (short)i;
        std::sort(order, order + m, [&](short a, short b) { return ring_[a].d + ring_[a - 1].d > ring_[b].d + ring_[b - 1].d; });
        const float W = (float)pen.lens().w, H = (float)pen.lens().h;
        for (int q = 0; q < m; q++) {
            const Ring &a = ring_[order[q] - 1], &b = ring_[order[q]];
            float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
            for (int s = 0; s < kSides; s++) {
                x0 = std::min({ x0, a.x[s], b.x[s] }); x1 = std::max({ x1, a.x[s], b.x[s] });
                y0 = std::min({ y0, a.y[s], b.y[s] }); y1 = std::max({ y1, a.y[s], b.y[s] });
            }
            if (x1 < 0 || x0 > W || y1 < 0 || y0 > H) continue;   // not in the picture
            const Vec3 mid = (a.c + b.c) * 0.5;
            const double r = 0.5 * (a.r + b.r) * std::cos(kPi / kSides);
            bool seen[kSides];
            for (int s = 0; s < kSides; s++) {   // the side from corner s to the next
                const double ang = (s + 1) * 2 * kPi / kSides;
                Vec3 o = (a.up + b.up) * std::cos(ang) + (a.out + b.out) * std::sin(ang);
                const double ol = norm(o);
                if (ol > 1e-6) o = o * (1 / ol);
                seen[s] = dot(o, pen.eye() - (mid + o * r)) > 0;
                if (!seen[s]) continue;
                const double h = 0.5 + 0.5 * dot(o, kLight) / norm(kLight);
                // (amber stays amber: darkened as much as the rest it would be brown)
                const float lit = (float)((0.30 + 0.70 * h * h) * (b.band ? 0.84 : 1.0)), shade = lit + (1 - lit) * 0.55f * b.hot;
                const float aa = (float)(kSolid * a.see), ab = (float)(kSolid * b.see);
                Rgb c = mix(st.pal.ground, b.col, std::min(1.0f, shade * b.k));
                if (st.low_poly()) c = mix(lowpoly::shade(b.band ? Rgb{ 0.24f, 0.62f, 0.42f } : Rgb{ 0.70f, 0.90f, 0.72f }, o), kWarn, 0.85f * b.hot);
                const int s1 = (s + 1) % kSides;
                pen.vtx(a.x[s], a.y[s], c, aa, Pen::kOver); pen.vtx(a.x[s1], a.y[s1], c, aa, Pen::kOver); pen.vtx(b.x[s1], b.y[s1], c, ab, Pen::kOver);
                pen.vtx(a.x[s], a.y[s], c, aa, Pen::kOver); pen.vtx(b.x[s1], b.y[s1], c, ab, Pen::kOver); pen.vtx(b.x[s], b.y[s], c, ab, Pen::kOver);
            }
            if (st.low_poly() || q < m - kEdged || b.d > kEdgeM) continue;
            // Near: its edges in light, the outline brighter than the folds, and the joint round it.
            const float wide = (float)std::clamp(pen.lens().f * 0.035 / b.d, 1.1, 3.0) * pen.scale();
            const float fa = (float)std::clamp((kEdgeM - b.d) / (0.3 * kEdgeM), 0.0, 1.0);
            const Rgb bright[2] = { mix(a.col, st.pal.text, 0.4f), mix(b.col, st.pal.text, 0.4f) };
            for (int s = 0; s < kSides; s++) {
                const int before = (s + kSides - 1) % kSides, s1 = (s + 1) % kSides;
                if (seen[s] || seen[before]) {
                    const float k = seen[s] && seen[before] ? 0.4f : 1.0f;
                    const P2 e[2] = { { a.x[s], a.y[s], wide, a.see * k }, { b.x[s], b.y[s], wide, b.see * k } };
                    strip(pen, e, bright, 2, fa, Pen::kAdd);
                }
                if (seen[s]) {
                    const P2 e[2] = { { b.x[s], b.y[s], wide, b.see * 0.4f }, { b.x[s1], b.y[s1], wide, b.see * 0.4f } };
                    const Rgb cc[2] = { bright[1], bright[1] };
                    strip(pen, e, cc, 2, fa, Pen::kAdd);
                }
            }
        }

    }

    int targets(Vec3*, int) const override { return 0; }

    bool near(const Vec3& c, double m) const override {
        for (int j = 0; j < count_; j++)
            if (norm(point(j) - c) < m) return true;
        return false;
    }

    bool get(KindHost&, lua_State* L, const char* key) override {
        const std::string k = key;
        if (k == "length") lua_pushnumber(L, length_);
        else if (k == "stored") lua_pushnumber(L, stored_);
        else if (k == "live") lua_pushboolean(L, live_);
        else if (k == "ahead") lua_pushboolean(L, live_ && ahead_ < kWarnM);
        else if (k == "reset") lua_pushcfunction(L, l_reset, "reset");
        else return false;
        return true;
    }
    bool set(KindHost&, lua_State* L, const char* key, int value) override {
        if (std::string(key) != "length") return false;
        const double v = luaL_checknumber(L, value);
        if (!(v >= 5 && v <= kMostM)) kind_error(L, "trail.length must be from 5 to 600 metres");
        length_ = v;
        trim();
        return true;
    }

private:
    struct P { float x, y, z, d; };                    // d: from the one before it
    // The body at one point of it, as drawn: its corners in the picture, and what its sides need.
    struct Ring {
        float x[kSides], y[kSides];
        Vec3 c, up, out;                               // its middle, and two ways across it
        Rgb col;
        float r, see, k, hot, d;                       // its radius, how solid, how bright, how much in the way, how far off
        bool joined, band;                             // to the one before it; one of the darker ones
    };
    const P& at(int back) const { return p_[(first_ + count_ - 1 - back + 2 * kPoints) % kPoints]; }
    Vec3 point(int back) const { const P& p = at(back); return { p.x, p.y, p.z }; }   // 0: the newest

    // trail:reset(): from nothing again, as long as it was made, and live.
    static int l_reset(lua_State* L) {
        KindHost* h = nullptr;
        Kind* k = kind_arg(L, &h);
        if (k && std::string(k->name()) != "trail") kind_error(L, "this is for a trail (write trail:reset(), with a colon)");
        if (Trail* t = static_cast<Trail*>(k)) {
            t->live_ = true;
            t->length_ = t->start_m_;
            t->first_ = t->count_ = 0;
            t->serial_ = 0;
            t->stored_ = t->flown_ = 0;
            t->ahead_ = 1e9;
        }
        return 0;
    }

    void add(const Vec3& p) {
        float d = 0;
        if (count_) {
            const double m = norm(p - point(0));
            if (m < kPointM) return;
            d = (float)m;
        }
        if (count_ == kPoints) {   // (full: the oldest goes)
            stored_ -= at(count_ - 2).d;
            first_ = (first_ + 1) % kPoints;
            count_--;
        }
        p_[(first_ + count_) % kPoints] = { (float)p.x, (float)p.y, (float)p.z, d };
        count_++;
        serial_++;
        stored_ += d;
        flown_ += d;
        trim();
    }
    // No longer than it may be: the oldest points go while what is left is still that long.
    void trim() {
        while (count_ > 2 && stored_ - at(count_ - 2).d >= length_) {
            stored_ -= at(count_ - 2).d;
            first_ = (first_ + 1) % kPoints;
            count_--;
        }
    }
    // How near the way a->b comes to the trail that can be hit, with the quad at head; farther
    // than within, or none of it: 1e9.
    double off_tail(const Vec3& head, const Vec3& a, const Vec3& b, double within) const {
        if (count_ < 2) return 1e9;
        const double lo[3] = { std::min(a.x, b.x) - within, std::min(a.y, b.y) - within, std::min(a.z, b.z) - within };
        const double hi[3] = { std::max(a.x, b.x) + within, std::max(a.y, b.y) + within, std::max(a.z, b.z) + within };
        double best = 1e9, from = norm(head - point(0));   // from: along it, from the quad to the newer end of a stretch
        for (int j = 0; j + 1 < count_; from += at(j).d, j++) {
            if (from < kSafeM) continue;
            const P &n = at(j), &o = at(j + 1);
            if (std::max(n.x, o.x) < lo[0] || std::min(n.x, o.x) > hi[0] || std::max(n.y, o.y) < lo[1] || std::min(n.y, o.y) > hi[1] ||
                std::max(n.z, o.z) < lo[2] || std::min(n.z, o.z) > hi[2])
                continue;
            best = std::min(best, apart(a, b, { n.x, n.y, n.z }, { o.x, o.y, o.z }));
        }
        return best <= within ? best : 1e9;
    }

    const double start_m_;
    bool live_ = true;
    P p_[kPoints];                                     // a ring: the trail, the oldest at first_
    int first_ = 0, count_ = 0;
    unsigned serial_ = 0;                              // points taken since it was reset: the newest's number
    double stored_ = 0, length_;
    double flown_ = 0;                                 // up to the newest point, m
    Vec3 head_, look_;                                 // the quad at the last step, and where it is in kLookS
    double ahead_ = 1e9;                               // how near the way on comes to it
    double over_t_ = -1e9;                             // when it was hit
    mutable Ring ring_[kMostDrawn];                    // (kept: too much for the stack)
};

// ---- the pellets

class Pellets : public Kind {
public:
    static constexpr int kMost = 8;

    Pellets(int count, double take_m, double near_m, double far_m, double apart_m, double home_m, int clear_of, double clear_by, double size_m)
        : count_(count), take_m_(take_m), near_m_(near_m), far_m_(far_m), apart_m_(apart_m), home_m_(home_m), clear_of_(clear_of), clear_by_(clear_by), size_m_(size_m) {}

    const char* name() const override { return "pellets"; }
    const char* keys() const override { return "count, up, gone, kind, remove()"; }

    void sense(KindHost& h, int slot, const Step& s, const Field& f) override {
        head_ = s.b;
        for (int i = 0; i < n_; i++) {
            if (off_step(s.a, s.b, pellet_[i]) > take_m_) continue;
            taken_at_ = pellet_[i];
            pellet_[i] = pellet_[--n_];
            born_[i--] = born_[n_];
            h.passed(s.t);
            h.note("take: a pellet");
            h.raise("take", slot, 0);
        }
        if (n_ < count_ && !f.far(s.b) && s.t >= look_t_ && !put(h, s, f)) look_t_ = s.t + (none_ ? 2.0 : 0.5);
    }

    void draw(const KindHost&, double t, const Pen& pen, const SceneState& st) const override {

        int order[kMost], first = 0;
        double off[kMost];
        for (int i = 0; i < n_; i++) {
            order[i] = i;
            off[i] = norm(pellet_[i] - pen.eye());
            if (off[i] < off[first]) first = i;
        }
        std::sort(order, order + n_, [&](int a, int b) { return off[a] > off[b]; });   // the farthest first
        for (int k = 0; k < n_; k++) {
            const int i = order[k];
            const Vec3& c = pellet_[i];
            double u, v, d;
            if (!pen.point(c, &u, &v, &d) || !pen.lens().inside(u, v, -80)) continue;
            const double grow = std::clamp((t - born_[i]) / 0.25, 0.05, 1.0);   // popping up
            const double r = std::max(size_m_ / 1.35, 10.0 * pen.scale() * d / pen.lens().f) * grow, a = t * 1.4 + i * 2.1;
            const Rgb col = i == first ? st.pal.next : mix(st.pal.next, st.pal.after, 0.4f), bright = mix(col, st.pal.text, 0.55f);
            if (st.low_poly()) {
                if (i == first) pen.glow((float)u, (float)v, (float)(pen.lens().f * r / d) * 2.4f, col, 0.45f);
                lowpoly::gem(pen, c, r * 1.1, a, col, i == first ? 0.6f : 0.3f);
                continue;
            }
            const Vec3 tip = c + Vec3{ 0, 0, -1.35 * r }, foot = c + Vec3{ 0, 0, 1.35 * r };
            Vec3 e[4];
            double x[6], y[6];
            for (int j = 0; j < 4; j++) e[j] = c + Vec3{ std::cos(a + j * kPi / 2), std::sin(a + j * kPi / 2), 0 } * r;
            bool ok = pen.point(tip, &x[4], &y[4]) && pen.point(foot, &x[5], &y[5]);
            for (int j = 0; j < 4; j++) ok = ok && pen.point(e[j], &x[j], &y[j]);
            const float px = (float)(pen.lens().f * r / d);
            pen.glow((float)u, (float)v, px * 2.6f, col, i == first ? 0.55f : 0.4f);
            if (!ok) continue;
            // Its eight faces, lit from one side: it is seen to turn.
            for (int j = 0; j < 4; j++) {
                const int j1 = (j + 1) % 4;
                const float lit = (float)(0.5 + 0.5 * std::cos(a + (j + 0.5) * kPi / 2 - 0.6));
                for (int h = 4; h < 6; h++) {
                    const float fa = (h == 4 ? 0.20f : 0.10f) + (h == 4 ? 0.45f : 0.28f) * lit;
                    pen.vtx((float)x[h], (float)y[h], col, fa, Pen::kOver);
                    pen.vtx((float)x[j], (float)y[j], col, fa, Pen::kOver);
                    pen.vtx((float)x[j1], (float)y[j1], col, fa, Pen::kOver);
                }
            }
            const Vec3 loop[3][4] = { { e[0], e[1], e[2], e[3] }, { tip, e[0], foot, e[2] }, { tip, e[1], foot, e[3] } };
            if (st.day) for (const auto& l : loop) pen.line(l, 4, true, 0.11, 2.6f, 9, st.pal.ground, 0.55f, Pen::kOver);
            for (const auto& l : loop) pen.line(l, 4, true, 0.05, 1.3f, 5, bright, 1, Pen::kAdd);
            pen.disc((float)u, (float)v, std::max(2.5f * pen.scale(), px * 0.16f), st.pal.text, 0.9f, 8);
        }
        if (n_) point_to(pen, pellet_[first], st.pal.next, st);

    }

    int targets(Vec3* out, int max) const override {
        int m = 0;
        double best = 1e18;
        for (int i = 0; i < n_ && m < max; i++) {
            out[m++] = pellet_[i];
            const double d = norm(pellet_[i] - head_);
            if (d < best) { best = d; std::swap(out[0], out[m - 1]); }
        }
        return m;
    }

    bool get(KindHost&, lua_State* L, const char* key) override {
        if (std::string(key) != "count") return false;
        lua_pushinteger(L, n_);
        return true;
    }

private:
    // One pellet more; false: no place for one now.
    bool put(KindHost& h, const Step& s, const Field& f) {
        const std::shared_ptr<Kind> other = h.other(clear_of_);
        ar::Rng& rng = h.rng();
        Vec3 to;
        double best = -1e9, lo = 0, hi = 0;
        // Away from the others, from where the last was taken, and from the trail.
        auto free = [&](const Vec3& c, bool all) {
            for (int i = 0; i < n_; i++)
                if (std::hypot(pellet_[i].x - c.x, pellet_[i].y - c.y) < apart_m_) return false;
            return !all || (std::hypot(taken_at_.x - c.x, taken_at_.y - c.y) >= apart_m_ && !(other && other->near(c, clear_by_)));
        };
        // Its height: where it has been flown there, else about the quad's.
        auto lift = [&](Vec3* c, bool flown) { c->z = -f.height(flown ? rng.in(lo, hi) : s.height + rng.in(-6, 6), size_m_, *c); };
        if (f.bounded()) {
            Vec3 spot[60];
            const int n = f.play.spots(rng, size_m_ + ar::Area::kFenceM, f.home, home_m_, spot, 60);
            // (somewhere to go on to from any of them, or it is one pellet in one place)
            bool wide = false;
            for (int i = 1; i < n; i++) wide = wide || norm(spot[i] - spot[0]) > apart_m_;
            none_ = !wide;
            h.no_room(none_);
            // With none up and nowhere clear of the trail, on it: it moves on.
            for (int round = 0; wide && round < (n_ ? 1 : 2) && best < -1e8; round++)
                for (int i = 0; i < n; i++) {
                    Vec3 c = spot[i];
                    if (std::hypot(c.x - s.b.x, c.y - s.b.y) < (round ? 2 * take_m_ : apart_m_)) continue;
                    lift(&c, f.flown.at(c, &lo, &hi));
                    if (!free(c, !round)) continue;
                    const double q = h.worth(s, f, c, near_m_, far_m_, taken_at_);
                    if (q > best) { best = q; to = c; }
                }
        } else {
            const double ahead = h.heading_of(s);
            // First ahead; near the edge there may be no room there, and then to any side.
            for (int round = 0; round < 2 && best < -1e8; round++)
                for (int i = 0; i < 40; i++) {
                    const double off = rng.in(-1, 1) * (round ? kPi : 70 * kDeg), d = rng.in(near_m_, far_m_);
                    Vec3 c = s.b + along(ahead + off) * d;
                    if (!f.inside(c, size_m_) || f.out(c) < home_m_) continue;
                    const bool flown = f.flown.at(c, &lo, &hi);
                    lift(&c, flown);
                    if (!free(c, true)) continue;
                    const double q = (flown ? 2 : 0) - std::fabs(off) + rng.unit();
                    if (q > best) { best = q; to = c; }
                }
        }
        if (best < -1e8) return false;
        pellet_[n_] = to;
        born_[n_++] = s.t;
        h.note("a pellet put up");
        return true;
    }

    const int count_;
    const double take_m_, near_m_, far_m_, apart_m_, home_m_;
    const int clear_of_;
    const double clear_by_, size_m_;
    Vec3 pellet_[kMost], taken_at_{ 1e9, 1e9, 0 }, head_;
    double born_[kMost] = {};
    int n_ = 0;
    bool none_ = false;                                // the play area has no room: looked for again less often
    double look_t_ = -1e9;
};

std::shared_ptr<Kind> make_trail(KindHost&, lua_State* L, int opts) {
    const char* w = "world.add: trail";
    kind_keys(L, opts, w, { "length" });
    return std::make_shared<Trail>(kind_num(L, opts, "length", 30, 5, Trail::kMostM, w));
}

std::shared_ptr<Kind> make_pellets(KindHost&, lua_State* L, int opts) {
    const char* w = "world.add: pellets";
    kind_keys(L, opts, w, { "count", "take", "near", "far", "apart", "clear_of_home", "clear_of", "clear_by", "size" });
    const int count = (int)kind_num(L, opts, "count", 3, 1, Pellets::kMost, w);
    const double take = kind_num(L, opts, "take", 3, 1, 10, w);
    const double near_m = kind_num(L, opts, "near", 30, 5, 300, w), far_m = kind_num(L, opts, "far", 70, 5, 400, w);
    if (far_m < near_m) kind_error(L, std::string(w) + ": \"far\" must not be less than \"near\"");
    const double apart_m = kind_num(L, opts, "apart", 15, 2, 100, w);
    const double home = kind_num(L, opts, "clear_of_home", 12, 5, 100, w);
    const double by = kind_num(L, opts, "clear_by", 8, 0, 50, w);
    const double size = kind_num(L, opts, "size", 1.2, 0.3, 4, w);
    return std::make_shared<Pellets>(count, take, near_m, far_m, apart_m, home, kind_thing(L, opts, "clear_of", w), by, size);
}

}  // namespace

void snake_kinds(std::vector<KindEntry>* out) {
    out->push_back({ "trail", make_trail, "hit" });
    out->push_back({ "pellets", make_pellets, "take" });
}

}  // namespace armod
