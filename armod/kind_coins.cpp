// "coins": Coin Run's thing. So many coins hang about the field, each taken by flying within a
// few metres of it, in any order. They are set in one of two ways, as that game has always done
// it (the same draws of the dice, in the same order): spread over the play area at once, or left
// one by one where the quad flies. The script says when, keeps the run and the clock, and is told
// of each coin taken.
//
// The coins are not the thing's own: they outlive it (KindHost::keep), so that the thing made
// anew at a take-off or with Down has the same ones, and they stay up over a landing. With
// keep = true they are also what the session keeps by place from one day to the next
// (ar::Keeps), with the best time there.
#include <algorithm>

#include "ar/lowpoly.hpp"
#include "armod/kinds.hpp"
#include "lua.h"
#include "lualib.h"

namespace armod {

using ar::Field;
using ar::Hoop;
using ar::kPi;
using ar::mix;
using ar::norm;
using ar::dot;
using ar::Pen;
using ar::Rgb;
using ar::SceneState;
using ar::Vec3;
namespace lowpoly = ar::lowpoly;

namespace {

constexpr int kMost = 32;                            // coins (a bit each, of which are taken)
constexpr double kEdgeM = 1.0;                       // half a coin's width, and in a play area
constexpr double kLowM = 4.0, kHighM = 14.0;         // their heights where it has not been flown,
constexpr double kLeastApartM = 6.0;                 // and the least from one to another, up and down as well
constexpr int kSpreads = 3;                          // spread(): so many goes at it

// How far p is from the step a->b, at its nearest.
double off_step(const Vec3& a, const Vec3& b, const Vec3& p) {
    const Vec3 d = b - a;
    const double l = dot(d, d);
    return norm(a + d * (l > 1e-9 ? std::min(1.0, std::max(0.0, dot(p - a, d) / l)) : 0.0) - p);
}

// The coins themselves: what outlives the thing.
struct Hoard : ar::Keeps {
    int count = 0;                                   // so many, once they are all out
    Vec3 coin[kMost];
    int n = 0;                                       // how many are out
    uint32_t taken = 0;
    bool changed = false;                            // they, or the best, are new: to be kept
    bool fresh = false;                              // spread, not flown yet: the ones before are still what is kept
    bool none = false;                               // the play area had no room for them
    double setting_t = -1;                           // when the first was left
    double best = 0;                                 // the best time with these coins, s; 0: none
    double pass_t = -1e9;                            // when the last was taken: the streaks
    Vec3 eye;                                        // where the quad was last: the nearest is the first target

    bool is_taken(int i) const { return taken >> i & 1; }
    int left() const {
        int k = 0;
        for (int i = 0; i < n; i++) k += !is_taken(i);
        return k;
    }
    void clear() {
        n = 0;
        best = 0;
        setting_t = -1;
        none = fresh = false;
        taken = 0;
    }

    int kept_count() const override { return count; }
    void give(const Vec3* at, int m, double best_s) override {   // from the files: only while none are out
        if (n || m != count) return;
        for (int i = 0; i < m; i++) if (!ar::finite(at[i])) return;
        for (int i = 0; i < m; i++) coin[i] = at[i];
        n = m;
        best = std::isfinite(best_s) && best_s > 0 ? best_s : 0;
        taken = 0;
    }
    bool take_change() override { const bool c = changed && n == count; if (c) changed = false; return c; }
    Vec3 kept_at(int i) const override { return coin[i]; }
    double kept_best() const override { return best; }
};

class Coins : public Kind {
public:
    Coins(std::shared_ptr<Hoard> hoard, double take_m, double apart_m, double closer_m, double closer_s, double home_m, int bright, bool keep)
        : k_(std::move(hoard)), take_m_(take_m), apart_m_(apart_m), closer_m_(closer_m), closer_s_(closer_s), home_m_(home_m), bright_(bright), keep_(keep) {}

    const char* name() const override { return "coins"; }
    const char* keys() const override { return "out, left, full, best, live, no_room, spread(), leave(), back(), clear(), inside(m), up, gone, kind, remove()"; }
    bool stays() const override { return true; }
    ar::Keeps* keeps() override { return keep_ ? k_.get() : nullptr; }

