#pragma once
// Where a direction in the camera's axes (x right, y down, z out of the lens) lands in the
// picture, in the picture's pixels.
//
// FPV cameras are wide: an equidistant fisheye (distance from the centre proportional to
// the angle off the axis, r = f * theta) is the default, as g3ar found for the Avata 2. A
// pinhole is there for narrow or undistorted pictures. f is per camera and still to be
// measured on ours; fisheye_hfov() sets it from the picture's horizontal field of view.
#include <algorithm>
#include <cmath>

#include "ar/geom.hpp"

namespace ar {

struct Lens {
    enum Kind { kFisheye, kPinhole };
    Kind kind = kFisheye;
    int w = 1920, h = 1080;          // the picture
    double f = 814.0;                // pixels per radian (fisheye) or focal length in pixels (pinhole)
    double cx = 960.0, cy = 540.0;   // the optical centre
    double max_deg = 100.0;          // fisheye: farther off the axis than this is not drawn
    double k1 = 0, k2 = 0;           // fisheye: r = f theta (1 + k1 theta^2 + k2 theta^4)

    static Lens fisheye_hfov(int w, int h, double hfov_deg) {
        Lens l;
        l.w = w;
        l.h = h;
        l.cx = w / 2.0;
        l.cy = h / 2.0;
        l.f = (w / 2.0) / (hfov_deg * 0.5 * kDeg);
        return l;
    }

    // False when the direction cannot be drawn (behind a pinhole, or too far off a
    // fisheye's axis). A point that projects may still be outside the picture.
    bool project(const Vec3& c, double* u, double* v) const {
        if (kind == kPinhole) {
            if (c.z < 0.05 * std::sqrt(c.x * c.x + c.y * c.y + c.z * c.z)) return false;
            *u = cx + f * c.x / c.z;
            *v = cy + f * c.y / c.z;
            return true;
        }
        const double r = std::sqrt(c.x * c.x + c.y * c.y);
        const double theta = std::atan2(r, c.z);
        if (theta > max_deg * kDeg) return false;
        if (r < 1e-12) { *u = cx; *v = cy; return true; }
        const double t2 = theta * theta, k = f * theta * (1 + t2 * (k1 + t2 * k2)) / r;
        *u = cx + k * c.x;
        *v = cy + k * c.y;
        return true;
    }

    // The direction, unit, that a pixel looks in.
    Vec3 ray(double u, double v) const {
        const double x = (u - cx) / f, y = (v - cy) / f, r = std::sqrt(x * x + y * y);
        if (r < 1e-12) return { 0, 0, 1 };
        double th = r;
        if (kind == kPinhole) th = std::atan(r);
        else if (k1 != 0 || k2 != 0)
            for (int i = 0; i < 4; i++) {
                const double t2 = th * th;
                th -= (th * (1 + t2 * (k1 + t2 * k2)) - r) / std::max(0.2, 1 + t2 * (3 * k1 + t2 * 5 * k2));
            }
        const double s = std::sin(th) / r;
        return { x * s, y * s, std::cos(th) };
    }

    bool inside(double u, double v, double margin = 0) const {
        return u >= margin && v >= margin && u <= w - margin && v <= h - margin;
    }
};

}  // namespace ar
