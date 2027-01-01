// Host test of how a world comes up (ar/wave): that it waits until it is mostly in the picture and near enough, comes up
// all the same in time, never stands there at once before the quad, and that nothing is hit, passed or counted before it
// is there. With a part's name: that part only (wave worlds).
#include <cstdio>
#include <cstring>
#include <string>

#include "ar/bando.hpp"
#include "ar/canyon.hpp"
#include "ar/scene.hpp"
#include "ar/sky_rock.hpp"
#include "tools/test/ar_pilot.hpp"

using namespace ar;
using ar_pilot::Pilot;

static int fails = 0;
#define CHECK(x) do { if (!(x)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)

static Field field(double radius = 120, double limit = 120) {
    Field f;
    f.known = true;
    f.radius = radius;
    f.limit = limit;
    f.lens = Lens::fisheye_hfov(1920, 1080, 127);
    return f;
}
static Pose look(const Vec3& p, const Vec3& to) {
    Pose o;
    o.att = o.north = o.pos = true;
    o.p = p;
    const Vec3 d = to - p;
    o.q = motion::qmul(from_euler(0, -std::atan2(d.z, std::hypot(d.x, d.y)) / kDeg, std::atan2(d.y, d.x) / kDeg), camera_mount(0));
    return o;
}

// When it starts, by itself.
static void wave() {
    const Lens l = Lens::fisheye_hfov(1920, 1080, 127);
    const Vec3 c{ 100, 0, -20 };
    const double r = 30;
    auto world = [&](double t) { Wave w; w.put(t, c, r, -10, -40); return w; };
    auto run = [&](Wave& w, double from, double to, const Pose& p) { for (double t = from; t < to; t += 0.01) { w.step(t, p, l); if (w.running()) return t; } return 1e9; };
    {   // Seen and near: soon, after having been so for a moment.
        Wave w = world(0);
        CHECK(w.waiting() && !w.there(c));
        const double t = run(w, 0, 5, look({ 44, 0, -20 }, c));
        CHECK(t >= Wave::kHoldS - 0.02 && t < Wave::kHoldS + 0.1);
    }
    {   // Too far; then nearer.
        Wave w = world(0);
        CHECK(run(w, 0, 5, look({ 100 - r - w.near_m() - 2, 0, -20 }, c)) > 5);
        CHECK(run(w, 5, 6, look({ 100 - r - w.near_m() + 2, 0, -20 }, c)) < 5.5);
    }
    {   // Behind: not while the time lasts, and then it does. Half in the picture and out again begins the moment anew.
        Wave w = world(0);
        const Pose away = look({ 44, 0, -20 }, { -100, 0, -20 }), to = look({ 44, 0, -20 }, c);
        CHECK(w.in_view(away, l) < 0.05 && w.in_view(to, l) > 0.95);
        double t = 0;
        for (int i = 0; i < 20; i++) {
            CHECK(run(w, t, t + 0.3, to) > 1e8);
            CHECK(run(w, t + 0.3, t + 0.5, away) > 1e8);
            t += 0.5;
        }
        const double s = run(w, t, 60, away);
        CHECK(s > Wave::kMostWaitS - 0.1 && s < Wave::kMostWaitS + 0.1);
    }
    {   // In it: after a second, and what is by the quad comes up slowly, never at once.
        Wave w = world(0);
        const Pose in = look({ 95, 5, -20 }, { 200, 0, -20 });
        const double t = run(w, 0, 5, in);
        CHECK(t > Wave::kCloseHoldS - 0.1 && t < Wave::kCloseHoldS + 0.1);
        const Vec3 by{ 98, 6, -20 };
        double was = 0, most = 0, begun = 0, done = 0;
        for (double at = t; at < t + 14; at += 0.01) {
            w.step(at, in, l);
            const double s = w.running() ? w.front(at).seen(by) : 1;
            most = std::max(most, s - was);
            if (s > 0 && !begun) begun = at;
            if (s >= 1 && !done) done = at;
            CHECK(s >= was - 1e-9 && w.there_at(by, in.p) == (s >= 1));
            was = s;
        }
        CHECK(most < 0.02 && done - begun > 1.5 && w.over());
    }
    {   // From the left of the picture to the right; fixed to the world: turning does not move it.
        Wave w = world(0), v = w;
        const Pose p = look({ 44, 0, -20 }, c), q = look({ 44, 0, -20 }, { 60, 60, -20 });
        run(w, 0, 1, p); run(v, 0, 1, p);
        const double t = w.started() + 3;
        w.step(t, p, l); v.step(t, q, l);
        const Vec3 left{ 100, -25, -12 }, right{ 100, 25, -12 };   // (it looks north: east is on the right)
        CHECK(w.front(t).passed(left) > w.front(t).passed(right) + 10);
        CHECK(w.front(t).passed(left) == v.front(t).passed(left) && w.front(t).passed(right) == v.front(t).passed(right));
        // All of it is there in time.
        double all = 0;
        for (double at = t; at < 30 && !w.over(); at += 0.01) { w.step(at, p, l); all = at; }
        CHECK(all - w.started() > Wave::kLastsS && all - w.started() < Wave::kLastsS + 5);
        for (int i = 0; i < 200; i++) { w.step(all + i, q, l); CHECK(w.over() && w.there(c)); }
    }
}

