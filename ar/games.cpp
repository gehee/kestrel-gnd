#include "ar/games.hpp"

#include <cstdarg>
#include <cstdio>

#include "ar/scene.hpp"

namespace ar {

namespace {
constexpr double kMaxSpeed = 80.0, kSlackM = 2.0;   // as the race has it: farther than this is no path flown

Vec3 along(double heading) { return { std::cos(heading), std::sin(heading), 0 }; }

// A ring standing up, facing a heading.
Hoop standing(const Vec3& c, double heading, double r) {
    return { c, { -std::sin(heading), std::cos(heading), 0 }, { 0, 0, -1 }, r };
}
Vec3 normal(const Hoop& h) {   // y across x: a standing ring's, the way it faces
    return { h.y.y * h.x.z - h.y.z * h.x.y, h.y.z * h.x.x - h.y.x * h.x.z, h.y.x * h.x.y - h.y.y * h.x.x };
}
double way(const Vec3& a, const Vec3& b) { return std::atan2(b.y - a.y, b.x - a.x); }
double wrap(double a) { return std::remainder(a, 2 * kPi); }

// How far p is from the step a->b, at its nearest.
double off_step(const Vec3& a, const Vec3& b, const Vec3& p) {
    const Vec3 d = b - a;
    const double l = dot(d, d);
    return norm(a + d * (l > 1e-9 ? std::min(1.0, std::max(0.0, dot(p - a, d) / l)) : 0.0) - p);
}

// The next to fly to is out of the picture: which way.
void point_to(const Pen& pen, const Vec3& w, const Rgb& c, const SceneState& st) {
    if (!pen.sees(w, 40)) pen.arrow(pen.to_camera(w), c, st.pal.ground, 70, 40);
}
}  // namespace

const char* game_name(GameId g) {
    switch (g) {
    case GameId::kPopup: return "POP-UP GATES";
    case GameId::kRunner: return "SKY RUNNER";
    case GameId::kCoins: return "COIN RUN";
    case GameId::kTower: return "DIVE TOWER";
    default: return "";
    }
}

// ---- what they have in common

void Game::step(double t, const Pose& p, const Field& f) {
    if (!std::isfinite(t) || !finite(p.p) || !finite(p.v) || (have_ && t <= prev_t_)) return;
    Step s;
    s.t = t;
    s.b = p.p;
    s.v = p.v;
    s.height = -p.p.z;
    s.pose = p;
    const bool joined = have_ && t - prev_t_ <= kGapS && norm(p.p - prev_) <= kMaxSpeed * (t - prev_t_) + kSlackM;
    s.a = joined ? prev_ : p.p;
    s.t0 = joined ? prev_t_ : t;
    have_ = true;
    prev_t_ = t;
    prev_ = p.p;
    if (!flying_ && s.height > Field::kFlyingM) {
        flying_ = true;
        begin(t);
    }
    if (flying_) fly(s, f);
}

void Game::other_clock() {
    have_ = flying_ = false;
    landed_t_ = pass_t_ = flash_until_ = -1e9;
}

void Game::landed(double t) {
    have_ = false;
    if (!flying_) return;
    flying_ = false;
    landed_t_ = t;
    end(t);
}

void Game::flash(double t, bool good, const char* fmt, ...) {
    va_list a;
    va_start(a, fmt);
    std::vsnprintf(flash_, sizeof(flash_), fmt, a);
    va_end(a);
    good_ = good;
    flash_until_ = t + 1.5;
}

void Game::text(double t, bool field, GameText* out) const {
    *out = GameText();
    out->show = true;
    if (!field && !summing(t)) {
        std::snprintf(out->title, sizeof(out->title), "WAITING FOR HOME");
        std::snprintf(out->sub, sizeof(out->sub), "NEEDS A GPS FIX WHEN ARMED");
        out->warn = true;
        return;
    }
    say(t, out);
    if (t < flash_until_) {
        std::snprintf(out->flash, sizeof(out->flash), "%s", flash_);
        out->good = good_;
    }
}

double Game::way_of(const Step& s) {
    if (std::hypot(s.v.x, s.v.y) > 3) return std::atan2(s.v.y, s.v.x);
    const Vec3 fw = s.pose.forward();
    return std::atan2(fw.y, fw.x);
}

bool Games::set(GameId g, uint32_t seed) {
    if (g == id_) return false;
    id_ = g;
    switch (g) {
    case GameId::kPopup: g_.reset(new PopupGates); break;
    case GameId::kRunner: g_.reset(new SkyRunner); break;
    case GameId::kCoins: g_.reset(new CoinRun); break;
    case GameId::kTower: g_.reset(new DiveTower); break;
    default: g_.reset(); return true;
    }
    g_->rng_.seed(seed);
    return true;
}

// ---- Pop-up Gates

void PopupGates::begin(double t) {
    up_ = far_ = false;
    score_ = passed_ = streak_ = best_streak_ = missed_ = 0;
    pass_t_ = -1e9;
    next_t_ = t;
}

void PopupGates::end(double) { up_ = false; }

bool PopupGates::put(const Step& s, const Field& f) {
    const double ahead = way_of(s);
    double best = -1e9;
    Vec3 at;
    double facing = 0;
    // First ahead; near the edge there may be no room there, and then to any side.
    for (int round = 0; round < 2 && best < -1e8; round++)
        for (int i = 0; i < 40; i++) {
            const double off = rng_.in(-1, 1) * (round ? kPi : 70 * kDeg), d = rng_.in(kNearM, kFarM);
            Vec3 c = s.b + along(ahead + off) * d;
            if (!f.inside(c, kRadiusM) || f.out(c) < 15) continue;
            double lo = 0, hi = 0, l2, h2;
            const bool flown = f.flown.at(c, &lo, &hi);
            c.z = -f.height(flown ? rng_.in(lo, hi) : s.height + rng_.in(-6, 6), kRadiusM);
            const double q = (flown ? 2 : 0) + (f.flown.at(lerp(s.b, c, 0.5), &l2, &h2) ? 1 : 0) - std::fabs(off) + rng_.unit();
            if (q <= best) continue;
            best = q;
            at = c;
            facing = ahead + off + rng_.in(-25, 25) * kDeg;
        }
    if (best < -1e8) return false;
    gate_ = standing(at, facing, kRadiusM);
    dist_ = norm(at - s.b);
    since_ = s.t;
    // Time to turn and fly there at 7 m/s; shorter as the streak grows.
    until_ = s.t + std::min(16.0, std::max(8.0, dist_ / 7 + 4)) * std::max(0.6, 1 - 0.04 * streak_);
    up_ = true;
    return true;
}

void PopupGates::fly(const Step& s, const Field& f) {
    far_ = !f.inside(s.b);
    if (up_) {
        double at = 0;
        dist_ = norm(gate_.c - s.b);
        if (through(gate_.c, normal(gate_), kRadiusM + kMarginM, s.a, s.b, &at)) {
            pass_t_ = s.t0 + (s.t - s.t0) * at;
            last_ = gate_;
            up_ = false;
            passed_++;
            streak_++;
            best_streak_ = std::max(best_streak_, streak_);
            const int points = std::min(streak_, 5);
            score_ += points;
            best_ = std::max(best_, score_);
            flash(s.t, true, "+%d", points);
            next_t_ = s.t;
        } else if (s.t > until_) {
            up_ = false;
            missed_++;
            streak_ = 0;
            flash(s.t, false, "TOO LATE");
            next_t_ = s.t + 1;
        }
    }
    if (!up_ && !far_ && s.t >= next_t_ && !put(s, f)) next_t_ = s.t + 0.5;
}

void PopupGates::draw(double t, const Pen& pen, const SceneState& st) const {
    const double since = t - pass_t_;
    if (since >= 0 && since < 0.6) draw_hoop(pen, last_, st.pal.next, 1, 0.55f, (float)(1 - since / 0.6), true, t, st);
    if (up_) {
        Hoop h = gate_;
        h.r *= std::min(1.0, std::max(0.05, (t - since_) / 0.25));   // popping up
        const Rgb c = left(t) < 3 ? kWarn : st.pal.next;
        draw_hoop(pen, h, c, 1, 0.55f, 0, true, t, st);
        point_to(pen, gate_.c, c, st);
    }
    draw_streaks(pen, since, st);
}

int PopupGates::targets(Vec3* out, int max) const {
    if (!up_ || max < 1) return 0;
    out[0] = gate_.c;
    return 1;
}

void PopupGates::say(double t, GameText* o) const {
    if (!flying_) {
        std::snprintf(o->title, sizeof(o->title), summing(t) ? "SCORE %d" : "POP-UP GATES", score_);
        if (summing(t)) std::snprintf(o->sub, sizeof(o->sub), "%d GATES   %d IN A ROW   BEST %d", passed_, best_streak_, best_);
        else std::snprintf(o->sub, sizeof(o->sub), "TAKE OFF: THE FIRST GATE COMES UP AHEAD");
        return;
    }
    std::snprintf(o->title, sizeof(o->title), "SCORE %d", score_);
    if (far_ && !up_) {
        std::snprintf(o->sub, sizeof(o->sub), "TOO FAR OUT: FLY BACK");
        o->warn = true;
    } else {
        std::snprintf(o->sub, sizeof(o->sub), "%d IN A ROW   GATE %.0f M", streak_, up_ ? dist_ : 0);
    }
    if (up_) o->bar = (float)std::min(1.0, std::max(0.0, left(t) / (until_ - since_)));
}

// ---- Sky Runner

namespace {
// Whether a turn of radius r to one side (1: right) from p, heading h, stays in the field.
bool turn_fits(const Vec3& p, double h, int side, const Field& f, double r) {
    const Vec3 c{ p.x - std::sin(h) * r * side, p.y + std::cos(h) * r * side, 0 };
    return f.out(c) + r <= f.radius - 5;
}
}  // namespace

// As it bends, m farther - but only as long as there is still room to turn round: else the
// turn that has the room is taken now. So the line never reaches the edge.
void SkyRunner::on(const Field& f, double m) {
    const double r = turn_radius(f.radius);
    for (double s = 0; s < m; s += 1) {
        auto go = [&](double bend) {
            const double h = end_.heading + bend;
            Way w{ end_.p + along(end_.heading + bend / 2), h };
            return w;
        };
        Way w = go(bend_);
        if (!turn_fits(w.p, w.heading, 1, f, r) && !turn_fits(w.p, w.heading, -1, f, r)) {
            const bool right = turn_fits(end_.p, end_.heading, 1, f, r), left = turn_fits(end_.p, end_.heading, -1, f, r);
            if (right || left) bend_ = (right ? 1 : -1) / r;
            else bend_ = std::max(-1 / r, std::min(1 / r, wrap(way(end_.p, f.home) - end_.heading)));   // no room yet: home first
            w = go(bend_);
        }
        end_ = w;
    }
}

void SkyRunner::grow(const Field& f) {
    const double gap = std::min(40.0, std::max(18.0, speed_ * 1.6)), r = turn_radius(f.radius);
    // The way on, of a few, that most leads where it has been flown.
    double best = -1e9, bend = 0, lo, hi;
    for (int i = 0; i < 5; i++) {
        const double b = rng_.in(-1, 1) / r, h = end_.heading + b * gap / 2;
        const double q = (f.flown.at(end_.p + along(h) * gap, &lo, &hi) ? 1 : 0) + rng_.unit();
        if (q > best) { best = q; bend = b; }
    }
    bend_ += (bend - bend_) * 0.6;
    const double h0 = -end_.p.z;
    on(f, gap);
    for (int i = 0; i < 40 && f.out(end_.p) < 12; i++) on(f, 1);   // not over the pilot
    double h = h0 + rng_.in(-4, 4);
    if (f.flown.at(end_.p, &lo, &hi)) h = rng_.in(lo, hi);
    h = std::min(h0 + 0.12 * gap, std::max(h0 - 0.12 * gap, h));
    end_.p.z = -f.height(h, kRadiusM);
    ring_[n_++] = standing(end_.p, end_.heading, kRadiusM);
}

void SkyRunner::lay(const Step& s, const Field& f) {
    const double r = turn_radius(f.radius);
    end_ = { s.b, way_of(s) };
    end_.p.z = -f.height(s.height, kRadiusM);
    // No room to turn that way from here: towards the take-off instead.
    if (!turn_fits(end_.p, end_.heading, 1, f, r) && !turn_fits(end_.p, end_.heading, -1, f, r)) end_.heading = way(s.b, f.home);
    bend_ = 0;
    n_ = 0;
    on(f, std::max(0.0, kFirstM - std::min(40.0, std::max(18.0, speed_ * 1.6))));
    while (n_ < kRings) grow(f);
    due_ = s.t + 15;
}

void SkyRunner::drop(int n, const Field& f) {
    for (int i = n; i < n_; i++) ring_[i - n] = ring_[i];
    n_ -= n;
    while (n_ < kRings) grow(f);
}

bool SkyRunner::missed(double t, int n) {
    misses_ += n;
    if (misses_ < kMisses) {
        flash(t, false, "MISSED %d OF %d", misses_, kMisses);
        return false;
    }
    misses_ = kMisses;
    state_ = kOver;
    over_t_ = t;
    n_ = 0;
    flash(t, false, "RUN OVER");
    return true;
}

void SkyRunner::begin(double) {
    state_ = kReady;
    n_ = passed_ = misses_ = 0;
    pass_t_ = -1e9;
    far_ = false;
}

void SkyRunner::end(double) {
    n_ = 0;
    state_ = kOver;
}

void SkyRunner::fly(const Step& s, const Field& f) {
    far_ = !f.inside(s.b);
    speed_ += (std::hypot(s.v.x, s.v.y) - speed_) * std::min(1.0, (s.t - s.t0) / 3);
    if (state_ == kOver && s.t - over_t_ > kAgainS) begin(s.t);
    if (state_ == kReady && !far_) {
        lay(s, f);
        state_ = kRun;
    }
    if (state_ != kRun) return;
    // Through the first, or the one after it: then the first was missed.
    for (int i = 0; i < 2; i++) {
        const Vec3 n = normal(ring_[i]);
        double at = 0;
        if (dot(s.b - s.a, n) <= 0 || !through(ring_[i].c, n, kRadiusM + kMarginM, s.a, s.b, &at)) continue;
        pass_t_ = s.t0 + (s.t - s.t0) * at;
        passed_++;
        best_ = std::max(best_, passed_);
        if (i && missed(s.t, i)) return;
        due_ = s.t + std::min(15.0, std::max(8.0, norm(ring_[i + 1].c - s.b) / 4));
        drop(i + 1, f);
        return;
    }
    // Past it, by its side; or it was not flown to at all, and then the string starts anew.
    const Vec3 d = s.b - ring_[0].c;
    const double past = dot(d, normal(ring_[0]));
    if (past > 2 && past < 15 && norm(d) < 30) {
        if (missed(s.t, 1)) return;
        due_ = s.t + 12;
        drop(1, f);
    } else if (s.t > due_) {
        if (missed(s.t, 1)) return;
        if (far_) state_ = kReady, n_ = 0;
        else lay(s, f);
    }
}

void SkyRunner::draw(double t, const Pen& pen, const SceneState& st) const {
    if (n_) {
        Vec3 c[kRings];
        float k[kRings];
        for (int i = 0; i < n_; i++) { c[i] = ring_[i].c; k[i] = 1.0f - 0.9f * i / kRings; }
        pen.line(c, n_, false, 0.2, 1.2f, 10, st.pal.after, 0.4f, Pen::kAdd, k);
        for (int i = n_ - 1; i >= 0; i--) {
            const Rgb col = i == 0 ? st.pal.next : i == 1 ? st.pal.after : mix(st.pal.after, st.pal.other, 0.25f * i);
            draw_hoop(pen, ring_[i], col, i == 0 ? 1.0f : 0.9f - 0.08f * i, i == 0 ? 0.45f : 0, 0, i < 2, t, st);
        }
        point_to(pen, ring_[0].c, st.pal.next, st);
    }
    draw_streaks(pen, t - pass_t_, st);
}

int SkyRunner::targets(Vec3* out, int max) const {
    const int n = std::min(n_, max);
    for (int i = 0; i < n; i++) out[i] = ring_[i].c;
    return n;
}

void SkyRunner::say(double t, GameText* o) const {
    if (!flying_ && !summing(t)) {
        std::snprintf(o->title, sizeof(o->title), "SKY RUNNER");
        std::snprintf(o->sub, sizeof(o->sub), "TAKE OFF: FOLLOW THE RINGS, %d MISSED ENDS IT", kMisses);
        return;
    }
    std::snprintf(o->title, sizeof(o->title), "%d RINGS", passed_);
    if (!flying_) {
        std::snprintf(o->sub, sizeof(o->sub), "BEST %d", best_);
    } else if (state_ == kOver) {
        std::snprintf(o->sub, sizeof(o->sub), "RUN OVER   BEST %d   NEXT IN %.0f", best_, std::max(0.0, std::ceil(over_t_ + kAgainS - t)));
    } else if (far_) {
        std::snprintf(o->sub, sizeof(o->sub), "TOO FAR OUT: FLY BACK");
        o->warn = true;
    } else {
        std::snprintf(o->sub, sizeof(o->sub), "MISSED %d OF %d   BEST %d", misses_, kMisses, best_);
    }
}

// ---- Coin Run

void CoinRun::begin(double t) {
    taken_ = 0;
    run_ = false;
    ready_t_ = t;
    pass_t_ = done_t_ = -1e9;
}

void CoinRun::restart(double t) {
    if (n_ == kCoins && t >= again_t_ && t - again_t_ < kNewS) {
        n_ = 0;
        best_ = last_ = 0;
        setting_t_ = -1;
        flash(t, true, "NEW COINS");
        again_t_ = -1e9;
    } else if (n_ == kCoins) {
        flash(t, false, "DOWN AGAIN: NEW COINS");
        again_t_ = t;
    }
    begin(t);
}

void CoinRun::end(double t) {
    if (run_) begin(t);   // (as many as are set stay)
}

void CoinRun::give(const Vec3* coins, int n, double best_s) {
    if (n_ || n != kCoins) return;
    for (int i = 0; i < n; i++) if (!finite(coins[i])) return;
    for (int i = 0; i < n; i++) coin_[i] = coins[i];
    n_ = n;
    best_ = std::isfinite(best_s) && best_s > 0 ? best_s : 0;
    taken_ = 0;
}

int CoinRun::left() const {
    int k = 0;
    for (int i = 0; i < n_; i++) k += !taken(i);
    return k;
}

void CoinRun::fly(const Step& s, const Field& f) {
    eye_ = s.b;
    if (n_ < kCoins) {   // one more here, if it is clear of the others
        if (setting_t_ < 0) setting_t_ = s.t;
        const double apart = s.t - setting_t_ > kCloserS ? kCloserM : kApartM;
        if (!f.inside(s.b) || f.out(s.b) < kHomeM || s.height < Field::kFlyingM) return;
        Vec3 c = s.b;
        for (int i = 0; i < n_; i++) if (std::hypot(coin_[i].x - c.x, coin_[i].y - c.y) < apart) return;
        c.z = -f.height(s.height + rng_.in(0, 4), 1);
        coin_[n_++] = c;
        if (n_ < kCoins) return;
        changed_ = true;
        begin(s.t);
        ready_t_ = s.t + kReadyS;
        flash(s.t, true, "%d COINS OUT: GO", kCoins);
        return;
    }
    if (done_t_ > 0 && s.t - done_t_ > kAgainS) begin(s.t);
    if (done_t_ > 0 || s.t < ready_t_) return;
    for (int i = 0; i < n_; i++) {
        if (taken(i) || off_step(s.a, s.b, coin_[i]) > kTakeM) continue;
        taken_ |= 1u << i;
        pass_t_ = s.t;
        if (!run_) { run_ = true; t0_ = s.t; }
    }
    if (!run_ || left()) return;
    run_ = false;
    done_t_ = s.t;
    last_ = s.t - t0_;
    if (best_ <= 0 || last_ < best_) {
        best_ = last_;
        changed_ = true;
        flash(s.t, true, "BEST TIME %s", format_time(last_).c_str());
    } else {
        flash(s.t, false, "TIME %s", format_time(last_).c_str());
    }
}

void CoinRun::draw(double t, const Pen& pen, const SceneState& st) const {
    struct Near { double d; int i; } near[kCoins];
    int m = 0;
    for (int i = 0; i < n_; i++) if (!taken(i)) near[m++] = { norm(coin_[i] - pen.eye()), i };
    std::sort(near, near + m, [](const Near& a, const Near& b) { return a.d < b.d; });
    const bool setting = n_ < kCoins;
    for (int k = m - 1; k >= 0; k--) {
        const Vec3& c = coin_[near[k].i];
        double u, v, d;
        if (!pen.point(c, &u, &v, &d) || !pen.lens().inside(u, v, -60)) continue;
        if (k >= kBright || setting) {   // the others: a small light
            pen.glow((float)u, (float)v, 13 * pen.scale(), st.pal.after, 0.5f);
            pen.disc((float)u, (float)v, 3.5f * pen.scale(), st.pal.after, 0.75f, 6);
            continue;
        }
        // A six-sided chip, turning; never too small to be seen.
        const double r = std::max(0.7, 9.0 * pen.scale() * d / pen.lens().f), a = t * 2 + near[k].i;
        const Hoop h{ c, { std::cos(a), std::sin(a), 0 }, { 0, 0, -1 }, r };
        const Rgb col = k ? mix(st.pal.next, st.pal.after, 0.25f) : st.pal.next;
        double x[6], y[6];
        bool ok = true;
        for (int j = 0; j < 6; j++) ok = ok && pen.point(h.at(std::cos(j * kPi / 3), std::sin(j * kPi / 3)), &x[j], &y[j]);
        pen.glow((float)u, (float)v, (float)(pen.lens().f * r / d * 1.8), col, k ? 0.35f : 0.5f);
        for (int j = 0; ok && j < 6; j++) {
            const int j1 = (j + 1) % 6;
            pen.vtx((float)u, (float)v, col, 0.75f, Pen::kOver);
            pen.vtx((float)x[j], (float)y[j], col, 0.35f, Pen::kOver);
            pen.vtx((float)x[j1], (float)y[j1], col, 0.35f, Pen::kOver);
        }
        if (st.day) pen.ring(h, 1.05, 6, 0.12, 2.0f, 10, st.pal.ground, 0.6f, Pen::kOver);
        pen.ring(h, 1, 6, 0.07, 1.4f, 7, mix(col, st.pal.text, 0.5f), 1, Pen::kAdd);
    }
    if (m && !setting) point_to(pen, coin_[near[0].i], st.pal.next, st);
    draw_streaks(pen, (t - pass_t_) * 1.5, st);
}

int CoinRun::targets(Vec3* out, int max) const {
    int m = 0;
    double best = 1e18;
    for (int i = 0; i < n_ && m < max; i++) {
        if (taken(i)) continue;
        out[m++] = coin_[i];
        const double d = norm(coin_[i] - eye_);
        if (d < best) { best = d; std::swap(out[0], out[m - 1]); }
    }
    return m;
}

void CoinRun::say(double t, GameText* o) const {
    if (n_ < kCoins) {
        std::snprintf(o->title, sizeof(o->title), "COINS OUT %d OF %d", n_, kCoins);
        std::snprintf(o->sub, sizeof(o->sub), "FLY ROUND THE FIELD: THEY ARE LEFT WHERE YOU FLY");
        return;
    }
    char best[32] = "";
    if (best_ > 0) std::snprintf(best, sizeof(best), "   BEST %s", format_time(best_).c_str());
    if (done_t_ > 0) {
        std::snprintf(o->title, sizeof(o->title), "TIME %s", format_time(last_).c_str());
        std::snprintf(o->sub, sizeof(o->sub), "ALL %d COINS%s", kCoins, best);
    } else if (run_) {
        std::snprintf(o->title, sizeof(o->title), "%s", format_time(t - t0_).c_str());
        std::snprintf(o->sub, sizeof(o->sub), "%d OF %d COINS%s", kCoins - left(), kCoins, best);
    } else {
        std::snprintf(o->title, sizeof(o->title), "%d COINS", kCoins);
        std::snprintf(o->sub, sizeof(o->sub), "THE FIRST STARTS THE CLOCK%s", best);
    }
}

// ---- Dive Tower

namespace {
const Vec3 kDown{ 0, 0, 1 };
}

void DiveTower::begin(double t) {
    up_ = low_field_ = far_ = pulling_ = false;
    next_ = dives_ = last_ = 0;
    pass_t_ = pull_t_ = -1e9;
    t0_ = t;
}

void DiveTower::end(double) { up_ = pulling_ = false; next_ = 0; }

bool DiveTower::put(const Step& s, const Field& f) {
    const double k = std::min(1.0, f.top() / kTopM);
    low_field_ = kLowM * k < kFloorM + 3;
    if (low_field_) return false;
    const double ahead = way_of(s);
    double best = -1e9, lo, hi;
    Vec3 at;
    for (int i = 0; i < 60; i++) {
        const double off = rng_.in(-1, 1) * (i < 30 ? 60 * kDeg : kPi);
        const Vec3 c = s.b + along(ahead + off) * rng_.in(40, 60);
        if (!f.inside(c, 10) || f.out(c) < kHomeM) continue;
        const double q = (f.flown.at(c, &lo, &hi) ? 3 : 0) - std::fabs(off) + rng_.unit();
        if (q > best) { best = q; at = c; }
    }
    if (best < -1e8) return false;
    const double h[kRings] = { kTopM * k, kMidM * k, kLowM * k };
    for (int i = 0; i < kRings; i++) ring_[i] = { { at.x, at.y, -h[i] }, { 1, 0, 0 }, { 0, 1, 0 }, kRadiusM };
    next_ = 0;
    pulling_ = false;
    up_ = true;
    return true;
}

void DiveTower::fly(const Step& s, const Field& f) {
    far_ = !f.inside(s.b);
    if (!up_) {
        if (!far_) put(s, f);
        return;
    }
    const double sink = s.v.z;   // m/s, down
    if (pulling_) {   // through the last: the dive counts once it is level again above the floor
        if (s.height < kFloorM) {
            pulling_ = false;
            last_ = 0;
            flash(s.t, false, "BELOW THE FLOOR: NO POINTS");
        } else if (sink < 1) {
            pulling_ = false;
            last_ = points_;
            dives_++;
            const bool top = last_ > best_;
            best_ = std::max(best_, last_);
            flash(s.t, top, top ? "BEST DIVE %d" : "DIVE %d", last_);
        }
    } else {
        if (next_ && s.t - t0_ > 12) next_ = 0;
        double at = 0, off = 0;
        const Vec3& c = ring_[next_].c;
        const bool in = through(c, kDown, kRadiusM + kMarginM, s.a, s.b, &at, &off);
        if (s.a.z < c.z && s.b.z >= c.z) {   // down past its height
            const double tc = s.t0 + (s.t - s.t0) * at;
            if (!in) {
                if (next_) flash(s.t, false, "MISSED THE RING");
                next_ = 0;
            } else {
                pass_t_ = tc;
                if (!next_) { t0_ = tc; off_ = 0; }
                off_ += off / (kRadiusM + kMarginM) / kRings;
                if (++next_ == kRings) {
                    // Ten points a metre a second, all of them down the middle, half at the rings' edges.
                    const double mean = (ring_[kRings - 1].c.z - ring_[0].c.z) / std::max(0.1, tc - t0_);
                    points_ = (int)std::lround(10 * mean * (1 - 0.5 * off_));
                    next_ = 0;
                    pulling_ = true;
                }
            }
        }
    }
    // Falling so fast that levelling out (half a second to start, then 1.5 g) ends under the floor.
    if ((next_ || pulling_) && sink > 4 && s.height - sink * 0.5 - sink * sink / (2 * 1.5 * 9.81) < kFloorM) pull_t_ = s.t;
}

void DiveTower::draw(double t, const Pen& pen, const SceneState& st) const {
    if (up_) {
        const Vec3 foot{ ring_[0].c.x, ring_[0].c.y, -kFloorM };
        // The floor: amber rings lying at its height. The way down: a thin line.
        const Hoop floor{ foot, { 1, 0, 0 }, { 0, 1, 0 }, 6 };
        const bool now = t - pull_t_ < 0.5;
        for (int i = 1; i <= 3; i++) {
            if (st.day) pen.ring(floor, i / 3.0, 32, 0.2, 2.5f, 14, st.pal.ground, 0.4f, Pen::kOver);
            pen.ring(floor, i / 3.0, 32, now ? 0.2 : 0.1, now ? 2.6f : 1.8f, 9, kWarn, now ? 1.0f : 0.8f, Pen::kOver);
        }
        const Vec3 l[4] = { ring_[0].c, ring_[1].c, ring_[2].c, foot };
        pen.line(l, 4, false, 0.1, 1.2f, 5, st.pal.after, 0.5f, Pen::kAdd);
        const bool below = pen.eye().z > ring_[1].c.z;   // the farthest first
        for (int j = 0; j < kRings; j++) {
            const int i = below ? j : kRings - 1 - j, rank = i - next_;
            const bool goal = rank == 0 && !pulling_;
            const Rgb c = goal ? st.pal.next : rank == 1 ? st.pal.after : st.pal.other;
            draw_hoop(pen, ring_[i], c, goal ? 1 : 0.6f, goal ? 0.4f : 0.12f, 0, goal, t, st);
        }
        if (!pulling_) point_to(pen, ring_[next_].c, st.pal.next, st);
    }
    draw_streaks(pen, t - pass_t_, st);
}

int DiveTower::targets(Vec3* out, int max) const {
    if (!up_ || max < 1) return 0;
    out[0] = ring_[0].c;   // (one over the other: one on a map)
    return 1;
}

void DiveTower::say(double t, GameText* o) const {
    if (!flying_) {
        std::snprintf(o->title, sizeof(o->title), summing(t) ? "%d DIVES" : "DIVE TOWER", dives_);
        if (summing(t)) std::snprintf(o->sub, sizeof(o->sub), "BEST %d", best_);
        else std::snprintf(o->sub, sizeof(o->sub), "TAKE OFF: THREE RINGS TO DIVE THROUGH COME UP AHEAD");
        return;
    }
    if (low_field_) {
        std::snprintf(o->title, sizeof(o->title), "DIVE TOWER");
        std::snprintf(o->sub, sizeof(o->sub), "NO ROOM UNDER THE CEILING SET");
        o->warn = true;
        return;
    }
    if (t - pull_t_ < 0.5) {
        std::snprintf(o->title, sizeof(o->title), "PULL OUT");
        o->warn = true;
    } else if (next_ || pulling_) {
        std::snprintf(o->title, sizeof(o->title), pulling_ ? "LEVEL OUT" : "RING %d OF %d", next_ + 1, kRings);
    } else if (last_) {
        std::snprintf(o->title, sizeof(o->title), "DIVE %d", last_);
    } else {
        std::snprintf(o->title, sizeof(o->title), "DIVE TOWER");
    }
    if (far_) {
        std::snprintf(o->sub, sizeof(o->sub), "TOO FAR OUT: FLY BACK");
        o->warn = true;
    } else if (!up_) {
        std::snprintf(o->sub, sizeof(o->sub), "LOOKING FOR ROOM");
    } else if (next_ || pulling_ || t - pull_t_ < 0.5) {
        std::snprintf(o->sub, sizeof(o->sub), "FLOOR %.0f M", kFloorM);
    } else {
        const int n = std::snprintf(o->sub, sizeof(o->sub), "FROM OVER %.0f M, DOWN THROUGH ALL THREE", -ring_[0].c.z);
        if (best_) std::snprintf(o->sub + n, sizeof(o->sub) - n, "   BEST %d", best_);
    }
}

}  // namespace ar
