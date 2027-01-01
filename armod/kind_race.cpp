// "attitude_gates" and "columns": Air Race's two things.
//
// attitude_gates: gates along a line, each asking for the quad to be held some way as it is flown
// through - level, banked 45 or 90 degrees to one side, upside down or backward - with the drawing
// of that in it. The script says what each gate of a course asks, in order; this puts them up as
// that game has always done it (the same draws of the dice, in the same order: the line that turns
// to the side of the bank, the room in a play area, the heights), reads how the quad was held as
// it crossed a gate's plane, and tells the script: which gate, how far off, how it was held. What
// that is worth, and when a course is over, is the script's.
//
// columns: how a run went, a column for each of its parts, as high as the part could give and
// filled by what it gave.
//
// The heights are not the script's: the least under a gate (AirRace::kLowM, more under one flown
// upside down), the field's floor and its top are as the built-in game has them, and no option
// here reaches them.
#include <algorithm>
#include <cstdio>
#include <cstring>

#include "ar/air_race.hpp"
#include "ar/scene.hpp"
#include "armod/kinds.hpp"
#include "lua.h"
#include "lualib.h"

namespace armod {

using ar::AirRace;
using ar::dot;
using ar::Field;
using ar::kDeg;
using ar::kPi;
using ar::kWarn;
using ar::lerp;
using ar::norm;
using ar::P2;
using ar::Pen;
using ar::Quat;
using ar::Rgb;
using ar::SceneState;
using ar::Vec3;

namespace {

using Gate = AirRace::Gate;
using Move = AirRace::Move;

constexpr double kRadiusM = AirRace::kRadiusM;
constexpr double kEdgeM = AirRace::kEdgeM, kTightM = AirRace::kTightM;
constexpr double kReadoutS = 1.6;     // after a pass: how it was flown, over how it was asked for,
constexpr double kBlindM = 25;        // from so far off a gate that is out of sight
constexpr float kReadoutY = 0.30f, kReadoutPx = 46;   // so far down the picture, a drawing so large

const char* const kMoveNames[AirRace::kMoves] = { "level", "bank45", "bank90", "upside_down", "backward" };
enum Word { kWordLevel, kWordLeft, kWordRight, kWordUpsideDown, kWordBackward, kWords };
const char* const kWordKeys[kWords] = { "level", "left", "right", "upside_down", "backward" };
const char* const kWordDefaults[kWords] = { "LEVEL", "LEFT", "RIGHT", "UPSIDE DOWN", "BACKWARD" };

// About how far the course turns after a gate so banked, radians.
double turn_after(Move m) {
    switch (m) {
    case AirRace::kBank90: return 60 * kDeg;
    case AirRace::kBank45: return 35 * kDeg;
    case AirRace::kLevel: return 12 * kDeg;
    default: return 5 * kDeg;   // straight on: there is a nose or a horizon to bring back first
    }
}
// And at most how far to one it is to be lined up for beforehand: those that are not seen as they are flown through.
double turn_before(Move m) { return (m == AirRace::kBackward || m == AirRace::kUpsideDown ? 15 : 180) * kDeg; }
// These want an easy one before them and after.
bool hard(Move m) { return m >= AirRace::kBank90; }

struct Leg {
    Vec3 p;             // its end,
    double heading;     // flown so there
    Vec3 on[4];         // and places along it
};
// From a gate on: a turn of a (right more than 0) over the first part of the way, at most so much of it, the rest straight.
Leg leg(const Vec3& p, double h, double a, double gap, double tightest, double part) {
    const double turn = std::fabs(a);
    Leg l;
    if (turn < 1e-3) {
        for (int i = 0; i < 4; i++) l.on[i] = p + along(h) * (gap * (i + 1) / 5);
        l.p = p + along(h) * gap;
        l.heading = h;
        return l;
    }
    const double r = std::max(tightest, part * gap / turn), side = a > 0 ? 1 : -1;
    const Vec3 mid{ p.x - std::sin(h) * r * side, p.y + std::cos(h) * r * side, p.z };
    auto round = [&](double f) { const double b = h + a * f; return Vec3{ mid.x + std::sin(b) * r * side, mid.y - std::cos(b) * r * side, p.z }; };
    const double straight = std::max(6.0, gap - r * turn);
    l.heading = h + a;
    for (int i = 0; i < 3; i++) l.on[i] = round((i + 1) / 3.0);
    l.p = l.on[2] + along(l.heading) * straight;
    l.on[3] = lerp(l.on[2], l.p, 0.5);
    return l;
}

// How near the straight from a to b comes to c, along the ground.
double off_line(const Vec3& a, const Vec3& b, const Vec3& c) {
    const double dx = b.x - a.x, dy = b.y - a.y, l = dx * dx + dy * dy;
    const double k = l > 0 ? std::min(1.0, std::max(0.0, ((c.x - a.x) * dx + (c.y - a.y) * dy) / l)) : 0;
    return std::hypot(a.x + dx * k - c.x, a.y + dy * k - c.y);
}

// What a bank at a gate is counted about: the way it is flown, however askew that is to the gate;
// barely moving along the ground, or away from it, the way the gate faces.
Vec3 way_through(const Vec3& v, const Gate& g) {
    return std::hypot(v.x, v.y) > 3 && dot(v, g.normal()) > 0 ? v : g.normal();
}

// The second gate seen on or against the first: only its hoop then, so that what the first asks
// for is read. Once the quad is all but in the first, it is the second that matters.
bool in_the_way(const Pen& pen, const Gate& a, const Gate& b) {
    double ua, va, da, ub, vb, db;
    if (!pen.point(a.c, &ua, &va, &da) || !pen.point(b.c, &ub, &vb, &db) || da < 8) return false;
    return std::hypot(ub - ua, vb - va) < pen.lens().f * kRadiusM * (1.1 / da + 1.1 / db) + 40 * pen.scale();
}

// The tightest the line turns, m.
double turn_radius(const Field& f) {
    return f.bounded() ? std::min(30.0, std::max(kTightM, (f.play.widest() - kEdgeM) * 0.4)) : std::min(30.0, (f.radius - 10) / 2.5);
}

// Whether the tightest turn to one side from p, heading h, stays in the field all the way round:
// then the line can always go on from there.
bool turn_fits(const Vec3& p, double h, int side, const Field& f) {
    const double r = turn_radius(f);
    const Vec3 c{ p.x - std::sin(h) * r * side, p.y + std::cos(h) * r * side, 0 };
    if (f.bounded()) return f.play.at_least(c, r + kEdgeM - 1e-4);
    return f.out(c) + r <= f.radius - kRadiusM - 1;
}

// The least under a gate at c, over the ground there (the take-off, where that is higher or none is known).
double lowest(const Vec3& c, const Field& f, Move m = AirRace::kLevel) {
    return std::max(f.low, std::min(m == AirRace::kUpsideDown ? AirRace::kLowOverM : AirRace::kLowM, f.top() - f.rise(c) - 2 * kRadiusM - 4));
}

// A quad seen from behind, banked: line work on a plane, whose points at(u, v, &x, &y) puts in the
// picture, u to the right and v up, one unit from its middle to a propeller's end. w: a line's
// half width, pixels.
template <class At>
void drone(const Pen& pen, const At& at, double bank_deg, float w, const Rgb& c, const Rgb& ground, float a, float rim) {
    const double s = std::sin(bank_deg * kDeg), k = std::cos(bank_deg * kDeg);
    struct Line { double x0, y0, x1, y1; float w; };
    static constexpr Line kLines[] = {
        { -0.70, 0.00, 0.70, 0.00, 1.7f },                                        // its arms
        { -0.70, -0.06, -0.70, 0.17, 1.5f }, { 0.70, -0.06, 0.70, 0.17, 1.5f },   // motors
        { -1.00, 0.20, -0.40, 0.20, 1.1f }, { 0.40, 0.20, 1.00, 0.20, 1.1f },     // propellers
        { 0.00, 0.10, 0.00, 0.52, 1.0f },                                         // its aerial: which way is up
    };
    auto put = [&](double u, double v, float* x, float* y) { return at(u * k + v * s, v * k - u * s, x, y); };
    P2 l[sizeof(kLines) / sizeof(kLines[0])][2];
    int n = 0;
    for (const Line& q : kLines) {
        P2* p = l[n++];
        if (!put(q.x0, q.y0, &p[0].x, &p[0].y) || !put(q.x1, q.y1, &p[1].x, &p[1].y)) return;
        p[0].w = p[1].w = w * q.w;
        p[0].k = p[1].k = 1;
    }
    static constexpr double kBody[6][2] = { { -0.24, 0.02 }, { -0.16, 0.13 }, { 0.16, 0.13 }, { 0.24, 0.02 }, { 0.15, -0.15 }, { -0.15, -0.15 } };
    float x[6], y[6];
    for (int i = 0; i < 6; i++) if (!put(kBody[i][0], kBody[i][1], &x[i], &y[i])) return;
    if (rim > 0)
        for (int i = 0; i < n; i++) {
            P2 q[2] = { l[i][0], l[i][1] };
            q[0].w = q[1].w = q[0].w * 2.2f + 2;
            pen.strip(q, 2, false, ground, rim, Pen::kOver);
        }
    for (int i = 0; i < n; i++) {
        pen.strip(l[i], 2, false, c, a, Pen::kOver);
        for (P2& q : l[i]) q.w *= 2.6f;
        pen.strip(l[i], 2, false, c, a * 0.3f, Pen::kAdd);
    }
    for (int i = 1; i < 5; i++) {
        pen.vtx(x[0], y[0], c, a, Pen::kOver);
        pen.vtx(x[i], y[i], c, a, Pen::kOver);
        pen.vtx(x[i + 1], y[i + 1], c, a, Pen::kOver);
    }
}

// A quad seen from above, the way it flies up the picture and its nose turned from there: for the gate
// flown backward. nose: its colour, that front and back are told apart.
template <class At>
void from_above(const Pen& pen, const At& at, double nose_deg, float w, const Rgb& c, const Rgb& nose, const Rgb& ground, float a, float rim) {
    const double s = 0.84 * std::sin(nose_deg * kDeg), k = 0.84 * std::cos(nose_deg * kDeg);   // (room for the arrow round it)
    auto put = [&](double u, double v, float* x, float* y) { return at(u * k + v * s, v * k - u * s, x, y); };
    constexpr int kRound = 12;
    P2 arm[2][2], prop[4][kRound];
    for (int i = 0; i < 2; i++)
        for (int j = 0; j < 2; j++) {
            P2& p = arm[i][j];
            if (!put(0.52 * (j ? 1 : -1), 0.52 * (i == j ? 1 : -1), &p.x, &p.y)) return;
            p.w = w * 1.7f;
            p.k = 1;
        }
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < kRound; j++) {
            const double b = 2 * kPi * j / kRound;
            P2& p = prop[i][j];
            if (!put(0.52 * (i & 1 ? 1 : -1) + 0.30 * std::cos(b), 0.52 * (i & 2 ? 1 : -1) + 0.30 * std::sin(b), &p.x, &p.y)) return;
            p.w = w;
            p.k = 1;
        }
    static constexpr double kBody[4][2] = { { -0.17, 0.34 }, { 0.17, 0.34 }, { 0.17, -0.40 }, { -0.17, -0.40 } };
    static constexpr double kNose[3][2] = { { -0.27, 0.38 }, { 0.27, 0.38 }, { 0.00, 0.92 } };
    float x[4], y[4], nx[3], ny[3];
    for (int i = 0; i < 4; i++) if (!put(kBody[i][0], kBody[i][1], &x[i], &y[i])) return;
    for (int i = 0; i < 3; i++) if (!put(kNose[i][0], kNose[i][1], &nx[i], &ny[i])) return;
    auto strip = [&](P2* p, int n, bool closed) {
        if (rim > 0) {
            P2 q[kRound];
            for (int i = 0; i < n; i++) { q[i] = p[i]; q[i].w = p[i].w * 2.2f + 2; }
            pen.strip(q, n, closed, ground, rim, Pen::kOver);
        }
        pen.strip(p, n, closed, c, a, Pen::kOver);
    };
    for (auto& p : prop) strip(p, kRound, true);
    for (auto& p : arm) strip(p, 2, false);
    for (int i : { 0, 1, 2, 0, 2, 3 }) pen.vtx(x[i], y[i], c, a, Pen::kOver);
    if (rim > 0) {
        P2 q[3];
        for (int i = 0; i < 3; i++) { q[i].x = nx[i]; q[i].y = ny[i]; q[i].w = w * 0.6f + 1.5f; q[i].k = 1; }
        pen.strip(q, 3, true, ground, rim, Pen::kOver);
    }
    for (int i = 0; i < 3; i++) pen.vtx(nx[i], ny[i], nose, a, Pen::kOver);
}

// The quad held at so many degrees of what a gate asks about, from where that is seen best.
template <class At>
void figure(const Pen& pen, const At& at, const Gate& g, double deg, float w, const Rgb& c, const Rgb& nose, const Rgb& ground, float a, float rim) {
    if (g.spun()) from_above(pen, at, deg, w, c, nose, ground, a, rim);
    else drone(pen, at, deg, w, c, ground, a, rim);
}

// From upright round to the bank asked for, or from ahead round to where the nose goes, an arrow at its end.
template <class At>
void sweep(const Pen& pen, const At& at, double bank_deg, double r, float w, const Rgb& c, const Rgb& ground, float a, float rim) {
    constexpr int kSteps = 14;
    P2 p[kSteps + 1];
    for (int i = 0; i <= kSteps; i++) {
        const double b = bank_deg * kDeg * i / kSteps;
        if (!at(r * std::sin(b), r * std::cos(b), &p[i].x, &p[i].y)) return;
        p[i].w = w;
        p[i].k = 0.25f + 0.75f * i / kSteps;
    }
    if (rim > 0) {
        for (P2& q : p) q.w = w * 2.2f + 2;
        pen.strip(p, kSteps + 1, false, ground, rim, Pen::kOver);
        for (P2& q : p) q.w = w;
    }
    pen.strip(p, kSteps + 1, false, c, a, Pen::kOver);
    const float fx = p[kSteps].x - p[kSteps - 1].x, fy = p[kSteps].y - p[kSteps - 1].y, l = std::hypot(fx, fy);
    if (l < 0.01f) return;
    const float s = w * 7;
    pen.head(p[kSteps].x + fx / l * s * 0.7f, p[kSteps].y + fy / l * s * 0.7f, fx / l, fy / l, s, c, ground, a);
}

// From one gate to the next along both their ways (Hermite), f of the way.
Vec3 bend(const Vec3& a, const Vec3& ta, const Vec3& b, const Vec3& tb, double f) {
    const double l = norm(b - a), f2 = f * f, f3 = f2 * f;
    return a * (2 * f3 - 3 * f2 + 1) + ta * (l * (f3 - 2 * f2 + f)) + b * (3 * f2 - 2 * f3) + tb * (l * (f3 - f2));
}

// ---- attitude_gates

class AttitudeGates : public Kind {
public:
    static constexpr int kMostAhead = AirRace::kAhead, kMostCourse = 32;

