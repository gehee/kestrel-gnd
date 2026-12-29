#include "ar/vio.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#if defined(__aarch64__)
#include <arm_neon.h>
#endif

#include "ar/fc_gyro.hpp"
#include "ar/solve.hpp"

namespace ar {

namespace {
constexpr double kG = 9.80665;
constexpr int kCellW = 32, kCellH = 27;
constexpr double kMaxGapS = 0.3;       // between two pictures, and between two samples of the gyro
constexpr double kKeepS = 3.0;
constexpr double kGoneS = 20;          // no picture for longer: it could be anywhere
constexpr double kTagGate = 2.0;
constexpr double kTagFarM = 4.0;       // a new marker is placed from no farther than this,
constexpr size_t kTagLooks = 3;        // seen in so many pictures,
constexpr double kTagGoneS = 0.5;      // none farther apart
constexpr double kHoleS = 0.15;        // samples missing for longer: how it turned is not known

inline Vec3 col(const double R[9], int j) { return { R[j], R[3 + j], R[6 + j] }; }
void skew(const Vec3& a, double o[9]) {
    const double m[9] = { 0, -a.z, a.y, a.z, 0, -a.x, -a.y, a.x, 0 };
    std::copy(m, m + 9, o);
}
void mul(const double a[9], const double b[9], double o[9]) {
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) o[i * 3 + j] = a[i * 3] * b[j] + a[i * 3 + 1] * b[3 + j] + a[i * 3 + 2] * b[6 + j];
}
// 95 % of chi-squared with n degrees (Wilson and Hilferty).
double chi95(int n) {
    const double k = 2.0 / (9.0 * n), x = 1 - k + 1.645 * std::sqrt(k);
    return n * x * x * x;
}
}  // namespace

ImuSample imu_sample(double t, const int16_t acc[3], double one, int16_t gx, int16_t gy, int16_t gz) {
    const double g = kG / one, r = kDeg / FcGyro::kPerDps;
    return { t - FcGyro::kLateS, { gx * r, -gy * r, -gz * r }, { acc[0] * g, -acc[1] * g, -acc[2] * g } };
}

namespace {
// The filter's two sums, where four fifths of its time went on the RK3568's Cortex-A55: there a
// value read, added to and written back takes 13 cycles, and one kept in a register while n rows
// are added to it, 2 a row. Each number is the same sum in the same order as a row at a time
// gives (a multiply and add as one step, rounded once: std::fma, the processor's own on arm64).
#if defined(__aarch64__) && !defined(AR_VIO_PLAIN)
// o[0..D) = hs[0] * ps[0][.] + hs[1] * ps[1][.] + ...
inline void rows_sum(const double* hs, const double* const* ps, int n, int D, double* o) {
    int j = 0;
    for (; j + 8 <= D; j += 8) {
        float64x2_t a = vdupq_n_f64(0), b = a, c = a, d = a;
        for (int t = 0; t < n; t++) {
            const float64x2_t h = vdupq_n_f64(hs[t]);
            const double* p = ps[t] + j;
            a = vfmaq_f64(a, h, vld1q_f64(p));
            b = vfmaq_f64(b, h, vld1q_f64(p + 2));
            c = vfmaq_f64(c, h, vld1q_f64(p + 4));
            d = vfmaq_f64(d, h, vld1q_f64(p + 6));
        }
        vst1q_f64(o + j, a);
        vst1q_f64(o + j + 2, b);
        vst1q_f64(o + j + 4, c);
        vst1q_f64(o + j + 6, d);
    }
    for (; j < D; j++) {
        double x = 0;
        for (int t = 0; t < n; t++) x = std::fma(hs[t], ps[t][j], x);
        o[j] = x;
    }
}
// p[0..D) -= xs[0] * rows[0][.], then xs[1] * rows[1][.], ...; the rows `stride` apart.
inline void rows_take(const double* xs, const double* rows, int stride, int m, int D, double* p) {
    int j = 0;
    for (; j + 8 <= D; j += 8) {
        float64x2_t a = vld1q_f64(p + j), b = vld1q_f64(p + j + 2), c = vld1q_f64(p + j + 4), d = vld1q_f64(p + j + 6);
        const double* o = rows + j;
        for (int i = 0; i < m; i++, o += stride) {
            const float64x2_t x = vdupq_n_f64(xs[i]);
            a = vfmsq_f64(a, x, vld1q_f64(o));
            b = vfmsq_f64(b, x, vld1q_f64(o + 2));
            c = vfmsq_f64(c, x, vld1q_f64(o + 4));
            d = vfmsq_f64(d, x, vld1q_f64(o + 6));
        }
        vst1q_f64(p + j, a);
        vst1q_f64(p + j + 2, b);
        vst1q_f64(p + j + 4, c);
        vst1q_f64(p + j + 6, d);
    }
    for (; j < D; j++) {
        double x = p[j];
        for (int i = 0; i < m; i++) x = std::fma(-xs[i], rows[(size_t)i * stride + j], x);
        p[j] = x;
    }
}
#else
inline void rows_sum(const double* hs, const double* const* ps, int n, int D, double* o) {
    std::fill(o, o + D, 0.0);
    for (int t = 0; t < n; t++) {
        const double h = hs[t], *p = ps[t];
        for (int j = 0; j < D; j++) o[j] += h * p[j];
    }
}
inline void rows_take(const double* xs, const double* rows, int stride, int m, int D, double* p) {
    for (int i = 0; i < m; i++) {
        const double x = xs[i], *o = rows + (size_t)i * stride;
        for (int j = 0; j < D; j++) p[j] -= x * o[j];
    }
}
#endif
}  // namespace

VioState vio_carry(VioState s, const std::vector<ImuSample>& imu, double t) {
    if (!s.ok || !(t > s.t)) return s;
    auto it = std::upper_bound(imu.begin(), imu.end(), s.t, [](double x, const ImuSample& a) { return x < a.t; });
    if (it == imu.begin()) return s;
    ImuSample a = *(it - 1);
    double at = s.t;
    while (at < t) {
        const bool more = it != imu.end();
        const ImuSample b = more ? *it : a;
        const double to = more ? std::min(t, b.t) : t, dt = to - at;
        if (dt > kHoleS) { s.ok = false; return s; }
        // each sample holds half way to the next one: the mean of the two over the piece
        const double f = more && b.t > a.t ? ((at + to) * 0.5 - a.t) / (b.t - a.t) : 1;
        const Vec3 w = (lerp(a.w, b.w, f) - s.bg) * dt, f_b = lerp(a.a, b.a, f) - s.ba;
        const double half[3] = { w.x / 2, w.y / 2, w.z / 2 }, whole[3] = { w.x, w.y, w.z };
        Vec3 acc = rotate(motion::qmul(s.q, motion::qexp(half)), f_b);
        acc.z += kG;
        s.p = s.p + s.v * dt + acc * (0.5 * dt * dt);
        s.v = s.v + acc * dt;
        s.q = motion::qnorm(motion::qmul(s.q, motion::qexp(whole)));
        at = to;
        if (more && to >= b.t) { a = b; ++it; }
    }
    s.t = t;
    return s;
}

void Vio::reset() {
    ok_ = have_ = flown_ = false;
    px_ = 0;
    cl_.clear();
    tag_.clear();
    new_.clear();
    imu_.clear();
    for (Track& a : tr_) a = Track();
    t_ = -1e18;
    followed_ = used_ = refused_ = bad_ = astray_ = 0;
    placed_ = false;
    trust_north();
    told_.clear();
    next_.clear();
    marked_ = 0;
    mark_t_ = -1e18;
    day_ = Vec3();
    day_var_[0] = day_var_[1] = -1;
}

// How unsure of everything it is at the beginning.
void Vio::sds(double yaw_sd) {
    std::fill(P_.begin(), P_.end(), 0.0);
    const double sd[6] = { 1.5 * kDeg, 0.02, 0.05, 0.2 * kDeg, 0.25, cfg_.mount_sd_deg * kDeg };
    for (int i = 0; i < kLate; i++) P(i, i) = sd[i / 3] * sd[i / 3];
    P(kMount + 1, kMount + 1) = cfg_.tilt_sd_deg * kDeg * cfg_.tilt_sd_deg * kDeg;
    P(kLate, kLate) = cfg_.late_sd_s * cfg_.late_sd_s;
    P(kWide, kWide) = cfg_.lens_sd * cfg_.lens_sd;
    P(kWind, kWind) = P(kWind + 1, kWind + 1) = cfg_.wind_sd * cfg_.wind_sd;
    P(kDrag, kDrag) = cfg_.drag_sd * cfg_.drag_sd;
    P(2, 2) = yaw_sd * yaw_sd;
    // (standing on it; begun in the air it is taken for as high as the take-off, more or less)
    P(kPlane, kPlane) = yaw_sd < 0.01 ? 0.1 * 0.1 : 4.0 * 4.0;
    P(kPlane + 1, kPlane + 1) = P(kPlane + 2, kPlane + 2) = 0.05 * 0.05;
    gz_ = 0;
    ga_ = gb_ = 0;
    gat_ = p_;
    lost_plane_ = 0;
    turned_ = on_lately_ = off_lately_ = 0;
    on_since_ = 0;
    new_t_ = on_t_ = -1e18;
    trust_ = false;
    spots_.clear();
    again_t_ = -1e18;
}

// How sure of the ground's height it is, from the quad's own: that of both is the barometer's.
double Vio::plane_sd() const {
    const int at[4] = { kPlane, 5, 0, 1 };
    const double c[4] = { 1, -1, -p_.y, p_.x };      // (a place's error turns with the turn's)
    double v = 0;
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) v += c[i] * c[j] * P_[(size_t)at[i] * kMax + at[j]];
    return std::sqrt(std::max(0.0, v));
}

// Found anew: at z under the quad, known by sd from there, and level for all that is known.
void Vio::new_plane(double z, double sd) {
    const int D = dim(), at[3] = { 5, 0, 1 };
    const double c[3] = { 1, p_.y, -p_.x };
    double row[kMax];
    for (int i = 0; i < 3; i++) for (int j = 0; j < D; j++) P(kPlane + i, j) = P(j, kPlane + i) = 0;
    double v = sd * sd;
    for (int j = 0; j < D; j++) { row[j] = 0; for (int i = 0; i < 3; i++) row[j] += c[i] * P(at[i], j); }
    for (int i = 0; i < 3; i++) v += c[i] * row[at[i]];
    for (int j = 0; j < D; j++) P(kPlane, j) = P(j, kPlane) = row[j];
    P(kPlane, kPlane) = v;
    P(kPlane + 1, kPlane + 1) = P(kPlane + 2, kPlane + 2) = 0.05 * 0.05;
    gz_ = z;
    ga_ = gb_ = 0;
    gat_ = p_;
    lost_plane_ = 0;
    on_since_ = 0;
    on_lately_ = off_lately_ = 0;
    new_t_ = t_;
    trust_ = false;
}

// Whether something can be stood on it: enough corners agree, and lately; it is sure of its height and
// its slopes; and the heading is not being put right. Once it can, a little less will do.
void Vio::see_plane(int on, int off, double dt) {
    const double k = std::exp(-dt / 1.0);
    on_lately_ = on_lately_ * k + on;
    off_lately_ = off_lately_ * k + off;
    on_since_ += on;
    if (on) on_t_ = t_;
    const double lean = std::sqrt(std::max(P(kPlane + 1, kPlane + 1), P(kPlane + 2, kPlane + 2)));
    const double share = on_lately_ / std::max(1e-9, on_lately_ + off_lately_);
    const bool now = plane_on() && cfg_.plane == 1 && flown_ && on_since_ >= 40 && t_ - new_t_ > 2 && t_ - on_t_ < 5 &&
                     std::fabs(turned_) < 0.6 * kTurnedDeg * kDeg;
    trust_ = now && plane_sd() < (trust_ ? 0.8 : 0.5) && lean < (trust_ ? 2.5 : 1.8) * kDeg && (on + off == 0 && trust_ ? true : share > (trust_ ? 0.4 : 0.6));
}

// The plane told from where the quad is now, and known less by as far as it came.
void Vio::move_plane() {
    const double dx = p_.x - gat_.x, dy = p_.y - gat_.y, way = std::hypot(dx, dy);
    if (!(way > 0)) return;
    const int D = dim();
    gz_ += ga_ * dx + gb_ * dy;
    for (int j = 0; j < D; j++) P(kPlane, j) += dx * P(kPlane + 1, j) + dy * P(kPlane + 2, j);
    for (int j = 0; j < D; j++) P(j, kPlane) += dx * P(j, kPlane + 1) + dy * P(j, kPlane + 2);
    P(kPlane, kPlane) += cfg_.plane_walk * cfg_.plane_walk * way;
    for (int i = 1; i < 3; i++) {
        P(kPlane + i, kPlane + i) += cfg_.plane_lean * cfg_.plane_lean * way;
        if (P(kPlane + i, kPlane + i) > 0.15 * 0.15) P(kPlane + i, kPlane + i) = 0.15 * 0.15;
    }
    gat_ = p_;
}

