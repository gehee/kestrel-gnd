#include "ar/fc_gyro.hpp"

#include <algorithm>
#include <cmath>

namespace ar {

using motion::qconj;
using motion::qexp;
using motion::qlog;
using motion::qmul;
using motion::qnorm;
using motion::qslerp;

namespace {
constexpr double kKeepS = 4.0;
constexpr int kBiasBlock = 40;             // answers: under a second
constexpr double kBiasMaxDps = 5.0;        // a gyro's own offset is less than this
constexpr double kBiasNoiseDps = 0.6;      // still: spread less than this about their mean
}  // namespace

void FcGyro::reset() {
    const uint64_t n = losses_;
    *this = FcGyro();
    losses_ = n;
}

void FcGyro::add(double t, const int16_t gyro[3]) {
    if (!std::isfinite(t)) return;
    t -= kLateS;
    if (!s_.empty() && t <= s_.back().t) {
        if (s_.back().t - t < 0.5) return;    // a repeat, or late
        reset();                              // the clock started over, or the newest was stamped wrong
        losses_++;
    }
    // forward-left-up as sent, to forward-right-down
    const double k = kDeg / kPerDps;
    const Vec3 raw{ gyro[0] * k, -gyro[1] * k, -gyro[2] * k };
    // Still: the mean of a block that hardly varies is the offset.
    sum_ = sum_ + raw;
    sq_ += dot(raw, raw);
    if (++n_ >= kBiasBlock) {
        const Vec3 m = sum_ * (1.0 / n_);
        const double var = std::max(0.0, sq_ / n_ - dot(m, m));
        if (norm(m) < kBiasMaxDps * kDeg && std::sqrt(var) < kBiasNoiseDps * kDeg) bias_ = m;
        sum_ = {};
        sq_ = 0;
        n_ = 0;
    }
    const Vec3 w = raw - bias_;
    Quat q = s_.empty() ? Quat() : s_.back().q;
    if (!s_.empty()) {
        const double dt = t - s_.back().t;
        if (dt > kGapS) {
            losses_++;
        } else {
            const Vec3 m = (s_.back().w + w) * (0.5 * dt);
            const double r[3] = { m.x, m.y, m.z };
            q = qnorm(qmul(q, qexp(r)));
        }
    }
    s_.push_back({ t, q, w, losses_ });
    if (s_.size() > 128 && s_.front().t < t - kKeepS)
        s_.erase(s_.begin(), std::lower_bound(s_.begin(), s_.end(), t - kKeepS, [](const S& a, double x) { return a.t < x; }));
}

bool FcGyro::at(double t, Quat* q) const {
    if (s_.empty() || !(t >= s_.front().t)) return false;
    const S& last = s_.back();
    if (t >= last.t) {
        if (t - last.t > kAheadS) return false;
        const Vec3 m = last.w * (t - last.t);
        const double r[3] = { m.x, m.y, m.z };
        *q = qnorm(qmul(last.q, qexp(r)));
        return true;
    }
    auto hi = std::upper_bound(s_.begin(), s_.end(), t, [](double x, const S& a) { return x < a.t; });
    auto lo = hi - 1;
    if (hi->t - lo->t > kGapS) return false;
    *q = qslerp(lo->q, hi->q, (t - lo->t) / (hi->t - lo->t));
    return true;
}

bool FcGyro::turn(double t1, double t2, Quat* q) const {
    Quat a, b;
    if (!at(t1, &a) || !at(t2, &b)) return false;
    auto losses_at = [&](double t) {
        auto it = std::upper_bound(s_.begin(), s_.end(), t, [](double x, const S& s) { return x < s.t; });
        return (it - 1)->losses;
    };
    if (losses_at(t1) != losses_at(t2)) return false;
    *q = qnorm(qmul(qconj(a), b));
    return true;
}

void CameraFromFc::set_mount(const Quat& m) {
    if (!sane(m)) return;
    Quat was, now;
    const bool have = at(newest(), &was);
    mount_ = m;
    if (have && at(newest(), &now)) start_ = qnorm(qmul(qmul(was, qconj(now)), start_));
}

bool CameraFromFc::at(double t, Quat* q) const {
    Quat b;
    if (!fc_.at(t, &b)) return false;
    *q = qnorm(qmul(start_, qmul(b, mount_)));
    return true;
}

}  // namespace ar
