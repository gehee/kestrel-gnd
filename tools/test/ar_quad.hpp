#pragma once
// A made-up quad flying over the made-up field (ar_field): where it truly is, what its flight
// controller would answer, and the pictures its camera takes.
#include <cstdint>
#include <cstring>
#include <vector>

#include "ar/session.hpp"
#include "ar/solve.hpp"
#include "tools/test/ar_field.hpp"

namespace ar_quad {

using namespace ar;

constexpr int kW = 480, kH = 270;
constexpr double kG = 9.80665, kRest = 4.0, kTilt = 20;
constexpr double kNose = 70;     // which way it stood, from north: nothing tells goggles without a GPS

// Off the ground, and round and round a field: up and down, faster and slower.
inline Vec3 round_field(double t) {
    const double s = std::max(0.0, t - kRest);
    // The way round: an angle that starts from rest.
    const double w = 0.32, ph = s < 6 ? w * (s * s * s / 36 - s * s * s * s / 432) : w * (3 + (s - 6));
    const double up = s < 5 ? 6 * (10 * std::pow(s / 5, 3) - 15 * std::pow(s / 5, 4) + 6 * std::pow(s / 5, 5)) : 6;
    return { 25 * std::sin(ph), 25 * (1 - std::cos(ph)) + 4 * std::sin(1.3 * ph) * (1 - std::cos(ph)) * 0.5, -0.15 - up - 1.5 * (1 - std::cos(2 * ph)) * (up / 6) };
}
inline double nose_field(double t) {
    const double s = std::max(0.0, t - kRest);
    return 0.32 * (s < 6 ? s * s * s / 36 - s * s * s * s / 432 : 3 + (s - 6));
}
// The way it flies: where it is, and where its nose points, radians.
struct Way { Vec3 (*place)(double); double (*nose)(double); };
inline Way way{ round_field, nose_field };
inline double air = 0.3;         // how much the air holds it back, 1/s
inline double shake = 1;         // and how strong once it flies: 1, 0.15 m/s2 and 0.4 degrees a second at the most
inline double answers = 75;      // so many a second (recorded flights: 50, and a shake of 3 to 4)
inline int dice = 5;             // its sensors' noise: another flight's
inline Vec3 place(double t) { return way.place(t); }
inline Vec3 rate(double t) { return (place(t + 0.005) - place(t - 0.005)) * 100; }
inline Vec3 push(double t) {            // what its accelerometer feels, the world's axes
    const Vec3 a = (place(t + 0.01) - place(t) * 2 + place(t - 0.01)) * 1e4;
    return a - Vec3{ 0, 0, kG };
}
// Leaning as a quad does: its propellers push along its own up axis, the air holds it back.
inline Quat frame_at(double t) {
    const Vec3 v = rate(t);
    Vec3 up = push(t) + v * air;
    up = up * (1 / norm(up));
    const double h = way.nose(t);
    const Vec3 ahead{ std::cos(h), std::sin(h), 0 }, z = up * -1;
    Vec3 y = cross(z, ahead);
    y = y * (1 / norm(y));
    const Vec3 x = cross(y, z);
    const double m[9] = { x.x, y.x, z.x, x.y, y.y, z.y, x.z, y.z, z.z };
    return from_matrix(m);
}
inline Pose truth(double t) {
    Pose p;
    p.q = motion::qmul(frame_at(t), camera_mount(kTilt));
    p.p = place(t);
    p.att = p.north = p.pos = true;
    return p;
}

struct Quad {
    Session* s;
    double nose = kNose;
    int k = 0;
    // The flight controller's answers up to t.
    void until(double t) {
        for (; k / answers < t; k++) {
            const double at = k / answers, m = at - FcGyro::kLateS;
            const Quat q = frame_at(m), c = motion::qconj(q);
            const Vec3 f = rotate(c, push(m));
            double w[3];
            motion::qlog(motion::qmul(motion::qconj(frame_at(m - 0.005)), frame_at(m + 0.005)), w);
            auto n = [&](int i) { return ((ar_field::hash(k, i, dice) & 1023) / 511.5 - 1) * (m > kRest ? shake : 1); };
            const double r = 100 / kDeg * FcGyro::kPerDps, g = 2048 / kG;
            const int16_t v[6] = { (int16_t)(f.x * g + 30 * n(0) + 20), (int16_t)(-f.y * g + 30 * n(1) - 15), (int16_t)(-f.z * g + 30 * n(2)),
                                   (int16_t)(w[0] * r + 6 * n(3) + 5), (int16_t)(-w[1] * r + 6 * n(4) - 8), (int16_t)(-w[2] * r + 6 * n(5) + 3) };
            uint8_t b[18] = {};
            std::memcpy(b, v, 12);   // (little-endian here as there)
            s->fc_answer(at, 102, b, 18);
            if (k % 8 == 0) {
                const Quat e = frame_at(at - 0.01);
                double R[9];
                motion::qmat(e, R);
                s->fc_attitude(at, std::atan2(R[7], R[8]) / kDeg, -std::asin(R[6]) / kDeg, std::fmod(std::atan2(R[3], R[0]) / kDeg + nose + 720, 360));
            }
        }
    }
};

// The sensor reads its rows one after the other, as the real ones do.
inline void shoot(const ar_field::World& f, double t, int seed, std::vector<uint8_t>* g) {
    static const Lens L = Lens::fisheye_hfov(kW, kH, 127);
    g->resize((size_t)kW * kH);
    for (int y = 0; y < kH; y++) {
        const Pose p = truth(t + ((double)y / kH - 0.5) * VioConfig().readout_s);
        for (int x = 0; x < kW; x++) {
            const double v = f.shade(p.p, rotate(p.q, L.ray(x, y))) + ((int)(ar_field::hash(x, y, seed) & 7) - 3.5);
            (*g)[(size_t)y * kW + x] = (uint8_t)std::min(255.0, std::max(0.0, v));
        }
    }
}

}  // namespace ar_quad