// The errors of a place and a speed are counted from the world's zero, and turn with the turn's: with
// the turn's not known by th (its variances) and the others' as they stand here, this makes it so.
void Vio::lever(const double th[3]) {
    double X[9], V[9];
    skew(p_, X);
    skew(v_, V);
    const double* A[2] = { X, V };
    for (int m = 0; m < 2; m++)
        for (int i = 0; i < 3; i++)
            for (int k = 0; k < 3; k++) {
                const int o = 3 + 3 * m;
                P(o + i, k) = P(k, o + i) = A[m][i * 3 + k] * th[k];
                for (int n = 0; n < 2; n++)
                    for (int j = 0; j < 3; j++) P(o + i, 3 + 3 * n + j) += A[m][i * 3 + k] * th[k] * A[n][j * 3 + k];
            }
}

// All of the world turned about where it is now, and moved, by as much as this: as one.
void Vio::unsure(double yaw_sd, double sd) {
    const int D = dim();
    double g[4][kMax] = {};
    auto one = [&](int th, int p) {
        g[0][th + 2] = yaw_sd;
        const Vec3 l = cross(p_, Vec3{ 0, 0, yaw_sd });    // (dp = -(z x p_): the place now stays)
        g[0][p] = l.x; g[0][p + 1] = l.y; g[0][p + 2] = l.z;
        for (int i = 0; i < 3; i++) g[1 + i][p + i] = sd;
    };
    one(0, 3);
    // (the ground with it: under the quad as it is, and its slopes turned)
    g[0][kPlane + 1] = -gb_ * yaw_sd; g[0][kPlane + 2] = ga_ * yaw_sd;
    g[1][kPlane] = -ga_ * sd; g[2][kPlane] = -gb_ * sd; g[3][kPlane] = sd;
    for (int k = 0; k < (int)cl_.size(); k++) one(base() + 6 * k, base() + 6 * k + 3);
    for (const auto& a : g)
        for (int i = 0; i < D; i++) if (a[i] != 0) for (int j = 0; j < D; j++) P(i, j) += a[i] * a[j];
}

bool Vio::begin(double t, const Quat& q, const Vec3& p, const Vec3& v, bool north) {
    if (imu_.empty() || imu_.front().t > t || imu_.back().t < t - 0.1) return false;
    lose();
    // How it sits, how late and wide it is, are kept from before, if there was one.
    if (!flown_) { mount_ = given_; late_ = wide_ = drag_ = 0; bg_ = ba_ = Vec3(); }
    wind_ = Vec3();
    motion::qmat(motion::qnorm(motion::qmul(q, motion::qconj(mount_))), R_);
    p_ = p;
    v_ = v;
    sds(8 * kDeg);
    P(0, 0) = P(1, 1) = 3 * kDeg * 3 * kDeg;
    for (int i = 0; i < 3; i++) { P(3 + i, 3 + i) = 1.5 * 1.5; P(6 + i, 6 + i) = 1; P(9 + i, 9 + i) = 1 * kDeg * kDeg; }
    if (!north) P(6, 6) = P(7, 7) = std::max(1.0, v.x * v.x + v.y * v.y);   // (which way it flies, as it is turned, is not known then)
    const double th[3] = { P(0, 0), P(1, 1), P(2, 2) };
    lever(th);
    t_ = t;
    ok_ = flown_ = placed_ = true;
    if (north) trust_north(); else doubt_north();
    have_ = false;
    bad_ = astray_ = 0;
    fix_t_ = t;
    return true;
}

void Vio::place(double yaw, const Vec3& off, double yaw_sd, double sd) {
    while (!tag_.empty()) drop_tag((int)tag_.size() - 1);   // (they are for a quad without a GPS)
    const double c = std::cos(yaw), s = std::sin(yaw), Z[9] = { c, -s, 0, s, c, 0, 0, 0, 1 };
    auto turn = [&](Vec3& a) { a = mat_mul(Z, a); };
    double R[9];
    mul(Z, R_, R);
    std::copy(R, R + 9, R_);
    turn(p_); p_ = p_ + off;
    turn(v_);
    turn(wind_);
    turn(stood_); stood_ = stood_ + off;
    gz_ += off.z;
    turn(gat_); gat_ = gat_ + off;
    { const double x = c * ga_ - s * gb_, y = s * ga_ + c * gb_; ga_ = x; gb_ = y; }
    for (Clone& k : cl_) {
        mul(Z, k.R, R);
        std::copy(R, R + 9, k.R);
        turn(k.p); k.p = k.p + off;
    }
    // The errors are the world's axes': turned too, but for the offsets and what is of the quad. And as
    // the errors of a place are counted from the world's zero, which has moved, by the turn's share.
    const int D = dim();
    double X[9];
    skew(off, X);
    std::vector<int> of;     // where a turn's three begin, or a speed's, or a wind's two
    auto rows = [&](auto at) {
        auto spin = [&](int o, int n) {
            for (int j = 0; j < D; j++) {
                const double a = at(o, j), b = at(o + 1, j);
                at(o, j) = c * a - s * b;
                at(o + 1, j) = s * a + c * b;
            }
            (void)n;
        };
        auto lean = [&](int th, int p) {      // dp += off x th
            for (int j = 0; j < D; j++)
                for (int i = 0; i < 3; i++) at(p + i, j) += X[i * 3] * at(th, j) + X[i * 3 + 1] * at(th + 1, j) + X[i * 3 + 2] * at(th + 2, j);
        };
        for (int o : { 0, 3, 6, (int)kWind, kPlane + 1 }) spin(o, 2);
        lean(0, 3);
        for (int k = 0; k < (int)cl_.size(); k++) {
            const int o = base() + 6 * k;
            spin(o, 2);
            spin(o + 3, 2);
            lean(o, o + 3);
        }
    };
    rows([&](int i, int j) -> double& { return P(i, j); });
    rows([&](int i, int j) -> double& { return P(j, i); });
    unsure(yaw_sd, sd);
    off_ += yaw / kDeg;
    placed_ = true;
    astray_ = 0;
    fix_t_ = t_;
}

void Vio::told(const Told& x) {
    if (!std::isfinite(x.t + x.noise) || !finite(x.p) || !finite(x.v)) return;
    if (told_.size() > 60) told_.erase(told_.begin());
    told_.push_back(x);
}

// Each fix and height between the two pictures about it: the place of the one and the other, by how
// near it is to each, and the way between them.
void Vio::use_told() {
    if (cl_.size() < 2) return;
    const double newest = cl_.back().t + late_;
    size_t kept = 0;
    for (size_t n = 0; n < told_.size(); n++) {
        Told x = told_[n];
        if (x.t > newest) { told_[kept++] = x; continue; }
        int j = (int)cl_.size() - 1;
        while (j > 0 && cl_[j - 1].t + late_ > x.t) j--;
        if (j == 0 || !placed_) continue;
        const int i = j - 1;
        const Clone &a = cl_[i], &b = cl_[j];
        const double dt = b.t - a.t, f = (x.t - a.t - late_) / dt;
        if (dt > 0.5 && norm(b.p - a.p) > 1.0) continue;
        double H[4 * kMax] = {}, r[4], dx[kMax] = {};
        auto row = [&](int m, int axis, double wa, double wb, double over) {   // wa of a's place, wb of b's
            const int o[2] = { base() + 6 * i, base() + 6 * j };
            const Clone* c[2] = { &a, &b };
            const double w[2] = { wa, wb };
            for (int k = 0; k < 2; k++) {
                const Vec3 e{ axis == 0 ? 1.0 : 0, axis == 1 ? 1.0 : 0, axis == 2 ? 1.0 : 0 };
                const Vec3 th = cross(c[k]->p, e);      // e . (th x p) = th . (p x e)
                double* h = H + m * kMax + o[k];
                h[0] = th.x * w[k] / over; h[1] = th.y * w[k] / over; h[2] = th.z * w[k] / over;
                h[3 + axis] = w[k] / over;
            }
        };
        const Vec3 at = a.p * (1 - f) + b.p * f;
        // A marker in view: it knows how far off this one is.
        if (x.t - mark_t_ < 0.3) {
            double& var = day_var_[x.height];
            if (var < 0) var = day_m_ * day_m_;
            const double seen = std::min(0.2, std::max(1e-3, x.t - day_t_[x.height]));   // this look's share of a pass
            const double gain = var / (var + cfg_.swing_m * cfg_.swing_m * cfg_.swing_s / seen);
            const Vec3 off = at - x.p - day_;
            if (x.height) day_.z += gain * off.z;
            else { day_.x += gain * off.x; day_.y += gain * off.y; }
            var *= 1 - gain;
        }
        day_t_[x.height] = x.t;
        x.p = x.p + day_;
        if (x.height) {
            const double sd = plane_on() ? cfg_.plane_baro_m : cfg_.baro_m;
            row(0, 2, 1 - f, f, sd);
            r[0] = (x.p.z - at.z) / sd;
            if (fuse(1, H, r, 1.0, 0, dx)) apply(dx);
            continue;
        }
        fix_t_ = std::max(fix_t_, x.t);
        const Vec3 go = (b.p - a.p) * (1 / dt);
        if (!north_) {
            // How fast it goes is the same whichever way north is: that keeps its distances right meanwhile.
            const double is = std::hypot(go.x, go.y), told = std::hypot(x.v.x, x.v.y), sd = cfg_.gps_ms * x.noise;
            if (is > 1 && told > 1) {
                row(0, 0, -1 / dt, 1 / dt, sd);
                row(1, 1, -1 / dt, 1 / dt, sd);
                for (int k = 0; k < kMax; k++) H[k] = (H[k] * go.x + H[kMax + k] * go.y) / is;
                r[0] = (told - is) / sd;
                if (fuse(1, H, r, 1.0, 0, dx)) apply(dx);
            }
            find_north(x, a.p * (1 - f) + b.p * f, (b.p - a.p) * (1 / dt));
            continue;
        }
        const double off = std::hypot(x.p.x - at.x, x.p.y - at.y);
        astray_ = off > 10 * x.noise ? astray_ + 1 : 0;
        const double sp = cfg_.gps_m * x.noise, sv = cfg_.gps_ms * x.noise;
        row(0, 0, 1 - f, f, sp);
        row(1, 1, 1 - f, f, sp);
        row(2, 0, -1 / dt, 1 / dt, sv);
        row(3, 1, -1 / dt, 1 / dt, sv);
        r[0] = (x.p.x - at.x) / sp;
        r[1] = (x.p.y - at.y) / sp;
        r[2] = (x.v.x - go.x) / sv;
        r[3] = (x.v.y - go.y) / sv;
        if (fuse(4, H, r, 1.0, 0, dx)) apply(dx);
    }
    told_.resize(kept);
}

// The way flown, as the picture and the samples have it (at, go: place and speed at a fix), laid on the fixes'.
void Vio::find_north(const Told& x, const Vec3& at, const Vec3& go) {
    if (!way_.empty() && x.t <= way_.back().t) return;
    if (!flown_) { way_.clear(); return; }
    // A receiver is off for seconds on end: a place counts once in swing_s, a speed once a second.
    const double dt = way_.empty() ? 0.1 : std::min(0.5, x.t - way_.back().t);
    const double sp = std::max(0.5, x.noise) * cfg_.gps_m, sv = std::max(0.5, x.noise) * cfg_.gps_ms;
    way_.push_back({ x.t, dt / cfg_.swing_s / (sp * sp), dt / (sv * sv), at, x.p, go, x.v });
    size_t old = 0;
    while (way_[old].t < x.t - kWayS) old++;
    way_.erase(way_.begin(), way_.begin() + old);
    double w = 0, ux = 0, uy = 0, gx = 0, gy = 0;
    for (const Way& a : way_) { w += a.wp; ux += a.wp * a.u.x; uy += a.wp * a.u.y; gx += a.wp * a.g.x; gy += a.wp * a.g.y; }
    ux /= w; uy /= w; gx /= w; gy /= w;
    double c = 0, s = 0, uu = 0, gg = 0;
    auto pair = [&](double k, double ax, double ay, double bx, double by) {
        c += k * (ax * bx + ay * by);
        s += k * (ax * by - ay * bx);
        uu += k * (ax * ax + ay * ay);
        gg += k * (bx * bx + by * by);
    };
    for (const Way& a : way_) {
        pair(a.wp, a.u.x - ux, a.u.y - uy, a.g.x - gx, a.g.y - gy);
        pair(a.wv, a.uv.x, a.uv.y, a.gv.x, a.gv.y);
    }
    const double both = std::hypot(c, s), sd = 1 / std::sqrt(std::max(both, 1e-9)), like = both / std::sqrt(std::max(uu * gg, 1e-12)), ratio = std::sqrt(gg / std::max(uu, 1e-12));
    if (way_.size() < 8 || sd > kNorthDeg * kDeg) return;
    if (like < 0.9 || ratio < 0.6 || ratio > 1.6) {
        // Two ways that do not lie on each other, and long ones: its own is no good. Begun from the fixes' (VioFlight).
        if (sd < 0.3 * kNorthDeg * kDeg && x.t - way_.front().t > 0.8 * kWayS) astray_ = 10;
        return;
    }
    const double yaw = std::atan2(s, c), cy = std::cos(yaw), sy = std::sin(yaw);
    // Where it is by the newest of them.
    double n = 0, ox = 0, oy = 0;
    for (const Way& a : way_) {
        if (a.t < x.t - 3) continue;
        n++;
        ox += a.g.x - (cy * a.u.x - sy * a.u.y);
        oy += a.g.y - (sy * a.u.x + cy * a.u.y);
    }
    place(yaw, { ox / n, oy / n, 0 }, std::max(3 * kDeg, sd), sp);
    trust_north();
}

