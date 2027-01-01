// Host test of the models the graphics chip draws (base/scene3d, render/scene3d_gles, ar/stage), drawn by this
// machine's own GLES with no display: the vertex shader puts every corner where Pen::corner does, whatever the lens;
// what is nearer covers what is farther; a shape cut finer is the same shape. And a world flown through comes to the
// same, whichever way it is drawn.
#include <cmath>
#include <cstdio>
#include <string>

#include "ar/field.hpp"
#include "ar/pose.hpp"
#include "ar/solid.hpp"
#include "ar/stage.hpp"
#include "ar/scene.hpp"
#include "tools/test/ar_world_flight.hpp"
#include "tools/test/surfaceless.hpp"

using namespace ar;

static int fails = 0;
#define CHECK(x) do { if (!(x)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)

// Small squares about places all round, each in a colour of its own, against where the pen has them.
static void places(Surfaceless& s, const Lens& lens, uint32_t seed, bool moved) {
    Rng rng;
    rng.seed(seed);
    Pose p;
    p.att = p.north = p.pos = true;
    p.p = { 812.5, -344.25, -61 };                                 // (far from where the world begins)
    p.q = motion::qmul(from_euler(rng.in(-60, 60), rng.in(-50, 50), rng.in(-180, 180)), camera_mount(25));
    Mesh2D none;
    Stage stage;
    const Pen pen(lens, p, 0.5f, &none);
    stage.look(pen, 0);
    const Vec3 o = moved ? p.p + Vec3{ 3, -2, 1 } : p.p;
    Parts parts(o);
    // A thing turned and twice as large, for the figures of a Draw.
    const Quat turn = from_euler(20, -35, 110);
    const double size = moved ? 2 : 1;
    struct Spot { float u, v; };
    std::vector<Spot> want;
    for (int i = 0; i < 60000 && want.size() < 250; i++) {
        const Vec3 dir = solid::unit({ rng.in(-1, 1), rng.in(-1, 1), rng.in(-1, 1) });
        const double far = std::exp(rng.in(std::log(0.8), std::log(300)));
        const Vec3 w = p.p + dir * far;
        float u, v;
        double d;
        if (!pen.corner(w, &u, &v, &d) || u < 12 || v < 12 || u > lens.w - 12 || v > lens.h - 12) continue;
        bool apart = true;
        for (const Spot& q : want) apart &= std::fabs(q.u - u) > 16 || std::fabs(q.v - v) > 16;
        if (!apart) continue;
        const Vec3 x = solid::unit(solid::cross(dir, Vec3{ 0.3, 0.5, 0.8 })) * (3.0 * d / lens.f), y = solid::cross(dir, x);
        Vec3 q[4] = { w - x - y, w + x - y, w + x + y, w - x + y };
        Vec3 face = dir * -1.0;
        if (moved) {
            for (Vec3& c : q) c = o + rotate(motion::qconj(turn), c - o) * (1 / size);
            face = rotate(motion::qconj(turn), face);
        }
        const int id = (int)want.size() + 1;
        parts.next();
        parts.shape(q, 4, face, { { 1, (float)id / 255.0f, 0 } });
        want.push_back({ u, v });
    }
    parts.close();
    CHECK(want.size() == 250);
    std::vector<int8_t> level(want.size(), 0);
    scene3d::Draw d;
    d.fog = false;
    double m[9];
    motion::qmat(turn, m);
    if (moved) for (int i = 0; i < 9; i++) d.turn[i] = (float)(m[i] * size);
    parts.draw(&stage.list, pen.eye(), level.data(), d);
    CHECK(stage.list.draw.size() == 1);
    stage.list.near_a = 1;
    s.begin();
    s.canvas.models(stage.whole(), s.mvp);
    const std::vector<uint8_t> px = s.pixels();
    double worst = 0, sum = 0;
    int seen = 0;
    for (size_t i = 0; i < want.size(); i++) {
        double x = 0, y = 0;
        int n = 0;
        for (int v = (int)want[i].v - 12; v <= (int)want[i].v + 12; v++)
            for (int u = (int)want[i].u - 12; u <= (int)want[i].u + 12; u++) {
                if (u < 0 || v < 0 || u >= s.w || v >= s.h) continue;
                const uint8_t* c = &px[((size_t)v * s.w + u) * 4];
                if (c[0] > 200 && c[1] == i + 1) { x += u + 0.5; y += v + 0.5; n++; }
            }
        if (n < 4) { std::printf("place %zu is not there\n", i); fails++; continue; }
        const double off = std::hypot(x / n - want[i].u, y / n - want[i].v);
        worst = std::max(worst, off);
        sum += off;
        seen++;
    }
    std::printf("k1 %.2f k2 %.2f%s: %d places, off by %.3f px mean, %.3f most\n", lens.k1, lens.k2, moved ? ", turned" : "", seen, sum / std::max(1, seen), worst);
    CHECK(worst < 1);
}

