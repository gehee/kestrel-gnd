// "dive_tower", "trick_box" and "loop_gate": Freestyle Playground's three stations. Each finds its
// own place, watches what the quad does to it and draws itself as that game has always done it (the
// same draws of the dice, in the same order); the script says which of them are up, what each is
// worth, and what a station scored soon after another one is multiplied by.
//
//   dive_tower   three rings lying flat, one over the other, dived through from the top, and a floor
//                to level out above
//   trick_box    a cube in the air that asks for a move and shows it flown; it says which tricks were
//                turned with the quad in it
//   loop_gate    a ring flown through, looped over the top of and flown through again
//
// The stations of one game know of each other: the box and the gate are put clear of the ones that
// are up, round the first of them (the tower goes ahead of the quad, wherever they are), and they are
// drawn together - the last made first, and the tower over the rest.
// None of them knows of trees, wires or people, and none is anywhere the quad would have to fly low:
// the heights, the floor and the edges are the field's (ar/field), and no option reaches them.
#include <algorithm>
#include <cstdio>

#include "armod/kinds.hpp"
#include "lua.h"
#include "lualib.h"
#include "motion/trick_moves.hpp"

namespace armod {

using ar::Field;
using ar::Hoop;
using ar::kDeg;
using ar::kPi;
using ar::kWarn;
using ar::dot;
using ar::mix;
using ar::norm;
using ar::Pen;
using ar::Rgb;
using ar::Scene;
using ar::SceneState;
using ar::Vec3;

namespace {

constexpr int kMostStations = ScriptGame::kMostThings;
constexpr double kLookS = 2.0;                   // no room: looked for again after so long (ar::Game's)
constexpr double kMarginM = ar::Game::kMarginM;  // a pass's, past the ring
const Vec3 kUp{ 0, 0, -1 }, kDown{ 0, 0, 1 };

void push_place(lua_State* L, const Vec3& ned) { lua_pushvector(L, (float)ned.y, (float)ned.x, (float)-ned.z); }

// A few words over a place, as long as it is in the picture and not too near: gone at gone_m.
void put_label(const Pen& pen, Scene* out, const Vec3& over, const char* text, const Rgb& c, double gone_m) {
    double u, v, d;
    if (out->labels >= Scene::kLabels || !text[0] || !pen.point(over, &u, &v, &d) || !pen.lens().inside(u, v) || d < gone_m) return;
    ar::Label& l = out->label[out->labels++];
    l.x = (float)u;
    l.y = (float)(v - 22 * pen.scale());
    l.alpha = (float)std::clamp((d - gone_m) / 6, 0.0, 1.0) * (float)std::clamp((160 - d) / 40, 0.0, 1.0);
    l.colour = c;
    std::snprintf(l.text, sizeof(l.text), "%s", text);
}

// An option that is a few words ({ label = "DIVE" }).
std::string kind_text(lua_State* L, int opts, const char* key, const char* def, size_t most, const char* what) {
    lua_getfield(L, opts, key);
    if (lua_isnil(L, -1)) { lua_pop(L, 1); return def; }
    if (lua_type(L, -1) != LUA_TSTRING) kind_error(L, std::string(what) + ": \"" + key + "\" must be text");
    const std::string s = lua_tostring(L, -1);
    lua_pop(L, 1);
    if (s.size() > most) kind_error(L, std::string(what) + ": \"" + key + "\" must be " + std::to_string(most) + " characters at the most");
    return s;
}

// ---- what the three have in common

class Station;

// The stations of one game, in the order they were made.
struct Yard {
    std::vector<std::weak_ptr<Station>> made;
    void add(const std::shared_ptr<Station>& s) {
        made.erase(std::remove_if(made.begin(), made.end(), [](const std::weak_ptr<Station>& w) { return w.expired(); }), made.end());
        made.push_back(s);
    }
    int all(const Station** out) const {
        int n = 0;
        for (const std::weak_ptr<Station>& w : made)
            if (const std::shared_ptr<Station> s = w.lock())
                if (n < kMostStations) out[n++] = s.get();
        return n;
    }
    static std::shared_ptr<Yard> of(KindHost& h) {
        std::shared_ptr<void>& k = h.keep("playground.yard");
        if (!k) k = std::make_shared<Yard>();
        return std::static_pointer_cast<Yard>(k);
    }
};

class Station : public Kind {
public:
    Station(KindHost& h, lua_State* L, double apart_m, double home_m) : yard_(Yard::of(h)), L_(L), apart_m_(apart_m), home_m_(home_m) {}

    virtual bool placed() const = 0;
    virtual Vec3 where() const = 0;      // its middle (the tower's: of its top ring)
    virtual void paint(const KindHost& h, double t, const Pen& pen, const SceneState& st) const = 0;
    virtual void label(const Pen& pen, const SceneState& st, Scene* out) const = 0;

    // One that stands over the rest (the tower): drawn after them, and named after them.
    virtual bool over() const { return false; }