// The corners of something whose place is known, in the newest picture.
void Vio::use_known(double t) {
    if (next_.empty() || !placed_ || !north_ || next_.size() > 16) return;
    // The first of it for a while: by now the place is a day's GPS off, and its swing.
    if (t - mark_t_ > 1.0) unsure(0, std::hypot(marked_ ? 0.5 : day_m_, cfg_.swing_m));
    const int k = (int)cl_.size() - 1, D = dim();
    const Clone& c = cl_[k];
    double H[32 * kMax], r[32], dx[kMax] = {};
    int m = 0;
    for (const Known& a : next_) {
        const Vec3 y = a.x - c.p, z = mat_mul(c.R, a.ray);
        const double dist = norm(y);
        if (dist < 0.3) return;
        const Vec3 h = y * (1 / dist), s = std::fabs(z.z) < 0.9 ? Vec3{ 0, 0, 1 } : Vec3{ 1, 0, 0 };
        const double sig = std::hypot(0.7 / lens_.f, a.sd / dist);
        Vec3 e1 = cross(z, s);
        e1 = e1 * (1 / norm(e1));
        for (const Vec3& e : { e1, cross(z, e1) }) {   // (as in use(), the point itself known)
            double* o = H + m * kMax;
            std::fill(o, o + D, 0.0);
            const Vec3 g = (e - h * dot(e, h)) * (1 / dist / sig), th = cross(g, a.x);
            r[m] = (dot(e, z) - dot(e, h)) / sig;
            double* q = o + base() + 6 * k;
            q[0] = th.x; q[1] = th.y; q[2] = th.z;
            q[3] = -g.x; q[4] = -g.y; q[5] = -g.z;
            m++;
        }
    }
    if (!fuse(m, H, r, 1.0, cfg_.gate * chi95(m), dx)) return;
    apply(dx);
    mark_t_ = t;
    marked_++;
}

// Printed markers in the room, each by its four corners.
void Vio::use_tags(double t) {
    const std::vector<Sighting> now = std::move(sights_);
    sights_.clear();
    if (now.empty() || cl_.empty()) return;
    int old = 0, fit = 0;
    for (const Sighting& s : now) {
        auto of = std::find_if(tag_.begin(), tag_.end(), [&](const TagAt& a) { return a.id == s.id; });
        if (of == tag_.end()) continue;
        old++;
        if (see_tag(s, kTagGate * chi95(8))) { fit++; of->t = t; }
    }
    if (fit) { untagged_ = 0; tagged_++; }
    // One that does not fit may be read wrong. Picture after picture of it, and the place has wandered farther
    // than it was thought to: that gives way then, and the markers stay.
    else if (old && ++untagged_ >= 3) {
        unsure(10 * kDeg, 0.7);
        for (int i = 0; i < 3; i++) P(6 + i, 6 + i) += 1.0;
        for (const Sighting& s : now) see_tag(s, 0);
        retagged_++;
        untagged_ = 0;
    }
    // New ones: placed once seen for a moment, from the pictures' own places.
    for (const Sighting& s : now) {
        if (std::any_of(tag_.begin(), tag_.end(), [&](const TagAt& a) { return a.id == s.id; }) || marker_angle(s) < tag_m_ / kTagFarM) continue;
        auto of = std::find_if(new_.begin(), new_.end(), [&](const std::vector<SeenFrom>& a) { return a.back().s.id == s.id; });
        if (of == new_.end()) { new_.push_back({}); of = new_.end() - 1; }
        else if (s.t - of->back().s.t > kTagGoneS || s.t <= of->back().s.t) of->clear();
        of->push_back({ from_matrix(cl_.back().R), cl_.back().p, s });
        Marker m;
        if (of->size() < kTagLooks) continue;
        if (!place_marker(*of, tag_m_, &m)) { of->erase(of->begin()); continue; }
        new_.erase(of);
        new_tag(m);
        see_tag(s, 0);
    }
}

// One whose place is among what is worked out. bound: as fuse()'s.
bool Vio::see_tag(const Sighting& s, double bound) {
    size_t n = 0;
    while (n < tag_.size() && tag_[n].id != s.id) n++;
    if (n == tag_.size()) return false;
    const TagAt& a = tag_[n];
    const Clone& c = cl_.back();
    const int D = dim(), of = kCore + 6 * (int)n, me = base() + 6 * ((int)cl_.size() - 1);
    double H[8 * kMax], r[8], dx[kMax] = {};
    for (int i = 0, m = 0; i < 4; i++) {
        const double l = a.size / 2;
        const Vec3 x = a.c + mat_mul(a.R, { i == 1 || i == 2 ? l : -l, i >= 2 ? l : -l, 0 }), y = x - c.p, z = mat_mul(c.R, s.ray[i]);
        const double dist = norm(y);
        if (dist < 0.2 || dot(y, z) < 0) return false;
        const Vec3 h = y * (1 / dist), up = std::fabs(z.z) < 0.9 ? Vec3{ 0, 0, 1 } : Vec3{ 1, 0, 0 };
        const double sig = std::hypot(cfg_.tag_px / lens_.f, 0.005 / dist);     // (paper is not quite flat)
        Vec3 e1 = cross(z, up);
        e1 = e1 * (1 / norm(e1));
        for (const Vec3& e : { e1, cross(z, e1) }) {
            double* o = H + m * kMax;
            std::fill(o, o + D, 0.0);
            const Vec3 g = (e - h * dot(e, h)) * (1 / dist / sig), th = cross(g, x);
            r[m++] = (dot(e, z) - dot(e, h)) / sig;
            // The camera's turn and move, and the marker's the other way: all of the world moved as one is not seen.
            const double w[6] = { th.x, th.y, th.z, -g.x, -g.y, -g.z };
            for (int k = 0; k < 6; k++) { o[me + k] = w[k]; o[of + k] = -w[k]; }
        }
    }
    if (!fuse(8, H, r, 1.0, bound, dx)) return false;
    apply(dx);
    return true;
}

// Taken in, as unsure as the picture it is seen in, and more by how it was seen from there.
void Vio::new_tag(const Marker& m) {
    if ((int)tag_.size() == kTags) {
        int last = 0;
        for (int i = 1; i < kTags; i++) if (tag_[i].t < tag_[last].t) last = i;
        drop_tag(last);
    }
    const int D = dim(), a = base(), from = a + 6 * ((int)cl_.size() - 1);
    // Six more among the rows and columns, before the pictures'; and in them the newest picture's.
    for (int i = D - 1; i >= a; i--) std::memmove(&P(i + 6, 0), &P(i, 0), (size_t)D * sizeof(double));
    for (int i = 0; i < D + 6; i++) if (i < a || i >= a + 6) std::memmove(&P(i, a + 6), &P(i, a), (size_t)(D - a) * sizeof(double));
    for (int i = 0; i < 6; i++) {
        for (int j = 0; j < D + 6; j++) if (j < a || j >= a + 6) P(a + i, j) = P(from + 6 + i, j);
        for (int j = 0; j < 6; j++) P(a + i, a + j) = P(from + 6 + i, from + 6 + j);
    }
    for (int j = 0; j < D + 6; j++) if (j < a || j >= a + 6) for (int i = 0; i < 6; i++) P(j, a + i) = P(a + i, j);
    TagAt t;
    t.id = m.id;
    t.size = m.size;
    motion::qmat(m.q, t.R);
    t.c = m.c;
    t.t = cl_.back().t;
    tag_.push_back(t);
    const double sd = 0.05 + 0.08 * norm(m.c - cl_.back().p), lean = 15 * kDeg;
    for (int k = 0; k < 3; k++) {
        // turned about its middle: which moves it about the world's zero
        const Vec3 e{ k == 0 ? lean : 0, k == 1 ? lean : 0, k == 2 ? lean : 0 }, l = cross(m.c, e);
        const double g[6] = { e.x, e.y, e.z, l.x, l.y, l.z };
        for (int i = 0; i < 6; i++) for (int j = 0; j < 6; j++) P(a + i, a + j) += g[i] * g[j];
        P(a + 3 + k, a + 3 + k) += sd * sd;
    }
}

void Vio::drop_tag(int i) {
    const int D = dim(), a = kCore + 6 * i;
    for (int k = 0; k < D; k++) std::memmove(&P(k, a), &P(k, a + 6), (size_t)(D - a - 6) * sizeof(double));
    for (int k = a; k + 6 < D; k++) std::memcpy(&P(k, 0), &P(k + 6, 0), (size_t)D * sizeof(double));
    tag_.erase(tag_.begin() + i);
}

void Vio::imu(const ImuSample& s) {
    if (!std::isfinite(s.t) || !finite(s.w) || !finite(s.a)) return;
    if (!imu_.empty() && s.t <= imu_.back().t) {
        if (imu_.back().t - s.t < 0.5) return;
        reset();                       // another clock
    }
    imu_.push_back(s);
    if (imu_.size() > 400 && imu_.front().t < s.t - kKeepS)
        imu_.erase(imu_.begin(), std::lower_bound(imu_.begin(), imu_.end(), s.t - kKeepS, [](const ImuSample& a, double x) { return a.t < x; }));
}

void Vio::attitude(double t, double roll, double pitch, double heading) {
    if (!std::isfinite(t + roll + pitch + heading)) return;
    lv_t_ = t;
    lv_r_ = roll;
    lv_p_ = pitch;
    lv_h_ = heading;
}

bool Vio::start(double t) {
    // The last second and a half, still all through.
    Vec3 a, w;
    int n = 0;
    for (const ImuSample& s : imu_) if (s.t > t - 1.5 && s.t <= t + 0.1) { a = a + s.a; w = w + s.w; n++; }
    if (n < 30 || imu_.front().t > t - 1.45) return false;
    a = a * (1.0 / n);
    w = w * (1.0 / n);
    double va = 0, vw = 0;
    for (const ImuSample& s : imu_) if (s.t > t - 1.5 && s.t <= t + 0.1) { va += dot(s.a - a, s.a - a); vw += dot(s.w - w, s.w - w); }
    if (std::sqrt(va / n) > 0.6 || std::sqrt(vw / n) > 3 * kDeg || norm(w) > 5 * kDeg || std::fabs(norm(a) - kG) > 1.0) return false;
    // Level from what it reads (up is where it pushes), the nose ahead.
    const double roll = std::atan2(-a.y, -a.z), pitch = std::atan2(a.x, std::hypot(a.y, a.z));
    motion::qmat(from_euler(roll / kDeg, pitch / kDeg, 0), R_);
    p_ = { 0, 0, -0.1 };
    v_ = {};
    bg_ = w;
    ba_ = a * (1 - kG / norm(a));
    cl_.clear();
    tag_.clear();
    new_.clear();
    for (Track& k : tr_) k.n = 0;
    sds(1e-4);                         // (the heading is the start's own)
    mount_ = given_;
    late_ = wide_ = drag_ = 0;
    wind_ = {};
    stood_ = p_;
    placed_ = false;
    trust_north();
    told_.clear();
    off_ = 0;
    astray_ = 0;
    t_ = t;
    ok_ = true;
    flown_ = false;
    bad_ = 0;
    return true;
}

