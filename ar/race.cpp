#include "ar/race.hpp"

#include <algorithm>
#include <cmath>

namespace ar {

namespace {
constexpr double kPathStepS = 0.1;   // the lap's path, for the ghost, every 100 ms
// Two steps farther apart than this, or farther than anything flies in the time between them,
// are not one flight path: where it went meanwhile is not known, and the straight line
// between them passes no gate.
constexpr double kMaxStepS = 0.3;
constexpr double kMaxSpeed = 80.0, kSlackM = 2.0;

// Where the step a->b crosses the gate's plane: the fraction along it; false if it does
// not, or outside the square plus margin.
bool crosses(const GateNed& g, const Vec3& a, const Vec3& b, double* frac) {
    const Vec3 n = g.normal();
    const double da = dot(a - g.c, n), db = dot(b - g.c, n);
    if ((da < 0) == (db < 0) || da == db) return false;
    const double f = da / (da - db);
    const Vec3 x = lerp(a, b, f);
    const double half = g.size / 2 + Race::kMarginM;
    if (std::fabs(dot(x - g.c, g.right())) > half) return false;
    if (std::fabs(x.z - g.c.z) > half) return false;
    *frac = f;
    return true;
}
}  // namespace

void Race::set_gates(const std::vector<GateNed>& gates) {
    gates_ = gates;
    best_s_ = last_s_ = 0;
    laps_ = 0;
    best_path_.clear();
    best_split_.clear();
    restart();
}

void Race::restart() {
    next_ = 0;
    in_lap_ = false;
    path_.clear();
    have_prev_ = false;
    away_ = true;
    have_delta_ = false;
    along_ = -1;
    near_ = 0;
}

void Race::step(double t, const Vec3& p, std::vector<RaceEvent>* ev) {
    if (have_prev_ && t <= prev_t_) return;
    if (!std::isfinite(t) || !finite(p)) return;
    if (gates_.empty() || !have_prev_ || t - prev_t_ > kMaxStepS || norm(p - prev_) > kMaxSpeed * (t - prev_t_) + kSlackM) {
        have_prev_ = true;
        prev_t_ = t;
        prev_ = p;
        return;
    }
    double f = 0;
    bool passed = crosses(gates_[next_], prev_, p, &f);
    const double tc = prev_t_ + (t - prev_t_) * f;
    if (passed && next_ == 0 && in_lap_ && (tc - lap_t0_ < kMinLapS || (gates_.size() == 1 && !away_))) passed = false;
    if (passed) {
        away_ = false;
        const int n = (int)gates_.size();
        if (next_ == 0) {
            if (in_lap_) {
                RaceEvent e;
                e.kind = RaceEvent::kLap;
                e.t = tc;
                e.lap_s = tc - lap_t0_;
                e.best = best_s_ <= 0 || e.lap_s < best_s_;
                if (best_s_ > 0) { delta_ = e.lap_s - best_s_; have_delta_ = true; }
                if (e.best) best_split_ = split_;
                last_s_ = e.lap_s;
                laps_++;
                if (e.best) {
                    best_s_ = e.lap_s;
                    path_.push_back({ e.lap_s, lerp(prev_, p, f) });
                    best_path_ = path_;
                }
                ev->push_back(e);
            }
            RaceEvent s;
            s.kind = RaceEvent::kLapStart;
            s.t = tc;
            ev->push_back(s);
            in_lap_ = true;
            lap_t0_ = tc;
            path_.clear();
            along_ = -1;
            near_ = 0;
            split_.assign(n, -1.0);
            split_[0] = 0;
            path_.push_back({ 0, lerp(prev_, p, f) });
        } else {
            RaceEvent e;
            e.kind = RaceEvent::kPass;
            e.gate = next_;
            e.t = tc;
            ev->push_back(e);
            if (in_lap_ && next_ < (int)split_.size()) {
                split_[next_] = tc - lap_t0_;
                if (next_ < (int)best_split_.size() && best_split_[next_] >= 0) {
                    delta_ = split_[next_] - best_split_[next_];
                    have_delta_ = true;
                }
            }
        }
        next_ = (next_ + 1) % n;
    }
    if (in_lap_ && (path_.empty() || t - lap_t0_ - path_.back().t >= kPathStepS))
        path_.push_back({ t - lap_t0_, p });
    if (follow_ && in_lap_) find_along(p);
    if (norm(p - gates_[0].c) > gates_[0].size / 2 + kMarginM) away_ = true;
    prev_t_ = t;
    prev_ = p;
}

bool Race::best_at(double lt, Vec3* p) const {
    if (best_path_.size() < 2 || lt > best_path_.back().t) return false;
    auto hi = std::upper_bound(best_path_.begin(), best_path_.end(), lt,
                               [](double tt, const Sample& s) { return tt < s.t; });
    if (hi == best_path_.begin()) { *p = hi->p; return true; }
    if (hi == best_path_.end()) { *p = best_path_.back().p; return true; }
    auto lo = hi - 1;
    *p = lerp(lo->p, hi->p, (lt - lo->t) / (hi->t - lo->t));
    return true;
}

bool Race::ghost_at(double t, Vec3* p) const { return in_lap_ && best_at(t - lap_t0_, p); }

bool Race::mate_at(double t, double faster, Mate* m) const {
    if (!in_lap_ || best_path_.size() < 2) return false;
    const double k = 1 + faster, lt = (t - lap_t0_) * k;
    if (!best_at(lt, &m->p)) return false;
    // How it moved, over a third of a second each way (the path has a place every 0.1 s).
    const double h = 0.3, end = best_path_.back().t, at = std::min(std::max(lt, h), end - h);
    Vec3 a, b, c;
    m->v = m->a = Vec3();
    if (end < 2 * h || !best_at(at - h, &a) || !best_at(at, &b) || !best_at(at + h, &c)) return true;
    m->v = (c - a) * (k / (2 * h));
    m->a = (a + c - b * 2) * (k * k / (h * h));
    return true;
}

// The best lap's line may cross itself: looked for a little before and after where the quad was
// on it, and once that is lost, in the ten seconds each way.
void Race::find_along(const Vec3& p) {
    const size_t n = best_path_.size();
    if (n < 2) { along_ = -1; return; }
    const size_t back = along_ >= 0 ? 5 : 100, on = along_ >= 0 ? 30 : 100;
    const size_t from = near_ > back ? near_ - back : 0, to = std::min(n - 1, near_ + on);
    double best = kNearLineM * kNearLineM;
    double found = -1;
    for (size_t i = from; i < to; i++) {
        const Vec3 &a = best_path_[i].p, d = best_path_[i + 1].p - a;
        const double l = dot(d, d), f = l > 1e-9 ? std::min(1.0, std::max(0.0, dot(p - a, d) / l)) : 0;
        const Vec3 o = a + d * f - p;
        const double m = dot(o, o);
        if (m >= best) continue;
        best = m;
        found = best_path_[i].t + (best_path_[i + 1].t - best_path_[i].t) * f;
        near_ = i;
    }
    along_ = found;
}

}  // namespace ar
