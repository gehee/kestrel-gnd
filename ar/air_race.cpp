#include "ar/air_race.hpp"

#include <algorithm>
#include <cstdio>

#include "ar/scene.hpp"

namespace ar {

namespace {
constexpr double kReadoutS = 1.6;     // after a pass: how it was flown, over how it was asked for,
constexpr double kBlindM = 25;        // from so far off a gate that is out of sight
constexpr float kReadoutY = 0.30f, kReadoutPx = 46;   // so far down the picture, a drawing so large
using M = AirRace::Move;
constexpr M kPlan[AirRace::kLevels][AirRace::kGates] = {
    { M::kLevel, M::kLevel, M::kLevel, M::kLevel, M::kBank45, M::kBank45, M::kBank45, M::kBank45, M::kBank45, M::kBank45, M::kBank45, M::kBank45 },           // 1600 points
    { M::kLevel, M::kLevel, M::kLevel, M::kBank45, M::kBank45, M::kBank45, M::kBank45, M::kBank45, M::kBank90, M::kBank90, M::kBank90, M::kBank90 },           // 2050
    { M::kLevel, M::kLevel, M::kBank45, M::kBank45, M::kBank45, M::kBank45, M::kBank45, M::kBank90, M::kBank90, M::kBank90, M::kUpsideDown, M::kBackward },     // 2500
};

Vec3 along(double h) { return { std::cos(h), std::sin(h), 0 }; }
double wrap(double a) { return std::remainder(a, 2 * kPi); }
double way(const Vec3& a, const Vec3& b) { return std::atan2(b.y - a.y, b.x - a.x); }

// About how far the course turns after a gate so banked, radians.
double turn_after(AirRace::Move m) {
    switch (m) {
    case AirRace::kBank90: return 60 * kDeg;
    case AirRace::kBank45: return 35 * kDeg;
    case AirRace::kLevel: return 12 * kDeg;
    default: return 5 * kDeg;   // straight on: there is a nose or a horizon to bring back first
    }
}
// And at most how far to one it is to be lined up for beforehand: those that are not seen as they are flown through.
double turn_before(AirRace::Move m) { return (m == AirRace::kBackward || m == AirRace::kUpsideDown ? 15 : 180) * kDeg; }
// These want an easy one before them and after.
bool hard(AirRace::Move m) { return m >= AirRace::kBank90; }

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
Vec3 way_through(const Vec3& v, const AirRace::Gate& g) {
    return std::hypot(v.x, v.y) > 3 && dot(v, g.normal()) > 0 ? v : g.normal();
}

// The second gate seen on or against the first: only its hoop then, so that what the first asks
// for is read. Once the quad is all but in the first, it is the second that matters.
bool in_the_way(const Pen& pen, const AirRace::Gate& a, const AirRace::Gate& b) {
    double ua, va, da, ub, vb, db;
    if (!pen.point(a.c, &ua, &va, &da) || !pen.point(b.c, &ub, &vb, &db) || da < 8) return false;
    return std::hypot(ub - ua, vb - va) < pen.lens().f * AirRace::kRadiusM * (1.1 / da + 1.1 / db) + 40 * pen.scale();
}

void words(const AirRace::Gate& g, char* b, size_t n) {
    const char* side = g.side < 0 ? "LEFT" : "RIGHT";
    switch (g.move) {
    case AirRace::kBank45: case AirRace::kBank90: std::snprintf(b, n, "%s %d\xC2\xB0", side, g.move == AirRace::kBank45 ? 45 : 90); break;
    case AirRace::kUpsideDown: std::snprintf(b, n, "UPSIDE DOWN"); break;
    case AirRace::kBackward: std::snprintf(b, n, "BACKWARD"); break;
    default: std::snprintf(b, n, "LEVEL");
    }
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
void figure(const Pen& pen, const At& at, const AirRace::Gate& g, double deg, float w, const Rgb& c, const Rgb& nose, const Rgb& ground, float a, float rim) {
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
}  // namespace

bool bank_about(const Quat& q, const Vec3& dir, double* deg) {
    const Quat rel = motion::qmul(motion::qconj(from_euler(0, 0, std::atan2(dir.y, dir.x) / kDeg)), q);
    if (std::hypot(rel.w, rel.x) < 0.35) return false;   // (turned about 140 degrees away from it, or more)
    *deg = std::remainder(2 * std::atan2(rel.x, rel.w) / kDeg, 360.0);
    return true;
}

int AirRace::points_for(Move m) {
    static constexpr int kPoints[kMoves] = { 100, 150, 250, 400, 400 };
    return kPoints[m];
}

bool AirRace::held(const Gate& g, const Quat& q, const Vec3& dir, double* deg, double* off) {
    const Vec3 up = rotate(q, { 0, 0, -1 });
    const double h = std::atan2(dir.y, dir.x), sh = std::sin(h), ch = std::cos(h);
    if (g.spun()) {
        const Vec3 nose = rotate(q, { 1, 0, 0 });
        if (std::hypot(nose.x, nose.y) < 0.2) return false;   // straight up or down
        *deg = std::remainder((std::atan2(nose.y, nose.x) - h) / kDeg, 360.0);
        *off = std::fabs(*deg) - 180;
        // Leaned over too far: as far off as that is over, whichever is the worse.
        const double over = std::acos(std::max(-1.0, std::min(1.0, -up.z))) / kDeg - kUprightDeg + kFullSpunDeg;
        if (over > kFullSpunDeg && over > std::fabs(*off)) *off = std::copysign(over, *off);
        return true;
    }
    if (g.move == kUpsideDown) {
        // Which way is up as seen along the way it flies: a half flip gets there as well as a half roll.
        const double side = up.y * ch - up.x * sh, high = -up.z;
        if (std::hypot(side, high) < 0.3) return false;
        *deg = std::atan2(side, high) / kDeg;
        *off = std::fabs(*deg) - 180;
        return true;
    }
    if (!bank_about(q, dir, deg)) return false;
    *off = std::remainder(*deg - g.ask(), 360.0) * (g.side ? g.side : 1);
    return true;
}

int AirRace::score_of(int most, double off, double full, double none) {
    const double k = (none - std::fabs(off)) / (none - full);
    return !(k > 0) ? 0 : k >= 1 ? most : (int)std::lround(most * k / 5) * 5;
}

int AirRace::most() const {
    int m = 0;
    for (int i = 0; i < done_; i++) m += result_[i].most;
    return m;
}

std::string AirRace::best_text() const { return best() ? std::to_string(best()) + " POINTS" : std::string(); }

const char* AirRace::level_name(Level l) { return l == kEasy ? "EASY" : l == kMedium ? "MEDIUM" : "HARD"; }

void AirRace::set_level(double t, Level l) {
    if (l == level_) return;
    level_ = l;
    begin(t);
}

void AirRace::begin(double) {
    state_ = kReady;
    far_ = now_known_ = false;
    n_ = done_ = score_ = 0;
    before_ = best();
    pass_t_ = -1e9;
    t0_ = t1_ = -1;
    look_t_ = -1e9;
    // The same moves every race, so that every race is worth as much, in an order of its own: the
    // first level, and never two hard ones in a row - after one there is height, or the way ahead, to win back.
    bool ok = false;
    std::copy(kPlan[level_], kPlan[level_] + kGates, plan_);
    while (!ok) {
        for (int i = kGates - 1; i > 1; i--) std::swap(plan_[i], plan_[1 + rng_.next() % i]);
        ok = true;
        for (int i = 1; i < kGates; i++) ok = ok && !(hard(plan_[i]) && hard(plan_[i - 1]));
    }
}

void AirRace::end(double) {
    n_ = 0;
    now_known_ = false;
}

// ---- where the gates go

double AirRace::turn_radius(const Field& f) {
    return f.bounded() ? std::min(30.0, std::max(kTightM, (f.play.widest() - kEdgeM) * 0.4)) : std::min(30.0, (f.radius - 10) / 2.5);
}

// Whether the tightest turn to one side from p, heading h, stays in the field all the way round:
// then the line can always go on from there.
bool AirRace::turn_fits(const Vec3& p, double h, int side, const Field& f) {
    const double r = turn_radius(f);
    const Vec3 c{ p.x - std::sin(h) * r * side, p.y + std::cos(h) * r * side, 0 };
    if (f.bounded()) return f.play.at_least(c, r + kEdgeM - 1e-4);
    return f.out(c) + r <= f.radius - kRadiusM - 1;
}

double AirRace::lowest(const Vec3& c, const Field& f, Move m) {
    return std::max(f.low, std::min(m == kUpsideDown ? kLowOverM : kLowM, f.top() - f.rise(c) - 2 * kRadiusM - 4));
}

double AirRace::gap_s(Level l, Move from, Move to) {
    static constexpr double kS[kLevels] = { 8.0, 6.5, 5.5 }, kMoreS[kLevels] = { 0, 1.0, 2.0 };
    return kS[l] + (hard(from) || hard(to) ? kMoreS[l] : 0);
}

double AirRace::gap_to(Move to, const Field& f) const {
    const double gap = std::min(kFastMs, std::max(kSlowMs, speed_)) * gap_s(level_, from_.move, to) * spread_;
    return f.bounded() ? gap : std::min(gap, 0.9 * f.radius);
}

bool AirRace::apart(const Vec3& c, double gap) const {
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

// The gate itself: how the plan has the quad fly it, to the side the line can go on to.
void AirRace::fit(Gate* g, bool right, bool left, const Field& f) {
    if (g->move == kBank90 && (f.angle_mode || lowest(g->c, f) < kLow90M)) g->move = kBank45;
    if (g->move == kUpsideDown && (f.angle_mode || lowest(g->c, f, kUpsideDown) < kLowOverM)) g->move = kBank45;
    const bool sided = g->move == kBank45 || g->move == kBank90;
    if (!sided) g->side = 0;
    else if (!g->side) g->side = right && left ? (rng_.next() & 1 ? 1 : -1) : right ? 1 : -1;
    g->most = points_for(g->move);
}

// The ground is known only so far about the quad, and gates go up farther off than that: nearer, one
// that turns out to hang low over it goes up as far as it should have been, while there is still
// the way to climb.
void AirRace::lift(const Vec3& quad, const Field& f) {
    for (int i = 0; i < n_; i++) {
        Gate& g = gate_[i];
        if (!f.ground.has(g.c) || std::hypot(g.c.x - quad.x, g.c.y - quad.y) < kLiftM) continue;
        auto under = [&] { return -g.c.z - kRadiusM - f.rise(g.c) - lowest(g.c, f, g.move); };
        fit(&g, turn_fits(g.c, g.heading, 1, f), turn_fits(g.c, g.heading, -1, f), f);
        if (under() < -0.5) g.c.z = std::min(g.c.z, -f.height(f.rise(g.c) + lowest(g.c, f, g.move) + kRadiusM, kRadiusM, g.c));
        if (i == n_ - 1) from_ = g;
    }
}

bool AirRace::raise(Vec3 c, double heading, double gap, const Vec3* on, const Field& f) {
    const bool right = turn_fits(c, heading, 1, f), left = turn_fits(c, heading, -1, f);
    if (!right && !left) return false;
    Gate g;
    g.c = c;
    g.heading = heading;
    g.move = plan_[done_ + n_];
    for (int i = 0; i < 4; i++) g.on[i] = on ? on[i] : lerp(from_.c, c, (i + 1) / 5.0);
    fit(&g, right, left, f);
    const double h0 = -from_.c.z - (from_.move == kBank90 ? 1.5 : from_.move == kUpsideDown ? 6 : 0);   // (a little lower after one that costs height)
    double lo, hi, h = h0 + rng_.in(-3, 3);
    if (f.flown.at(c, &lo, &hi)) h = rng_.in(lo, hi);
    if (from_.move == kUpsideDown) h = std::min(h, h0 + 2);
    h = std::min(h0 + 0.1 * gap, std::max(h0 - 0.1 * gap, h));
    c.z = -f.height(std::max(h, f.rise(c) + lowest(c, f, g.move) + kRadiusM), kRadiusM, c);
    g.c = c;
    gate_[n_++] = from_ = g;
    return true;
}

bool AirRace::grow(const Field& f) {
    if (n_ >= kAhead || done_ + n_ >= kGates) return false;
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
            if (!f.inside(w.p, kRadiusM) || f.out(w.p) < kHomeM || !apart(w.p, gap)) continue;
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
            if (f.out(p) < kHomeM || dot(p - from_.c, along(h1)) < 3) continue;   // (nor put up with the quad past it already)
            best = 0;
            m = s;
            to.p = p;
            to.heading = h1;
            for (int i = 0; i < 4; i++) to.on[i] = lerp(from_.c, p, (i + 1) / 5.0);
        }
    }
    return best > -1e8 && raise(to.p, wrap(to.heading), m, to.on, f);
}

bool AirRace::lay(const Step& s, const Field& f) {
    n_ = 0;
    due_ = s.t + kLateS;
    Vec3 spot[60];
    int n = 0;
    if (f.bounded()) {
        n = f.play.widest() >= kEdgeM + kTightM ? f.play.spots(rng_, kEdgeM, f.home, kHomeM, spot, 60) : 0;
        no_room_ = !n;
        if (!n) return false;
    }
    const double ahead = way_of(s);
    for (int tries = 0; tries < 6 && !n_; tries++) {
        double best = -1e9, h = 0;
        Vec3 at;
        for (int i = 0; i < 60; i++) {
            Vec3 c;
            if (f.bounded()) {
                if (i >= n) break;
                c = spot[i];
            } else {
                c = s.b + along(ahead + rng_.in(-1, 1) * (tries < 2 ? 40 * kDeg : kPi)) * rng_.in(kFirstM - 10, kFirstM + 10);
                if (!f.inside(c, kRadiusM) || f.out(c) < kHomeM) continue;
            }
            if (std::hypot(c.x - s.b.x, c.y - s.b.y) < (tries < 3 ? 25 : 15)) continue;
            const double w = way(s.b, c) + rng_.in(-1, 1) * (tries < 4 ? 15 * kDeg : kPi);
            if (!turn_fits(c, w, 1, f) && !turn_fits(c, w, -1, f)) continue;
            const double q = worth(s, f, c, kFirstM - 10, kFirstM + 10, Vec3{ 1e9, 1e9, 0 });
            if (q > best) { best = q; at = c; h = w; }
        }
        if (best < -1e8) continue;
        from_ = Gate();
        from_.c = { s.b.x, s.b.y, -s.height };
        raise(at, wrap(h), 40, nullptr, f);
    }
    no_room_ = f.bounded() && !n_;
    while (n_ && grow(f)) {}
    return n_ > 0;
}

// ---- flying it

void AirRace::fly(const Step& s, const Field& f) {
    const Quat body = motion::qnorm(motion::qmul(s.pose.q, motion::qconj(f.body_from_cam)));
    far_ = f.far(s.b);
    at_ = s.b;
    speed_ += (std::hypot(s.v.x, s.v.y) - speed_) * std::min(1.0, (s.t - s.t0) / 3);
    if (state_ == kOver && s.t - over_t_ > kAgainS) begin(s.t);
    if (state_ == kReady && !far_ && s.t >= look_t_) {
        if (lay(s, f)) state_ = kRun;
        else look_t_ = s.t + kLookS;
    }
    now_known_ = false;
    if (state_ == kRun) {
        lift(s.b, f);
        // Through the first, or the one after it: then the first was missed. Only the way it faces.
        bool one = false;
        for (int i = 0; i < std::min(2, n_) && !one; i++) {
            const Vec3 nv = gate_[i].normal();
            const double da = dot(s.a - gate_[i].c, nv), db = dot(s.b - gate_[i].c, nv);
            if (!(da < 0 && db >= 0)) continue;
            const double at = da / (da - db);
            const Vec3 x = lerp(s.a, s.b, at) - gate_[i].c;
            const double room = kRadiusM + (gate_[i].spun() ? kSpunMarginM : kMarginM);
            if (std::fabs(dot(x, gate_[i].right())) > room || std::fabs(x.z) > room) continue;
            if (i) missed(s.t);
            const bool same = body_t_ == s.t0;
            const Quat now = body;
            body_ = same ? motion::qslerp(body_, now, at) : now;
            passed(s, f, at);
            one = true;
        }
        if (!one && n_) {
            const Vec3 d = s.b - gate_[0].c;
            const double past = dot(d, gate_[0].normal());
            if (past > 2 && past < 25 && norm(d) < 40) {
                missed(s.t);
                flash(s.t, false, "MISSED");
                one = true;
            } else if (s.t > due_) {
                missed(s.t);
                flash(s.t, false, "TOO LATE");
                one = true;
                n_ = 0;
            }
        }
        if (one) due_ = s.t + kLateS;
        if (done_ >= kGates) over(s.t);
        else if (one) {
            while (grow(f)) {}
            if (!n_) state_ = kReady, look_t_ = s.t;
        } else if (n_ < 2 && s.t >= look_t_) {   // (no room for the one after it before: there may be, the quad farther on)
            look_t_ = s.t + 0.5;
            grow(f);
        }
        // Banked as the next one asks for: it lights up.
        if (n_) now_known_ = held(gate_[0], body, way_through(s.v, gate_[0]), &now_, &now_off_);
    }
    body_ = body;
    body_t_ = s.t;
}

// body_: the quad's attitude as it went through.
void AirRace::passed(const Step& s, const Field&, double at) {
    const Gate g = gate_[0];
    const bool known = held(g, body_, way_through(s.v, g), &flown_, &off_);
    if (!known) { flown_ = g.ask() + 180; off_ = 180; }
    was_ = g;
    const int got = score_of(g.most, off_, g.full(), g.none()), off = (int)std::lround(std::fabs(off_));
    result_[done_] = { got, g.most, false };
    score_ += got;
    best_[level_] = std::max(best_[level_], score_);
    const double tc = s.t0 + (s.t - s.t0) * at;
    if (t0_ < 0) t0_ = tc;
    t1_ = tc;
    pass_t_ = tc;
    if (got == g.most) std::snprintf(said_, sizeof(said_), "FULL POINTS");
    else if (g.side && known && flown_ * g.side < -g.full()) std::snprintf(said_, sizeof(said_), "WRONG SIDE");
    else std::snprintf(said_, sizeof(said_), "%d\xC2\xB0 %s", off, g.move == kLevel ? "OFF LEVEL" : !g.side ? "OFF" : off_ > 0 ? "TOO FAR" : "SHORT");
    drop(s.t);
}

void AirRace::missed(double t) {
    result_[done_] = { 0, gate_[0].most, true };
    if (t0_ < 0) t0_ = t;
    t1_ = t;
    drop(t);
}

void AirRace::drop(double) {
    for (int i = 1; i < n_; i++) gate_[i - 1] = gate_[i];
    n_ = std::max(0, n_ - 1);
    done_++;
}

void AirRace::over(double t) {
    state_ = kOver;
    over_t_ = t;
    n_ = 0;
}

// ---- in the picture

void AirRace::draw(double t, const Pen& pen, const SceneState& st) const {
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
        const bool match = i == 0 && now_known_ && std::fabs(now_off_) <= g.full();
        const Rgb c = i == 0 ? st.pal.next : i == 1 ? st.pal.after : st.pal.other;
        const float a = i == 0 ? 1.0f : 0.75f;
        const Vec3 r = g.right(), up{ 0, 0, -1 };
        // AR Gates' own (build_scene).
        draw_hoop(pen, { g.c, r, up, kRadiusM }, c, i == 0 ? 1.0f : i == 1 ? 0.62f : 0.3f, i == 0 ? 0.55f : i == 1 ? 0.28f : 0.1f, 0, i < 2, t, st);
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
        else if (g.move != kLevel) for (double to : { -150.0, 150.0 }) sweep(pen, at, to, 1.18, sw, c, st.pal.ground, a * near, rim);
        figure(pen, at, g, g.ask(), w, ink, match ? ink : c, st.pal.ground, a * near, rim);
    }
    if (n_ && !pen.sees(gate_[0].c, 40)) pen.arrow(pen.to_camera(gate_[0].c), st.pal.next, st.pal.ground, 70, 40);