    struct Options {
        int ahead = AirRace::kAhead;                       // up at a time
        double first_m = AirRace::kFirstM;                 // the first, from the quad
        double home_m = AirRace::kHomeM;                   // from the take-off
        double gap_s = 8, gap_more_s = 0;                  // seconds of flying from one to the next; more to or from a hard one
        double spread = 1;                                 // times that
        double due_s = AirRace::kLateS;                    // the first is to be flown to within this
        double full = AirRace::kFullDeg, full_spun = AirRace::kFullSpunDeg;   // held this near to what it asks, a gate lights up
        int points[AirRace::kMoves];                       // what stands over a gate
        std::string word[kWords];                          // and what it is called
    };

    AttitudeGates(KindHost& h, lua_State* L, const Options& o) : o_(o), L_(L) {
        std::shared_ptr<void>& k = h.keep("attitude_gates");
        if (!k) k = std::make_shared<Kept>();
        k_ = std::static_pointer_cast<Kept>(k);
    }

    const char* name() const override { return "attitude_gates"; }
    const char* keys() const override {
        return "count, done, due, gap, gap_more, spread, held, off, course(moves), lay(), grow(), score(points, words), miss(), take_down(), move(i), side(i), "
               "ask(i), points(i), words(i), dist(i), pos(i), up, gone, kind, remove()";
    }
    // (they stay over a landing: what the last gate gave is still read then)
    bool stays() const override { return true; }

