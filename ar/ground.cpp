// See ground.hpp. The way of it - corners followed coarse to fine and lined up again with the
// last key picture, their distances and the last few key pictures refined together - is that of
// fr0gOS Live AR (github.com/fr0gzero/fr0gzero-Goggle, src/ar, MIT), which holds its monsters
// to a wall with it; there from printed markers alone, here about a pose from GPS and gyro.
#include "ar/ground.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "ar/solve.hpp"

namespace ar {

namespace {
constexpr int kWin = 4;                         // 9 x 9 patches
constexpr int kN = 2 * kWin + 1, kNN = kN * kN;
constexpr int kLevels = 3;
constexpr int kCellW = 32, kCellH = 27;
constexpr double kFar = 1.0 / 400.0;            // 1 / distance: nothing is farther than this says
constexpr double kNear = 1.0 / 0.7;
constexpr double kMaxGapS = 0.25;

inline Vec3 unit(const Vec3& a) { return a * (1.0 / norm(a)); }

// A patch of (2 half + 1) squared at a place between pixels, 5 bits below the point.
void grab(const uint8_t* im, int w, float x, float y, int half, int16_t* o) {
    const int ix = (int)std::floor(x), iy = (int)std::floor(y);
    const int fx = (int)((x - ix) * 64), fy = (int)((y - iy) * 64);
    const int a = (64 - fx) * (64 - fy), b = fx * (64 - fy), c = (64 - fx) * fy, d = fx * fy, n = 2 * half + 1;
    for (int j = 0; j < n; j++, o += n) {
        const uint8_t* p = im + (iy - half + j) * w + ix - half;
        const uint8_t* q = p + w;
        for (int i = 0; i < n; i++) o[i] = (int16_t)((a * p[i] + b * p[i + 1] + c * q[i] + d * q[i + 1]) >> 7);
    }
}

}  // namespace

double GroundTracker::walk(int i) const {
    return i < 2 ? cfg_.walk_p : i == 2 ? cfg_.walk_z : (i == 5 ? cfg_.walk_yaw_deg : cfg_.walk_level_deg) * kDeg;
}

double GroundTracker::keep(int i, double dt) const {
    if (i < 3 && last_t_ - mark_t_ < 4 * cfg_.mark_s) return std::exp(-dt / cfg_.mark_s);
    return std::exp(-dt / (i < 2 ? cfg_.pull_s : i == 2 ? cfg_.pull_z_s : cfg_.pull_turn_s));
}

void GroundTracker::reset() {
    have_ = world_ok_ = false;
    std::fill(turned_, turned_ + 3, 0.0);
    keys_.clear();
    for (Point& p : pt_) p = Point();
    std::fill(c_, c_ + 6, 0.0);
    std::fill(last_c_, last_c_ + 6, 0.0);
    std::fill(hold_, hold_ + 6, 0.0);
    std::fill(base_, base_ + 6, 0.0);
    base_var_ = -1;
    mark_t_ = -1e18;
    next_.clear();
    out_ = Correction();
    followed_ = agreeing_ = misses_ = marked_ = 0;
    last_t_ = doubt_t_ = -1e18;
}

void GroundTracker::lost(bool turn, bool height) {
    double c[6], b[6];
    std::copy(c_, c_ + 6, c);
    std::copy(base_, base_ + 6, b);
    Correction o = out_;
    const int m = marked_;
    const double var = base_var_, at = mark_t_;
    reset();
    base_var_ = var;
    mark_t_ = at;
    for (int i = 0; i < 6; i++) {
        if (i == 2 ? height : i > 2 && turn) continue;
        c_[i] = last_c_[i] = c[i];
        base_[i] = b[i];
    }
    o.p = { c_[0], c_[1], c_[2] };
    o.r = { c_[3], c_[4], c_[5] };
    out_ = o;
    marked_ = m;
}

// The marker's corners, in this picture: the pose that sees them where they were seen.
void GroundTracker::take_known(double t, const Quat& q, const Vec3& p) {
    double d[6], R[9], T[9];
    Vec3 at;
    corrected(q, p, c_, R, &at);
    // Its place. Not its turn: near by, a turn and a step aside look the same in a marker, and
    // the gyro knows better.
    const double far = marked_ ? 2.0 : 3.0 + 2 * day_m_, turn = 0.3 * kDeg, level = 0.1 * kDeg;
    const double prior[6] = { far, far, far, level, level, turn }, sig = 0.7 / lens_.f;
    std::fill(d, d + 6, 0.0);
    double rms = 0;
    for (int it = 0; it < 8; it++) {
        double A[36] = {}, b[6] = {};
        for (int i = 0; i < 6; i++) { A[i * 7] = 1 / (prior[i] * prior[i]); b[i] = -A[i * 7] * d[i]; }
        turn_by(d + 3, R, T);
        rms = 0;
        for (const Known& k : next_) {
            const Vec3 y = k.x - at - Vec3{ d[0], d[1], d[2] };
            const double dist = norm(y);
            if (dist < 0.3) return;
            double J[3][6], e[3];
            sight(y * (1 / dist), mat_mul(T, k.ray), 1 / dist, J, e);
            const double s2 = sig * sig + k.sd * k.sd / (dist * dist);
            add_sight(J, e, 1 / s2, A, b, 6);
            rms += (e[0] * e[0] + e[1] * e[1] + e[2] * e[2]) / s2;
        }
        if (!solve_sym(A, b, 6)) return;
        for (int i = 0; i < 6; i++) {
            d[i] += b[i];
            if (!std::isfinite(d[i]) || std::fabs(d[i]) > (i < 3 ? 15.0 : 0.3)) return;
        }
    }
    if (rms > 9.0 * next_.size()) return;
    const double off = std::hypot(std::hypot(d[0], d[1]), d[2]);
    double share = cfg_.known_share;
    if (off > cfg_.known_far) {
        const Vec3 say{ c_[0] + d[0], c_[1] + d[1], c_[2] + d[2] };
        const bool again = t - doubt_t_ < 1.0 && norm(say - doubt_) < 0.6;
        doubt_ = say;
        doubt_t_ = t;
        if (!again) return;
        share = 1;
    }
    // How far off the day is: what it says now, weighed with what was said before.
    const double seen = std::min(0.2, t - mark_t_);   // this look's share of a pass, seconds
    if (base_var_ < 0) base_var_ = day_m_ * day_m_;
    const double gain = base_var_ / (base_var_ + cfg_.swing_m * cfg_.swing_m * cfg_.swing_s / std::max(1e-3, seen));
    for (int i = 0; i < 3; i++) base_[i] += gain * (c_[i] + d[i] - base_[i]);
    base_var_ *= 1 - gain;
    mark_t_ = t;
    // Every key picture was off by as much: the corners keep their places against the camera.
    for (Key& k : keys_) for (int i = 0; i < 3; i++) k.c[i] += share * d[i];
    for (int i = 0; i < 3; i++) { c_[i] += share * d[i]; hold_[i] += share * d[i]; }
    marked_++;
}

void GroundTracker::build(const uint8_t* grey, int w, int h, Pyr& out) {
    for (int l = 0; l < kLevels; l++) {
        Img& o = out[l];
        o.w = w >> l;
        o.h = h >> l;
        o.px.resize((size_t)o.w * o.h);
        if (l == 0) { std::memcpy(o.px.data(), grey, o.px.size()); continue; }
        const Img& a = out[l - 1];
        for (int y = 0; y < o.h; y++) {
            const uint8_t* p = &a.px[(size_t)(2 * y) * a.w];
            const uint8_t* q = p + a.w;
            uint8_t* d = &o.px[(size_t)y * o.w];
            for (int x = 0; x < o.w; x++) d[x] = (uint8_t)((p[2 * x] + p[2 * x + 1] + q[2 * x] + q[2 * x + 1] + 2) >> 2);
        }
    }
}

// One corner from picture a, at (u, v), into picture b: (*gu, *gv) is where to start looking,
// then where it was found (Lucas-Kanade, coarse to fine).
bool GroundTracker::follow(const Pyr& a, const Pyr& b, int top, float u, float v, float* gu, float* gv) const {
    float dx = *gu - u, dy = *gv - v;
    const float m = kWin + 2;
    for (int l = top; l >= 0; l--) {
        const int w = a[l].w, h = a[l].h;
        const float s = 1.0f / (1 << l), x = (u + 0.5f) * s - 0.5f, y = (v + 0.5f) * s - 0.5f;
        auto in = [&](float px, float py) { return px > m && py > m && px < w - 2 - m && py < h - 2 - m; };
        if (!in(x, y)) {
            if (l) continue;
            return false;
        }
        int16_t t[(kN + 2) * (kN + 2)], gx[kNN], gy[kNN], tt[kNN], im[kNN];
        grab(a[l].px.data(), w, x, y, kWin + 1, t);
        float g0 = 0, g1 = 0, g2 = 0;
        for (int j = 0; j < kN; j++) {
            const int16_t* r = t + (j + 1) * (kN + 2) + 1;
            int32_t sxx = 0, sxy = 0, syy = 0;
            for (int i = 0; i < kN; i++) {
                const int gX = (r[i + 1] - r[i - 1]) >> 1, gY = (r[i + kN + 2] - r[i - kN - 2]) >> 1;
                gx[j * kN + i] = (int16_t)gX;
                gy[j * kN + i] = (int16_t)gY;
                tt[j * kN + i] = r[i];
                sxx += gX * gX; sxy += gX * gY; syy += gY * gY;
            }
            g0 += (float)sxx; g1 += (float)sxy; g2 += (float)syy;
        }
        const float det = g0 * g2 - g1 * g1, tr = g0 + g2;
        if (det < 1e-3f * tr * tr || tr < 2e4f) {
            if (l) continue;
            return false;
        }
        float qx = x + dx * s, qy = y + dy * s;
        for (int it = 0; it < 8; it++) {
            if (!in(qx, qy)) {
                if (l) break;
                return false;
            }
            grab(b[l].px.data(), w, qx, qy, kWin, im);
            float bx = 0, by = 0;
            for (int j = 0; j < kN; j++) {
                int32_t ex = 0, ey = 0;
                for (int i = j * kN; i < j * kN + kN; i++) {
                    const int e = tt[i] - im[i];
                    ex += e * gx[i];
                    ey += e * gy[i];
                }
                bx += (float)ex;
                by += (float)ey;
            }
            const float mx = (g2 * bx - g1 * by) / det, my = (g0 * by - g1 * bx) / det;
            qx += mx;
            qy += my;
            if (mx * mx + my * my < 0.0009f) break;
        }
        if (l == 0) {   // does it still look the same?
            if (!in(qx, qy)) return false;
            grab(b[0].px.data(), w, qx, qy, kWin, im);
            int32_t mean = 0, e = 0;
            for (int i = 0; i < kNN; i++) mean += tt[i] - im[i];
            mean /= kNN;
            for (int i = 0; i < kNN; i++) e += std::abs(tt[i] - im[i] - mean);
            if (e > 14 * 32 * kNN) return false;
        }
        if (in(qx, qy)) { dx = (qx - x) / s; dy = (qy - y) / s; }
    }
    *gu = u + dx;
    *gv = v + dy;
    return true;
}

void GroundTracker::corrected(const Quat& q, const Vec3& p, const double c[6], double R[9], Vec3* at) {
    motion::qmat(motion::qnorm(motion::qmul(motion::qexp(c + 3), q)), R);
    *at = { p.x + c[0], p.y + c[1], p.z + c[2] };
}

// The distance of something just seen: flat ground at take-off's height (the pose's height is
// from there), or far. Only a start: next to no weight.
double GroundTracker::guess_rho(const Vec3& at, const Vec3& dir) const {
    const double h = std::max(1.0, -at.z);
    const double d = dir.z > 0.02 ? h / dir.z : 60.0;
    return 1.0 / std::min(std::max(d, 1.5), 60.0);
}

// The newest picture's correction, from the corners whose places are known, starting from the
// last one's and the pose's own motion since.
bool GroundTracker::solve_now(double t, const Quat& q, const Vec3& p, double c[6]) {
    struct Obs { Vec3 x, ray; double w; int i; } o[kPoints];
    int n = 0;
    const double f = lens_.f, sig = cfg_.px / f;
    double Rk[kKeys][9];
    Vec3 Ck[kKeys];
    for (size_t k = 0; k < keys_.size(); k++) corrected(keys_[k].q, keys_[k].p, keys_[k].c, Rk[k], &Ck[k]);
    for (int i = 0; i < kPoints; i++) {
        const Point& a = pt_[i];
        if (!a.live || a.anchor < 0) continue;
        o[n].x = Ck[a.anchor] + mat_mul(Rk[a.anchor], a.ray[a.anchor]) * (1.0 / a.rho);
        o[n].ray = lens_.ray(a.u, a.v);
        // A corner not yet known well: how far wrong its distance could put it in this picture.
        double R[9];
        Vec3 at;
        corrected(q, p, c, R, &at);
        const Vec3 d = o[n].x - at;
        const double dist = std::max(0.3, norm(d));
        const Vec3 along = mat_mul(Rk[a.anchor], a.ray[a.anchor]);
        const double off = norm(cross(along, d * (1.0 / dist))) * a.sd / a.rho / dist;
        o[n].w = 1.0 / (sig * sig + off * off);
        o[n].i = i;
        n++;
    }
    if (n < cfg_.min_points) return false;
    const double dt = std::max(1e-3, t - last_t_);
    double pr[6], c0[6];
    std::copy(c, c + 6, c0);
    for (int i = 0; i < 6; i++) pr[i] = 1.0 / (walk(i) * walk(i) * dt + (i < 3 ? 1e-6 : 1e-9));
    double se = 0, sw = 0;
    int good = 0;
    for (int it = 0; it < 5; it++) {
        double A[36] = {}, b[6] = {};
        double R[9];
        Vec3 at;
        corrected(q, p, c, R, &at);
        se = sw = 0;
        good = 0;
        for (int k = 0; k < n; k++) {
            const Vec3 d = o[k].x - at;
            const double dist = norm(d);
            if (dist < 0.2) continue;
            const Vec3 h = d * (1.0 / dist), z = mat_mul(R, o[k].ray);
            double J[3][6], e[3];
            sight(h, z, 1 / dist, J, e);
            const double e2 = e[0] * e[0] + e[1] * e[1] + e[2] * e[2], r2 = e2 * o[k].w;
            const double w = o[k].w / ((1 + r2 / 9) * (1 + r2 / 9));
            if (r2 < 9 && dot(h, z) > 0) good++;
            se += w * e2;
            sw += w;
            add_sight(J, e, w, A, b, 6);
        }
        for (int i = 0; i < 6; i++) { A[i * 7] += pr[i]; b[i] -= pr[i] * (c[i] - c0[i]); }
        if (!solve_sym(A, b, 6)) return false;
        double big = 0;
        for (int i = 0; i < 6; i++) { c[i] += b[i]; big = std::max(big, std::fabs(b[i])); }
        if (big < 1e-4) break;
    }
    agreeing_ = good;
    rms_ = sw > 0 ? std::sqrt(se / sw) * f : 0;
    if (good < cfg_.min_points || good * 2 < n) return false;
    // Corners that do not fit, again and again, are not the world (the aircraft's own parts, a
    // shadow, a person), or were followed wrong.
    double R[9];
    Vec3 at;
    corrected(q, p, c, R, &at);
    for (int k = 0; k < n; k++) {
        Point& a = pt_[o[k].i];
        const Vec3 e = unit(o[k].x - at) - mat_mul(R, o[k].ray);
        const double r2 = dot(e, e) * o[k].w;
        if (r2 > 100 || (r2 > 12 && ++a.bad > 3)) a.live = false;
        else if (r2 < 6) a.bad = 0;
    }
    return true;
}

void GroundTracker::drop_oldest() {
    // What is held of the next one: where it is now, the correction faded a little.
    const double dt = keys_[1].t - keys_[0].t;
    for (int i = 0; i < 6; i++) hold_[i] = base_[i] + (keys_[1].c[i] - base_[i]) * keep(i, dt);
    double R0[9], R[9];
    Vec3 C0, C;
    corrected(keys_[0].q, keys_[0].p, keys_[0].c, R0, &C0);
    for (Point& a : pt_) {
        if (!a.live || a.anchor < 0) continue;
        if (a.anchor == 0) {   // counted from the next one that saw it
            int k = 1;
            while (k < (int)keys_.size() && !(a.in >> k & 1)) k++;
            if (k >= (int)keys_.size()) { a.live = false; continue; }
            corrected(keys_[k].q, keys_[k].p, keys_[k].c, R, &C);
            const Vec3 x = C0 + mat_mul(R0, a.ray[0]) * (1.0 / a.rho) - C;
            const double d = norm(x);
            a.rho = std::min(kNear, std::max(kFar, 1.0 / std::max(0.5, d)));
            // What was known of it goes along, half: the pictures it came from are gone.
            const double sd = a.sd * a.rho;
            a.info = 0.5 / (sd * sd + 1e-12);
            a.rho0 = a.rho;
            a.anchor = k;
        }
        a.anchor--;
        a.in >>= 1;
        for (int k = 0; k + 1 < kKeys; k++) a.ray[k] = a.ray[k + 1];
    }
    keys_.erase(keys_.begin());
}

void GroundTracker::add_key(double t, const Quat& q, const Vec3& p, const double c[6]) {
    if ((int)keys_.size() == kKeys) drop_oldest();
    if (keys_.empty()) std::copy(c, c + 6, hold_);
    Key k;
    k.t = t;
    k.q = q;
    k.p = p;
    std::copy(c, c + 6, k.c);
    std::copy(turned_, turned_ + 3, k.turned);
    keys_.push_back(k);
    const int at = (int)keys_.size() - 1;
    double R[9];
    Vec3 C;
    corrected(q, p, c, R, &C);
    for (Point& a : pt_) {
        if (!a.live) continue;
        a.ray[at] = lens_.ray(a.u, a.v);
        a.in |= 1 << at;
        a.seen++;
        a.ku = a.u;
        a.kv = a.v;
        if (a.anchor < 0) {
            a.anchor = at;
            a.rho = a.rho0 = guess_rho(C, mat_mul(R, a.ray[at]));
            const double sd = 0.7 * a.rho + 0.02;
            a.info = 1.0 / (sd * sd);
            a.sd = 1;
        }
    }
    std::swap(key_, now_);
    now_[0] = key_[0]; now_[1] = key_[1]; now_[2] = key_[2];
}

// The key pictures' corrections and the corners' distances together.
void GroundTracker::refine() {
    const int K = (int)keys_.size(), D = 6 * K;
    if (K < 2) return;
    static_assert(kKeys <= 8, "Point::in is a byte");
    double S[(6 * kKeys) * (6 * kKeys)], g[6 * kKeys];
    double Wv[kPoints][6 * kKeys], V[kPoints], gv[kPoints];
    const double isig2 = lens_.f * lens_.f / (cfg_.px * cfg_.px);
    for (int it = 0; it < 3; it++) {
        std::fill(S, S + D * D, 0.0);
        std::fill(g, g + D, 0.0);
        double R[kKeys][9];
        Vec3 C[kKeys];
        for (int k = 0; k < K; k++) corrected(keys_[k].q, keys_[k].p, keys_[k].c, R[k], &C[k]);
        // the oldest held; each next one only so far from the one before
        for (int i = 0; i < 6; i++) {
            const double s = i < 3 ? cfg_.hold_p : cfg_.hold_deg * kDeg, w = 1 / (s * s);
            S[i * D + i] += w;
            g[i] -= w * (keys_[0].c[i] - hold_[i]);
        }
        for (int k = 1; k < K; k++) {
            const double dt = std::max(0.01, keys_[k].t - keys_[k - 1].t);
            for (int i = 0; i < 6; i++) {
                const double s = walk(i), w = 1 / (s * s * dt), kp = keep(i, dt);
                const double e = keys_[k].c[i] - base_[i] - kp * (keys_[k - 1].c[i] - base_[i]) + (i < 3 ? 0 : keys_[k].turned[i - 3] - keys_[k - 1].turned[i - 3]);
                const int a = 6 * (k - 1) + i, b = 6 * k + i;
                S[b * D + b] += w;
                S[a * D + a] += w * kp * kp;
                S[b * D + a] -= w * kp;
                g[b] -= w * e;
                g[a] += w * kp * e;
            }
        }
        for (int i = 0; i < kPoints; i++) {
            Point& a = pt_[i];
            V[i] = 0;
            if (!a.live || a.anchor < 0) continue;
            double* W = Wv[i];
            std::fill(W, W + D, 0.0);
            double vv = a.info, gg = -a.info * (a.rho - a.rho0);
            const int s = a.anchor;
            const Vec3 za = mat_mul(R[s], a.ray[s]);
            for (int k = 0; k < K; k++) {
                if (k == s || !(a.in >> k & 1)) continue;
                // times rho, so that a far corner stays a number: y = z_s + rho (C_s - C_k)
                const Vec3 dC = C[s] - C[k], y = za + dC * a.rho;
                const double len = norm(y);
                if (len < 1e-3) continue;
                const Vec3 h = y * (1 / len), z = mat_mul(R[k], a.ray[k]), e = h - z;
                const double r2 = dot(e, e) * isig2, w = isig2 / ((1 + r2 / 6) * (1 + r2 / 6));
                const double P[3][3] = { { (1 - h.x * h.x) / len, -h.x * h.y / len, -h.x * h.z / len },
                                         { -h.x * h.y / len, (1 - h.y * h.y) / len, -h.y * h.z / len },
                                         { -h.x * h.z / len, -h.y * h.z / len, (1 - h.z * h.z) / len } };
                double Js[3][6], Jk[3][6], Jr[3];
                const double ev[3] = { e.x, e.y, e.z }, dc[3] = { dC.x, dC.y, dC.z };
                const double zs[3] = { za.x, za.y, za.z }, zk[3] = { z.x, z.y, z.z };
                for (int m = 0; m < 3; m++) {
                    for (int j = 0; j < 3; j++) { Js[m][j] = P[m][j] * a.rho; Jk[m][j] = -Js[m][j]; }
                    // turning the anchor turns za: P (th x za); turning k turns z: -(th x z)
                    Js[m][3] = -P[m][1] * zs[2] + P[m][2] * zs[1];
                    Js[m][4] = P[m][0] * zs[2] - P[m][2] * zs[0];
                    Js[m][5] = -P[m][0] * zs[1] + P[m][1] * zs[0];
                    Jr[m] = P[m][0] * dc[0] + P[m][1] * dc[1] + P[m][2] * dc[2];
                }
                Jk[0][3] = 0;      Jk[0][4] = -zk[2]; Jk[0][5] = zk[1];
                Jk[1][3] = zk[2];  Jk[1][4] = 0;      Jk[1][5] = -zk[0];
                Jk[2][3] = -zk[1]; Jk[2][4] = zk[0];  Jk[2][5] = 0;
                for (int m = 0; m < 3; m++) {
                    vv += w * Jr[m] * Jr[m];
                    gg -= w * Jr[m] * ev[m];
                }
                const int hi = std::max(s, k), lo = std::min(s, k);
                const double (*Jh)[6] = hi == s ? Js : Jk;
                const double (*Jl)[6] = hi == s ? Jk : Js;
                for (int r = 0; r < 6; r++) {
                    double wh[3] = { w * Jh[0][r], w * Jh[1][r], w * Jh[2][r] };
                    double wl[3] = { w * Jl[0][r], w * Jl[1][r], w * Jl[2][r] };
                    double* sh = S + (6 * hi + r) * D;
                    double* sl = S + (6 * lo + r) * D + 6 * lo;
                    for (int j = 0; j <= r; j++) {
                        sh[6 * hi + j] += wh[0] * Jh[0][j] + wh[1] * Jh[1][j] + wh[2] * Jh[2][j];
                        sl[j] += wl[0] * Jl[0][j] + wl[1] * Jl[1][j] + wl[2] * Jl[2][j];
                    }
                    for (int j = 0; j < 6; j++) sh[6 * lo + j] += wh[0] * Jl[0][j] + wh[1] * Jl[1][j] + wh[2] * Jl[2][j];
                    g[6 * hi + r] -= wh[0] * ev[0] + wh[1] * ev[1] + wh[2] * ev[2];
                    g[6 * lo + r] -= wl[0] * ev[0] + wl[1] * ev[1] + wl[2] * ev[2];
                    W[6 * hi + r] += wh[0] * Jr[0] + wh[1] * Jr[1] + wh[2] * Jr[2];
                    W[6 * lo + r] += wl[0] * Jr[0] + wl[1] * Jr[1] + wl[2] * Jr[2];
                }
            }
            V[i] = vv;
            gv[i] = gg;
            for (int r = 0; r < D; r++) {
                if (W[r] == 0) continue;
                const double x = W[r] / vv;
                g[r] -= x * gg;
                double* sr = S + r * D;
                for (int j = 0; j <= r; j++) sr[j] -= x * W[j];
            }
        }
        if (!solve_sym(S, g, D)) return;
        for (int i = 0; i < D; i++) if (!std::isfinite(g[i]) || std::fabs(g[i]) > 5) return;
        double big = 0;
        for (int k = 0; k < K; k++)
            for (int i = 0; i < 6; i++) { keys_[k].c[i] += g[6 * k + i]; big = std::max(big, std::fabs(g[6 * k + i])); }
        for (int i = 0; i < kPoints; i++) {
            Point& a = pt_[i];
            if (!a.live || a.anchor < 0 || V[i] <= 0) continue;
            double r = gv[i];
            for (int j = 0; j < D; j++) r -= Wv[i][j] * g[j];
            a.rho = std::min(kNear, std::max(kFar, a.rho + r / V[i]));
            a.sd = std::min(1.0, 1.0 / std::sqrt(V[i]) / a.rho);
        }
        if (big < 1e-4) break;
    }
}

// New corners in the empty parts of the picture: the strongest of each cell.
void GroundTracker::corners(const uint8_t* mask) {
    const Img& im = now_[0];
    const int nx = im.w / kCellW, ny = im.h / kCellH;
    std::vector<int> cell((size_t)nx * ny, 0);
    int slot = 0, near = 0, far = 0;
    double R[9];
    Vec3 at;
    corrected(last_q_, last_p_, c_, R, &at);
    const double down = std::sin(cfg_.near_deg * kDeg);
    auto below = [&](double u, double v) { return mat_mul(R, lens_.ray(u, v)).z > down; };
    for (Point& a : pt_) {
        if (!a.live) continue;
        (below(a.u, a.v) ? near : far)++;
        const int cx = std::min(nx - 1, (int)a.u / kCellW), cy = std::min(ny - 1, (int)a.v / kCellH);
        cell[(size_t)cy * nx + cx]++;
    }
    int budget = 16;
    const int phase = (int)std::fmod(std::fabs(last_t_) * 1000, nx * ny);
    for (int q = 0; q < nx * ny && budget; q++) {
        const int c = (q * 37 + phase) % (nx * ny);   // (37: no divisor of the cells' count: all of them, scattered)
        if (cell[c]) continue;
        while (slot < kPoints && pt_[slot].live) slot++;
        if (slot >= kPoints) return;
        const int cx = c % nx, cy = c / nx, m = 8;
        const bool low = below((cx + 0.5) * kCellW, (cy + 0.5) * kCellH);
        if ((low ? near : far) >= (low ? cfg_.near_points : kPoints - cfg_.near_points)) continue;
        int bx = 0, by = 0;
        float best = low ? (float)cfg_.near_least : 3000;
        budget--;
        for (int y = std::max(m, cy * kCellH); y < std::min(im.h - m, (cy + 1) * kCellH); y += 2)
            for (int x = std::max(m, cx * kCellW); x < std::min(im.w - m, (cx + 1) * kCellW); x += 2) {
                const uint8_t* p = &im.px[(size_t)y * im.w + x];
                if (mask && !mask[(size_t)y * im.w + x]) continue;
                const int a = p[3] - p[-3], b = p[3 * im.w] - p[-3 * im.w], e = p[2 * im.w + 2] - p[-2 * im.w - 2], f = p[2 * im.w - 2] - p[-2 * im.w + 2];
                if (a * a + b * b + e * e + f * f < 500) continue;
                int32_t sxx = 0, sxy = 0, syy = 0;
                for (int j = -2; j <= 2; j++)
                    for (int i = -2; i <= 2; i++) {
                        const uint8_t* r = p + j * im.w + i;
                        const int gx = r[1] - r[-1], gy = r[im.w] - r[-im.w];
                        sxx += gx * gx; sxy += gx * gy; syy += gy * gy;
                    }
                const float d = (sxx - syy) * 0.5f, s = (sxx + syy) * 0.5f - std::sqrt(d * d + (float)sxy * sxy);
                if (s > best) { best = s; bx = x; by = y; }
            }
        if (!bx) continue;
        Point& n = pt_[slot];
        n = Point();
        n.live = true;
        n.u = (float)bx;
        n.v = (float)by;
        (low ? near : far)++;
    }
}

bool GroundTracker::step(const uint8_t* grey, const uint8_t* mask, int w, int h, const Lens& lens, double t, const Quat& q, const Vec3& p,
                         const Quat* gyro) {
    if (w < 160 || h < 90 || !std::isfinite(t) || !sane(q) || !finite(p)) return false;
    if (have_ && (w != last_[0].w || h != last_[0].h || t <= last_t_ || t - last_t_ > kMaxGapS)) {
        // Not a picture after the last one: the corners are lost, the correction stays (out_).
        const double c[6] = { c_[0], c_[1], c_[2], c_[3], c_[4], c_[5] };
        double b[6];
        std::copy(base_, base_ + 6, b);
        const Correction o = out_;
        const bool back = t <= last_t_;
        const std::vector<Known> k = next_;
        const int m = marked_;
        const double var = base_var_, at = mark_t_;
        reset();
        next_ = k;
        if (!back) {
            base_var_ = var;
            mark_t_ = at;
            std::copy(b, b + 6, base_);
            std::copy(c, c + 6, c_);
            std::copy(c, c + 6, last_c_);
            out_ = o;
            marked_ = m;
        }
    }
    lens_ = lens;
    build(grey, w, h, now_);
    if (gyro && sane(*gyro)) {
        // How far the filter turned the world since the last picture: not the camera's turning,
        // so the correction goes back by as much.
        const Quat world = motion::qnorm(motion::qmul(q, motion::qconj(*gyro)));
        if (have_ && world_ok_) {
            double d[3];
            motion::qlog(motion::qmul(world, motion::qconj(world_)), d);
            if (std::fabs(d[0]) + std::fabs(d[1]) + std::fabs(d[2]) < 0.5)
                for (int i = 0; i < 3; i++) { turned_[i] += d[i]; c_[3 + i] -= d[i]; }
        }
        world_ = world;
        world_ok_ = true;
    } else {
        world_ok_ = false;
    }
    double c[6];
    std::copy(c_, c_ + 6, c);
    followed_ = 0;
    if (have_) {
        double Ra[9], Rb[9], Rk[kKeys][9];
        Vec3 Ca, Cb, Ck[kKeys];
        corrected(last_q_, last_p_, last_c_, Ra, &Ca);
        corrected(q, p, c_, Rb, &Cb);
        for (size_t k = 0; k < keys_.size(); k++) corrected(keys_[k].q, keys_[k].p, keys_[k].c, Rk[k], &Ck[k]);
        for (Point& a : pt_) {
            if (!a.live) continue;
            // Where it should be now: its place in the world seen from here (one without a
            // place yet: where the turn alone puts it).
            const Vec3 z = mat_mul(Ra, lens_.ray(a.u, a.v));
            Vec3 now = z;
            if (a.anchor >= 0) {
                const Vec3 x = Ck[a.anchor] + mat_mul(Rk[a.anchor], a.ray[a.anchor]) * (1 / a.rho);
                const double d = norm(x - Ca);
                now = Ca + z * d - Cb;
            }
            double gu, gv;
            float fu = a.u, fv = a.v;
            if (lens_.project(mat_tmul(Rb, now), &gu, &gv)) { fu = (float)gu; fv = (float)gv; }
            a.live = follow(last_, now_, kLevels - 1, a.u, a.v, &fu, &fv);
            if (!a.live) continue;
            if (a.seen && !(a.ku == a.u && a.kv == a.v)) {
                // Lined up with the last key picture itself: small errors do not add up.
                float ku = fu, kv = fv;
                if (follow(key_, now_, 0, a.ku, a.kv, &ku, &kv) && std::fabs(ku - fu) + std::fabs(kv - fv) < 1.5f) { fu = ku; fv = kv; }
            }
            a.u = fu;
            a.v = fv;
            if (mask && !mask[(size_t)(int)fv * w + (int)fu]) { a.live = false; continue; }
            followed_++;
        }
    }
    bool ok = have_ && solve_now(t, q, p, c);
    const double pmax = cfg_.max_p, rmax = cfg_.max_deg * kDeg;
    if (ok && (std::hypot(std::hypot(c[0], c[1]), c[2]) > pmax || std::hypot(std::hypot(c[3], c[4]), c[5]) > rmax)) {
        ok = false;
        misses_ = 100;
    }
    const double dt = have_ ? t - last_t_ : 0;
    if (ok) {
        misses_ = 0;
        std::copy(c, c + 6, c_);
    } else {
        // Nothing to go by: on as the pose goes, the correction fading.
        for (int i = 0; i < 6; i++) c_[i] = base_[i] + (c_[i] - base_[i]) * std::exp(-dt / 3.0);
        if (++misses_ > 5) {   // start over, from new corners
            misses_ = 0;
            keys_.clear();
            for (Point& a : pt_) a.live = false;
        }
    }
    last_t_ = t;
    last_q_ = q;
    last_p_ = p;
    have_ = true;
    // A key picture when the view has moved on.
    double moved = 0;
    int n = 0, fresh = 0;
    for (const Point& a : pt_) {
        if (!a.live) continue;
        if (a.seen) { moved += std::hypot(a.u - a.ku, a.v - a.kv); n++; }
        else fresh++;
    }
    if (keys_.empty() || moved > cfg_.key_px * n || t - keys_.back().t > cfg_.key_max_s || (n < 30 && fresh > 8)) {
        add_key(t, q, p, c_);
        refine();
        if (ok) std::copy(keys_.back().c, keys_.back().c + 6, c_);
    }
    if (base_var_ >= 0) base_var_ += 0.2 * 0.2 * dt / 300;   // (the day changes slowly)
    if (!next_.empty()) take_known(t, q, p);
    next_.clear();
    corners(mask);
    std::swap(last_, now_);
    std::copy(c_, c_ + 6, last_c_);
    out_ = { t, { c_[0], c_[1], c_[2] }, { c_[3], c_[4], c_[5] }, ok || marked_ > 0 || out_.ok };
    return ok;
}

}  // namespace ar