    // Through one: how it was flown, over how it was asked for.
    const double since = t - pass_t_;
    const float W = (float)pen.lens().w, H = (float)pen.lens().h;
    const bool readout = since >= 0 && since < kReadoutS && done_ && !result_[done_ - 1].missed;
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
        const Rgb& ink = std::fabs(off) <= g.full() ? st.pal.next : st.pal.text;
        pen.disc(W / 2, H * kReadoutY, size * 1.22f, st.pal.ground, 0.62f * a, 28);
        figure(pen, at, g, g.ask(), 2.0f * px, st.pal.after, st.pal.after, st.pal.ground, 0.55f * a, 0);
        figure(pen, at, g, readout ? flown_ : now_, 2.4f * px, ink, ink, st.pal.ground, a, 0);
        if (readout && result_[done_ - 1].got) draw_streaks(pen, since, st);
    }

    // How the race went: a column for each gate, as high as its points, filled by what it gave.
    const bool sums = (state_ == kOver && t - over_t_ > 1.0) || (!flying_ && summing(t));
    if (!sums || !done_) return;
    const float bw = 30 * px, gap = 10 * px, high = 78 * px, foot = H * 0.335f;
    const float x0 = W / 2 - (kGates * (bw + gap) - gap) / 2;
    pen.rect(x0 - 18 * px, foot - high - 14 * px, kGates * (bw + gap) - gap + 36 * px, high + 28 * px, st.pal.ground, 0.62f);
    for (int i = 0; i < kGates; i++) {
        const float x = x0 + i * (bw + gap);
        if (i >= done_) { pen.rect(x, foot - 3 * px, bw, 3 * px, st.pal.other, 0.5f); continue; }
        const Done& r = result_[i];
        const float full = high * r.most / 400.0f, got = r.most ? full * r.got / r.most : 0;
        pen.rect(x, foot - full, bw, full, st.pal.other, 0.3f);
        pen.rect(x, foot - std::max(got, 3 * px), bw, std::max(got, 3 * px), r.missed || !r.got ? kWarn : r.got == r.most ? st.pal.next : st.pal.after, 1);
    }
}