    // Drawn together, where the first made of them is in the world's order: the last made first, and
    // what stands over the rest after that.
    void draw(const KindHost& h, double t, const Pen& pen, const SceneState& st) const final {
        const Station* all[kMostStations];
        const int n = yard_->all(all);
        if (!n || all[0] != this) return;
        // (one draws them all, so the most a picture may have is looked at here too)
        const int before = pen.mesh()->vertices();
        const auto room = [&] { return pen.mesh()->vertices() - before <= kMostDrawn; };
        for (int i = n - 1; i >= 0; i--) if (!all[i]->over() && room()) all[i]->paint(h, t, pen, st);
        for (int i = n - 1; i >= 0; i--) if (all[i]->over() && room()) all[i]->paint(h, t, pen, st);
    }
    // And their words, in the order they were made.
    void labels(const KindHost&, double, const Pen& pen, const SceneState& st, Scene* out) const final {
        const Station* all[kMostStations];
        const int n = yard_->all(all);
        if (!n || all[0] != this) return;
        for (int i = 0; i < n; i++) if (!all[i]->over()) all[i]->label(pen, st, out);
        for (int i = 0; i < n; i++) if (all[i]->over()) all[i]->label(pen, st, out);
    }
    int targets(Vec3* out, int max) const final {
        if (!placed() || max < 1) return 0;
        out[0] = where();   // (the tower's rings are one over the other: one on a map)
        return 1;
    }
    bool near(const Vec3& c, double m) const final {
        const Vec3 at = where();
        return placed() && std::hypot(c.x - at.x, c.y - at.y) < m;
    }

protected:
    // Somewhere with that much room to each side, clear of the take-off and of the stations that are up
    // already: round the first of them, so that it is all in one part of the sky; near home rather than far out.
    bool find(KindHost& h, const Step& s, const Field& f, double room, Vec3* at) const {
        const Station* all[kMostStations];
        const int made = yard_->all(all);
        Vec3 taken[kMostStations];
        int n = 0;
        for (int i = 0; i < made; i++)
            if (all[i] != this && all[i]->placed()) taken[n++] = all[i]->where();
        ar::Rng& rng = h.rng();
        double best = -1e9;
        auto take = [&](const Vec3& c, double q) {
            for (int i = 0; i < n; i++) if (std::hypot(c.x - taken[i].x, c.y - taken[i].y) < apart_m_) return;
            if (q > best) { best = q; *at = c; }
        };
        if (f.bounded()) {
            Vec3 spot[60];
            const int m = f.play.spots(rng, room + ar::Area::kFenceM, f.home, home_m_, spot, 60);
            for (int i = 0; i < m; i++) take(spot[i], h.worth(s, f, spot[i], 25, 70, Vec3{ 1e9, 1e9, 0 }));
            return best > -1e8;
        }
        const Vec3 from = n ? taken[0] : s.b;
        for (int i = 0; i < 60; i++) {
            const Vec3 c = from + along(rng.in(-kPi, kPi)) * rng.in(apart_m_ + 2, 55);
            if (!f.inside(c, room) || f.out(c) < home_m_) continue;
            double lo, hi;
            take(c, (f.flown.at(c, &lo, &hi) ? 2 : 0) - f.out(c) / 40 + rng.unit());
        }
        return best > -1e8;
    }
    // thing.key, where all three have it.
    bool get_common(lua_State* L, const std::string& k) {
        if (k == "placed") lua_pushboolean(L, placed());
        else if (k == "pos") { if (placed()) push_place(L, where()); else lua_pushnil(L); }
        else return false;
        return true;
    }

    const std::shared_ptr<Yard> yard_;
    lua_State* const L_;                 // the script's, as it was when the thing was added: what an event tells goes on it
    const double apart_m_, home_m_;
};

// ---- the dive tower

class Tower : public Station {
public:
    static constexpr int kRings = 3;
    static constexpr double kRadiusM = 3.0;
    static constexpr double kTopM = 20, kMidM = 14, kLowM = 8, kFloorM = 3;
    static constexpr double kFootM = 6;          // the floor's ring: the widest of it

    // What is kept of it from one flight to the next.
    struct Kept {
        Vec3 last_at{ 1e9, 1e9, 0 };             // where it stood last: not there again, in a play area
        bool narrow = false;                     // the play area is too narrow for it anywhere
    };

    Tower(KindHost& h, lua_State* L, double near_m, double far_m, double home_m, double within_s, bool lead, std::string label)
        : Station(h, L, 0, home_m), near_m_(near_m), far_m_(far_m), within_s_(within_s), lead_(lead), label_(std::move(label)) {
        std::shared_ptr<void>& k = h.keep("dive_tower");
        if (!k) k = std::make_shared<Kept>();
        kept_ = std::static_pointer_cast<Kept>(k);
    }

