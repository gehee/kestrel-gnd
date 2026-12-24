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
    float add_;
    Mesh2D* out_;
};

}  // namespace ar
