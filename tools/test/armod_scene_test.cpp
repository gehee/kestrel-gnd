// Mods whose script has a process of its own (modhost/) and puts models into the world: the goggles' rules for what
// is drawn (armod/scene), whatever the list says; the kit's example, flown; and scripts that do what they must not.
//
//   armod_scene_test            every part
//   armod_scene_test scripts    one of: rules, garbage, scripts, late, example
//
// Everything in it is made up: no flight, no place, nobody's name.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <thread>
#include <unistd.h>

#ifdef __APPLE__
#include <mach-o/dyld.h>
#include "modhost/host.hpp"
#endif
#include "armod/library.hpp"
#include "armod/saves.hpp"
#include "armod/scene.hpp"
#include "armod/script_game.hpp"
#include "armod/unzip.hpp"
#include "tools/test/ar_pilot.hpp"
#include "tools/test/glb_dragon.hpp"

using namespace armod;
using namespace ar;
using ar_pilot::Pilot;

static int fails = 0;
#define CHECK(x) do { if (!(x)) { std::printf("  %s:%d: %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)
static bool has(const std::string& s, const std::string& w) { return s.find(w) != std::string::npos; }

static Field field() {
    Field f;
    f.known = true;
    f.radius = f.limit = 120;
    return f;
}
static const Lens lens = Lens::fisheye_hfov(1280, 720, 150);

// A cube, a metre a side, about its own middle or standing on it.
static void cube(ModScene* s, unsigned id, float up = 0) {
    std::vector<wire::Vertex> v;
    std::vector<uint32_t> ix;
    for (int a = 0; a < 3; a++)
        for (int side = 0; side < 2; side++) {
            const uint32_t at = (uint32_t)v.size();
            for (int k = 0; k < 4; k++) {
                wire::Vertex q;
                std::memset(&q, 0, sizeof(q));
                q.p[a] = side ? 0.5f : -0.5f;
                q.p[(a + 1) % 3] = k == 1 || k == 2 ? 0.5f : -0.5f;
                q.p[(a + 2) % 3] = k >= 2 ? 0.5f : -0.5f;
                q.p[2] -= up;
                std::memset(q.c, 255, 4);
                v.push_back(q);
            }
            for (uint32_t k : { 0u, 1u, 2u, 0u, 2u, 3u }) ix.push_back(at + (side ? k : (k ? 4 - k : 0)));
        }
    std::memcpy(s->shared()->window, v.data(), v.size() * sizeof(v[0]));
    std::memcpy(s->shared()->window + v.size() * sizeof(v[0]), ix.data(), ix.size() * 4);
    std::string why;
    const std::string n = std::to_string(id);
    CHECK(s->take_piece("part " + n + " 0 -1 0 24 36", &why) && s->take_piece("done " + n, &why));
}
static wire::Item item(uint32_t id, const Vec3& p, float size, uint32_t flags = 0) {
    wire::Item i;
    std::memset(&i, 0, sizeof(i));
    i.id = id;
    i.model = 1;
    i.flags = flags;
    i.pos[0] = (float)p.x; i.pos[1] = (float)p.y; i.pos[2] = (float)p.z;
    i.turn[0] = 1;
    i.size = size;
    i.alpha = i.tint[0] = i.tint[1] = i.tint[2] = 1;
    return i;
}
// A plate a metre wide that hangs on one joint: at 0, and played up and down 10 m in "clip 1" (31 frames, a second).
static void lift(ModScene* s, unsigned id) {
    wire::Vertex v[3];
    wire::Skin k[3];
    std::memset(v, 0, sizeof(v));
    std::memset(k, 0, sizeof(k));
    v[1].p[1] = 1; v[2].p[2] = -1;
    for (auto& x : k) x.w[0] = 255;
    const uint32_t ix[3] = { 0, 1, 2 };
    uint8_t* w = s->shared()->window;
    std::memcpy(w, v, sizeof(v)); std::memcpy(w + sizeof(v), ix, sizeof(ix)); std::memcpy(w + sizeof(v) + sizeof(ix), k, sizeof(k));
    std::string why;
    const std::string n = std::to_string(id);
    CHECK(s->take_piece("part " + n + " 0 -1 20 3 3", &why));
    float* f = (float*)w;
    for (int i = 0; i < 32; i++) for (int c = 0; c < 12; c++) f[12 * i + c] = c % 5 == 0 ? 1.f : c == 11 && i ? -(float)(i - 1) / 3 : 0.f;
    const wire::Clip c{ 1, 31 };
    std::memcpy(w + 32 * 48, &c, sizeof(c));
    CHECK(s->take_piece("anim " + n + " 1 32 1", &why) && s->take_piece("done " + n, &why));
}
static wire::Copy copy(const Vec3& p) {
    wire::Copy c;
    std::memset(&c, 0, sizeof(c));
    c.pos[0] = (float)p.x; c.pos[1] = (float)p.y; c.pos[2] = (float)p.z;
    c.turn[0] = 32767;
    c.size = 1;
    c.tint[0] = c.tint[1] = c.tint[2] = 64;
    c.tint[3] = 255;
    return c;
}
static void publish(ModScene* s, double t, const std::vector<wire::Item>& all, const std::vector<wire::Copy>& copies = {}) {
    const uint32_t n = s->shared()->newest.load() + 1;
    wire::Slot& o = s->shared()->slot[(n - 1) % wire::kSlots];
    o.t = t;
    o.n = (uint32_t)all.size();
    if (!all.empty()) std::memcpy(o.item, all.data(), all.size() * sizeof(all[0]));
    o.copies = (uint32_t)copies.size();
    if (!copies.empty()) std::memcpy((void*)o.copy, copies.data(), copies.size() * sizeof(copies[0]));
    s->shared()->newest.store(n);
}

static void rules() {
    ModScene s;
    std::string why;
    CHECK(s.memory() >= 0);
    // Pieces that are none.
    for (const char* bad : { "image 1 0 3 4", "image 1 0 2048 4", "image 0 0 4 4", "image 200 0 4 4", "image 1 1 4 4", "part 1 0 0 0 3 3", "part 1 3 -1 0 3 3", "part 1 0 -1 0 2 3", "part 1 0 -1 0 3 4",
                             "part 1 0 -1 99 3 3", "part 1 0 -1 0 70000 3", "part 1 0 -1 0 4000000000 3", "done 1", "done 7", "what", "", "part 1 0 -1 0 3 3 9" })
        CHECK(!s.take_piece(bad, &why));
    const uint32_t beyond[3] = { 0, 1, 3 };
    std::memset(s.shared()->window, 0, 1000);
    std::memcpy(s.shared()->window + 3 * sizeof(wire::Vertex), beyond, sizeof(beyond));
    CHECK(!s.take_piece("part 1 0 -1 0 3 3", &why) && has(why, "corner that is not there"));
    ModScene o;
    cube(&o, 1);
    CHECK(!o.take_piece("done 1", &why));
    Mesh2D mesh;
    Pilot q;
    q.p = { 0, 0, -10 };
    q.tilt = 0;
    const Pen pen(lens, q.pose(), 0.5f, &mesh);
    double t = 1;
    const auto one = [&](const wire::Item& i) { o.clear(); publish(&o, t += 1, { i }); o.take(t); return o.place(t, pen); };
    // It is where it was put, and what goes out of the picture is not drawn.
    auto p = one(item(1, { 20, 0, -10 }, 2));
    CHECK(p.size() == 1 && std::fabs(p[0].dist - 20) < 1e-6 && p[0].alpha == 1);
    CHECK(one(item(1, { -20, 0, -10 }, 2)).empty());
    // Figures that are none.
    for (int k = 0; k < 5; k++) {
        wire::Item i = item(1, { 20, 0, -10 }, 2);
        if (k == 0) i.pos[0] = NAN; else if (k == 1) i.size = INFINITY; else if (k == 2) i.turn[0] = 0; else if (k == 3) i.model = 9; else i.pos[2] = 1e9f;
        const int was = o.refused();
        CHECK(one(i).empty() && o.refused() == was + 1);
    }
    // Where a thing is, is the mod's to say: a target too, low, high or far out.
    p = one(item(1, { 20, 0, -0.5 }, 2, wire::kTarget));
    CHECK(p.size() == 1 && std::fabs(p[0].pos.z + 0.5) < 1e-6 && p[0].target && p[0].alpha == 1);
    p = one(item(1, { 60, 0, -118 }, 2, wire::kTarget));
    CHECK(p.empty() || std::fabs(p[0].pos.z + 118) < 1e-4);
    CHECK(one(item(2, { 400, 0, -10 }, 9, wire::kTarget)).size() == 1);
    // An arrow goes to the first target; one that is a dot has none, and one held to the view is no target.
    Vec3 to[4];
    publish(&o, t += 1, { item(1, { 20, 0, -10 }, 2, wire::kTarget | wire::kDot), item(2, { 30, 0, -10 }, 2, wire::kTarget), item(3, { 1, 0, 0 }, 2, wire::kTarget | wire::kInView) });
    o.take(t);
    CHECK(o.targets(to, 4) == 2 && o.targets(to, 4, true) == 1 && std::fabs(to[0].x - 30) < 1e-6);
    // Held to the view: ahead of the camera, wherever that looks.
    Pilot turned;
    turned.p = { 5, 6, -7 };
    turned.yaw = 90;
    turned.tilt = 0;
    publish(&o, t += 1, { item(3, { 4, 1, 0.5 }, 1, wire::kInView) });
    o.take(t);
    { Mesh2D m2; const auto v = o.place(t, Pen(lens, turned.pose(), 0.5f, &m2));
      CHECK(v.size() == 1 && std::fabs(v[0].pos.x - 4) < 0.01 && std::fabs(v[0].pos.y - 10) < 0.01 && std::fabs(v[0].pos.z + 6.5) < 0.01); }
    // Words over a thing: their letters are ours whatever was sent.
    wire::Item w = item(1, { 20, 0, -10 }, 2);
    std::memcpy(w.label, "GATE 1", 7);
    w.label_px = 40;
    w.label_alpha = 1;
    w.label_tint[0] = 1;
    wire::Item junk = item(2, { 22, 1, -10 }, 2);
    std::memset(junk.label, 0xff, sizeof(junk.label));
    junk.label_px = junk.label_alpha = NAN;
    publish(&o, t += 1, { w, junk });
    o.take(t);
    { Scene words; o.labels(t, pen, &words);
      CHECK(words.labels >= 1 && !std::strcmp(words.label[0].text, "GATE 1") && words.label[0].size == 40);
      for (int i = 0; i < words.labels; i++) { CHECK(std::isfinite(words.label[i].size) && std::strlen(words.label[i].text) < sizeof(words.label[i].text)); for (const char* c = words.label[i].text; *c; c++) CHECK(*c >= 32 && *c < 127); } }
    // The list is late: things go on a quarter of a second, and stand.
    wire::Item goes = item(5, { 20, 0, -10 }, 2);
    goes.vel[0] = 10;
    publish(&o, t += 1, { goes });
    o.take(t);
    CHECK(std::fabs(o.place(t + 0.1, pen)[0].pos.x - 21) < 1e-3 && std::fabs(o.place(t + 9, pen)[0].pos.x - 22.5) < 1e-3);
    // How much of the view it covers is measured, and nothing is done about it.
    double middle = 0;
    p = one(item(1, { 6, 0, -10 }, 1));
    CHECK(p.size() == 1 && p[0].alpha == 1 && o.cover(pen, &middle) < 0.05);
    p = one(item(1, { 14, 0, -10 }, 20));
    CHECK(p.size() == 1 && o.cover(pen, &middle) > 0.35 && middle > 0.8 && p[0].alpha == 1);
    std::vector<wire::Item> many;
    o.hide(true);
    CHECK(one(item(1, { 20, 0, -10 }, 2)).empty());
    o.hide(false);
    // Too many triangles: the nearest are drawn.
    many.clear();
    for (int i = 0; i < 1000; i++) many.push_back(item((uint32_t)i + 1, { 60 + i * 0.1, (i % 40) - 20.0, -10 }, 0.5f));
    publish(&o, t += 1, many);
    o.take(t);
    int tri = 0;
    for (const auto& x : o.place(t, pen)) tri += x.model->triangles[x.level];
    CHECK(tri > 0 && tri <= ModScene::kMostTriangles);
    o.draw_flat(o.place(t, pen), pen);
    CHECK(!mesh.v.empty());
}