    void sense(KindHost& h, int slot, const Step& s, const Field& f) override {
        fresh(s);
        const Quat body = motion::qnorm(motion::qmul(s.pose.q, motion::qconj(f.body_from_cam)));
        now_known_ = false;
        if (n_) {
            lift(h, s.b, f);
            // Through the first, or the one after it: then the first was missed. Only the way it faces.
            bool one = false;
            for (int i = 0; i < std::min(2, n_) && !one; i++) {
                const Vec3 nv = gate_[i].normal();
                const double da = dot(s.a - gate_[i].c, nv), db = dot(s.b - gate_[i].c, nv);
                if (!(da < 0 && db >= 0)) continue;
                const double at = da / (da - db);
                const Vec3 x = lerp(s.a, s.b, at) - gate_[i].c;
                const double room = kRadiusM + (gate_[i].spun() ? AirRace::kSpunMarginM : AirRace::kMarginM);
                if (std::fabs(dot(x, gate_[i].right())) > room || std::fabs(x.z) > room) continue;
                // The quad's attitude as it went through: between the two pictures.
                const bool same = k_->body_t == s.t0;
                k_->body = same ? motion::qslerp(k_->body, body, at) : body;
                const Gate g = gate_[i];
                const bool known = AirRace::held(g, k_->body, way_through(s.v, g), &flown_, &off_);
                if (!known) { flown_ = g.ask() + 180; off_ = 180; }
                was_ = g;
                const double tc = s.t0 + (s.t - s.t0) * at;
                pass_t_ = tc;
                h.note("pass attitude_gates, gate " + std::to_string(i + 1));
                lua_pushinteger(L_, i + 1);
                lua_pushnumber(L_, off_);
                if (known) lua_pushnumber(L_, flown_); else lua_pushnil(L_);
                lua_pushnumber(L_, tc);
                h.raise("pass", slot, 4);
                one = true;
            }
            if (!one) {
                const Vec3 d = s.b - gate_[0].c;
                const double past = dot(d, gate_[0].normal());
                if (past > 2 && past < 25 && norm(d) < 40) {
                    h.note("miss attitude_gates: flown by its first gate");
                    h.raise("miss", slot, 0);
                    one = true;
                } else if (s.t > due_) {
                    h.note("expire attitude_gates: its first gate was not flown to in time");
                    h.raise("expire", slot, 0);
                    one = true;
                }
            }
            // (no room for the one after it before: there may be, the quad farther on)
            if (!one && n_ < 2 && s.t >= retry_t_) {
                retry_t_ = s.t + 0.5;
                grow(h, f);
            }
            // Held as the next one asks for: it lights up.
            if (n_) now_known_ = AirRace::held(gate_[0], body, way_through(s.v, gate_[0]), &now_, &now_off_);
        }
        k_->body = body;
        k_->body_t = s.t;
    }

    void draw(const KindHost&, double t, const Pen& pen, const SceneState& st) const override {
        const float px = pen.scale();
        if (st.line && n_) {   // the racing line, a little under the gates' middles, its light running on to them
            constexpr int kSteps = 24;
            const Vec3 below{ 0, 0, 1.25 };
            Vec3 pts[kSteps + 1], from = pen.eye() + below, on = (gate_[0].c - pen.eye()) * (1 / std::max(1.0, norm(gate_[0].c - pen.eye())));
            float k[kSteps + 1];
            double s = 0;
            for (int i = 0; i < n_; i++) {
                const Vec3 to = gate_[i].c + below, l = gate_[i].normal();
                for (int j = 0; j <= kSteps; j++) {
                    pts[j] = bend(from, on, to, l, (double)j / kSteps);
                    if (j) s += norm(pts[j] - pts[j - 1]);
                    double dash = std::fmod(s / 7 - t * 0.6, 1.0);
                    if (dash < 0) dash += 1;
                    const double fade = 1 - (i + (double)j / kSteps) / n_;
                    k[j] = (float)(std::min(1.0, std::max(0.0, (s - 6) / 4)) * std::min(1.0, 2 * fade) * (0.45 + 0.55 * dash));
                }
                pen.line(pts, kSteps + 1, false, 0.28, 1.5f, 12, st.pal.after, 0.7f, Pen::kAdd, k);
                from = to;
                on = l;
            }
        }
        for (int i = n_ - 1; i >= 0; i--) {
            const Gate& g = gate_[i];
            const bool match = i == 0 && now_known_ && std::fabs(now_off_) <= full(g);
            const Rgb c = i == 0 ? st.pal.next : i == 1 ? st.pal.after : st.pal.other;
            const float a = i == 0 ? 1.0f : 0.75f;
            const Vec3 r = g.right(), up{ 0, 0, -1 };
            // AR Gates' own (build_scene).
            ar::draw_hoop(pen, { g.c, r, up, kRadiusM }, c, i == 0 ? 1.0f : i == 1 ? 0.62f : 0.3f, i == 0 ? 0.55f : i == 1 ? 0.28f : 0.1f, 0, i < 2, t, st);
            if (i > 1 || (i && in_the_way(pen, gate_[0], g))) continue;
            // The quad as it is to be: as large as the gate has room for, and never too small to read.
            double u, v, d;
            if (!pen.point(g.c, &u, &v, &d) || !pen.lens().inside(u, v, 200 * px)) continue;
            const double size = std::max(2.2, (i ? 38.0 : 48.0) * px * d / pen.lens().f);
            const float w = (float)std::max<double>((i ? 1.6 : 2.4) * px, pen.lens().f * 0.055 / d * size / 2.2);
            // Turned to the pilot, all but this much, so that it is not squeezed flat from the side.
            const double from = way(pen.eye(), g.c), lean = std::min(35 * kDeg, std::max(-35 * kDeg, wrap(g.heading - from)));
            const Vec3 across{ -std::sin(from + lean), std::cos(from + lean), 0 };
            const float near = (float)std::min(1.0, std::max(0.25, (d - 4) / 8));   // out of the way as it is flown through
            auto at = [&](double x, double y, float* X, float* Y) {
                double pu, pv;
                if (!pen.point(g.c + across * (x * size) + up * (y * size), &pu, &pv)) return false;
                *X = (float)pu;
                *Y = (float)pv;
                return true;
            };
            const Rgb ink = match ? st.pal.next : st.pal.text;
            const float rim = st.day ? 0.55f * a * near : 0;
            if (match) pen.glow((float)u, (float)v, (float)(pen.lens().f * size * 1.5 / d), st.pal.next, 0.35f * near);
            // Which way round: either, where it is half a turn.
            const float sw = std::min(w, 9 * px);
            if (g.side) sweep(pen, at, g.ask(), 1.18, sw, c, st.pal.ground, a * near, rim);
            else if (g.move != AirRace::kLevel) for (double to : { -150.0, 150.0 }) sweep(pen, at, to, 1.18, sw, c, st.pal.ground, a * near, rim);
            figure(pen, at, g, g.ask(), w, ink, match ? ink : c, st.pal.ground, a * near, rim);
        }
        if (n_ && !pen.sees(gate_[0].c, 40)) pen.arrow(pen.to_camera(gate_[0].c), st.pal.next, st.pal.ground, 70, 40);

        // Through one: how it was flown, over how it was asked for.
        const double since = t - pass_t_;
        const float W = (float)pen.lens().w, H = (float)pen.lens().h;
        const bool readout = since >= 0 && since < kReadoutS && done_ && scored_;
        // And for a gate that is out of the picture by the time it is flown through, how the nose is as it is turned.
        const bool blind = !readout && n_ && now_known_ && gate_[0].spun() && !pen.sees(gate_[0].c, 0) && norm(gate_[0].c - pen.eye()) < kBlindM;
        if (readout || blind) {
            const Gate& g = readout ? was_ : gate_[0];
            const double off = readout ? off_ : now_off_;
            const float a = readout ? (float)std::min(1.0, (kReadoutS - since) / 0.3) : 1, size = kReadoutPx * px;
            auto at = [&](double x, double y, float* X, float* Y) {
                *X = W / 2 + (float)x * size;
                *Y = H * kReadoutY - (float)y * size;
                return true;
            };
            const Rgb& ink = std::fabs(off) <= full(g) ? st.pal.next : st.pal.text;
            pen.disc(W / 2, H * kReadoutY, size * 1.22f, st.pal.ground, 0.62f * a, 28);
            figure(pen, at, g, g.ask(), 2.0f * px, st.pal.after, st.pal.after, st.pal.ground, 0.55f * a, 0);
            figure(pen, at, g, readout ? flown_ : now_, 2.4f * px, ink, ink, st.pal.ground, a, 0);
            // (the streaks only for one that gave something)
            if (readout && got_) ar::draw_streaks(pen, since, st);
        }
    }