    const char* name() const override { return "dive_tower"; }
    const char* keys() const override {
        return "placed, pos, top, floor, rings, through, pulling, pull_out, no_room, narrow, low_ceiling, width, clear_of_home, up, gone, kind, remove()";
    }
    bool placed() const override { return up_; }
    Vec3 where() const override { return ring_[0].c; }
    bool over() const override { return true; }

    void sense(KindHost& h, int slot, const Step& s, const Field& f) override {
        if (!up_) {
            if (!f.far(s.b) && s.t >= h.look_t() && !put(h, s, f) && f.bounded()) h.look_t() = s.t + kLookS;
            return;
        }
        const double sink = s.v.z;   // m/s, down
        if (pulling_) {   // through the last: the dive counts once it is level again above the floor
            if (s.height < kFloorM + rise_) {
                pulling_ = false;
                h.note("dive_low: under the floor before it was level");
                h.raise("dive_low", slot, 0);
            } else if (sink < 1) {
                pulling_ = false;
                h.note("dive: level again above the floor");
                lua_pushnumber(L_, speed_);
                lua_pushnumber(L_, off_);
                h.raise("dive", slot, 2);
            }
        } else {
            if (next_ && s.t - t0_ > within_s_) next_ = 0;
            double at = 0, off = 0;
            const Vec3& c = ring_[next_].c;
            const bool in = ar::through(c, kDown, kRadiusM + kMarginM, s.a, s.b, &at, &off);
            if (s.a.z < c.z && s.b.z >= c.z) {   // down past its height
                const double tc = s.t0 + (s.t - s.t0) * at;
                if (!in) {
                    const bool begun = next_ > 0;
                    next_ = 0;
                    if (begun) {
                        h.note("dive_missed: down past a ring, not through it");
                        h.raise("dive_missed", slot, 0);
                    }
                } else {
                    h.passed(tc);
                    if (!next_) { t0_ = tc; off_ = 0; }
                    off_ += off / (kRadiusM + kMarginM) / kRings;
                    const int ring = ++next_;
                    if (next_ == kRings) {
                        // (how fast: from the top ring to the lowest, metres a second)
                        speed_ = (ring_[kRings - 1].c.z - ring_[0].c.z) / std::max(0.1, tc - t0_);
                        next_ = 0;
                        pulling_ = true;
                    }
                    h.note("dive_ring " + std::to_string(ring));
                    lua_pushinteger(L_, ring);
                    h.raise("dive_ring", slot, 1);
                }
            }
        }
        // Falling so fast that levelling out (half a second to start, then 1.5 g) ends under the floor.
        if ((next_ || pulling_) && sink > 4 && s.height - sink * 0.5 - sink * sink / (2 * 1.5 * 9.81) < kFloorM + rise_) pull_t_ = s.t;
    }

    void paint(const KindHost&, double t, const Pen& pen, const SceneState& st) const override {
        if (!up_) return;
        const Vec3 foot{ ring_[0].c.x, ring_[0].c.y, -kFloorM - rise_ };
        // The floor: amber rings lying at its height. The way down: a thin line.
        const Hoop floor{ foot, { 1, 0, 0 }, { 0, 1, 0 }, kFootM };
        const bool now = t - pull_t_ < 0.5;
        for (int i = 1; i <= 3; i++) {
            if (st.day) pen.ring(floor, i / 3.0, 32, 0.2, 2.5f, 14, st.pal.ground, 0.4f, Pen::kOver);
            pen.ring(floor, i / 3.0, 32, now ? 0.2 : 0.1, now ? 2.6f : 1.8f, 9, kWarn, now ? 1.0f : 0.8f, Pen::kOver);
        }
        const Vec3 l[4] = { ring_[0].c, ring_[1].c, ring_[2].c, foot };
        pen.line(l, 4, false, 0.1, 1.2f, 5, st.pal.after, 0.5f, Pen::kAdd);
        const bool below = pen.eye().z > ring_[1].c.z;   // the farthest first
        for (int j = 0; j < kRings; j++) {
            const int i = below ? j : kRings - 1 - j, rank = i - next_;
            const bool goal = rank == 0 && !pulling_;
            const Rgb c = goal ? st.pal.next : rank == 1 ? st.pal.after : st.pal.other;
            ar::draw_hoop(pen, ring_[i], c, goal ? 1 : 0.6f, goal ? 0.4f : 0.12f, 0, goal, t, st);
        }
        if (!pulling_ && (lead_ || next_)) point_to(pen, ring_[next_].c, st.pal.next, st);
    }

    void label(const Pen& pen, const SceneState& st, Scene* out) const override {
        if (up_) put_label(pen, out, ring_[0].c + kUp * 2.0, label_.c_str(), st.pal.text, 14);
    }

