// "sentries" and "gun": Lockdown's two things. The sentries are machines that come up about the
// quad, hold their place, take aim and fire; the gun is the quad's own, aimed by turning or by itself, with
// its sight. Both are placed, watched and drawn as that game has always done it (the same draws
// of the dice, in the same order; the drawing is the game's own, ar/lockdown_art.cpp); the script
// says which machines come and how they behave, what a hit does, and keeps the health and the score.
//
// Add the sentries first and the gun after them: each picture the machines move before the gun
// fires, and the machines are drawn under the gun and its sight.
#include <algorithm>
#include <vector>

#include "ar/lockdown.hpp"
#include "armod/kinds.hpp"
#include "lua.h"
#include "lualib.h"

namespace armod {

using ar::dot;
using ar::Field;
using ar::kDeg;
using ar::kPi;
using ar::norm;
using ar::Pen;
using ar::SceneState;
using ar::Vec3;
using Game = ar::Lockdown;   // its measures, and its drawing

namespace {

constexpr double kLookS = 2.0;   // a play area with no room for one: looked for again after so long (ar::Game's)
const char* const kModels[Game::kKinds] = { "scout", "warden", "overseer" };

double flat(const Vec3& a, const Vec3& b) { return std::hypot(b.x - a.x, b.y - a.y); }

// Most of the way up from level to where the camera looks: a quad that stands in the air sees it there.
double level_of(const Field& f) {
    const Vec3 body = ar::rotate(motion::qconj(f.body_from_cam), { 1, 0, 0 });
    return 0.6 * std::clamp(std::atan2(body.y, body.z), 0.0, 30 * kDeg);
}

// A thing made while a picture's rules run (in update, or in an event) begins with the next picture.
double made_at(const KindHost& h) { return h.step() ? h.step()->t : -1e18; }

// A whole number among a table's options.
int kind_int(lua_State* L, int opts, const char* key, int def, int lo, int hi, const char* what) {
    const double v = kind_num(L, opts, key, def, lo, hi, what);
    if (v != std::floor(v)) kind_error(L, std::string(what) + ": \"" + key + "\" must be a whole number");
    return (int)v;
}

// ---- the sentries

class Sentries : public Kind {
public:
    using Machine = Game::Machine;
    static constexpr int kMostUp = Game::kMostUp;      // at once
    static constexpr int kMostSent = 32;               // in one squad

    Sentries(KindHost& h, lua_State* L, const int* health, std::vector<Vec3> posts = {}) : posts_(std::move(posts)), L_(L), made_t_(made_at(h)), aim_t_(h.now()) { std::copy(health, health + Game::kKinds, health_); }

    const char* name() const override { return "sentries"; }
    const char* keys() const override { return "count, left, halted, send(models, how), harm(id, by), halt(), up, gone, kind, remove()"; }