    // What a gate can give and what it asks for, over it.
    void labels(const KindHost&, double t, const Pen& pen, const SceneState& st, ar::Scene* out) const override {
        const float px = pen.scale();
        auto put = [&](const char* s, double x, double y, float size, const Rgb& c, float a) {
            if (out->labels >= ar::Scene::kLabels) return;
            ar::Label& l = out->label[out->labels++];
            l = ar::Label();
            l.x = (float)x;
            l.y = (float)y;
            l.size = size;
            l.colour = c;
            l.alpha = a;
            std::snprintf(l.text, sizeof(l.text), "%s", s);
        };
        // The points won and how far off it was, to each side of the drawing.
        const double since = t - pass_t_;
        if (since >= 0 && since < kReadoutS && done_ && scored_) {
            char won[12];
            std::snprintf(won, sizeof(won), "+%d", got_);
            const Rgb& c = got_ == was_.most ? st.pal.next : got_ ? st.pal.text : kWarn;
            const float a = (float)std::min(1.0, (kReadoutS - since) / 0.3), y = pen.lens().h * kReadoutY, x = pen.lens().w / 2.0f, side = (kReadoutPx * 1.22f + 18) * px;
            put(won, x - side - 0.32 * 56 * px * std::string(won).size(), y + 20 * px, 56, c, a);
            put(said_, x + side + 0.32 * 34 * px * std::string(said_).size(), y + 12 * px, 34, c, a);
        }
        for (int i = std::min(n_, 2) - 1; i >= 0; i--) {
            const Gate& g = gate_[i];
            double u, v, cu, cv, d;
            if (!pen.point(g.c, &cu, &cv, &d) || !pen.point(g.c - Vec3{ 0, 0, kRadiusM + 1.25 }, &u, &v)) continue;
            if (d < 7 || !pen.lens().inside(cu, cv, 0) || (i && in_the_way(pen, gate_[0], g))) continue;
            char b[32];
            words(g, b, sizeof(b));
            // Its number on a plate over it, as AR Gates' have; then its points and the move.
            ar::Plate p;
            p.x = (float)u;
            p.y = (float)v;
            p.size = (float)std::min(64.0, std::max(22.0, pen.lens().f * 0.9 / d));
            p.colour = i ? st.pal.after : st.pal.next;
            p.alpha = i ? 0.65f : 1;
            p.number = done_ + i + 1;
            if (pen.lens().inside(u, v)) out->plates.push_back(p);
            // Clear of the gate whichever way it leans in the picture.
            const float big = (i ? 34 : 54) * px, small = i ? 0 : 30 * px, wide = 0.32f * std::max(big * 3, small * (float)std::string(b).size()), high = (big + small) * 0.6f;
            double fx = u - cu, fy = v - cv;
            const double l = std::hypot(fx, fy);
            if (l < 1) { fx = 0; fy = -1; } else { fx /= l; fy /= l; }
            // (the drawing is never smaller than so much, the gate may be)
            const double off = std::max(l + 0.6 * p.size, (i ? 50.0 : 66.0) * px) + wide * std::fabs(fx) + high * std::fabs(fy) + 6 * px;
            double x = cu + fx * off, y = cv + fy * off;
            // Not under the panel at the top, nor what the last gate gave: then below the gate.
            const double top = (since >= 0 && since < kReadoutS ? 440 : 330) * px;
            if (y < top && std::fabs(x - pen.lens().w / 2.0) < 480 * px) { x = cu - fx * off; y = std::max(top, cv - fy * off); }
            if (!pen.lens().inside(x, y, 20 * px)) continue;
            char n[12];
            std::snprintf(n, sizeof(n), "%d", g.most);
            put(n, x, y + (i ? 0.35 * big : 0.1 * big), i ? 34 : 54, i ? st.pal.after : st.pal.next, i ? 0.8f : 1);
            if (!i) put(b, x, y + 0.1 * big + small * 1.1, 30, st.pal.text, 1);
        }
    }

    int targets(Vec3* out, int max) const override {
        const int n = std::min(n_, max);
        for (int i = 0; i < n; i++) out[i] = gate_[i].c;
        return n;
    }