    bool get(KindHost& h, lua_State* L, const char* key) override {
        const std::string k = key;
        if (get_common(L, k)) return true;
        if (k == "top") { if (up_) lua_pushnumber(L, -ring_[0].c.z); else lua_pushnil(L); }
        else if (k == "floor") lua_pushnumber(L, kFloorM);
        else if (k == "rings") lua_pushinteger(L, kRings);
        else if (k == "through") lua_pushinteger(L, next_);
        else if (k == "pulling") lua_pushboolean(L, pulling_);
        else if (k == "pull_out") lua_pushboolean(L, h.now() - pull_t_ < 0.5);
        else if (k == "no_room") lua_pushboolean(L, h.none());
        else if (k == "narrow") lua_pushboolean(L, kept_->narrow);
        else if (k == "low_ceiling") lua_pushboolean(L, low_field_);
        else if (k == "width") lua_pushnumber(L, 2 * (kFootM + ar::Area::kFenceM));
        else if (k == "clear_of_home") lua_pushnumber(L, home_m_);
        else return false;
        return true;
    }

private:
    bool put(KindHost& h, const Step& s, const Field& f) {
        ar::Rng& rng = h.rng();
        const double k = std::min(1.0, f.top() / kTopM);
        low_field_ = kLowM * k < kFloorM + 3;
        if (low_field_) return false;
        const double ahead = h.heading_of(s);
        double best = -1e9, lo, hi;
        Vec3 at;
        if (f.bounded()) {
            Vec3 spot[60];
            const int n = f.play.spots(rng, kFootM + ar::Area::kFenceM, f.home, home_m_, spot, 60);
            h.no_room(!n);
            kept_->narrow = f.play.widest() < kFootM + ar::Area::kFenceM;
            for (int i = 0; i < n; i++) {
                const double q = h.worth(s, f, spot[i], near_m_, far_m_, kept_->last_at);
                if (q > best) { best = q; at = spot[i]; }
            }
        }
        for (int i = 0; i < 60 && !f.bounded(); i++) {
            const double off = rng.in(-1, 1) * (i < 30 ? 60 * kDeg : kPi);
            const Vec3 c = s.b + along(ahead + off) * rng.in(near_m_, far_m_);
            if (!f.inside(c, 10) || f.out(c) < home_m_) continue;
            const double q = (f.flown.at(c, &lo, &hi) ? 3 : 0) - std::fabs(off) + rng.unit();
            if (q > best) { best = q; at = c; }
        }
        if (best < -1e8) return false;
        // (over ground higher than the take-off all of it is as much higher, as far as there is room)
        rise_ = std::max(0.0, std::min(f.rise(at), f.top() - kTopM * k));
        const double hgt[kRings] = { kTopM * k + rise_, kMidM * k + rise_, kLowM * k + rise_ };
        for (int i = 0; i < kRings; i++) ring_[i] = { { at.x, at.y, -hgt[i] }, { 1, 0, 0 }, { 0, 1, 0 }, kRadiusM };
        kept_->last_at = at;
        next_ = 0;
        pulling_ = false;
        up_ = true;
        h.note("the dive tower put up");
        return true;
    }

    const double near_m_, far_m_, within_s_;
    const bool lead_;                            // pointed at whenever it is out of the picture, not only in a dive
    const std::string label_;
    std::shared_ptr<Kept> kept_;
    bool up_ = false, low_field_ = false, pulling_ = false;
    Hoop ring_[kRings];
    int next_ = 0;
    double t0_ = 0, off_ = 0, pull_t_ = -1e9;
    double rise_ = 0;                            // how much higher than the take-off the ground under it is
    double speed_ = 0;                           // this dive's, once it is through the last ring
};

// ---- the trick box

class Box : public Station {
public:
    static constexpr double kRefM = 12.0;        // the side the move shown is sized for
    static constexpr double kLeastM = 8.0;       // under a low ceiling it is smaller, down to this
    static constexpr double kSlackM = 2.0;       // out of it by this much is still in it
    static constexpr double kLateS = 1.0;        // a trick is read a moment after it ends
    static constexpr double kDeepM = 8.0;        // moves that end lower are asked for with the box's foot this high
    static constexpr double kShowM = 3.0;        // the move shown in the box: no farther from its middle
    static constexpr int kShowHz = 30;
    static constexpr double kShowRestS = 0.9;    // between one showing and the next

    Box(KindHost& h, lua_State* L, double side_m, double mid_m, double apart_m, double home_m, int level)
        : Station(h, L, apart_m, home_m), side_m_(side_m), mid_m_(mid_m), level_(level), side_(side_m) {}

    const char* name() const override { return "trick_box"; }
    const char* keys() const override { return "placed, pos, side, inside, asked, level, ask(), up, gone, kind, remove()"; }
    bool placed() const override { return up_; }
    Vec3 where() const override { return box_; }
    // (asked at a landing: the flight is over, and the quad is not in it any more)
    bool stays() const override { in_ = false; return true; }

