#include "ar/ghost_lines.hpp"

#include <algorithm>
#include <cmath>

#include "ar/scene.hpp"

namespace ar {

namespace {
constexpr double kReachM = 80, kReachLeastM = 40;   // how far off they are drawn
constexpr int kMany = 400;                          // points in one picture; over it, less far
constexpr int kMost = 600;                          // and never more, however they lie
constexpr double kFineM = 18;                        // every point to here, every second to twice as far, then every fourth
constexpr double kBelowM = 0.6;                     // under where the camera was: along it, it is seen and not in the eye
constexpr double kGoneM = 1.5, kNearFadeM = 5;      // nearer than this nothing, whole from there
constexpr double kPulseM = 30, kPulseMs = 12;       // the bright spots: so far apart, so fast
constexpr int kPieces = 3;                          // from one point to the next, near

Vec3 curve(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d, double u) {
    return (b * 2.0 + (c - a) * u + (a * 2.0 - b * 5.0 + c * 4.0 - d) * (u * u) + (b * 3.0 - a - c * 3.0 + d) * (u * u * u)) * 0.5;
}
}  // namespace

void GhostLines::Flight::smooth() {
    // Twice over its neighbours: the GPS's small steps, not the turns.
    const std::vector<P> was = at;
    box.clear();
    at.clear();
    auto inner = [&](size_t i) { return i > 0 && i + 1 < was.size() && !was[i].first && !was[i + 1].first; };
    auto once = [&](size_t i, int a) {
        const float P::*v = a == 0 ? &P::x : a == 1 ? &P::y : &P::z;
        return inner(i) ? (was[i - 1].*v + 2 * (was[i].*v) + was[i + 1].*v) / 4 : was[i].*v;
    };
    for (size_t i = 0; i < was.size(); i++) {
        P p = was[i];
        if (inner(i)) {
            p.x = (once(i - 1, 0) + 2 * once(i, 0) + once(i + 1, 0)) / 4;
            p.y = (once(i - 1, 1) + 2 * once(i, 1) + once(i + 1, 1)) / 4;
            p.z = (once(i - 1, 2) + 2 * once(i, 2) + once(i + 1, 2)) / 4;
        }
        put(p);
    }
}

void GhostLines::Flight::put(const P& p) {
    if (at.size() % kBlock == 0) box.push_back({ { p.x, p.y, p.z }, { p.x, p.y, p.z } });
    Box& b = box.back();
    const float v[3] = { p.x, p.y, p.z };
    for (int i = 0; i < 3; i++) {
        b.lo[i] = std::min(b.lo[i], v[i]);
        b.hi[i] = std::max(b.hi[i], v[i]);
    }
    at.push_back(p);
}

void GhostLines::add(const Pose& p) {
    if (!p.pos || !p.att || !p.north || !finite(p.p)) return;
    Flight& f = f_[now_];
    if (seen_ && norm(p.p - last_) > kJumpM) broken_ = true;
    seen_ = true;
    last_ = p.p;
    const P at{ (float)p.p.x, (float)p.p.y, (float)p.p.z, broken_ || f.at.empty() };
    if (!at.first) {
        const P& b = f.at.back();
        const double d = norm(p.p - Vec3{ b.x, b.y, b.z });
        if (d < f.gap) return;
        f.length += d;
    }
    broken_ = false;
    if ((int)f.at.size() == kPoints) {
        std::vector<P> all;
        all.swap(f.at);
        f.box.clear();
        f.at.reserve(kPoints);
        bool first = false;   // (of the pair: a break is not lost with the point that had it)
        for (size_t i = 0; i < all.size(); i++) {
            first |= all[i].first;
            if (i % 2) continue;
            P q = all[i];
            q.first = first;
            f.put(q);
            first = false;
        }
        f.gap *= 2;
    }
    if (f.at.empty()) f.at.reserve(kPoints);
    f.put(at);
}

void GhostLines::end() {
    seen_ = false;
    broken_ = true;
    if (f_[now_].length < kLeastM) {
        f_[now_].clear();
        return;
    }
    f_[now_].smooth();
    now_ = (now_ + 1) % (kFlights + 1);
    n_ = std::min(n_ + 1, kFlights);
    f_[now_].clear();
}

void GhostLines::clear() {
    for (Flight& f : f_) f.clear();
    n_ = now_ = 0;
    seen_ = false;
    broken_ = true;
}

void GhostLines::draw(const Pen& pen, double t, int flights, const SceneState& st) {
    const Vec3 eye = pen.eye() - Vec3{ 0, 0, kBelowM };   // (to them as they are kept)
    const float e[3] = { (float)eye.x, (float)eye.y, (float)eye.z };
    const float reach2 = (float)(reach_ * reach_);
    int near = 0, drawn = 0;
    Vec3 run[kBlock];
    float k[kBlock];
    // (the last flight first: it is the one that is not to be cut short)
    for (int back = 0; back < std::min(flights, n_); back++) {
        const Flight& f = of(back);
        const float a = back == 0 ? 0.95f : back == 1 ? 0.6f : 0.4f;
        const Rgb c = mix(st.pal.text, st.pal.after, 0.15f);
        int n = 0;
        auto flush = [&] {
            if (n > 1) {
                if (st.day) pen.line(run, n, false, 0.16, 4.0f, 15, st.pal.ground, 0.55f * a, Pen::kOver, k);
                pen.line(run, n, false, 0.075, 2.2f, 8, c, a, Pen::kAdd, k);
            }
            n = 0;
        };
        for (size_t b = 0; b < f.box.size(); b++) {
            float d2 = 0;
            for (int i = 0; i < 3; i++) {
                const float d = std::max(0.0f, std::max(f.box[b].lo[i] - e[i], e[i] - f.box[b].hi[i]));
                d2 += d * d;
            }
            if (d2 > reach2) { flush(); continue; }
            const size_t to = std::min(f.at.size(), (b + 1) * kBlock);
            for (size_t i = b * kBlock; i < to; i++) {
                const P& p = f.at[i];
                if (p.first) flush();
                const Vec3 w{ p.x, p.y, p.z + kBelowM };
                const Vec3 cam = pen.to_camera(w);
                const double d = norm(cam);
                if (d > reach_ || cam.z < -0.3 * d) { flush(); continue; }
                if (!p.first && i % (d < kFineM ? 1 : d < 2 * kFineM ? 2 : 4)) continue;
                const double off = std::clamp((d - kGoneM) / (kNearFadeM - kGoneM), 0.0, 1.0);
                const double far = std::min(1.0, (reach_ - d) / (0.4 * reach_));
                auto put = [&](const Vec3& at, double along) {
                    near++;
                    if (drawn >= kMost) { flush(); return; }
                    drawn++;
                    double s = std::fmod((along * f.gap - t * kPulseMs) / kPulseM, 1.0);
                    if (s < 0) s += 1;
                    const double spot = std::exp(-6 * (1 - s)) + std::max(0.0, 1 - 8 * s);   // (it comes on slowly behind, goes at once ahead)
                    run[n] = at;
                    k[n++] = (float)(off * far * (0.5 + 0.5 * std::min(1.0, spot)));
                    if (n < kBlock) return;
                    const Vec3 end = run[n - 1];
                    const float ke = k[n - 1];
                    flush();
                    run[0] = end;
                    k[0] = ke;
                    n = 1;
                };
                if (n && d < kFineM && !p.first) {   // near, a curve through them
                    auto world = [&](size_t j) { const P& q = f.at[j]; return Vec3{ q.x, q.y, q.z + kBelowM }; };
                    const Vec3 p1 = world(i - 1), p0 = f.at[i - 1].first ? p1 : world(i - 2);
                    const Vec3 p3 = i + 1 < f.at.size() && !f.at[i + 1].first ? world(i + 1) : w;
                    for (int j = 1; j < kPieces; j++) {
                        const double u = (double)j / kPieces;
                        put(curve(p0, p1, w, p3, u), (double)i - 1 + u);
                    }
                }
                put(w, (double)i);
            }
        }
        flush();
    }
    reach_ = std::clamp(reach_ * (near > kMany ? 0.97 : near < kMany * 0.8 ? 1.01 : 1.0), kReachLeastM, kReachM);
}

}  // namespace ar