// Step two of what a mod can do: crowds, shapes made in flight, animations, looks of its own.
static void more() {
    ModScene s;
    std::string why;
    cube(&s, 1);
    lift(&s, 2);
    // Animations that are none.
    for (const char* bad : { "anim 1 1 2 1", "anim 9 1 2 1", "anim 2 1 2 1" }) CHECK(!s.take_piece(bad, &why));
    const auto boned = [&](const char* anim, int joint, int weight, float at, uint32_t first, uint32_t count) {
        ModScene m;
        wire::Vertex v[3];
        std::memset(v, 0, sizeof(v));
        v[1].p[1] = 1; v[2].p[2] = -1;
        const uint32_t ix[3] = { 0, 1, 2 };
        wire::Skin k[3];
        std::memset(k, 0, sizeof(k));
        for (auto& x : k) { x.j[0] = (uint8_t)joint; x.w[0] = (uint8_t)weight; }
        uint8_t* w = m.shared()->window;
        std::memcpy(w, v, sizeof(v)); std::memcpy(w + sizeof(v), ix, sizeof(ix)); std::memcpy(w + sizeof(v) + sizeof(ix), k, sizeof(k));
        if (!m.take_piece("part 1 0 -1 16 3 3", &why)) return false;
        std::memset(w, 0, 4096);
        for (int i = 0; i < 12; i++) ((float*)w)[i] = i % 5 == 0 ? at : 0;
        const wire::Clip c{ first, count };
        std::memcpy(w + 48, &c, sizeof(c));
        return m.take_piece(anim, &why) && m.take_piece("done 1", &why);
    };
    CHECK(boned("anim 1 1 1 1", 0, 255, 1, 0, 1));
    CHECK(!boned("anim 1 1 1 1", 1, 255, 1, 0, 1) && has(why, "hangs on nothing"));
    CHECK(!boned("anim 1 1 1 1", 0, 254, 1, 0, 1) && has(why, "hangs on nothing"));
    CHECK(!boned("anim 1 1 1 1", 0, 255, NAN, 0, 1) && !boned("anim 1 1 1 1", 0, 255, 1, 1, 1) && !boned("anim 1 1 1 1", 0, 255, 1, 0xffffffff, 2) && !boned("anim 1 1 1 1", 0, 255, 1, 0, 0));
    CHECK(!boned("anim 1 65 1 1", 0, 255, 1, 0, 1) && !boned("anim 1 1 1025 1", 0, 255, 1, 0, 1) && !boned("anim 1 1 1 33", 0, 255, 1, 0, 1) && !boned("anim 1 0 1 1", 0, 255, 1, 0, 1));
    { ModScene m; std::memset(m.shared()->window, 0, 4096); wire::Skin k[3]; std::memset(k, 0, sizeof(k)); for (auto& x : k) x.w[0] = 255; uint32_t ix[3] = { 0, 1, 2 };
      std::memcpy(m.shared()->window + 84, ix, 12); std::memcpy(m.shared()->window + 96, k, sizeof(k));
      CHECK(m.take_piece("part 1 0 -1 16 3 3", &why) && !m.take_piece("done 1", &why)); }   // (bones, and nothing they do)

    // Shaders: their text looked at here too, in turn, with a picture there is.
    const std::string look = "vec4 color(vec2 uv, vec3 normal, float time) { vec4 c = base * glow; for (int i = 0; i < 8; i++) { c = c * 1.01 + 0.001; } return c; }", loop = "vec4 color(vec2 uv, vec3 normal, float time) { while (true) {} return base; }";
    const auto shader = [&](const std::string& text, const std::string& line) { std::memcpy(s.shared()->window, text.data(), text.size()); return s.take_piece(line, &why); };
    const std::string n = std::to_string(look.size());
    CHECK(!shader(look, "shader 2 0 0 0 " + n + " 0 glow:1") && !shader(look, "shader 1 7 0 0 " + n + " 0 glow:1") && !shader(look, "shader 1 0 99 0 " + n + " 0 glow:1") && !shader(look, "shader 1 0 nan 0 " + n + " 0 glow:1")
          && !shader(look, "shader 1 0 0 2 " + n + " 0 glow:1") && !shader(look, "shader 1 0 0 0 99999 0 glow:1") && !shader(look, "shader 1 0 0 0 0 0 glow:1") && !shader(look, "shader 1 0 0 0 " + n + " 0 glow:1 x") && !shader(look, "shader 1 0 0 0 " + n + " 0 glow:9"));
    CHECK(!shader(loop, "shader 1 0 0 0 " + std::to_string(loop.size()) + " 0 -") && has(why, "pixel: line 1"));
    CHECK(shader(look, "shader 1 0 0 0 " + n + " 0 glow:1"));
    const std::string shape = "vec3 shape(vec3 pos, vec3 normal, float time) { return pos; }";
    CHECK(shader(shape, "shader 2 0 3 0 0 " + std::to_string(shape.size()) + " -"));

    // Shapes: before the flight and in it.
    const auto mesh = [&](const char* line, float size, uint32_t last = 2) {
        wire::Vertex v[3];
        std::memset(v, 0, sizeof(v));
        v[1].p[1] = size; v[2].p[2] = -size;
        const uint32_t ix[3] = { 0, 1, last };
        std::memcpy(s.shared()->window, v, sizeof(v)); std::memcpy(s.shared()->window + sizeof(v), ix, sizeof(ix));
        return s.take_piece(line, &why);
    };
    CHECK(mesh("mesh 5 -1 4 3 3", 1) && s.models().at(5).mesh);
    CHECK(!mesh("mesh 1 -1 4 3 3", 1) && !mesh("mesh 5 9 4 3 3", 1) && !mesh("mesh 5 1 4 3 3", 1) && !mesh("mesh 5 -2 4 3 3", 1) && !mesh("mesh 5 -1 20 3 3", 1) && !mesh("mesh 200 -1 4 3 3", 1) && !mesh("mesh 5 -1 4 9001 3", 1) && !mesh("mesh 5 -1 4 3 9003", 1));
    CHECK(!mesh("mesh 5 -1 4 3 3", NAN) && !mesh("mesh 5 -1 4 3 3", 1, 3) && std::fabs(s.models().at(5).edge[0] - std::sqrt(2)) < 1e-5);   // (and the one before is still there)
    s.complete();
    const size_t bytes = s.bytes();
    CHECK(!s.take_piece("part 7 0 -1 0 3 3", &why) && !shader(look, "shader 3 0 0 0 " + n + " 0 glow:1"));
    CHECK(mesh("mesh 5 -1 4 3 3", 3) && std::fabs(s.models().at(5).edge[0] - 3 * std::sqrt(2)) < 1e-5 && mesh("mesh 6 -1 4 3 3", 1) && s.bytes() == bytes + 96);
    int went = 0;                                      // (its memory is as large as it says; so much in one picture)
    std::vector<uint8_t> big(9000 * 28 + 9000 * 4, 0);
    for (int i = 0; i < 9000; i++) { const uint32_t k = (uint32_t)i; const float x = (float)(i % 7); std::memcpy(&big[(size_t)i * 28 + 4 * (i % 3)], &x, 4); std::memcpy(&big[9000 * 28 + (size_t)i * 4], &k, 4); }
    std::this_thread::sleep_for(std::chrono::milliseconds(6));
    std::memcpy(s.shared()->window, big.data(), big.size());
    const double began = Process::now_ms();
    for (int i = 0; i < 20; i++) went += s.take_piece("mesh 7 -1 4 9000 9000", &why);
    const double took = Process::now_ms() - began;      // (a slow computer: more than one picture's worth of time)
    CHECK(went >= 2 && ((went < 20 && has(why, "too many shapes")) || took > 16));
    std::this_thread::sleep_for(std::chrono::milliseconds(6));
    CHECK(mesh("mesh 7 -1 4 3 3", 1) && s.bytes() == bytes + 192);

    Mesh2D flat;
    Pilot q;
    q.p = { 0, 0, -10 };
    q.tilt = 0;
    const Pen pen(lens, q.pose(), 0.5f, &flat);
    double t = 1;
    // A crowd: each where it is, those with wrong figures left out, none of it a target.
    wire::Item c = item(1, { 0, 0, 0 }, 2, wire::kTarget);
    std::vector<wire::Copy> many;
    for (int i = 0; i < 300; i++) many.push_back(copy({ 30.0 + i % 20, (double)(i / 20) - 8, -10 }));
    c.first = 0;
    c.many = 300;
    many[3].pos[0] = NAN; many[4].size = 0; many[5].turn[0] = 0; many[6].pos[2] = 1e9f;
    many[0].size = 1.5f; many[0].tint[0] = 128; many[0].tint[3] = 51; many[0].vel[0] = -10;
    publish(&s, t, { c }, many);
    s.take(t);
    CHECK(s.copies() == 296 && s.refused() == 4);
    Vec3 at[4];
    CHECK(s.targets(at, 4) == 0);
    auto p = s.place(t + 0.1, pen);
    int first = 0;
    for (const auto& x : p) if (std::fabs(x.size - 3) < 1e-6) { first++; CHECK(std::fabs(x.pos.x - 29) < 0.01 && std::fabs(x.tint[0] - 2) < 1e-6 && std::fabs(x.alpha - 0.2) < 0.01); }
    CHECK(p.size() == 296 && first == 1 && !p[0].target);
    for (const auto& w : { std::make_pair(0u, 301u), std::make_pair(300u, 1u), std::make_pair(5u, 0xffffffffu), std::make_pair(0xffffffffu, 2u) }) {
        c.first = w.first; c.many = w.second;
        publish(&s, t += 1, { c }, many);
        const int was = s.refused();
        s.take(t);
        CHECK(s.copies() == 0 && s.refused() == was + 1 && s.place(t, pen).empty());
    }
    // (three that all want the same two thousand: no more than the list can hold)
    c.first = 0; c.many = 2000;
    many.assign(2000, copy({ 30, 0, -10 }));
    publish(&s, t += 1, { c, c, c }, many);
    s.take(t);
    CHECK(s.copies() == wire::kMostCopies);
    // (and a thousand crowds of the same two thousand copies, none of them right: each copy is looked at once, not a
    // thousand times by the thread that draws)
    {
        const int was = s.refused();
        publish(&s, t += 1, std::vector<wire::Item>(1000, c), std::vector<wire::Copy>(2000, copy({ NAN, 0, 0 })));
        const double t0 = Process::now_ms();
        s.take(t);
        std::printf("  a thousand crowds of two thousand broken copies: %.2f ms\n", Process::now_ms() - t0);
        CHECK(s.copies() == 0 && s.refused() - was <= 2000 + 1000);
    }
    // It counts as one piece to draw, however many: 1000 of them and a hundred others.
    std::vector<wire::Item> all;
    for (int i = 0; i < 100; i++) all.push_back(item((uint32_t)i + 10, { 40, i * 0.5 - 25, -10 }, 0.5f));
    c.many = 1000;
    all.push_back(c);
    for (int i = 0; i < 1000; i++) many[(size_t)i] = copy({ 40.0 + i % 40, (double)(i / 40) - 12, -12 });
    publish(&s, t += 1, all, many);
    s.take(t);
    CHECK(s.place(t, pen).size() == 1100 && s.left_out() == 0);

    // What plays: where it is in it at the picture's time, not only at the list's.
    wire::Item a = item(1, { 60, 0, -10 }, 1);
    a.model = 2;
    a.clip = 1;
    a.clip_rate = 1;
    a.clip_at = 0.5f;
    const auto frame = [&](double late) { publish(&s, t += 1, { a }); s.take(t); const auto& o = s.place(t + late, pen); return o.size() == 1 ? o[0].frame[0] + (o[0].frame[1] - o[0].frame[0]) * (double)o[0].mix : -1; };
    CHECK(std::fabs(frame(0) - 16) < 1e-3 && std::fabs(frame(0.1) - 19) < 1e-3);
    a.clip_at = 0.95f;
    CHECK(std::fabs(frame(0.2) - 31) < 1e-3);          // (it stays at its last)
    a.flags = wire::kLoop;
    CHECK(std::fabs(frame(0.2) - 5.5) < 1e-3);
    a.clip_rate = -1; a.clip_at = 0.1f;
    CHECK(std::fabs(frame(0.2) - 28) < 1e-3);
    a.clip_rate = 1e30f; CHECK(frame(0.2) >= 1);
    a.clip_at = NAN; CHECK(frame(0) == 0);
    a.clip = 2; a.clip_at = 0; CHECK(frame(0) == 0);
    a.clip = 0; CHECK(frame(0) == 0);
    CHECK(s.models().at(2).radius > 9);                // (whatever it plays, it is in there)

    // A look: its figures as they came, none that is no number; one that is not there is the goggles' own.
    wire::Item l = item(1, { 20, 0, -10 }, 2);
    l.shader = 1;
    l.value[0] = 0.8f; l.value[1] = NAN; l.value[2] = 1e30f;
    publish(&s, t += 1, { l });
    s.take(t);
    p = s.place(t, pen);
    CHECK(p.size() == 1 && p[0].look && p[0].value[0] == 0.8f && p[0].value[1] == 0 && p[0].value[2] == 1e6f);
    l.shader = 9;
    publish(&s, t += 1, { l });
    s.take(t);
    CHECK(s.place(t, pen).size() == 1 && !s.place(t, pen)[0].look);
    // One that costs much: what is over the time a picture has for it is drawn without.
    all.clear();
    for (int i = 0; i < 40; i++) { all.push_back(item((uint32_t)i + 1, { 6.0 + 0.2 * i, 0, -10 }, 6)); all.back().shader = 1; }
    publish(&s, t += 1, all);
    s.take(t);
    p = s.place(t, pen);
    int own = 0;
    for (const auto& x : p) own += x.look != nullptr;
    std::printf("  a costly look: %d things have it, %d of %zu do without\n", own, s.plain(), p.size());
    CHECK(s.plain() > 0 && own > 0 && own + s.plain() == (int)p.size() && p[0].look);
    s.draw_flat(p, pen);
    CHECK(!flat.v.empty());
}

