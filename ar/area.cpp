#include "ar/area.hpp"

#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "ar/field.hpp"
#include "ar/scene.hpp"

namespace ar {

namespace {
double cross(const Vec3& o, const Vec3& a, const Vec3& b) { return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x); }

bool meet(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d) {
    const double p = cross(a, b, c), q = cross(a, b, d), r = cross(c, d, a), s = cross(c, d, b);
    if (p == 0 && q == 0) {   // on one line: only if they overlap on it
        return std::max(std::min(a.x, b.x), std::min(c.x, d.x)) <= std::min(std::max(a.x, b.x), std::max(c.x, d.x)) &&
               std::max(std::min(a.y, b.y), std::min(c.y, d.y)) <= std::min(std::max(a.y, b.y), std::max(c.y, d.y));
    }
    return (p <= 0) != (q <= 0) && (r <= 0) != (s <= 0);
}
}  // namespace

// ---- the polygon

double Area::room(const Vec3& p) const {
    double near = 1e18;
    bool in = false;
    for (int i = 0, j = n - 1; i < n; j = i++) {
        const double ax = c[j].x, ay = c[j].y, dx = c[i].x - ax, dy = c[i].y - ay, px = p.x - ax, py = p.y - ay;
        const double l = dx * dx + dy * dy, f = l > 0 ? std::min(1.0, std::max(0.0, (px * dx + py * dy) / l)) : 0;
        const double ex = px - f * dx, ey = py - f * dy;
        near = std::min(near, ex * ex + ey * ey);
        if ((c[i].y > p.y) != (ay > p.y) && px < (p.y - ay) / dy * dx) in = !in;
    }
    return (in ? 1 : -1) * std::sqrt(near);
}

double Area::square_m() const {
    double s = 0;
    for (int i = 1; i + 1 < n; i++) s += cross(c[0], c[i], c[i + 1]);
    return std::fabs(s) / 2;
}

bool Area::clear(const Vec3& a, const Vec3& b) const {
    for (int i = 0, j = n - 1; i < n; j = i++) if (meet(a, b, c[j], c[i])) return false;
    return true;
}

void PlayArea::set(const Area& a) {
    a_ = a;
    widest_ = 0;
    if (!a.ok()) return;
    double x1 = x0_ = a.c[0].x, y1 = y0_ = a.c[0].y;
    for (int i = 1; i < a.n; i++) {
        x0_ = std::min(x0_, a.c[i].x);
        y0_ = std::min(y0_, a.c[i].y);
        x1 = std::max(x1, a.c[i].x);
        y1 = std::max(y1, a.c[i].y);
    }
    dx_ = std::max(0.01, (x1 - x0_) / kN);
    dy_ = std::max(0.01, (y1 - y0_) / kN);
    reach_ = std::hypot(dx_, dy_) / 2;
    int best = 0;
    for (int i = 0; i < kN * kN; i++) {
        room_[i] = (float)a.room(middle(i));
        if (room_[i] > room_[best]) best = i;
    }
    // The widest place, from the best cell on.
    Vec3 p = middle(best);
    widest_ = a.room(p);
    for (double step = reach_; step > 0.02; step /= 2)
        for (int k = 0; k < 8; k++) {
            const Vec3 q = p + Vec3{ std::cos(k * kPi / 4), std::sin(k * kPi / 4), 0 } * step;
            const double r = a.room(q);
            if (r > widest_) { widest_ = r; p = q; k = -1; }
        }
}

bool PlayArea::at_least(const Vec3& p, double m) const {
    const double x = (p.x - x0_) / dx_, y = (p.y - y0_) / dy_;
    if (!(x >= 0 && y >= 0 && x < kN && y < kN)) return m <= 0 && a_.room(p) >= m;
    const int i = (int)x * kN + (int)y;
    const Vec3 c = middle(i);
    const double off = std::hypot(p.x - c.x, p.y - c.y) + 1e-3;   // (the room changes no faster than this)
    if (room_[i] - off >= m) return true;
    if (room_[i] + off < m) return false;
    return a_.room(p) >= m;
}