    void sense(KindHost& h, int slot, const Step& s, const Field& f) override {
        if (s.t == made_t_) return;
        far_ = f.far(s.b);
        level_ = level_of(f);
        while (wrecks_ && s.t - wreck_[0].t > Game::kGoneS) { for (int i = 1; i < wrecks_; i++) wreck_[i - 1] = wreck_[i]; wrecks_--; }
        keep_level(h, s);
        if (halted_) return;
        // Their shots that arrive.
        for (int i = 0; i < coming_; i++) {
            if (s.t < shot_[i].t + Game::kFlyS) continue;
            const int model = shot_model_[i];
            coming_--;
            shot_[i] = shot_[coming_];
            shot_model_[i] = shot_model_[coming_];
            i--;
            h.note(std::string("struck: the shot of a ") + kModels[model] + " arrived");
            lua_pushstring(L_, kModels[model]);
            h.raise("struck", slot, 1);
            if (halted_ || !mine(h, slot)) return;
        }
        // The squad that was sent: after its wait, and not while the quad is too far out.
        if (waiting_ && s.t >= next_t_ && !far_) {
            waiting_ = false;
            h.note("wave: the squad sent begins to come up");
            h.raise("wave", slot, 0);
            if (halted_ || !mine(h, slot)) return;
        }
        if (!waiting_ && head_ < sent_ && n_ < at_once_ && s.t >= next_t_ && !far_) next_t_ = s.t + (raise(h, s, f) ? 0.8 : none_ ? kLookS : 0.5);

        int aiming = 0;
        for (int i = 0; i < n_; i++) aiming += m_[i].aims >= 0;
        for (int i = 0; i < n_; i++) {
            Machine& m = m_[i];
            const double d = flat(s.b, m.c), k = scale(h);
            if (d >= Game::kTooNearM * k && d <= Game::kLostM * k) m.away = -1;
            else if (m.away < 0) { m.away = s.t; if (m.aims >= 0) aiming--; m.aims = -1; }
            else if (s.t - m.away > 0.5) {     // gone, and up elsewhere as it was
                Vec3 at;
                const Vec3 was = m.c;
                if (far_ || !place(h, s, f, m.kind != Game::kScout, &m.c, &at) || norm(at - was) < 1e-6) continue;
                m.c = at;
                m.up = level_z_ - at.z;
                m.born = s.t;
                m.away = -1;
                m.next = rest(h, s.t + Game::kComeS);
            }
            if (m.away >= 0) continue;
            if (m.aims >= 0 && s.t - m.aims >= aim_s_) {
                if (coming_ < kMostUp) {
                    shot_[coming_] = { m.c, s.t, 0 };
                    shot_model_[coming_++] = m.kind;
                }
                m.aims = -1;
                m.next = rest(h, s.t);
                aiming--;
            } else if (m.aims < 0 && s.t >= m.next && s.t >= aim_t_ && aiming < aiming_) {
                m.aims = s.t;
                aim_t_ = s.t + gap_s_;
                aiming++;
                lua_pushstring(L_, kModels[m.kind]);
                h.raise("aim", slot, 1);
                if (halted_ || !mine(h, slot)) return;
            }
        }
    }

    void draw(const KindHost& h, double t, const Pen& pen, const SceneState& st) const override {
        if (!h.flying()) return;
        Game::draw_squad(t, pen, st, { m_, n_, wreck_, wrecks_, shot_, coming_, aimed_, scale(h), aim_s_, { health_[0], health_[1], health_[2] } });
    }

    int targets(Vec3* out, int max) const override {
        int m = 0;
        for (int i = 0; i < n_ && m < max; i++) {   // the one that takes aim first
            out[m++] = m_[i].c;
            if (m_[i].aims >= 0) std::swap(out[0], out[m - 1]);
        }
        return m;
    }

    bool near(const Vec3& c, double m) const override {
        for (int i = 0; i < n_; i++)
            if (norm(m_[i].c - c) < m) return true;
        return false;
    }

    bool get(KindHost&, lua_State* L, const char* key) override {
        L_ = L;
        const std::string k = key;
        if (k == "count") lua_pushinteger(L, n_);
        else if (k == "left") lua_pushinteger(L, sent_ - head_ + n_);
        else if (k == "halted") lua_pushboolean(L, halted_);
        else if (k == "send") lua_pushcfunction(L, l_send, "send");
        else if (k == "harm") lua_pushcfunction(L, l_harm, "harm");
        else if (k == "halt") lua_pushcfunction(L, l_halt, "halt");
        else return false;
        return true;
    }

    // ---- for the gun that is aimed at them

    static double scale(const KindHost& h) { return h.indoor() ? 1 : Game::kOutdoors; }
    int count() const { return halted_ ? 0 : n_; }     // (stood down, none of them can be fired at)
    const Machine& machine(int i) const { return m_[i]; }
    const Machine* machines() const { return m_; }
    int id(int i) const { return id_[i]; }
    int aimed() const { return aimed_; }
    void aim(int i) { aimed_ = i; }

private:
    static Sentries* me(lua_State* L, KindHost** h, int* slot) {
        Kind* k = kind_arg(L, h, slot);
        if (k && std::string(k->name()) != "sentries") kind_error(L, "this is for sentries (write sentries:send(...), with a colon)");
        if (k) static_cast<Sentries*>(k)->L_ = L;
        return static_cast<Sentries*>(k);
    }
    bool mine(const KindHost& h, int slot) const { return h.other(slot).get() == this; }   // false: the script has taken it away