// Another process writes what it likes, when it likes: nothing here may fall over it, or draw what it must not.
static void garbage() {
    ModScene s;
    cube(&s, 1, 0.5f);
    lift(&s, 2);
    std::atomic<bool> stop{ false };
    std::thread bad([&] {
        std::mt19937 r(7);
        while (!stop) {
            wire::Slot& o = s.shared()->slot[r() % wire::kSlots];
            volatile uint32_t* w = (volatile uint32_t*)&o;
            for (int k = 0; k < 300; k++) w[r() % (sizeof(o) / 4)] = r() % 3 ? r() : 0x3f800000u + (r() & 0xffffff);
            for (int k = 0; k < 40; k++) { const wire::Item i = item(r() % 50, { (double)(r() % 300) - 150, (double)(r() % 300) - 150, -(double)(r() % 90) }, (float)(r() % 200) / 7, r() % 4); std::memcpy((void*)&o.item[r() % 100], &i, sizeof(i)); }
            for (int k = 0; k < 200; k++) o.copy[r() % 400] = copy({ (double)(r() % 200) - 100, (double)(r() % 200) - 100, -(double)(r() % 90) });
            for (int k = 0; k < 6; k++) { wire::Item i = item(100 + r() % 9, { 0, 0, 0 }, 2, r() % 8); i.model = 1 + r() % 2; i.first = r() % 200; i.many = r() % 4 ? r() % 200 : r(); i.clip = r() % 3; i.clip_at = (float)(r() % 9); i.clip_rate = 1; std::memcpy((void*)&o.item[r() % 100], &i, sizeof(i)); }
            o.copies = r() % 5 ? 400 : r();
            o.n = r() % 5 ? r() % 200 : r();
            o.t = r() % 2 ? 1e300 : 5;
            s.shared()->newest = r() % 9 ? s.shared()->newest + 1 : r();
        }
    });
    Pilot q;
    q.p = { 0, 0, -10 };
    int seen = 0;
    bool ok = true;
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(4);
    for (int n = 0; std::chrono::steady_clock::now() < until; n++) {
        Mesh2D mesh;
        const Pen pen(lens, q.pose(), 0.5f, &mesh);
        const double t = 5 + n * 0.01;
        s.take(t);
        int tri = 0;
        const auto& all = s.place(t, pen);
        for (const auto& p : all) {
            tri += p.model->triangles[p.level];
            ok = ok && std::isfinite(p.pos.x + p.pos.y + p.pos.z) && p.alpha >= 0 && p.alpha <= 1;
        }
        ok = ok && tri <= ModScene::kMostTriangles && s.count() <= wire::kMostItems;
        if (n % 8 == 0) s.draw_flat(all, pen);
        for (float v : mesh.v) ok = ok && std::isfinite(v);
        seen += !all.empty();
    }
    stop = true;
    bad.join();
    CHECK(ok);
    CHECK(seen > 50);
}

