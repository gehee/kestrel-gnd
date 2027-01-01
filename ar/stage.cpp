#include "ar/stage.hpp"

#include <algorithm>
#include <cmath>

#include "ar/solid.hpp"

namespace ar {

namespace {
uint8_t byte(double x) { return (uint8_t)std::lround(std::clamp(x, 0.0, 1.0) * 255); }
void way(int8_t* o, const Vec3& n) {
    const double a[3] = { n.x, n.y, n.z };
    for (int i = 0; i < 3; i++) o[i] = (int8_t)std::lround(std::clamp(a[i], -1.0, 1.0) * 127);
}
}  // namespace

int Parts::next() {
    if (++at_ >= (int)part_.size()) part_.push_back({});
    for (int i = 0; i < kLevels; i++)
        if (round_ < 0 || (i >= from(round_) && i < to(round_))) part_[(size_t)at_].at[i] = { (uint32_t)model_[i]->index.size(), 0, (uint32_t)model_[i]->v.size(), 0 };
    return at_;
}

uint32_t Parts::half(uint32_t a, uint32_t b) {
    const uint64_t edge = (uint64_t)std::min(a, b) << 32 | std::max(a, b);
    const auto at = std::lower_bound(mid_.begin(), mid_.end(), edge, [](const Mid& m, uint64_t e) { return m.edge < e; });
    if (at != mid_.end() && at->edge == edge) return at->at;
    scene3d::Vertex m = tmp_[a];
    const scene3d::Vertex& q = tmp_[b];
    for (int i = 0; i < 3; i++) m.p[i] = (m.p[i] + q.p[i]) * 0.5f;
    for (int i = 0; i < 2; i++) m.uv[i] = (m.uv[i] + q.uv[i]) * 0.5f;
    m.k = (m.k + q.k) * 0.5f;
    const uint32_t made = (uint32_t)tmp_.size();
    mid_.insert(at, { edge, made });
    tmp_.push_back(m);
    return made;
}

void Parts::cut(uint32_t a, uint32_t b, uint32_t c, double most, int deep) {
    auto longer = [&](uint32_t p, uint32_t q) {
        const float *x = tmp_[p].p, *y = tmp_[q].p, dx = x[0] - y[0], dy = x[1] - y[1], dz = x[2] - y[2];
        return dx * dx + dy * dy + dz * dz > most * most;
    };
    const bool ab = deep > 0 && longer(a, b), bc = deep > 0 && longer(b, c), ca = deep > 0 && longer(c, a);
    if (ab && bc && ca) {
        const uint32_t x = half(a, b), y = half(b, c), z = half(c, a);
        cut(a, x, z, most, deep - 1); cut(x, b, y, most, deep - 1); cut(z, y, c, most, deep - 1); cut(x, y, z, most, deep - 1);
    } else if (ab) {
        const uint32_t x = half(a, b);
        cut(c, a, x, most, deep - 1); cut(c, x, b, most, deep - 1);
    } else if (bc) {
        const uint32_t x = half(b, c);
        cut(a, b, x, most, deep - 1); cut(a, x, c, most, deep - 1);
    } else if (ca) {
        const uint32_t x = half(c, a);
        cut(b, c, x, most, deep - 1); cut(b, x, a, most, deep - 1);
    } else {
        cut_.insert(cut_.end(), { a, b, c });
    }
}

void Parts::shape(const Vec3* v, int n, const Vec3& normal, const Look& l, double most) {
    if (n < 3 || at_ < 0 || finest_ == kLevels - 1) return;
    Vec3 round;                                   // the way it goes round: against the clock from where it faces to
    for (int i = 1; i + 1 < n; i++) round = round + solid::cross(v[i] - v[0], v[i + 1] - v[0]);
    const bool turned = dot(round, normal) < 0;
    tmp_.clear();
    mid_.clear();
    for (int i = 0; i < n; i++) {
        scene3d::Vertex p;
        // To half a millimetre: what two shapes worked out apart have in common is then the same to the last bit, and
        // so are the points halfway, or the picture has pinholes along it.
        const Vec3 at = v[i] - o_;
        p.p[0] = (float)(std::round(at.x * 2048) / 2048);
        p.p[1] = (float)(std::round(at.y * 2048) / 2048);
        p.p[2] = (float)(std::round(at.z * 2048) / 2048);
        way(p.n, normal);
        p.n[3] = (int8_t)l.layer;
        p.c[0] = byte(l.c.r); p.c[1] = byte(l.c.g); p.c[2] = byte(l.c.b); p.c[3] = byte(l.a);
        p.k = l.k ? l.k[i] : 1;
        p.uv[0] = l.uv ? l.uv[i][0] : 0;
        p.uv[1] = l.uv ? l.uv[i][1] : 0;
        tmp_.push_back(p);
    }
    for (int at = round_ < 0 ? 0 : from(round_); at < (round_ < 0 ? kLevels : to(round_)); at++) {
        cut_.clear();
        for (uint32_t i = 2; i < (uint32_t)n; i++) cut(0, turned ? i : i - 1, turned ? i - 1 : i, std::min(most, kEdgeM[at]), 8);
        scene3d::Model& m = *model_[at];
        mine_.assign(tmp_.size(), UINT32_MAX);
        for (uint32_t i : cut_) {
            if (mine_[i] == UINT32_MAX) { mine_[i] = (uint32_t)m.v.size(); m.v.push_back(tmp_[i]); }
            m.index.push_back(mine_[i]);
        }
        Range& r = part_[(size_t)at_].at[at];
        r.count = (uint32_t)m.index.size() - r.first;
        r.highest = (uint32_t)m.v.size() - 1;
    }
}

void Parts::draw(scene3d::List* l, const Vec3& eye, const int8_t* level, const scene3d::Draw& how) const {
    if (finest_ < 0) return;
    constexpr uint32_t kSkipped = 600;            // so much of what is not wanted costs less than another call
    scene3d::Draw d = how;
    put3(d.at, o_ - eye);
    d.count = 0;
    int at = kNot;
    uint32_t skipped = 0;
    auto done = [&] {
        if (at >= 0 && d.count) { d.model = model_[at]; l->draw.push_back(d); }
        at = kNot;
        d.count = d.highest = skipped = 0;
    };
    for (size_t i = 0; i < part_.size(); i++) {
        if (level[i] == kHidden) { done(); continue; }
        if (level[i] < 0) { if (at >= 0) skipped += part_[i].at[at].count; continue; }
        const int want = std::min<int>(level[i], finest_);
        const Range& r = part_[i].at[want];
        if (at != want || skipped > kSkipped) {
            done();
            at = want;
            d.first = r.first;
            d.lowest = r.lowest;
        }
        d.count += skipped + r.count;
        d.highest = std::max(d.highest, r.highest);  // (a part may have nothing in it)
        skipped = 0;
    }
    done();
    l->any = true;
}

void Lines::edge(const Vec3& a, const Vec3& b, const Vec3& f1, const Vec3& f2, double most) {
    const Vec3 d = b - a;
    const double l = norm(d);
    if (l < 1e-6) return;
    const int n = std::clamp((int)std::ceil(l / most), 1, 64);
    const uint32_t first = (uint32_t)model_->line.size();
    for (int i = 0; i <= n; i++)
        for (int side = -1; side <= 1; side += 2) {
            scene3d::LineVertex v;
            put3(v.p, a + d * ((double)i / n) - o_);
            way(v.along, d * (1 / l));
            v.along[3] = (int8_t)(127 * side);
            way(v.n1, f1);
            way(v.n2, f2);
            v.n1[3] = v.n2[3] = 0;
            model_->line.push_back(v);
        }
    for (uint32_t i = 0; i < (uint32_t)n; i++) {
        const uint32_t p = first + 2 * i;
        model_->index.insert(model_->index.end(), { p, p + 1, p + 2, p + 2, p + 1, p + 3 });
    }
}

void Lines::draw(scene3d::List* l, const Vec3& eye, scene3d::Draw d, const uint8_t* wanted) const {
    if (model_->index.empty()) return;
    d.model = model_;
    d.pass = scene3d::Draw::kLines;
    put3(d.at, o_ - eye);
    d.first = d.count = 0;
    const uint32_t all = (uint32_t)model_->index.size();
    auto done = [&] { if (d.count) l->draw.push_back(d); d.count = 0; };
    if (!wanted) d.count = all;
    else
        for (size_t i = 0; i < part_.size(); i++) {
            if (!wanted[i]) { done(); continue; }
            if (!d.count) d.first = part_[i];
            d.count += (i + 1 < part_.size() ? part_[i + 1] : all) - part_[i];
        }
    done();
    l->any = true;
}

void Stage::look(const Pen& pen, double t) {
    const Lens& lens = pen.lens();
    scene3d::List& l = list;
    std::copy(pen.turn(), pen.turn() + 9, l.cam);
    l.w = (float)lens.w; l.h = (float)lens.h; l.f = (float)lens.f; l.cx = (float)lens.cx; l.cy = (float)lens.cy;
    l.k1 = (float)lens.k1; l.k2 = (float)lens.k2;
    l.most = (float)(lens.max_deg * kDeg);
    l.add = pen.add_alpha();
    l.time = (float)std::fmod(std::max(0.0, t), scene3d::List::kWrapS);
    l.any = true;
    if (const Front* f = pen.front()) {
        scene3d::List::Front& o = l.front;
        o.on = true;
        put3(o.o, f->o - pen.eye());
        put3(o.n, f->n);
        put3(o.light, f->light);
        o.at = (float)f->at; o.lean = (float)f->lean; o.foot = (float)(f->foot - pen.eye().z); o.soft = (float)f->soft;
        o.slow = (float)f->slow; o.rise = (float)f->rise; o.by = (float)f->by; o.free = (float)f->free;
    }
}

}  // namespace ar