    // sentries:send(models, how): a squad, one after the other as there is room - { "scout", "scout", "warden" }.
    // What was still to come of the squad before it is not sent any more.
    static int l_send(lua_State* L) {
        KindHost* h = nullptr;
        int slot = 0;
        Sentries* q = me(L, &h, &slot);
        const char* w = "sentries:send";
        luaL_checktype(L, 2, LUA_TTABLE);
        int model[kMostSent], n = 0;
        for (int i = 1;; i++) {
            lua_rawgeti(L, 2, i);
            if (lua_isnil(L, -1)) { lua_pop(L, 1); break; }
            const std::string name = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
            lua_pop(L, 1);
            int k = -1;
            for (int j = 0; j < Game::kKinds; j++)
                if (name == kModels[j]) k = j;
            if (k < 0) kind_error(L, std::string(w) + ": the first is a list of machines, each \"scout\", \"warden\" or \"overseer\"");
            if (n == kMostSent) kind_error(L, std::string(w) + ": at most 32 machines in one squad");
            model[n++] = k;
        }
        if (!q) return 0;
        const std::shared_ptr<Kind> hold = h->other(slot);
        h->charge(20);
        double after = 0;
        if (!lua_isnoneornil(L, 3)) {
            luaL_checktype(L, 3, LUA_TTABLE);
            kind_keys(L, 3, w, { "after", "at_once", "rest", "pace", "aim", "gap", "aiming", "sides" });
            after = kind_num(L, 3, "after", 0, 0, 600, w);
            q->at_once_ = kind_int(L, 3, "at_once", q->at_once_, 1, kMostUp, w);
            q->pace_ = kind_num(L, 3, "pace", q->pace_, 0.1, 10, w);
            q->aim_s_ = kind_num(L, 3, "aim", q->aim_s_, 0.5, 60, w);
            q->gap_s_ = kind_num(L, 3, "gap", q->gap_s_, 0, 60, w);
            q->aiming_ = kind_int(L, 3, "aiming", q->aiming_, 0, kMostUp, w);
            q->sides_ = kind_num(L, 3, "sides", q->sides_, 0, 1, w);
            lua_getfield(L, 3, "rest");
            if (!lua_isnil(L, -1)) {
                if (!lua_istable(L, -1)) kind_error(L, std::string(w) + ": \"rest\" is two times in seconds, like { 2.5, 5.5 }");
                lua_rawgeti(L, -1, 1);
                lua_rawgeti(L, -2, 2);
                const double lo = lua_isnumber(L, -2) ? lua_tonumber(L, -2) : -1, hi = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : -1;
                if (!(lo >= 0.5 && hi >= lo && hi <= 120)) kind_error(L, std::string(w) + ": \"rest\" is two times from 0.5 to 120 seconds, the shorter first, like { 2.5, 5.5 }");
                q->rest_lo_ = lo;
                q->rest_hi_ = hi;
                lua_pop(L, 2);
            }
            lua_pop(L, 1);
        }
        std::copy(model, model + n, q->model_);
        q->sent_ = n;
        q->head_ = 0;
        q->waiting_ = n > 0;
        q->next_t_ = h->now() + after;
        h->note("sentries:send, " + std::to_string(n) + " machines");
        return 0;
    }

