#include "ar/marker.hpp"

#include <algorithm>
#include <cmath>

#include "ar/solve.hpp"

namespace ar {

namespace {
constexpr double kSig = 1.0 / 400;     // a corner's direction, radians: half a pixel or so
constexpr double kPoseSd = 0.004;      // and the pose's own unevenness between the sightings

double cost(const std::vector<SeenFrom>& f, const Marker& m, double* A, double* b) {
    double sum = 0;
    for (const SeenFrom& s : f)
        for (int i = 0; i < 4; i++) {
            const Vec3 x = m.corner(i), y = x - s.p, arm = x - m.c;
            const double d = std::max(0.2, norm(y));
            const Vec3 h = y * (1 / d), e = h - rotate(s.q, s.s.ray[i]);
            const double s2 = kSig * kSig + kPoseSd * kPoseSd, r2 = dot(e, e) / s2;
            sum += std::log1p(r2 / 6) * 6;
            if (!A) continue;
            const double w = 1 / s2 / (1 + r2 / 6);
            const double hh[3] = { h.x, h.y, h.z }, a[3] = { arm.x, arm.y, arm.z }, ee[3] = { e.x, e.y, e.z };
            double J[3][6];
            for (int r = 0; r < 3; r++) {
                for (int c = 0; c < 3; c++) J[r][c] = ((r == c) - hh[r] * hh[c]) / d;
                // turning the marker by w moves the corner by w x arm
                J[r][3] = -J[r][1] * a[2] + J[r][2] * a[1];
                J[r][4] = J[r][0] * a[2] - J[r][2] * a[0];
                J[r][5] = -J[r][0] * a[1] + J[r][1] * a[0];
            }
            add_sight(J, ee, w, A, b, 6);
        }
    return sum;
}

double fit(const std::vector<SeenFrom>& f, Marker* m, int iters) {
    double now = cost(f, *m, nullptr, nullptr), damp = 1e-3;
    for (int it = 0; it < iters; it++) {
        double A[36] = {}, b[6] = {};
        cost(f, *m, A, b);
        for (int i = 0; i < 6; i++) A[i * 7] *= 1 + damp;
        for (int i = 0; i < 6; i++) A[i * 7] += 1e-6;
        if (!solve_sym(A, b, 6)) return 1e18;
        Marker n = *m;
        n.c = n.c + Vec3{ b[0], b[1], b[2] };
        const double w[3] = { b[3], b[4], b[5] };
        n.q = motion::qnorm(motion::qmul(motion::qexp(w), n.q));
        const double c = cost(f, n, nullptr, nullptr);
        if (!std::isfinite(c) || c > now) { damp *= 10; continue; }
        const bool done = now - c < 1e-6 * now;
        *m = n;
        now = c;
        damp = std::max(1e-9, damp * 0.1);
        if (done) break;
    }
    return now;
}
}  // namespace

void MarkerEye::look(const TagReader::Pic& im, const TagReader::Pic* full, const Lens& lens, double t, const std::vector<Marker>& known,
                     std::vector<Sighting>* seen, std::vector<Known>* corners) {
    seen->clear();
    corners->clear();
    reader_.read(im, full, &tags_);
    for (const Tag& g : tags_) {
        Sighting s;
        s.t = t;
        s.id = g.id;
        for (int i = 0; i < 4; i++) {
            const double u = full ? (g.u[i] - 0.5) / 2 : g.u[i], v = full ? (g.v[i] - 0.5) / 2 : g.v[i];
            s.ray[i] = lens.ray(u, v);
        }
        seen->push_back(s);
        for (const Marker& m : known)
            if (m.id == g.id)
                for (int i = 0; i < 4; i++) corners->push_back({ m.corner(i), 0.02, s.ray[i] });
    }
}

double marker_angle(const Sighting& s) {
    double a = 0;
    for (int i = 0; i < 4; i++) a = std::max(a, norm(s.ray[i] - s.ray[(i + 1) & 3]));
    return a;
}

bool place_marker(const std::vector<SeenFrom>& from, double size, Marker* out) {
    if (from.empty() || !(size > 0.02 && size < 10)) return false;
    // Started from the one it looks largest in, faced every which way; a small flat square looks
    // much the same leaning to one side and to the other, so more than one start is followed.
    const SeenFrom* near = &from[0];
    for (const SeenFrom& f : from) if (marker_angle(f.s) > marker_angle(near->s)) near = &f;
    const Sighting& s = near->s;
    const double angle = marker_angle(s);
    if (angle < 0.01) return false;
    Vec3 mid = (s.ray[0] + s.ray[1] + s.ray[2] + s.ray[3]) * 0.25, x = (s.ray[1] + s.ray[2]) - (s.ray[0] + s.ray[3]);
    mid = mid * (1 / norm(mid));
    x = x - mid * dot(x, mid);
    if (norm(x) < 1e-6) return false;
    x = x * (1 / norm(x));
    const Vec3 y = cross(mid, x);
    // camera from marker, facing the camera, as a quaternion: through the turn that takes z to mid
    Quat q0;
    {
        const double m[9] = { x.x, y.x, mid.x, x.y, y.y, mid.y, x.z, y.z, mid.z };
        const double tr = m[0] + m[4] + m[8];
        const int k = tr > 0 ? 0 : m[0] > m[4] && m[0] > m[8] ? 1 : m[4] > m[8] ? 2 : 3;
        if (k == 0) q0 = { 1 + tr, m[7] - m[5], m[2] - m[6], m[3] - m[1] };
        else if (k == 1) q0 = { m[7] - m[5], 1 + m[0] - m[4] - m[8], m[1] + m[3], m[2] + m[6] };
        else if (k == 2) q0 = { m[2] - m[6], m[1] + m[3], 1 + m[4] - m[0] - m[8], m[5] + m[7] };
        else q0 = { m[3] - m[1], m[2] + m[6], m[5] + m[7], 1 + m[8] - m[0] - m[4] };
        q0 = motion::qnorm(q0);
    }
    double best = 1e18;
    Marker found;
    for (int a = -1; a <= 1; a++)
        for (int b = -1; b <= 1; b++) {
            const double w[3] = { a * 0.9, b * 0.9, 0 };
            Marker m;
            m.size = size;
            m.id = s.id;
            m.c = near->p + rotate(near->q, mid) * (size / angle);
            m.q = motion::qnorm(motion::qmul(near->q, motion::qmul(q0, motion::qexp(w))));
            const double c = fit(from, &m, 25);
            if (c < best) { best = c; found = m; }
        }
    // The root mean square, in standard deviations, of 2 numbers a corner.
    const double rms = std::sqrt(best / (8.0 * from.size()));
    if (!(rms < 2.5) || !finite(found.c) || norm(found.c - near->p) > 60) return false;
    *out = found;
    return true;
}

}  // namespace ar