void Vio::step_imu(const ImuSample& a, const ImuSample& b, double dt) {
    const Vec3 w = lerp(a.w, b.w, 0.5) - bg_, f = lerp(a.a, b.a, 0.5) - ba_;
    const double half[3] = { w.x * dt / 2, w.y * dt / 2, w.z * dt / 2 }, whole[3] = { w.x * dt, w.y * dt, w.z * dt };
    double m[9], Rm[9], Rn[9];
    motion::qmat(motion::qexp(half), m);
    mul(R_, m, Rm);
    motion::qmat(motion::qexp(whole), m);
    mul(R_, m, Rn);
    Vec3 acc = mat_mul(Rm, f);
    acc.z += kG;
    // The errors: turn and speed and place in the world's axes, turned with the turn's error.
    double Vx[9], Px[9], A[9], B[9];
    skew(v_, Vx);
    skew(p_, Px);
    mul(Vx, Rm, A);
    mul(Px, Rm, B);
    const int D = dim();
    // F = 1 + dt * [ ... ]: applied to the rows, then the columns.
    auto step_rows = [&](double* X, int stride, int n) {   // X: rows of the core, n wide
        for (int j = 0; j < n; j++) {
            double* x = X + j;
            const double th0 = x[0], th1 = x[stride], v0 = x[6 * stride], v1 = x[7 * stride], v2 = x[8 * stride];
            const double g[3] = { x[9 * stride], x[10 * stride], x[11 * stride] }, c[3] = { x[12 * stride], x[13 * stride], x[14 * stride] };
            const double gv[3] = { -kG * th1, kG * th0, 0 };        // gravity x turn
            const double v[3] = { v0, v1, v2 };
            for (int i = 0; i < 3; i++) {
                const double rg = Rm[i * 3] * g[0] + Rm[i * 3 + 1] * g[1] + Rm[i * 3 + 2] * g[2];
                const double ra = Rm[i * 3] * c[0] + Rm[i * 3 + 1] * c[1] + Rm[i * 3 + 2] * c[2];
                const double ag = A[i * 3] * g[0] + A[i * 3 + 1] * g[1] + A[i * 3 + 2] * g[2];
                const double bg = B[i * 3] * g[0] + B[i * 3 + 1] * g[1] + B[i * 3 + 2] * g[2];
                const double dv = gv[i] - ra - ag;
                x[i * stride] -= rg * dt;
                x[(3 + i) * stride] += (v[i] - bg) * dt + 0.5 * dv * dt * dt;
                x[(6 + i) * stride] += dv * dt;
            }
        }
    };
    step_rows(P_.data(), kMax, D);
    for (int i = 0; i < D; i++)        // (the same on the other side)
        for (int j = 0; j < kMount; j++) work_[j * kMax + i] = P(i, j);
    step_rows(work_.data(), kMax, D);
    for (int i = 0; i < D; i++)
        for (int j = 0; j < kMount; j++) P(i, j) = work_[j * kMax + i];
    // The noise: the gyro's turns the errors of speed and place with it.
    const double sg = cfg_.gyro_dps * kDeg, sa = std::hypot(cfg_.acc, cfg_.acc_scale * norm(f));
    const double qg = sg * sg * dt, qa = sa * sa * dt;
    double G[9][3];
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) { G[i][j] = Rm[i * 3 + j]; G[3 + i][j] = B[i * 3 + j]; G[6 + i][j] = A[i * 3 + j]; }
    for (int i = 0; i < 9; i++) for (int j = 0; j < 9; j++) P(i, j) += qg * (G[i][0] * G[j][0] + G[i][1] * G[j][1] + G[i][2] * G[j][2]);
    for (int i = 0; i < 3; i++) {
        P(6 + i, 6 + i) += qa;
        P(9 + i, 9 + i) += cfg_.gyro_walk_dps * kDeg * cfg_.gyro_walk_dps * kDeg * dt;
        P(12 + i, 12 + i) += cfg_.acc_walk * cfg_.acc_walk * dt;
    }
    for (int i = 0; i < 2; i++) P(kWind + i, kWind + i) += cfg_.wind_walk * cfg_.wind_walk * dt;
    p_ = p_ + v_ * dt + acc * (0.5 * dt * dt);
    v_ = v_ + acc * dt;
    std::copy(Rn, Rn + 9, R_);
}

void Vio::propagate(double t) {
    work_.resize((size_t)kMax * kMax);
    auto it = std::upper_bound(imu_.begin(), imu_.end(), t_, [](double x, const ImuSample& a) { return x < a.t; });
    if (it == imu_.begin()) { ok_ = false; return; }
    ImuSample a = *(it - 1);
    auto between = [](const ImuSample& x, const ImuSample& y, double at) {
        if (y.t <= x.t) return x;
        const double f = std::min(1.0, std::max(0.0, (at - x.t) / (y.t - x.t)));
        return ImuSample{ at, lerp(x.w, y.w, f), lerp(x.a, y.a, f) };
    };
    while (t_ < t) {
        const bool more = it != imu_.end();
        const ImuSample b = more ? *it : a;
        const double to = more ? std::min(t, b.t) : t;
        if (to - t_ > kMaxGapS) { ok_ = false; return; }
        if (to > t_) step_imu(more ? between(a, b, t_) : a, more ? between(a, b, to) : a, to - t_);
        t_ = to;
        if (more && to >= b.t) { a = b; ++it; }
    }
}

// How it turns now, the airframe's axes.
Vec3 Vio::turning() const {
    if (imu_.empty()) return {};
    auto it = std::upper_bound(imu_.begin(), imu_.end(), t_, [](double x, const ImuSample& a) { return x < a.t; });
    if (it == imu_.begin() || it == imu_.end()) return (it == imu_.begin() ? *it : imu_.back()).w - bg_;
    const ImuSample &a = *(it - 1), &b = *it;
    return lerp(a.w, b.w, (t_ - a.t) / (b.t - a.t)) - bg_;
}

// The camera now, kept (it sits at the airframe's middle).
void Vio::clone(double t) {
    const int D = dim(), k = (int)cl_.size();
    Clone c;
    c.t = t;
    double M[9];
    motion::qmat(mount_, M);
    mul(R_, M, c.R);
    c.p = p_;
    cl_.push_back(c);
    // Its errors: the airframe's, and what is not known of how it sits and when it looks.
    const Vec3 w = mat_mul(R_, turning());
    double J[6][kMount + 4] = {}, X[9], B[9];
    skew(p_, X);
    mul(X, R_, B);
    const Vec3 pw = v_ + cross(p_, w);
    const double ww[3] = { w.x, w.y, w.z }, pp[3] = { pw.x, pw.y, pw.z };
    for (int i = 0; i < 3; i++) {
        J[i][i] = J[3 + i][3 + i] = 1;
        for (int j = 0; j < 3; j++) { J[i][kMount + j] = R_[i * 3 + j]; J[3 + i][kMount + j] = B[i * 3 + j]; }
        J[i][kLate] = ww[i];
        J[3 + i][kLate] = pp[i];
    }
    const int o = base() + 6 * k;
    for (int i = 0; i < 6; i++)
        for (int j = 0; j < D; j++) {
            double x = P(i, j);
            for (int c = kMount; c < kMount + 4; c++) x += J[i][c] * P(c, j);
            P(o + i, j) = P(j, o + i) = x;
        }
    for (int i = 0; i < 6; i++)
        for (int j = 0; j < 6; j++) {
            double x = P(o + i, j);
            for (int c = kMount; c < kMount + 4; c++) x += P(o + i, c) * J[j][c];
            P(o + i, o + j) = x;
        }
}

void Vio::drop_clone(int k) {
    const int D = dim(), a = base() + 6 * k;
    for (int i = 0; i < D; i++) std::memmove(&P(i, a), &P(i, a + 6), (size_t)(D - a - 6) * sizeof(double));
    for (int i = a; i + 6 < D; i++) std::memcpy(&P(i, 0), &P(i + 6, 0), (size_t)D * sizeof(double));
    cl_.erase(cl_.begin() + k);
    for (Track& x : tr_) {
        int n = 0;
        for (int i = 0; i < x.n; i++) {
            if (x.at[i] == k) continue;
            x.at[n] = (int8_t)(x.at[i] - (x.at[i] > k));
            x.ray[n] = x.ray[i];
            n++;
        }
        x.n = n;
    }
}

// Where the point is that a corner is of, from the pictures it was seen in.
bool Vio::triangulate(const Track& a, Vec3* out) const {
    // The rays' nearest point, then a few steps on what is seen.
    double A[9] = {}, b[3] = {};
    for (int i = 0; i < a.n; i++) {
        const Clone& c = cl_[a.at[i]];
        const Vec3 d = mat_mul(c.R, a.ray[i]);
        const double dd[3] = { d.x, d.y, d.z }, p[3] = { c.p.x, c.p.y, c.p.z };
        for (int r = 0; r < 3; r++)
            for (int s = 0; s < 3; s++) {
                const double m = (r == s) - dd[r] * dd[s];
                A[r * 3 + s] += m;
                b[r] += m * p[s];
            }
    }
    double A0[9];
    std::copy(A, A + 9, A0);
    for (int i = 0; i < 3; i++) A[i * 4] += 1e-9;
    if (!solve_sym(A, b, 3)) return false;
    Vec3 x{ b[0], b[1], b[2] };
    const Clone& last = cl_[a.at[a.n - 1]];
    const Vec3 z = mat_mul(last.R, a.ray[a.n - 1]);
    if (dot(x - last.p, z) < 0.2) x = last.p + z * 50;   // (behind it: far, then)
    for (int it = 0; it < 6; it++) {
        double H[9] = {}, g[3] = {};
        for (int i = 0; i < a.n; i++) {
            const Clone& c = cl_[a.at[i]];
            const Vec3 y = x - c.p, zi = mat_mul(c.R, a.ray[i]);
            const double dist = norm(y);
            if (dist < 0.1) return false;
            const Vec3 h = y * (1 / dist), e = h - zi;
            const double hh[3] = { h.x, h.y, h.z }, ee[3] = { e.x, e.y, e.z };
            for (int r = 0; r < 3; r++)
                for (int s = 0; s < 3; s++) {
                    const double m = ((r == s) - hh[r] * hh[s]) / dist;
                    H[r * 3 + s] += m / dist;
                    g[r] -= m * ee[s];
                }
        }
        for (int i = 0; i < 3; i++) H[i * 4] += 1e-10;
        if (!solve_sym(H, g, 3)) return false;
        Vec3 d{ g[0], g[1], g[2] };
        const double far = 0.5 * norm(x - last.p), l = norm(d);
        if (l > far) d = d * (far / l);
        x = x + d;
        if (l < 1e-3) break;
    }
    const double dist = norm(x - last.p);
    if (!finite(x) || dist < 0.3 || dist > 2000 || dot(x - last.p, z) < 0) return false;
    *out = x;
    return true;
}

// H (m rows, dim() wide), r and the noise's variance: into the state's error dx and P.
bool Vio::fuse(int m, double* H, double* r, double var, double bound, double* dx) {
    const int D = dim();
    hp_.resize((size_t)m * kMax);
    std::vector<double>& S = work_;
    S.resize((size_t)kMax * kMax);
    // which columns H has at all
    int cols[kMax], nc = 0;
    for (int j = 0; j < D; j++) {
        bool any = false;
        for (int i = 0; i < m && !any; i++) any = H[i * kMax + j] != 0;
        if (any) cols[nc++] = j;
    }
    for (int i = 0; i < m; i++) {
        double* o = &hp_[(size_t)i * kMax];
        double hs[kMax];
        const double* ps[kMax];
        int n = 0;
        for (int c = 0; c < nc; c++) {
            const double h = H[i * kMax + cols[c]];
            if (h != 0) { hs[n] = h; ps[n++] = &P(cols[c], 0); }
        }
        rows_sum(hs, ps, n, D, o);
        for (int c = 0; c < nc; c++) r[i] -= H[i * kMax + cols[c]] * dx[cols[c]];
    }
    for (int i = 0; i < m; i++)
        for (int k = 0; k <= i; k++) {
            double s = i == k ? var : 0;
            for (int c = 0; c < nc; c++) s += hp_[(size_t)i * kMax + cols[c]] * H[k * kMax + cols[c]];
            S[i * m + k] = s;
        }
    // S = L L'; then L^-1 of r and of HP: P loses their product.
    for (int j = 0; j < m; j++) {
        double d = S[j * m + j];
        for (int k = 0; k < j; k++) d -= S[j * m + k] * S[j * m + k];
        if (!(d > 1e-18)) return false;
        d = std::sqrt(d);
        S[j * m + j] = d;
        for (int i = j + 1; i < m; i++) {
            double s = S[i * m + j];
            for (int k = 0; k < j; k++) s -= S[i * m + k] * S[j * m + k];
            S[i * m + j] = s / d;
        }
    }
    double chi = 0;
    for (int i = 0; i < m; i++) {
        for (int k = 0; k < i; k++) r[i] -= S[i * m + k] * r[k];
        r[i] /= S[i * m + i];
        chi += r[i] * r[i];
    }
    if (bound > 0 && !(chi < bound)) return false;
    for (int i = 0; i < m; i++) {
        double* o = &hp_[(size_t)i * kMax];
        for (int k = 0; k < i; k++) {
            const double s = S[i * m + k], *q = &hp_[(size_t)k * kMax];
            for (int j = 0; j < D; j++) o[j] -= s * q[j];
        }
        const double inv = 1 / S[i * m + i];
        for (int j = 0; j < D; j++) o[j] *= inv;
    }
    for (int i = 0; i < m; i++) {
        const double* o = &hp_[(size_t)i * kMax];
        for (int j = 0; j < D; j++) dx[j] += o[j] * r[i];
    }
    // P loses each row's product with itself, a row of P at a time (rows_take).
    for (int a = 0; a < D; a++) {
        double xs[2 * kClones + 32];
        for (int i = 0; i < m; i++) xs[i] = hp_[(size_t)i * kMax + a];
        rows_take(xs, hp_.data(), kMax, m, D, &P(a, 0));
    }
    return true;
}

// Whether a corner at x, seen as those rows of it say, lies on the ground's plane; and how closely it can be held to it, m.
bool Vio::on_ground(const Vec3& x, const double (*Hf)[3], int m, double* sp) {
    double A[9] = {}, b[3] = { 0, 0, 1 };
    for (int i = 0; i < m; i++) for (int p = 0; p < 3; p++) for (int q = 0; q < 3; q++) A[p * 3 + q] += Hf[i][p] * Hf[i][q];
    for (int i = 0; i < 3; i++) A[i * 4] += 1e-9;
    const Vec3 y = x - cl_.back().p;
    const double dist = norm(y);
    if (!solve_sym(A, b, 3) || !(b[2] > 0)) return false;
    const double sdz = std::sqrt(b[2]), lx = x.x - gat_.x, ly = x.y - gat_.y, at = gz_ + ga_ * lx + gb_ * ly;
    *sp = std::hypot(cfg_.plane_m, cfg_.plane_far * dist);
    const double pv = P(kPlane, kPlane) + lx * lx * P(kPlane + 1, kPlane + 1) + ly * ly * P(kPlane + 2, kPlane + 2);
    const bool may = sdz < cfg_.plane_sure && dist < cfg_.plane_reach && y.z > cfg_.plane_down * dist;
    const bool on = may && std::fabs(x.z - at) < 2.0 * std::sqrt(*sp * *sp + sdz * sdz + pv);
    if (may) (on ? on_ : not_on_)++;
    seen_.push_back({ x, sdz, dist, on });
    return on;
}