// Each world, flown through while it is not there: nothing hit, passed or counted; and nothing drawn but the sign.
static void worlds() {
    for (const GameId id : { GameId::kBando, GameId::kSkyRock, GameId::kCanyon })
        for (uint32_t seed = 1; seed <= 4; seed++) {
            Field f = field();
            Games gs, now;
            Pilot q;
            gs.set(id, seed);
            now.set(id, seed);
            now.game()->show_at_once();
            Game &g = *gs.game(), &h = *now.game();
            auto step = [&] { g.step(q.t, q.pose(), f); h.step(q.t, q.pose(), f); };
            for (int i = 0; i < 2500 && !g.wave().waiting(); i++) { q.to({ 0, 0, -10 }, i < 400 ? 6 : 3, true); step(); }
            CHECK(g.wave().waiting() && h.wave().over());
            if (!g.wave().waiting()) { std::printf("game %d seed %u\n", (int)id, seed); continue; }
            Mesh2D m;
            SceneState st;
            const Vec3 c = g.wave().middle();
            g.draw(q.t, Pen(f.lens, look({ 0, 0, -10 }, c), 0.5f, &m), st);
            CHECK(m.vertices() > 0 && m.vertices() < 200);
            // Straight through it, and back and forth, on wings of light: the front is never there first.
            GameText x;
            bool said = false;
            int inside = 0;
            const double t0 = q.t;
            for (int i = 0; q.t < t0 + 1.35; i++) {   // (in it for a second it begins; near the quad it takes longer still)
                const double u = std::fmod(i * 0.05, 2.0), way = u < 1 ? u : 2 - u;
                q.p = c + Vec3{ (way - 0.5) * 30, (way - 0.5) * 14, (way - 0.5) * 6 };
                q.v = {};
                q.t = ++q.k * 0.01;
                g.step(q.t, q.pose(), f);
                inside++;
                g.text(q.t, true, &x);
                said |= x.flash[0] && std::strncmp(x.flash, "CANYON ", 7);   // (its number, as it begins)
            }
            CHECK(inside > 100 && !said && g.best_text().empty());
            if (said || !g.best_text().empty()) std::printf("game %d: %s %s, %.2f s after it began, %d\n", (int)id, x.flash, g.best_text().c_str(), q.t - g.wave().started(), (int)g.wave().waiting());
            if (id == GameId::kSkyRock) CHECK(static_cast<SkyRock&>(g).hits() == 0);
            if (id == GameId::kCanyon) CHECK(static_cast<Canyon&>(g).runs() == 0);
            // Once it has gone over: the very picture of the one that was there at once.
            q.p = c + Vec3{ -70, 0, -12 };
            for (int i = 0; i < 1600; i++) { q.t = ++q.k * 0.01; q.v = {}; g.step(q.t, q.pose(), f); }
            CHECK(g.wave().over());
        }
    // The same picture with the wave over as with none at all, for all of them and both styles.
    for (const GameId id : { GameId::kBando, GameId::kSkyRock, GameId::kCanyon })
        for (int l = 0; l < 2; l++) {
            Field f = field();
            Games a, b;
            a.set(id, 5);
            b.set(id, 5);
            b.game()->show_at_once();
            Pose p = look({ 0, 0, -10 }, { 60, 0, -14 });
            double t = 0;
            for (int i = 0; i < 4000 && !(a.game()->wave().over() && b.game()->wave().over()); i++) {
                t = i * 0.01;
                p.p.z = -std::min(10.0, t * 5);
                a.game()->step(t, p, f);
                b.game()->step(t, p, f);
            }
            CHECK(a.game()->wave().over() && b.game()->wave().over());
            SceneState st;
            st.look = l ? Look::kLowPoly : Look::kNeon;
            Mesh2D x, y;
            const Pose q = look({ 5, 3, -14 }, a.game()->wave().middle());
            a.game()->draw(t + 9, Pen(f.lens, q, 0.5f, &x), st);
            b.game()->draw(t + 9, Pen(f.lens, q, 0.5f, &y), st);
            CHECK(x.v.size() > 600 && x.v == y.v);
        }
}

int main(int n, char** v) {
    const std::string only = n > 1 ? v[1] : "";
    const struct { const char* name; void (*run)(); } parts[] = { { "wave", wave }, { "worlds", worlds } };
    for (const auto& p : parts) if (only.empty() || only == p.name) p.run();
    if (!fails) std::printf("ar_wave_test: all good\n");
    return fails ? 1 : 0;
}
