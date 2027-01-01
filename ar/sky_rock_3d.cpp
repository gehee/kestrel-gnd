// Floating Island drawn by the graphics chip: its rock, tunnels, trees, houses and water made into models once, when
// it is up, and a list of them for each picture. Its shape, its colours and all that is played are the other two files'.
// What is another thing in every picture - the stones round the mouths, the guide rings, the smoke - is worked out
// as ever, among the models by its depth.
#include <cstdio>

#include "ar/scene.hpp"
#include "ar/sky_rock.hpp"
#include "ar/solid.hpp"
#include "ar/stage.hpp"

namespace ar {

using namespace solid;

struct Island::Models {
    explicit Models(const Vec3& o) : rock(o), tunnels(o), top(o), props(o), fall(o), edges(o), outline(o) {}
    Look look = Look::kNeon;
    Palette pal;
    int step = 0, round = 0;                      // the next piece of the work
    Making making[Parts::kRounds];
    Parts rock;                                   // a part for each of its faces
    Parts tunnels;                                // for each stretch of a tunnel
    int tunnel[kTunnels] = {};                    // (each one's first)
    Parts top;                                    // paths and the stream; the shadows; grass and flowers
    Parts props, fall;
    Lines edges, outline;                         // neon's; and what is alight while it comes up
    std::vector<int8_t> level;
    std::vector<uint8_t> alight;
};

namespace {
bool same(const Rgb& a, const Rgb& b) { return a.r == b.r && a.g == b.g && a.b == b.b; }
}  // namespace

// What of a face is not in a tunnel: behind a mouth the rock's clefts reach in through its walls here and there,
// where it is flown through all the same (tunnel_at).
void Island::clear_tunnels(const Shape& whole, std::vector<Shape>* out) const {
    out->assign(1, whole);
    std::vector<Shape> next;
    // Out of what is between a ring of corners round m, and from one end to the other along the way it goes.
    auto cut = [&](const Vec3* ring, const Vec3& m, const Vec3& way_on, double from, double to) {
        Vec3 at[kSides + 2], way[kSides + 2];
        for (int k = 0; k < kSides; k++) {
            at[k] = m + (ring[k] - m) * 1.1;             // (as far out as its walls go: bore())
            way[k] = unit(cross(ring[(k + 1) % kSides] - ring[k], way_on));
            if (dot(at[k] - m, way[k]) < 0) way[k] = way[k] * -1.0;
        }
        at[kSides] = m + way_on * to; way[kSides] = way_on;
        at[kSides + 1] = m + way_on * from; way[kSides + 1] = way_on * -1.0;
        next.clear();
        for (const Shape& s : *out) {
            bool beside = false;
            for (int k = 0; k < kSides + 2 && !beside; k++) {
                beside = true;
                for (int i = 0; i < s.n && beside; i++) beside = dot(s.v[i] - at[k], way[k]) >= 0;
            }
            if (beside) { next.push_back(s); continue; }
            const size_t before = next.size();
            Shape rest = s, part;
            for (int k = 0; k < kSides + 2 && rest.n; k++) {
                clip(rest, at[k], way[k], 1, &part);
                if (part.n) next.push_back(part);
                clip(rest, at[k], way[k], -1, &part);
                rest = part;
            }
            if (!rest.n) { next.resize(before); next.push_back(s); }
        }
        out->swap(next);
    };
    for (int w = 0; w < n_; w++) {
        const Tunnel& u = tun_[w];
        for (int e = 0; e < 2; e++) {
            const Vec3 m = u.mouth(e);
            cut(u.wall[e ? u.n - 1 : 0], m, u.out[e], -std::max(0.0, dot(m - (inner_[w][e] + o_), u.out[e])) - 1, 0);
        }
        for (int seg = 0; seg + 1 < u.n; seg++) {        // (it bends)
            const Vec3 on = u.at[seg + 1] - u.at[seg];
            cut(u.wall[seg], u.at[seg], unit(on), 0, norm(on));
        }
    }
}

// The next piece of it. False: all is made.
bool Island::make(Models& m, const SceneState& st) const {
    constexpr int kFaces = 1, kProps = 1, kPatches = 1;   // (for one piece)
    const bool low = m.look == Look::kLowPoly;
    int at = m.step++;
    const int faces = (int)tri_.size();
    std::vector<Shape> left;
    if (at * kFaces < faces) {
        for (int i = at * kFaces; i < std::min(faces, (at + 1) * kFaces); i++) {
            const Tri& f = tri_[(size_t)i];
            m.rock.next();
            if (!m.round) m.outline.next();
            // (a little over its edges: its neighbours may be finer or less so, and the chip would leave pinholes between)
            const double by = 1 + 0.006 / std::max(1.0, std::min({ near_segment(vert_[f.v[0]], vert_[f.v[1]], f.mid), near_segment(vert_[f.v[1]], vert_[f.v[2]], f.mid), near_segment(vert_[f.v[2]], vert_[f.v[0]], f.mid) }));
            auto wide = [&](Shape s) { for (int k = 0; k < s.n; k++) s.v[k] = f.mid + (s.v[k] - f.mid) * by; return s; };
            // (each of its sides once: they go round the same way, so its neighbour has it the other way round)
            auto sides = [&](const Vec3* v, int n) {
                for (int k = 0; k < n && !m.round; k++) {
                    const Vec3 &a = v[k], &b = v[(k + 1) % n];
                    if (a.x < b.x || (a.x == b.x && a.y < b.y)) m.outline.edge(a, b, f.normal, f.normal, Parts::kEdgeM[0]);
                }
            };
            if (low)
                for (int k = f.art; k < f.art + f.arts; k++) {
                    const Facet& p = art_[(size_t)k];
                    Shape whole;
                    whole.n = p.n;
                    std::copy(&art_v_[p.first], &art_v_[p.first] + p.n, whole.v);
                    clear_tunnels(whole, &left);
                    if (left.size() == 1 && left[0].n == p.n) m.rock.shape(wide(whole).v, p.n, f.normal, { p.c, 1, &art_k_[p.first] });
                    else
                        for (const Shape& s : left) {      // (as light as its middle)
                            float k_at[kMostSides], k_mid = 0;
                            for (int c = 0; c < p.n; c++) k_mid += art_k_[p.first + (size_t)c] / (float)p.n;
                            std::fill(k_at, k_at + s.n, k_mid);
                            m.rock.shape(wide(s).v, s.n, f.normal, { p.c, 1, k_at });
                        }
                    sides(&art_v_[p.first], p.n);
                }
            else
                for (int k = 0; k < f.n; k++) {
                    const Piece& p = piece_[(size_t)(f.first + k)];
                    Shape whole;
                    whole.n = p.n;
                    std::copy(&piece_v_[p.first], &piece_v_[p.first] + p.n, whole.v);
                    clear_tunnels(whole, &left);
                    for (const Shape& s : left) m.rock.shape(wide(s).v, s.n, f.normal, { stone(st, f.light, f.mid, -1e9, (float)std::clamp((dot(f.normal, kUp) - 0.5) * 1.6, 0.0, 0.7)) });
                    sides(&piece_v_[p.first], p.n);
                }
        }
        return true;
    }
    at -= (faces + kFaces - 1) / kFaces;
    if (at < n_) {
        const Tunnel& u = tun_[at];
        for (int seg = 0; seg + 1 < u.n; seg++) { const int part = m.tunnels.next(); if (!seg) m.tunnel[at] = part; wall_model(u, seg, st, low, &m.tunnels); }
        return true;
    }
    at -= n_;
    if (!low) {
        if (at) return false;
        if (!m.round) for (const Edge& e : edge_) m.edges.edge(e.a, e.b, tri_[(size_t)e.f[0]].normal, tri_[(size_t)e.f[1]].normal, 1.5);
        return true;
    }
    // What lies on its top, in small pieces that follow it.
    const int path = (int)path_.size(), stream = (int)stream_.size(), patches = path + stream + (int)shadow_.size();
    if (at * kPatches < patches) {
        for (int i = at * kPatches; i < std::min(patches, (at + 1) * kPatches); i++) {
            if (i == 0 || i == path + stream) m.top.next();
            const Patch& p = i < path ? path_[(size_t)i] : i < path + stream ? stream_[(size_t)(i - path)] : shadow_[(size_t)(i - path - stream)];
            const float a = i < path ? 0.9f : i < path + stream ? 0.94f : 0.34f;
            const int n = std::clamp((int)std::ceil(std::max({ norm(p.v[1] - p.v[0]), norm(p.v[2] - p.v[1]), norm(p.v[3] - p.v[2]), norm(p.v[0] - p.v[3]) }) / 1.2), 1, 8);
            Vec3 g[9][9];
            for (int x = 0; x <= n; x++)
                for (int y = 0; y <= n; y++) {
                    Vec3& v = g[x][y];
                    v = lerp(lerp(p.v[0], p.v[1], (double)x / n), lerp(p.v[3], p.v[2], (double)x / n), (double)y / n);
                    double z;
                    if (top_at(v.x, v.y, &z)) v.z = z;
                    v.z -= 0.02;
                }
            for (int x = 0; x < n; x++)
                for (int y = 0; y < n; y++) {
                    const Vec3 q[4] = { g[x][y], g[x + 1][y], g[x + 1][y + 1], g[x][y + 1] };
                    m.top.shape(q, 4, kUp, { p.c, a });
                }
        }
        return true;
    }
    at -= (patches + kPatches - 1) / kPatches;
    if (at-- == 0) {
        while (m.top.next() < 2) {}
        for (const Fleck& f : fleck_) m.top.shape(f.v, 3, unit(cross(f.v[1] - f.v[0], f.v[2] - f.v[0])), { f.c });
        return true;
    }
    const int props = 2 * props_.count();
    if (at * kProps < props) {
        for (int i = 0; i < kProps; i++) props_.model(at * kProps + i, &m.props);
        return true;
    }
    at -= (props + kProps - 1) / kProps;
    if (at) return false;
    fall_model(&m.fall);
    return true;
}

bool Island::modelled(const Pen& pen, const SceneState& st) const {
    if (models_ && (models_->look != st.look || (!st.low_poly() && !(same(models_->pal.ground, st.pal.ground) && same(models_->pal.other, st.pal.other))))) models_.reset();
    if (!models_) {
        models_ = std::make_shared<Models>(o_);
        models_->look = st.look;
        models_->pal = st.pal;
    }
    Models& m = *models_;
    Parts* const parts[] = { &m.rock, &m.tunnels, &m.top, &m.props, &m.fall };
    if (m.round < Parts::kRounds) {
        Making& now = m.making[m.round];
        if (!m.step) for (Parts* p : parts) p->round(m.round);
        if (now.work(rising().waiting() ? 3 : 1, [&] { return make(m, st); })) {
            std::vector<scene3d::ModelRef>& soon = pen.stage()->list.soon;
            for (const Parts* p : parts) p->send(m.round, &soon);
            if (!m.round) for (const Lines* p : { &m.edges, &m.outline }) if (!p->ref()->index.empty()) soon.push_back(p->ref());
            now.sending(soon);
        }
        if (now.ready()) {
            for (Parts* p : parts) p->finest(Parts::to(m.round) - 1);
            std::printf("ar island: models of round %d: triangles of the rock", m.round);
            for (int i = 0; i < Parts::kLevels; i++) std::printf(" %zu", m.rock.ref(i)->index.size() / 3);
            std::printf("\n");
            m.round++;
            m.step = 0;
        }
    }
    return m.round > 0;
}

// The rock is between them (hidden, without what draw_island gathers for it).
bool Island::blocked(const Vec3& eye, const Vec3& p) const {
    const Vec3 d = p - eye;
    for (const Tri& t : tri_) {
        if (dot(eye - t.mid, t.normal) <= 0) continue;
        const double k = meets(eye, d, vert_[t.v[0]], vert_[t.v[1]], vert_[t.v[2]]);
        if (k > 0 && k < 0.99) return true;
    }
    return false;
}

double Island::near_face(const Tri& f, const Vec3& eye) const {
    const Vec3 *v[3] = { &vert_[f.v[0]], &vert_[f.v[1]], &vert_[f.v[2]] };
    const double off = dot(eye - *v[0], f.normal);
    const Vec3 foot = eye - f.normal * off;       // right before it
    bool in = true;
    int side = 0;
    for (int i = 0; i < 3 && in; i++) {
        const int s = dot(cross(*v[(i + 1) % 3] - *v[i], foot - *v[i]), f.normal) > 0 ? 1 : -1;
        in = !side || s == side;
        side = s;
    }
    if (in) return std::fabs(off);
    return std::min({ near_segment(*v[0], *v[1], eye), near_segment(*v[1], *v[2], eye), near_segment(*v[2], *v[0], eye) });
}

// Its water, as paint_fall has it; how far down it is and how fast it runs is what the light on it goes by.
void Island::fall_model(Parts* out) const {
    out->next();
    if (fall_ < 0) return;
    const Vec3 down = fall_foot_ - fall_top_;
    const double len = norm(down), all = len + 4.5, piece = std::max(0.8, all / 28);
    auto at = [&](double s, double side) {
        const double k = std::clamp(s, 0.0, all), away = 0.12 + 0.9 * (1 - std::exp(-k / 3));
        return fall_top_ + down * (k / len) + fall_out_ * away + fall_side_ * (side * (1 - 0.02 * k));
    };
    constexpr int kStrands = 5;
    static const double kEdge[kStrands + 1] = { -1, -0.62, -0.18, 0.22, 0.66, 1 };
    static const float kFoamy[kStrands] = { 0.72f, 0.30f, 0.55f, 0.22f, 0.66f };
    for (int h = 0; h < kStrands; h++)
        for (double s = 0; s < all - 0.01; s += piece) {
            const double s1 = std::min(all, s + piece);
            auto fray = [&](int e, double x) { return e == 0 || e == kStrands ? kEdge[e] * (1 + 0.10 * std::sin(x * 1.7 + e)) : kEdge[e]; };
            const Vec3 q[4] = { at(s, fray(h, s)), at(s, fray(h + 1, s)), at(s1, fray(h + 1, s1)), at(s1, fray(h, s1)) };
            const float k0 = (float)(s * 0.9 / 0.95), k1 = (float)(s1 * 0.9 / 0.95), k[4] = { k0, k0, k1, k1 };
            const float run[2] = { 5.0f + 0.5f * (float)(h * 2 % 5), 4.2f * (float)h }, uv[4][2] = { { run[0], run[1] }, { run[0], run[1] }, { run[0], run[1] }, { run[0], run[1] } };
            out->shape(q, 4, fall_out_, { mix(lowpoly::kWater, lowpoly::kFoam, kFoamy[h]), (float)std::clamp((all - (s + s1) / 2) / 5.0, 0.0, 1.0), k, uv });
        }
}

// From outside, or from in a tunnel (in): then nothing but that one is in the way of the picture.
void Island::draw_models(double t, const Pen& bare, const Pen& pen, const SceneState& st, int in) const {
    Stage& stage = *pen.stage();
    Models& m = *models_;
    scene3d::List& l = stage.list;
    const Vec3 eye = pen.eye();
    const bool low = st.low_poly(), wave = pen.front() != nullptr;
    stage.look(pen, t);
    if (low) l.fog = { { lowpoly::kHaze.r, lowpoly::kHaze.g, lowpoly::kHaze.b }, 45, 230, 0.42f };
    const double since = t - hit_t_;
    if (since >= 0 && since <= 0.8) {
        put3(l.spot.at, hit_p_ - eye);
        put3(l.spot.c, kWarn);
        l.spot.k = (float)(1 - since / 0.8);
        l.spot.most = 0.85f;
        l.spot.full = 1.4f;
        l.spot.span = 9;
    }
    const Pen solid = pen.onto(&stage.solid);
    const int least = wave ? 1 : 0;                  // (its foremost edge goes over the rock in smaller steps)
    scene3d::Draw d;
    d.fog = low;

    // The tunnels' walls.
    m.level.assign((size_t)m.tunnels.parts(), in < 0 ? Parts::kNot : Parts::kHidden);
    for (int i = 0; i < n_; i++) {
        if (in >= 0 && i != in) continue;
        const Tunnel& u = tun_[i];
        // (from outside: only through a mouth that is turned to here)
        if (in < 0 && dot(eye - u.mouth(0), u.out[0]) <= 0 && dot(eye - u.mouth(1), u.out[1]) <= 0) continue;
        for (int seg = 0; seg + 1 < u.n; seg++) {
            const Vec3 mid = (u.at[seg] + u.at[seg + 1]) * 0.5;
            const double r = norm(u.at[seg + 1] - mid) + u.r * 1.25;
            if (pen.misses(mid, r)) continue;
            m.level[(size_t)(m.tunnel[i] + seg)] = (int8_t)std::max(least, Parts::level(norm(mid - eye) - (in < 0 ? r : 0.6)));
        }
    }
    d.alpha = st.covers(low ? 0.92f : 0.8f);
    d.fog = false;
    m.tunnels.draw(&l, eye, m.level.data(), d);
    d.fog = low;
    if (in >= 0) {
        for (int e = 0; e < 2; e++) frame(t, solid, st, in, e, 1);
        for (int k = 1; k + 1 < tun_[in].n; k++) rings(t, solid, st, in, k, nullptr);
        return;
    }

    // The rock.
    m.level.assign(tri_.size(), Parts::kNot);
    for (size_t i = 0; i < tri_.size(); i++) {
        const Tri& f = tri_[i];
        if (dot(eye - f.mid, f.normal) <= 0) continue;
        double r2 = 0;
        for (uint16_t v : f.v) r2 = std::max(r2, dot(vert_[v] - f.mid, vert_[v] - f.mid));
        const double r = std::sqrt(r2);
        if (pen.misses(f.mid, r + (wave ? 4 : 0))) continue;
        m.level[i] = (int8_t)std::max(least, Parts::level(near_face(f, eye)));
    }
    d.alpha = st.covers(low ? 0.94f : 0.86f);
    m.rock.draw(&l, eye, m.level.data(), d);
    if (wave) {
        scene3d::Draw o;
        put3(o.rim.c, st.pal.next);
        o.rim.a = 0.9f;
        o.rim.width_m = 0;
        o.rim.min_px = o.rim.max_px = 0.9f * pen.scale();
        o.inner = o.rim;
        o.front_only = o.hard = true;
        o.bias = 0.005f;
        // (only where the front is)
        const Front& f = *pen.front();
        m.alight.assign(tri_.size(), 0);
        for (size_t i = 0; i < tri_.size(); i++) {
            if (m.level[i] < 0) continue;
            double lo = 1e18, hi = -1e18;
            for (uint16_t v : tri_[i].v) { const double x = f.passed(vert_[v]); lo = std::min(lo, x); hi = std::max(hi, x); }
            m.alight[i] = hi > 0 && lo < 1.6 * f.soft;
        }
        m.outline.draw(&l, eye, o, m.alight.data());
    }
    if (!low) {
        scene3d::Draw o;
        put3(o.rim.c, st.pal.after);
        put3(o.inner.c, mix(st.pal.other, st.pal.after, 0.4f));
        o.rim.a = 0.6f; o.rim.width_m = 0.07f; o.rim.min_px = 1.5f; o.rim.max_px = 6;
        o.inner.a = 0.16f; o.inner.width_m = 0.035f; o.inner.min_px = 1; o.inner.max_px = 3; o.inner.farthest = 50;
        o.bias = 0.008f;
        m.edges.draw(&l, eye, o);
    } else {
        // What lies and stands on it, and the water down its side.
        int8_t lies[3] = { 0, Parts::kHidden, Parts::kHidden };
        if (-eye.z > Island::top() - 0.12 * high_) {
            d.pass = scene3d::Draw::kOn;
            d.bias = 0.012f;
            d.alpha = st.cover;
            m.top.draw(&l, eye, lies, d);
            std::swap(lies[0], lies[1]);
            d.fog = false;
            d.alpha = 1;
            m.top.draw(&l, eye, lies, d);
            std::swap(lies[1], lies[2]);
            d.pass = scene3d::Draw::kFading;
            d.bias = 0;
            d.both_sides = true;
            d.alpha = st.covers(0.94f);
            d.gone_from = 40;
            d.gone_by = 60;
            m.top.draw(&l, eye, lies, d);
        }
        props_.draw(m.props, pen, st.covers(0.95f), &l);
        if (fall_ >= 0 && dot(eye - fall_top_, fall_out_) > -2) {
            scene3d::Draw w;
            const int8_t at = 0;
            w.pass = scene3d::Draw::kFading;
            w.both_sides = w.flows = true;
            w.alpha = st.covers(0.88f);
            m.fall.draw(&l, eye, &at, w);
        }
        paint_smoke(t, pen.onto(&stage.clear));
    }

    // The mouths, and the light round them.
    cone_.clear();
    cones_.clear();                                  // (nothing is left out by hand: the depth does that)
    for (int i = 0; i < n_; i++)
        for (int e = 0; e < 2; e++) {
            const Tunnel& u = tun_[i];
            const Vec3 c = u.mouth(e);
            if (pen.misses(c, u.r + kCollarM + 5)) continue;
            for (int k = 0; k < kSides; k++) collar(t, solid, st, i, e, k);
            if (dot(eye - c, u.out[e]) <= 0) continue;
            if (!low) {
                const bool lit = run_ < 0 && i == lit_ && e == lit_end_;
                const Rgb face = stone(st, 0.42 + 0.3 * dot(u.out[e], kUp) + (lit ? 0.1 : 0), c, t);
                const Paint paint{ solid, lit ? mix(face, st.pal.next, 0.3f) : face, 0.88f };
                const Vec3* ring = u.wall[e ? u.n - 1 : 0];
                for (int k = 0; k < kSides; k++) {
                    const int o = (k + 1) % kSides;
                    const Vec3 q[4] = { ring[k], ring[o], u.rim[e][o], u.rim[e][k] };
                    paint.shape(q, 4);
                }
            }
            frame(t, solid, st, i, e, 1);
            if (i != lit_ && i != run_) continue;
            for (int k = 1; k + 1 < u.n; k++) if (e == 0 || dot(eye - u.mouth(0), u.out[0]) <= 0) rings(t, solid, st, i, k, nullptr);
        }
    if (run_ >= 0 || lit_ < 0) return;
    // (over all of it, as it is there to be found)
    const Vec3 c = tun_[lit_].mouth(lit_end_);
    const bool hides = dot(eye - c, tun_[lit_].out[lit_end_]) <= 0 || blocked(eye, c);
    const Pen over = rising().pen(bare, t, st);
    if (hides) frame(t, over, st, lit_, lit_end_, 0.4f);
    pointer(t, over, st, hides ? 0.45f : 1);
}

}  // namespace ar