    // sentries:harm(id, by): so much taken from the machine of that number (what the gun's hit gives). One that
    // takes aim is put off it. With nothing left it is downed: the event down, and true.
    static int l_harm(lua_State* L) {
        KindHost* h = nullptr;
        int slot = 0;
        Sentries* q = me(L, &h, &slot);
        const int id = luaL_checkinteger(L, 2);
        const double by = luaL_optnumber(L, 3, 1);
        if (!(by >= 0 && by <= 1000) || by != std::floor(by)) kind_error(L, "sentries:harm: the second is a whole number from 0 to 1000");
        int at = -1;
        for (int i = 0; q && i < q->n_; i++)
            if (q->id_[i] == id) at = i;
        if (at < 0 || q->halted_) { lua_pushboolean(L, false); return 1; }
        const std::shared_ptr<Kind> hold = h->other(slot);
        h->charge(5);
        const double t = h->now();
        Machine& m = q->m_[at];
        m.hp -= (int)by;
        m.hit = t;
        if (m.aims >= 0) { m.aims = -1; m.next = q->rest(*h, t); }   // (put off its aim)
        if (m.hp > 0) { lua_pushboolean(L, false); return 1; }
        const int model = m.kind;
        if (q->wrecks_ == kMostUp) { for (int i = 1; i < q->wrecks_; i++) q->wreck_[i - 1] = q->wreck_[i]; q->wrecks_--; }
        q->wreck_[q->wrecks_++] = { m, t };
        q->n_--;
        q->m_[at] = q->m_[q->n_];
        q->id_[at] = q->id_[q->n_];
        if (q->aimed_ == at) q->aimed_ = -1;
        else if (q->aimed_ == q->n_) q->aimed_ = at;
        h->note(std::string("down: a ") + kModels[model]);
        lua_pushstring(L, kModels[model]);
        h->raise("down", slot, 1);
        lua_pushboolean(L, true);
        return 1;
    }

    // sentries:halt(): they stand down. Their shots in the air are gone, none takes aim, none comes or goes, and
    // none can be fired at; they stay where they are until they are removed.
    static int l_halt(lua_State* L) {
        KindHost* h = nullptr;
        int slot = 0;
        if (Sentries* q = me(L, &h, &slot)) {
            q->halted_ = true;
            q->aimed_ = -1;
            q->coming_ = 0;
            for (int i = 0; i < q->n_; i++) q->m_[i].aims = -1;
        }
        return 0;
    }

    // Until it takes aim again.
    double rest(KindHost& h, double t) const { return t + h.rng().in(rest_lo_, rest_hi_) * pace_; }

    // Somewhere for a machine: so far from the quad, where it looks or else to any side, clear of the
    // others; as high as brings it towards the middle of the picture, of a quad that stands level.
    bool place(KindHost& h, const Step& s, const Field& f, bool heavy, const Vec3* but, Vec3* at) {
        ar::Rng& rng = h.rng();
        const bool indoor = h.indoor();
        const double k = scale(h), near_m = heavy ? Game::kHeavyM : Game::kNearM, ahead = std::atan2(s.pose.forward().y, s.pose.forward().x);
        auto free = [&](const Vec3& c) {
            const double d = flat(s.b, c);
            if (d < near_m * k * 0.75) return false;
            if (but && std::fabs(wrap(way(s.b, c) - way(s.b, *but))) < Game::kApartDeg * kDeg) return false;
            for (int i = 0; i < n_; i++) {
                if (but == &m_[i].c) continue;
                if (flat(m_[i].c, c) < Game::kApartM * k || std::fabs(wrap(way(s.b, c) - way(s.b, m_[i].c))) < Game::kApartDeg * kDeg) return false;
            }
            return true;
        };
        auto lift = [&](Vec3* c) {
            const double over = std::tan(level_) * flat(s.b, *c) + rng.in(-0.15, 0.25) * k;
            c->z = indoor ? level_z_ - over : -f.height(s.height + over, 0.5 * k, *c);
        };
        // The posts it was given, if it was: one that is free, rather ahead and near. None is: anywhere, as without them.
        if (!posts_.empty()) {
            double best = -1e9;
            for (const Vec3& post : posts_) {
                Vec3 c = f.home + Vec3{ post.x, post.y, 0 };
                if (!free(c) || flat(s.b, c) > Game::kLostM * k || !f.inside(c, indoor ? f.room.wall() : 0.5 * k)) continue;
                const double q = rng.unit() - std::fabs(wrap(way(s.b, c) - ahead)) - std::max(0.0, flat(s.b, c) - Game::kFarM * k) / 10;
                if (q < best) continue;
                best = q;
                c.z = -f.height(-post.z, 0.5 * k, c);
                *at = c;
            }
            none_ = false;
            h.no_room(false);
            if (best > -1e8) {
                if (indoor) lift(at);   // (it keeps to the quad's height there)
                return true;
            }
        }
        if (!indoor && f.bounded()) {
            Vec3 spot[60];
            const int n = f.play.spots(rng, 0.5 * k + ar::Area::kFenceM, f.home, Game::kHomeM, spot, 60);
            double best = -1e9;
            for (int i = 0; i < n; i++) {
                if (!free(spot[i])) continue;
                const double d = flat(s.b, spot[i]), q = rng.unit() - std::fabs(wrap(way(s.b, spot[i]) - ahead)) - std::max(0.0, d - Game::kFarM * k) / 10;
                if (d > Game::kLostM * k || q < best) continue;
                best = q;
                *at = spot[i];
            }
            none_ = n < 2;
            h.no_room(none_);
            if (best < -1e8) return false;
            lift(at);
            return true;
        }
        // Ahead of where it looks at first; with "sides", now and then to the sides too; and where there is no room there, all round.
        for (int round = sides_ > 0 && rng.unit() < sides_ ? 1 : 0; round < 3; round++)
            for (int i = 0; i < 40; i++) {
                const double off = rng.in(-1, 1) * (round == 0 ? 65 * kDeg : round == 1 ? 110 * kDeg : kPi), d = rng.in(round == 2 ? near_m * 0.75 : near_m, Game::kFarM) * k;
                Vec3 c = s.b + Vec3{ std::cos(ahead + off) * d, std::sin(ahead + off) * d, 0 };
                if (!free(c) || (indoor ? !f.room.inside(f.home, c, std::min(Game::kWallM, f.room.size / 4)) : !f.inside(c, 0.5 * k) || f.out(c) < Game::kHomeM)) continue;
                lift(&c);
                *at = c;
                return true;
            }
        return false;
    }