int PlayArea::spots(Rng& rng, double room, const Vec3& home, double clear_m, Vec3* out, int want) const {
    if (!ok() || room > widest_ + 0.1) return 0;
    uint16_t cell[kN * kN];   // the ones that may have such a place
    int m = 0, got = 0;
    for (int i = 0; i < kN * kN; i++) if (room_[i] + reach_ >= room) cell[m++] = (uint16_t)i;
    auto take = [&](const Vec3& p) {
        if (std::hypot(p.x - home.x, p.y - home.y) >= clear_m && at_least(p, room)) out[got++] = p;
    };
    if (!m) return 0;
    for (int k = 0; k < want * 6 && got < want; k++)
        take(middle(cell[rng.next() % m]) + Vec3{ rng.in(-0.5, 0.5) * dx_, rng.in(-0.5, 0.5) * dy_, 0 });
    // None by luck: looked for all over it, before there is said to be none.
    if (got) return got;
    for (int i = 0; i < m && got < want; i++)
        for (int k = 0; k < 25 && got < want; k++)
            take(middle(cell[i]) + Vec3{ (k / 5 - 2) * 0.2 * dx_, (k % 5 - 2) * 0.2 * dy_, 0 });
    return got;
}

// ---- making one

bool AreaMaker::put(const Vec3& p, const Vec3* home, std::string* say) {
    if (a_.n >= Area::kMax) { *say = std::to_string(Area::kMax) + " corners is the most: hold to finish"; return false; }
    if (home && std::hypot(p.x - home->x, p.y - home->y) > kFarM) { *say = "not placed: too far from the take-off"; return false; }
    for (int i = 0; i < a_.n; i++) {
        if (std::hypot(p.x - a_.c[i].x, p.y - a_.c[i].y) >= kApartM) continue;
        *say = i == 0 && a_.n >= 3 ? "back at corner 1: hold to finish" : "not placed: too near corner " + std::to_string(i + 1);
        return false;
    }
    for (int i = 0; i + 2 < a_.n; i++)
        if (meet(a_.c[a_.n - 1], p, a_.c[i], a_.c[i + 1])) { *say = "not placed: the edges would cross"; return false; }
    a_.c[a_.n++] = p;
    *say = "corner " + std::to_string(a_.n);
    return true;
}

bool AreaMaker::undo(std::string* say) {
    if (!a_.n) { *say = "no corner to take back"; return false; }
    *say = "corner " + std::to_string(a_.n) + " taken back";
    a_.n--;
    return true;
}

bool AreaMaker::crossed() const {
    for (int i = 1; i + 2 < a_.n; i++)
        if (meet(a_.c[a_.n - 1], a_.c[0], a_.c[i], a_.c[i + 1])) return true;
    return false;
}

bool AreaMaker::finish(Area* out, std::string* say) {
    if (!a_.ok()) { *say = "3 corners needed: " + std::to_string(a_.n) + " so far"; return false; }
    if (crossed()) { *say = "not finished: the last edge would cross"; return false; }
    PlayArea p;
    p.set(a_);
    if (p.widest() * 2 < kWideM) { *say = "not finished: nowhere " + std::to_string((int)kWideM) + " m wide"; return false; }
    *out = a_;
    *say = "play area set: " + std::to_string((int)std::lround(a_.square_m())) + " m2";
    on_ = false;
    return true;
}

// ---- its files

namespace {
std::vector<std::string> names(const std::string& dir) {
    std::vector<std::string> v;
    DIR* d = opendir(dir.c_str());
    if (!d) return v;
    while (dirent* e = readdir(d)) {
        const std::string n = e->d_name;
        if (n.size() > 4 && n.compare(n.size() - 4, 4, ".txt") == 0) v.push_back(n);
    }
    closedir(d);
    return v;
}

bool read_area(const std::string& path, AreaFiles::Kept* k) {
    FILE* f = std::fopen(path.c_str(), "r");
    if (!f) return false;
    *k = AreaFiles::Kept();
    bool place = false, good = true;
    char l[128];
    while (good && std::fgets(l, sizeof(l), f)) {
        double a, b, c;
        if (std::sscanf(l, "at %lf %lf", &a, &b) == 2) {
            place = std::isfinite(a + b) && std::fabs(a) <= 90 && std::fabs(b) <= 180;
            k->lat = a;
            k->lon = b;
        } else if (std::sscanf(l, "%lf %lf %lf", &a, &b, &c) == 3) {
            good = std::isfinite(a + b + c) && std::hypot(a, b) < 5000 && std::fabs(c) < 1000 && k->a.n < Area::kMax;
            if (good) k->a.c[k->a.n++] = { a, b, -c };
        }
    }
    std::fclose(f);
    return good && place && k->a.ok();
}
}  // namespace

bool AreaFiles::load(double lat, double lon, Kept* k) const {
    double near = -kNearM;
    bool found = false;
    for (const std::string& n : names(dir_)) {
        Kept x;
        if (!read_area(dir_ + "/" + n, &x)) continue;
        Geo g;
        g.set_origin(x.lat, x.lon);
        const double room = x.a.room(g.to_ned(lat, lon, 0));
        if (room < near) continue;
        near = room;
        *k = x;
        found = true;
    }
    return found;
}