// A corner's place by its pictures and the plane together, from where the pictures had it.
void Vio::settle(const Track& a, double sig, double sp, Vec3* at) const {
    Vec3& x = *at;
    for (int it = 0; it < 4; it++) {
        double N[9] = {}, g[3] = {};
        for (int i = 0; i < a.n; i++) {
            const Clone& c = cl_[a.at[i]];
            const Vec3 yi = x - c.p, h = yi * (1 / norm(yi)), e = h - mat_mul(c.R, a.ray[i]);
            const double hh[3] = { h.x, h.y, h.z }, ee[3] = { e.x, e.y, e.z }, d = norm(yi);
            for (int r = 0; r < 3; r++)
                for (int s = 0; s < 3; s++) {
                    const double k = ((r == s) - hh[r] * hh[s]) / d;
                    N[r * 3 + s] += k / d;
                    g[r] -= k * ee[s];
                }
        }
        const double w = sig * sig / (sp * sp), n[3] = { -ga_, -gb_, 1 }, off = gz_ + ga_ * (x.x - gat_.x) + gb_ * (x.y - gat_.y) - x.z;
        for (int r = 0; r < 3; r++) {
            for (int s = 0; s < 3; s++) N[r * 3 + s] += w * n[r] * n[s];
            g[r] += w * n[r] * off;
            N[r * 4] += 1e-12;
        }
        if (!solve_sym(N, g, 3)) break;
        x = x + Vec3{ g[0], g[1], g[2] };
        if (std::fabs(g[0]) + std::fabs(g[1]) + std::fabs(g[2]) < 1e-3) break;
    }
}

bool Vio::use(Track& a, double* dx) {
    Vec3 x;
    if (!triangulate(a, &x)) return false;
    a.depth = norm(x - cl_.back().p);
    static constexpr int kRows = 2 * kClones + 1;
    double H[kRows * kMax], Hf[kRows][3], r[kRows];
    const int D = dim();
    const double sig = px() / lens_.f;
    int m = 0;
    auto rows = [&] {
        m = 0;
        for (int i = 0; i < a.n; i++) {
            const Clone& c = cl_[a.at[i]];
            const Vec3 y = x - c.p, z = mat_mul(c.R, a.ray[i]);
            const double inv = 1 / norm(y);
            const Vec3 h = y * inv;
            const Vec3 axis = col(c.R, 2);
            // two directions across the ray
            const Vec3 s = std::fabs(z.z) < 0.9 ? Vec3{ 0, 0, 1 } : Vec3{ 1, 0, 0 };
            Vec3 e1 = cross(z, s);
            e1 = e1 * (1 / norm(e1));
            const Vec3 e2 = cross(z, e1);
            for (const Vec3& e : { e1, e2 }) {
                double* o = H + m * kMax;
                std::fill(o, o + D, 0.0);
                // seen where it should be: z - h across e, over the noise
                const Vec3 g = (e - h * dot(e, h)) * (inv / sig);   // how h moves with the point
                r[m] = (dot(e, z) - dot(e, h)) / sig;
                Hf[m][0] = g.x; Hf[m][1] = g.y; Hf[m][2] = g.z;
                // the camera's turn th turns the world seen from it: as the point moving by x cross th
                const Vec3 th = cross(g, x);
                const int k = base() + 6 * a.at[i];
                o[k] = th.x; o[k + 1] = th.y; o[k + 2] = th.z;
                o[k + 3] = -g.x; o[k + 4] = -g.y; o[k + 5] = -g.z;
                // a wider lens: the ray farther off the axis, by a share of its angle
                const double off = std::acos(std::min(1.0, std::max(-1.0, dot(z, axis))));
                const Vec3 out = z * std::cos(off) - axis;
                const double l = norm(out);
                o[kWide] = l > 1e-6 ? -dot(e, out) / l * off / sig : 0;
                m++;
            }
        }
    };
    rows();
    if (cfg_.remember && flown_) keep(a, x, Hf, r, m);
    if (a.only) return false;
    // On the ground (its height known well by the pictures alone, and as high as the plane there): then
    // the plane has a word on it too, and all is taken about where the pictures and that have it.
    double sp = 1;
    bool on = plane_on() && on_ground(x, Hf, m, &sp);
    if (on && cfg_.plane == 1) {
        const Vec3 y = x - cl_.back().p;
        settle(a, sig, sp, &x);
        if (!finite(x) || dot(x - cl_.back().p, y) < 0) return false;
        rows();
        const double lx = x.x - gat_.x, ly = x.y - gat_.y;
        double* o = H + m * kMax;
        std::fill(o, o + D, 0.0);
        Hf[m][0] = -ga_ / sp; Hf[m][1] = -gb_ / sp; Hf[m][2] = 1 / sp;
        o[kPlane] = -1 / sp; o[kPlane + 1] = -lx / sp; o[kPlane + 2] = -ly / sp;
        r[m++] = (gz_ + ga_ * lx + gb_ * ly - x.z) / sp;
    } else on = false;
    // The point itself out of it: turned (Givens) so that three rows have all there is of it.
    const int lo = base() + 6 * a.at[0], hi = base() + 6 * (a.at[a.n - 1] + 1);
    for (int c = 0; c < 3; c++)
        for (int i = m - 1; i > c; i--) {
            const double p = Hf[i - 1][c], q = Hf[i][c];
            if (q == 0) continue;
            const double n = std::hypot(p, q), cs = p / n, sn = q / n;
            for (int j = c; j < 3; j++) {
                const double u = Hf[i - 1][j], w = Hf[i][j];
                Hf[i - 1][j] = cs * u + sn * w;
                Hf[i][j] = cs * w - sn * u;
            }
            double *u = H + (i - 1) * kMax, *w = H + i * kMax;
            for (int j = lo; j < hi; j++) {
                const double s = u[j], t = w[j];
                u[j] = cs * s + sn * t;
                w[j] = cs * t - sn * s;
            }
            for (int j : { (int)kWide, (int)kPlane, kPlane + 1, kPlane + 2 }) {
                if (j != kWide && !on) break;
                const double wu = u[j], ww = w[j];
                u[j] = cs * wu + sn * ww;
                w[j] = cs * ww - sn * wu;
            }
            const double s = r[i - 1], t = r[i];
            r[i - 1] = cs * s + sn * t;
            r[i] = cs * t - sn * s;
        }
    m -= 3;
    if (m > 0 && cfg_.px_least > 0) {
        double n2 = 0;
        for (int i = 3; i < m + 3; i++) n2 += r[i] * r[i];
        agree_.push_back(std::sqrt(n2 / m) * px());
    }
    return m > 0 && fuse(m, H + 3 * kMax, r + 3, 1.0, cfg_.gate * chi95(m), dx);
}

void Vio::apply(const double* dx) {
    const int D = dim();
    double T[9], R[9];
    motion::qmat(motion::qexp(dx), T);
    mul(T, R_, R);
    std::copy(R, R + 9, R_);
    p_ = mat_mul(T, p_) + Vec3{ dx[3], dx[4], dx[5] };
    v_ = mat_mul(T, v_) + Vec3{ dx[6], dx[7], dx[8] };
    bg_ = bg_ + Vec3{ dx[9], dx[10], dx[11] };
    ba_ = ba_ + Vec3{ dx[12], dx[13], dx[14] };
    mount_ = motion::qnorm(motion::qmul(motion::qexp(dx + kMount), mount_));
    late_ += dx[kLate];
    wide_ += dx[kWide];
    motion::qmat(motion::qexp(dx), T);
    wind_ = mat_mul(T, wind_) + Vec3{ dx[kWind], dx[kWind + 1], 0 };
    wind_.z = 0;
    drag_ += dx[kDrag];
    gz_ += dx[kPlane];
    ga_ += dx[kPlane + 1];
    gb_ += dx[kPlane + 2];
    turned_ += dx[2];
    for (size_t k = 0; k < cl_.size(); k++) {
        const double* d = dx + base() + 6 * k;
        motion::qmat(motion::qexp(d), T);
        mul(T, cl_[k].R, R);
        std::copy(R, R + 9, cl_[k].R);
        cl_[k].p = mat_mul(T, cl_[k].p) + Vec3{ d[3], d[4], d[5] };
    }
    for (size_t k = 0; k < tag_.size(); k++) {
        const double* d = dx + kCore + 6 * k;
        motion::qmat(motion::qexp(d), T);
        mul(T, tag_[k].R, R);
        std::copy(R, R + 9, tag_[k].R);
        tag_[k].c = mat_mul(T, tag_[k].c) + Vec3{ d[3], d[4], d[5] };
    }
    for (int i = 0; i < D; i++) for (int j = 0; j < i; j++) P(i, j) = P(j, i) = 0.5 * (P(i, j) + P(j, i));
}

// On the ground: no speed, and the place it started at.
void Vio::still_update() {
    double dx[kMax] = {}, H[6 * kMax], r[6];
    std::fill(H, H + 6 * kMax, 0.0);
    double X[9];
    skew(v_, X);   // speed = turned by the error: (th x v) + dv
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) H[i * kMax + j] = -X[i * 3 + j] / 0.02;
        H[i * kMax + 6 + i] = 1 / 0.02;
    }
    skew(p_, X);
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) H[(3 + i) * kMax + j] = -X[i * 3 + j] / 0.05;
        H[(3 + i) * kMax + 3 + i] = 1 / 0.05;
    }
    const double e[6] = { -v_.x / 0.02, -v_.y / 0.02, -v_.z / 0.02, (stood_.x - p_.x) / 0.05, (stood_.y - p_.y) / 0.05, (stood_.z - p_.z) / 0.05 };
    std::copy(e, e + 6, r);
    if (fuse(6, H, r, 1.0, 0, dx)) apply(dx);
}

// What the accelerometer reads sideways, as the speed through the air.
void Vio::drag_update() {
    if (!(cfg_.drag > 0)) return;
    auto it = std::upper_bound(imu_.begin(), imu_.end(), t_, [](double x, const ImuSample& a) { return x < a.t; });
    if (it - imu_.begin() < 5) return;
    Vec3 f;
    for (int i = 1; i <= 5; i++) f = f + (it - i)->a;
    f = f * 0.2 - ba_;             // (the last tenth of a second: it shakes)
    const Vec3 vb = mat_tmul(R_, v_ - wind_);
    double dx[kMax] = {}, H[2 * kMax], r[2];
    std::fill(H, H + 2 * kMax, 0.0);
    const double k = drag(), sd = cfg_.drag_read;
    const double read[2] = { f.x, f.y }, is[2] = { -k * vb.x, -k * vb.y };
    for (int i = 0; i < 2; i++) {
        // (the errors of speed and wind both turn with the turn's: only what is left of them counts)
        const Vec3 c = col(R_, i) * (-k / sd);
        double* o = H + i * kMax;
        o[6] = c.x; o[7] = c.y; o[8] = c.z;
        o[kWind] = -c.x; o[kWind + 1] = -c.y;
        o[12 + i] = 1 / sd;
        o[kDrag] = is[i] / sd;
        r[i] = (read[i] - is[i]) / sd;
    }
    if (fuse(2, H, r, 1.0, 9, dx)) apply(dx);
}

// In a room: no faster than one flies there, more or less, and between its floor and its ceiling.
void Vio::room_update(double dt) {
    double dx[kMax] = {}, H[4 * kMax] = {}, r[4];
    int m = 0;
    auto row = [&](const Vec3& of, int o, int axis, double off, double sd) {
        const Vec3 e{ axis == 0 ? 1.0 : 0, axis == 1 ? 1.0 : 0, axis == 2 ? 1.0 : 0 }, th = cross(of, e);
        double* h = H + m * kMax;
        h[0] = th.x / sd; h[1] = th.y / sd; h[2] = th.z / sd;
        h[o + axis] = 1 / sd;
        r[m++] = off / sd;
    };
    const double v[3] = { v_.x, v_.y, v_.z }, sd = cfg_.room_ms / std::sqrt(std::min(1.0, std::max(0.01, dt)));
    if (cfg_.room_ms > 0) for (int i = 0; i < 3; i++) row(v_, 6, i, -v[i], i == 2 ? 0.5 * sd : sd);
    if (cfg_.room_m > 0) {
        const double low = stood_.z, high = stood_.z - cfg_.room_m;
        if (p_.z > low) row(p_, 3, 2, low - p_.z, 0.3);
        else if (p_.z < high) row(p_, 3, 2, high - p_.z, 0.3);
    }
    if (m && fuse(m, H, r, 1.0, 0, dx)) apply(dx);
}

