// Sky Canyon drawn by the graphics chip: its rock, river, trees and houses made into models once, and a list of them
// for each picture. Its shape and colours are ar/canyon_art's. What is another thing in every picture - the water that
// falls, what is to be found - is worked out as ever, among the models by its depth.
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "ar/canyon.hpp"
#include "ar/scene.hpp"
#include "ar/solid.hpp"
#include "ar/stage.hpp"

namespace ar {

using namespace solid;

struct Gorge::Models {
    explicit Models(const Vec3& o) : rock(o), river(o), props(o), outline(o) {}
    int step = 0, round = 0;                      // the next piece of the work
    Making making[Parts::kRounds];
    // Their slabs, those near each other one after the other, so that what is seen is a few long runs.
    std::vector<int16_t> order;
    std::vector<int16_t> part;                    // each slab's place in it
    Parts rock, river, props;                     // a part for each slab, and for each slab; the props'
    Lines outline;                                // what is alight while it comes up
    std::vector<int8_t> level, wet;
    std::vector<uint8_t> alight, stands;          // (stands: the props that are seen)
    std::vector<int> last;                        // what is seen through: 0 the falling water, 1 the edge, 2 and on the finds
};

// The next piece of it. False: all is made.
bool Gorge::make_models(Models& m) const {
    constexpr int kSlabs = 1;                     // (for one piece)
    constexpr double kTileM = 24;
    if (!m.step++) {
        if (m.round) return true;
        std::vector<std::pair<int, int>> at;
        for (int i = 0; i < (int)slab_.size(); i++) {
            const Cell& c = cell_[(size_t)slab_[(size_t)i].cell];
            const int x = (int)std::floor((c.x - x0_) / kTileM), y = (int)std::floor((c.y - y0_) / kTileM);
            at.push_back({ y * 1000 + (y & 1 ? 999 - x : x), i });
        }
        std::sort(at.begin(), at.end());
        m.part.assign(slab_.size(), 0);
        for (const auto& a : at) { m.part[(size_t)a.second] = (int16_t)m.order.size(); m.order.push_back((int16_t)a.second); }
        return true;
    }
    int at = m.step - 2;
    const int slabs = (int)m.order.size();
    if (at * kSlabs < slabs) {
        for (int n = at * kSlabs; n < std::min(slabs, (at + 1) * kSlabs); n++) {
            const Slab& s = slab_[(size_t)m.order[(size_t)n]];
            m.rock.next();
            m.river.next();
            if (!m.round) m.outline.next();
            // Each a little into its neighbours: they are not all equally fine, and between two that are not the
            // chip would leave pinholes.
            const Cell& c = cell_[(size_t)s.cell];
            auto wide = [&](const Vec3* v, Vec3* out) {
                for (int k = 0; k < 3; k++) {
                    const double x = v[k].x - c.x, y = v[k].y - c.y, by = 1 + 0.05 / std::max(1.0, std::hypot(x, y));
                    out[k] = { c.x + x * by, c.y + y * by, v[k].z };
                }
            };
            for (uint32_t i = s.first; i < s.first + s.n; i++) {
                const Facet& f = facet_[i];
                Vec3 v[3];
                wide(f.v, v);
                if (f.water) {                       // (its light goes by how far down the river it is: the chip works it out)
                    const float run[2] = { f.water == 2 ? 8.0f : 4.6f, (float)(i * 7 % 5) }, uv[3][2] = { { run[0], run[1] }, { run[0], run[1] }, { run[0], run[1] } };
                    m.river.shape(v, 3, f.normal, { f.c, 1, f.k, uv });
                } else m.rock.shape(v, 3, f.normal, { f.c, 1, f.k });
                for (int k = 0; k < 3 && !m.round; k++) {   // (a side that two of them have, once)
                    const Vec3 &a = f.v[k], &b = f.v[(k + 1) % 3];
                    bool had = false;
                    for (uint32_t j = s.first; j < i && !had; j++)
                        for (int q = 0; q < 3 && !had; q++) {
                            const Vec3 &c = facet_[j].v[q], &d = facet_[j].v[(q + 1) % 3];
                            auto same = [](const Vec3& x, const Vec3& y) { return x.x == y.x && x.y == y.y && x.z == y.z; };
                            had = (same(a, c) && same(b, d)) || (same(a, d) && same(b, c));
                        }
                    if (!had) m.outline.edge(a, b, f.normal, f.normal, Parts::kEdgeM[0]);
                }
            }
        }
        return true;
    }
    at -= (slabs + kSlabs - 1) / kSlabs;
    return props_.model(at, &m.props);
}

bool Gorge::modelled(const Pen& pen) const {
    if (!made_) return false;
    if (!models_) models_ = std::make_shared<Models>(home_);
    Models& m = *models_;
    Parts* const parts[] = { &m.rock, &m.river, &m.props };
    if (m.round < Parts::kRounds) {
        Making& now = m.making[m.round];
        if (!m.step) for (Parts* p : parts) p->round(m.round);
        if (now.work(!up_ || rising().waiting() ? 3 : 1, [&] { return make_models(m); })) {
            std::vector<scene3d::ModelRef>& soon = pen.stage()->list.soon;
            for (const Parts* p : parts) p->send(m.round, &soon);
            if (!m.round) soon.push_back(m.outline.ref());
            now.sending(soon);
        }
        if (now.ready()) {
            for (Parts* p : parts) p->finest(Parts::to(m.round) - 1);
            std::printf("ar canyon: %d facets of %d slabs, models of round %d: triangles of the rock", facets(), slabs(), m.round);
            for (int i = 0; i < Parts::kLevels; i++) std::printf(" %zu", m.rock.ref(i)->index.size() / 3);
            std::printf("\n");
            m.round++;
            m.step = 0;
        }
    }
    return m.round > 0;
}

void Gorge::draw_models(double t, const Pen& pen, const SceneState& st) const {
    Stage& stage = *pen.stage();
    Models& m = *models_;
    scene3d::List& l = stage.list;
    const Vec3 eye = pen.eye();
    const double eh = -eye.z;
    const Front* const wave = pen.front();
    stage.look(pen, t);
    l.fog = { { lowpoly::kHaze.r, lowpoly::kHaze.g, lowpoly::kHaze.b }, 45, 230, 0.42f };
    l.thin = { 70, 230, 0.30f };                     // (the farther, the more of the real sky is before it)
    const double since = t - hit_t_;
    if (since >= 0 && since <= 0.8) {                // struck()
        put3(l.spot.at, hit_p_ - eye);
        put3(l.spot.c, kWarn);
        l.spot.k = (float)(1 - since / 0.8);
        l.spot.most = 0.85f;
        l.spot.full = 1.4f;
        l.spot.span = 9;
    }
    const int least = wave ? 1 : 0;                  // (its foremost edge goes over the rock in smaller steps)
    m.level.assign(slab_.size(), Parts::kNot);
    m.alight.assign(slab_.size(), 0);
    m.stands.assign((size_t)props_.count(), 0);
    m.last.clear();
    // (what is in the picture and not behind the rest of it: order_ and seen_, as draw_gorge has just found it)
    for (const auto& o : order_) {
        const Stack& s = stack_[(size_t)o.second];
        const uint8_t seen = seen_[(size_t)o.second];
        const double off = std::sqrt(o.first) - s.r;
        for (int k = 0; k < 2; k++) {
            if (!(seen >> k & 1)) continue;
            const Slab& b = slab_[(size_t)s.slab[k]];
            const size_t at = (size_t)m.part[(size_t)s.slab[k]];
            m.level[at] = (int8_t)std::max(least, Parts::level(std::hypot(std::max(0.0, off), std::max({ 0.0, eh - b.z1, b.z0 - eh }))));
            if (wave) m.alight[at] = wave->passed({ s.x, s.y, -b.z0 }) + s.r > 0 && wave->passed({ s.x, s.y, -b.z1 }) - s.r < 1.6 * wave->soft;
        }
        for (int k = 0; k < 3; k++) if (seen >> k & 4) m.stands[(size_t)s.prop[k]] = 1;
        if (seen) drawn_.seen++;
        if (s.fall) m.last.push_back(0);
        if (s.lip) m.last.push_back(1);
        if (s.find >= 0) m.last.push_back(2 + s.find);
    }
    scene3d::Draw d;
    d.alpha = st.covers(0.94f);
    m.rock.draw(&l, eye, m.level.data(), d);
    m.wet.resize(m.level.size());
    for (size_t i = 0; i < m.level.size(); i++) m.wet[i] = m.level[i] < 0 ? (int8_t)Parts::kNot : m.level[i];
    d.flows = true;
    m.river.draw(&l, eye, m.wet.data(), d);
    if (wave) {
        scene3d::Draw o;
        put3(o.rim.c, st.pal.next);
        o.rim.a = 0.9f;
        o.rim.width_m = 0;
        o.rim.min_px = o.rim.max_px = 0.9f * pen.scale();
        o.inner = o.rim;
        o.front_only = o.hard = true;
        o.bias = 0.005f;
        m.outline.draw(&l, eye, o, m.alight.data());
    }
    props_.draw(m.props, pen, st.covers(0.95f), &l, 0, 1e9, m.stands.data());

    // What is seen through, the farthest first, as order_ has it from the nearest on.
    const Pen clear = pen.onto(&stage.clear);
    for (size_t i = m.last.size(); i-- > 0;) {
        if (m.last[i] == 0) paint_fall(t, clear, st);
        else if (m.last[i] == 1) paint_lip(t, clear, st);
        else paint_find(t, pen.onto(&stage.solid), st, find_[(size_t)(m.last[i] - 2)]);
    }
}

}  // namespace ar
