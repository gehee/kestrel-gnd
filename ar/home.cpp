#include "ar/home.hpp"

#include <algorithm>
#include <cmath>

namespace ar {

void Home::armed(const Vec3& p) {
    if (!finite(p)) return;
    clear();
    known_ = true;
    p_ = { p.x, p.y, 0 };
}

void Home::told(const Vec3& p, double dist_m, double dir_deg) {
    if (dist_m == 0 && known_ && finite(p)) {   // (what it says with no home at all, too)
        if (std::hypot(p.x - p_.x, p.y - p_.y) > kAwayM) zeros_ = std::min(zeros_ + 1, kSure);
        else if (zeros_ < kSure) zeros_ = 0;
        return;
    }
    if (dist_m > 0) zeros_ = 0;
    if (!finite(p) || !(dist_m > 0 && dist_m < 20000) || !std::isfinite(dir_deg)) return;
    const Vec3 h{ p.x + dist_m * std::cos(dir_deg * kDeg), p.y + dist_m * std::sin(dir_deg * kDeg), 0 };
    const double err = off_m(dist_m);
    if (known_ && norm(h - p_) < std::max(10.0, 2 * (err + err_))) {
        elsewhere_ = 0;
        if (by_answers_ && err < err_) { p_ = h; err_ = err; }
        return;
    }
    // Elsewhere, and the same elsewhere as the answer before.
    elsewhere_ = elsewhere_ && norm(h - last_) < std::max(10.0, 2 * err) ? elsewhere_ + 1 : 1;
    last_ = h;
    if (elsewhere_ < kSure) return;
    known_ = by_answers_ = true;
    p_ = h;
    err_ = err;
    elsewhere_ = 0;
}

}  // namespace ar