    void sense(KindHost& h, int, const Step& s, const Field& f) override {
        if (f.far(s.b)) return;
        if (f.angle_mode != angle_) {
            angle_ = f.angle_mode;
            if (up_) ask(h);
        }
        if (!up_ && s.t >= place_t_) {
            place_t_ = s.t + kLookS;
            place(h, s, f);
        }
        if (up_) {
            const Vec3 d = s.b - box_;
            const double half = side_ / 2 + kSlackM;
            in_ = std::fabs(d.x) <= half && std::fabs(d.y) <= half && std::fabs(d.z) <= half;
            if (in_) in_t_ = s.t;
        }
    }

    // Any trick turned with the quad in it; an orbit is none of the box's.
    void trick(KindHost& h, int slot, double t, const motion::Trick& tr) override {
        if (!up_ || tr.kind == motion::TrickKind::kOrbit) return;
        if (t - in_t_ > std::max(0.0, tr.secs) + kLateS) return;   // not in the box while it turned
        const bool right = asked_ >= 0 && motion::trick_move_index(tr.kind, tr.dir) == asked_;
        lit_t_ = t;
        h.passed(t);
        char name[32];
        motion::trick_name(tr.kind, tr.turns, tr.dir, name, sizeof(name));
        h.note(std::string("box_trick: ") + name + (right ? ", the one asked for" : ""));
        lua_pushstring(L_, name);
        lua_pushinteger(L_, tr.points);
        lua_pushboolean(L_, right);
        h.raise("box_trick", slot, 3);
    }

    void paint(const KindHost&, double t, const Pen& pen, const SceneState& st) const override {
        if (!up_) return;
        const double h = side_ / 2;
        const float lit = (float)std::max(0.0, 1 - (t - lit_t_) / 0.6);
        const Rgb c = in_ ? st.pal.next : st.pal.after;
        auto corner = [&](int i) { return box_ + Vec3{ i & 1 ? h : -h, i & 2 ? h : -h, i & 4 ? h : -h }; };
        // Its edges faint, its corners bright: three short strokes at each.
        for (int i = 0; i < 8; i++)
            for (int b = 1; b < 8; b <<= 1) {
                const Vec3 from = corner(i), to = corner(i ^ b);
                if (!(i & b)) {
                    Vec3 e[5];
                    for (int j = 0; j < 5; j++) e[j] = from + (to - from) * (j / 4.0);
                    pen.line(e, 5, false, 0.05, 1.2f, 5, c, 0.3f + 0.5f * lit, Pen::kAdd);
                }
                const Vec3 s[2] = { from, from + (to - from) * 0.16 };
                if (st.day) pen.line(s, 2, false, 0.2, 3.0f, 14, st.pal.ground, 0.55f, Pen::kOver);
                pen.line(s, 2, false, 0.1, 2.0f, 9, mix(c, st.pal.text, lit), 0.95f, Pen::kAdd);
            }
        // The move asked for, flown in its middle by a quad of light; not in the way once the real one is near.
        const double d = norm(box_ - pen.eye());
        const float a = (float)std::clamp((d - side_ * 0.6) / 6, 0.0, 1.0);
        if (!show_.empty() && a > 0) {
            const int n = (int)show_.size();
            const double period = (double)n / kShowHz + kShowRestS;
            double at = std::fmod(t, period);
            if (at < 0) at += period;
            const int now = std::min(n - 1, (int)(at * kShowHz));
            const Vec3 right = along(yaw_ + kPi / 2), ahead = along(yaw_);
            auto world = [&](const float* v, double scale) { return (right * (double)v[0] + kUp * (double)v[1] + ahead * (double)v[2]) * scale; };
            const motion::MovePose& m = show_[now];
            const Vec3 at_w = box_ + world(m.p, show_scale_);
            const float bx[3] = { m.R[0], m.R[3], m.R[6] }, bz[3] = { m.R[2], m.R[5], m.R[8] };
            const double arm = side_ * 0.1;
            const Vec3 x = world(bx, 1), z = world(bz, 1);
            const Rgb core = mix(st.pal.next, st.pal.text, 0.4f);
            for (int pass = st.day ? 0 : 1; pass < 2; pass++) {
                auto line = [&](const Vec3* p, int np, bool closed, double w) {
                    if (pass == 0) pen.line(p, np, closed, w * 2, 2.6f, 12, st.pal.ground, 0.55f * a, Pen::kOver);
                    else pen.line(p, np, closed, w, 1.6f, 7, core, a, Pen::kAdd);
                };
                for (int s = -1; s <= 1; s += 2) {
                    const Vec3 tip[2] = { at_w + (z + x * (double)s) * arm, at_w - (z + x * (double)s) * arm };
                    line(tip, 2, false, 0.07);
                    for (const Vec3& hub : tip) {
                        Vec3 rotor[8];
                        for (int i = 0; i < 8; i++) rotor[i] = hub + (z * std::cos(i * kPi / 4) + x * std::sin(i * kPi / 4)) * (arm * 0.55);
                        line(rotor, 8, true, 0.05);
                    }
                }
                const Vec3 nose[2] = { at_w, at_w + z * (arm * 1.1) };   // which end is the front
                line(nose, 2, false, 0.09);
            }
            // Where it has just been.
            constexpr int kTrail = 14;
            Vec3 trail[kTrail];
            float k[kTrail];
            int nt = 0;
            for (; nt < kTrail && now - nt >= 0; nt++) {
                trail[nt] = box_ + world(show_[now - nt].p, show_scale_);
                k[nt] = 0.7f * (1 - (float)nt / kTrail);
            }
            pen.line(trail, nt, false, 0.06, 1.4f, 6, st.pal.next, a, Pen::kAdd, k);
        }
    }