static void covers(Surfaceless& s) {
    const Lens lens = Lens::fisheye_hfov(s.w, s.h, 128);
    Pose p;
    p.att = p.north = p.pos = true;
    Mesh2D none;
    const Pen pen(lens, p, 0.5f, &none);
    auto middle = [&](Stage& st) {
        s.begin();
        s.canvas.models(st.whole(), s.mvp);
        const std::vector<uint8_t> px = s.pixels();
        const uint8_t* c = &px[((size_t)(s.h / 2) * s.w + s.w / 2) * 4];
        return (c[0] > 100 ? 1 : 0) + (c[1] > 100 ? 2 : 0) + (c[2] > 100 ? 4 : 0);
    };
    const Rgb red{ 1, 0, 0 }, green{ 0, 1, 0 }, blue{ 0, 0, 1 };
    Parts parts(Vec3{});
    auto wall = [&](double off, const Rgb& c, bool away = false, float k = 1) {   // across the lens, so far before it
        const Vec3 m = pen.from_camera({ 0, 0, off }), x = pen.from_camera({ 1, 0, 0 }) * (0.4 * off), y = pen.from_camera({ 0, 1, 0 }) * (0.4 * off);
        const Vec3 q[4] = { m - x - y, m + x - y, m + x + y, m - x + y };
        parts.next();
        const float ks[4] = { k, k, k, k };
        parts.shape(q, 4, m * (away ? 1.0 : -1.0), { c, 1, ks });
    };
    wall(10, red); wall(20, green); wall(5, blue, true); wall(0.3, blue);
    parts.close();
    CHECK(parts.ref(Parts::kLevels - 1)->index.size() > parts.ref(0)->index.size());
    for (int order = 0; order < 2; order++) {        // near then far, and far then near
        Stage st;
        st.look(pen, 0);
        const int8_t one[4] = { 0, Parts::kHidden, 0, 0 }, two[4] = { Parts::kHidden, Parts::kLevels - 1, Parts::kHidden, Parts::kHidden };
        parts.draw(&st.list, pen.eye(), order ? two : one, {});
        parts.draw(&st.list, pen.eye(), order ? one : two, {});
        CHECK(middle(st) == 1);                      // the red one: the blue ones face away, or are too near
        // And what is worked out by hand, behind it and before it.
        for (const double off : { 12.0, 8.0 }) {
            st.solid.clear();
            const Pen loose = pen.onto(&st.solid);
            const Vec3 q[4] = { pen.from_camera({ -3, -3, off }), pen.from_camera({ 3, -3, off }), pen.from_camera({ 3, 3, off }), pen.from_camera({ -3, 3, off }) };
            solid::Paint{ loose, blue, 1 }.shape(q, 4);
            CHECK(st.solid.z.size() == (size_t)st.solid.vertices() && !st.solid.z.empty());
            CHECK(middle(st) == (off > 10 ? 1 : 4));
        }
    }
    // The corners a draw says it has are those it has, also where parts of a run have nothing in them.
    {
        Parts some(Vec3{});
        const Vec3 q[4] = { { 5, 0, 0 }, { 5, 9, 0 }, { 5, 9, 9 }, { 5, 0, 9 } };
        for (int i = 0; i < 9; i++) { some.next(); if (i % 3) some.shape(q, 4, { -1, 0, 0 }, {}); }
        some.next();
        some.close();
        for (int at = 0; at < Parts::kLevels; at++) {
            scene3d::List l;
            const std::vector<int8_t> all((size_t)some.parts(), (int8_t)at);
            some.draw(&l, {}, all.data(), {});
            CHECK(!l.draw.empty());
            for (const scene3d::Draw& d : l.draw)
                for (uint32_t i = d.first; i < d.first + d.count; i++) CHECK(d.model->index[i] >= d.lowest && d.model->index[i] <= d.highest);
        }
    }
    // None of it is left on the chip once nobody has it.
    { Parts gone(Vec3{}); gone.next(); const Vec3 q[3] = { { 5, 0, 0 }, { 5, 1, 0 }, { 5, 0, 1 } }; gone.shape(q, 3, { -1, 0, 0 }, {}); gone.close(); Stage st; st.look(pen, 0); const int8_t l = 0; gone.draw(&st.list, pen.eye(), &l, {}); middle(st); }
    Stage st;
    st.look(pen, 0);
    CHECK(middle(st) == 0);
    // ... nor by an empty picture, which is what the HUD gives when the last game is switched off (OSD::draw_ar): the
    // list of the one before holds them until it is cleared.
    {
        render::Scene3dGles chip;
        Scene sc;
        {
            Parts gone(Vec3{});
            gone.next();
            const Vec3 q[3] = { { 5, 0, 0 }, { 5, 1, 0 }, { 5, 0, 1 } };
            gone.shape(q, 3, { -1, 0, 0 }, {});
            gone.close();
            sc.stage.look(pen, 0);
            const int8_t l = 0;
            gone.draw(&sc.stage.list, pen.eye(), &l, {});
        }
        s.begin();
        chip.draw(sc.stage.whole(), s.mvp);
        CHECK(chip.bytes() > 0);
        sc.clear();
        chip.draw(sc.stage.whole(), s.mvp);
        CHECK(chip.bytes() == 0);
    }
    CHECK(glGetError() == GL_NO_ERROR);
}