    // The next of the squad.
    bool raise(KindHost& h, const Step& s, const Field& f) {
        const int model = model_[head_];
        Vec3 at;
        if (!place(h, s, f, model != Game::kScout, nullptr, &at)) return false;
        Machine& m = m_[n_];
        m = Machine();
        m.kind = (Game::Kind)model;
        m.c = at;
        m.up = level_z_ - at.z;
        m.hp = health_[model];
        m.born = s.t;
        m.next = rest(h, s.t + Game::kComeS);
        m.side = h.rng().unit() < 0.5 ? -1.f : 1.f;
        id_[n_] = ++serial_;
        n_++;
        head_++;
        h.note(std::string("a ") + kModels[model] + " came up");
        return true;
    }

    // Without a barometer the height is off by half a metre in ten seconds and more, and machines held to it would sink
    // through the floor or leave the picture. So they keep to the quad's own; slowly: a small quad goes up and down by half a
    // metre every few seconds, and they must not.
    void keep_level(const KindHost& h, const Step& s) {
        if (!h.indoor()) return;
        if (!level_ok_) level_z_ = s.b.z;
        level_ok_ = true;
        level_z_ += (s.b.z - level_z_) * (1 - std::exp(-std::max(0.0, s.t - s.t0) / (n_ ? Game::kLevelS : Game::kFindS)));
        for (int i = 0; i < n_; i++) m_[i].c.z = level_z_ - m_[i].up;
    }

    const std::vector<Vec3> posts_;                    // where they come up (from the take-off), if it was said
    lua_State* L_;
    const double made_t_;
    int health_[Game::kKinds];                         // what each model has when whole
    // How the squad behaves (send's "how"):
    int at_once_ = 2, aiming_ = 1;                     // so many up at a time; so many take aim at a time
    double rest_lo_ = 2.5, rest_hi_ = 5.5, pace_ = 1;  // a machine rests so long before it takes aim, times pace
    double aim_s_ = 3.2;                               // from taking aim to its shot
    double gap_s_ = 2.6;                               // from one taking aim to the next that may
    double sides_ = 0;                                 // how often one comes up to the side and not ahead, 0..1