    bool get(KindHost& h, lua_State* L, const char* key) override {
        L_ = L;
        const std::string k = key;
        if (k == "count") lua_pushinteger(L, n_);
        else if (k == "done") lua_pushinteger(L, done_);
        else if (k == "due") lua_pushnumber(L, n_ ? due_ - h.now() : 0);
        else if (k == "gap") lua_pushnumber(L, o_.gap_s);
        else if (k == "gap_more") lua_pushnumber(L, o_.gap_more_s);
        else if (k == "spread") lua_pushnumber(L, o_.spread);
        else if (k == "held") { if (n_ && now_known_) lua_pushnumber(L, now_); else lua_pushnil(L); }
        else if (k == "off") { if (n_ && now_known_) lua_pushnumber(L, now_off_); else lua_pushnil(L); }
        else if (k == "course") lua_pushcfunction(L, l_course, "course");
        else if (k == "lay") lua_pushcfunction(L, l_lay, "lay");
        else if (k == "grow") lua_pushcfunction(L, l_grow, "grow");
        else if (k == "score") lua_pushcfunction(L, l_score, "score");
        else if (k == "miss") lua_pushcfunction(L, l_miss, "miss");
        else if (k == "take_down") lua_pushcfunction(L, l_take_down, "take_down");
        else if (k == "move") lua_pushcfunction(L, l_move, "move");
        else if (k == "side") lua_pushcfunction(L, l_side, "side");
        else if (k == "ask") lua_pushcfunction(L, l_ask, "ask");
        else if (k == "points") lua_pushcfunction(L, l_points, "points");
        else if (k == "words") lua_pushcfunction(L, l_words, "words");
        else if (k == "dist") lua_pushcfunction(L, l_dist, "dist");
        else if (k == "pos") lua_pushcfunction(L, l_pos, "pos");
        else return false;
        return true;
    }
    bool set(KindHost& h, lua_State* L, const char* key, int value) override {
        const std::string k = key;
        if (k != "due" && k != "gap" && k != "gap_more" && k != "spread") return false;
        const double v = luaL_checknumber(L, value);
        if (k == "due") {
            if (!(v >= 0 && v <= 3600)) kind_error(L, "attitude_gates.due must be from 0 to 3600 seconds");
            due_ = h.now() + v;
        } else if (k == "gap") {
            if (!(v >= 2 && v <= 30)) kind_error(L, "attitude_gates.gap must be from 2 to 30 seconds");
            o_.gap_s = v;
        } else if (k == "gap_more") {
            if (!(v >= 0 && v <= 10)) kind_error(L, "attitude_gates.gap_more must be from 0 to 10 seconds");
            o_.gap_more_s = v;
        } else {
            if (!(v >= 0.5 && v <= 2)) kind_error(L, "attitude_gates.spread must be from 0.5 to 2");
            o_.spread = v;
        }
        return true;
    }

private:
    // What outlives the gates themselves: they are made anew with each flight, and with Down.
    struct Kept {
        double speed = 10;           // the ground speed, eased over 3 s
        Vec3 at;                     // the quad
        Quat body;                   // and its attitude at the last picture
        double body_t = -1e9, seen_t = -1e9;
    };

    static AttitudeGates* me(lua_State* L, KindHost** h) {
        Kind* k = kind_arg(L, h);
        if (k && std::string(k->name()) != "attitude_gates") kind_error(L, "this is for attitude_gates (write gates:lay(), with a colon)");
        if (k) static_cast<AttitudeGates*>(k)->L_ = L;
        return static_cast<AttitudeGates*>(k);
    }
    // gates:course(moves): what each gate of a new course asks, in order. Whatever is up comes down.
    static int l_course(lua_State* L) {
        KindHost* h = nullptr;
        AttitudeGates* g = me(L, &h);
        luaL_checktype(L, 2, LUA_TTABLE);
        const int n = lua_objlen(L, 2);
        if (n < 1 || n > kMostCourse) kind_error(L, "gates:course(moves): from 1 to " + std::to_string(kMostCourse) + " moves, like { \"level\", \"bank45\" }");
        Move plan[kMostCourse];
        for (int i = 0; i < n; i++) {
            lua_rawgeti(L, 2, i + 1);
            const char* s = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
            int m = -1;
            for (int k = 0; k < AirRace::kMoves; k++)
                if (!std::strcmp(s, kMoveNames[k])) m = k;
            if (m < 0) kind_error(L, "gates:course(moves): a move is one of \"level\", \"bank45\", \"bank90\", \"upside_down\", \"backward\"");
            plan[i] = (Move)m;
            lua_pop(L, 1);
        }
        if (!g) return 0;
        h->charge(n);
        std::copy(plan, plan + n, g->plan_);
        g->plan_n_ = n;
        g->n_ = g->done_ = 0;
        g->scored_ = g->now_known_ = false;
        g->pass_t_ = g->retry_t_ = -1e9;
        return 0;
    }
    // gates:lay(): the first few of the course, from where the quad is. False: no room for them now (or not flying).
    static int l_lay(lua_State* L) {
        KindHost* h = nullptr;
        AttitudeGates* g = me(L, &h);
        bool ok = false;
        // (never from out of the field: that is not the script's to allow)
        if (g && g->plan_n_ && h->step() && h->field() && !h->field()->far(h->step()->b)) {
            h->charge(150);
            g->fresh(*h->step());
            ok = g->lay(*h, *h->step(), *h->field());
            h->note(ok ? "attitude_gates laid: " + std::to_string(g->n_) + " gates" : std::string("attitude_gates: no room to lay them"));
        } else if (g) g->n_ = 0;
        lua_pushboolean(L, ok);
        return 1;
    }
    // gates:grow(): as many more of the course as there is room for and may be up. How many are up then.
    static int l_grow(lua_State* L) {
        KindHost* h = nullptr;
        AttitudeGates* g = me(L, &h);
        if (g && h->step() && h->field()) {
            h->charge(60);
            g->fresh(*h->step());
            while (g->grow(*h, *h->field())) {}
        }
        lua_pushinteger(L, g ? g->n_ : 0);
        return 1;
    }
    // gates:score(points, words): the first is done with, and gave so much; words: what is said of how it was flown.
    static int l_score(lua_State* L) {
        KindHost* h = nullptr;
        AttitudeGates* g = me(L, &h);
        const double got = luaL_checknumber(L, 2);
        const char* said = luaL_optstring(L, 3, "");
        if (!(got >= 0 && got <= 100000)) kind_error(L, "gates:score(points, words): points from 0 to 100000");
        if (!g || !g->n_) return 0;
        g->got_ = (int)std::lround(got);
        std::snprintf(g->said_, sizeof(g->said_), "%s", said);
        g->scored_ = true;
        g->drop();
        return 0;
    }
    // gates:miss(): the first is done with, and was not flown through.
    static int l_miss(lua_State* L) {
        KindHost* h = nullptr;
        AttitudeGates* g = me(L, &h);
        if (!g || !g->n_) return 0;
        g->scored_ = false;
        g->drop();
        return 0;
    }
    // gates:take_down(): none are up; those that were are still to come.
    static int l_take_down(lua_State* L) {
        KindHost* h = nullptr;
        if (AttitudeGates* g = me(L, &h)) {
            g->n_ = 0;
            g->now_known_ = false;
        }
        return 0;
    }
    // Of gate i (1: the one to fly to).
    static const Gate* gate_arg(lua_State* L, KindHost** h) {
        AttitudeGates* g = me(L, h);
        const int i = luaL_checkinteger(L, 2);
        return g && i >= 1 && i <= g->n_ ? &g->gate_[i - 1] : nullptr;
    }
    static int l_move(lua_State* L) {
        KindHost* h = nullptr;
        if (const Gate* g = gate_arg(L, &h)) lua_pushstring(L, kMoveNames[g->move]); else lua_pushnil(L);
        return 1;
    }
    static int l_side(lua_State* L) {
        KindHost* h = nullptr;
        if (const Gate* g = gate_arg(L, &h)) lua_pushinteger(L, g->side); else lua_pushnil(L);
        return 1;
    }
    static int l_ask(lua_State* L) {
        KindHost* h = nullptr;
        if (const Gate* g = gate_arg(L, &h)) lua_pushnumber(L, g->ask()); else lua_pushnil(L);
        return 1;
    }
    static int l_points(lua_State* L) {
        KindHost* h = nullptr;
        if (const Gate* g = gate_arg(L, &h)) lua_pushinteger(L, g->most); else lua_pushnil(L);
        return 1;
    }
    static int l_words(lua_State* L) {
        KindHost* h = nullptr;
        AttitudeGates* self = me(L, &h);
        const int i = luaL_checkinteger(L, 2);
        if (!self || i < 1 || i > self->n_) { lua_pushnil(L); return 1; }
        char b[32];
        self->words(self->gate_[i - 1], b, sizeof(b));
        lua_pushstring(L, b);
        return 1;
    }
    static int l_dist(lua_State* L) {
        KindHost* h = nullptr;
        const Gate* g = gate_arg(L, &h);
        if (!g || !h->step()) { lua_pushnumber(L, 0); return 1; }
        lua_pushnumber(L, norm(g->c - h->step()->b));
        return 1;
    }
    static int l_pos(lua_State* L) {
        KindHost* h = nullptr;
        const Gate* g = gate_arg(L, &h);
        if (!g || !h->field()) { lua_pushnil(L); return 1; }
        const Vec3 c = g->c - Vec3{ h->field()->home.x, h->field()->home.y, 0 };
        lua_pushvector(L, (float)c.y, (float)c.x, (float)-c.z);
        return 1;
    }

