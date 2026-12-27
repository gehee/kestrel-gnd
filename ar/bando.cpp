#include "ar/bando.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "ar/scene.hpp"

namespace ar {

namespace {
constexpr double kB = Bando::kBayM, kS = Bando::kStoreyM;
constexpr double kSideM = (kB - Bando::kWindowM) / 2, kSillM = (kS - Bando::kWindowHighM) / 2;
constexpr double kInsetM = 0.35;   // a blown-out bay's and a hole's frame, from its edge

Vec3 along(double heading) { return { std::cos(heading), std::sin(heading), 0 }; }
const Vec3 kUp{ 0, 0, -1 };

double near_segment(const Vec3& a, const Vec3& b, const Vec3& p) {
    const Vec3 d = b - a;
    const double l = dot(d, d);
    return norm(a + d * (l > 1e-9 ? std::clamp(dot(p - a, d) / l, 0.0, 1.0) : 0.0) - p);
}

// A straight edge, in as many pieces as the lens bends it from here.
void edge(const Pen& pen, const Vec3& a, const Vec3& b, double width_m, float min_px, float max_px, const Rgb& c, float alpha, Pen::Mode mode,
          float k0 = 1, float k1 = 1) {
    const double d = near_segment(a, b, pen.eye());
    if (d > Bando::kFarM) return;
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

// A flat piece of wall or floor from o, lu along eu and lv along ev (unit, square to each other):
// it tints the picture. In smaller pieces the nearer it is, for the lens; those with a corner
// that cannot be drawn are left out.
void pane(const Pen& pen, const Vec3& o, const Vec3& eu, const Vec3& ev, double lu, double lv, const Rgb& c, float alpha) {
    if (lu <= 0 || lv <= 0 || alpha <= 0) return;
    const Vec3 d = pen.eye() - o;
    const double pu = std::clamp(dot(d, eu), 0.0, lu), pv = std::clamp(dot(d, ev), 0.0, lv);
    const double dist = norm(d - eu * pu - ev * pv);
    if (dist > Bando::kFarM) return;
    constexpr int kMost = 6;
    const double piece = std::max(1.0, 0.25 * dist);
    const int nu = std::clamp((int)std::ceil(lu / piece), 1, kMost), nv = std::clamp((int)std::ceil(lv / piece), 1, kMost);
    float x[(kMost + 1) * (kMost + 1)], y[(kMost + 1) * (kMost + 1)];
    bool ok[(kMost + 1) * (kMost + 1)];
    int good = 0, left = 0, right = 0, above = 0, below = 0;
    const double w = pen.lens().w, h = pen.lens().h;
    for (int j = 0; j <= nv; j++)
        for (int i = 0; i <= nu; i++) {
            const int at = j * (nu + 1) + i;
            double u, v;
            ok[at] = pen.point(o + eu * (lu * i / nu) + ev * (lv * j / nv), &u, &v);
            if (!ok[at]) continue;
            x[at] = (float)u;
            y[at] = (float)v;
            good++;
            left += u < 0;
            right += u > w;
            above += v < 0;
            below += v > h;
        }
    if (!good || left == good || right == good || above == good || below == good) return;
    for (int j = 0; j < nv; j++)
        for (int i = 0; i < nu; i++) {
            const int a = j * (nu + 1) + i, b = a + 1, e = a + nu + 1, f = e + 1;
            if (!ok[a] || !ok[b] || !ok[e] || !ok[f]) continue;
            pen.vtx(x[a], y[a], c, alpha, Pen::kOver);
            pen.vtx(x[b], y[b], c, alpha, Pen::kOver);
            pen.vtx(x[f], y[f], c, alpha, Pen::kOver);
            pen.vtx(x[a], y[a], c, alpha, Pen::kOver);
            pen.vtx(x[f], y[f], c, alpha, Pen::kOver);
            pen.vtx(x[e], y[e], c, alpha, Pen::kOver);
        }
}
}  // namespace

void Bando::begin(double) {
    up_ = low_field_ = far_ = inside_ = false;
    lit_ = dive_next_ = -1;
    last_gap_ = hit_ = Gap();
    last_gap_t_ = lit_t_ = hit_t_ = pull_t_ = pass_t_ = -1e9;
    score_ = chain_ = passed_ = lit_passed_ = walls_ = dives_ = 0;
}

void Bando::end(double) {
    best_ = std::max(best_, score_);
    up_ = inside_ = false;
}

std::string Bando::best_text() const { return best_ ? std::to_string(best_) + " POINTS" : std::string(); }

Vec3 Bando::on_wall(int face, double s, double h) const {
    switch (face) {
    case kFront: return world(s, 0, h);
    case kBack: return world(s, depth(), h);
    case kLeft: return world(0, s, h);
    default: return world(length(), s, h);
    }
}

Vec3 Bando::middle(const Gap& g) const {
    if (g.face == kSlab) return world((g.i + 0.5) * kB, (g.j + 0.5) * kB, g.level * kS);
    return on_wall(g.face, (g.i + 0.5) * kB, (g.level + 0.5) * kS);
}

Vec3 Bando::normal(const Gap& g) const {
    switch (g.face) {
    case kFront: return v_ * -1.0;
    case kBack: return v_;
    case kLeft: return u_ * -1.0;
    case kRight: return u_;
    default: return kUp;
    }
}

// A gap's four corners, round it.
void Bando::corners(const Gap& g, Vec3 q[4]) const {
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
void Bando::build() {
    for (int w = 0; w < 4; w++)
        for (int k = 0; k < n_; k++)
            for (int i = 0; i < bays(w); i++) {
                const double r = rng_.unit();
                wall_[w][k][i] = r < 0.42 ? kWindow : r < 0.62 ? kOpen : kSolid;
            }
    // On every storey a way in from the front and a way out at the back, and one at each end.
    for (int k = 0; k < n_; k++)
        for (int w = 0; w < 4; w++) {
            bool any = false;
            for (int i = 0; i < bays(w); i++) any |= wall_[w][k][i] != kSolid;
            if (!any) wall_[w][k][rng_.next() % (uint32_t)bays(w)] = kWindow;
        }
    for (auto& level : slab_)
        for (auto& row : level)
            for (bool& c : row) c = false;
    // The shaft: a hole in the roof and in every floor under it but the lowest, one over the other.
    shaft_i_ = nx_ >= 3 ? 1 + (int)(rng_.next() % (uint32_t)(nx_ - 2)) : (int)(rng_.next() % (uint32_t)nx_);
    shaft_j_ = ny_ >= 3 ? 1 : (int)(rng_.next() % (uint32_t)ny_);
    for (int l = 1; l <= n_; l++) slab_[l][shaft_i_][shaft_j_] = true;
    // And one more somewhere else in the roof, and in a floor: a skylight, a floor fallen in.
    for (int l = n_; l >= std::max(1, n_ - 1); l--)
        for (int tries = 0; tries < 8; tries++) {
            const int i = (int)(rng_.next() % (uint32_t)nx_), j = (int)(rng_.next() % (uint32_t)ny_);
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
void Bando::light(bool first) {
    int pick = -1, seen = 0;
    for (int pass = 0; pass < 3 && pick < 0; pass++)
        for (int i = 0; i < gaps_n_; i++) {
            if (i == lit_) continue;
            if (pass == 0 && first && gap_[i].face != kFront) continue;   // seen from the take-off
            if (pass == 0 && !first && lit_ >= 0 && gap_[i].face == gap_[lit_].face) continue;
            if (pass == 1 && lit_ >= 0 && gap_[i].face == gap_[lit_].face && gap_[i].level == gap_[lit_].level) continue;
            if (rng_.next() % (uint32_t)++seen == 0) pick = i;
        }
    lit_ = pick;
}

bool Bando::put(const Step& s, const Field& f) {
    indoors_ = f.room.on;
    if (indoors_) return false;
    const double least = f.low + kOverLowM;
    low_field_ = f.top() - least < kS;
    if (low_field_) return false;
    static const int kSizes[3][2] = { { kBaysX, kBaysY }, { 4, 3 }, { 3, 2 } };
    const double ahead = way_of(s);
    double best = -1e9;
    Vec3 at;
    no_room_ = false;
    for (const auto& size : kSizes) {
        const double half = std::hypot(size[0] * kB, size[1] * kB) / 2;   // whichever way it is turned
        if (f.bounded()) {
            Vec3 spot[60];
            const int n = f.play.spots(rng_, half + Area::kFenceM, f.home, kHomeM + half, spot, 60);
            for (int i = 0; i < n; i++) {
                const double q = worth(s, f, spot[i], 45 + half, 75 + half, last_at_);
                if (q > best) { best = q; at = spot[i]; }
            }
        }
        for (int i = 0; i < 60 && !f.bounded(); i++) {
            const double off = rng_.in(-1, 1) * (i < 30 ? 60 * kDeg : kPi);
            const Vec3 c = s.b + along(ahead + off) * rng_.in(45 + half, 75 + half);
            if (!f.inside(c, half + 5) || f.out(c) < kHomeM + half) continue;
            double lo, hi;
            const double q = (f.flown.at(c, &lo, &hi) ? 3 : 0) - std::fabs(off) + rng_.unit();
            if (q > best) { best = q; at = c; }
        }
        if (best > -1e8) {
            nx_ = size[0];
            ny_ = size[1];
            break;
        }
    }
    if (best < -1e8) {
        no_room_ = f.bounded();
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
    n_ = std::clamp((int)std::floor((f.top() - base_) / kS + 1e-9), 1, kStoreys);
    build();
    lit_ = -1;
    light(true);
    last_at_ = at;
    dive_next_ = -1;
    up_ = true;
    return true;
}

void Bando::crossed(const Step& s, const Gap& where, double u, double v, bool down, double tc) {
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
        if (s.t - hit_t_ > 1) {
            walls_++;
            flash(s.t, false, g.face == kSlab ? (g.level == n_ ? "THROUGH THE ROOF" : "THROUGH A FLOOR") : "THROUGH A WALL");
        }
        hit_ = g;
        hit_t_ = s.t;
        chain_ = 0;
        dive_next_ = -1;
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
    const bool lit = lit_ >= 0 && g == gap_[lit_];
    if (!lit && !dived && g == last_gap_ && s.t - last_gap_t_ < kSameS) {
        last_gap_t_ = s.t;
        return;   // back and forth through the same one
    }
    last_gap_ = g;
    last_gap_t_ = s.t;
    passed_++;
    int points = (int)kGapPoints;
    if (lit) {
        chain_ = s.t - lit_t_ <= kChainS ? std::min(chain_ + 1, kMostChain) : 1;
        lit_t_ = s.t;
        lit_passed_++;
        points = (int)kLitPoints * chain_;
        pass_t_ = tc;
        light(false);
    }
    if (dived) {
        dives_++;
        points += (int)kDivePoints;
        dive_next_ = -1;
        pass_t_ = tc;
    }
    score_ += points;
    if (dived) flash(s.t, true, "SHAFT DIVE +%d", points);
    else if (lit && chain_ > 1) flash(s.t, true, "LIT GAP +%d  x%d", points, chain_);
    else flash(s.t, true, lit ? "LIT GAP +%d" : "GAP +%d", points);
}

void Bando::fly(const Step& s, const Field& f) {
    far_ = f.far(s.b);
    if (!up_) {
        if (!far_ && s.t >= look_t_ && !put(s, f)) look_t_ = s.t + kLookS;
        return;
    }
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
        if (sx < 0 || sx > len || h < 0 || h > H) continue;
        const int i = std::min(bays(w) - 1, (int)(sx / kB)), l = std::min(n_ - 1, (int)(h / kS));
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

int Bando::targets(Vec3* out, int max) const {
    if (!up_ || max < 1) return 0;
    out[0] = world(length() / 2, depth() / 2, height() / 2);
    return 1;
}

void Bando::draw(double t, const Pen& pen, const SceneState& st) const {
    if (up_ && norm(world(length() / 2, depth() / 2, height() / 2) - pen.eye()) < kFarM) {
        const double L = length(), D = depth(), H = height();
        const Rgb glass = mix(st.pal.after, st.pal.ground, 0.45f), line = st.pal.after;
        const float hit = (float)std::max(0.0, 1 - (t - hit_t_) / 0.7);
        // The walls: what is not a gap tints the picture.
        for (int w = 0; w < 4; w++) {
            const Vec3 es = w < kLeft ? u_ : v_;
            for (int l = 0; l < n_; l++)
                for (int i = 0; i < bays(w); i++) {
                    const uint8_t kind = wall_[w][l][i];
                    if (kind == kOpen) continue;
                    const bool struck = hit > 0 && hit_.face == w && hit_.level == l && hit_.i == i;
                    const Rgb c = struck ? mix(glass, kWarn, hit) : glass;
                    const float a = struck ? 0.17f + 0.3f * hit : 0.17f;
                    const double s0 = i * kB, h0 = l * kS;
                    if (kind == kSolid) {
                        pane(pen, on_wall(w, s0, h0), es, kUp, kB, kS, c, a);
                    } else {   // round its window
                        pane(pen, on_wall(w, s0, h0), es, kUp, kSideM, kS, c, a);
                        pane(pen, on_wall(w, s0 + kB - kSideM, h0), es, kUp, kSideM, kS, c, a);
                        pane(pen, on_wall(w, s0 + kSideM, h0), es, kUp, kWindowM, kSillM, c, a);
                        pane(pen, on_wall(w, s0 + kSideM, h0 + kS - kSillM), es, kUp, kWindowM, kSillM, c, a);
                    }
                }
        }
        // The floors and the roof, fainter; their bays' lines.
        for (int l = 0; l <= n_; l++) {
            for (int i = 0; i < nx_; i++)
                for (int j = 0; j < ny_; j++) {
                    if (slab_[l][i][j]) continue;
                    const bool struck = hit > 0 && hit_.face == kSlab && hit_.level == l && hit_.i == i && hit_.j == j;
                    pane(pen, world(i * kB, j * kB, l * kS), u_, v_, kB, kB, struck ? mix(glass, kWarn, hit) : glass, struck ? 0.1f + 0.3f * hit : 0.1f);
                }
            for (int i = 1; i < nx_; i++) edge(pen, world(i * kB, 0, l * kS), world(i * kB, D, l * kS), 0.04, 1.0f, 3, line, 0.3f, Pen::kAdd);
            for (int j = 1; j < ny_; j++) edge(pen, world(0, j * kB, l * kS), world(L, j * kB, l * kS), 0.04, 1.0f, 3, line, 0.3f, Pen::kAdd);
        }
        // Its edges: every floor's round it, every bay's line up it; the corners, the roof's and the lowest floor's with the dark under them by day.
        for (int pass = st.day ? 0 : 1; pass < 2; pass++) {
            auto rim = [&](const Vec3& a, const Vec3& b, bool main) {
                if (pass == 0) { if (main) edge(pen, a, b, 0.2, 3.0f, 12, st.pal.ground, 0.5f, Pen::kOver); }
                else edge(pen, a, b, main ? 0.1 : 0.06, main ? 2.0f : 1.3f, main ? 8 : 5, line, main ? 0.95f : 0.6f, Pen::kAdd);
            };
            for (int l = 0; l <= n_; l++) {
                const bool main = l == 0 || l == n_;
                const double h = l * kS;
                rim(world(0, 0, h), world(L, 0, h), main);
                rim(world(L, 0, h), world(L, D, h), main);
                rim(world(L, D, h), world(0, D, h), main);
                rim(world(0, D, h), world(0, 0, h), main);
            }
            for (int w = 0; w < 4; w++)
                for (int i = 0; i < bays(w); i++) rim(on_wall(w, i * kB, 0), on_wall(w, i * kB, H), i == 0);
            rim(on_wall(kBack, L, 0), on_wall(kBack, L, H), true);
            rim(on_wall(kRight, D, 0), on_wall(kRight, D, H), true);
        }
        // Columns inside, and what it stands on: legs that fade out before the ground.
        for (int i = 1; i < nx_; i++)
            for (int j = 1; j < ny_; j++) edge(pen, world(i * kB, j * kB, 0), world(i * kB, j * kB, H), 0.12, 1.4f, 7, st.pal.other, 0.7f, Pen::kAdd);
        const double leg = std::max(0.0, base_ - 1.0);
        for (int i = 0; i <= nx_; i++)
            for (int j = 0; j <= ny_; j += (i == 0 || i == nx_) ? 1 : ny_)
                edge(pen, world(i * kB, j * kB, 0), world(i * kB, j * kB, -leg), 0.06, 1.2f, 4, line, 0.5f, Pen::kAdd, 1, 0.05f);
        // The gaps' frames; the lit one bright, with a pane of light in it.
        Vec3 q[4];
        for (int i = 0; i < gaps_n_; i++) {
            if (i == lit_) continue;
            corners(gap_[i], q);
            frame(pen, q, 0.06, 1.3f, 5, line, 0.75f, Pen::kAdd);
        }
        if (lit_ >= 0) {
            const Gap& g = gap_[lit_];
            corners(g, q);
            const float beat = 0.8f + 0.2f * (float)std::sin(t * 6);
            const double lu = norm(q[1] - q[0]), lv = norm(q[3] - q[0]);
            pane(pen, q[0], (q[1] - q[0]) * (1 / lu), (q[3] - q[0]) * (1 / lv), lu, lv, st.pal.next, 0.16f * beat);
            if (st.day) frame(pen, q, 0.3, 4.0f, 18, st.pal.ground, 0.6f, Pen::kOver);
            frame(pen, q, 0.16, 2.6f, 12, st.pal.next, beat, Pen::kAdd);
            const Vec3 m = middle(g);
            if (!pen.sees(m, 40)) pen.arrow(pen.to_camera(m), st.pal.next, st.pal.ground, 70, 40);
        }
    }
    draw_streaks(pen, t - pass_t_, st);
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
    if (t - pull_t_ < 0.5) {
        std::snprintf(o->title, sizeof(o->title), "PULL OUT");
        std::snprintf(o->sub, sizeof(o->sub), "ITS LOWEST FLOOR IS UNDER YOU");
        o->warn = true;
        return;
    }
    std::snprintf(o->title, sizeof(o->title), up_ ? "BANDO %d" : "BANDO", score_);
    if (indoors_) {
        std::snprintf(o->sub, sizeof(o->sub), "NOT INDOORS");
        o->warn = true;
    } else if (low_field_) {
        std::snprintf(o->sub, sizeof(o->sub), "NO ROOM UNDER THE CEILING SET");
        o->warn = true;
    } else if (say_place(far_, o)) {
    } else if (!up_) {
        std::snprintf(o->sub, sizeof(o->sub), "LOOKING FOR ROOM");
    } else if (lit_ >= 0) {
        const Gap& g = gap_[lit_];
        static const char* const kWall[4] = { "FRONT", "BACK", "LEFT END", "RIGHT END" };
        char where[32];
        if (g.face == kSlab) std::snprintf(where, sizeof(where), g.level == n_ ? "IN THE ROOF" : "IN FLOOR %d", g.level + 1);
        else std::snprintf(where, sizeof(where), "%s, FLOOR %d", kWall[g.face], g.level + 1);
        const double left = kChainS - (t - lit_t_);
        if (chain_ > 0 && left > 0) {
            std::snprintf(o->sub, sizeof(o->sub), "LIT GAP %s   x%d NOW", where, std::min(chain_ + 1, kMostChain));
            o->bar = (float)std::clamp(left / kChainS, 0.0, 1.0);
        } else {
            std::snprintf(o->sub, sizeof(o->sub), "LIT GAP %s", where);
        }
    }
}

}  // namespace ar
