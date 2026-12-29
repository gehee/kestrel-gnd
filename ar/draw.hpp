#pragma once
// How the AR draws: points in the world (ar/geom's NED) bent through the lens into the
// picture, as strips of light and flat shapes in one mesh of triangles. Everything drawn
// over one picture shares one Pen: the pose is turned into a matrix once, and nothing is
// allocated once the mesh has grown to a picture's size.
//
// Colours are premultiplied. kAdd is light (it covers some as well, add_alpha: the VRX
// Pro's screen drops what has no alpha at all), kOver covers.
#include <vector>

#include "ar/geom.hpp"
#include "ar/lanes.hpp"
#include "ar/lens.hpp"

namespace ar {

struct Rgb {
    float r = 1, g = 1, b = 1;
};
inline Rgb mix(const Rgb& a, const Rgb& b, float k) {
    return { a.r + (b.r - a.r) * k, a.g + (b.g - a.g) * k, a.b + (b.b - a.b) * k };
}

struct P2 {
    float x, y;   // picture pixels
    float w;      // half the strip's width there
    float k;      // its brightness there (0..1)
};

struct Mesh2D {
    std::vector<float> v;   // per vertex x, y, r, g, b, a - premultiplied; triangles
    std::vector<P2> run;    // a line's points while it is drawn (kept, not to allocate them again)
    int vertices() const { return (int)(v.size() / 6); }
    void clear() { v.clear(); }
    void vertex(float x, float y, float r, float g, float b, float a) {
        const size_t n = v.size();
        v.resize(n + 6);
        float* p = &v[n];
        p[0] = x; p[1] = y; p[2] = r; p[3] = g; p[4] = b; p[5] = a;
    }
    float* grow(int vertices) {   // room for so many more: all of their figures to be written
        const size_t n = v.size();
        v.resize(n + 6 * (size_t)vertices);
        return &v[n];
    }
};

struct Pose;

// A circle in the world: its centre, two unit axes across it, and its radius.
struct Hoop {
    Vec3 c, x{ 0, 1, 0 }, y{ 0, 0, -1 };
    double r = 3;
    Vec3 at(double u, double v) const { return c + x * (u * r) + y * (v * r); }   // in its radii
};

class Pen {
public:
    enum Mode { kAdd, kOver };
    static constexpr double kNearM = 0.5;   // nearer to the camera than this: not drawn

    Pen(const Lens& lens, const Pose& pose, float add_alpha, Mesh2D* out);

    const Lens& lens() const { return lens_; }
    const Vec3& eye() const { return eye_; }
    Mesh2D* mesh() const { return out_; }
    float scale() const { return (float)lens_.h / 1080.0f; }   // pixels here to one at 1080p