// How fast it goes by the corners' move between two pictures, how far most of them are
// being found with it. A rough word when it moves; a good one when it does not, and then the only one the picture has:
// corners that stay where they are say nothing of where anything is.
void Vio::see_speed(double dt) {
    if (!(cfg_.room_far > 0) || ways_.size() < 10 || !(dt > 0.01)) return;
    // z1 - z0 = -(I - z z') T + w x z: T the way gone over the distance, w what the gyro is off by.
    double s = 0.003, x[6] = {}, L[6][6];
    for (int round = 0; round < 6; round++) {
        double A[6][6] = {}, b[6] = {};
        std::vector<double> e2;
        for (const Move& y : ways_) {
            const Vec3 d = y.now - y.was, z = y.now;
            const double zz[3] = { z.x, z.y, z.z }, dd[3] = { d.x, d.y, d.z };
            double J[3][6];
            for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) J[i][j] = zz[i] * zz[j] - (i == j);
            const double S[3][3] = { { 0, z.z, -z.y }, { -z.z, 0, z.x }, { z.y, -z.x, 0 } };
            for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) J[i][3 + j] = S[i][j];
            double e[3], n2 = 0;
            for (int i = 0; i < 3; i++) {
                e[i] = dd[i];
                for (int j = 0; j < 6; j++) e[i] -= J[i][j] * x[j];
                n2 += e[i] * e[i];
            }
            e2.push_back(n2);
            const double w = 1 / (1 + n2 / (4 * s * s));
            for (int i = 0; i < 3; i++) for (int j = 0; j < 6; j++) {
                b[j] += w * J[i][j] * dd[i];
                for (int l = 0; l < 6; l++) A[j][l] += w * J[i][j] * J[i][l];
            }
        }
        std::nth_element(e2.begin(), e2.begin() + e2.size() / 2, e2.end());
        s = std::max(0.0008, std::sqrt(e2[e2.size() / 2]));
        for (int i = 3; i < 6; i++) A[i][i] += s * s / (0.004 * 0.004);
        for (int i = 0; i < 6; i++) A[i][i] += 1e-9;
        // Cholesky, and its inverse for how well T is known
        for (int i = 0; i < 6; i++) for (int j = 0; j <= i; j++) {
            double v = A[i][j];
            for (int l = 0; l < j; l++) v -= L[i][l] * L[j][l];
            if (i == j) { if (!(v > 0)) return; L[i][i] = std::sqrt(v); }
            else L[i][j] = v / L[j][j];
        }
        for (int i = 0; i < 6; i++) { double v = b[i]; for (int l = 0; l < i; l++) v -= L[i][l] * x[l]; x[i] = v / L[i][i]; }
        for (int i = 5; i >= 0; i--) { double v = x[i]; for (int l = i + 1; l < 6; l++) v -= L[l][i] * x[l]; x[i] = v / L[i][i]; }
    }
    const double k = cfg_.room_far / dt, now[3] = { v_.x, v_.y, v_.z }, off = cfg_.room_far_sd * k * std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]);
    // (the better the corners go together, the less it takes a guess at how far off they are)
    // (what it is off by lasts, the distance far longer than the rest: not a new word with every picture)
    const double lasts = std::max(1.0, 0.3 / dt), far = std::max(1.0, cfg_.room_far_s / dt) * (cfg_.px * cfg_.px / (px() * px()));
    double dx[kMax] = {}, H[3 * kMax] = {}, r[3];
    for (int a = 0; a < 3; a++) {
        double y[6], var = 0;
        for (int i = 0; i < 6; i++) { double v = i == a; for (int l = 0; l < i; l++) v -= L[i][l] * y[l]; y[i] = v / L[i][i]; var += y[i] * y[i]; }
        const double sd = std::sqrt((var * s * s * k * k + 0.05 * 0.05) * lasts + off * off * far);
        const Vec3 e{ a == 0 ? 1.0 : 0, a == 1 ? 1.0 : 0, a == 2 ? 1.0 : 0 }, th = cross(v_, e);
        double* h = H + a * kMax;
        h[0] = th.x / sd; h[1] = th.y / sd; h[2] = th.z / sd;
        h[6 + a] = 1 / sd;
        r[a] = (k * x[a] - now[a]) / sd;
    }
    if (fuse(3, H, r, 1.0, 0, dx)) apply(dx);
}

// Whether it hit something between the two.
bool Vio::bumped(double from, double to) const {
    if (!(cfg_.bump_g > 0)) return false;
    for (auto it = std::upper_bound(imu_.begin(), imu_.end(), from, [](double x, const ImuSample& a) { return x < a.t; }); it != imu_.end() && it->t <= to; ++it)
        if (norm(it->a) > cfg_.bump_g * kG || norm(it->w) > cfg_.bump_dps * kDeg) return true;
    return false;
}

void Vio::find_corners(const uint8_t* mask) {
    const Grey& im = now_[0];
    const int nx = im.w / kCellW, ny = im.h / kCellH;
    std::vector<int> cell((size_t)nx * ny, 0), more((size_t)nx * ny, 0);
    int far = 0, slot = 0, budget = 24;
    double R[9], M[9];
    motion::qmat(mount_, M);
    mul(R_, M, R);
    auto low = [&](double u, double v) { return mat_mul(R, lens_.ray(u, v)).z > 0.1; };
    for (const Track& a : tr_) {
        if (!a.live) continue;
        const size_t in = (size_t)std::min(ny - 1, (int)a.v / kCellH) * nx + std::min(nx - 1, (int)a.u / kCellW);
        if (a.only) { more[in]++; continue; }
        far += !low(a.u, a.v);
        cell[in]++;
    }
    phase_ += 41;
    for (int q = 0; q < nx * ny && budget; q++) {
        const int c = (int)((q * 37u + phase_) % (unsigned)(nx * ny));
        if (cell[c]) continue;
        while (slot < kPoints && tr_[slot].live) slot++;
        if (slot >= kPoints) return;
        const int cx = c % nx, cy = c / nx, m = 8;
        const bool near = low((cx + 0.5) * kCellW, (cy + 0.5) * kCellH);
        if (!near && far >= kPoints / 3) continue;
        int bx = 0, by = 0;
        budget--;
        best_corner(im, mask, std::max(m, cx * kCellW), std::max(m, cy * kCellH), std::min(im.w - m, (cx + 1) * kCellW),
                    std::min(im.h - m, (cy + 1) * kCellH), near ? 300.0f : 3000.0f, &bx, &by);
        if (!bx) continue;
        Track& n = tr_[slot];
        n = Track();
        n.live = true;
        n.u = (float)bx;
        n.v = (float)by;
        far += !near;
    }
    // In a room what is overhead and on the walls is as near as anything, and seen again before long: followed to be
    // remembered. (To go by them all, frame to frame, was no better on recorded flights.)
    if (!cfg_.remember || !flown_ || placed_) return;
    budget = 12;
    for (int q = 0; q < nx * ny && budget; q++) {
        const int c = (int)((q * 37u + phase_) % (unsigned)(nx * ny));
        if (cell[c] || more[c]) continue;
        while (slot < kPoints && tr_[slot].live) slot++;
        if (slot >= kPoints) return;
        const int cx = c % nx, cy = c / nx, m = 8;
        int bx = 0, by = 0;
        budget--;
        best_corner(im, mask, std::max(m, cx * kCellW), std::max(m, cy * kCellH), std::min(im.w - m, (cx + 1) * kCellW),
                    std::min(im.h - m, (cy + 1) * kCellH), 1000.0f, &bx, &by);
        if (!bx) continue;
        Track& n = tr_[slot];
        n = Track();
        n.live = n.only = true;
        n.u = (float)bx;
        n.v = (float)by;
    }
}

// On after a gap: the place as it was, the way it went, the attitude the flight controller's; how
// fast it goes now is not known. (Its heading has been off from ours by about the same all along.)
bool Vio::resume(double t) {
    if (std::fabs(t - lv_t_) > 0.5 || imu_.empty() || imu_.back().t < t - 0.1) return false;
    const double gap = t - t_;
    motion::qmat(from_euler(lv_r_, lv_p_, lv_h_ + off_), R_);
    const double on = std::min(gap, 1.0);
    p_ = p_ + v_ * on;
    if (!placed_) p_.z = std::min(p_.z, -0.3);
    for (Track& a : tr_) a = Track();
    while (!cl_.empty()) drop_clone((int)cl_.size() - 1);
    // (in a room it is slow, and slower still for having hit something)
    const double fast = cfg_.room_ms > 0 ? std::min(cfg_.room_ms, 0.75 * cfg_.room_ms + 3 * gap) : std::min(10.0, 3 + 3 * gap);
    const double sd[3] = { 5 * kDeg, cfg_.room_ms > 0 ? 0.3 + cfg_.room_ms * gap : 1 + 3 * gap, fast };
    for (int i = 0; i < kCore; i++)
        for (int j = 0; j < kCore; j++)
            if (i < 9 || j < 9) P(i, j) = i == j ? sd[i / 3] * sd[i / 3] : 0;
    const double th[3] = { P(0, 0), P(1, 1), P(2, 2) };
    lever(th);
    t_ = t;
    have_ = false;
    bad_ = 0;
    way_.clear();
    return true;
}

void Vio::lose() {
    ok_ = have_ = false;
    cl_.clear();
    tag_.clear();
    new_.clear();
    for (Track& a : tr_) a = Track();
}

// ---- corners remembered

constexpr double kKeepSd = 0.3;          // one is kept whose place is known this well, of how far it is,
constexpr double kSpotM = 0.2;           // and no other as near to one there is, m
constexpr double kDotPx = 2.0;           // its square's points are this far apart where it was seen from
constexpr double kOldS = 2.0;            // looked for once so old: what it goes by now says the same of a newer one
constexpr double kAgainS = 0.2;          // this often,
constexpr int kAgainMost = 40;           // so many
constexpr double kAstrayM = 0.5;         // so far from where they should be
constexpr float kAlike = 0.8f;           // found: as alike as this (1: the same),
constexpr float kElse = 0.06f;           // and nothing else nearly as much
constexpr double kAgreePx = 3.0;         // enough of them say the same of where it is, to so many pixels:
constexpr int kAgreeLeast = 5;           // so many,
constexpr double kAgreeShare = 0.4;      // and this share of those found
constexpr double kSpotSd = 0.05;         // what one's place is worth at the best, m

static bool dot_at(const Grey& im, double u, double v, float* o) {
    if (!(u >= 1 && v >= 1 && u < im.w - 2 && v < im.h - 2)) return false;
    const int x = (int)u, y = (int)v;
    const float a = (float)(u - x), b = (float)(v - y);
    const uint8_t* q = &im.px[(size_t)y * im.w + x];
    *o = (q[0] * (1 - a) + q[1] * a) * (1 - b) + (q[im.w] * (1 - a) + q[im.w + 1] * a) * b;
    return true;
}

// As one looks whatever the light: less its middle, and over how much it varies. False: next to nothing on it.
static bool even_out(float* g, int n) {
    float m = 0, s = 0;
    for (int i = 0; i < n; i++) m += g[i];
    m /= (float)n;
    for (int i = 0; i < n; i++) { g[i] -= m; s += g[i] * g[i]; }
    if (s < 9.0f * (float)n) return false;
    s = 1 / std::sqrt(s);
    for (int i = 0; i < n; i++) g[i] *= s;
    return true;
}

// How well its place is known, by the pictures it was seen in; and whether they agree on it.
void Vio::keep(const Track& a, const Vec3& x, const double (*Hf)[3], const double* r, int m) {
    if (a.n < 5) return;
    double v = 0, e = 0;
    for (int k = 0; k < 3; k++) {
        double A[9] = {}, b[3] = {};
        b[k] = 1;
        for (int i = 0; i < m; i++) for (int p = 0; p < 3; p++) for (int q = 0; q < 3; q++) A[p * 3 + q] += Hf[i][p] * Hf[i][q];
        for (int i = 0; i < 3; i++) A[i * 4] += 1e-9;
        if (!solve_sym(A, b, 3)) return;
        v += b[k];
    }
    for (int i = 0; i < m; i++) e += r[i] * r[i];
    if (v > 0 && std::sqrt(v) < kKeepSd * a.depth && !(a.only && e > 0.5 * m)) fresh_.push_back({ &a, x, std::sqrt(v) });
}

void Vio::remember(const Grey& im, const Fresh& f, const double* R, const Vec3& from, double t) {
    for (const Spot& o : spots_) if (norm(o.x - f.x) < kSpotM) return;
    Spot o;
    o.x = f.x;
    o.from = from;
    o.sd = f.sd;
    o.t = t;
    const Vec3 z = mat_mul(R, lens_.ray(f.a->u, f.a->v)), up = std::fabs(z.z) < 0.9 ? Vec3{ 0, 0, 1 } : Vec3{ 1, 0, 0 };
    const double d = norm(f.x - from), apart = d * kDotPx / lens_.f;
    o.e1 = cross(z, up);
    o.e1 = o.e1 * (apart / norm(o.e1));
    o.e2 = cross(z, o.e1);
    for (int i = 0; i < kDots; i++) {
        double u, v;
        const Vec3 y = z * d + o.e1 * (i % kSide - kSide / 2) + o.e2 * (i / kSide - kSide / 2);
        if (!lens_.project(mat_tmul(R, y), &u, &v) || !dot_at(im, u, v, &o.look[i])) return;
    }
    if (!even_out(o.look, kDots)) return;
    if ((int)spots_.size() >= kSpots) {   // the one looked for most in vain goes
        auto worst = std::max_element(spots_.begin(), spots_.end(), [](const Spot& a, const Spot& b) { return a.missed - 2 * a.hits < b.missed - 2 * b.hits; });
        spots_.erase(worst);
    }
    spots_.push_back(o);
}

