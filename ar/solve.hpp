#pragma once
// The small sums ar/ground, ar/places and ar/marker share: a camera's direction to something
// against where it was seen, and the normal equations that come of it.
#include <algorithm>
#include <cmath>

#include "ar/geom.hpp"

namespace ar {

inline Vec3 mat_mul(const double R[9], const Vec3& v) {
    return { R[0] * v.x + R[1] * v.y + R[2] * v.z, R[3] * v.x + R[4] * v.y + R[5] * v.z, R[6] * v.x + R[7] * v.y + R[8] * v.z };
}
inline Vec3 mat_tmul(const double R[9], const Vec3& v) {
    return { R[0] * v.x + R[3] * v.y + R[6] * v.z, R[1] * v.x + R[4] * v.y + R[7] * v.z, R[2] * v.x + R[5] * v.y + R[8] * v.z };
}
inline Vec3 cross(const Vec3& a, const Vec3& b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }

// R turned by the small turn w about the world's axes.
inline void turn_by(const double w[3], const double R[9], double out[9]) {
    double m[9];
    motion::qmat(motion::qexp(w), m);
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) out[i * 3 + j] = m[i * 3] * R[j] + m[i * 3 + 1] * R[3 + j] + m[i * 3 + 2] * R[6 + j];
}

// h: the direction to a known place, z: the direction it was seen in (both world axes, unit),
// inv: 1 / its distance. e = h - z, and how it changes with the camera's place and turn.
inline void sight(const Vec3& h, const Vec3& z, double inv, double J[3][6], double e[3]) {
    const double a[3] = { h.x, h.y, h.z };
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) J[i][j] = ((i == j ? -1.0 : 0.0) + a[i] * a[j]) * inv;
    J[0][3] = 0;    J[0][4] = -z.z; J[0][5] = z.y;
    J[1][3] = z.z;  J[1][4] = 0;    J[1][5] = -z.x;
    J[2][3] = -z.y; J[2][4] = z.x;  J[2][5] = 0;
    e[0] = h.x - z.x;
    e[1] = h.y - z.y;
    e[2] = h.z - z.z;
}

// Into the normal equations: A's lower half (rows `stride` apart), and b, from the given corner.
inline void add_sight(const double J[3][6], const double e[3], double w, double* A, double* b, int stride) {
    for (int i = 0; i < 6; i++) {
        const double x = w * J[0][i], y = w * J[1][i], z = w * J[2][i];
        for (int j = 0; j <= i; j++) A[i * stride + j] += x * J[0][j] + y * J[1][j] + z * J[2][j];
        b[i] -= x * e[0] + y * e[1] + z * e[2];
    }
}

// A x = b for a symmetric positive n x n A (row-major, its lower half used); b becomes x.
inline bool solve_sym(double* A, double* b, int n) {
    for (int j = 0; j < n; j++) {
        double* rj = A + j * n;
        double d = rj[j];
        for (int k = 0; k < j; k++) d -= rj[k] * rj[k];
        if (!(d > 1e-12)) return false;
        d = std::sqrt(d);
        rj[j] = d;
        for (int i = j + 1; i < n; i++) {
            double* ri = A + i * n;
            double s = ri[j];
            for (int k = 0; k < j; k++) s -= ri[k] * rj[k];
            ri[j] = s / d;
        }
    }
    for (int i = 0; i < n; i++) {
        double s = b[i];
        for (int k = 0; k < i; k++) s -= A[i * n + k] * b[k];
        b[i] = s / A[i * n + i];
    }
    for (int i = n - 1; i >= 0; i--) {
        double s = b[i];
        for (int k = i + 1; k < n; k++) s -= A[k * n + i] * b[k];
        b[i] = s / A[i * n + i];
    }
    return true;
}

}  // namespace ar