    // From the camera to w, in the camera's axes.
    Vec3 to_camera(const Vec3& w) const {
        const double x = w.x - eye_.x, y = w.y - eye_.y, z = w.z - eye_.z;
        return { m_[0] * x + m_[1] * y + m_[2] * z, m_[3] * x + m_[4] * y + m_[5] * z, m_[6] * x + m_[7] * y + m_[8] * z };
    }
    // Where w is in the picture, and how far. False: it cannot be drawn.
    bool point(const Vec3& w, double* u, double* v, double* d = nullptr) const;
    // The same for the many corners of what is solid (ar/solid.hpp), in single precision:
    // within a hundredth of a pixel, and several times as fast on the goggles.
    bool corner(const Vec3& w, float* u, float* v, double* d) const {
        const double wx = w.x - eye_.x, wy = w.y - eye_.y, wz = w.z - eye_.z;
        if (lens_.kind != Lens::kFisheye) { double x = 0, y = 0; const bool ok = point(w, &x, &y, d); *u = (float)x; *v = (float)y; return ok; }
        const float fx = (float)wx, fy = (float)wy, fz = (float)wz;
        const float x = mf_[0] * fx + mf_[1] * fy + mf_[2] * fz, y = mf_[3] * fx + mf_[4] * fy + mf_[5] * fz, z = mf_[6] * fx + mf_[7] * fy + mf_[8] * fz;
        const float r2 = x * x + y * y, l = std::sqrt(r2 + z * z);
        *d = l;
        *u = *v = 0;
        if (l < (float)kNearM) return false;
        const float r = std::sqrt(r2), az = std::fabs(z);
        if (r < 1e-6f) { *u = cx_; *v = cy_; return z > 0; }
        // The angle off the axis: the arc tangent of the smaller over the larger (Abramowitz and Stegun 4.4.49).
        const float q = r < az ? r / az : az / r, q2 = q * q;
        float th = q * (1 + q2 * (-0.3333314528f + q2 * (0.1999355085f + q2 * (-0.1420889944f + q2 * (0.1065626393f +
                   q2 * (-0.0752896400f + q2 * (0.0429096138f + q2 * (-0.0161657367f + q2 * 0.0028662257f))))))));
        if (r >= az) th = 1.57079633f - th;
        if (z < 0) th = 3.14159265f - th;
        if (th > most_) return false;
        const float t2 = th * th, k = f_ * th * (1 + t2 * (k1_ + t2 * k2_)) / r;
        *u = cx_ + k * x;
        *v = cy_ + k * y;
        return true;
    }
    // Four of them at once: where, how far (u, v, d), and which can be drawn.
    I4 corners(const Vec3* const w[4], F4* u, F4* v, F4* d) const {
        const double ex = eye_.x, ey = eye_.y, ez = eye_.z;
        const F4 wx{ (float)(w[0]->x - ex), (float)(w[1]->x - ex), (float)(w[2]->x - ex), (float)(w[3]->x - ex) };
        const F4 wy{ (float)(w[0]->y - ey), (float)(w[1]->y - ey), (float)(w[2]->y - ey), (float)(w[3]->y - ey) };
        const F4 wz{ (float)(w[0]->z - ez), (float)(w[1]->z - ez), (float)(w[2]->z - ez), (float)(w[3]->z - ez) };
        const F4 x = mf_[0] * wx + mf_[1] * wy + mf_[2] * wz, y = mf_[3] * wx + mf_[4] * wy + mf_[5] * wz, z = mf_[6] * wx + mf_[7] * wy + mf_[8] * wz;
        const F4 r2 = x * x + y * y, l = sqrt4(r2 + z * z), r = max4(sqrt4(r2), all4(1e-6f)), az = pick4(z < 0, -z, z);
        const I4 side = r >= az;
        const F4 q = min4(r, az) / max4(r, az), q2 = q * q;
        F4 th = q * (1 + q2 * (-0.3333314528f + q2 * (0.1999355085f + q2 * (-0.1420889944f + q2 * (0.1065626393f +
                q2 * (-0.0752896400f + q2 * (0.0429096138f + q2 * (-0.0161657367f + q2 * 0.0028662257f))))))));
        th = pick4(side, 1.57079633f - th, th);
        th = pick4(z < 0, 3.14159265f - th, th);
        const F4 t2 = th * th, k = f_ * th * (1 + t2 * (k1_ + t2 * k2_)) / r;
        *u = cx_ + k * x;
        *v = cy_ + k * y;
        *d = l;
        return (l >= (float)kNearM) & (th <= most_);
    }
    // Nothing within r of w is in the picture: sure when true, and cheap (no angle worked out).
    bool misses(const Vec3& w, double r) const {
        if (edge_y_ <= 0) return false;
        const Vec3 c = to_camera(w);
        const double l = norm(c);
        // In the picture the angle off the axis, up or down, is within edge_y_, and its sine is less still;
        // and no angle is more than its corner's.
        return std::fabs(c.y) - edge_y_ * l > r * (1 + edge_y_) || c.z - corner_ * l < -r * (1 + std::fabs(corner_));
    }
    // And whether it is in it, by margin pixels.
    bool sees(const Vec3& w, double margin) const {
        double u, v;
        return point(w, &u, &v) && lens_.inside(u, v, margin);
    }

    void vtx(float x, float y, const Rgb& c, float a, Mode mode) const {
        out_->vertex(x, y, c.r * a, c.g * a, c.b * a, mode == kAdd ? a * add_ : a);
    }
    // Along 2D points, its middle at alpha a (times each point's k), fading to nothing at its
    // edges: a line of light, or a soft dark line.
    void strip(const P2* p, int n, bool closed, const Rgb& c, float a, Mode mode) const;
    // The same along world points: width_m to each side as seen from here, kept between min_px
    // and max_px. Broken where a point cannot be drawn; skipped if all of it is out of the picture.
    void line(const Vec3* pts, int n, bool closed, double width_m, float min_px, float max_px, const Rgb& c, float a,
              Mode mode, const float* k = nullptr) const;
    void line(const std::vector<Vec3>& pts, bool closed, double width_m, float min_px, float max_px, const Rgb& c, float a,
              Mode mode, const std::vector<float>* k = nullptr) const {
        line(pts.data(), (int)pts.size(), closed, width_m, min_px, max_px, c, a, mode, k ? k->data() : nullptr);
    }
    // A circle s of the hoop's radius, in steps pieces (64 at most).
    void ring(const Hoop& h, double s, int steps, double width_m, float min_px, float max_px, const Rgb& c, float a, Mode mode) const;

    // Flat shapes, in picture pixels.
    void rect(float x, float y, float w, float h, const Rgb& c, float a) const;
    void disc(float x, float y, float r, const Rgb& c, float a, int sides = 10) const;
    void glow(float x, float y, float r, const Rgb& c, float a) const;   // a in the middle, nothing at r
    void stroke(float x0, float y0, float x1, float y1, float w, const Rgb& c, float a) const;
    // An arrowhead with its tip at (x, y), pointing along (fx, fy), s long, dark round it.
    void head(float x, float y, float fx, float fy, float s, const Rgb& c, const Rgb& ground, float a = 1) const;
    // One m pixels inside the picture's edge, towards a direction in the camera's axes. Where its
    // tip is, and which way it points, in tip and way (nullptr: not wanted).
    void arrow(const Vec3& cam, const Rgb& c, const Rgb& ground, double m, float s, float tip[2] = nullptr, float way[2] = nullptr) const;

private:
    Lens lens_;
    Vec3 eye_;
    double m_[9];   // camera from world
    float mf_[9];
    float add_;
    float f_, cx_, cy_, k1_, k2_, most_;   // the lens, for corner()
    double edge_y_ = 0, corner_ = -1;             // the picture's upper and lower edge, radians, and the cosine of its corner (0: not worked out)
    Mesh2D* out_;
};

}  // namespace ar