    void label(const Pen& pen, const SceneState& st, Scene* out) const override {
        if (up_) put_label(pen, out, box_ + kUp * (side_ / 2 + 1.5), asked_name_, in_ ? st.pal.next : st.pal.text, side_);
    }

    bool get(KindHost&, lua_State* L, const char* key) override {
        const std::string k = key;
        if (get_common(L, k)) return true;
        if (k == "side") lua_pushnumber(L, side_);
        else if (k == "inside") lua_pushboolean(L, in_);
        else if (k == "asked") { if (up_ && asked_ >= 0) lua_pushstring(L, asked_name_); else lua_pushnil(L); }
        else if (k == "level") lua_pushinteger(L, level_);
        else if (k == "ask") lua_pushcfunction(L, l_ask, "ask");
        else return false;
        return true;
    }
    bool set(KindHost&, lua_State* L, const char* key, int value) override {
        if (std::string(key) != "level") return false;
        const double v = luaL_checknumber(L, value);
        if (!(v == 0 || v == 1 || v == 2)) kind_error(L, "trick_box.level must be 0 (easy moves), 1 or 2 (any move)");
        level_ = (int)v;
        return true;
    }

private:
    // box:ask(): another move.
    static int l_ask(lua_State* L) {
        KindHost* h = nullptr;
        Kind* k = kind_arg(L, &h);
        if (k && std::string(k->name()) != "trick_box") kind_error(L, "this is for a trick box (write box:ask(), with a colon)");
        if (Box* b = static_cast<Box*>(k)) {
            h->charge(30);
            if (b->up_) b->ask(*h);
        }
        return 0;
    }

    void place(KindHost& h, const Step& s, const Field& f) {
        Vec3 at;
        // (room for its corners, which are farther from its middle than its sides)
        if (!find(h, s, f, side_m_ * 0.7072, &at)) return;
        const double room = f.top() - f.rise(at) - f.low;
        if (room < kLeastM) return;
        side_ = std::min(side_m_, room);
        const double hgt = f.height(mid_m_, side_ / 2, at);
        box_ = { at.x, at.y, -hgt };
        foot_ = hgt - side_ / 2 - f.rise(at);
        // Seen from the take-off the move shown flies across, not at the pilot.
        yaw_ = std::atan2(at.y - f.home.y, at.x - f.home.x) + kPi / 2;
        up_ = true;
        asked_ = -1;
        h.note("the trick box put up");
        ask(h);
    }

    // Another move: no harder than its level, never the one before, none that cannot be flown here.
    void ask(KindHost& h) {
        const std::vector<motion::TrickMove>& all = motion::trick_moves();
        ar::Rng& rng = h.rng();
        int pick = -1, seen = 0;
        for (int pass = 0; pass < 2 && pick < 0; pass++)
            for (int i = 0; i < (int)all.size(); i++) {
                const motion::TrickKind k = all[i].kind;
                if (k == motion::TrickKind::kOrbit) continue;
                if (angle_ && k != motion::TrickKind::kYawSpin) continue;   // levelled, it does not turn over
                if (foot_ < kDeepM && (k == motion::TrickKind::kSplitS || k == motion::TrickKind::kPowerLoop || k == motion::TrickKind::kHalfMatty)) continue;
                if (pass == 0 && (i == asked_ || motion::trick_move_level(all[i]) > level_)) continue;
                if (rng.next() % ++seen == 0) pick = i;
            }
        asked_ = pick;
        asked_name_[0] = 0;
        show_.clear();
        if (pick < 0) return;
        motion::trick_move_name(all[pick], asked_name_, sizeof(asked_name_));
        show_ = motion::fly_move(all[pick], kShowHz);
        double far = 0.1;
        for (const motion::MovePose& p : show_) far = std::max(far, (double)std::max(std::fabs(p.p[0]), std::max(std::fabs(p.p[1]), std::fabs(p.p[2]))));
        show_scale_ = std::min(1.0, kShowM * side_ / kRefM / far);
    }