    Machine m_[kMostUp];
    int id_[kMostUp] = {};
    Game::Wreck wreck_[kMostUp];
    Game::Shot shot_[kMostUp];
    int shot_model_[kMostUp] = {};
    int n_ = 0, wrecks_ = 0, coming_ = 0, serial_ = 0;
    int model_[kMostSent] = {}, sent_ = 0, head_ = 0;  // the squad: which is next
    bool waiting_ = false;                             // it was sent, and has not begun to come up
    bool halted_ = false;
    double next_t_ = 0;                                // the squad begins, or its next machine comes
    double aim_t_;                                     // no machine takes aim before this: one after the other
    int aimed_ = -1;                                   // the one in the gun's sight
    bool far_ = false, none_ = false;
    double level_ = 0;                                 // how far over level the picture's middle is, radians
    double level_z_ = 0;                               // the quad's height lately, as z
    bool level_ok_ = false;
};

// ---- the gun

class Gun : public Kind {
public:
    struct Opts { int at, shots, health; double reload_s, idle_s, lock_s, every_s; bool button, auto_aim; };

    Gun(KindHost& h, lua_State* L, const Opts& o) : L_(L), made_t_(made_at(h)), o_(o), shots_(o.shots), health_(o.health), by_button_(o.button), auto_aim_(o.auto_aim), off_t_(h.now()) {
        // Where it points outlives it: a new run begins with the sight where it was.
        std::shared_ptr<void>& k = h.keep("gun.sight");
        if (!k) k = std::make_shared<Kept>();
        kept_ = std::static_pointer_cast<Kept>(k);
    }

    const char* name() const override { return "gun"; }
    const char* keys() const override { return "shots, reloading, health, target, fire, aim, stowed, up, gone, kind, remove()"; }

    void sense(KindHost& h, int slot, const Step& s, const Field& f) override {
        const std::shared_ptr<Kind> other = h.other(o_.at);
        Sentries* q = sentries(other.get());
        const bool idle = s.t == made_t_ || stowed_;
        kept_->heading = kept_->swing.heading(q ? q->machines() : nullptr, q && !idle ? q->count() : 0, s, auto_aim_);
        if (idle) return;
        const double level = level_of(f), heading = kept_->heading;
        if (reload_t_ > 0 && s.t >= reload_t_) { reload_t_ = -1; shots_ = o_.shots; }
        // What is in the sight.
        int on = -1;
        double off = 1e9;
        for (int i = 0; q && i < q->count(); i++) {
            const Game::Machine& m = q->machine(i);
            const double d = flat(s.b, m.c), a = std::fabs(wrap(way(s.b, m.c) - heading));
            if (!Game::can_be_hit(m, s) || a > std::atan(Game::radius(m.kind) * Sentries::scale(h) / d) + Game::kOnDeg * kDeg || a >= off) continue;
            off = a;
            on = i;
        }
        if (on >= 0) {
            if (q->aimed() != on) on_t_ = s.t;
            off_t_ = s.t;
        } else if (reload_t_ < 0 && shots_ < o_.shots && s.t - off_t_ > o_.idle_s) reload_t_ = s.t + o_.reload_s;
        if (q) q->aim(on);
        // The sight up or down to it, or back to where the picture's middle is when the quad stands level.
        const double want = on >= 0 ? std::atan2(-(q->machine(on).c.z - s.b.z), flat(s.b, q->machine(on).c)) : level;
        kept_->rise += (want - kept_->rise) * (1 - std::exp(-(s.t - s.t0) / 0.06));
        if (reload_t_ > 0 || s.t - shot_t_ < o_.every_s || (by_button_ ? !h.firing() : on < 0 || s.t - on_t_ < o_.lock_s)) return;
        missed_ = on < 0;
        core_ = !missed_ && !auto_aim_ && off < Game::kCoreDeg * kDeg;   // (its own aim never counts double)
        shot_t_ = s.t;
        if (missed_) {   // (at nothing: it goes off to where the sight is)
            off_t_ = s.t;
            hit_at_ = s.b + Vec3{ std::cos(heading) * std::cos(kept_->rise), std::sin(heading) * std::cos(kept_->rise), -std::sin(kept_->rise) } * (Game::kLostM * Sentries::scale(h));
        } else hit_at_ = q->machine(on).c;
        if (--shots_ == 0) reload_t_ = s.t + o_.reload_s;
        const int id = missed_ ? 0 : q->id(on);
        const bool core = core_, missed = missed_;
        lua_pushboolean(L_, !missed);
        h.raise("shot", slot, 1);
        if (missed) { h.note("shot: at nothing"); return; }
        if (h.other(slot).get() != this || h.other(o_.at) != other) return;   // (the script has taken it away)
        h.note(core ? "hit: a machine, in its middle" : "hit: a machine");
        lua_pushinteger(L_, id);
        lua_pushboolean(L_, core);
        h.raise("hit", slot, 2);
    }