std::string AreaFiles::file_of(const Kept& k) const {
    Geo g;
    g.set_origin(k.lat, k.lon);
    for (const std::string& n : names(dir_)) {
        Kept x;
        if (read_area(dir_ + "/" + n, &x) && x.a.n == k.a.n && norm(g.to_ned(x.lat, x.lon, 0)) < 0.5) return dir_ + "/" + n;
    }
    return "";
}

bool AreaFiles::remove(const Kept& k) const {
    const std::string p = file_of(k);
    return !p.empty() && std::remove(p.c_str()) == 0;
}

bool AreaFiles::save(const Kept& k, const Kept* instead, int64_t now_s) const {
    mkdir(dir_.c_str(), 0755);
    std::string p = instead ? file_of(*instead) : "";
    struct stat st {};
    for (int64_t s = now_s; p.empty(); s++) {
        const std::string q = dir_ + "/" + std::to_string((long long)s) + ".txt";
        if (stat(q.c_str(), &st) != 0) p = q;
    }
    const std::string tmp = p + ".new";
    FILE* f = std::fopen(tmp.c_str(), "w");
    if (!f) return false;
    std::fprintf(f, "# The play area (ar/area): its corners, metres north and east of the first, and up\n");
    std::fprintf(f, "at %.7f %.7f\n", k.lat, k.lon);
    for (int i = 0; i < k.a.n; i++) std::fprintf(f, "%.2f %.2f %.1f\n", k.a.c[i].x, k.a.c[i].y, -k.a.c[i].z);
    bool ok = !std::ferror(f) && std::fflush(f) == 0 && fsync(fileno(f)) == 0;
    ok = std::fclose(f) == 0 && ok;
    if (!ok || std::rename(tmp.c_str(), p.c_str()) != 0) {
        std::remove(tmp.c_str());
        return false;
    }
    std::vector<std::pair<time_t, std::string>> all;   // the oldest go
    for (const std::string& n : names(dir_))
        if (stat((dir_ + "/" + n).c_str(), &st) == 0 && dir_ + "/" + n != p) all.push_back({ st.st_mtime, n });
    std::sort(all.begin(), all.end());
    for (size_t i = 0; i + kKeep <= all.size(); i++) std::remove((dir_ + "/" + all[i].second).c_str());
    return true;
}

// ---- in the picture

void draw_area(const Pen& pen, const Area& a, bool open, bool crossed, const SceneState& st, const double* foot) {
    constexpr int kSteps = 12;   // an edge bends with the lens
    auto low = [&](int i) { return foot ? foot[i] : 0.0; };
    auto top = [&](int i) { return Vec3{ a.c[i].x, a.c[i].y, std::min(a.c[i].z, low(i) - 3.0) }; };
    Vec3 l[kSteps + 1];
    for (int i = 0; i < a.n && a.n > 1; i++) {
        const bool last = i == a.n - 1, hint = open && last;
        if (hint && a.n < 3) break;
        const Vec3 p = top(i), q = top((i + 1) % a.n);
        for (int k = 0; k <= kSteps; k++) l[k] = lerp(p, q, (double)k / kSteps);
        const Rgb& c = hint ? crossed ? kWarn : st.pal.other : st.pal.after;
        if (st.day) pen.line(l, kSteps + 1, false, 0.25, 3.0f, 14, st.pal.ground, hint ? 0.25f : 0.5f, Pen::kOver);
        pen.line(l, kSteps + 1, false, 0.14, hint ? 1.4f : 2.2f, 8, c, hint ? 0.6f : 0.95f, Pen::kOver);
    }
    for (int i = 0; i < a.n; i++) {
        const Vec3 t = top(i), post[2] = { { t.x, t.y, low(i) }, t };
        const Rgb& c = open && i == a.n - 1 ? st.pal.next : st.pal.after;   // the newest stands out
        if (st.day) pen.line(post, 2, false, 0.3, 4.5f, 16, st.pal.ground, 0.45f, Pen::kOver);
        pen.line(post, 2, false, 0.18, 3.0f, 10, c, 1, Pen::kOver);
        double u, v;
        if (!pen.point(t, &u, &v) || !pen.lens().inside(u, v, -20)) continue;
        pen.disc((float)u, (float)v, 9 * pen.scale(), st.pal.ground, 0.8f, 8);
        pen.disc((float)u, (float)v, 6.5f * pen.scale(), c, 1, 8);
    }
}

}  // namespace ar
