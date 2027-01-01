#include "ar/canyon.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "ar/scene.hpp"
#include "ar/solid.hpp"

namespace ar {

using namespace solid;

namespace {
constexpr double kStepM = 3.0;                    // from one point of the way to the next
constexpr double kKnotM = 12.0;                   // the walls' figures are given so far apart
constexpr double kBedM = 4.5;                     // the bed's end over the lowest rock
constexpr double kAlongEdgeM = 6.5;               // a wall one cell thick
constexpr int kWalks = 44;                        // ways looked for, of each size

double smooth(double x) { x = std::clamp(x, 0.0, 1.0); return x * x * (3 - 2 * x); }
double flat(const Vec3& a, const Vec3& b) { return std::hypot(a.x - b.x, a.y - b.y); }
}  // namespace

// ---- where it goes

double Gorge::edge_room(const Field& f, double x, double y) const {
    const Vec3 p{ x, y, 0 };
    if (f.bounded()) return f.play.area().room(p) - Area::kFenceM;
    return reach_ - flat(p, home_);
}

void Gorge::plan(const Field& f) {
    number_ = asked_ > 0 ? std::min(asked_, kMostNumber) : number_ > 0 ? number_ : (int)(host_->dice().next() % (uint32_t)kMostNumber) + 1;
    lay_.seed((uint32_t)number_ * 2654435761u);
    // Laid out round the take-off. In a play area, round the nearest of places set out over it, so that it is the same
    // canyon at the next flight too, taken off some steps away.
    home_ = f.home;
    if (f.bounded()) {
        const Vec3 o = f.play.area().c[0];
        const double by = kHomeOffM * 1.4;            // (a little less than its root of two)
        home_.x = o.x + std::round((f.home.x - o.x) / by) * by;
        home_.y = o.y + std::round((f.home.y - o.y) / by) * by;
    }
    reach_ = std::min(f.radius, 120.0);
    x0_ = home_.x - reach_; x1_ = home_.x + reach_;
    y0_ = home_.y - reach_; y1_ = home_.y + reach_;
    if (f.bounded()) {
        const Area& a = f.play.area();
        x0_ = y0_ = 1e9;
        x1_ = y1_ = -1e9;
        for (int i = 0; i < a.n; i++) {
            x0_ = std::min(x0_, a.c[i].x); x1_ = std::max(x1_, a.c[i].x);
            y0_ = std::min(y0_, a.c[i].y); y1_ = std::max(y1_, a.c[i].y);
        }
        // (a very big one: as much of it as is near)
        const double most = 150;
        const Vec3 at{ std::clamp(home_.x, x0_, x1_), std::clamp(home_.y, y0_, y1_), 0 };
        x0_ = std::max(x0_, at.x - most); x1_ = std::min(x1_, at.x + most);
        y0_ = std::max(y0_, at.y - most); y1_ = std::min(y1_, at.y + most);
    }
    double rise = 0;                              // the highest ground under it, as far as that is known
    for (int i = 0; i <= 48; i++)
        for (int k = 0; k <= 48; k++) {
            const Vec3 p{ x0_ + (x1_ - x0_) * i / 48, y0_ + (y1_ - y0_) * k / 48, 0 };
            if (edge_room(f, p.x, p.y) > -5) rise = std::max(rise, f.rise(p));
        }
    low_ = f.low + kLowestM + rise + (rise > 0 ? 0.3 : 0);
    high_ = std::min(f.top(), low_ + kMostHighM);
    low_field_ = high_ - low_ < kLeastHighM;
    best_way_q_ = -1e9;
    walks_ = size_ = 0;
}

// One way for the river, drawn as it goes, from somewhere both ways until there is no more room or it is long enough: it
// winds from side to side, keeps its own bends apart, and turns away from the edges in time.
void Gorge::walk(const Field& f) {
    const Size z = size_of(size_);
    auto room = [&](const Vec3& p, double half) {
        if (p.x < x0_ || p.x > x1_ || p.y < y0_ || p.y > y1_) return -1.0;
        return std::min(edge_room(f, p.x, p.y) - half - kAlongEdgeM, flat(p, home_) - z.home - kHomeOffM - 9.0);
    };
    Vec3 from;
    bool any = false;
    for (int i = 0; i < 40 && !any; i++) {
        from = { lay_.in(x0_, x1_), lay_.in(y0_, y1_), 0 };
        any = room(from, z.wide / 2) >= 0;
    }
    if (!any) return;
    const double first = lay_.in(0, 2 * kPi), want = lay_.in(0.75, 1.0) * kMostLongM;
    // Tight for a stretch, bend on bend; then a wide pool; and so on, both ways from a pool.
    std::vector<Way> path{ { from, 0, 0, z.wide / 2 } };
    for (int way = 0; way < 2; way++) {
        double h = first + (way ? kPi : 0), bend = 0, hold = 0, left = lay_.in(8, 14), half = z.wide / 2;
        bool tight_here = false;
        Vec3 p = from;
        if (way) std::reverse(path.begin(), path.end());
        while ((path.size() - 1) * kStepM < (way ? want : want * 0.55)) {
            if (left <= 0) {
                tight_here = !tight_here;
                left = tight_here ? lay_.in(48, 95) : lay_.in(12, 20);
                hold = 0;
            }
            const double to = tight_here ? kTightM / 2 : z.wide / 2;
            half += std::clamp(to - half, -1.6, 1.6);
            const double tight = tight_here ? kBendM : half + 6;   // its tightest bend
            if (hold <= 0) {
                bend = (bend > 0 ? -1 : bend < 0 ? 1 : lay_.next() & 1 ? 1 : -1) * (tight_here ? lay_.in(0.6, 1.0) : lay_.in(0.2, 0.9)) / tight;
                hold = tight_here ? lay_.in(9, 27) : lay_.in(12, 30);
            }
            // Of the bends there can be, the nearest to that one that leads somewhere.
            double best = 1e9, take = 0;
            for (int i = -3; i <= 3; i++) {
                const double b = i / 3.0 / tight;
                double least = 1e9;
                Vec3 q = p;
                double g = h;
                for (int k = 1; k <= 6 && least >= 0; k++) {
                    g += b * kStepM;
                    q = q + along(g) * kStepM;
                    least = std::min(least, room(q, half));
                    if (k % 2) continue;
                    for (size_t o = 0; o + 12 < path.size(); o++) {
                        const double d = flat(path[o].p, q), apart = path[o].half + half + kWallM;
                        if (d < apart) { least = std::min(least, d - apart); break; }
                    }
                }
                const double cost = std::fabs(b - bend) * tight + (least < 0 ? 100 : least < 4 ? 0.12 * (4 - least) : 0);
                if (cost < best) { best = cost; take = b; }
            }
            if (best >= 100) break;
            h += take * kStepM;
            p = p + along(h) * kStepM;
            path.push_back({ p, 0, 0, half });
            hold -= kStepM;
            left -= kStepM;
        }
    }
    const double len = (path.size() - 1) * kStepM;
    if (len < z.least) return;
    // Long, winding, and round the pilot rather than off to one side.
    uint32_t round = 0;                               // (which of twelve ways from the take-off it is to be seen)
    double turned = 0, west = 1e9, east = -1e9, south = 1e9, north = -1e9;
    for (size_t i = 0; i < path.size(); i++) {
        if (i > 1) {
            const Vec3 a = path[i - 1].p - path[i - 2].p, b = path[i].p - path[i - 1].p;
            turned += std::fabs(std::remainder(std::atan2(b.y, b.x) - std::atan2(a.y, a.x), 2 * kPi));
        }
        round |= 1u << (int)std::clamp((std::atan2(path[i].p.y - home_.y, path[i].p.x - home_.x) / kPi + 1) * 6, 0.0, 11.0);
        west = std::min(west, path[i].p.y); east = std::max(east, path[i].p.y);
        south = std::min(south, path[i].p.x); north = std::max(north, path[i].p.x);
    }
    int ways = 0;
    for (int i = 0; i < 12; i++) ways += round >> i & 1;
    // Bends side by side: places for a tunnel from one to the other.
    double necks = 0;
    for (size_t i = 5; i + 5 < path.size() && necks < 3; i++)
        for (size_t k = i + 11; k + 5 < path.size(); k++) {
            const Vec3 d = path[k].p - path[i].p, a = path[i + 1].p - path[i - 1].p, b = path[k + 1].p - path[k - 1].p;
            const double m = std::hypot(d.x, d.y), walls = path[i].half + path[k].half;
            if (m < walls + 9 || m > walls + 32) continue;
            if (std::fabs(a.x * d.y - a.y * d.x) < 0.75 * m * norm(a) || std::fabs(b.x * d.y - b.y * d.x) < 0.75 * m * norm(b)) continue;
            necks++;
            i += 6;
            break;
        }
    const double q = 45 * necks + len + 13 * ways + 11 * std::min(turned, 24.0) + 0.25 * (std::min(east - west, 150.0) + std::min(north - south, 150.0)) + lay_.in(0, 25);

    if (q <= best_way_q_) return;
    best_way_q_ = q;
    if (flat(path.back().p, home_) < flat(path.front().p, home_)) std::reverse(path.begin(), path.end());   // it begins nearer to the pilot
    best_way_.clear();
    for (size_t i = 0; i < path.size(); i++) best_way_.push_back({ path[i].p, i * kStepM, 0, path[i].half });
}

double Gorge::bed_at(double s) const {
    // Down from the falling water to the edge: gently, and most of it in a rapid or two.
    const double k = std::clamp((s - head_) / std::max(1.0, edge_ - head_), 0.0, 1.0);
    const double steps = rapid_.empty() ? 0 : 0.68;
    double down = (1 - steps) * k;
    for (double r : rapid_) down += steps / rapid_.size() * smooth((s - r + 3.5) / 7);
    return low_ + kBedM + drop_ * (1 - down);
}

double Gorge::knot(const std::vector<float>& k, double s) const {
    const double at = std::clamp(s / kKnotM, 0.0, k.size() - 1.001);
    const int i = (int)at;
    return k[(size_t)i] + (k[(size_t)i + 1] - k[(size_t)i]) * smooth(at - i);
}

void Gorge::lay_way() {
    way_ = best_way_;
    const double len = way_.back().s;
    head_ = kEndM + 4;
    edge_ = len - kEndM - 2;
    river_ = 2.2;
    // Its two ends are open; and nowhere does it widen or narrow all at once.
    for (Way& w : way_) if (w.s < head_ + 7 || w.s > edge_ - 3) w.half = std::max(w.half, width() / 2 - 1);
    for (size_t i = 1; i < way_.size(); i++) way_[i].half = std::max(way_[i].half, way_[i - 1].half - 1.8);
    for (size_t i = way_.size() - 1; i-- > 0;) way_[i].half = std::max(way_[i].half, way_[i + 1].half - 1.8);
    narrow_.clear();
    for (const Way& w : way_) {
        if (w.half > kTightM / 2 + 0.4 || w.s < head_ || w.s > edge_) continue;
        if (narrow_.empty() || w.s - narrow_.back().s1 > kStepM + 0.1) narrow_.push_back({ w.s, w.s });
        narrow_.back().s1 = w.s;
    }
    narrow_.erase(std::remove_if(narrow_.begin(), narrow_.end(), [](const Narrow& n) { return n.s1 - n.s0 < 15; }), narrow_.end());
    drop_ = std::clamp(high_ - low_ - kBedM - kArchM - kThickM - 1.5, 0.0, std::min(10.0, 0.055 * (edge_ - head_)));
    rapid_.clear();
    if (drop_ > 2.5) rapid_.push_back(lerp(Vec3{ head_, 0, 0 }, Vec3{ edge_, 0, 0 }, lay_.in(0.22, drop_ > 6 ? 0.4 : 0.7)).x);
    if (drop_ > 6) rapid_.push_back(lerp(Vec3{ head_, 0, 0 }, Vec3{ edge_, 0, 0 }, lay_.in(0.6, 0.8)).x);
    for (Way& w : way_) { w.bed = bed_at(w.s); w.p.z = -w.bed; }
    const Size z = size_of(size_);
    const double tall = high_ - low_ - kBedM - drop_ - 3;     // over the bed where it is highest
    for (int k = 0; k < 2; k++) {
        thick_[k].clear(); rim_[k].clear(); shelf_[k].clear();
        for (double s = 0; s < len + 2 * kKnotM; s += kKnotM) {
            thick_[k].push_back((float)(5.2 + (z.wall - 5.2) * lay_.unit()));
            rim_[k].push_back((float)std::min(tall, half_at(s) < width() / 2 - 1.5 ? lay_.in(12.5, 22) : lay_.in(8.5, 19)));   // (high about the tight ones)
            shelf_[k].push_back((float)lay_.unit());
        }
    }
    // Ways out to the sides.
    gap_.clear();
    for (int k = 0; k < 2; k++)
        for (double s = lay_.in(18, 48); s < edge_ - 8; s += lay_.in(44, 76)) if (half_at(s) > width() / 2 - 1.5) gap_.push_back({ k, s });
}

Gorge::Way Gorge::way_at(double s) const {
    const double at = std::clamp(s / kStepM, 0.0, way_.size() - 1.001);
    const size_t i = (size_t)at;
    Way w;
    w.s = s;
    w.p = lerp(way_[i].p, way_[i + 1].p, at - i);
    w.bed = -w.p.z;
    w.half = way_[i].half + (way_[i + 1].half - way_[i].half) * std::min(1.0, at - i);
    return w;
}

double Gorge::half_at(double s) const { return way_at(s).half; }

double Gorge::along_way(const Vec3& p, double* off) const {
    double best = 1e18, s = 0, side = 1;
    for (size_t i = 0; i + 1 < way_.size(); i++) {
        const Vec3 &a = way_[i].p, &b = way_[i + 1].p;
        const double dx = b.x - a.x, dy = b.y - a.y, ex = p.x - a.x, ey = p.y - a.y;
        const double k = std::clamp((ex * dx + ey * dy) / (dx * dx + dy * dy), 0.0, 1.0);
        const double ox = ex - dx * k, oy = ey - dy * k, d = ox * ox + oy * oy;
        if (d >= best) continue;
        best = d;
        s = way_[i].s + k * kStepM;
        side = dx * oy - dy * ox < 0 ? -1 : 1;
    }
    if (off) *off = side * std::sqrt(best);
    return s;
}

void Gorge::lay_finds(const Field& f) {
    find_.clear();
    const Size z = size_of(size_);
    auto ahead = [&](double s) { return unit(way_at(s + 2).p - way_at(s - 2).p); };
    auto level = [](Vec3 v) { v.z = 0; return unit(v); };
    // Tunnels through the necks between two bends.
    struct Neck { double q; Find f; };
    std::vector<Neck> neck;
    for (double s1 = head_ + 10; s1 < edge_ - 38; s1 += kStepM)
        for (double s2 = s1 + 32; s2 < edge_ - 8; s2 += kStepM) {
            const Vec3 a = way_at(s1).p, b = way_at(s2).p;
            const double d = flat(a, b);
            const double h1 = half_at(s1), h2 = half_at(s2);
            if (d < h1 + h2 + 9 || d > h1 + h2 + 40) continue;
            const Vec3 go = level(b - a), w1 = level(ahead(s1)), w2 = level(ahead(s2));
            const double c1 = std::fabs(w1.x * go.y - w1.y * go.x), c2 = std::fabs(w2.x * go.y - w2.y * go.x);
            if (c1 < 0.6 || c2 < 0.6) continue;
            bool ok = true;
            for (double k = h1 + 1; k < d - h2 - 1 && ok; k += 2) {
                const Vec3 p = a + go * k;
                double off;
                const double at = along_way(p, &off);
                ok = std::fabs(off) >= std::min({ half_at(at) + kCutM + 1.5, k - 0.5, d - k - 0.5 }) && edge_room(f, p.x, p.y) > kCutM + 6 && flat(p, home_) > z.home + kHomeOffM + kCutM + 6;
            }
            for (double k = 0.25; k < 0.8 && ok; k += 0.25) {    // and covered: rock all over its middle
                double off;
                const Vec3 p = a + go * (h1 + (d - h1 - h2) * k);
                const double at = along_way(p, &off);
                ok = std::fabs(off) > half_at(at) + (k == 0.5 ? 5.0 : 2.2);
            }
            if (!ok) continue;
            Find n;
            n.kind = kNeck;
            n.s = s1; n.s2 = s2;
            n.a = a + go * h1; n.b = b - go * h2;
            n.a.z = -(bed_at(s1) + 2); n.b.z = -(bed_at(s2) + 2);
            if (std::fabs(n.a.z - n.b.z) > 0.35 * flat(n.a, n.b)) continue;
            n.half = flat(n.a, n.b) / 2;
            n.at = (n.a + n.b) * 0.5;
            n.floor = -n.at.z;
            n.roof = n.floor + kCutHighM;
            n.at.z -= kCutHighM * 0.45;
            n.way = go;
            n.wide = kCutM;
            neck.push_back({ (c1 + c2) * 8 + (s2 - s1) * 0.06 - d * 0.15 + lay_.in(0, 6), n });
        }
    std::sort(neck.begin(), neck.end(), [](const Neck& a, const Neck& b) { return a.q > b.q; });
    for (const Neck& n : neck) {
        bool ok = find_.size() < 4;
        for (const Find& o : find_)
            ok = ok && near_segment(o.a, o.b, n.f.at) > 18 && near_segment(n.f.a, n.f.b, o.at) > 18 && std::min({ std::fabs(o.s - n.f.s), std::fabs(o.s2 - n.f.s), std::fabs(o.s - n.f.s2), std::fabs(o.s2 - n.f.s2) }) > 15;
        if (ok) find_.push_back(n.f);
    }
    // Arches, a long one among them where there is the length for it.
    const double long_ = edge_ - head_;
    const int want = std::clamp((int)(long_ / 42), 1, 6);
    int arches = 0;
    int caves = std::clamp((int)(long_ / 90), 0, 3);      // (the first ones: long covered stretches, of the tight parts)
    for (int i = 0; i < 160 && arches < want; i++) {
        Find a;
        a.kind = caves <= 0 ? kArch : kCave;
        a.half = caves <= 0 ? lay_.in(2.6, 4.2) : lay_.in(8.5, 14);
        a.s = lay_.in(head_ + 11 + a.half, edge_ - 5 - a.half);
        if (i > 80) caves = 0;
        const double half = half_at(a.s);
        bool ok = a.s + a.half < edge_ - 4;
        if (a.kind == kCave) for (double s = a.s - a.half; s <= a.s + a.half; s += kStepM) ok = ok && half_at(s) < kTightM / 2 + 0.5;
        const double high = a.kind == kCave ? kCaveM : kArchM;
        for (const Find& o : find_) {
            const double least = o.kind == kNeck ? 11 : 14 + o.half;
            ok = ok && std::fabs(o.s - a.s) > least + a.half && (o.kind != kNeck || std::fabs(o.s2 - a.s) > least + a.half);
        }
        for (double r : rapid_) ok = ok && std::fabs(r - a.s) > 5 + a.half * 0.6;
        // Something for it to stand on, on both sides.
        const Way w = way_at(a.s);
        const Vec3 go = level(ahead(a.s));
        for (int k = -1; k <= 1 && ok; k++)
            for (int e = -1; e <= 1; e += 2) {
                const Way at = way_at(a.s + k * a.half);
                const Vec3 g2 = level(ahead(a.s + k * a.half)), p = at.p + Vec3{ -g2.y, g2.x, 0 } * (e * (at.half + 4.0));
                double off;
                along_way(p, &off);
                ok = ok && edge_room(f, p.x, p.y) > 2.2 && flat(p, home_) > z.home + kHomeOffM + 3.2 && std::fabs(off) > at.half + 2.0;
            }
        if (!ok) continue;
        a.floor = w.bed;
        a.roof = w.bed + high;
        a.at = w.p - Vec3{ 0, 0, high * 0.55 };
        a.way = go;
        a.wide = half;
        find_.push_back(a);
        arches++;
        caves--;
    }
    std::sort(find_.begin(), find_.end(), [](const Find& a, const Find& b) { return a.s < b.s; });
}

// ---- the ground in cells

// A cell's point, unless another is nearer to it than that.
bool Gorge::lay_cell(double x, double y, double apart) {
    const int i = (int)((x - x0_) / kSpaceM), k = (int)((y - y0_) / kSpaceM);
    if (x < x0_ || y < y0_ || i >= nx_ || k >= ny_ || cell_.size() > 32000) return false;
    const int by = (int)std::ceil(apart / kSpaceM);
    for (int a = std::max(0, i - by); a <= std::min(nx_ - 1, i + by); a++)
        for (int b = std::max(0, k - by); b <= std::min(ny_ - 1, k + by); b++)
            for (int o = bin_[(size_t)(a * ny_ + b)]; o >= 0; o = cell_[(size_t)o].more)
                if (std::hypot(cell_[(size_t)o].x - x, cell_[(size_t)o].y - y) < apart) return false;
    Cell c;
    c.x = x;
    c.y = y;
    double off;
    c.s = (float)along_way({ x, y, 0 }, &off);
    c.off = (float)off;
    c.more = bin_[(size_t)(i * ny_ + k)];
    bin_[(size_t)(i * ny_ + k)] = (int16_t)cell_.size();
    cell_.push_back(c);
    return true;
}

// First those along the river, its walls' points facing its own across where the wall is to be, and along the
// tunnels likewise; then all the rest, wherever there is room for one more.
void Gorge::lay_cells(const Field&) {
    // How far from the middle a wall's point is, for the wall to be a little farther out than what is clear.
    auto facing = [](double half) { const double h = half + 0.55; return h < 5 ? 2 * h : 2 * h - 0.55 * h; };
    if (!part_) {
        // Only where the way goes.
        double x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9;
        for (const Way& w : way_) { x0 = std::min(x0, w.p.x); x1 = std::max(x1, w.p.x); y0 = std::min(y0, w.p.y); y1 = std::max(y1, w.p.y); }
        const double by = width() / 2 + 34, rim = 2 * kSpaceM;
        x0_ = std::max(x0_, x0 - by) - rim; x1_ = std::min(x1_, x1 + by) + rim;
        y0_ = std::max(y0_, y0 - by) - rim; y1_ = std::min(y1_, y1 + by) + rim;
        nx_ = (int)std::ceil((x1_ - x0_) / kSpaceM) + 1;
        ny_ = (int)std::ceil((y1_ - y0_) / kSpaceM) + 1;
        cell_.clear();
        cell_.reserve((size_t)(nx_ * ny_ * 5 / 4));
        bin_.assign((size_t)(nx_ * ny_), -1);
        corner_.clear();
        known_.clear();
        for (int walls = 0; walls < 2; walls++) {
            const double len = way_.back().s;
            for (double s = 0; s <= len; s += walls ? 3.6 : 4.5) {
                const Way w = way_at(s);
                const Vec3 go = unit(way_at(s + 1.5).p - way_at(s - 1.5).p), side = unit(Vec3{ -go.y, go.x, 0 });
                const double h = w.half + 0.55;
                if (!walls) {
                    lay_cell(w.p.x + lay_.in(-0.2, 0.2), w.p.y + lay_.in(-0.2, 0.2), 2.2);
                    if (h >= 5) for (int e = -1; e <= 1; e += 2) lay_cell(w.p.x + side.x * e * 0.55 * h, w.p.y + side.y * e * 0.55 * h, 2.2);
                    continue;
                }
                for (int e = -1; e <= 1; e += 2) {
                    const Vec3 p = w.p + side * (e * (facing(w.half) + lay_.in(0, 0.6))) + go * lay_.in(-0.6, 0.6);
                    double off;
                    const double at = along_way(p, &off);
                    if (std::fabs(off) >= facing(half_at(at)) - 0.35) lay_cell(p.x, p.y, 2.9);
                }
            }
            for (const Find& a : find_) {
                if (a.kind != kNeck) continue;
                const Vec3 side{ -a.way.y, a.way.x, 0 };
                for (double t = 1.5; t < 2 * a.half - 1; t += walls ? 3.6 : 4.4)
                    for (int e = -1; e <= 1; e += walls ? 2 : 3) {
                        const Vec3 p = a.a + a.way * t + side * (walls ? e * (2 * kCutM + 0.8) : 0);
                        double off;
                        const double at = along_way(p, &off);
                        if (std::fabs(off) >= facing(half_at(at)) - 0.35) lay_cell(p.x, p.y, walls ? 2.9 : 2.4);
                    }
            }
        }
    }
    const double by = kSpaceM / 2;
    const int rows = (int)((x1_ - x0_) / by);
    for (int row = 0; row < 7 && part_ < rows; row++, part_++)
        for (int j = 0; j < (int)((y1_ - y0_) / by); j++) {
            const double x = x0_ + (part_ + lay_.unit()) * by, y = y0_ + (j + lay_.unit()) * by;
            bool ok = true;
            for (const Find& a : find_) {
                const double t = (x - a.a.x) * a.way.x + (y - a.a.y) * a.way.y, o = (y - a.a.y) * a.way.x - (x - a.a.x) * a.way.y;
                ok = ok && (a.kind != kNeck || t < -1 || t > 2 * a.half + 1 || std::fabs(o) > 2 * kCutM + 0.4);
            }
            if (!ok) continue;
            double off;
            const double at = along_way({ x, y, 0 }, &off);
            if (std::fabs(off) < facing(half_at(at)) - 0.35 && at > 0.1 && at < way_.back().s - 0.1) continue;
            lay_cell(x, y, 4.0);
        }
    if (part_ >= rows) part_ = -1;
}

int Gorge::cell_at(double x, double y) const {
    const int i = (int)std::floor((x - x0_) / kSpaceM), k = (int)std::floor((y - y0_) / kSpaceM);
    int best = -1;
    double least = 1e18;
    for (int by = 1; by <= 3; by++) {
        for (int a = std::max(0, i - by); a <= std::min(nx_ - 1, i + by); a++)
            for (int b = std::max(0, k - by); b <= std::min(ny_ - 1, k + by); b++) {
                if (by > 1 && std::max(std::abs(a - i), std::abs(b - k)) < by) continue;
                for (int o = bin_[(size_t)(a * ny_ + b)]; o >= 0; o = cell_[(size_t)o].more) {
                    const Cell& c = cell_[(size_t)o];
                    const double d = (c.x - x) * (c.x - x) + (c.y - y) * (c.y - y);
                    if (d < least) { least = d; best = o; }
                }
            }
        if (least <= by * by * kSpaceM * kSpaceM) break;
    }
    return best;
}

// All that is nearer to its point than to any other.
void Gorge::shape_cell(int which) {
    Cell& c = cell_[(size_t)which];
    if (c.n) return;
    c.n = -1;
    struct P { double x, y; int side; };              // side: whose the side from here to the next is
    P p[24], q[24];
    int n = 4;
    const double far = 3 * kSpaceM;                   // (its corners no farther off than half of that)
    const int ci = (int)((c.x - x0_) / kSpaceM), cj = (int)((c.y - y0_) / kSpaceM);
    p[0] = { c.x - far, c.y - far, -1 }; p[1] = { c.x + far, c.y - far, -1 }; p[2] = { c.x + far, c.y + far, -1 }; p[3] = { c.x - far, c.y + far, -1 };
    for (int by = 0; by <= 3; by++)
    for (int i = std::max(0, ci - by); i <= std::min(nx_ - 1, ci + by); i++)
        for (int j = std::max(0, cj - by); j <= std::min(ny_ - 1, cj + by); j++)
        for (int o = std::max(std::abs(i - ci), std::abs(j - cj)) < by ? -1 : bin_[(size_t)(i * ny_ + j)]; o >= 0; o = cell_[(size_t)o].more) {
            if (o == which) continue;
            const Cell& e = cell_[(size_t)o];
            const double nx = e.x - c.x, ny = e.y - c.y, mx = (e.x + c.x) / 2, my = (e.y + c.y) / 2;
            auto out = [&](const P& a) { return (a.x - mx) * nx + (a.y - my) * ny; };
            int m = 0;
            bool cut = false;
            for (int k = 0; k < n && m < 22; k++) {
                const P &a = p[k], &b = p[(k + 1) % n];
                const double da = out(a), db = out(b);
                if (da <= 0) q[m++] = a;
                if ((da <= 0) != (db <= 0)) {
                    const double t = da / (da - db);
                    q[m++] = { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, da <= 0 ? o : a.side };
                    cut = true;
                }
            }
            if (cut) { n = m; std::copy(q, q + m, p); }
        }
    if (n < 3 || n > kMostCorners) { c.barred = true; return; }
    for (int k = 0; k < n; k++) if (p[k].side < 0 || std::hypot(p[k].x - c.x, p[k].y - c.y) > far / 2) { c.barred = true; return; }
    double least = std::fabs(c.off), room = least - half_at(c.s);
    for (int k = 0; k < n; k++) {
        const int a = p[(k + n - 1) % n].side, b = p[k].side;
        int id[3] = { which, a, b };
        std::sort(id, id + 3);
        const uint64_t key = (uint64_t)id[0] << 32 | (uint64_t)id[1] << 16 | (uint64_t)id[2];
        const auto known = known_.find(key);
        int v;
        if (known != known_.end()) v = known->second;
        else {
            v = (int)corner_.size();
            known_[key] = v;
            Corner w;
            w.x = p[k].x;
            w.y = p[k].y;
            double off;
            w.s = (float)along_way({ w.x, w.y, 0 }, &off);
            w.off = (float)off;
            for (int i = 0; i < 3; i++) w.cell[i] = (int16_t)id[i];
            corner_.push_back(w);
        }
        c.corner[k] = (int16_t)v;
        c.next[k] = (int16_t)b;
        // Along its side too: a bend may come nearer to the middle of that than to its ends.
        const P& e = p[(k + 1) % n];
        for (int i = 0; i < 4; i++) {
            double off = corner_[(size_t)v].off, s = corner_[(size_t)v].s;
            if (i) s = along_way({ p[k].x + (e.x - p[k].x) * i / 4, p[k].y + (e.y - p[k].y) * i / 4, 0 }, &off);
            least = std::min(least, std::fabs(off));
            room = std::min(room, std::fabs(off) - half_at(s));
        }
    }
    c.least = (float)least;
    c.room = (float)room;
    c.n = (int16_t)n;
}

// Room for something solid there: all of it inside the area and clear of the take-off.
bool Gorge::allowed(const Field& f, const Cell& c) const {
    if (c.n < 3 || c.barred) return false;
    const double home = home_m() + kHomeOffM;
    for (int k = 0; k < c.n; k++) {
        const Corner &v = corner_[(size_t)c.corner[k]], &w = corner_[(size_t)c.corner[(k + 1) % c.n]];
        if (edge_room(f, v.x, v.y) < 0 || edge_room(f, (v.x + w.x) / 2, (v.y + w.y) / 2) < 0) return false;
        if (near_segment({ v.x, v.y, 0 }, { w.x, w.y, 0 }, { home_.x, home_.y, 0 }) < home) return false;
    }
    return true;
}

void Gorge::fill_cells(const Field& f) {
    const double wall = size_of(size_).wall;
    auto uneven = [&](double by) { return lay_.in(-by, by); };
    const int end = std::min((int)cell_.size(), part_ + 90);
    for (; part_ < end; part_++) {
        Cell& c = cell_[(size_t)part_];
        const double off = std::fabs(c.off), half = half_at(c.s);
        if (off > half + wall + kSpaceM + 10) continue;
        shape_cell(part_);
        if (c.n < 3) continue;
        const bool in_gorge = c.room < 0, ok = allowed(f, c);
        const int side = c.off > 0;
        const double bed = bed_at(c.s);
        if (!in_gorge && ok && c.s > head_ - 6 && c.s < edge_ + 1) {
            const double thick = knot(thick_[side], c.s);
            bool gap = false;
            for (const Gap& g : gap_) gap |= g.side == side && std::fabs(g.s - c.s) < 7.5;
            if (!gap && off < half + thick) {
                c.fill = kMass;
                const double in = std::min(off - half, half + thick - off);
                c.top = (float)(bed + knot(rim_[side], c.s) - 5 * std::pow(std::max(0.0, off - half - 3) / wall, 2) + uneven(1.3));
                // A shelf at the river's side here and there, low enough to see over.
                if (half > width() / 2 - 1.5 && knot(shelf_[side], c.s) < 0.33 && off < half + 5) c.top = (float)(bed + lay_.in(3.2, 5.2));
                c.under = (float)(bed - 2.5 - std::clamp(in, 0.0, 7.0) * 0.75 - lay_.in(0, 2.5));
            }
        }
        // Under what spans the river, and through what a tunnel is cut through.
        for (const Find& a : find_) {
            if (!ok) break;
            if (a.kind != kNeck) {
                const double by = std::fabs(c.s - a.s);
                if (by > a.half + 5 || off > half + 8) continue;
                const double k = std::min(1.0, off / half), roof = a.roof + 0.4 + 2.4 * (1 - k * k) + lay_.in(0, 0.5);
                const double top = roof + kThickM + (a.kind == kCave ? lay_.in(0.3, 3.0) : lay_.in(0.2, 1.2));
                if (in_gorge && by < a.half) {
                    c.fill = kSpan;
                    c.roof = (float)roof;
                    c.top = (float)top;
                } else if (!in_gorge) {
                    if (c.fill == kNone) { c.fill = kMass; c.under = (float)(bed - lay_.in(4, 7)); }
                    if (c.fill == kMass) c.top = std::max(c.top, (float)(top - 1.0 - (by > a.half ? lay_.in(1, 4) : 0)));
                }
                continue;
            }
            if (c.room < -1.6) continue;
            const Vec3 go = a.way, at{ c.x - a.a.x, c.y - a.a.y, 0 };
            const double t = dot(at, go), aside = at.y * go.x - at.x * go.y, len = 2 * a.half;
            if (t < -4 || t > len + 4 || std::fabs(aside) > kCutM + 6.5) continue;
            double near = std::fabs(aside), lo = aside, hi = aside;
            for (int k = 0; k < c.n; k++) {
                const Corner& v = corner_[(size_t)c.corner[k]];
                const double e = (v.y - a.a.y) * go.x - (v.x - a.a.x) * go.y;
                near = std::min(near, std::fabs(e));
                lo = std::min(lo, e);
                hi = std::max(hi, e);
            }
            if (in_gorge && (t < 2.5 || t > len - 2.5)) continue;
            const double k = std::clamp(t / len, 0.0, 1.0), floor = -(a.a.z + (a.b.z - a.a.z) * k);
            if (near < kCutM || lo * hi < 0) {
                const double o = std::min(1.0, std::fabs(aside) / kCutM);
                c.fill = in_gorge ? kSpan : kTunnel;      // (a corner of it over the river's side: a roof alone)
                c.floor = (float)floor;
                c.roof = (float)(floor + kCutHighM + 0.2 + 1.1 * (1 - o * o));
                c.top = std::max(c.top, (float)(c.roof + kThickM + lay_.in(0.2, 2.2)));
                c.under = (float)(std::min(floor, bed) - lay_.in(4.2, 6.5));
            } else if (!in_gorge && c.fill != kTunnel) {
                if (c.fill == kNone) { c.fill = kMass; c.under = (float)(std::min(floor, bed) - lay_.in(3.5, 6)); }
                c.top = std::max(c.top, (float)(floor + kCutHighM + kThickM + lay_.in(-1.5, 1)));
            }
        }
    }
}

// Spires, and islets with a house or a few trees on them, where there is still room about.
void Gorge::more_rock(const Field& f) {
    const double clear = 11.5;
    const int most = size_ == 0 ? 7 : size_ == 1 ? 5 : size_ == 2 ? 3 : 0;
    std::vector<int> made;
    for (int i = 0; i < 90 && (int)made.size() < most; i++) {
        const int c = (int)(lay_.next() % (uint32_t)cell_.size());
        Cell& e = cell_[(size_t)c];
        if (std::fabs(e.off) < half_at(e.s) + 3 || std::fabs(e.off) > half_at(e.s) + 32) continue;
        shape_cell(c);
        if (e.fill != kNone || !allowed(f, e)) continue;
        const bool islet = i % 5 < 2;
        const double wide = islet ? kSpaceM * 1.6 : kSpaceM * 0.6;
        bool ok = true;
        for (const Cell& o : cell_) {
            if (!o.land()) continue;
            if (std::hypot(o.x - e.x, o.y - e.y) < wide + clear + kSpaceM * 0.6) { ok = false; break; }
        }
        for (const Find& a : find_) ok = ok && (a.kind != kNeck || near_segment({ a.a.x, a.a.y, 0 }, { a.b.x, a.b.y, 0 }, { e.x, e.y, 0 }) > 16);
        if (!ok) continue;
        const double bed = low_ + kBedM + drop_ * 0.5;
        if (!islet) {
            e.fill = kSpire;
            e.top = (float)std::min(high_ - 4.5, bed + lay_.in(5, 20));
            e.under = (float)std::max(low_, e.top - lay_.in(11, 19));
            // Two or three of them together, each broken off at a height of its own.
            for (int k = (int)(lay_.next() % (uint32_t)e.n), left = (int)(lay_.next() % 3); left > 0; left--, k = (k + 1) % e.n) {
                const int o = e.next[k];
                shape_cell(o);
                Cell& g = cell_[(size_t)o];
                if (!allowed(f, g) || g.room < 0) continue;
                g.fill = kSpire;
                g.top = (float)(e.top - lay_.in(1, 5));
                g.under = (float)std::max(low_, g.top - lay_.in(6, 13));
            }
        } else {
            const double top = std::min(high_ - 6, bed + lay_.in(4, 13));
            for (int k = -1; k < e.n; k++) {
                const int o = k < 0 ? c : e.next[k];
                shape_cell(o);
                Cell& g = cell_[(size_t)o];
                if (!allowed(f, g) || g.room < 0) continue;
                g.fill = kMass;
                g.top = (float)(top + (k < 0 ? 0.6 : lay_.in(-0.7, 0.4)));
                g.under = (float)(top - (k < 0 ? lay_.in(7, 10) : lay_.in(2.5, 4.5)));
            }
        }
        made.push_back(c);
    }
}

// No slits: a gap between two pieces of land that is too narrow to fly through is filled.
void Gorge::close_slits(const Field& f) {
    for (int round = 0; round < 3; round++) {
        std::vector<int> fill;
        auto at = [&](int c) -> const Cell& { return cell_[(size_t)c]; };
        auto open = [&](int c) {                      // no land beside it, or the river's own way
            const Cell& e = at(c);
            if (e.n < 3) return true;
            if (e.room < 0) return true;
            for (int k = 0; k < e.n; k++) if (at(e.next[k]).land()) return false;
            return true;
        };
        for (int c = 0; c < (int)cell_.size(); c++) {
            if (at(c).n < 3 || at(c).land() || at(c).room < 0) continue;
            if (open(c)) continue;
            for (int k = 0; k < at(c).n; k++) shape_cell(at(c).next[k]);
            bool fine = false;
            int land = 0;
            for (int k = 0; k < at(c).n; k++) {
                const Cell& o = at(at(c).next[k]);
                land += o.land();
                fine |= !o.land() && open(at(c).next[k]);
            }
            if (!fine && land > 1 && allowed(f, at(c))) fill.push_back(c);
        }
        if (fill.empty()) break;
        for (int c : fill) {
            Cell& e = cell_[(size_t)c];
            double top = 0, under = 0;
            int n = 0;
            for (int k = 0; k < e.n; k++) {
                const Cell& o = at(e.next[k]);
                if (o.fill == kNone || o.fill == kSpire || o.fill == kSpan) continue;
                top += o.top; under += o.under; n++;
            }
            if (!n) continue;
            e.fill = kMass;
            e.top = (float)(top / n);
            e.under = (float)(under / n);
        }
    }
}

// What the cells are to be, as heights of their corners: one for all the cells that meet there, so that the land goes on from cell to cell.
void Gorge::raise_corners() {
    const double most = high_ - 0.3;
    for (int c = 0; c < (int)cell_.size(); c++) {
        Cell& e = cell_[(size_t)c];
        if (e.n < 1 && std::fabs(e.off) < river_ + 6) shape_cell(c);
        if (e.n < 3) continue;
        if (e.s > head_ - 2.5 && e.s < edge_ && (!e.land() || e.fill == kSpan)) {   // (two slabs in a cell at the most)
            e.bed = e.least < river_ + 1.0;
            // (and a landing before each end of a tunnel)
            for (const Find& a : find_) if (a.kind == kNeck && !e.land() && e.room < 0) e.bed |= std::min(flat(a.a, { e.x, e.y, 0 }), flat(a.b, { e.x, e.y, 0 })) < 8;
        }
        if (e.land()) {
            e.top = (float)std::min((double)e.top, most);
            if (e.roofed()) e.roof = std::min(e.roof, (float)high_ - 4.0f), e.top = std::max(e.top, e.roof + 3.0f);
            if (e.fill != kSpan) e.under = (float)std::clamp((double)e.under, low_ + 0.02, std::max(low_ + 0.05, (e.fill == kTunnel ? e.floor : e.top) - 3.0));
        }
        if (e.bed) {
            e.bed_top = (float)bed_at(e.s);
            e.bed_under = (float)std::max(low_ + 0.02, e.bed_top - lay_.in(3.6, 5.2));
        }
        const bool has[6] = { e.land(), e.roofed(), e.fill == kTunnel, e.land() && e.fill != kSpan, e.bed, e.bed };
        const float h[6] = { e.top, e.roof, e.floor, e.under, e.bed_top, e.bed_under };
        for (int k = 0; k < e.n; k++) {
            Corner& v = corner_[(size_t)e.corner[k]];
            for (int i = 0; i < 6; i++) {
                if (!has[i]) continue;
                v.have |= (uint8_t)(1 << i);
                v.h[i] += h[i];
                v.at[i]++;                            // (so many, for the mean, less one)
            }
        }
    }
    for (Corner& v : corner_) {
        for (int i = 0; i < 6; i++) if (v.have >> i & 1) { v.h[i] /= (float)(v.at[i] + 1); v.at[i] = -1; }
        auto has = [&](int i) { return (v.have >> i & 1) != 0; };
        if (has(kTop)) v.h[kTop] += (float)lay_.in(-0.35, 0.35);
        if (has(kTop) && has(kRoofAt)) v.h[kTop] = std::max(v.h[kTop], v.h[kRoofAt] + 2.6f);
        if (has(kTop)) v.h[kTop] = std::min(v.h[kTop], (float)most);
        if (has(kUnder)) {
            float over = v.h[kTop];
            if (has(kRoofAt)) over = std::min(over, v.h[kRoofAt]);
            if (has(kFloorAt)) over = std::min(over, v.h[kFloorAt]);
            v.h[kUnder] = std::max((float)low_, std::min(v.h[kUnder] + (float)lay_.in(-0.6, 0.6), over - 2.0f));
        }
        if (has(kBedTop)) {
            const double off = std::fabs(v.off);
            v.h[kBedTop] = (float)(bed_at(v.s) + std::clamp((off - river_ - 0.3) * 0.45, 0.0, 1.0) * lay_.in(0.5, 1.1));
            v.h[kBedUnder] = std::max((float)low_, v.h[kBedUnder] + (float)std::clamp(off * 0.28, 0.0, 1.8));
        }
    }
}

// Its points from the top down: drawn in from the corner towards the rock, each a little its own way, so
// that a wall is never flat. Never out of the cells whose rock it is.
void Gorge::line_corner(const Field& f, int which) {
    Corner& v = corner_[(size_t)which];
    v.first = (int32_t)line_.size();
    v.points = 0;
    if (!v.have) return;
    const Vec3 at{ v.x, v.y, 0 };
    // The way in, and how far, where those of the three cells are rock.
    auto inward = [&](int set, Vec3* way) {
        int one = -1, two = -1, n = 0;
        for (int i = 0; i < 3; i++) if (set >> i & 1) { (n ? two : one) = v.cell[i]; n++; }
        *way = Vec3();
        if (n == 0 || n == 3) return;
        const Cell& a = cell_[(size_t)one];
        if (n == 1) {
            const Vec3 d = Vec3{ a.x, a.y, 0 } - at;
            *way = d * (a.fill == kSpire ? 0.80 : std::min(0.5, 2.3 / norm(d)));
            return;
        }
        for (int k = 0; k < a.n; k++) {
            if (a.next[k] != two) continue;
            const int o = a.corner[k] == which ? a.corner[(k + 1) % a.n] : a.corner[k];
            const Vec3 d = Vec3{ corner_[(size_t)o].x, corner_[(size_t)o].y, 0 } - at;
            *way = d * std::min(0.42, 2.0 / std::max(1e-6, norm(d)));
        }
    };
    auto put = [&](const Vec3& in, double k, double h) {
        Vec3 p = at + in * k;
        p.z = -h;
        line_.push_back(p);
        v.points++;
    };
    auto rock = [&](double h) {                       // the cells that are, there
        int set = 0;
        for (int i = 0; i < 3; i++) {
            const Cell& c = cell_[(size_t)v.cell[i]];
            const bool land = c.land() && h < v.h[kTop] && h > (c.roofed() ? v.h[kRoofAt] : v.h[kUnder]);
            const bool low = c.fill == kTunnel && h < v.h[kFloorAt] && h > v.h[kUnder];
            if (land || low) set |= 1 << i;
        }
        return set;
    };
    auto has = [&](int i) { return (v.have >> i & 1) != 0; };
    if (has(kTop)) {
        int stop[4], n = 0;
        for (int i : { kTop, kRoofAt, kFloorAt, kUnder }) if (has(i)) stop[n++] = i;
        const double top = v.h[kTop], deep = std::max(1.0, top - v.h[stop[n - 1]]);
        bool spire = false;
        for (int i = 0; i < 3; i++) spire |= cell_[(size_t)v.cell[i]].fill == kSpire;
        Vec3 before;
        int set_before = -1;
        for (int i = 0; i < n; i++) {
            const double a = v.h[stop[i]], b = i + 1 < n ? v.h[stop[i + 1]] : a;
            const int set = i + 1 < n ? rock((a + b) / 2) : -1;
            Vec3 in;
            inward(set < 0 ? 0 : set, &in);
            const double r = lay_.unit();
            v.at[stop[i]] = v.points;
            if (!i) put(in, spire ? 0.05 + 0.2 * r : 0.28 * r, a);
            else if (set >= 0 && set != set_before) put(in, 0, a);     // (a cell more or less from here on: they meet at the corner itself)
            else put(before, spire ? 1.0 : 0.55 + 0.45 * r, a);
            if (set < 0) break;
            double from = a;
            const bool wall = set != 7;
            if (!i && wall && a - b > 3.5) {                             // the turf's hem
                from = a - lay_.in(0.8, 2.0);
                put(in, spire ? 0.10 + 0.2 * lay_.unit() : 0.12 + 0.3 * lay_.unit(), from);
            }
            const int m = wall ? std::clamp((int)std::lround((from - b) / 4.4), 1, 7) : 1;
            // At the river's bank it comes out to it: no slit between them.
            const double bank = wall && has(kBedTop) && v.h[kBedTop] < from - 1 && v.h[kBedTop] > b + 0.6 ? v.h[kBedTop] : 1e9;
            const int foot = bank < 1e8 ? std::clamp((int)std::lround((from - bank) / (from - b) * m), 1, std::max(1, m - 1)) : -1;
            for (int k = 1; k < std::max(m, foot + 1); k++) {
                if (k == foot) { put(in, 0.02, bank); continue; }
                double h = from + (b - from) * (k + lay_.in(-0.22, 0.22)) / m;
                if (foot > 0) h = k < foot ? std::max(h, bank + 0.5) : std::min(h, bank - 0.3);
                const double d = (top - h) / deep;
                put(in, spire ? 0.10 + 0.25 * lay_.unit() + 0.55 * d * d : 0.08 + 0.55 * lay_.unit() + 0.37 * d * d, h);
            }
            before = in;
            set_before = set;
        }
    }
    if (has(kBedTop)) {
        int set = 0;
        for (int i = 0; i < 3; i++) if (cell_[(size_t)v.cell[i]].bed) set |= 1 << i;
        Vec3 in;
        inward(set, &in);
        const double a = v.h[kBedTop], b = v.h[kBedUnder];
        v.at[kBedTop] = v.points;
        double back = 0;                              // (the bed may be laid nearer to the area's edge than rock is: back from it)
        while (back < 1.5 && edge_room(f, v.x + in.x * back, v.y + in.y * back) < 0) back += 0.1;
        put(in, std::max(back, 0.15 * lay_.unit()), a);
        put(in, std::max(back, 0.05 + 0.35 * lay_.unit()), a + (b - a) * lay_.in(0.35, 0.6));
        v.at[kBedUnder] = v.points;
        put(in, std::max(back, 0.6 + 0.4 * lay_.unit()), b);
    }
}

// A part for each picture, before it comes up.
Gorge::Put Gorge::make(const Field& f, bool* no_room) {
    switch (stage_) {
    case -1:
        plan(f);
        if (low_field_) return kNoPlace;
        *no_room = false;
        stage_ = 0;
        return kNotYet;
    case 0:
        for (int i = 0; i < 2; i++) { walk(f); walks_++; }
        if (walks_ < kWalks) return kNotYet;
        walks_ = 0;
        if (best_way_q_ < -1e8) {                     // a smaller one then
            if (++size_ < kSizes) return kNotYet;
            size_ = 0;
            stage_ = -2;
            *no_room = true;
            return kNoPlace;
        }
        stage_ = 1;
        return kNotYet;
    case 1:
        lay_way();
        lay_finds(f);
        part_ = 0;
        stage_ = 2;
        return kNotYet;
    case 2:
        lay_cells(f);
        if (part_ >= 0) return kNotYet;
        part_ = 0;
        stage_ = 3;
        return kNotYet;
    case 3:
        fill_cells(f);
        if (part_ < (int)cell_.size()) return kNotYet;
        stage_ = 4;
        return kNotYet;
    case 4:
        close_slits(f);
        more_rock(f);
        raise_corners();
        line_.clear();
        part_ = 0;
        stage_ = 5;
        return kNotYet;
    case 5:
        for (int i = 0; i < 700 && part_ < (int)corner_.size(); i++) line_corner(f, part_++);
        if (part_ < (int)corner_.size()) return kNotYet;
        facet_.clear();
        slab_.clear();
        stack_.clear();
        part_ = 0;
        stage_ = 6;
        return kNotYet;
    case 6: {
        const int to = std::min((int)cell_.size(), part_ + 220);
        build(part_, to);
        part_ = to;
        if (part_ < (int)cell_.size()) return kNotYet;
        stage_ = 7;
        return kNotYet;
    }
    case 7:
        plant();
        known_.clear();
        order_.reserve(stack_.size());
        seen_.assign(stack_.size(), 0);
        models_.reset();
        made_ = true;
        stage_ = 8;
        return kDone;
    default: return made_ ? kDone : kNoPlace;
    }
}

// ---- what is hit

bool Gorge::in_rock(const Vec3& p) const {
    if (!made_) return false;
    const int c = cell_at(p.x, p.y);
    if (c < 0 || cell_[(size_t)c].stack < 0) return false;
    const Stack& s = stack_[(size_t)cell_[(size_t)c].stack];
    for (int k = 0; k < 2; k++) {
        if (s.slab[k] < 0) continue;
        const Slab& b = slab_[(size_t)s.slab[k]];
        if (-p.z > b.z1 || -p.z < b.z0) continue;
        bool in = false;                              // so many of its facets over it: an odd number, and it is in it
        for (uint32_t i = b.first; i < b.first + b.n; i++) {
            const Facet& t = facet_[i];
            bool over = false;
            for (int e = 0; e < 3; e++) {
                const Vec3 &a = t.v[e], &d = t.v[(e + 1) % 3];
                if ((a.y > p.y) != (d.y > p.y) && p.x < a.x + (d.x - a.x) * (p.y - a.y) / (d.y - a.y)) over = !over;
            }
            if (!over || std::fabs(t.normal.z) < 1e-9) continue;
            const double z = t.v[0].z - ((p.x - t.v[0].x) * t.normal.x + (p.y - t.v[0].y) * t.normal.y) / t.normal.z;
            if (z < p.z) in = !in;
        }
        if (in) return true;
    }
    return false;
}

bool Gorge::deep_in_rock(const Vec3& p) const {
    if (!in_rock(p)) return false;
    for (int i = 0; i < 8; i++) if (!in_rock(p + along(i * kPi / 4) * kTouchM)) return false;
    return in_rock(p + kUp * kTouchM) && in_rock(p - kUp * kTouchM);
}

double Gorge::beside(const Vec3& p) const {
    for (double r : { 0.0, 1.0, kCloserM, 2.75, kCloseM })
        for (int i = 0; i < 8; i++) if (in_rock(p + along(i * kPi / 4) * r)) return r;
    return 1e9;
}

bool Gorge::clear_of(const Vec3& a, const Vec3& b, double m) const {
    for (const Stack& s : stack_)
        if ((s.slab[0] >= 0 || s.slab[1] >= 0) && near_segment({ a.x, a.y, 0 }, { b.x, b.y, 0 }, { s.x, s.y, 0 }) < m + s.r) return false;
    return true;
}

// ---- what the way flown goes into, by and through

void Gorge::from_the_start(double t) {
    crowded_ = stuck_ = running_ = false;
    hit_t_ = near_t_ = -1e9;
    near_m_ = 1e9;
    found_ = 0;
    in_narrow_ = -1;
    out_t_ = t;
    done_ = 0;
    for (Find& a : find_) a.found = false;
}

bool Gorge::fly_in(const Step& s, const Field& f, bool look, bool* no_room) {
    quad_ = s.b;
    indoors_ = f.room.on;
    if (indoors_) return false;
    if (asked_ > 0 && asked_ != number_ && number_ > 0) { number_ = asked_; stage_ = -1; made_ = up_ = false; }
    if (made_ && flat(f.home, home_) > kHomeOffM) { stage_ = -1; made_ = up_ = false; }   // taken off somewhere else
    if (!up_) {
        if (!made_) {
            if (!look) return false;
            const bool none = make(f, no_room) == kNoPlace;
            if (!made_) return none;
        }
        crowded_ = !clear_of(s.b, s.b + Vec3{ s.v.x, s.v.y, 0 }, kClearM);
        if (crowded_) return false;
        up_ = true;
        double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
        for (const Stack& k : stack_) { x0 = std::min<double>(x0, k.x - k.r); x1 = std::max<double>(x1, k.x + k.r); y0 = std::min<double>(y0, k.y - k.r); y1 = std::max<double>(y1, k.y + k.r); }
        rising().put(s.t, { (x0 + x1) / 2, (y0 + y1) / 2, 0 }, std::hypot(x1 - x0, y1 - y0) / 2, -low_, -high_);
        out_t_ = s.t;
        told_->stands(s);
    }
    if (!rising().there(s.b)) { stuck_ = true; near_m_ = 1e9; in_narrow_ = -1; out_t_ = s.t; return false; }   // (it is still coming up here; and round a quad that is there is no hit)
    const Vec3 d = s.b - s.a;
    const double len = norm(d);
    const int n = std::clamp((int)std::ceil(len / 0.5), 1, 24);
    bool stone = false;
    for (int i = 1; i <= n && !stone; i++) {
        const Vec3 p = s.a + d * ((double)i / n);
        if (!deep_in_rock(p)) continue;
        stone = true;
        if (stuck_) continue;
        hit_t_ = s.t;
        hit_p_ = p;
        near_m_ = 1e9;
        told_->into_rock(s);
    }
    stuck_ = stone;

    double off;
    const double at = along_way(s.b, &off), half = half_at(at), over = -s.b.z - bed_at(at);
    // Close by: said once it is behind and was not touched.
    const double speed = norm(s.v);
    if (!stuck_ && s.t - hit_t_ > 1 && speed > 5 && !(std::fabs(off) < half + 1 && over < kOverM && half < width() / 2 - 1)) {   // (in the narrows it always is)
        const double m = beside(s.b);
        if (m <= kCloseM) { near_m_ = std::min(near_m_, m); near_t_ = s.t; }
    }
    if (near_m_ <= kCloseM && s.t - near_t_ > 0.35) {
        if (near_m_ >= 1.0) told_->by_rock(s, near_m_);
        near_m_ = 1e9;
    }
    // Under and through.
    for (Find& a : find_) {
        double k;
        if (!through(a.at, a.way, 60, s.a, s.b, &k)) continue;
        const Vec3 p = lerp(s.a, s.b, k), o = p - a.at;
        const double aside = std::fabs(o.y * a.way.x - o.x * a.way.y), h = -p.z;
        if (aside > a.wide + Game::kMarginM || h < a.floor - Game::kMarginM || h > a.roof + 3.5 + Game::kMarginM || stuck_) continue;
        const bool first = !a.found;
        a.found = true;
        found_ += first;
        told_->under(s, (int)(&a - find_.data()), first, s.t0 + (s.t - s.t0) * k);
    }
    // The narrows: from one end to the other.
    if (std::fabs(off) < half + 2 && over > -2 && over < kOverM) {
        int now = -1;
        for (int i = 0; i < (int)narrow_.size(); i++) if (at >= narrow_[(size_t)i].s0 && at <= narrow_[(size_t)i].s1) now = i;
        if (now >= 0 && now != in_narrow_) {
            const Narrow& n = narrow_[(size_t)now];
            in_narrow_ = now;
            from_ = at - n.s0 < 6 ? 1 : n.s1 - at < 6 ? -1 : 0;   // (in over the wall: not the whole of it)
            in_since_ = s.t;
        } else if (now < 0 && in_narrow_ >= 0) {
            const Narrow& n = narrow_[(size_t)in_narrow_];
            const bool out = from_ > 0 ? at > n.s1 && at < n.s1 + 12 : from_ < 0 && at < n.s0 && at > n.s0 - 12;
            in_narrow_ = -1;
            if (out) told_->out_of_narrows(s, in_since_);
        }
    } else in_narrow_ = -1;
    // A run: in at the falling water, down the river, out over the edge.
    auto across = [&](double w, double* k) {
        const Way g = way_at(w);
        const Vec3 go = unit(way_at(w + 2).p - way_at(w - 2).p), flat_go = unit(Vec3{ go.x, go.y, 0 });
        double o;
        if (dot(d, flat_go) <= 0 || !through({ g.p.x, g.p.y, s.b.z }, flat_go, g.half + Game::kMarginM, s.a, s.b, k, &o)) return false;
        return -s.b.z > g.bed - 2 && -s.b.z < g.bed + 16;
    };
    double k;
    if (across(head_, &k)) {
        running_ = true;
        t0_ = s.t0 + (s.t - s.t0) * k;
        done_ = 0;
        out_t_ = s.t;
        told_->run_begins(s, t0_);
    } else if (running_ && across(edge_, &k) && done_ > 0.45) {   // (some of it may be cut off by a tunnel, most of it not)
        running_ = false;
        told_->run_ends(s, s.t, s.t0 + (s.t - s.t0) * k - t0_);
    }
    if (running_) {
        bool in = std::fabs(off) < half + 5 && over < kOverM;
        for (const Find& a : find_) in = in || (a.kind == kNeck && near_segment({ a.a.x, a.a.y, 0 }, { a.b.x, a.b.y, 0 }, { s.b.x, s.b.y, 0 }) < kCutM + 4);
        if (in) { out_t_ = s.t; if (std::fabs(off) < half) done_ = std::max(done_, (at - head_) / (edge_ - head_)); }
        else if (s.t - out_t_ > kOutS) {
            running_ = false;
            told_->run_lost(s);
        }
    }
    return false;
}

int Gorge::ways_on(Vec3* out, int max) const {
    if (!up_ || max < 1) return 0;
    if (rising().waiting()) { out[0] = rising().middle(); return 1; }
    // On a run the river itself, else the falling water; then the nearest not found yet.
    const double at = running_ ? along_way(quad_, nullptr) : 0;
    const Way w = way_at(running_ ? std::min(edge_ + 6, at + 14) : head_);
    out[0] = w.p - Vec3{ 0, 0, 5 };
    if (max < 2) return 1;
    const Find* best = nullptr;
    for (const Find& a : find_) if (!a.found && (!best || norm(a.at - quad_) < norm(best->at - quad_))) best = &a;
    if (!best) return 1;
    out[1] = best->at;
    return 2;
}

// ---- the game

void Canyon::again_from(double t) {
    from_the_start(t);
    far_ = false;
    pass_t_ = rock_t_ = counted_t_ = close_t_ = -1e9;
    score_ = hits_ = runs_ = chain_ = narrows_ = 0;
}

void Canyon::begin(double t) {
    again_from(t);
    if (number() > 0 && number() != kept_) {          // (what was flown in before, unless it is the one kept)
        another();
        best_s_ = last_s_ = 0;
    }
    Gorge::ask(kept_);
    take_down();
    wave_.none();
}

void Canyon::restart(double t) {
    again_from(t);                                    // (what is up stays up)
}

void Canyon::again(double t) {
    another();
    best_s_ = last_s_ = 0;
    Game::again(t);
    Gorge::ask(0);                                    // (another, until the next flight, if one is kept)
}

void Canyon::moved(double t, const Field& f) {
    lay_anew();
    best_s_ = 0;
    Game::moved(t, f);
    take_down();
    wave_.none();
}

void Canyon::end(double) {
    best_ = std::max(best_, score_);
    take_down();
    end_run();
    wave_.none();
}

std::string Canyon::best_text() const {
    char b[40];
    if (best_s_ > 0) std::snprintf(b, sizeof(b), "NO. %d IN %.1f S", number(), best_s_);
    else if (best_) std::snprintf(b, sizeof(b), "%d POINTS", best_);
    else return std::string();
    return b;
}

void Canyon::fly(const Step& s, const Field& f) {
    far_ = f.far(s.b);
    const int before = number();
    if (fly_in(s, f, s.t >= look_t_, &no_room_)) look_t_ = s.t + kLookS;
    if (before > 0 && number() != before) best_s_ = 0;   // (another was asked for)
}

void Canyon::stands(const Step& s) { flash(s.t, true, "CANYON %d", number()); }

void Canyon::into_rock(const Step& s) {
    if (s.t - rock_t_ > 1.5) {
        hits_++;
        counted_t_ = s.t;
        cue(Cue::kCrash);
        chain_ = 0;
        clean_ = false;
        if (running()) {
            late_ += kHitS;
            flash(s.t, false, "INTO THE ROCK  +%.0f S", kHitS);
        } else flash(s.t, false, "INTO THE ROCK");
    }
    rock_t_ = s.t;
}

void Canyon::score(double t, int points, const char* what) {
    score_ += points;
    cue(Cue::kPoint);
    flash(t, true, "%s +%d", what, points);
}

void Canyon::by_rock(const Step& s, double m) {
    if (s.t - close_t_ <= 1.5) return;
    const bool closer = m <= kCloserM;
    score(s.t, closer ? kCloserPoints : kClosePoints, closer ? "VERY CLOSE" : "CLOSE");
    close_t_ = s.t;
}

void Canyon::under(const Step& s, int i, bool first, double t) {
    static const char* const kName[3] = { "ARCH", "CAVE", "TUNNEL" };
    const Kind kind = find(i).kind;
    if (!first) score(s.t, kAgainPoints, kName[kind]);
    else {
        cue(Cue::kBonus);
        score_ += points_of(kind);
        flash(s.t, true, "%s +%d  %d OF %d", kName[kind], points_of(kind), found(), finds());
    }
    pass_t_ = t;
}

// Without touching the sides, and the more of them on end the better.
void Canyon::out_of_narrows(const Step& s, double since) {
    if (counted_t_ > since) return;
    chain_ = std::min(chain_ + 1, kMostChain);
    narrows_++;
    const int points = kNarrowPoints * chain_;
    score_ += points;
    cue(chain_ > 1 ? Cue::kBonus : Cue::kPoint);
    if (chain_ > 1) flash(s.t, true, "CLEAN NARROWS +%d  X%d", points, chain_);
    else flash(s.t, true, "CLEAN NARROWS +%d", points);
}

void Canyon::run_begins(const Step& s, double t) {
    clean_ = true;
    late_ = 0;
    pass_t_ = t;
    cue(Cue::kGo);
    flash(s.t, true, "GO");
}

void Canyon::run_ends(const Step& s, double t, double secs) {
    runs_++;
    const double took = secs + late_;
    last_s_ = took;
    pass_t_ = t;
    const bool best = best_s_ <= 0 || took < best_s_;
    if (best) best_s_ = took;
    cue(best && runs_ > 1 ? Cue::kBest : Cue::kDone);
    score_ += kRunPoints + (clean_ ? kCleanPoints : 0);
    flash(s.t, true, "%s%.1f S%s", best && runs_ > 1 ? "BEST " : "", took, clean_ ? "  CLEAN" : "");
}

void Canyon::run_lost(const Step& s) {
    cue(Cue::kOver);
    flash(s.t, false, "RUN OVER");
}

int Canyon::targets(Vec3* out, int max) const { return ways_on(out, max); }

void Canyon::draw(double t, const Pen& pen, const SceneState& st) const {
    draw_gorge(t, pen, st);
    if (!up() || !wave_.waiting()) draw_streaks(wave_.pen(pen, t, st), t - pass_t_, st);
}

void Canyon::labels(double, const Pen& pen, const SceneState& st, Scene* out) const {
    static const char* const kFind[3] = { "ARCH 100", "COVERED WAY 150", "TUNNEL 250" };
    label_gorge(pen, st, out, "RIVER RUN: IN HERE", kFind);
}

void Canyon::say(double t, GameText* o) const {
    const int all = finds();
    if (!flying_) {
        if (summing(t)) {
            std::snprintf(o->title, sizeof(o->title), "SKY CANYON %d", score_);
            if (best_s_ > 0) std::snprintf(o->sub, sizeof(o->sub), "NO. %d  BEST RUN %.1f S  FOUND %d OF %d  %d %s", number(), best_s_, found(), all, hits_, hits_ == 1 ? "HIT" : "HITS");
            else std::snprintf(o->sub, sizeof(o->sub), "NO. %d  FOUND %d OF %d  %d %s", number(), found(), all, hits_, hits_ == 1 ? "HIT" : "HITS");
        } else {
            std::snprintf(o->title, sizeof(o->title), "SKY CANYON");
            std::snprintf(o->sub, sizeof(o->sub), "TAKE OFF AND FLY A LITTLE: IT COMES UP ALL AROUND");
        }
        return;
    }
    std::snprintf(o->title, sizeof(o->title), up() ? "SKY CANYON %d" : "SKY CANYON", score_);
    if (indoors()) {
        std::snprintf(o->sub, sizeof(o->sub), "NOT INDOORS");
        o->warn = true;
    } else if (low_field()) {
        std::snprintf(o->sub, sizeof(o->sub), "NO ROOM UNDER THE CEILING SET");
        o->warn = true;
    } else if (say_place(far_, o)) {
    } else if (!up()) {
        std::snprintf(o->sub, sizeof(o->sub), crowded() ? "FLY BACK TO THE TAKE-OFF: IT COMES UP WHERE YOU ARE" : "LAYING IT OUT");
        o->warn = crowded();
    } else if (running()) {
        std::snprintf(o->title, sizeof(o->title), "%.1f S", std::max(0.0, t - run_at()) + late_);
        if (away(t) > 1) {
            std::snprintf(o->sub, sizeof(o->sub), "BACK TO THE RIVER");
            o->warn = true;
        } else if (best_s_ > 0) std::snprintf(o->sub, sizeof(o->sub), "DOWN THE RIVER, OVER THE EDGE   BEST %.1f", best_s_);
        else std::snprintf(o->sub, sizeof(o->sub), "DOWN THE RIVER, OVER THE EDGE");
        o->bar = (float)std::clamp(done(), 0.0, 1.0);
    } else {
        if (best_s_ > 0) std::snprintf(o->sub, sizeof(o->sub), "FOUND %d OF %d   THROUGH THE FALLING WATER: A RUN, BEST %.1f S", found(), all, best_s_);
        else std::snprintf(o->sub, sizeof(o->sub), "FOUND %d OF %d   THROUGH THE FALLING WATER: A RUN", found(), all);
    }
}

}  // namespace ar