    double full(const Gate& g) const { return g.spun() ? o_.full_spun : o_.full; }

    // What a gate asks for, as it is read: "LEFT 45°".
    void words(const Gate& g, char* b, size_t n) const {
        switch (g.move) {
        case AirRace::kBank45: case AirRace::kBank90:
            std::snprintf(b, n, "%s %d\xC2\xB0", o_.word[g.side < 0 ? kWordLeft : kWordRight].c_str(), g.move == AirRace::kBank45 ? 45 : 90);
            break;
        case AirRace::kUpsideDown: std::snprintf(b, n, "%s", o_.word[kWordUpsideDown].c_str()); break;
        case AirRace::kBackward: std::snprintf(b, n, "%s", o_.word[kWordBackward].c_str()); break;
        default: std::snprintf(b, n, "%s", o_.word[kWordLevel].c_str());
        }
    }

    // Once a picture, whichever comes first, the script's lay() or the watching: where the quad is, and how fast.
    void fresh(const Step& s) {
        if (k_->seen_t == s.t) return;
        k_->seen_t = s.t;
        k_->at = s.b;
        k_->speed += (std::hypot(s.v.x, s.v.y) - k_->speed) * std::min(1.0, (s.t - s.t0) / 3);
    }

    // The first is done with.
    void drop() {
        for (int i = 1; i < n_; i++) gate_[i - 1] = gate_[i];
        n_ = std::max(0, n_ - 1);
        done_++;
    }

    // ---- where the gates go

    double gap_s(Move from, Move to) const { return o_.gap_s + (hard(from) || hard(to) ? o_.gap_more_s : 0); }

    // Metres, from the last put up.
    double gap_to(Move to, const Field& f) const {
        const double gap = std::min(AirRace::kFastMs, std::max(AirRace::kSlowMs, k_->speed)) * gap_s(from_.move, to) * o_.spread;
        return f.bounded() ? gap : std::min(gap, 0.9 * f.radius);
    }

    // Clear of those up, and of the way through them.
    bool apart(const Vec3& c, double gap) const {
        const Vec3& at_ = k_->at;
        // (the last put up is where the way to it starts: that turns, so it may be nearer as the crow flies)
        for (int i = 0; i + 1 < n_; i++) if (std::hypot(gate_[i].c.x - c.x, gate_[i].c.y - c.y) < 0.75 * gap) return false;
        // Nor where the quad is, just through one and turning to the next.
        if (n_ && std::hypot(at_.x - c.x, at_.y - c.y) < 0.5 * gap) return false;
        for (int i = 0; i < n_; i++) {
            Vec3 from = i ? gate_[i - 1].c : at_;
            for (int j = 0; j <= 4; j++) {
                const Vec3 to = j < 4 ? gate_[i].on[j] : gate_[i].c;
                if (off_line(from, to, c) < 4 * kRadiusM) return false;
                from = to;
            }
        }
        return true;
    }

    // The gate itself: how the course has the quad fly it, to the side the line can go on to.
    void fit(KindHost& h, Gate* g, bool right, bool left, const Field& f) {
        if (g->move == AirRace::kBank90 && (f.angle_mode || lowest(g->c, f) < AirRace::kLow90M)) g->move = AirRace::kBank45;
        if (g->move == AirRace::kUpsideDown && (f.angle_mode || lowest(g->c, f, AirRace::kUpsideDown) < AirRace::kLowOverM)) g->move = AirRace::kBank45;
        const bool sided = g->move == AirRace::kBank45 || g->move == AirRace::kBank90;
        if (!sided) g->side = 0;
        else if (!g->side) g->side = right && left ? (h.rng().next() & 1 ? 1 : -1) : right ? 1 : -1;
        g->most = o_.points[g->move];
    }

    // The ground is known only so far about the quad, and gates go up farther off than that: nearer, one
    // that turns out to hang low over it goes up as far as it should have been, while there is still
    // the way to climb.
    void lift(KindHost& h, const Vec3& quad, const Field& f) {
        for (int i = 0; i < n_; i++) {
            Gate& g = gate_[i];
            if (!f.ground.has(g.c) || std::hypot(g.c.x - quad.x, g.c.y - quad.y) < AirRace::kLiftM) continue;
            auto under = [&] { return -g.c.z - kRadiusM - f.rise(g.c) - lowest(g.c, f, g.move); };
            fit(h, &g, turn_fits(g.c, g.heading, 1, f), turn_fits(g.c, g.heading, -1, f), f);
            if (under() < -0.5) g.c.z = std::min(g.c.z, -f.height(f.rise(g.c) + lowest(g.c, f, g.move) + kRadiusM, kRadiusM, g.c));
            if (i == n_ - 1) from_ = g;
        }
    }

    bool put_up(KindHost& h, Vec3 c, double heading, double gap, const Vec3* on, const Field& f) {
        ar::Rng& rng_ = h.rng();
        const bool right = turn_fits(c, heading, 1, f), left = turn_fits(c, heading, -1, f);
        if (!right && !left) return false;
        Gate g;
        g.c = c;
        g.heading = heading;
        g.move = plan_[done_ + n_];
        for (int i = 0; i < 4; i++) g.on[i] = on ? on[i] : lerp(from_.c, c, (i + 1) / 5.0);
        fit(h, &g, right, left, f);
        const double h0 = -from_.c.z - (from_.move == AirRace::kBank90 ? 1.5 : from_.move == AirRace::kUpsideDown ? 6 : 0);   // (a little lower after one that costs height)
        double lo, hi, up = h0 + rng_.in(-3, 3);
        if (f.flown.at(c, &lo, &hi)) up = rng_.in(lo, hi);
        if (from_.move == AirRace::kUpsideDown) up = std::min(up, h0 + 2);
        up = std::min(h0 + 0.1 * gap, std::max(h0 - 0.1 * gap, up));
        c.z = -f.height(std::max(up, f.rise(c) + lowest(c, f, g.move) + kRadiusM), kRadiusM, c);
        g.c = c;
        gate_[n_++] = from_ = g;
        return true;
    }