// Where it is in the newest picture; looked: it should be in it.
bool Vio::find(const Spot& s, const Clone& c, double* u, double* v, bool* looked) const {
    const Vec3 y = s.x - c.p, was = s.x - s.from;
    const double d = norm(y), dw = norm(was);
    double cu, cv, off[kDots][2];
    *looked = false;
    // (from about as near, and the same side)
    if (d < 0.4 || d > 2 * dw || d < 0.5 * dw || dot(y, was) < 0.8 * d * dw) return false;
    if (!lens_.project(mat_tmul(c.R, y), &cu, &cv) || !lens_.inside(cu, cv, 12)) return false;
    for (int i = 0; i < kDots; i++) {
        if (!lens_.project(mat_tmul(c.R, y + s.e1 * (i % kSide - kSide / 2) + s.e2 * (i / kSide - kSide / 2)), &off[i][0], &off[i][1])) return false;
        off[i][0] -= cu;
        off[i][1] -= cv;
    }
    *looked = true;
    // All about there in the halved picture, whole pixels; then in the picture itself.
    const Grey& half = now_[1];
    const int rad = (int)std::lround(0.5 * std::min(48.0, std::max(8.0, kAstrayM / d * lens_.f)));
    const int mx = (int)std::lround((cu + 0.5) * 0.5 - 0.5), my = (int)std::lround((cv + 0.5) * 0.5 - 0.5);
    int at[kDots], l = 0, rt = 0, up = 0, dn = 0;
    for (int i = 0; i < kDots; i++) {
        const int x = (int)std::lround(off[i][0] * 0.5), z = (int)std::lround(off[i][1] * 0.5);
        at[i] = z * half.w + x;
        l = std::min(l, x); rt = std::max(rt, x); up = std::min(up, z); dn = std::max(dn, z);
    }
    float best = -1, other = -1;
    int bx = 0, by = 0;
    for (int q = std::max(my - rad, -up); q <= std::min(my + rad, half.h - 1 - dn); q++)
        for (int p = std::max(mx - rad, -l); p <= std::min(mx + rad, half.w - 1 - rt); p++) {
            const uint8_t* o = &half.px[(size_t)q * half.w + p];
            int sum = 0, sq = 0;
            float with = 0;
            for (int i = 0; i < kDots; i++) { const int g = o[at[i]]; sum += g; sq += g * g; with += (float)g * s.look[i]; }
            const float var = (float)sq - (float)sum * (float)sum / kDots;
            if (var < 9.0f * kDots) continue;
            const float how = with / std::sqrt(var);
            const bool far = (p - bx) * (p - bx) + (q - by) * (q - by) > 9;
            if (how > best) { if (far) other = best; best = how; bx = p; by = q; }
            else if (how > other && far) other = how;
        }
    if (best < kAlike - 0.15f || other > best - kElse) return false;
    float fine = -1;
    const double u0 = 2 * bx + 0.5, v0 = 2 * by + 0.5;
    for (int q = -4; q <= 4; q++) for (int p = -4; p <= 4; p++) {
        float g[kDots], how = 0;
        const double pu = u0 + 0.5 * p, pv = v0 + 0.5 * q;
        bool in = true;
        for (int i = 0; i < kDots && in; i++) in = dot_at(now_[0], pu + off[i][0], pv + off[i][1], &g[i]);
        if (!in || !even_out(g, kDots)) continue;
        for (int i = 0; i < kDots; i++) how += g[i] * s.look[i];
        if (how > fine) { fine = how; *u = pu; *v = pv; }
    }
    return fine >= kAlike;
}

// Those not seen for a while, looked for where they should be. Where enough of them agree on where it is, it is there.
// (Rooms repeat themselves: one alone, or a few that say each something else, are not listened to.)
void Vio::again(const uint8_t* mask, const Vec3& wc, double t) {
    if (t - again_t_ < kAgainS || (int)spots_.size() < 8 || cl_.empty()) return;
    again_t_ = t;
    const Clone& c = cl_.back();
    const int w = now_[0].w, h = now_[0].h, n = (int)spots_.size();
    std::vector<Again> f;
    for (int q = 0, looked = 0, first = (int)std::fmod(std::fabs(t) * 7919, n); q < n && looked < kAgainMost; q++) {
        Spot& s = spots_[(first + q) % n];
        double u, v;
        bool should = false;
        if (t - s.t < kOldS) continue;
        const bool found = find(s, c, &u, &v, &should);
        looked += should;
        if (!found || (mask && !mask[(size_t)(int)v * w + (int)u])) { s.missed += should; continue; }
        const double late = (v / h - 0.5) * cfg_.readout_s, th[3] = { wc.x * late, wc.y * late, wc.z * late };
        f.push_back({ &s, rotate(motion::qexp(th), lens_.ray(u, v)), norm(s.x - c.p) });
    }
    if ((int)f.size() < kAgreeLeast) return;
    // Moved by by, and turned about the upright: how far off one is then, across its ray, and how that changes.
    auto off = [&](const Again& a, const Vec3& by, double yaw, double (*J)[4], double* e) {
        const double cs = std::cos(yaw), sn = std::sin(yaw);
        const Vec3 z0 = mat_mul(c.R, a.ray), z{ cs * z0.x - sn * z0.y, sn * z0.x + cs * z0.y, z0.z }, y = a.s->x - c.p - by;
        const double d = std::max(0.1, norm(y));
        const Vec3 k = y * (1 / d), up = std::fabs(z.z) < 0.9 ? Vec3{ 0, 0, 1 } : Vec3{ 1, 0, 0 }, dz{ -z.y, z.x, 0 };
        Vec3 e1 = cross(z, up);
        e1 = e1 * (1 / norm(e1));
        int i = 0;
        for (const Vec3& x : { e1, cross(z, e1) }) {
            e[i] = dot(x, k);
            J[i][0] = -x.x / d; J[i][1] = -x.y / d; J[i][2] = -x.z / d; J[i][3] = -dot(x, dz);
            i++;
        }
        return dot(z, k) > 0;
    };
    auto fit = [&](const std::vector<int>& of, Vec3* by, double* yaw) {
        for (int it = 0; it < 4; it++) {
            double A[16] = {}, b[4] = {}, J[2][4], e[2];
            for (int i : of) {
                off(f[i], *by, *yaw, J, e);
                for (int k = 0; k < 2; k++) for (int p = 0; p < 4; p++) { b[p] -= J[k][p] * e[k]; for (int q = 0; q < 4; q++) A[p * 4 + q] += J[k][p] * J[k][q]; }
            }
            for (int i = 0; i < 4; i++) A[i * 5] += 1e-5;
            if (!solve_sym(A, b, 4)) return false;
            *by = *by + Vec3{ b[0], b[1], b[2] };
            *yaw += b[3];
            if (!(norm(*by) < 3 && std::fabs(*yaw) < 0.8)) return false;
        }
        return true;
    };
    auto agree = [&](const Vec3& by, double yaw) {
        std::vector<int> in;
        double J[2][4], e[2];
        for (int i = 0; i < (int)f.size(); i++)
            if (off(f[i], by, yaw, J, e) && std::hypot(e[0], e[1]) < std::hypot(kAgreePx / lens_.f, 0.7 * f[i].s->sd / f[i].dist)) in.push_back(i);
        return in;
    };
    std::vector<int> most;
    Vec3 by;
    double yaw = 0;
    uint32_t dice = (uint32_t)(int64_t)(t * 1000) * 2654435761u | 1;
    for (int go = 0; go < 120 && most.size() < f.size(); go++) {
        int i[3];
        for (int& x : i) { dice ^= dice << 13; dice ^= dice >> 17; dice ^= dice << 5; x = (int)(dice % f.size()); }
        if (i[0] == i[1] || i[1] == i[2] || i[0] == i[2]) continue;
        Vec3 b;
        double y = 0;
        if (!fit({ i[0], i[1], i[2] }, &b, &y)) continue;
        std::vector<int> in = agree(b, y);
        if (in.size() > most.size()) { most = in; by = b; yaw = y; }
    }
    if ((int)most.size() < kAgreeLeast || (double)most.size() < kAgreeShare * (double)f.size() || !fit(most, &by, &yaw)) return;
    most = agree(by, yaw);
    if ((int)most.size() < kAgreeLeast) return;
    // Farther off than it thought it could be: it was wrong in that too.
    if (norm(by) > 1.5 * std::sqrt(P(3, 3) + P(4, 4) + P(5, 5)) || std::fabs(yaw) > 3 * kDeg) unsure(std::max(1 * kDeg, std::fabs(yaw)), std::max(0.05, norm(by)));
    if (most.size() > 14) most.resize(14);
    const int D = dim(), me = base() + 6 * ((int)cl_.size() - 1);
    double H[28 * kMax], r[28], dx[kMax] = {};
    int m = 0;
    for (int i : most) {
        const Vec3 y = f[i].s->x - c.p, z = mat_mul(c.R, f[i].ray);
        const double d = norm(y), sig = std::hypot(kAgreePx / lens_.f, std::hypot(kSpotSd, f[i].s->sd) / d);
        const Vec3 k = y * (1 / d), up = std::fabs(z.z) < 0.9 ? Vec3{ 0, 0, 1 } : Vec3{ 1, 0, 0 };
        Vec3 e1 = cross(z, up);
        e1 = e1 * (1 / norm(e1));
        for (const Vec3& e : { e1, cross(z, e1) }) {   // (as in use_known())
            double* o = H + m * kMax;
            std::fill(o, o + D, 0.0);
            const Vec3 g = (e - k * dot(e, k)) * (1 / d / sig), th = cross(g, f[i].s->x);
            r[m++] = (dot(e, z) - dot(e, k)) / sig;
            o[me] = th.x; o[me + 1] = th.y; o[me + 2] = th.z;
            o[me + 3] = -g.x; o[me + 4] = -g.y; o[me + 5] = -g.z;
        }
        f[i].s->hits++;
    }
    if (!fuse(m, H, r, 1.0, 0, dx)) return;
    apply(dx);
    again_++;
}