    void draw(const KindHost& h, double t, const Pen& pen, const SceneState& st) const override {
        if (h.flying()) Game::draw_sight(t, pen, st, sight(h));
    }
    void labels(const KindHost& h, double, const Pen& pen, const SceneState&, ar::Scene* out) const override {
        if (h.flying()) Game::label_sight(pen, sight(h), out);
    }
    int targets(Vec3*, int) const override { return 0; }

    bool get(KindHost& h, lua_State* L, const char* key) override {
        L_ = L;
        const std::string k = key;
        if (k == "shots") lua_pushinteger(L, shots_);
        else if (k == "reloading") lua_pushboolean(L, reload_t_ > 0);
        else if (k == "health") lua_pushinteger(L, health_);
        else if (k == "stowed") lua_pushboolean(L, stowed_);
        else if (k == "fire") lua_pushstring(L, by_button_ ? "button" : "auto");
        else if (k == "aim") lua_pushstring(L, auto_aim_ ? "auto" : "nose");
        else if (k == "target") {
            const std::shared_ptr<Kind> other = h.other(o_.at);
            const Sentries* q = sentries(other.get());
            if (q && !stowed_ && q->aimed() >= 0 && q->aimed() < q->count()) lua_pushinteger(L, q->id(q->aimed()));
            else lua_pushnil(L);
        } else return false;
        return true;
    }
    bool set(KindHost& h, lua_State* L, const char* key, int value) override {
        const std::string k = key;
        if (k == "health") {
            const double v = luaL_checknumber(L, value);
            if (!(v >= 0 && v <= 100)) kind_error(L, "gun.health must be from 0 to 100");
            if ((int)v < health_) hurt_t_ = h.now();   // (lower than it was: red at the picture's edges)
            health_ = (int)v;
        } else if (k == "fire") {
            by_button_ = fire_of(L, value, "gun.fire");
        } else if (k == "aim") {
            auto_aim_ = aim_of(L, value, "gun.aim");
        } else if (k == "stowed") {
            if (!lua_isboolean(L, value)) kind_error(L, "gun.stowed must be true or false");
            stowed_ = lua_toboolean(L, value);
            const std::shared_ptr<Kind> other = h.other(o_.at);
            if (Sentries* q = sentries(other.get())) q->aim(-1);
            if (!stowed_) on_t_ = -1, off_t_ = h.now();
        } else return false;
        return true;
    }

    static bool fire_of(lua_State* L, int at, const char* what) {
        const std::string s = lua_type(L, at) == LUA_TSTRING ? lua_tostring(L, at) : "";
        if (s != "auto" && s != "button") kind_error(L, std::string(what) + " is \"auto\" (it fires by itself) or \"button\" (the pilot does, with USER1)");
        return s == "button";
    }
    static bool aim_of(lua_State* L, int at, const char* what) {
        const std::string s = lua_type(L, at) == LUA_TSTRING ? lua_tostring(L, at) : "";
        if (s != "auto" && s != "nose") kind_error(L, std::string(what) + " is \"nose\" (it points where the quad does) or \"auto\" (it turns by itself to a machine in the picture)");
        return s == "auto";
    }

private:
    struct Kept { double heading = 0, rise = 0; Game::Swing swing; };   // the sight: its heading, and how far over level, radians
    static Sentries* sentries(Kind* k) { return k && std::string(k->name()) == "sentries" ? static_cast<Sentries*>(k) : nullptr; }

    Game::Sight sight(const KindHost& h) const {
        const std::shared_ptr<Kind> other = h.other(o_.at);
        const Sentries* q = sentries(other.get());
        return { kept_->heading, kept_->rise, shot_t_, hit_at_, core_, q && q->aimed() >= 0, stowed_, health_, shots_, o_.shots, reload_t_, o_.reload_s, hurt_t_, missed_ };
    }