    // One more; false: no room for one now.
    bool grow(KindHost& h, const Field& f) {
        ar::Rng& rng_ = h.rng();
        if (n_ >= o_.ahead || done_ + n_ >= plan_n_) return false;
        const double r = turn_radius(f);
        const Move next = plan_[done_ + n_];
        const double full = gap_to(next, f), line_up = turn_before(next), part = hard(next) ? 0.45 : 0.6;
        // The third goes up only with all of the gap, the second with nearly; the one to fly to now has to be somewhere.
        const double least = n_ == 0 ? 0.35 : n_ == 1 ? 0.85 : 1;
        double best = -1e9, lo, hi, m = 0;
        Leg to{};
        for (double k = 1; k > least - 0.01 && best < -1e8; k -= 0.05) {
            const double gap = k * full;
            for (int i = 0; i < 64; i++) {
                // To the side of the bank, as far as such a bank turns; where there is no room for that, farther round, or back.
                const bool easy = i < 24;
                if (!easy && best > -1e8) break;
                const int own = from_.side ? from_.side : rng_.next() & 1 ? 1 : -1, side = i < 44 ? own : -own;
                const double a = easy ? std::min(line_up, turn_after(from_.move) * rng_.in(0.7, 1.3)) : rng_.in(10 * kDeg, 200 * kDeg), g = gap * rng_.in(1.0, 1.15);
                const Leg w = leg(from_.c, from_.heading, a * side, g, r, part);
                const double straight = std::hypot(w.p.x - from_.c.x, w.p.y - from_.c.y);
                if (!f.inside(w.p, kRadiusM) || f.out(w.p) < o_.home_m || !apart(w.p, gap)) continue;
                if (straight < 0.5 * gap || dot(w.p - from_.c, along(w.heading)) < 10) continue;   // (never beside the last, nor facing away)
                bool in = true;
                for (const Vec3& p : w.on) in = in && f.inside(p);
                if (!in || (!turn_fits(w.p, w.heading, 1, f) && !turn_fits(w.p, w.heading, -1, f))) continue;
                const double q = (f.flown.at(w.p, &lo, &hi) ? 1 : 0) + rng_.unit() + (easy ? 0 : 2 * std::min(1.0, straight / gap));
                if (q > best) { best = q; to = w; m = g; }
            }
        }
        // Round the turn that is known to have the room, as far as it goes.
        for (int k = 0; k < 2 && best < -1e8 && !n_; k++) {
            const int side = (from_.side ? from_.side : 1) * (k ? -1 : 1);
            if (!turn_fits(from_.c, from_.heading, side, f)) continue;
            for (double s = std::min(full, kPi * r); s > 14 && best < -1e8; s -= 2) {
                const double a = s / r * side, h1 = from_.heading + a;
                const Vec3 p{ from_.c.x + r * side * (std::sin(h1) - std::sin(from_.heading)), from_.c.y - r * side * (std::cos(h1) - std::cos(from_.heading)), from_.c.z };
                if (f.out(p) < o_.home_m || dot(p - from_.c, along(h1)) < 3) continue;   // (nor put up with the quad past it already)
                best = 0;
                m = s;
                to.p = p;
                to.heading = h1;
                for (int i = 0; i < 4; i++) to.on[i] = lerp(from_.c, p, (i + 1) / 5.0);
            }
        }
        return best > -1e8 && put_up(h, to.p, wrap(to.heading), m, to.on, f);
    }

    // The next few, from the quad.
    bool lay(KindHost& h, const Step& s, const Field& f) {
        ar::Rng& rng_ = h.rng();
        const double kFirstM = o_.first_m;
        n_ = 0;
        due_ = s.t + o_.due_s;
        retry_t_ = -1e9;
        Vec3 spot[60];
        int n = 0;
        if (f.bounded()) {
            n = f.play.widest() >= kEdgeM + kTightM ? f.play.spots(rng_, kEdgeM, f.home, o_.home_m, spot, 60) : 0;
            h.no_room(!n);
            if (!n) return false;
        }
        const double ahead = h.heading_of(s);
        for (int tries = 0; tries < 6 && !n_; tries++) {
            double best = -1e9, hd = 0;
            Vec3 at;
            for (int i = 0; i < 60; i++) {
                Vec3 c;
                if (f.bounded()) {
                    if (i >= n) break;
                    c = spot[i];
                } else {
                    c = s.b + along(ahead + rng_.in(-1, 1) * (tries < 2 ? 40 * kDeg : kPi)) * rng_.in(kFirstM - 10, kFirstM + 10);
                    if (!f.inside(c, kRadiusM) || f.out(c) < o_.home_m) continue;
                }
                if (std::hypot(c.x - s.b.x, c.y - s.b.y) < (tries < 3 ? 25 : 15)) continue;
                const double w = way(s.b, c) + rng_.in(-1, 1) * (tries < 4 ? 15 * kDeg : kPi);
                if (!turn_fits(c, w, 1, f) && !turn_fits(c, w, -1, f)) continue;
                const double q = h.worth(s, f, c, kFirstM - 10, kFirstM + 10, Vec3{ 1e9, 1e9, 0 });
                if (q > best) { best = q; at = c; hd = w; }
            }
            if (best < -1e8) continue;
            from_ = Gate();
            from_.c = { s.b.x, s.b.y, -s.height };
            put_up(h, at, wrap(hd), 40, nullptr, f);
        }
        h.no_room(f.bounded() && !n_);
        while (n_ && grow(h, f)) {}
        return n_ > 0;
    }

    Options o_;
    lua_State* L_ = nullptr;
    std::shared_ptr<Kept> k_;
    Move plan_[kMostCourse] = {};    // what each gate of the course asks, in order
    int plan_n_ = 0;
    Gate gate_[kMostAhead], from_;   // from_: the last put up, where the line goes on from
    int n_ = 0, done_ = 0;
    double due_ = 0, retry_t_ = -1e9;
    double pass_t_ = -1e9;           // the last gate flown through: when,
    double off_ = 0, flown_ = 0;     // how,
    Gate was_;                       // which,
    int got_ = 0;                    // and what the script gave for it, with what it said
    bool scored_ = false;            // (the last one done with was flown through)
    char said_[32] = "";
    double now_ = 0, now_off_ = 0;   // how the quad is held now, for the next gate
    bool now_known_ = false;
};

// ---- columns

class Columns : public Kind {
public:
    static constexpr int kMost = 32;

    Columns(int places, double full) : places_(places), full_((float)full) {}

    const char* name() const override { return "columns"; }
    const char* keys() const override { return "count, add(got, most), clear(), show(after), sum(), hide(), up, gone, kind, remove()"; }
    bool stays() const override { return true; }

    void sense(KindHost&, int, const Step&, const Field&) override {}
    int targets(Vec3*, int) const override { return 0; }