// A made-up flight through a world, drawn or not, one way or the other: what it came to.
static std::string flown(GameId id, uint32_t seed, int way, Look look) {
    ar_pilot::WorldFlight fl(id, seed, 60);
    CHECK(fl.up());
    Scene scene;
    scene.stage.on = way == 2;
    SceneState st;
    st.look = look;
    const Lens lens = Lens::fisheye_hfov(1920, 1080, 128);
    long models = 0;
    std::string all;
    for (int i = 0; i < fl.size(); i++) {
        fl.to(i);
        if (way && i % 3 == 0) {
            scene.clear();
            Pen pen(lens, fl.pose(i), 0.5f, &scene.mesh);
            if (way == 2) pen.set_stage(&scene.stage);
            fl.game().draw(fl.time(i), pen, st);
            models += (long)scene.stage.list.draw.size();
        }
        if (i % 500 && i + 1 < fl.size()) continue;
        char line[160];
        if (id == GameId::kCanyon) {
            const Canyon& g = static_cast<const Canyon&>(fl.game());
            std::snprintf(line, sizeof(line), "%d %d %d %d %d %.6f %.6f;", g.score(), g.hits(), g.found(), g.clean_narrows(), g.runs(), g.best_s(), g.done());
        } else {
            const SkyRock& g = static_cast<const SkyRock&>(fl.game());
            std::snprintf(line, sizeof(line), "%d %d %d;", g.score(), g.passed(), g.hits());
        }
        all += line;
    }
    CHECK((models > 0) == (way == 2));
    return all;
}

int main() {
    for (GameId id : { GameId::kSkyRock, GameId::kCanyon })
        for (uint32_t seed : { 3u, 7u }) {
            const std::string was = flown(id, seed, 1, Look::kLowPoly);
            CHECK(flown(id, seed, 2, Look::kLowPoly) == was);
            CHECK(flown(id, seed, 0, Look::kLowPoly) == was);
            if (id == GameId::kSkyRock) CHECK(flown(id, seed, 2, Look::kNeon) == was);
            std::printf("%s\n", was.substr(was.rfind(';', was.size() - 2) + 1).c_str());
        }
    Surfaceless s(1920, 1080);
    if (!s.init()) { std::printf("no GLES with a depth buffer here: not tested\n"); return 0; }
    for (int i = 0; i < 6; i++) {
        Lens l = Lens::fisheye_hfov(s.w, s.h, i % 2 ? 128 : 150);
        l.k1 = i < 2 ? 0 : i < 4 ? -0.06 : 0.04;
        l.k2 = i < 2 ? 0 : i < 4 ? 0.012 : -0.01;
        places(s, l, 7 + (uint32_t)i, i % 2);
    }
    covers(s);
    CHECK(glGetError() == GL_NO_ERROR);
    std::printf(fails ? "FAILED: %d\n" : "ok\n", fails);
    return fails != 0;
}