static std::shared_ptr<Package> mod(const std::string& script, std::vector<ZipFile> more = {}) {
    more.push_back({ "mod.json", "{\"format\":1,\"kind\":\"ar-game\",\"id\":\"scene-test\",\"name\":\"SCENE TEST\",\"version\":\"1.0.0\",\"author\":\"Nobody\",\"licence\":\"MIT\",\"engine\":\"luau\",\"api\":\"2.0\","
                                "\"devices\":[\"soc:rk3568\"],\"plays\":[\"gps\",\"indoor\"],\"uses\":[\"sound\"],\"best\":{\"unit\":\"POINTS\",\"one\":\"POINT\"}}" });
    more.push_back({ "main.luau", script });
    auto p = std::make_shared<Package>();
    std::string why;
    if (!make_package(more, PackageLimits(), p.get(), &why)) { std::printf("  %s\n", why.c_str()); fails++; }
    return p;
}
static std::string cube_glb() {
    glb::Maker m;
    const double a[3] = { -0.5, 0, -0.5 }, b[3] = { 0.5, 1, 0.5 };
    m.box(a, b, m.material({ 1, 0.5, 0.2, 1 }));
    return m.file();
}
static ProgramRun patient() {
    ProgramRun r;
    r.all_walls = false;
    r.wait_load = true;
    r.box.answer_ms = 2000;
    r.box.late_s = 4;
    return r;
}
struct Result { std::string stop, title, log, walls; Vm::Why why = Vm::kRunning; double slowest = 0, at = 0; int things = 0; };
static Result fly(const std::shared_ptr<Package>& p, double secs, const ProgramRun& run, bool draws = false) {
    Result o;
    ScriptGame g(p, VmLimits(), run);
    g.keep_log(true, 400);
    Pilot q;
    Field f = field();
    GameText said;
    while (q.t < secs && !g.stopped()) {
        q.to(q.t < 3 ? Vec3{ 0, 0, -10 } : Vec3{ 40, 0, -12 }, 8);
        f.flown.add(q.p);
        const double t0 = Process::now_ms();
        static_cast<Game&>(g).step(q.t, q.pose(), f);
        if (draws) { Mesh2D mesh; static_cast<const Game&>(g).draw(q.t, Pen(lens, q.pose(), 0.5f, &mesh), SceneState()); }
        o.slowest = std::max(o.slowest, Process::now_ms() - t0);
        if (run.box.answer_ms < 100) std::this_thread::sleep_for(std::chrono::milliseconds(8));   // (as pictures come)
        if (g.scene()) o.things = std::max(o.things, g.scene()->count());
    }
    static_cast<const Game&>(g).text(q.t, true, &said);
    o.title = said.title;
    o.walls = g.walls();
    o.at = q.t;
    o.why = g.vm().why();
    o.stop = g.stopped() ? g.vm().why_text() : "";
    for (const std::string& l : g.log()) o.log += l + "\n";
    return o;
}