    lua_State* L_;
    const double made_t_;
    const Opts o_;
    std::shared_ptr<Kept> kept_;
    int shots_, health_;
    bool stowed_ = false, by_button_, auto_aim_, missed_ = false; // missed: the last shot, at nothing
    double on_t_ = -1, off_t_;                         // on a machine since; off any since
    double shot_t_ = -1e9, reload_t_ = -1, hurt_t_ = -1e9;
    bool core_ = false;                                // the last shot was in the middle
    Vec3 hit_at_;                                      // where it went
};

std::shared_ptr<Kind> make_sentries(KindHost& h, lua_State* L, int opts) {
    const char* w = "world.add: sentries";
    kind_keys(L, opts, w, { "health", "posts" });
    int health[Game::kKinds] = { Game::most_hp(Game::kScout), Game::most_hp(Game::kWarden), Game::most_hp(Game::kOverseer) };
    lua_getfield(L, opts, "health");
    if (!lua_isnil(L, -1)) {
        const char* wh = "world.add: sentries: health";
        if (!lua_istable(L, -1)) kind_error(L, std::string(wh) + " is a table, like { scout = 6, warden = 24, overseer = 60 }");
        const int t = lua_gettop(L);
        kind_keys(L, t, wh, { "scout", "warden", "overseer" });
        for (int i = 0; i < Game::kKinds; i++) health[i] = kind_int(L, t, kModels[i], health[i], 1, 1000, wh);
    }
    lua_pop(L, 1);
    std::vector<Vec3> posts;
    lua_getfield(L, opts, "posts");
    if (!lua_isnil(L, -1)) {
        const char* wrong = "world.add: sentries: posts is a list of places, like { vector.create(20, 30, 8), ... }, 200 at most";
        if (!lua_istable(L, -1)) kind_error(L, wrong);
        for (int i = 1;; i++) {
            lua_rawgeti(L, -1, i);
            if (lua_isnil(L, -1)) { lua_pop(L, 1); break; }
            const float* v = lua_tovector(L, -1);
            if (!v || i > 200 || !std::isfinite(v[0]) || !std::isfinite(v[1]) || !std::isfinite(v[2])) kind_error(L, wrong);
            posts.push_back({ v[1], v[0], -(double)v[2] });
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    return std::make_shared<Sentries>(h, L, health, std::move(posts));
}

std::shared_ptr<Kind> make_gun(KindHost& h, lua_State* L, int opts) {
    const char* w = "world.add: gun";
    kind_keys(L, opts, w, { "at", "shots", "reload", "idle", "lock", "every", "health", "fire", "aim" });
    Gun::Opts o;
    o.at = kind_thing(L, opts, "at", w);
    const std::shared_ptr<Kind> at = h.other(o.at);
    if (!at || std::string(at->name()) != "sentries") kind_error(L, std::string(w) + ": \"at\" is needed: the sentries it is aimed at (what world.add(\"sentries\") gave)");
    o.shots = kind_int(L, opts, "shots", Game::kShots, 1, Game::kShots, w);
    o.reload_s = kind_num(L, opts, "reload", Game::kReloadS, 0.2, 30, w);
    o.idle_s = kind_num(L, opts, "idle", Game::kIdleS, 0.1, 600, w);
    o.lock_s = kind_num(L, opts, "lock", Game::kLockS, 0, 5, w);
    o.every_s = kind_num(L, opts, "every", Game::kEveryS, 0.05, 5, w);
    o.health = kind_int(L, opts, "health", Game::kHealth, 0, 100, w);
    lua_getfield(L, opts, "fire");
    o.button = !lua_isnil(L, -1) && Gun::fire_of(L, lua_gettop(L), "world.add: gun: \"fire\"");
    lua_pop(L, 1);
    lua_getfield(L, opts, "aim");
    o.auto_aim = !lua_isnil(L, -1) && Gun::aim_of(L, lua_gettop(L), "world.add: gun: \"aim\"");
    lua_pop(L, 1);
    return std::make_shared<Gun>(h, L, o);
}

}  // namespace

void lockdown_kinds(std::vector<KindEntry>* out) {
    out->push_back({ "sentries", make_sentries, "wave aim struck down" });
    out->push_back({ "gun", make_gun, "shot hit" });
}

}  // namespace armod