// What a gate can give and what it asks for, over it.
void AirRace::labels(double t, const Pen& pen, const SceneState& st, Scene* out) const {
    const float px = pen.scale();
    auto put = [&](const char* s, double x, double y, float size, const Rgb& c, float a) {
        if (out->labels >= Scene::kLabels) return;
        Label& l = out->label[out->labels++];
        l = Label();
        l.x = (float)x;
        l.y = (float)y;
        l.size = size;
        l.colour = c;
        l.alpha = a;
        std::snprintf(l.text, sizeof(l.text), "%s", s);
    };
    // The points won and how far off it was, to each side of the drawing.
    const double since = t - pass_t_;
    if (since >= 0 && since < kReadoutS && done_ && !result_[done_ - 1].missed) {
        const Done& r = result_[done_ - 1];
        char won[12];
        std::snprintf(won, sizeof(won), "+%d", r.got);
        const Rgb& c = r.got == r.most ? st.pal.next : r.got ? st.pal.text : kWarn;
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
        Plate p;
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

int AirRace::targets(Vec3* out, int max) const {
    const int n = std::min(n_, max);
    for (int i = 0; i < n; i++) out[i] = gate_[i].c;
    return n;
}

void AirRace::say(double t, GameText* o) const {
    const int through = (int)std::count_if(result_, result_ + done_, [](const Done& d) { return !d.missed; });
    if ((!flying_ && summing(t) && done_) || (flying_ && state_ == kOver)) {
        std::snprintf(o->title, sizeof(o->title), "SCORE %d OF %d", score_, most());
        int n = std::snprintf(o->sub, sizeof(o->sub), "%s   %d OF %d GATES", level_name(level_), through, kGates);
        if (done_ == kGates) n += std::snprintf(o->sub + n, sizeof(o->sub) - n, "   TIME %s", format_time(t1_ - t0_).c_str());
        n += std::snprintf(o->sub + n, sizeof(o->sub) - n, score_ > before_ && before_ ? "   NEW BEST" : "   BEST %d", best());
        if (flying_) std::snprintf(o->sub + n, sizeof(o->sub) - n, "   NEXT IN %.0f", std::max(0.0, std::ceil(over_t_ + kAgainS - t)));
        return;
    }
    if (!flying_) {
        std::snprintf(o->title, sizeof(o->title), "AIR RACE: %s", level_name(level_));
        std::snprintf(o->sub, sizeof(o->sub), "TAKE OFF: %d GATES, EACH FLOWN AS IT SHOWS", kGates);
        return;
    }
    std::snprintf(o->title, sizeof(o->title), "SCORE %d", score_);
    if (n_) {
        char b[32];
        words(gate_[0], b, sizeof(b));
        std::snprintf(o->sub, sizeof(o->sub), "%s   GATE %d OF %d   %s   %d POINTS", level_name(level_), done_ + 1, kGates, b, gate_[0].most);
    } else if (!say_place(far_, o)) {
        std::snprintf(o->sub, sizeof(o->sub), "LOOKING FOR ROOM");
    }
}

}  // namespace ar
