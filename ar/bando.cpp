#include "ar/bando.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "ar/lowpoly.hpp"
#include "ar/scene.hpp"

namespace ar {

namespace {
constexpr double kMarginM = Game::kMarginM;
constexpr double kB = Building::kBayM, kS = Building::kStoreyM;
constexpr double kSideM = (kB - Building::kWindowM) / 2, kSillM = (kS - Building::kWindowHighM) / 2;
constexpr double kInsetM = 0.35;   // a blown-out bay's and a hole's frame, from its edge
// How dark its walls are: from afar the ones between the pilot and it, and the ones behind those; from inside all
// of them; and its floors. Little of the picture is left in one, but some of it through all there is of it.
constexpr float kNearWall = 0.62f, kInWall = 0.55f, kBackWall = 0.38f, kFloorIn = 0.42f, kFloorOut = 0.24f;
constexpr float kLowPolyWall = 0.88f;
constexpr double kPostM = 0.28, kSurroundM = 0.32;   // half a post's or a beam's width, and the stone round an opening
constexpr double kEaseM = 12.0;     // from the one to the other over the last metres to it
constexpr double kSeeAroundM = 15.0;   // nearer than this it may be in the picture at any moment
constexpr double kMostRiseM = 20.0;    // (Field::rise's)

Vec3 along(double heading) { return { std::cos(heading), std::sin(heading), 0 }; }
const Vec3 kUp{ 0, 0, -1 };

double near_segment(const Vec3& a, const Vec3& b, const Vec3& p) {
    const Vec3 d = b - a;
    const double l = dot(d, d);
    return norm(a + d * (l > 1e-9 ? std::clamp(dot(p - a, d) / l, 0.0, 1.0) : 0.0) - p);
}

Vec3 cross(const Vec3& a, const Vec3& b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }

// How far p is from a triangle.
double near_triangle(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& p) {
    const Vec3 n = cross(b - a, c - a);
    const double nn = dot(n, n);
    if (nn > 1e-12) {
        const Vec3 q = p - n * (dot(p - a, n) / nn);   // straight over or under it
        if (dot(cross(b - a, q - a), n) >= 0 && dot(cross(c - b, q - b), n) >= 0 && dot(cross(a - c, q - c), n) >= 0) return norm(p - q);
    }
    return std::min({ near_segment(a, b, p), near_segment(b, c, p), near_segment(c, a, p) });
}

// A straight edge, in as many pieces as the lens bends it from here.
void edge(const Pen& pen, const Vec3& a, const Vec3& b, double width_m, float min_px, float max_px, const Rgb& c, float alpha, Pen::Mode mode,
          float k0 = 1, float k1 = 1) {
    const double d = near_segment(a, b, pen.eye());
    if (d > Building::kFarM) return;
    constexpr int kMost = 20;
    const int n = std::clamp((int)std::ceil(norm(b - a) / std::clamp(0.2 * d, 1.5, 8.0)), 1, kMost);
    Vec3 p[kMost + 1];
    float k[kMost + 1];
    for (int i = 0; i <= n; i++) {
        p[i] = a + (b - a) * ((double)i / n);
        k[i] = k0 + (k1 - k0) * (float)i / n;
    }
    pen.line(p, n + 1, false, width_m, min_px, max_px, c, alpha, mode, k);
}

void frame(const Pen& pen, const Vec3 q[4], double width_m, float min_px, float max_px, const Rgb& c, float alpha, Pen::Mode mode) {
    for (int i = 0; i < 4; i++) edge(pen, q[i], q[(i + 1) & 3], width_m, min_px, max_px, c, alpha, mode);
}

// A flat piece of wall or floor between four corners - a to b along one edge, c to d along the
// one over against it - which tints the picture: k0 at a and b, k1 at c and d. In smaller
// pieces the nearer it is, for the lens; those with a corner that cannot be drawn are left out.
void pane(const Pen& pen, const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d, const Rgb& col, float k0, float k1) {
    const double lu = std::max(norm(b - a), norm(d - c)), lv = std::max(norm(c - a), norm(d - b));
    if (lu <= 1e-6 || lv <= 1e-6 || (k0 <= 0 && k1 <= 0)) return;
    const Vec3 mid = (a + b + c + d) * 0.25;
    const double reach = 0.5 * std::hypot(lu, lv), off = norm(pen.eye() - mid);
    if (off - reach > Building::kFarM) return;
    const double dist = off > 3 * reach ? off - reach : std::min(near_triangle(a, b, d, pen.eye()), near_triangle(a, d, c, pen.eye()));
    constexpr int kMost = 6;
    const double piece = std::max(1.0, 0.25 * dist);
    const int nu = std::clamp((int)std::ceil(lu / piece), 1, kMost), nv = std::clamp((int)std::ceil(lv / piece), 1, kMost);
    float x[(kMost + 1) * (kMost + 1)], y[(kMost + 1) * (kMost + 1)];
    bool ok[(kMost + 1) * (kMost + 1)];
    float up[(kMost + 1) * (kMost + 1)], lit[(kMost + 1) * (kMost + 1)];   // while it comes up (ar/wave)
    const Front* const wave = pen.front();
    int good = 0, left = 0, right = 0, above = 0, below = 0;
    const double w = pen.lens().w, h = pen.lens().h;
    for (int j = 0; j <= nv; j++) {
        const Vec3 p0 = lerp(a, c, (double)j / nv), p1 = lerp(b, d, (double)j / nv);
        for (int i = 0; i <= nu; i++) {
            const int at = j * (nu + 1) + i;
            double u, v;
            Vec3 w3 = lerp(p0, p1, (double)i / nu);
            up[at] = 1;
            lit[at] = 0;
            if (wave) {
                up[at] = (float)wave->seen(w3);
                lit[at] = 0.75f * (float)wave->glow(w3);
                w3 = wave->place(w3);
            }
            ok[at] = pen.point(w3, &u, &v);
            if (!ok[at]) continue;
            x[at] = (float)u;
            y[at] = (float)v;
            good++;
            left += u < 0;
            right += u > w;
            above += v < 0;
            below += v > h;
        }
    }
    if (!good || left == good || right == good || above == good || below == good) return;
    for (int j = 0; j < nv; j++) {
        const float ka = k0 + (k1 - k0) * (float)j / nv, kb = k0 + (k1 - k0) * (float)(j + 1) / nv;
        for (int i = 0; i < nu; i++) {
            const int p = j * (nu + 1) + i, q = p + 1, r = p + nu + 1, t = r + 1;
            if (!ok[p] || !ok[q] || !ok[r] || !ok[t]) continue;
            auto put = [&](int m, float k) { pen.vtx(x[m], y[m], wave ? mix(col, wave->light, lit[m]) : col, k * up[m], Pen::kOver); };
            put(p, ka); put(q, ka); put(t, kb);
            put(p, ka); put(t, kb); put(r, kb);
        }
    }
}
}  // namespace

void Building::none() {
    up_ = low_field_ = inside_ = false;
    host().rise().none();
    lit_ = dive_next_ = -1;
    hit_ = Gap();
    hit_t_ = pull_t_ = -1e9;
}

Vec3 Building::on_wall(int face, double s, double h) const {
    switch (face) {
    case kFront: return world(s, 0, h);
    case kBack: return world(s, depth(), h);
    case kLeft: return world(0, s, h);
    default: return world(length(), s, h);
    }
}

Vec3 Building::middle(const Gap& g) const {
    if (g.face == kSlab) return world((g.i + 0.5) * kB, (g.j + 0.5) * kB, g.level * kS);
    return on_wall(g.face, (g.i + 0.5) * kB, (g.level + 0.5) * kS);
}

Vec3 Building::normal(const Gap& g) const {
    switch (g.face) {
    case kFront: return v_ * -1.0;
    case kBack: return v_;
    case kLeft: return u_ * -1.0;
    case kRight: return u_;
    default: return kUp;
    }
}

double Building::foot(double x, double y) const {
    const double a = std::clamp(x / length(), 0.0, 1.0), b = std::clamp(y / depth(), 0.0, 1.0);
    const double h = (foot_[0] * (1 - a) + foot_[1] * a) * (1 - b) + (foot_[2] * (1 - a) + foot_[3] * a) * b;
    return std::min(h - base_, -kPlinthM);
}

// All of it is behind the camera, and not so near that a turn has it in the picture at once.
bool Building::unseen(const Pose& p) const {
    const double low = std::min(0.0, *std::min_element(foot_, foot_ + 4) - base_) - kUnderM - kFadeM;
    const Vec3 to = world(length() / 2, depth() / 2, (height() + low) / 2) - p.p;
    const double r = std::hypot(length(), depth(), height() - low) / 2, d = norm(to);
    if (d < r + kSeeAroundM) return false;
    return std::acos(std::clamp(dot(to, rotate(p.q, { 0, 0, 1 })) / d, -1.0, 1.0)) - std::asin(r / d) > 95 * kDeg;
}

// The ground at its corners, over the take-off. Not known there now, it is as it was
// last found: it is only told from near by (GroundPlane::kReachM), and once it is all behind the pilot that is often past.
void Building::survey(const Field& f) {
    if (!f.ground.has(world(length() / 2, depth() / 2, 0))) return;
    for (int i = 0; i < 4; i++)
        ground_[i] = std::clamp(f.home.z - f.ground.at(world(i & 1 ? length() : 0, i & 2 ? depth() : 0, 0)), -kMostRiseM, kMostRiseM);
    found_ = true;
}

// The ground under it is known better now. Its foot goes there: at once while nobody sees it,
// else so slowly that it is not seen to move. Its floors stay where they are, but for one case:
// ground found to be so high that they are too near to it. Then all of it goes up, unseen, and
// until then no gap that is too low is the lit one.
void Building::settle(const Step& s, const Field& f) {
    low_ = f.low;
    survey(f);
    if (found_) {
        double most = 0;
        for (int i = 0; i < 4; i++) most = std::max(most, std::fabs(ground_[i] - foot_[i]));
        const bool hidden = unseen(s.pose);
        if (most > kSettledM) {
            const double off = std::max(0.0, norm(world(length() / 2, depth() / 2, height() / 2) - s.b) - length() / 2);
            const double step = std::clamp(kCreep * off, kCreepLeastMs, kCreepMostMs) * (s.t - s.t0), k = hidden ? 1 : std::min(1.0, step / most);
            for (int i = 0; i < 4; i++) foot_[i] += (ground_[i] - foot_[i]) * k;
        }
        if (hidden) {
            const double up = std::min(f.low + kOverLowM + *std::max_element(ground_, ground_ + 4), f.top() - height()) - base_;
            if (up > kLiftM) base_ += up;
        }
    }
    if (lights_ && (lit_ < 0 || !clear(gap_[lit_]))) light(false);
}

// A gap's storey is as high over the ground as anything put up has to be.
bool Building::clear(const Gap& g) const {
    return base_ + g.level * kS - *std::max_element(ground_, ground_ + 4) >= low_ - 1e-6;
}

// A gap's four corners, round it.
void Building::corners(const Gap& g, Vec3 q[4]) const {
    if (g.face == kSlab) {
        const double x0 = g.i * kB + kInsetM, x1 = (g.i + 1) * kB - kInsetM, y0 = g.j * kB + kInsetM, y1 = (g.j + 1) * kB - kInsetM, h = g.level * kS;
        q[0] = world(x0, y0, h); q[1] = world(x1, y0, h); q[2] = world(x1, y1, h); q[3] = world(x0, y1, h);
        return;
    }
    const bool window = wall_[g.face][g.level][g.i] == kWindow;
    const double in_s = window ? kSideM : kInsetM, in_h = window ? kSillM : kInsetM;
    const double s0 = g.i * kB + in_s, s1 = (g.i + 1) * kB - in_s, h0 = g.level * kS + in_h, h1 = (g.level + 1) * kS - in_h;
    q[0] = on_wall(g.face, s0, h0); q[1] = on_wall(g.face, s1, h0); q[2] = on_wall(g.face, s1, h1); q[3] = on_wall(g.face, s0, h1);
}

// Its walls and floors: which bays have a window, which are blown out, where the holes are.
void Building::build() {
    Rng& dice = host().dice();
    for (int w = 0; w < 4; w++)
        for (int k = 0; k < n_; k++)
            for (int i = 0; i < bays(w); i++) {
                const double r = dice.unit();
                wall_[w][k][i] = r < 0.42 ? kWindow : r < 0.62 ? kOpen : kSolid;
            }
    // On every storey a way in from the front and a way out at the back, and one at each end.
    for (int k = 0; k < n_; k++)
        for (int w = 0; w < 4; w++) {
            bool any = false;
            for (int i = 0; i < bays(w); i++) any |= wall_[w][k][i] != kSolid;
            if (!any) wall_[w][k][dice.next() % (uint32_t)bays(w)] = kWindow;
        }
    for (auto& level : slab_)
        for (auto& row : level)
            for (bool& c : row) c = false;
    // The shaft: a hole in the roof and in every floor under it but the lowest, one over the other.
    shaft_i_ = nx_ >= 3 ? 1 + (int)(dice.next() % (uint32_t)(nx_ - 2)) : (int)(dice.next() % (uint32_t)nx_);
    shaft_j_ = ny_ >= 3 ? 1 : (int)(dice.next() % (uint32_t)ny_);
    for (int l = 1; l <= n_; l++) slab_[l][shaft_i_][shaft_j_] = true;
    // And one more somewhere else in the roof, and in a floor: a skylight, a floor fallen in.
    for (int l = n_; l >= std::max(1, n_ - 1); l--)
        for (int tries = 0; tries < 8; tries++) {
            const int i = (int)(dice.next() % (uint32_t)nx_), j = (int)(dice.next() % (uint32_t)ny_);
            if (std::abs(i - shaft_i_) + std::abs(j - shaft_j_) < 2 || slab_[std::min(n_, l + 1)][i][j]) continue;
            slab_[l][i][j] = true;
            break;
        }
    gaps_n_ = 0;
    for (int w = 0; w < 4; w++)
        for (int k = 0; k < n_; k++)
            for (int i = 0; i < bays(w); i++)
                if (wall_[w][k][i] != kSolid) gap_[gaps_n_++] = { (int8_t)w, (int8_t)k, (int8_t)i, 0 };
    for (int l = 1; l <= n_; l++)
        for (int i = 0; i < nx_; i++)
            for (int j = 0; j < ny_; j++)
                if (slab_[l][i][j] && gaps_n_ < (int)(sizeof(gap_) / sizeof(gap_[0]))) gap_[gaps_n_++] = { kSlab, (int8_t)l, (int8_t)i, (int8_t)j };
}

// Another gap is the lit one: not the same, and rather in another wall or on another storey.
void Building::light(bool first) {
    Rng& dice = host().dice();
    int pick = -1, seen = 0;
    for (int pass = 0; pass < 3 && pick < 0; pass++)
        for (int i = 0; i < gaps_n_; i++) {
            if (i == lit_ || !clear(gap_[i])) continue;
            if (pass == 0 && first && gap_[i].face != kFront) continue;   // seen from the take-off
            if (pass == 0 && !first && lit_ >= 0 && gap_[i].face == gap_[lit_].face) continue;
            if (pass == 1 && lit_ >= 0 && gap_[i].face == gap_[lit_].face && gap_[i].level == gap_[lit_].level) continue;
            if (dice.next() % (uint32_t)++seen == 0) pick = i;
        }
    lit_ = pick;
}

bool Building::put(const Step& s, const Field& f, bool* no_room) {
    WorldHost& game = host();
    indoors_ = f.room.on;
    if (indoors_) return false;
    const double least = f.low + kOverLowM;
    low_field_ = f.top() - least < kS;
    if (low_field_) return false;
    static const int kSizes[3][2] = { { kBaysX, kBaysY }, { 4, 3 }, { 3, 2 } };
    const double ahead = Game::way_of(s);
    double best = -1e9;
    Vec3 at;
    *no_room = false;
    for (int k = big_; k < 3; k++) {
        const auto& size = kSizes[k];
        const double half = std::hypot(size[0] * kB, size[1] * kB) / 2;   // whichever way it is turned
        if (f.bounded()) {
            Vec3 spot[60];
            const int n = f.play.spots(game.dice(), half + Area::kFenceM, f.home, kHomeM + half, spot, 60);
            for (int i = 0; i < n; i++) {
                const double q = game.rate(s, f, spot[i], 45 + half, 75 + half, last_at_);
                if (q > best) { best = q; at = spot[i]; }
            }
        }
        for (int i = 0; i < 60 && !f.bounded(); i++) {
            const double off = game.dice().in(-1, 1) * (i < 30 ? 60 * kDeg : kPi);
            const Vec3 c = s.b + along(ahead + off) * game.dice().in(45 + half, 75 + half);
            if (!f.inside(c, half + 5) || f.out(c) < kHomeM + half) continue;
            double lo, hi;
            const double q = (f.flown.at(c, &lo, &hi) ? 3 : 0) - std::fabs(off) + game.dice().unit();
            if (q > best) { best = q; at = c; }
        }
        if (best > -1e8) {
            nx_ = size[0];
            ny_ = size[1];
            break;
        }
    }
    if (best < -1e8) {
        *no_room = f.bounded();
        return false;
    }
    // Its long side to the take-off, so that its front is what is seen from there.
    const double out = std::atan2(at.y - f.home.y, at.x - f.home.x);
    u_ = along(out + kPi / 2);
    v_ = along(out);
    o_ = Vec3{ at.x, at.y, 0 } - u_ * (length() / 2) - v_ * (depth() / 2);
    // Over the highest ground under it, as far as that is known and there is room for a storey.
    double rise = f.rise(at);
    for (int i = 0; i < 4; i++) rise = std::max(rise, f.rise(o_ + u_ * (i & 1 ? length() : 0.0) + v_ * (i & 2 ? depth() : 0.0)));
    base_ = least + std::max(0.0, std::min(rise, f.top() - least - kS));
    n_ = std::clamp((int)std::floor((f.top() - base_) / kS + 1e-9), 1, most_storeys_);
    // It stands on the ground, or where that is not known on what is as high as the take-off.
    std::fill(ground_, ground_ + 4, 0.0);
    found_ = false;
    survey(f);
    std::copy(ground_, ground_ + 4, foot_);
    low_ = f.low;
    build();
    lit_ = -1;
    last_at_ = at;
    dive_next_ = -1;
    up_ = true;
    game.rise().put(s.t, world(length() / 2, depth() / 2, 0), std::hypot(length(), depth()) / 2, -(base_ + *std::min_element(foot_, foot_ + 4)), -(base_ + height()));
    return true;
}

// Through what is not open.
void Building::strike(const Step& s, const Gap& g) {
    dive_next_ = -1;
    hit_ = g;
    hit_t_ = s.t;
    struck(s, g);
}

void Building::crossed(const Step& s, const Gap& where, double u, double v, bool down, double tc) {
    // Through what: this bay if it is open, or the open one beside it if that is within the GPS's margin.
    Gap g = where;
    bool open;
    if (g.face == kSlab) {
        open = slab_[g.level][g.i][g.j];
        if (!open && g.level > 0) {
            if (u < kMarginM && g.i > 0 && slab_[g.level][g.i - 1][g.j]) { g.i--; open = true; }
            else if (u > kB - kMarginM && g.i + 1 < nx_ && slab_[g.level][g.i + 1][g.j]) { g.i++; open = true; }
            else if (v < kMarginM && g.j > 0 && slab_[g.level][g.i][g.j - 1]) { g.j--; open = true; }
            else if (v > kB - kMarginM && g.j + 1 < ny_ && slab_[g.level][g.i][g.j + 1]) { g.j++; open = true; }
        }
    } else {
        const uint8_t (*w)[kBaysX] = wall_[g.face];
        open = w[g.level][g.i] != kSolid;
        if (!open) {
            if (u < kMarginM && g.i > 0 && w[g.level][g.i - 1] != kSolid) { g.i--; open = true; }
            else if (u > kB - kMarginM && g.i + 1 < bays(g.face) && w[g.level][g.i + 1] != kSolid) { g.i++; open = true; }
            else if (v < kMarginM && g.level > 0 && w[g.level - 1][g.i] != kSolid) { g.level--; open = true; }
            else if (v > kS - kMarginM && g.level + 1 < n_ && w[g.level + 1][g.i] != kSolid) { g.level++; open = true; }
        }
    }
    if (!open) {
        strike(s, g);
        return;
    }
    // Down the shaft: the roof's hole, then every floor's under it.
    bool dived = false;
    if (g.face == kSlab && g.i == shaft_i_ && g.j == shaft_j_ && down) {
        if (g.level == n_) {
            dive_next_ = n_ - 1;
            dive_t0_ = tc;
        } else if (g.level == dive_next_ && tc - dive_t0_ <= kDiveS) {
            dived = --dive_next_ == 0;
        } else {
            dive_next_ = -1;
        }
        if (n_ == 1) dive_next_ = -1;   // (one storey: no floor under the roof to dive to)
    } else if (g.face != kSlab || !down) {
        dive_next_ = -1;
    }
    if (dived) dive_next_ = -1;
    through(s, { g, lit_ >= 0 && g == gap_[lit_], dived, tc });
}

void Building::watch(const Step& s, const Field& f) {
    settle(s, f);
    if (!rising().there(s.b)) { inside_ = false; dive_next_ = -1; return; }   // (it is still coming up here)
    const double L = length(), D = depth(), H = height();
    auto local = [&](const Vec3& p, double* x, double* y, double* h) {
        const double dx = p.x - o_.x, dy = p.y - o_.y;
        *x = dx * u_.x + dy * u_.y;
        *y = dx * v_.x + dy * v_.y;
        *h = -p.z - base_;
    };
    double ax, ay, ah, bx, by, bh;
    local(s.a, &ax, &ay, &ah);
    local(s.b, &bx, &by, &bh);
    // Each wall's and each floor's plane the step goes through, where it is in the building.
    auto cut = [&](double a, double b, double at, double* k) {
        if ((a < at) == (b < at) || a == b) return false;
        *k = (at - a) / (b - a);
        return true;
    };
    double k;
    for (int w = 0; w < 4; w++) {
        const bool ends = w >= kLeft;
        const double at = w == kBack ? D : w == kRight ? L : 0;
        if (!cut(ends ? ax : ay, ends ? bx : by, at, &k)) continue;
        const double sx = ends ? ay + (by - ay) * k : ax + (bx - ax) * k, h = ah + (bh - ah) * k, len = ends ? D : L;
        if (sx < 0 || sx > len || h > H) continue;
        const int i = std::min(bays(w) - 1, (int)(sx / kB)), l = std::min(n_ - 1, (int)(h / kS));
        if (h < 0) {   // under its lowest floor it is closed all round (just under an open bay may be the height's error: nothing)
            const bool below = h < foot(w == kRight ? L : ends ? 0 : sx, w == kBack ? D : ends ? sx : 0);
            if (!below && (h < -kMarginM || wall_[w][0][i] == kSolid)) strike(s, { (int8_t)w, -1, (int8_t)i, 0 });
            continue;
        }
        crossed(s, { (int8_t)w, (int8_t)l, (int8_t)i, 0 }, sx - i * kB, h - l * kS, false, s.t0 + (s.t - s.t0) * k);
    }
    for (int l = 0; l <= n_; l++) {
        if (!cut(ah, bh, l * kS, &k)) continue;
        const double x = ax + (bx - ax) * k, y = ay + (by - ay) * k;
        if (x < 0 || x > L || y < 0 || y > D) continue;
        const int i = std::min(nx_ - 1, (int)(x / kB)), j = std::min(ny_ - 1, (int)(y / kB));
        crossed(s, { kSlab, (int8_t)l, (int8_t)i, (int8_t)j }, x - i * kB, y - j * kB, bh < ah, s.t0 + (s.t - s.t0) * k);
    }
    const bool over = bx >= 0 && bx <= L && by >= 0 && by <= D;
    inside_ = over && bh >= 0 && bh <= H;
    // Over its lowest floor and falling so fast that levelling out (half a second to start, then
    // 1.5 g) ends under it.
    const double sink = s.v.z;
    if (over && bh > 0 && sink > 4 && bh - sink * 0.5 - sink * sink / (2 * 1.5 * 9.81) < 0) pull_t_ = s.t;
}

int Building::middle_of_it(Vec3* out, int max) const {
    if (!up_ || max < 1) return 0;
    out[0] = world(length() / 2, depth() / 2, height() / 2);
    return 1;
}

// Back to front, as something solid is: the walls behind, the floors, the walls between the
// pilot and it over those, and last the lit gap. A line through it crosses one wall going in and
// one coming out, so there are never more than those two and the floors between them over the
// picture.
void Building::draw_building(double t, const Pen& bare, const SceneState& st) const {
    if (!up_) return;
    if (rising().waiting()) { rising().marker(bare, t, st); return; }
    const Pen pen = rising().pen(bare, t, st);
    if (norm(world(length() / 2, depth() / 2, height() / 2) - pen.eye()) < kFarM) {
        const double L = length(), D = depth(), H = height();
        const Rgb line = st.pal.after;
        const float hit = (float)std::max(0.0, 1 - (t - hit_t_) / 0.7);
        const Vec3 e = pen.eye() - o_;
        const double ex = dot(e, u_), ey = dot(e, v_), eh = -pen.eye().z - base_;
        // Which walls are between the pilot and it, and how far out of it the pilot is.
        const bool fore[4] = { ey < 0, ey > D, ex < 0, ex > L };
        const double off = std::hypot(std::max({ 0.0, -ex, ex - L }), std::max({ 0.0, -ey, ey - D }), std::max({ 0.0, -eh, eh - H }));
        const float in = (float)std::max(0.0, 1 - off / kEaseM);
        const bool low = st.low_poly();   // solid, as the island is
        const float near = st.covers(low ? kLowPolyWall : kNearWall + (kInWall - kNearWall) * in);
        const float back = st.covers(low ? kLowPolyWall : kBackWall + (kInWall - kBackWall) * in), floor = st.covers(low ? kLowPolyWall : kFloorOut + (kFloorIn - kFloorOut) * in);
        const float dim = low ? 1 : 0.5f + 0.5f * in;
        // Nearly the dark under the HUD's light, each way round a little different, as the day has it.
        const Rgb front = mix(st.pal.ground, line, 0.07f), side = mix(st.pal.ground, line, 0.01f), flat = mix(st.pal.ground, line, 0.12f);
        auto struck = [&](int face, int level, int i, int j) { return hit > 0 && hit_ == Gap{ (int8_t)face, (int8_t)level, (int8_t)i, (int8_t)j } ? hit : 0.0f; };
        // Low poly: which way a wall is seen to face, and what it is made of there: brick below, worn plaster over it.
        auto faces = [&](int w) { return (w < kLeft ? v_ : u_) * ((w == kBack || w == kRight) == fore[w] ? 1.0 : -1.0); };
        auto stuff = [&](int w, int l, int n) {
            const Rgb base = !fore[w] ? Rgb{ 0.50f, 0.47f, 0.47f } : l <= 0 ? lowpoly::kClay : Rgb{ 0.60f, 0.65f, 0.70f };
            const float k = 0.16f * lowpoly::uneven(n);
            return mix(lowpoly::shade(mix(base, k > 0 ? Rgb{ 1, 1, 1 } : Rgb{ 0, 0, 0 }, std::fabs(k)), faces(w)), lowpoly::kHaze, lowpoly::haze(norm(on_wall(w, 0, 0) - pen.eye())));
        };
        auto cut = [&](int w) { return lowpoly::shade(fore[w] ? lowpoly::kCut : Rgb{ 0.62f, 0.58f, 0.55f }, faces(w)); };
        auto flat_piece = [&](const Vec3& a, const Vec3& b, const Vec3& c, const Rgb& col, float al) {
            const Vec3 v[3] = { a, b, c };
            solid::Paint{ pen, col, al }.shape(v, 3);
        };
        // A bright line; the main ones with the dark under them by day.
        auto rim = [&](const Vec3& a, const Vec3& b, bool main, float k) {
            if (low) return;
            if (main && st.day) edge(pen, a, b, 0.2, 3.0f, 12, st.pal.ground, 0.5f * k, Pen::kOver);
            edge(pen, a, b, main ? 0.1 : 0.06, main ? 2.0f : 1.3f, main ? 8 : 5, line, (main ? 0.95f : 0.6f) * k, Pen::kAdd);
        };
        Vec3 q[4];
        auto opening = [&](const Gap& g, float k) {
            if (lit_ >= 0 && g == gap_[lit_]) return;
            corners(g, q);
            if (low) {   // a surround of cut stone, outside the opening
                const Vec3 m = (q[0] + q[1] + q[2] + q[3]) * 0.25;
                Vec3 o[4];
                for (int i = 0; i < 4; i++) o[i] = q[i] + (q[i] - m) * (kSurroundM / (0.5 * norm(q[(i + 1) & 3] - q[i])));
                const Rgb c = g.face == kSlab ? lowpoly::shade(lowpoly::kCut, { 0, 0, eh > g.level * kS ? -1.0 : 1.0 }) : cut(g.face);
                lowpoly::band(pen, q, o, 4, c, near, 0.10);
                return;
            }
            frame(pen, q, 0.06, 1.3f, 5, line, 0.75f * k, Pen::kAdd);
        };
        auto foot_at = [&](int w, double s0) { return foot(w == kRight ? L : w == kLeft ? 0 : s0, w == kBack ? D : w == kFront ? 0 : s0); };
        // A wall: what is not a gap tints the picture. fore: under it the closed foot, down to the ground and a little
        // into it, fading; from anywhere else that is behind the lowest floor.
        auto wall = [&](int w, float a, float k) {
            const Rgb& tint = w < kLeft ? front : side;
            const int m = bays(w);
            for (int l = 0; l < n_; l++)
                for (int i = 0; i < m; i++) {
                    const uint8_t kind = wall_[w][l][i];
                    if (kind == kOpen) continue;
                    const float h = struck(w, l, i, 0), al = a + 0.2f * h;
                    const Rgb c = mix(low ? stuff(w, l, w * 31 + l * 7 + i * 3) : tint, kWarn, h);
                    const double s0 = i * kB, s1 = s0 + kB, h0 = l * kS, h1 = h0 + kS;
                    auto part = [&](double sa, double sb, double ha, double hb) {
                        pane(pen, on_wall(w, sa, ha), on_wall(w, sb, ha), on_wall(w, sa, hb), on_wall(w, sb, hb), c, al, al);
                    };
                    if (kind == kSolid && low) {   // two halves, each its own shade
                        const Rgb c1 = mix(stuff(w, l, w * 31 + l * 7 + i * 3 + 4), kWarn, h);
                        const bool turn = (i + l) & 1;
                        const Vec3 p[4] = { on_wall(w, s0, h0), on_wall(w, s1, h0), on_wall(w, s1, h1), on_wall(w, s0, h1) };
                        flat_piece(p[turn], p[turn + 1], p[(turn + 2) & 3], c, al);
                        flat_piece(p[turn], p[(turn + 2) & 3], p[(turn + 3) & 3], c1, al);
                    } else if (kind == kSolid) {
                        part(s0, s1, h0, h1);
                    } else {   // round its window
                        part(s0, s0 + kSideM, h0, h1);
                        part(s1 - kSideM, s1, h0, h1);
                        part(s0 + kSideM, s1 - kSideM, h0, h0 + kSillM);
                        part(s0 + kSideM, s1 - kSideM, h1 - kSillM, h1);
                    }
                }
            if (fore[w])
                for (int i = 0; i < m; i++) {
                    const float h = struck(w, -1, i, 0), al = a + 0.2f * h;
                    const Rgb c = mix(low ? stuff(w, -1, w * 5 + i) : tint, kWarn, h);
                    const double s0 = i * kB, s1 = s0 + kB, f0 = foot_at(w, s0), f1 = foot_at(w, s1);
                    const Vec3 a0 = on_wall(w, s0, f0 - kUnderM), a1 = on_wall(w, s1, f1 - kUnderM);
                    pane(pen, on_wall(w, s0, 0), on_wall(w, s1, 0), a0, a1, c, al, al);
                    pane(pen, a0, a1, on_wall(w, s0, f0 - kUnderM - kFadeM), on_wall(w, s1, f1 - kUnderM - kFadeM), c, al, 0);
                    if (i) rim(on_wall(w, s0, 0), on_wall(w, s0, f0), false, k);
                }
            if (low) {   // the frame of it: a post at each bay's edge, a beam at each floor
                const Rgb c = cut(w);
                const double m0 = m * kB;
                for (int i = 0; i <= m; i++) {
                    const double s0 = std::max(0.0, i * kB - kPostM), s1 = std::min(m0, i * kB + kPostM);
                    pane(pen, on_wall(w, s0, 0), on_wall(w, s1, 0), on_wall(w, s0, H), on_wall(w, s1, H), c, a, a);
                }
                for (int l = 0; l <= n_; l++) {
                    const double h0 = std::max(0.0, l * kS - kPostM), h1 = std::min(H, l * kS + kPostM);
                    pane(pen, on_wall(w, 0, h0), on_wall(w, m0, h0), on_wall(w, 0, h1), on_wall(w, m0, h1), mix(c, { 1, 1, 1 }, 0.08f), a, a);
                }
            }
            for (int l = 1; l < n_; l++) rim(on_wall(w, 0, l * kS), on_wall(w, m * kB, l * kS), false, k);
            for (int i = 1; i < m; i++) rim(on_wall(w, i * kB, 0), on_wall(w, i * kB, H), false, k);
            for (int i = 0; i < gaps_n_; i++)
                if (gap_[i].face == w) opening(gap_[i], k);
        };
        // A floor, or the roof, with its bays' lines.
        auto slab = [&](int l, float a, float k) {
            for (int i = 0; i < nx_; i++)
                for (int j = 0; j < ny_; j++) {
                    if (slab_[l][i][j]) continue;
                    const float h = struck(kSlab, l, i, j), al = a + 0.2f * h;
                    if (low) {
                        const bool over = eh > l * kS;
                        const Rgb base = !over ? Rgb{ 0.42f, 0.40f, 0.43f } : l == n_ ? mix(lowpoly::kRock, lowpoly::kGrass, 0.35f) : lowpoly::kRock;
                        const Vec3 p[4] = { world(i * kB, j * kB, l * kS), world((i + 1) * kB, j * kB, l * kS), world((i + 1) * kB, (j + 1) * kB, l * kS), world(i * kB, (j + 1) * kB, l * kS) };
                        const int turn = (i + j + l) & 1;
                        for (int half = 0; half < 2; half++) {
                            const float s = 0.10f * lowpoly::uneven(l * 17 + i * 5 + j * 11 + half * 3);
                            const Rgb c = lowpoly::shade(mix(base, s > 0 ? Rgb{ 1, 1, 1 } : Rgb{ 0, 0, 0 }, std::fabs(s)), { 0, 0, over ? -1.0 : 1.0 });
                            flat_piece(p[turn], p[turn + 1 + half], p[(turn + 2 + half) & 3], mix(c, kWarn, h), al);
                        }
                        continue;
                    }
                    pane(pen, world(i * kB, j * kB, l * kS), world((i + 1) * kB, j * kB, l * kS), world(i * kB, (j + 1) * kB, l * kS),
                         world((i + 1) * kB, (j + 1) * kB, l * kS), mix(flat, kWarn, h), al, al);
                }
            for (int i = 1; i < nx_ && !low; i++) edge(pen, world(i * kB, 0, l * kS), world(i * kB, D, l * kS), 0.04, 1.0f, 3, line, 0.3f * k, Pen::kAdd);
            for (int j = 1; j < ny_ && !low; j++) edge(pen, world(0, j * kB, l * kS), world(L, j * kB, l * kS), 0.04, 1.0f, 3, line, 0.3f * k, Pen::kAdd);
            for (int i = 0; i < gaps_n_; i++)
                if (gap_[i].face == kSlab && gap_[i].level == l) opening(gap_[i], k);
        };
        // Its edges, each where two sides of it meet: with the ones behind, or, one of the two being before it, with those.
        auto edges = [&](bool now) {
            static const int kTurn[4][2] = { { kFront, kLeft }, { kFront, kRight }, { kBack, kLeft }, { kBack, kRight } };
            const float k = now ? 1 : dim;
            for (const auto& c : kTurn)
                if ((fore[c[0]] || fore[c[1]]) == now) {
                    const double x = c[1] == kRight ? L : 0, y = c[0] == kBack ? D : 0;
                    rim(world(x, y, now ? foot(x, y) : 0), world(x, y, H), true, k);
                }
            for (int w = 0; w < 4; w++) {
                const double m = bays(w) * kB;
                if ((fore[w] || eh > H) == now) rim(on_wall(w, 0, H), on_wall(w, m, H), true, k);
                if (fore[w] == now) rim(on_wall(w, 0, 0), on_wall(w, m, 0), !now, k);
                if (fore[w] && now) {   // where it meets the ground: the line, and its footing over it
                    rim(on_wall(w, 0, foot_at(w, 0)), on_wall(w, m, foot_at(w, m)), true, k);
                    if (std::max(foot_at(w, 0), foot_at(w, m)) < -2 * kFootingM) rim(on_wall(w, 0, foot_at(w, 0) + kFootingM), on_wall(w, m, foot_at(w, m) + kFootingM), false, k);
                }
            }
        };
        for (int w = 0; w < 4; w++)
            if (!fore[w]) wall(w, back, dim);
        edges(false);
        // The floors, the farthest up or down from the pilot first; the roof seen from over it comes last.
        int lo = 0, hi = n_;
        while (lo <= hi) {
            const bool lower = std::fabs(eh - lo * kS) >= std::fabs(eh - hi * kS);
            const int l = lower ? lo++ : hi--;
            if (l != n_ || eh <= H) slab(l, floor, dim);
        }
        for (int i = 1; i < nx_; i++)
            for (int j = 1; j < ny_ && !low; j++) edge(pen, world(i * kB, j * kB, 0), world(i * kB, j * kB, H), 0.12, 1.4f, 7, st.pal.other, 0.7f * dim, Pen::kAdd);
        if (eh > H) slab(n_, near, 1);
        for (int w = 0; w < 4; w++)
            if (fore[w]) wall(w, near, 1);
        edges(true);
        // The lit gap, bright over all of it, with a pane of light in it.
        if (lit_ >= 0) {
            const Gap& g = gap_[lit_];
            corners(g, q);
            const float beat = 0.8f + 0.2f * (float)std::sin(t * 6);
            if (!low) pane(pen, q[0], q[1], q[3], q[2], st.pal.next, 0.2f * beat, 0.2f * beat);
            if (low) {   // a solid surround, shining, the opening clear
                const Vec3 n = normal(g), at = middle(g);
                const Vec3 to = n * (dot(pen.eye() - at, n) > 0 ? 1.0 : -1.0);
                const double wide = std::max((double)kSurroundM * 1.5, 5.0 * pen.scale() * norm(at - pen.eye()) / pen.lens().f);
                Vec3 o[4];
                for (int i = 0; i < 4; i++) o[i] = q[i] + (q[i] - at) * (wide / (0.5 * norm(q[(i + 1) & 3] - q[i])));
                frame(pen, o, 0.5, 6.0f, 34, st.pal.next, 0.35f * beat, Pen::kAdd);
                lowpoly::band(pen, q, o, 4, mix(lowpoly::shade(st.pal.next, to), st.pal.next, 0.7f), 0.97f, 0.14);
            } else {
                if (st.day) frame(pen, q, 0.36, 4.5f, 22, st.pal.ground, 0.7f, Pen::kOver);
                frame(pen, q, 0.2, 3.0f, 15, st.pal.next, beat, Pen::kAdd);
            }
            const Vec3 m = middle(g);
            if (!pen.sees(m, 40) && !rising().running()) pen.arrow(pen.to_camera(m), st.pal.next, st.pal.ground, 70, 40);
        }
    }
}

std::string Building::where(const Gap& g) const {
    static const char* const kWall[4] = { "FRONT", "BACK", "LEFT END", "RIGHT END" };
    if (g.face == kSlab) return g.level == n_ ? "IN THE ROOF" : "IN FLOOR " + std::to_string(g.level + 1);
    return g.face == kNoFace ? std::string() : std::string(kWall[g.face]) + ", FLOOR " + std::to_string(g.level + 1);
}

// ---- the game

void Bando::begin(double) {
    none();
    far_ = false;
    last_gap_ = Gap();
    last_gap_t_ = lit_t_ = struck_t_ = pass_t_ = -1e9;
    score_ = chain_ = passed_ = lit_passed_ = walls_ = dives_ = 0;
}

void Bando::end(double) {
    best_ = std::max(best_, score_);
    up_ = inside_ = false;
    wave_.none();
}

std::string Bando::best_text() const { return best_ ? std::to_string(best_) + " POINTS" : std::string(); }

void Bando::fly(const Step& s, const Field& f) {
    far_ = f.far(s.b);
    if (up_) watch(s, f);
    else if (!far_ && s.t >= look_t_) {
        if (put(s, f, &no_room_)) light(true);
        else look_t_ = s.t + kLookS;
    }
}

int Bando::targets(Vec3* out, int max) const { return middle_of_it(out, max); }

void Bando::draw(double t, const Pen& pen, const SceneState& st) const {
    draw_building(t, pen, st);
    if (!up_ || !wave_.waiting()) draw_streaks(wave_.pen(pen, t, st), t - pass_t_, st);
}

void Bando::struck(const Step& s, const Gap& g) {
    if (s.t - struck_t_ > 1) {
        walls_++;
        cue(Cue::kCrash);
        flash(s.t, false, g.face == kSlab ? (g.level == storeys() ? "THROUGH THE ROOF" : "THROUGH A FLOOR") : "THROUGH A WALL");
    }
    struck_t_ = s.t;
    chain_ = 0;
}

void Bando::through(const Step& s, const Through& g) {
    if (!g.lit && !g.dive && g.gap == last_gap_ && s.t - last_gap_t_ < kSameS) {
        last_gap_t_ = s.t;
        return;   // back and forth through the same one
    }
    last_gap_ = g.gap;
    last_gap_t_ = s.t;
    passed_++;
    int points = (int)kGapPoints;
    if (g.lit) {
        chain_ = s.t - lit_t_ <= kChainS ? std::min(chain_ + 1, kMostChain) : 1;
        lit_t_ = s.t;
        lit_passed_++;
        points = (int)kLitPoints * chain_;
        pass_t_ = g.t;
        light(false);
    }
    if (g.dive) {
        dives_++;
        points += (int)kDivePoints;
        pass_t_ = g.t;
    }
    const bool best = best_ > 0 && score_ <= best_ && score_ + points > best_;
    score_ += points;
    cue(best ? Cue::kBest : g.dive || (g.lit && chain_ > 1) ? Cue::kBonus : g.lit ? Cue::kPoint : Cue::kPass);
    if (g.dive) flash(s.t, true, "SHAFT DIVE +%d", points);
    else if (g.lit && chain_ > 1) flash(s.t, true, "LIT GAP +%d  x%d", points, chain_);
    else flash(s.t, true, g.lit ? "LIT GAP +%d" : "GAP +%d", points);
}

void Bando::say(double t, GameText* o) const {
    if (!flying_) {
        if (summing(t)) {
            std::snprintf(o->title, sizeof(o->title), "BANDO %d", score_);
            std::snprintf(o->sub, sizeof(o->sub), "%d %s  %d LIT  %d %s  %d %s   BEST %d", passed_, passed_ == 1 ? "GAP" : "GAPS", lit_passed_, dives_,
                          dives_ == 1 ? "DIVE" : "DIVES", walls_, walls_ == 1 ? "WALL" : "WALLS", std::max(best_, score_));
        } else {
            std::snprintf(o->title, sizeof(o->title), "BANDO");
            std::snprintf(o->sub, sizeof(o->sub), "TAKE OFF: A BUILDING TO FLY THROUGH COMES UP AHEAD");
        }
        return;
    }
    if (pull_out(t)) {
        std::snprintf(o->title, sizeof(o->title), "PULL OUT");
        std::snprintf(o->sub, sizeof(o->sub), "ITS LOWEST FLOOR IS UNDER YOU");
        o->warn = true;
        return;
    }
    std::snprintf(o->title, sizeof(o->title), up_ ? "BANDO %d" : "BANDO", score_);
    if (indoors()) {
        std::snprintf(o->sub, sizeof(o->sub), "NOT INDOORS");
        o->warn = true;
    } else if (low_field()) {
        std::snprintf(o->sub, sizeof(o->sub), "NO ROOM UNDER THE CEILING SET");
        o->warn = true;
    } else if (say_place(far_, o)) {
    } else if (!up_) {
        std::snprintf(o->sub, sizeof(o->sub), "LOOKING FOR ROOM");
    } else if (lit_ >= 0) {
        const std::string where = this->where(gap(lit_));
        const double left = kChainS - (t - lit_t_);
        if (chain_ > 0 && left > 0) {
            std::snprintf(o->sub, sizeof(o->sub), "LIT GAP %s   x%d NOW", where.c_str(), std::min(chain_ + 1, kMostChain));
            o->bar = (float)std::clamp(left / kChainS, 0.0, 1.0);
        } else {
            std::snprintf(o->sub, sizeof(o->sub), "LIT GAP %s", where.c_str());
        }
    } else {
        std::snprintf(o->sub, sizeof(o->sub), "TOO NEAR THE GROUND HERE");
        o->warn = true;
    }
}

}  // namespace ar