    const double side_m_, mid_m_;
    int level_;                                  // how hard a move it may ask for: 0 beginner, 1, 2 any
    bool up_ = false, angle_ = false;
    mutable bool in_ = false;
    Vec3 box_;
    double side_, yaw_ = 0, foot_ = 0;           // foot: how high its lowest side is over the ground
    double in_t_ = -1e9, lit_t_ = -1e9;          // in it last; a trick in it last
    double place_t_ = -1e9;
    int asked_ = -1;                             // the move asked for (motion::trick_moves), -1: none
    char asked_name_[32] = "";
    std::vector<motion::MovePose> show_;         // the move asked for, flown: 30 poses a second
    double show_scale_ = 1;
};

// ---- the loop gate

class Gate : public Station {
public:
    static constexpr double kRoomM = 10.0;       // over the gate's middle, under the ceiling
    static constexpr double kSideM = 12.0;       // over the top no farther to a side than this
    static constexpr double kDrawM = 5.0;        // the loop drawn over the gate: its radius

    Gate(KindHost& h, lua_State* L, double radius, double mid_m, double within_s, double apart_m, double home_m, std::string label)
        : Station(h, L, apart_m, home_m), radius_(radius), mid_m_(mid_m), within_s_(within_s), label_(std::move(label)) {}

    const char* name() const override { return "loop_gate"; }
    const char* keys() const override { return "placed, pos, radius, looping, over, since, within, up, gone, kind, remove()"; }
    bool placed() const override { return up_; }
    Vec3 where() const override { return gate_.c; }
    // (asked at a landing: the flight is over, and a loop begun is not closed any more)
    bool stays() const override { dir_ = 0; return true; }

    void sense(KindHost& h, int slot, const Step& s, const Field& f) override {
        if (f.far(s.b)) return;
        if (!up_ && s.t >= place_t_) {
            place_t_ = s.t + kLookS;
            place(h, s, f);
        }
        if (!up_) return;
        if (dir_ && s.t - t0_ > within_s_) dir_ = 0;
        const double da = dot(s.a - gate_.c, normal_), db = dot(s.b - gate_.c, normal_);
        if ((da < 0) == (db < 0) || da == db) return;
        const double u = da / (da - db), tc = s.t0 + (s.t - s.t0) * u;
        const Vec3 r = s.a + (s.b - s.a) * u - gate_.c;
        const int dir = db > da ? 1 : -1;
        const double reach = radius_ + kMarginM;
        if (norm(r) <= reach) {
            const double off = norm(r) / reach;
            const bool closed = dir_ == dir && over_;
            const double secs = tc - t0_, mean = (off_ + off) / 2;
            dir_ = dir;   // (and from here the next one)
            t0_ = tc;
            off_ = off;
            over_ = false;
            if (closed) {
                lit_t_ = tc;
                h.passed(tc);
                h.note("loop: through, over the top and through again");
                lua_pushnumber(L_, secs);
                lua_pushnumber(L_, mean);
                h.raise("loop", slot, 2);
            }
        } else if (dir_ == -dir && -r.z > radius_ - 0.5 && std::hypot(r.x, r.y) < kSideM) {
            over_ = true;      // back over the top
        }
    }

    void paint(const KindHost&, double t, const Pen& pen, const SceneState& st) const override {
        if (!up_) return;
        const bool on = dir_ != 0;
        const float lit = (float)std::max(0.0, 1 - (t - lit_t_) / 0.6);
        const double d = norm(gate_.c - pen.eye());
        ar::draw_hoop(pen, gate_, on ? st.pal.next : st.pal.after, on ? 1.0f : 0.7f, on ? 0.35f : d < 45 ? 0.15f : 0.0f, lit, on, t, st);
        // The loop: out of the gate, up and over and back down to it, the way the quad goes.
        if (d < 110) {
            const int way = on ? dir_ : dot(pen.eye() - gate_.c, normal_) > 0 ? -1 : 1;
            constexpr int kN = 33;
            Vec3 p[kN];
            float k[kN];
            const Vec3 mid = gate_.c + kUp * kDrawM, fwd = normal_ * (double)way;
            for (int i = 0; i < kN; i++) {
                const double a = 2 * kPi * (0.1 + 0.8 * i / (kN - 1));   // (not across the gate's own middle)
                p[i] = mid + (kUp * -std::cos(a) + fwd * std::sin(a)) * kDrawM;
                double dash = std::fmod(i / 4.0 - t * 1.5, 1.0);
                if (dash < 0) dash += 1;
                k[i] = dash > 0.5 ? 1.0f : 0.3f;
            }
            const float a = (float)std::min(1.0, (110 - d) / 30) * (on ? 0.95f : 0.5f);
            if (st.day) pen.line(p, kN, false, 0.16, 2.6f, 12, st.pal.ground, 0.5f * a, Pen::kOver, k);
            pen.line(p, kN, false, 0.08, 1.6f, 7, on ? st.pal.next : st.pal.after, a, Pen::kAdd, k);
        }
    }

    void label(const Pen& pen, const SceneState& st, Scene* out) const override {
        if (up_) put_label(pen, out, gate_.c + kUp * (radius_ + 0.8), label_.c_str(), dir_ ? st.pal.next : st.pal.text, 14);
    }