    void sense(KindHost& h, int slot, const Step& s, const Field&) override {
        Hoard& k = *k_;
        k.eye = s.b;
        for (int i = 0; live_ && i < k.n; i++) {
            if (k.is_taken(i) || off_step(s.a, s.b, k.coin[i]) > take_m_) continue;
            k.taken |= 1u << i;
            k.pass_t = s.t;
            h.passed(s.t);
            if (k.fresh) { k.fresh = false; k.changed = true; }   // flown: they are the ones to keep now
            h.note("take: a coin");
            h.raise("take", slot, 0);
        }
    }

    void draw(const KindHost&, double t, const Pen& pen, const SceneState& st) const override {
        const Hoard& k = *k_;
        struct Near { double d; int i; } near[kMost];
        int m = 0;
        for (int i = 0; i < k.n; i++) if (!k.is_taken(i)) near[m++] = { norm(k.coin[i] - pen.eye()), i };
        std::sort(near, near + m, [](const Near& a, const Near& b) { return a.d < b.d; });
        const bool setting = k.n < k.count;
        for (int q = m - 1; q >= 0; q--) {   // the farthest first; q: how many are nearer
            const Vec3& c = k.coin[near[q].i];
            double u, v, d;
            if (!pen.point(c, &u, &v, &d) || !pen.lens().inside(u, v, -60)) continue;
            if (q >= bright_ || setting) {   // the others: a small light
                pen.glow((float)u, (float)v, 13 * pen.scale(), st.pal.after, 0.5f);
                pen.disc((float)u, (float)v, 3.5f * pen.scale(), st.pal.after, 0.75f, 6);
                continue;
            }
            // A six-sided chip, turning; never too small to be seen.
            const double r = std::max(0.7, 9.0 * pen.scale() * d / pen.lens().f), a = t * 2 + near[q].i;
            const Hoop h{ c, { std::cos(a), std::sin(a), 0 }, { 0, 0, -1 }, r };
            const Rgb col = q ? mix(st.pal.next, st.pal.after, 0.25f) : st.pal.next;
            if (st.low_poly()) {
                if (!q) pen.glow((float)u, (float)v, (float)(pen.lens().f * r / d * 1.9), col, 0.5f);
                lowpoly::coin(pen, h, q ? Rgb{ 1.0f, 0.76f, 0.26f } : col, q ? 0.35f : 0.65f);
                continue;
            }
            double x[6], y[6];
            bool ok = true;
            for (int j = 0; j < 6; j++) ok = ok && pen.point(h.at(std::cos(j * kPi / 3), std::sin(j * kPi / 3)), &x[j], &y[j]);
            pen.glow((float)u, (float)v, (float)(pen.lens().f * r / d * 1.8), col, q ? 0.35f : 0.5f);
            for (int j = 0; ok && j < 6; j++) {
                const int j1 = (j + 1) % 6;
                pen.vtx((float)u, (float)v, col, 0.75f, Pen::kOver);
                pen.vtx((float)x[j], (float)y[j], col, 0.35f, Pen::kOver);
                pen.vtx((float)x[j1], (float)y[j1], col, 0.35f, Pen::kOver);
            }
            if (st.day) pen.ring(h, 1.05, 6, 0.12, 2.0f, 10, st.pal.ground, 0.6f, Pen::kOver);
            pen.ring(h, 1, 6, 0.07, 1.4f, 7, mix(col, st.pal.text, 0.5f), 1, Pen::kAdd);
        }
        if (m && !setting) point_to(pen, k.coin[near[0].i], st.pal.next, st);
    }

    int targets(Vec3* out, int max) const override {
        const Hoard& k = *k_;
        int m = 0;
        double best = 1e18;
        for (int i = 0; i < k.n && m < max; i++) {
            if (k.is_taken(i)) continue;
            out[m++] = k.coin[i];
            const double d = norm(k.coin[i] - k.eye);
            if (d < best) { best = d; std::swap(out[0], out[m - 1]); }
        }
        return m;
    }