static void scripts() {
    const std::vector<ZipFile> with = { { "assets/cube.glb", cube_glb() }, { "assets/dragon.glb", glb::Dragon().file() }, { "util.luau", "return { two = 2 }" } };
    const std::string head = "local cube = assets.model(\"assets/cube.glb\")\nlocal mode = {}\n";
    struct Bad { const char* body; const char* says; };
    const Bad all[] = {
        { "function mode.update() error(\"mine\") end return mode", "main.luau:3: mine" },
        { "function mode.update() hud.flash(1, 2, 3) end return mode", "main.luau:3: hud.flash" },
        { "function mode.updaet() end return mode", "Did you mean" },
        { "return 5", "return mode" },
        { "function mode.miss() end return mode", "never call" },
        { "function mode.start() assets.model(\"assets/cube.glb\") assets.model(\"assets/other.glb\") end return mode", "files are read as the script is read" },
        { "assets.model(\"assets/no.glb\") return mode", "Its files: assets/cube.glb, assets/dragon.glb" },
        { "function mode.start() scene.add(cube, {place={at=vector.create(1,2,3)}, colour=1}) end return mode", "no option \"colour\"" },
        { "function mode.start() scene.add(cube, {}) end return mode", "\"place\" is missing" },
        { "function mode.start() scene.add(cube, {place={at=vector.create(0/0,2,3)}}) end return mode", "no place" },
        { "function mode.start() scene.add(cube, {place={ahead={40}}}) end return mode", "ahead" },
        { "function mode.start() local a = scene.add(cube, {place={at=vector.create(0,30,10)}}) a.speed = 3 end return mode", "thing.data" },
        { "function mode.start() local a = scene.add(cube, {place={at=vector.create(0,30,10)}}) a.size = 0/0 end return mode", "\"size\" is from" },
        { "function mode.start() for i = 1, 2000 do scene.add(cube, {place={at=vector.create(0,30,10)}}) end end return mode", "the most there can be" },
        { "local t = {} function mode.update() for i = 1, 1e6 do t[#t+1] = {i} end end return mode", "memory" },
        { "function mode.update() while true do end end return mode", "took too long" },
        { "function mode.update() local s = string.rep(\"a\", 1000) for i = 1, 20 do s = s .. s end end return mode", "memory" },
        { "function mode.update() local function f() return f() + 1 end f() end return mode", "overflow" },
        { "function mode.update() world.add(\"ring\", {}) end return mode", "attempt to index nil with 'add'" },
        { "function mode.start() scene.add(cube, {place={at=vector.create(0,30,10)}, through=\"wide\"}) end return mode", "through" },
        { "function mode.start() scene.add(cube, {place={at=vector.create(0,30,10)}, target=\"far\"}) end return mode", "\"dot\"" },
        { "function mode.start() scene.add(cube, {place={at=vector.create(0,30,10)}, label={}}) end return mode", "\"label\" is a text" },
        { "function mode.start() scene.ray(1, 2) end return mode", "scene.ray" },
        { "function mode.start() scene.near(vector.zero, -1) end return mode", "scene.near" },
        { "function mode.start() view.at(7, 7, 1) end return mode", "view.at" },
        { "function mode.start() field.inside(3) end return mode", "field.inside" },
        { "function mode.update() drone.speed = 4 end return mode", "readonly" },
        { "function mode.update() string.rep = nil end return mode", "readonly" },
        { "os.exit() return mode", "'exit'" },
        { "require(\"nothing\") return mode", "nothing.luau" },
        { "function mode.start() scene.add(cube, {place={at=vector.create(0,30,10)}}):play(\"fly\") end return mode", "Its animations: none" },
        { "local d = assets.model(\"assets/dragon.glb\") function mode.start() scene.add(d, {place={at=vector.create(0,30,10)}}):play(\"swim\") end return mode", "Its animations: fly, glide" },
        { "local d = assets.model(\"assets/dragon.glb\") function mode.start() scene.add(d, {place={at=vector.create(0,30,10)}}):play(\"fly\", {lop=true}) end return mode", "no option \"lop\"" },
        { "function mode.start() scene.many(cube, 2001) end return mode", "2000 in all crowds together" },
        { "function mode.start() scene.many(cube, 0) end return mode", "scene.many" },
        { "function mode.start() scene.many(cube, 5):put(6, vector.create(1,2,3)) end return mode", "no number 6 in this crowd: 1 to 5" },
        { "function mode.start() scene.many(cube, 5):put(1) end return mode", "pos" },
        { "function mode.start() scene.many(cube, 5).pos = 3 end return mode", "For one of it" },
        { "function mode.start() scene.many(cube, 5, {target=true}) end return mode", "no option \"target\"" },
        { "assets.mesh({vector.create(0,0,0), vector.create(1,0,0)}, {1,2,3}) return mode", "three or more" },
        { "assets.mesh({vector.create(0,0,0), vector.create(1,0,0), vector.create(0,0,1)}, {1,2,4}) return mode", "names corner 4, and there are 3" },
        { "assets.mesh({vector.create(0,0,0), vector.create(1,0,0), vector.create(0,0,1)}, {1,2}) return mode", "three corner numbers" },
        { "assets.mesh({vector.create(0,0,0), vector.create(0/0,0,0), vector.create(0,0,1)}, {1,2,3}) return mode", "number 2 is no vector" },
        { "assets.mesh({vector.create(0,0,0), vector.create(0,0,0), vector.create(0,0,0)}, {1,2,3}) return mode", "in one place" },
        { "assets.mesh({vector.create(0,0,0), vector.create(1,0,0), vector.create(0,0,1)}, {1,2,3}, {colors={}, color=1}) return mode", "no option \"color\"" },
        { "assets.mesh({vector.create(0,0,0), vector.create(1,0,0), vector.create(0,0,1)}, {1,2,3}, {uv={vector.create(0,0,0)}}) return mode", "\"uv\" has 1 vectors for 3 corners" },
        { "cube:change({}) return mode", "\"change\"" },
        { "function mode.start() assets.shader({pixel=\"x\"}) end return mode", "as the script is read" },
        { "assets.shader({}) return mode", "\"pixel\"" },
        { "assets.shader({pixel=\"vec4 color(vec2 uv, vec3 normal, float time) {\\n while (true) {}\\n return base; }\"}) return mode", "pixel: line 2" },
        { "assets.shader({pixel=\"vec4 color(vec2 uv, vec3 normal, float time) { return base; }\", values={time=1}}) return mode", "values" },
        { "assets.shader({pixel=\"vec4 color(vec2 uv, vec3 normal, float time) { return base; }\", image=\"assets/cube.glb\"}) return mode", "picture" },
        { "local l = assets.shader({pixel=\"vec4 color(vec2 uv, vec3 normal, float time) { return base; }\", values={glow=1}}) function mode.start() local a = scene.add(cube, {place={at=vector.create(0,30,10)}}) a.material = l a.values = {glw=2} end return mode", "Its values: glow" },
        { "function mode.start() local a = scene.add(cube, {place={at=vector.create(0,30,10)}}) a.values = {glow=2} end return mode", "set thing.material first" },
        { "function mode.start() local a = scene.add(cube, {place={at=vector.create(0,30,10)}}) a.material = cube end return mode", "what assets.shader gave" },
    };
    std::vector<std::thread> at;
    std::vector<Result> got(sizeof(all) / sizeof(all[0]));
    for (size_t i = 0; i < got.size(); i++) at.emplace_back([&, i] { got[i] = fly(mod(head + all[i].body, with), 6, patient()); });
    for (auto& t : at) t.join();
    for (size_t i = 0; i < got.size(); i++)
        if (!has(got[i].stop, all[i].says)) { std::printf("  \"%s\"\n     should say \"%s\", says \"%s\" (%s)\n", all[i].body, all[i].says, got[i].stop.c_str(), got[i].title.c_str()); fails++; }
    // What they may do.
    const Result ok = fly(mod(head + R"(
local util = require("util")
local a, ring, v
local seen = 0
local function near(x, y) return math.abs(x - y) < 0.01 end
function mode.start()
    a = scene.add(cube, { place = { at = vector.create(0, 30, 10), facing = 90 }, size = 4, tint = vector.create(1, 0.5, 0.5) })
    a.data.name = "first"
    ring = scene.add(cube, { place = { ahead = { 20, 40 } } })
    v = sound.play("pass", { volume = 0.5 })
    v.volume = 0.2
    v:stop()
    assert(assets.model("assets/cube.glb").height == 1 and util.two == 2 and kestrel.api == "2.0" and kestrel.limits.things == 1000)
    assert(near(a.size, 4) and near(a.facing, 90) and near(a.forward.x, 1) and near(a.above.z, 1) and near(a.middle.z, 12) and scene.count() == 2)
    a:look_at(vector.create(0, 60, 10)); assert(near(a.facing, 0) and near(a.pitch, 0))
    a:look_at(vector.create(0, 30, 90)); assert(near(a.pitch, 90) and near(a.forward.z, 1))
    a.pitch = 0
    a.tint = vector.create(1, 1, 1)
end
function mode.update(dt)
    seen += 1
    if a.gone then a.pos = vector.create(0, 0, 9) return end
    a.pos += vector.create(0, 2 * dt, 0)
    assert(a.data.name == "first" and drone.up.z > 0.3 and math.abs(drone.roll) < 80 and drone.turn_rate >= 0)
    if time.run > 3 and not a.gone then a:remove(); assert(a.gone and a.pos == nil); a.size = 3; print("done", seen > 100, ring.up) end
end
return mode)", with), 6, patient(), true);
    CHECK(ok.stop.empty() && ok.things == 2);
    CHECK(has(ok.log, "done true"));
    const Result two = fly(mod(head + R"(
local V = vector.create
local dragon = assets.model("assets/dragon.glb")
assert(#dragon.clips == 2 and dragon.clips[1] == "fly" and #cube.clips == 0)
local lava = assets.shader({ pixel = "vec4 color(vec2 uv, vec3 normal, float time) { return vec4(base.rgb * glow + wind * 0.01, 1.0); }", values = { glow = 0.8, wind = V(1, 2, 3) } })
local tent = assets.mesh({ V(0, 0, 0), V(2, 0, 0), V(0, 0, 3) }, { 1, 2, 3 }, { colors = { V(1, 0, 0), V(0, 1, 0), V(0, 0, 1) } })
assert(tent.width == 2 and tent.height == 3 and tent.triangles == 1)
local d, birds, sail, late
local function near(x, y) return math.abs(x - y) < 0.01 end
local n = 0
function mode.start()
    d = scene.add(dragon, { place = { at = V(0, 40, 14) }, size = 6, material = lava, values = { glow = 0.5 } })
    assert(d.playing == nil and near(d.values.glow, 0.5) and near(d.values.wind.y, 2))
    d:play("fly", { loop = true })
    birds = scene.many(cube, 200, { size = 0.5, tint = V(1, 0.5, 0) })
    assert(birds.count == 200 and birds:pos(1) == nil)
    for i = 1, 150 do birds:put(i, V(i % 15 - 7, 40 + i // 15, 12), i * 3) end
    birds:paint(3, V(1, 1, 1), 0.5)
    birds.data.x = 4
    sail = scene.add(tent, { place = { at = V(5, 30, 8) } })
    assert(kestrel.limits.copies == 2000)
end
function mode.update(dt)
    n += 1
    for i = 1, if birds.gone then 0 else 50 do birds:put(i, birds:pos(i) + V(0, dt, 0)) end
    tent:change({ V(0, 0, 0), V(2, 0, 0), V(0, math.sin(time.run), 3) })
    if n == 100 then birds:hide(150); d:play("glide"); late = assets.mesh({ V(0, 0, 0), V(2, 0, 0), V(0, 0, 3), V(1, 1, 1) }, { 1, 2, 3, 2, 3, 4 }, { smooth = true, image = nil }); scene.add(late, { place = { at = V(-5, 30, 8) }, size = 2 }) end
    if n == 150 then assert(d.playing == "glide"); d:stop(); assert(d.playing == nil); d.material = nil; assert(d.material == nil) end
    if n == 200 then d:play("glide", { from = 2.9 }) end
    if n == 260 then assert(d.playing == nil); birds:remove(); assert(birds.gone); birds:put(1, V(1, 2, 3)); scene.many(cube, 2000):remove(); print("all of it") end
end
return mode)", with), 6, patient(), true);
    CHECK(two.stop.empty() && two.things == 4 && has(two.log, "all of it"));
    if (!two.stop.empty()) std::printf("  %s\n", two.stop.c_str());
    // Large shapes, all of them new in every picture, and the pictures one right after the other: more than one picture has
    // room for, so some come a picture later. That is nothing to end a mod for.
    const Result big = fly(mod(R"(
local V, N = vector.create, 28
local pts, faces = {}, {}
for y = 0, N do for x = 0, N do pts[y * (N + 1) + x + 1] = V(x - N / 2, y, 0) end end
for y = 0, N - 1 do for x = 0, N - 1 do local a = y * (N + 1) + x + 1; for _, k in { a, a + 1, a + N + 2, a, a + N + 2, a + N + 1 } do table.insert(faces, k) end end end
local all = {}
for i = 1, 6 do all[i] = assets.mesh(pts, faces, { smooth = i % 2 == 0 }) end
local mode = {}
function mode.start() for i, s in all do scene.add(s, { place = { at = V(i * 30, 40, 8) } }) end end
function mode.update() for _, s in all do s:change(pts) end if time.run > 1 then print("still here") end end
return mode)"), 2, patient(), true);
    CHECK(big.stop.empty() && has(big.log, "still here") && big.things == 6);
    if (!big.stop.empty()) std::printf("  %s\n", big.stop.c_str());
    if (!ok.stop.empty()) std::printf("  %s\n", ok.stop.c_str());
}

// As on the goggles, with no waiting: a script that does not answer costs no picture more than the wait, and is ended.
static void late() {
    const std::vector<ZipFile> with = { { "assets/cube.glb", cube_glb() } };
    ProgramRun run;
    run.all_walls = false;
    const Result hang = fly(mod("local cube = assets.model(\"assets/cube.glb\")\nlocal mode = {}\nfunction mode.update() if time.run > 1 then while true do end end end\nreturn mode", with), 12, run, true);
    CHECK(has(hang.stop, "took too long"));
    CHECK(hang.slowest < 30);                             // (the wait is 4 ms; a busy computer adds its own)
    // While it hangs the pictures are not made to wait for it, each one again: that cost the live video its own.
    {
        ProgramRun r = run;
        r.wait_load = true;
        ScriptGame g(mod("local mode = {}\nfunction mode.update() while true do end end\nreturn mode"), VmLimits(), r);
        static_cast<Game&>(g).again(0);
        Pilot q;
        Field f = field();
        std::vector<double> took;
        for (int k = 0; k < 3000 && !g.stopped(); k++) {
            q.to({ 0, 0, -12 }, 10);
            const double t0 = Process::now_ms();
            static_cast<Game&>(g).step(q.t, q.pose(), f);
            Mesh2D mesh;
            const Pen pen(lens, q.pose(), 0.5f, &mesh);
            GameText said;
            static_cast<const Game&>(g).draw(q.t, pen, SceneState());
            static_cast<const Game&>(g).text(q.t, true, &said);
            took.push_back(Process::now_ms() - t0);
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
        }
        CHECK(g.stopped() && took.size() > 20);
        std::sort(took.begin(), took.end());
        std::printf("  a picture with a script that hangs: %.2f ms as a rule, of %zu\n", took[took.size() / 2], took.size());
#ifdef __linux__   // (elsewhere the shortest wait is 1 ms, and is waited for more than once)
        CHECK(took[took.size() / 2] < 2);
#endif
    }
    // Behind with many questions of its when the pictures stop for a while (the link is lost, a page covers them): it goes
    // on when they do. (It was ended with the first picture after them, as if it had been silent all that time.)
    {
        ProgramRun r = run;
        r.wait_load = true;
        r.box.answer_ms = 1;
        ScriptGame g(mod("local cube = assets.model(\"assets/cube.glb\")\nlocal mode = {}\nlocal asked = false\nfunction mode.update() if asked then return end asked = true print(\"asks\") for i = 1, 900 do scene.add(cube, { place = { ahead = { 20, 60 } } }) end print(\"asked all\") end\nreturn mode",
                         { { "assets/cube.glb", cube_glb() } }), VmLimits(), r);
        g.keep_log(true, 100);
        static_cast<Game&>(g).again(0);
        Pilot q;
        Field f = field();
        std::string log;
        bool paused = false;
        for (int k = 0; k < 4000 && !g.stopped() && !has(log, "asked all"); k++) {
            q.to({ 0, 0, -12 }, 10);
            static_cast<Game&>(g).step(q.t, q.pose(), f);
            log.clear();
            for (const std::string& l : g.log()) log += l + "\n";
            if (paused || !has(log, "asks")) continue;
            CHECK(!has(log, "asked all"));                  // (or this tries nothing)
            paused = true;
            std::this_thread::sleep_for(std::chrono::milliseconds(900));   // (its time is 0.5 s)
        }
        if (g.stopped()) std::printf("  %s\n", g.vm().why_text().c_str());
        CHECK(!g.stopped() && has(log, "asked all"));
    }
    // One slow answer, and a show that takes its time in every picture: it catches up. (It did not: it was told of its show
    // alone, in the wait of one that is behind, and never of an update again. Air Race stood still like that on the goggles.)
    const Result slow = fly(mod("local n, last = 0, 0\nlocal function work(ms) local x = 0 for i = 1, ms * 250000 do x += i end end\nlocal mode = {}\n"
        "function mode.update() n += 1 if time.run > 1 and last == 0 then last = n work(25) end if time.run > 3 and last > 0 then print(\"went on\", n - last > 60) last = -1 end end\nfunction mode.show() work(1) end\nreturn mode"), 5, run, true);
    if (!has(slow.log, "went on true")) std::printf("%s%s\n", slow.log.c_str(), slow.stop.c_str());
    CHECK(slow.stop.empty() && has(slow.log, "went on true"));
    // Whatever is late, a script is told in order: its start, then of each picture its update and then its show.
    for (const char* read : { "1", "3e5", "1e6", "3e6" }) {
        const Result order = fly(mod(std::string("local n = 0\nfor i = 1, ") + read + " do n += i % 7 end\nlocal began, fresh, shown = false, false, 0\nlocal mode = {}\nfunction mode.start() began = true for i = 1, " + read + " do n += 1 end end\n"
            "function mode.update() assert(began, \"no start\") fresh = true end\nfunction mode.show() assert(began and fresh, \"no update\") fresh = false shown += 1 if shown == 20 then print(\"twenty\") end end\nreturn mode"), 5, run, true);
        CHECK(order.stop.empty() && has(order.log, "twenty"));
        if (!order.stop.empty()) std::printf("  %s\n", order.stop.c_str());
    }
    const Result load = fly(mod("local n = 0\nfor i = 1, 2e7 do n += i % 7 end\nlocal mode = {}\nlocal began = false\nfunction mode.start() print(\"began\") end\nreturn mode"), 9, run, true);
    CHECK(load.stop.empty() && has(load.log, "began") && load.slowest < 30);
    // The goggles' own work with its models, while it loads, is not its time: here a script has half a millisecond a
    // picture, and is ended when it is over that in six of them. (On a slow receiver a large model takes as long as many pictures.)
    {
        VmLimits tight;
        tight.frame_ms = 0.5;
        ProgramRun r = run;
        r.box.answer_ms = 2;
        ScriptGame g(mod(R"(
local V, N = vector.create, 38
local pts, faces = {}, {}
for y = 0, N do for x = 0, N do pts[y * (N + 1) + x + 1] = V(x - N / 2, y, 0) end end
for y = 0, N - 1 do for x = 0, N - 1 do local a = y * (N + 1) + x + 1; for _, k in { a, a + 1, a + N + 2, a, a + N + 2, a + N + 1 } do table.insert(faces, k) end end end
for i = 1, 60 do assets.mesh(pts, faces, { smooth = false }) end
local mode = {}
function mode.start() print("began") end
return mode)"), tight, r);
        g.keep_log(true, 100);
        static_cast<Game&>(g).again(0);
        Pilot q;
        Field f = field();
        std::string log;
        for (int k = 0; k < 3000 && !g.stopped() && !has(log, "began"); k++) {
            q.to({ 0, 0, -12 }, 10);
            static_cast<Game&>(g).step(q.t, q.pose(), f);
            log.clear();
            for (const std::string& l : g.log()) log += l + "\n";
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        if (g.stopped()) std::printf("  %s\n", g.vm().why_text().c_str());
        CHECK(!g.stopped() && has(log, "began"));
    }
    std::printf("  slowest picture: %.1f ms with a script that hangs, %.1f ms with one that is long to read\n", hang.slowest, load.slowest);
}

// The program that runs the scripts, as a mod would have it that had taken it over: it writes what it likes on the line
// and into the memory in common. The goggles go on, or end it; no picture is late for it, and nothing it lists is without a place.
static void hostile() {
#ifdef ARMOD_HOSTILE
    std::ifstream in(ARMOD_HOSTILE, std::ios::binary);
    mod_host_other.assign(std::istreambuf_iterator<char>(in), {});
    CHECK(mod_host_other.size() > 1000);
    const size_t way = mod_host_other.find("WAY=00000000");
    CHECK(way != std::string::npos);
    int ended = 0, flown = 0, listed = 0;
    double slowest = 0;
    for (uint32_t seed = 1; seed <= 70; seed++) {
        char number[16];
        std::snprintf(number, sizeof(number), "%08u", seed);
        mod_host_other.replace(way + 4, 8, number);
        auto p = mod("return {}");
        ScriptGame g(p, VmLimits(), [] { ProgramRun r; r.all_walls = false; return r; }());
        static_cast<Game&>(g).again(0);
        Pilot q;
        Field f = field();
        for (int k = 0; k < 220 && !g.stopped(); k++) {
            q.to({ 0, 0, -12 }, 10);
            const double t0 = Process::now_ms();
            static_cast<Game&>(g).step(q.t, q.pose(), f);
            const double t1 = Process::now_ms();
            Mesh2D mesh;
            const Pen pen(lens, q.pose(), 0.5f, &mesh);
            GameText said;
            static_cast<const Game&>(g).draw(q.t, pen, SceneState());
            const double t2 = Process::now_ms();
            static_cast<const Game&>(g).text(q.t, true, &said);
            const double all = Process::now_ms() - t0;
            slowest = std::max(slowest, all);
            if (all > 15) std::printf("  program %u, picture %d: %.1f ms, of it %.1f for its script and %.1f to draw; %d things, %d copies\n", seed, k, all, t1 - t0, t2 - t1, g.scene() ? g.scene()->count() : 0, g.scene() ? g.scene()->copies() : 0);
            Vec3 at[32];
            const int n = g.targets(at, 32);
            listed += n > 0;
            for (int i = 0; i < n; i++) CHECK(std::isfinite(at[i].x + at[i].y + at[i].z));
            for (float v : mesh.v) if (!std::isfinite(v)) { CHECK(!"a corner that is no place"); break; }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        ended += g.stopped();
        flown += !g.stopped();
    }
    mod_host_other.clear();
    std::printf("  70 programs that mean harm: %d ended, %d flown on with, targets in %d pictures; the slowest picture %.1f ms\n", ended, flown, listed, slowest);
    CHECK(flown >= 10 && ended >= 10 && listed > 100);     // (or it tried nothing)
    CHECK(slowest < 60);
#endif
}

// The calls of ModKit 2: flown through and into, the line of fire, what is near, the field, what is kept, the ground.
static void calls() {
    const std::vector<ZipFile> with = { { "assets/cube.glb", cube_glb() } };
    const std::string script = R"(
local cube = assets.model("assets/cube.glb")
local V = vector.create
local mode = {}
local passes, hits, ground = 0, 0, 0
local gate, wall, ball
print("kept", saved.n, saved.at, saved.list and #saved.list)
function mode.ground(dt) ground += 1; assert(not drone.flying); if scene.count() == 0 then scene.add(cube, { place = { at = V(0, 20, 5) }, target = "dot" }) end end
function mode.start()
    assert(scene.count() == 0)
    gate = scene.add(cube, { place = { at = V(0, 20, 11.5), facing = 0 }, through = { 4, 3 }, margin = 0, solid = false })
    wall = scene.add(cube, { place = { at = V(0, 60, 0) }, size = 30, solid = true, label = "WALL", label_size = 40 })
    ball = scene.add(cube, { place = { at = V(30, 0, 10) }, solid = 5 })
    local t, at, d, part = scene.ray(V(0, 0, 12), V(0, 1, 0), 300)
    assert(t == wall and math.abs(d - 45) < 0.1 and math.abs(at.y - 45) < 0.1, "ray")
    assert(scene.ray(V(0, 0, 12), V(0, 1, 0), 40) == nil and scene.ray(V(0, 0, 12), V(0, 1, 0), 300, wall) == nil and scene.ray(V(30, -30, 10.5), V(0, 1, 0), 300) == ball)
    local all, ds = scene.near(V(0, 19, 12), 5)
    assert(#all == 1 and all[1] == gate and ds[1] < 5)
    assert(field.inside(V(50, 0, 10), 3) and not field.inside(V(300, 0, 10)) and field.ground(V(1, 1, 1)) == 0 and field.area == nil)
    assert(math.abs(field.allowed(V(20, 0, 0), 2).z - 5) < 1e-3 and field.allowed(V(500, 0, 9)) == nil)
    assert(view.sees(drone.pos + drone.forward * 10) and not view.sees(drone.pos - drone.forward * 10))
    local m = view.at(0.5, 0.5, 2); assert(math.abs(m.x) < 1e-3 and math.abs(m.y - 2) < 1e-3)
    assert(math.abs(vector.dot(view.way(0.5, 0.5), drone.forward) - 1) < 1e-4 and hud.colors.next.y > 0)
    print("ground", ground > 20, best.value)
end
function mode.pass(t, how) passes += 1; assert(t == gate and how.part == "" and math.abs(how.pos.y - 20) < 0.1 and how.off < 2.5) print("pass", passes, how.front) end
function mode.hit(t, how) hits += 1; assert(t == wall); print("hit", hits, how.pos.y > 44.7) end
function mode.land() saved.n = (saved.n or 0) + 1; saved.at = V(1, 2, 3); saved.list = saved.list or {}; table.insert(saved.list, { hits = hits }); best.submit(passes * 10) end
return mode)";
    Saves kept;
    for (int flight = 1; flight <= 2; flight++) {
        ProgramRun run = patient();
        run.saves = &kept;
        ScriptGame g(mod(script, with), VmLimits(), run);
        g.keep_log(true, 400);
        Pilot q;
        q.tilt = 0;
        const Field f = field();
        for (int i = 0; i < 30; i++) { static_cast<Game&>(g).rest(q.t, q.pose(), f); q.to(q.p, 0.1, true); }
        Mesh2D before;
        static_cast<const Game&>(g).draw(q.t, Pen(lens, q.pose(), 0.5f, &before), SceneState());
        CHECK(!before.v.empty());                       // (it is seen on the ground)
        while (q.t < 14 && !g.stopped()) { q.to(q.t < 4 ? Vec3{ 0, 0, -12 } : Vec3{ 70, 0, -12 }, 8); static_cast<Game&>(g).step(q.t, q.pose(), f); }
        static_cast<Game&>(g).landed(q.t);
        std::string log;
        for (const std::string& l : g.log()) log += l + "\n";
        if (g.stopped()) std::printf("  %s\n", g.vm().why_text().c_str());
        CHECK(!g.stopped() && has(log, flight == 1 ? "ground true nil" : "ground true 10") && has(log, "pass 1 false") && !has(log, "pass 2") && has(log, "hit 1 true") && !has(log, "hit 2"));
        CHECK(has(log, flight == 1 ? "kept nil nil nil" : "kept 1 1, 2, 3 1"));
        if (g.stopped() || fails) std::printf("%s", log.c_str());
    }
    { ProgramRun r = patient(); const Result none = fly(mod("return {}"), 1, r); CHECK(none.stop.empty()); }
    // More than there is room for is not kept, and ends nothing; nor does what cannot be kept.
    ProgramRun run = patient();
    run.saves = &kept;
    const std::string was = kept.get("scene-test").saved;
    const Result much = fly(mod("local mode = {}\nfunction mode.start() end\nfunction mode.update() end\nfunction mode.trick() end\nsaved.big = string.rep(\"a\", 300000)\nreturn mode"), 4, run);
    CHECK(much.stop.empty() && kept.get("scene-test").saved == was);
    // The pilot's course: every gate told, the goggles' own left out, the script on the ground too.
    std::vector<ZipFile> files = { { "main.luau", R"(
local mode, told = {}, 0
function mode.ground() if told == 0 and #course.places > 0 then told = #course.places print("gates", told, course.places[1].size, course.next) end end
function mode.gate(n) print("gate", n) end
return mode)" }, { "mod.json", "{\"format\":1,\"kind\":\"ar-game\",\"id\":\"course-test\",\"name\":\"COURSE TEST\",\"version\":\"1.0.0\",\"author\":\"Nobody\",\"licence\":\"MIT\",\"engine\":\"luau\",\"api\":\"2.0\",\"devices\":[\"soc:rk3568\"],\"plays\":[\"gps\"],\"uses\":[\"courses\"]}" } };
    auto p = std::make_shared<Package>();
    std::string why;
    CHECK(make_package(files, PackageLimits(), p.get(), &why));
    ScriptGame g(p, VmLimits(), patient());
    g.keep_log(true, 100);
    ar_pilot::MadeUpCourse course;
    CHECK(g.on_course() && g.draws_course());
    Pilot q;
    course.step(g, 0, q.p);
    static_cast<Game&>(g).rest(0, q.pose(), field());
    std::string log;
    for (const std::string& l : g.log()) log += l + "\n";
    if (!has(log, "gates 5 6 1")) std::printf("%s%s\n", log.c_str(), g.vm().why_text().c_str());
    CHECK(has(log, "gates 5 6 1"));
    Scene with_gates, without;
    q.p = { 20, 0, -10 };
    course.draw(lens, q.pose(), 1, &with_gates);
    course.st.course = false;
    course.draw(lens, q.pose(), 1, &without);
    CHECK(!with_gates.mesh.v.empty() && without.mesh.v.empty() && without.race.gates == 5);
}

// A mod's zip on the card: read by its list, its models left there, and its own process reads them.
static void card() {
    char dir[] = "/tmp/armod-card-XXXXXX";
    CHECK(mkdtemp(dir));
    const std::string path = std::string(dir) + "/scene-test.zip";
    const auto whole = mod("local cube = assets.model(\"assets/cube.glb\")\nlocal mode = {}\nfunction mode.start() scene.add(cube, { place = { at = vector.create(0, 30, 10) } }) end\nreturn mode", { { "assets/cube.glb", cube_glb() } });
    // (a zip with nothing packed)
    std::string zip, list;
    int n = 0;
    const auto put = [](std::string* to, uint32_t v, int bytes) { for (int i = 0; i < bytes; i++) *to += (char)(v >> (8 * i) & 255); };
    for (const auto& f : whole->files) {
        const uint32_t crc = crc32((const uint8_t*)f.second.data(), f.second.size()), at = (uint32_t)zip.size(), size = (uint32_t)f.second.size(), len = (uint32_t)f.first.size();
        zip += "PK\x03\x04"; put(&zip, 20, 2); put(&zip, 0, 8); put(&zip, crc, 4); put(&zip, size, 4); put(&zip, size, 4); put(&zip, len, 2); put(&zip, 0, 2); zip += f.first + f.second;
        list += "PK\x01\x02"; put(&list, 20, 2); put(&list, 20, 2); put(&list, 0, 8); put(&list, crc, 4); put(&list, size, 4); put(&list, size, 4); put(&list, len, 2); put(&list, 0, 12); put(&list, at, 4); list += f.first;
        n++;
    }
    const uint32_t at = (uint32_t)zip.size();
    zip += list + "PK\x05\x06"; put(&zip, 0, 4); put(&zip, (uint32_t)n, 2); put(&zip, (uint32_t)n, 2); put(&zip, (uint32_t)list.size(), 4); put(&zip, at, 4); put(&zip, 0, 2);
    const auto save = [&](const std::string& z) { std::ofstream(path, std::ios::binary | std::ios::trunc) << z; };
    save(zip);
    PackageLimits light;
    light.assets_left = true;
    auto p = std::make_shared<Package>();
    std::string why;
    CHECK(load_zip(path, light, p.get(), &why));
    if (!why.empty()) std::printf("  %s\n", why.c_str());
    CHECK(p->left.count("assets/cube.glb") && !p->files.count("assets/cube.glb") && p->files.count("main.luau") && p->mark() == whole->mark());
    Package all;
    CHECK(load_zip(path, PackageLimits(), &all, &why) && all.sum == zip_sum(path) && all.sum.size() == 64);
    {   // What of it stays in memory is no more than a mod as a folder may be; what is left on the card does not count.
        size_t rest = 0;
        for (const auto& f : whole->files) if (f.first.compare(0, 7, "assets/")) rest += f.second.size();
        PackageLimits just = light, over = light;
        just.most_folder = rest;
        over.most_folder = rest - 1;
        Package a, b;
        std::string says;
        CHECK(load_zip(path, just, &a, &says) && !load_zip(path, over, &b, &says) && has(says, "beside those in assets/"));
    }
    const Result ok = fly(p, 4, patient(), true);
    CHECK(ok.stop.empty() && ok.things == 1);
    if (!ok.stop.empty()) std::printf("  %s\n", ok.stop.c_str());
    // A model damaged on the card, a zip cut short, one that is gone: said, and nothing falls over.
    std::string bad = zip;
    bad[bad.find("glTF") + 40] ^= 1;
    save(bad);
    auto d = std::make_shared<Package>();
    CHECK(load_zip(path, light, d.get(), &why) && has(fly(d, 2, patient()).stop, "damaged"));
    for (size_t cut : { zip.size() / 2, zip.size() - 5, (size_t)3, (size_t)0 }) { save(zip.substr(0, cut)); Package x; CHECK(!load_zip(path, light, &x, &why)); }
    unlink(path.c_str());
    CHECK(has(fly(p, 2, patient()).stop, "SD card"));
    rmdir(dir);
}

// What mods keep, when the place it is kept in changes: the goggles' own memory, and then a card.
static void places() {
    char dir[] = "/tmp/armod_saves_XXXXXX";
    CHECK(mkdtemp(dir) != nullptr);
    const std::string own = std::string(dir) + "/own", card = std::string(dir) + "/card";
    const auto text = [](const std::string& path) { std::ifstream in(path); return std::string(std::istreambuf_iterator<char>(in), {}); };
    Saves& s = Saves::instance();                          // (as the goggles have it: Library::make gives it to the games)
    s.keep_in(own);
    s.put_best("scene-test", { { "", 3 } });
    CHECK(s.waiting());
    s.write();
    CHECK(has(text(own + "/scene-test.best"), "3"));
    // A new best in every picture is not a writing in every picture.
    s.put_best("scene-test", { { "", 4 } });
    CHECK(!s.waiting());
    std::this_thread::sleep_for(std::chrono::milliseconds((int)Saves::kBetweenMs + 50));
    CHECK(s.waiting());
    // A game is on, begun with those; then there is a card, with better ones on it. What was not written yet goes where it
    // belongs, and the game begins again with the card's: its next result does not take their place.
    const auto game = mod("local mode = {}\nfunction mode.start() best.submit(5) end\nfunction mode.update() end\nreturn mode");
    Games g;
    CHECK(g.set(GameId::kMod, 1, armod::Library::make(game, false, VmLimits()).source) && !g.set(GameId::kMod, 1, armod::Library::make(game, false, VmLimits()).source));
    std::filesystem::create_directories(card);
    std::ofstream(card + "/scene-test.best") << "90 \n";
    s.keep_in(card);
    s.load("scene-test");
    CHECK(has(text(own + "/scene-test.best"), "4") && has(text(card + "/scene-test.best"), "90"));
    CHECK(g.set(GameId::kMod, 1, armod::Library::make(game, false, VmLimits()).source));
    CHECK(s.get("scene-test").best.at("") == 90);
    const int at = s.place();
    s.keep_in(card);
    CHECK(s.place() == at && !g.set(GameId::kMod, 1, armod::Library::make(game, false, VmLimits()).source));
    g.set(GameId::kNone, 1, nullptr);
    s.keep_in("");
    std::filesystem::remove_all(dir);
}

static void example() {
    auto p = std::make_shared<Package>();
    std::string why;
    const auto dragon = std::make_shared<Package>();
    CHECK(load_path(std::string(ARMOD_KIT_DIR) + "/examples/dragon", PackageLimits(), dragon.get(), &why));
    if (!why.empty()) std::printf("  %s\n", why.c_str());
    const Result d = fly(dragon, 5, patient(), true);
    CHECK(d.stop.empty() && d.things >= 2);
    if (!d.stop.empty()) std::printf("  %s\n", d.stop.c_str());
    CHECK(load_path(std::string(ARMOD_KIT_DIR) + "/examples/balloons", PackageLimits(), p.get(), &why));
    if (!why.empty()) std::printf("  %s\n", why.c_str());
    const Result f = fly(p, 5, patient(), true);
    CHECK(f.stop.empty() && f.things >= 1);
    std::printf("  its box here: %s\n", f.walls.c_str());
    if (std::getenv("ALL_WALLS")) {                       // (as root in Linux: every wall of the goggles', or it is not run)
        ProgramRun all = patient();
        all.all_walls = true;
        const Result w = fly(p, 5, all, true);
        CHECK(w.stop.empty() && w.things >= 1);
        std::printf("  with every wall: %s%s\n", w.walls.c_str(), w.stop.c_str());
    }
}

// Worlds, one flight after the other: laid out on the ground where the goggles know the heading, and in moments in the air
// where they do not; the canyon that was asked for is the same one again, and one by chance is another.
static void worlds() {
    for (const int canyon : { 439, 0 }) {
        auto p = std::make_shared<Package>();
        std::string why;
        CHECK(load_path(std::string(ARMOD_KIT_DIR) + "/../mods2/worlds", PackageLimits(), p.get(), &why));
        ProgramRun run;
        run.all_walls = false;
        run.wait_load = true;
        run.box.answer_ms = 2000;
        run.box.late_s = 4;
        VmLimits slow;                                     // (what is looked at is what it says and when, not how fast this computer is)
        slow.frame_ms = 500;
        ScriptGame g(p, slow, run);
        g.set_setting("world", 1);
        g.set_setting("canyon", canyon);
        Pilot q;
        Field f = field();
        int number = 0;
        for (int flight = 0; flight < 3 && !g.stopped(); flight++) {
            const bool heading = flight > 0;               // (the first time it is only known once it flies)
            for (int k = 0; k < 150 && heading; k++) { q.to({ q.p.x, q.p.y, 0 }, 1, true); static_cast<Game&>(g).rest(q.t, q.pose(), f); }
            for (int k = 0; k < 300 && !heading; k++) q.to({ q.p.x, q.p.y, -8 }, 4, true);   // (until then no game is asked anything)
            bool counted = false;
            double up = -1, over = -1;
            const double from = q.t;
            while (q.t < from + 14 && !g.stopped() && over < 0) {
                q.to({ q.p.x, q.p.y, -8 }, 4, true);
                static_cast<Game&>(g).step(q.t, q.pose(), f);
                GameText said;
                static_cast<const Game&>(g).text(q.t, true, &said);
                counted = counted || (has(said.sub, "LAYING IT OUT") && has(said.sub, "%") && said.bar > 0 && said.bar <= 1);
                if (up < 0 && g.scene()->count() > 0) up = q.t - from;
                if (g.scene()->rising()) over = q.t - from;
            }
            const int now = g.offers().count("canyon") ? g.offers().at("canyon") : 0;
            std::printf("  canyon %d, flight %d: number %d, up after %.2f s, on its way after %.2f s\n", canyon, flight + 1, now, up, over);
            CHECK(!g.stopped() && over > 0 && counted == !heading);
            CHECK(up > 0 && up < (heading ? 1.5 : 2.5));
            CHECK(canyon ? now == canyon : now != number);
            number = now;
            static_cast<Game&>(g).landed(q.t);
        }
        if (g.stopped()) std::printf("  %s\n", g.vm().why_text().c_str());
    }
}

int main(int argc, char** argv) {
#ifdef __APPLE__
    if (argc == 2 && !std::strcmp(argv[1], kModHostWord)) return modhost::run();
    char me[4096];
    uint32_t n = sizeof(me);
    if (_NSGetExecutablePath(me, &n) == 0) mod_host_file = me;
#endif
    const std::string only = argc > 1 ? argv[1] : "";
    struct { const char* name; void (*fn)(); } parts[] = { { "rules", rules }, { "more", more }, { "garbage", garbage }, { "scripts", scripts }, { "late", late }, { "hostile", hostile }, { "example", example }, { "calls", calls }, { "card", card }, { "places", places }, { "worlds", worlds } };
    for (const auto& p : parts) {
        if (!only.empty() && only != p.name) continue;
        const int was = fails;
        p.fn();
        std::printf("%s: %s\n", p.name, fails == was ? "ok" : "FAILED");
    }
    return fails ? 1 : 0;
}