    bool get(KindHost& h, lua_State* L, const char* key) override {
        const std::string k = key;
        if (get_common(L, k)) return true;
        if (k == "radius") lua_pushnumber(L, radius_);
        else if (k == "looping") lua_pushboolean(L, dir_ != 0);
        else if (k == "over") lua_pushboolean(L, dir_ != 0 && over_);
        else if (k == "since") lua_pushnumber(L, dir_ ? h.now() - t0_ : 0);
        else if (k == "within") lua_pushnumber(L, within_s_);
        else return false;
        return true;
    }

private:
    void place(KindHost& h, const Step& s, const Field& f) {
        Vec3 at;
        if (!find(h, s, f, radius_ + 2, &at)) return;
        const double lo = f.rise(at) + f.low + radius_;
        const double hgt = std::min(f.height(mid_m_, radius_, at), f.top() - kRoomM);
        if (hgt < lo - 1e-9) return;   // no room to loop over it under the ceiling
        // It stands along the line from the take-off: neither way through it is at the pilot.
        const double out = std::atan2(at.y - f.home.y, at.x - f.home.x);
        normal_ = along(out + kPi / 2);
        gate_ = { { at.x, at.y, -hgt }, along(out), kUp, radius_ };
        up_ = true;
        dir_ = 0;
        h.note("the loop gate put up");
    }

    const double radius_, mid_m_, within_s_;
    const std::string label_;
    bool up_ = false, over_ = false;
    Hoop gate_;
    Vec3 normal_{ 1, 0, 0 };
    mutable int dir_ = 0;                        // through it this way, the loop not closed yet
    double t0_ = 0, off_ = 0, lit_t_ = -1e9;     // through it then, so far off its middle (0..1); a loop closed last
    double place_t_ = -1e9;
};

// ---- made

template <class T> std::shared_ptr<Kind> joined(KindHost& h, std::shared_ptr<T> s) {
    Yard::of(h)->add(s);
    return s;
}

std::shared_ptr<Kind> make_tower(KindHost& h, lua_State* L, int opts) {
    const char* w = "world.add: dive_tower";
    kind_keys(L, opts, w, { "near", "far", "clear_of_home", "within", "lead", "label" });
    const double near_m = kind_num(L, opts, "near", 40, 20, 150, w), far_m = kind_num(L, opts, "far", 60, 20, 200, w);
    if (far_m < near_m) kind_error(L, std::string(w) + ": \"far\" must not be less than \"near\"");
    // (never nearer to the take-off than the built-in game has it: the pilot stands there)
    const double home = kind_num(L, opts, "clear_of_home", 30, 30, 150, w);
    const double within = kind_num(L, opts, "within", 12, 3, 60, w);
    const bool lead = kind_bool(L, opts, "lead", true, w);
    return joined(h, std::make_shared<Tower>(h, L, near_m, far_m, home, within, lead, kind_text(L, opts, "label", "DIVE", 31, w)));
}

std::shared_ptr<Kind> make_box(KindHost& h, lua_State* L, int opts) {
    const char* w = "world.add: trick_box";
    kind_keys(L, opts, w, { "side", "height", "apart", "clear_of_home", "level" });
    const double side = kind_num(L, opts, "side", 12, Box::kLeastM, 20, w);
    const double mid = kind_num(L, opts, "height", 16, 5, 60, w);
    const double apart = kind_num(L, opts, "apart", 28, 10, 50, w);
    const double home = kind_num(L, opts, "clear_of_home", 30, 30, 150, w);
    const double level = kind_num(L, opts, "level", 0, 0, 2, w);
    if (level != std::floor(level)) kind_error(L, std::string(w) + ": \"level\" must be 0, 1 or 2");
    return joined(h, std::make_shared<Box>(h, L, side, mid, apart, home, (int)level));
}

std::shared_ptr<Kind> make_gate(KindHost& h, lua_State* L, int opts) {
    const char* w = "world.add: loop_gate";
    kind_keys(L, opts, w, { "radius", "height", "within", "apart", "clear_of_home", "label" });
    const double radius = kind_num(L, opts, "radius", 3, 2, 5, w);
    const double mid = kind_num(L, opts, "height", 9, 5, 40, w);
    const double within = kind_num(L, opts, "within", 6, 3, 20, w);
    const double apart = kind_num(L, opts, "apart", 28, 10, 50, w);
    const double home = kind_num(L, opts, "clear_of_home", 30, 30, 150, w);
    return joined(h, std::make_shared<Gate>(h, L, radius, mid, within, apart, home, kind_text(L, opts, "label", "LOOP", 31, w)));
}

}  // namespace

void playground_kinds(std::vector<KindEntry>* out) {
    out->push_back({ "dive_tower", make_tower, "dive dive_ring dive_low dive_missed" });
    out->push_back({ "trick_box", make_box, "box_trick" });
    out->push_back({ "loop_gate", make_gate, "loop" });
}

}  // namespace armod