    bool get(KindHost&, lua_State* L, const char* key) override {
        const Hoard& k = *k_;
        const std::string w = key;
        if (w == "out") lua_pushinteger(L, k.n);
        else if (w == "left") lua_pushinteger(L, k.left());
        else if (w == "full") lua_pushboolean(L, k.n == k.count);
        else if (w == "best") lua_pushnumber(L, k.best);
        else if (w == "live") lua_pushboolean(L, live_);
        else if (w == "no_room") lua_pushboolean(L, k.none);
        else if (w == "spread") lua_pushcfunction(L, l_spread, "spread");
        else if (w == "leave") lua_pushcfunction(L, l_leave, "leave");
        else if (w == "back") lua_pushcfunction(L, l_back, "back");
        else if (w == "clear") lua_pushcfunction(L, l_clear, "clear");
        else if (w == "inside") lua_pushcfunction(L, l_inside, "inside");
        else return false;
        return true;
    }
    bool set(KindHost&, lua_State* L, const char* key, int value) override {
        const std::string w = key;
        if (w == "live") {
            luaL_checktype(L, value, LUA_TBOOLEAN);
            live_ = lua_toboolean(L, value);
        } else if (w == "best") {   // a time with these coins: kept with them
            const double v = luaL_checknumber(L, value);
            if (!(v > 0 && v <= 86400)) kind_error(L, "coins.best is a time in seconds, more than 0");
            k_->best = v;
            k_->changed = true;
        } else return false;
        return true;
    }

private:
    static Coins* self(lua_State* L, KindHost** h, const char* call) {
        Kind* k = kind_arg(L, h);
        if (k && std::string(k->name()) != "coins") kind_error(L, std::string("this is for coins (write coins:") + call + ", with a colon)");
        return static_cast<Coins*>(k);
    }
    // Only where there is a picture's step to go by.
    static void in_a_picture(lua_State* L, const KindHost& h, const char* call) {
        if (!h.step() || !h.field()) kind_error(L, std::string("coins:") + call + " only works while flying: in update and in what a picture tells");
    }

    // coins:spread(): all of them over the play area, at once. False: there is no play area, or no
    // room in it for them (coins.no_room).
    static int l_spread(lua_State* L) {
        KindHost* h = nullptr;
        Coins* c = self(L, &h, "spread()");
        bool ok = false;
        if (c) {
            in_a_picture(L, *h, "spread()");
            h->charge(20);
            if (h->field()->bounded()) {
                for (int i = 0; i < kSpreads && !ok; i++) ok = c->spread(*h, *h->field());
                h->no_room(c->k_->none);
                if (ok) h->note("the coins spread over the play area");
            }
        }
        lua_pushboolean(L, ok);
        return 1;
    }
    // coins:leave(): one more where the quad is, if it is clear of the others, of the take-off and
    // of the field's edge. True: one was left.
    static int l_leave(lua_State* L) {
        KindHost* h = nullptr;
        Coins* c = self(L, &h, "leave()");
        bool ok = false;
        if (c) {
            in_a_picture(L, *h, "leave()");
            ok = c->leave(*h, *h->step(), *h->field());
            if (ok) h->note("a coin left here");
        }
        lua_pushboolean(L, ok);
        return 1;
    }
    // coins:back(): every one of them is there to be taken again.
    static int l_back(lua_State* L) {
        KindHost* h = nullptr;
        if (Coins* c = self(L, &h, "back()")) {
            c->k_->taken = 0;
            c->k_->pass_t = -1e9;
            h->passed(-1e9);
        }
        return 0;
    }
    // coins:clear(): none are out any more, and their best time is forgotten with them.
    static int l_clear(lua_State* L) {
        KindHost* h = nullptr;
        if (Coins* c = self(L, &h, "clear()")) {
            c->k_->clear();
            h->no_room(false);
        }
        return 0;
    }
    // coins:inside(m): every one that is out has m of room to each side in the field, or the play
    // area, as it is now.
    static int l_inside(lua_State* L) {
        KindHost* h = nullptr;
        Coins* c = self(L, &h, "inside(m)");
        const double m = luaL_optnumber(L, 2, 0);
        if (!(m >= -50 && m <= 50)) kind_error(L, "coins:inside(m): m is from -50 to 50 metres");
        bool in = true;
        if (c) {
            if (!h->field()) kind_error(L, "coins:inside(m) only works while flying, and in field_changed");
            for (int i = 0; i < c->k_->n && in; i++) in = h->field()->inside(c->k_->coin[i], m);
        }
        lua_pushboolean(L, in);
        return 1;
    }