    // How it went: a column for each part, as high as its points, filled by what it gave.
    void draw(const KindHost& h, double t, const Pen& pen, const SceneState& st) const override {
        const bool sums = (shown_ && t - show_t_ > show_after_) || (!h.flying() && t >= land_t_ && t < land_t_ + ar::Game::kSummaryS);
        if (!sums || !n_) return;
        const float px = pen.scale();
        const float W = (float)pen.lens().w, H = (float)pen.lens().h;
        const float bw = 30 * px, gap = 10 * px, high = 78 * px, foot = H * 0.335f;
        const float x0 = W / 2 - (places_ * (bw + gap) - gap) / 2;
        pen.rect(x0 - 18 * px, foot - high - 14 * px, places_ * (bw + gap) - gap + 36 * px, high + 28 * px, st.pal.ground, 0.62f);
        for (int i = 0; i < places_; i++) {
            const float x = x0 + i * (bw + gap);
            if (i >= n_) { pen.rect(x, foot - 3 * px, bw, 3 * px, st.pal.other, 0.5f); continue; }
            const Part& r = part_[i];
            const float full = high * r.most / full_, got = r.most ? full * r.got / r.most : 0;
            pen.rect(x, foot - full, bw, full, st.pal.other, 0.3f);
            pen.rect(x, foot - std::max(got, 3 * px), bw, std::max(got, 3 * px), !r.got ? kWarn : r.got == r.most ? st.pal.next : st.pal.after, 1);
        }
    }

    bool get(KindHost&, lua_State* L, const char* key) override {
        const std::string k = key;
        if (k == "count") lua_pushinteger(L, n_);
        else if (k == "add") lua_pushcfunction(L, l_add, "add");
        else if (k == "clear") lua_pushcfunction(L, l_clear, "clear");
        else if (k == "show") lua_pushcfunction(L, l_show, "show");
        else if (k == "sum") lua_pushcfunction(L, l_sum, "sum");
        else if (k == "hide") lua_pushcfunction(L, l_hide, "hide");
        else return false;
        return true;
    }

private:
    struct Part { int got = 0, most = 0; };

    static Columns* me(lua_State* L, KindHost** h) {
        Kind* k = kind_arg(L, h);
        if (k && std::string(k->name()) != "columns") kind_error(L, "this is for columns (write columns:add(got, most), with a colon)");
        return static_cast<Columns*>(k);
    }
    // columns:add(got, most): the next part gave so much of what it could.
    static int l_add(lua_State* L) {
        KindHost* h = nullptr;
        Columns* c = me(L, &h);
        const double got = luaL_checknumber(L, 2), most = luaL_checknumber(L, 3);
        if (!(got >= 0 && most >= 0 && got <= most && most <= 100000)) kind_error(L, "columns:add(got, most): got is from 0 to most");
        if (c && c->n_ < c->places_) c->part_[c->n_++] = { (int)std::lround(got), (int)std::lround(most) };
        return 0;
    }
    // columns:clear(): none, and not shown.
    static int l_clear(lua_State* L) {
        KindHost* h = nullptr;
        if (Columns* c = me(L, &h)) {
            c->n_ = 0;
            c->shown_ = false;
        }
        return 0;
    }
    // columns:show(after): in the picture once so many seconds have gone by, until hide() or clear().
    static int l_show(lua_State* L) {
        KindHost* h = nullptr;
        Columns* c = me(L, &h);
        const double after = luaL_optnumber(L, 2, 0);
        if (!(after >= 0 && after <= 60)) kind_error(L, "columns:show(after): from 0 to 60 seconds");
        if (!c) return 0;
        c->shown_ = true;
        c->show_t_ = h->now();
        c->show_after_ = after;
        return 0;
    }
    // columns:sum(): in mode.land - in the picture for as long as the summary is read.
    static int l_sum(lua_State* L) {
        KindHost* h = nullptr;
        if (Columns* c = me(L, &h)) c->land_t_ = h->now();
        return 0;
    }
    static int l_hide(lua_State* L) {
        KindHost* h = nullptr;
        if (Columns* c = me(L, &h)) {
            c->shown_ = false;
            c->land_t_ = -1e18;
        }
        return 0;
    }

    const int places_;
    const float full_;               // the points a column as high as there is room for stands for
    Part part_[kMost];
    int n_ = 0;
    bool shown_ = false;
    double show_t_ = 0, show_after_ = 0, land_t_ = -1e18;
};

std::shared_ptr<Kind> make_gates(KindHost& h, lua_State* L, int opts) {
    const char* w = "world.add: attitude_gates";
    kind_keys(L, opts, w, { "ahead", "first", "clear_of_home", "gap", "gap_more", "spread", "due", "full", "full_backward", "points", "words" });
    AttitudeGates::Options o;
    o.ahead = (int)kind_num(L, opts, "ahead", AirRace::kAhead, 1, AttitudeGates::kMostAhead, w);
    o.first_m = kind_num(L, opts, "first", AirRace::kFirstM, 35, 150, w);
    o.home_m = kind_num(L, opts, "clear_of_home", AirRace::kHomeM, AirRace::kHomeM, 100, w);
    o.gap_s = kind_num(L, opts, "gap", 8, 2, 30, w);
    o.gap_more_s = kind_num(L, opts, "gap_more", 0, 0, 10, w);
    o.spread = kind_num(L, opts, "spread", 1, 0.5, 2, w);
    o.due_s = kind_num(L, opts, "due", AirRace::kLateS, 1, 3600, w);
    o.full = kind_num(L, opts, "full", AirRace::kFullDeg, 1, 45, w);
    o.full_spun = kind_num(L, opts, "full_backward", AirRace::kFullSpunDeg, 1, 60, w);
    for (int m = 0; m < AirRace::kMoves; m++) o.points[m] = AirRace::points_for((Move)m);
    for (int i = 0; i < kWords; i++) o.word[i] = kWordDefaults[i];
    lua_getfield(L, opts, "points");
    if (!lua_isnil(L, -1)) {
        if (!lua_istable(L, -1)) kind_error(L, std::string(w) + ": \"points\" is a table, like { level = 100, bank45 = 150 }");
        const int p = lua_gettop(L);
        kind_keys(L, p, "world.add: attitude_gates: points", { "level", "bank45", "bank90", "upside_down", "backward" });
        for (int m = 0; m < AirRace::kMoves; m++) o.points[m] = (int)std::lround(kind_num(L, p, kMoveNames[m], o.points[m], 0, 100000, "world.add: attitude_gates: points"));
    }
    lua_pop(L, 1);
    lua_getfield(L, opts, "words");
    if (!lua_isnil(L, -1)) {
        if (!lua_istable(L, -1)) kind_error(L, std::string(w) + ": \"words\" is a table, like { level = \"LEVEL\", left = \"LEFT\" }");
        const int p = lua_gettop(L);
        kind_keys(L, p, "world.add: attitude_gates: words", { "level", "left", "right", "upside_down", "backward" });
        for (int i = 0; i < kWords; i++) {
            lua_getfield(L, p, kWordKeys[i]);
            if (!lua_isnil(L, -1)) {
                size_t n = 0;
                const char* s = lua_type(L, -1) == LUA_TSTRING ? lua_tolstring(L, -1, &n) : nullptr;
                if (!s || n > 24) kind_error(L, std::string("world.add: attitude_gates: words: \"") + kWordKeys[i] + "\" must be text, 24 letters at most");
                o.word[i] = s;
            }
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    return std::make_shared<AttitudeGates>(h, L, o);
}

std::shared_ptr<Kind> make_columns(KindHost&, lua_State* L, int opts) {
    const char* w = "world.add: columns";
    kind_keys(L, opts, w, { "places", "full" });
    const int places = (int)kind_num(L, opts, "places", 12, 1, Columns::kMost, w);
    const double full = kind_num(L, opts, "full", 400, 1, 100000, w);
    return std::make_shared<Columns>(places, full);
}

}  // namespace

void race_kinds(std::vector<KindEntry>* out) {
    out->push_back({ "attitude_gates", make_gates, "" });   // (it raises pass, miss and expire: every script's own)
    out->push_back({ "columns", make_columns, "" });
}

}  // namespace armod