bool Vio::step(const uint8_t* grey, const uint8_t* mask, int w, int h, const Lens& lens, double t) {
    if (!ok_ || w < 160 || h < 90 || !(t + late_ > t_)) return false;
    // Samples missing since the last picture, or no picture for long: the sum of them says nothing now.
    double hole = 0, prev = t_;
    for (auto it = std::upper_bound(imu_.begin(), imu_.end(), t_, [](double x, const ImuSample& a) { return x < a.t; }); it != imu_.end() && it->t < t + late_; ++it) {
        hole = std::max(hole, it->t - prev);
        prev = it->t;
    }
    hole = std::max(hole, t + late_ - prev);
    const bool hit = flown_ && bumped(t_ - 0.06, t + late_ + 0.02);
    if (hit) { bumps_++; v_ = v_ * 0.3; }
    if (hole > kHoleS || bad_ >= 8 || hit) {
        if (!flown_) { lose(); return false; }   // (on the ground: started again)
        if (t + late_ - t_ > kGoneS) { lose(); return false; }
        if (!resume(t + late_)) return false;
    }
    if (have_ && (w != last_[0].w || h != last_[0].h)) {
        for (Track& a : tr_) a = Track();
        while (!cl_.empty()) drop_clone((int)cl_.size() - 1);
        have_ = false;
    }
    const auto by_length = [](const Track* a, const Track* b) { return a->only != b->only ? b->only : a->n > b->n; };
    lens_ = lens;
    lens_.f = lens.f * std::exp(-wide_);
    double M[9], Ra[9], Rb[9];
    motion::qmat(mount_, M);
    mul(R_, M, Ra);
    const Vec3 Ca = p_;
    const double before = t_;
    using Clock = std::chrono::steady_clock;
    auto lap = [at = Clock::now()](double* into) mutable {
        const Clock::time_point now = Clock::now();
        *into += std::chrono::duration<double, std::micro>(now - at).count();
        at = now;
    };
    propagate(t + late_);
    if (!ok_) { lose(); return false; }
    if (cfg_.plane) move_plane();
    seen_.clear();
    lap(&cost_.imu);
    mul(R_, M, Rb);
    build_pyramid(grey, w, h, now_);
    lap(&cost_.pyramid);
    const int used0 = used_, refused0 = refused_, on0 = on_, off0 = not_on_;
    // The corners on from the last picture: looked for where each should be by now.
    followed_ = 0;
    std::vector<float> moved;
    ways_.clear();
    if (agree_.size() >= 5) {     // (how well they went together with the picture before, lately)
        std::nth_element(agree_.begin(), agree_.begin() + agree_.size() / 2, agree_.end());
        const double m = agree_[agree_.size() / 2];
        px_ = px_ > 0 ? px_ + 0.1 * (m - px_) : m;
    }
    agree_.clear();
    fresh_.clear();
    if (have_ && t - before < kMaxGapS) {
        for (Track& a : tr_) {
            if (!a.live) continue;
            const Vec3 z = mat_mul(Ra, lens_.ray(a.u, a.v));
            double d = a.depth;
            if (!(d > 0)) d = z.z > 0.02 ? std::max(0.1, -Ca.z) / z.z : 100;
            const Vec3 to = Ca + z * std::min(d, 100.0) - p_;
            double gu, gv;
            float fu = a.u, fv = a.v;
            if (lens_.project(mat_tmul(Rb, to), &gu, &gv)) { fu = (float)gu; fv = (float)gv; }
            bool found = follow_corner(last_, now_, kPyrLevels - 1, a.u, a.v, &fu, &fv);
            if (found) {   // and back again to where it was
                float bu = a.u, bv = a.v;
                found = follow_corner(now_, last_, 0, fu, fv, &bu, &bv) && std::hypot(bu - a.u, bv - a.v) < 0.7f;
            }
            if (found && mask && !mask[(size_t)(int)fv * w + (int)fu]) found = false;
            a.live = found;
            if (!found) continue;
            if (!a.only) moved.push_back(std::hypot(fu - a.u, fv - a.v));
            if (cfg_.room_far > 0 && !a.only) ways_.push_back({ mat_mul(Ra, lens_.ray(a.u, a.v)), mat_mul(Rb, lens_.ray(fu, fv)) });
            a.u = fu;
            a.v = fv;
            followed_ += !a.only;
        }
    } else {
        for (Track& a : tr_) a.live = false;
    }
    flow_ = 0;
    if (!moved.empty()) {
        std::nth_element(moved.begin(), moved.begin() + moved.size() / 2, moved.end());
        flow_ = moved[moved.size() / 2];
    }
    lap(&cost_.follow);
    if (!flown_ && (norm(v_) > 1.0 || stood_.z - p_.z > 0.6)) {
        flown_ = true;
        // The motors run: it reads otherwise than it did standing (a tenth of 1 g on a small quad).
        for (int i = 12; i < 15; i++) P(i, i) += cfg_.acc_run * cfg_.acc_run;
    }
    if (!flown_ && moved.size() >= 10 && flow_ < 0.25) still_update();
    else see_speed(t_ - before);

    // Room for this picture: an old one goes. The one before last if the view has hardly moved
    // since the one before it, else the oldest.
    if ((int)cl_.size() == kClones) {
        double px = 0;
        int n = 0;
        const int k = kClones - 1;
        for (const Track& a : tr_) {
            if (!a.live || a.only || a.n < 2 || a.at[a.n - 1] != k || a.at[a.n - 2] != k - 1) continue;
            const Vec3 z0 = mat_mul(cl_[k - 1].R, a.ray[a.n - 2]);
            const Vec3 z1 = mat_mul(cl_[k].R, a.ray[a.n - 1]);
            px += norm(z1 - z0) * lens_.f;
            n++;
        }
        if (n >= 10 && px < cfg_.keep_px * n) drop_clone(k);
        else {
            // Those that began with it are taken now, while all of what they saw is here.
            std::vector<Track*> old;
            for (Track& a : tr_) if (a.live && a.n >= 4 && a.at[0] == 0) old.push_back(&a);
            double dx[kMax] = {};
            std::sort(old.begin(), old.end(), by_length);
            if ((int)old.size() > cfg_.max_points) old.resize(cfg_.max_points);
            for (Track* a : old) {
                const size_t was = fresh_.size();
                if (use(*a, dx)) used_++;
                else if (!a->only) { refused_++; a->live = false; fresh_.resize(was); }
                a->n = 0;
            }
            apply(dx);
            drop_clone(0);
        }
    }
    clone(t);
    const int k = (int)cl_.size() - 1;
    const Vec3 wc = imu_.empty() ? Vec3{} : rotate(motion::qconj(mount_), turning());
    auto seen = [&](double u, double v) {
        const double s = (v / h - 0.5) * cfg_.readout_s, th[3] = { wc.x * s, wc.y * s, wc.z * s };
        return rotate(motion::qexp(th), lens_.ray(u, v));
    };
    std::vector<Track*> gone;
    for (Track& a : tr_) {
        if (a.live) { a.at[a.n] = (int8_t)k; a.ray[a.n++] = seen(a.u, a.v); }
        else if (a.n >= 3) gone.push_back(&a);
        else a.n = 0;
    }
    std::sort(gone.begin(), gone.end(), by_length);
    if ((int)gone.size() > cfg_.max_points) gone.resize(cfg_.max_points);
    double dx[kMax] = {};
    for (Track* a : gone) {
        const size_t was = fresh_.size();
        if (use(*a, dx)) used_++;
        else if (!a->only) { refused_++; fresh_.resize(was); }
    }
    if (!gone.empty()) apply(dx);
    // Most of what is seen does not fit, picture after picture: it is not where it thinks.
    const int said = used_ - used0, not_so = refused_ - refused0;
    if (said + not_so >= 6) bad_ = not_so > 2 * said ? bad_ + 1 : 0;
    for (Track& a : tr_) if (!a.live) a.n = 0;
    if (flown_) drag_update();
    if (flown_ && !placed_ && (cfg_.room_ms > 0 || cfg_.room_m > 0)) room_update(t_ - before);
    if (flown_) { use_known(t); use_told(); if (!placed_) use_tags(t); }
    else told_.clear();
    next_.clear();
    sights_.clear();
    // (while it hardly turns: its attitude is some way behind)
    if (std::fabs(t_ - lv_t_) < 0.1 && !imu_.empty() && norm(imu_.back().w - bg_) < 40 * kDeg)
        off_ = angle_diff(heading_of(from_matrix(R_)), lv_h_);
    if (cfg_.plane) {
        const int on = on_ - on0, off = not_on_ - off0;
        // Most of what is below is elsewhere for a while (a bank, a roof): the ground is where that is.
        if (on + off >= 3) lost_plane_ = off > 2 * on ? lost_plane_ + 1 : 0;
        if (lost_plane_ >= 6) {
            std::vector<double> z;
            for (const Placed& a : seen_) if (a.sd < cfg_.plane_sure && a.dist < cfg_.plane_reach) z.push_back(a.x.z);
            if (z.size() >= 3) {
                std::nth_element(z.begin(), z.begin() + z.size() / 2, z.end());
                new_plane(z[z.size() / 2], 2);
            }
        }
        // The heading was wrong (a compass out of line at take-off) and is being put right, all of the world
        // turning with it: the slopes were those of another way round. As high under the quad as it was.
        turned_ *= std::exp(-(t_ - before) / kTurnedS);
        if (std::fabs(turned_) > kTurnedDeg * kDeg) {
            move_plane();
            new_plane(gz_, std::hypot(0.5, plane_sd()));
            turned_ = 0;
        }
        see_plane(on, off, t_ - before);
    }
    // (one gone from the picture looks as it did in the last)
    if (!fresh_.empty()) {
        motion::qmat(mount_, M);
        mul(R_, M, Rb);
        for (const Fresh& f : fresh_) f.a->live ? remember(now_[0], f, Rb, p_, t) : remember(last_[0], f, Ra, Ca, t);
    }
    if (cfg_.remember && flown_ && !placed_) again(mask, wc, t);
    lap(&cost_.fit);
    find_corners(mask);
    lap(&cost_.corners);
    cost_.pictures++;
    std::swap(last_, now_);
    have_ = true;
    if (!finite(p_) || !finite(v_) || norm(v_) > 80 || norm(ba_) > 8) { lose(); return false; }
    return true;
}

VioState Vio::state() const {
    VioState s;
    s.ok = ok_;
    s.t = t_;
    s.q = from_matrix(R_);
    s.p = p_;
    s.v = v_;
    s.bg = bg_;
    s.ba = ba_;
    const double* P = P_.data();
    s.sd_p = std::sqrt((P[3 * kMax + 3] + P[4 * kMax + 4] + P[5 * kMax + 5]) / 3);
    s.sd_v = std::sqrt((P[6 * kMax + 6] + P[7 * kMax + 7] + P[8 * kMax + 8]) / 3);
    s.points = followed_;
    s.placed = placed_;
    s.north = north_;
    s.sure = sure_;
    s.cam = mount_;
    s.late = late_;
    s.ground = { trust_, gz_, ga_, gb_, gat_.x, gat_.y };
    return s;
}

void VioFlight::look(const uint8_t* grey, const uint8_t* mask, int w, int h, const Lens& lens, double t, const std::vector<Sighting>& seen) {
    v_.seen(seen, tag_m_);
    v_.step(grey, mask, w, h, lens, t);
    if (!v_.running() && armed_) why_ = kLost;
}

VioFlight::Out VioFlight::step(const VioFeed& f, const uint8_t* grey, const uint8_t* mask, int w, int h, const Lens& lens, double t) {
    for (const Vio::Told& x : f.told) v_.told(x);
    if (f.fresh || t < start_t_ || t < down_t_) {
        v_.reset();
        kept_.have = false;
        why_ = f.armed ? kStill : kOk;
        start_t_ = down_t_ = -1e18;
        flight_++;
    }
    if (down_t_ < -1e17 || f.armed) down_t_ = t;   // (the last moment it was armed)
    // Not known how the camera sits: it is found in flight, from as far off as this.
    VioConfig c = f.indoors ? cfg_.indoors() : cfg_;
    // (a small quad's sits askew, and otherwise after a knock: 1, 9 and 23 degrees round on one, in three sessions)
    if (!f.mount_known) { c.mount_sd_deg = f.indoors ? 8 : 2; c.tilt_sd_deg = f.indoors ? 12 : 8; }
    if (!f.lens_known) c.lens_sd = 0.01;
    if (f.tag_m > 0.03 && f.tag_m < 5) tag_m_ = f.tag_m;
    for (const ImuSample& s : f.imu) v_.imu(s);
    for (const VioFeed::Level& l : f.level) v_.attitude(l.t, l.roll, l.pitch, l.heading);
    if (!f.armed && (!v_.running() || v_.flown() || t - start_t_ > kAgainS)) {
        v_.configure(c);
        v_.set_mount(f.mount);
        if (v_.start(t)) {
            kept_.have = false;
            start_t_ = t;
            flight_++;
            why_ = kOk;
        }
    }
    // With a GPS: placed by the pose it gives, once that knows north; and begun from it in the air, if it
    // could not be on the ground, or has lost its way.
    if (f.have_pose) {
        const VioState s = v_.state();
        // (still on the ground: again, if the GPS has it elsewhere by now)
        if (v_.running() && (!v_.placed() || (!v_.flown() && std::hypot(f.p.x - s.p.x, f.p.y - s.p.y) > 1.0))) {
            const double yaw = angle_diff(heading_of(motion::qmul(f.q, motion::qconj(s.cam))), heading_of(s.q)) * kDeg;
            const double z[3] = { 0, 0, yaw };
            v_.place(yaw, f.p - rotate(motion::qexp(z), s.p), (f.sure ? 5 : 8) * kDeg, 1.5);
            if (f.sure || !cfg_.find_north) v_.trust_north(); else v_.doubt_north();
        } else if (f.armed && (f.north || cfg_.find_north) && (!v_.running() || v_.astray() >= 10)) {
            v_.configure(c);
            if (!v_.running() && !v_.flown()) v_.set_mount(f.mount);
            if (v_.begin(t, f.q, f.p, f.v, f.sure || !cfg_.find_north)) {
                flight_++;
                why_ = kOk;
                kept_.have = false;
            }
        }
    }
    if (f.armed && !armed_ && !v_.placed()) why_ = v_.running() && !v_.flown() ? kOk : kStill;   // armed before it could begin
    armed_ = f.armed;
    if (why_ == kOk && v_.running()) {
        if (kept_.have) v_.known(kept_.known, f.day_m);
        if (kept_.have) look(kept_.grey.data(), kept_.mask.empty() ? nullptr : kept_.mask.data(), kept_.w, kept_.h, kept_.lens, kept_.t, kept_.seen);
        kept_.have = false;
        if (why_ != kOk || !v_.running()) {}
        else if (v_.newest() >= t + v_.late()) {
            v_.known(f.known, f.day_m);
            look(grey, mask, w, h, lens, t, f.seen);
        }
        else {
            kept_.have = true;
            kept_.grey.assign(grey, grey + (size_t)w * h);
            if (mask) kept_.mask.assign(mask, mask + (size_t)w * h);
            else kept_.mask.clear();
            kept_.w = w;
            kept_.h = h;
            kept_.lens = lens;
            kept_.t = t;
            kept_.known = f.known;
            kept_.seen = f.seen;
        }
    } else kept_.have = false;
    Out o;
    o.s = v_.state();
    o.flight = flight_;
    if (armed_) o.word = why_;
    else if ((!v_.running() || v_.flown()) && t - down_t_ > kGraceS) o.word = kStill;
    if (o.word != kOk) o.s.ok = false;
    return o;
}

}  // namespace ar