    bool spread(KindHost& h, const Field& f) {
        Hoard& k = *k_;
        ar::Rng& rng = h.rng();
        Vec3 spot[400];
        const int n = f.play.spots(rng, kEdgeM + ar::Area::kFenceM, f.home, home_m_, spot, 400);
        k.n = 0;
        k.none = true;
        if (!n) return false;
        for (int i = 0; i < n; i++) {
            double lo, hi;
            const bool flown = f.flown.at(spot[i], &lo, &hi);
            spot[i].z = -f.height(flown ? rng.in(lo, hi + 4) : rng.in(kLowM, kHighM), kEdgeM, spot[i]);
        }
        // Each, of a few, the one farthest from those that are out: all over the area, and yet no pattern.
        for (int q = 0; q < k.count; q++) {
            double best = -1, up = 0;
            Vec3 at;
            const int tries = q ? 40 : 1;
            for (int i = 0; i < tries; i++) {
                const Vec3& c = spot[rng.next() % n];
                double flat = 1e9, near = 1e9;
                for (int j = 0; j < q; j++) {
                    flat = std::min(flat, std::hypot(k.coin[j].x - c.x, k.coin[j].y - c.y));
                    near = std::min(near, norm(k.coin[j] - c));
                }
                // (side by side rather than one over the other, as long as there is room for it)
                const double worth = near < kLeastApartM ? near * 0.1 : flat;
                if (worth > best) { best = worth; at = c; up = near; }
            }
            if (q && up < kLeastApartM) return false;
            k.coin[q] = at;
        }
        k.n = k.count;
        k.none = false;
        k.fresh = true;
        k.taken = 0;                           // (they are others: none of these is taken)
        return true;
    }

    bool leave(KindHost& h, const Step& s, const Field& f) {
        Hoard& k = *k_;
        if (k.n >= k.count) return false;
        if (k.setting_t < 0) k.setting_t = s.t;
        const double apart = s.t - k.setting_t > closer_s_ ? closer_m_ : apart_m_;
        if (!f.inside(s.b) || f.out(s.b) < home_m_ || s.height < Field::kFlyingM) return false;
        Vec3 c = s.b;
        for (int i = 0; i < k.n; i++) if (std::hypot(k.coin[i].x - c.x, k.coin[i].y - c.y) < apart) return false;
        c.z = -f.height(s.height + h.rng().in(0, 4), 1, c);
        k.coin[k.n++] = c;
        if (k.n == k.count) k.changed = true;   // all out: they are new, to be kept
        return true;
    }

    const std::shared_ptr<Hoard> k_;
    const double take_m_, apart_m_, closer_m_, closer_s_, home_m_;
    const int bright_;
    const bool keep_;
    bool live_ = true;                               // they can be taken
};

std::shared_ptr<Kind> make_coins(KindHost& h, lua_State* L, int opts) {
    const char* w = "world.add: coins";
    kind_keys(L, opts, w, { "count", "take", "apart", "closer", "closer_after", "clear_of_home", "bright", "keep" });
    const int count = (int)kind_num(L, opts, "count", 20, 1, kMost, w);
    const double take = kind_num(L, opts, "take", 3, 1, 10, w);
    const double apart = kind_num(L, opts, "apart", 10, 2, 100, w), closer = kind_num(L, opts, "closer", 6, 2, 100, w);
    if (closer > apart) kind_error(L, std::string(w) + ": \"closer\" must not be more than \"apart\"");
    const double closer_s = kind_num(L, opts, "closer_after", 90, 0, 3600, w);
    const double home = kind_num(L, opts, "clear_of_home", 10, 5, 100, w);
    const int bright = (int)kind_num(L, opts, "bright", 5, 0, kMost, w);
    const bool keep = kind_bool(L, opts, "keep", false, w);
    // The coins there were, if there were any: so many of them (another number is other coins).
    std::shared_ptr<void>& kept = h.keep("coins");
    if (!kept) kept = std::make_shared<Hoard>();
    std::shared_ptr<Hoard> hoard = std::static_pointer_cast<Hoard>(kept);
    if (hoard->count != count) {
        hoard->clear();
        hoard->taken = 0;
        hoard->changed = false;
        hoard->pass_t = -1e9;
        hoard->count = count;
    }
    h.passed(hoard->pass_t);   // (the streaks of the last one taken go on)
    return std::make_shared<Coins>(hoard, take, apart, closer, closer_s, home, bright, keep);
}

}  // namespace

void coin_kinds(std::vector<KindEntry>* out) { out->push_back({ "coins", make_coins, "take" }); }

}  // namespace armod
