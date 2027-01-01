// Host test of Sky Canyon (ar/canyon): over many made-up fields and numbers, that all of it is inside the field, high
// enough and off the take-off; that the river and what is to be flown through are clear; that what is hit is what is
// drawn; that a number is the same canyon each time; its play; and what a picture of it takes.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

#include "ar/canyon.hpp"
#include "ar/solid.hpp"
#include "ar/scene.hpp"
#include "ar/session.hpp"
#include "tools/test/ar_pilot.hpp"

static long g_new = 0;
void* operator new(size_t n) { g_new++; if (void* p = std::malloc(n ? n : 1)) return p; std::abort(); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, size_t) noexcept { std::free(p); }

using namespace ar;
using namespace ar::solid;
using ar_pilot::Pilot;

static int fails = 0;
#define CHECK(x) do { if (!(x)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)
#define CHECKN(x, n, k) do { if (!(x)) { std::printf("%s:%d: %s (field %d, no. %d)\n", __FILE__, __LINE__, #x, n, k); fails++; } } while (0)

static Field field(double radius = 120, double limit = 120) {
    Field f;
    f.known = true;
    f.radius = radius;
    f.limit = limit;
    return f;
}
static void area(Field& f, std::initializer_list<Vec3> c) {
    Area a;
    for (const Vec3& p : c) a.c[a.n++] = { p.x, p.y, -5 };
    f.play.set(a);
}
static void rect(Field& f, double x0, double y0, double x1, double y1) { area(f, { { x0, y0, 0 }, { x0, y1, 0 }, { x1, y1, 0 }, { x1, y0, 0 } }); }

static constexpr int kFields = 14;
static Field made_up(int k) {
    Field f = field();
    Rng rng{ (uint32_t)(77 + k) };
    switch (k) {
    case 0: break;
    case 1: f = field(60); break;
    case 2: f = field(200, 30); break;
    case 3: f = field(45); break;
    case 4: rect(f, 0, -50, 100, 50); break;
    case 5: rect(f, 0, -30, 70, 30); break;
    case 6: rect(f, -10, -25, 130, 25); break;
    case 7: rect(f, -60, -60, 60, 60); break;
    case 8: area(f, { { -30, -90, 0 }, { -30, 20, 0 }, { 20, 20, 0 }, { 20, 80, 0 }, { 110, 80, 0 }, { 110, -90, 0 } }); break;   // an L
    case 9: area(f, { { -70, -40, 0 }, { -50, 60, 0 }, { 30, 90, 0 }, { 90, 20, 0 }, { 40, -70, 0 } }); break;
    case 10: f.ground.ok = true; f.ground.a = -0.06; break;    // ground that climbs away
    default: {                                                 // any shape
        Area a;
        const int n = 5 + k % 4;
        for (int i = 0; i < n; i++) {
            const double w = 2 * kPi * (i + rng.in(-0.25, 0.25)) / n, r = rng.in(50, 115);
            a.c[a.n++] = { r * std::cos(w) + 20, r * std::sin(w) - 15, -5 };
        }
        f.play.set(a);
    }
    }
    return f;
}

struct Rig {
    Games gs;
    Pilot q;
    Field f;
    Canyon& g() { return static_cast<Canyon&>(*gs.game()); }
    Rig(const Field& fd, int number, uint32_t seed = 1, Vec3 from = {}) : f(fd) {
        gs.set(GameId::kCanyon, seed);
        if (number) g().ask(number);
        q.p = f.home = from;
        rise();
    }
    void step() { g().step(q.t, q.pose(), f); }
    void rise() {
        while (-q.p.z < 9.5) { q.to({ q.p.x, q.p.y, -10 }, 6); step(); }
        for (int i = 0; i < 600 && !g().up(); i++) { q.to({ f.home.x, f.home.y, -10 }, 3, true); step(); }
    }
    GameText say() { GameText x; g().text(q.t, true, &x); return x; }
};

// In what is drawn, by a level line out of it: how often it goes through any facet of all.
static bool inside_drawn(const Canyon& g, const Vec3& p, const Vec3& d) {
    bool in = false;
    for (int i = 0; i < g.facets(); i++) {
        const Vec3* v = g.facet(i);
        const Vec3 e1 = v[1] - v[0], e2 = v[2] - v[0], h = cross(d, e2);
        const double a = dot(e1, h);
        if (std::fabs(a) < 1e-12) continue;
        const Vec3 s = p - v[0], q = cross(s, e1);
        const double u = dot(s, h) / a, w = dot(d, q) / a;
        if (u >= 0 && w >= 0 && u + w <= 1 && dot(e2, q) / a > 0) in = !in;
    }
    return in;
}

static void layout(int from, int step) {
    long points = 0, blocked = 0, asked = 0, differ = 0;
    int up = 0, all = 0, finds[3] = {};
    for (int n = from; n < kFields; n += step)
        for (int k = 1; k <= 10; k++) {
            const Field f = made_up(n);
            const int number = 1 + (k * 97 + n * 13) % Canyon::kMostNumber;
            Rig r(f, number);
            const Canyon& g = r.g();
            all++;
            CHECKN(g.up(), n, number);
            if (!g.up()) continue;
            up++;
            CHECK(g.number() == number);
            // All that is solid: in the field, off the take-off, high enough, under the top.
            int out = 0, low = 0, high = 0, near = 0;
            for (int i = 0; i < g.facets(); i++)
                for (int c = 0; c < 6; c++) {                // (its corners, and between them)
                    const Vec3* v = g.facet(i);
                    const Vec3 p = c < 3 ? v[c] : (v[c - 3] + v[(c - 2) % 3]) * 0.5;
                    out += !f.inside(p, -1e-6);
                    low += -p.z < f.low + Canyon::kLowestM + f.rise(p) - 1e-3;
                    high += -p.z > f.top() + 1e-3;
                    near += std::hypot(p.x, p.y) < g.home_m() - 1e-3;
                }
            CHECKN(!out, n, number);
            CHECKN(!low, n, number);
            CHECKN(!high, n, number);
            CHECKN(!near, n, number);
            for (int i = 0; i < g.props().count(); i++) {
                const lowpoly::Props::Prop& p = g.props()[i];
                CHECKN(f.inside(p.at, -1e-6) && -p.at.z + p.h <= f.top() + 0.5 && std::hypot(p.at.x, p.at.y) >= g.home_m() - 1e-3, n, number);
            }
            // The river: wide enough everywhere, not a sharp corner, and clear all across for as high as an opening is.
            CHECKN(g.edge() - g.head() > 15, n, number);
            for (double s = g.head(); s < g.edge(); s += 1) {
                const Canyon::Way w = g.way_at(s);
                Vec3 go = g.way_at(s + 0.5).p - g.way_at(s - 0.5).p;
                go = unit(Vec3{ go.x, go.y, 0 });
                CHECKN(w.half >= Canyon::kTightM / 2 - 1e-6, n, number);
                for (double o = -1; o <= 1; o += 0.25)
                    for (double h = 1.5; h <= 7; h += 1.1) {
                        const Vec3 p{ w.p.x - go.y * o * (w.half - 0.1), w.p.y + go.x * o * (w.half - 0.1), -(w.bed + h) };
                        // (inside a bend it is the river's next stretch that is nearest, and may be narrower, and higher)
                        double off;
                        const double at = g.along_way(p, &off);
                        if (std::fabs(off) > g.half_at(at) - 0.1 || h < 1.5 + std::max(0.0, g.way_at(at - 3).bed - w.bed)) continue;
                        points++;
                        const bool in = g.in_rock(p);
                        blocked += in;
                        if (in) std::printf("in rock: field %d no. %d at %.0f of %.0f, %.1f off of %.1f, %.1f up\n", n, number, at, g.edge(), off, g.half_at(at), h);
                    }
            }
            // Arches, caves and tunnels: open, and with rock over them.
            for (int i = 0; i < g.finds(); i++) {
                const Canyon::Find& a = g.find(i);
                finds[a.kind]++;
                CHECKN(a.wide >= 2.4 && a.roof - a.floor >= 6, n, number);
                bool rock = false;
                for (double h = a.roof - 1; h < a.roof + 8; h += 0.5) rock |= g.in_rock({ a.at.x, a.at.y, -h });
                CHECKN(rock, n, number);
                if (a.kind != Canyon::kNeck) continue;
                for (double x = 0; x <= 1; x += 0.05)
                    for (double o = -1; o <= 1; o += 0.5)
                        for (double h = 1.5; h <= 5.6; h += 1) {
                            const Vec3 p = lerp(a.a, a.b, x);
                            points++;
                            const bool in = g.in_rock({ p.x - a.way.y * o * (a.wide - 0.6), p.y + a.way.x * o * (a.wide - 0.6), -(-p.z + h) });
                            blocked += in;
                            if (in) std::printf("in rock: field %d no. %d in tunnel %d, %.2f of %.0f through, %.1f to the side, %.1f up\n", n, number, i, x, 2 * a.half, o, h);
                        }
            }
            // What is hit is what is drawn.
            Rng rng{ (uint32_t)(5 + number) };
            for (int i = 0; i < 60; i++) {
                const Canyon::Way w = g.way(rng.next() % (uint32_t)g.ways());
                const Vec3 p{ w.p.x + rng.in(-14, 14), w.p.y + rng.in(-14, 14), -(w.bed + rng.in(-4, 16)) };
                asked++;
                int in = 0;                                     // (one line may just touch an edge: most of three)
                for (int j = 0; j < 3; j++) in += inside_drawn(g, p, unit(Vec3{ rng.in(-1, 1), rng.in(-1, 1), rng.in(-0.1, 0.1) }));
                differ += g.in_rock(p) != (in > 1);
            }
        }
    std::printf("fields from %d: %d of %d up; arches %d caves %d tunnels %d; blocked %ld of %ld; hit and drawn differ at %ld of %ld\n", from, up, all, finds[0], finds[1], finds[2], blocked, points, differ, asked);
    CHECK(blocked == 0);
    CHECK(differ <= asked / 200);
}

static uint64_t sum(const Canyon& g) {
    uint64_t h = 1469598103934665603ull;
    for (int i = 0; i < g.facets(); i++) for (int c = 0; c < 3; c++) for (double x : { g.facet(i)[c].x, g.facet(i)[c].y, g.facet(i)[c].z }) h = (h ^ (uint64_t)(int64_t)std::lround(x * 1000)) * 1099511628211ull;
    return h;
}

static void numbers() {
    Field f = field(), a = field();
    rect(a, -30, -60, 100, 60);
    CHECK(sum(Rig(f, 7, 1).g()) == sum(Rig(f, 7, 99).g()));
    CHECK(sum(Rig(f, 7).g()) != sum(Rig(f, 8).g()));
    // In a play area the take-off may be a little off.
    CHECK(sum(Rig(a, 7).g()) == sum(Rig(a, 7, 5, { 0.4, 0.3, 0 }).g()));
    // Kept: the same at each flight. Else another.
    for (bool keep : { true, false }) {
        Rig r(f, keep ? 21 : 0);
        const int first = r.g().number();
        const uint64_t was = sum(r.g());
        CHECK(first >= 1 && first <= Canyon::kMostNumber);
        r.g().landed(r.q.t);
        r.q.p = r.q.v = {};
        r.rise();
        CHECK(r.g().up() && (r.g().number() == first) == keep && (sum(r.g()) == was) == keep);
        r.g().restart(r.q.t);                                   // Down: this one again
        r.step();
        CHECK(r.g().up() && r.g().number() != 0 && r.g().score() == 0);
        const int now = r.g().number();
        r.g().again(r.q.t);                                     // USER1: another
        for (int i = 0; i < 600 && (!r.g().up() || i < 5); i++) { r.q.to({ 0, 0, -10 }, 3, true); r.step(); }
        CHECK(r.g().up() && r.g().number() != now);
        r.g().ask(33);
        for (int i = 0; i < 600 && (!r.g().up() || i < 5); i++) { r.q.to({ 0, 0, -10 }, 3, true); r.step(); }
        CHECK(r.g().up() && r.g().number() == 33);
    }
}

// Every number there is, on a plain field: nothing of it is drawn from a point of some other place. All that is drawn
// of a cell stays inside the cell, and a cell's corners are no farther from its point than one and a half times the
// space between two points (Canyon::shape_cell bars one that has any farther), so no facet's edge is longer along the
// ground than three times that space. (A wall built from a corner's point that is not there - index -1, the last
// point of another corner - had edges of up to 120 m, in about one number in four.)
static void walls() {
    const double most = 3 * Canyon::kSpaceM;
    double longest = 0;
    long over = 0, made = 0, numbers_over = 0;
    for (int number = 1; number <= Canyon::kMostNumber; number++) {
        Rig r(field(), number);
        if (!r.g().up()) continue;
        made++;
        long here = 0;
        for (int i = 0; i < r.g().facets(); i++) {
            const Vec3* v = r.g().facet(i);
            for (int e = 0; e < 3; e++) {
                const double l = std::hypot(v[e].x - v[(e + 1) % 3].x, v[e].y - v[(e + 1) % 3].y);
                longest = std::max(longest, l);
                here += l > most;
            }
        }
        over += here;
        numbers_over += here > 0;
        if (here && numbers_over <= 5) std::printf("walls: no. %d has %ld edges over %.1f m along the ground\n", number, here, most);
    }
    std::printf("walls: %ld canyons, longest edge along the ground %.1f m (at most %.1f), %ld over it in %ld canyons\n", made, longest, most, over, numbers_over);
    CHECK(made == Canyon::kMostNumber && over == 0);
}

static void small() {
    auto tried = [](const Field& f) { int n = 0; for (int k = 1; k <= 8; k++) n += Rig(f, k * 31).g().up(); return n; };
    Field a = field(), b = field(), c = field(), d = field();
    rect(a, 0, -30, 70, 30);
    rect(b, 0, -25, 80, 25);
    rect(c, -40, -40, 40, 40);
    rect(d, 0, -20, 50, 20);
    CHECK(tried(a) == 8 && tried(b) == 8 && tried(c) == 8 && tried(field(60)) == 8);
    Rig no(d, 5);
    CHECK(!no.g().up() && no.say().warn && std::strstr(no.say().sub, "TOO SMALL"));
    Rig low(field(120, 20), 5);
    CHECK(!low.g().up() && low.say().warn && std::strstr(low.say().sub, "CEILING"));
    Field in = field();
    in.room.on = true;
    Rig room(in, 5);
    CHECK(!room.g().up() && std::strstr(room.say().sub, "NOT INDOORS"));
}

static void play() {
    int clean = 0, narrows = 0, runs = 0, hits = 0, flown = 0;
    for (int k = 1; k <= 24; k++) {
        Rig r(k % 3 ? field() : made_up(4), k * 41 % 999 + 1);
        CHECK(r.g().up());
        const double t0 = r.q.t;
        while (!r.g().runs() && r.q.t < t0 + 150) { ar_pilot::fly_canyon(r.q, r.g(), 6); r.step(); }
        flown++;
        runs += r.g().runs();
        hits += r.g().hits();
        clean += r.g().runs() && !r.g().hits();
        narrows += r.g().clean_narrows();
        int over = 0;
        for (int i = 0; i < r.g().finds(); i++) over += r.g().find(i).kind != Canyon::kNeck;
        CHECKN(!r.g().runs() || r.g().found() >= over, -1, r.g().number());
        CHECKN(!r.g().runs() || (r.g().best_s() > 5 && r.g().best_text().find("NO. ") == 0), -1, r.g().number());
        CHECKN(r.g().hits() || r.g().clean_narrows() == r.g().narrows(), -1, r.g().number());
        // Through its tunnels.
        for (int i = 0; i < r.g().finds(); i++) {
            const Canyon::Find a = r.g().find(i);
            if (a.kind != Canyon::kNeck) continue;
            const int had = r.g().hits(), was = r.g().score();
            const Vec3 up = kUp * 3.5;
            r.q.p = a.a + up;
            r.q.v = {};
            r.step();
            r.g().restart(r.q.t);
            while (norm(r.q.p - a.b - up) > 1 && r.q.t < t0 + 200) { r.q.to(a.b + up, 7); r.step(); }
            CHECKN(r.g().find(i).found && r.g().score() >= Canyon::points_of(a.kind) && r.g().hits() == 0, -1, r.g().number());
            (void)had, (void)was;
        }
    }
    std::printf("flown %d: runs %d, clean %d, narrows clean %d, hits %d\n", flown, runs, clean, narrows, hits);
    CHECK(runs == flown && hits == 0);
    // Into the side: said, three seconds, once; the run goes on.
    Rig r(field(), 5);
    while (!r.g().running() && r.q.t < 100) { ar_pilot::fly_canyon(r.q, r.g(), 6); r.step(); }
    CHECK(r.g().running());
    const double mid = (r.g().narrow(0).s0 + r.g().narrow(0).s1) / 2;
    while (r.g().along_way(r.q.p, nullptr) < mid && r.q.t < 200) { ar_pilot::fly_canyon(r.q, r.g(), 6); r.step(); }
    const Vec3 at = r.q.p, go = unit(r.q.v);
    for (int i = 0; i < 600 && !r.g().hits(); i++) { r.q.to(at + Vec3{ -go.y, go.x, 0 } * 14, 5); r.step(); }
    CHECK(r.g().hits() == 1 && r.g().in_rock(r.q.p) && std::strstr(r.say().flash, "INTO THE ROCK  +3 S"));
    for (int i = 0; i < 50; i++) r.step();
    CHECK(r.g().hits() == 1 && r.g().running());
    // High over it, for too long: the run is over, and flying about is as good.
    for (int i = 0; i < 1500 && r.g().running(); i++) { r.q.to({ r.q.p.x, r.q.p.y, -r.g().high() - 4 }, 8, true); r.step(); }
    CHECK(!r.g().running() && r.g().runs() == 0 && r.g().up());
}

// What a picture shows is there, and what is there shows; and what it takes.
static void picture() {
    const Lens lens = Lens::fisheye_hfov(1920, 1080, 127);
    long hollow = 0, ghost = 0, asked = 0, took = 0;
    size_t most = 0;
    for (int k = 1; k <= 6; k++) {
        Rig r(k % 2 ? field() : made_up(4), k * 111);
        const Canyon& g = r.g();
        CHECK(g.up());
        Mesh2D m;
        m.v.reserve(60000 * 6);
        SceneState st;
        int n = 0;
        Pose within = r.q.pose();
        const double t0 = r.q.t;
        while (!r.g().runs() && r.q.t < t0 + 150) {
            ar_pilot::fly_canyon(r.q, r.g(), 6);
            r.step();
            if (++n % 40) continue;
            if (g.running() && g.along_way(r.q.p, nullptr) < (g.head() + g.edge()) / 2) within = r.q.pose();
            m.clear();
            const long before = g_new;
            g.draw(r.q.t, Pen(lens, r.q.pose(), 0.5f, &m), st);
            if (n > 40 * 60) took += g_new - before;
            most = std::max(most, (size_t)m.vertices());
            bool fine = true;
            for (size_t i = 0; i < m.v.size(); i++) fine &= std::isfinite(m.v[i]) && (i % 6 != 5 || (m.v[i] >= 0 && m.v[i] <= 1));
            CHECK(fine);
            if (n % 400) continue;
            Rng rng{ (uint32_t)n };
            double M[9];
            motion::qmat(r.q.pose().q, M);
            for (int j = 0; j < 40; j++) {
                const double px = rng.in(60, 1860), py = rng.in(60, 1020);
                const Vec3 c = lens.ray(px, py), d{ M[0] * c.x + M[1] * c.y + M[2] * c.z, M[3] * c.x + M[4] * c.y + M[5] * c.z, M[6] * c.x + M[7] * c.y + M[8] * c.z };
                double first = 1e9;
                for (double x = 0.2; x < 90 && first > 1e8; x += 0.2) if (g.in_rock(r.q.p + d * x)) first = x;
                float cover = 0;
                for (size_t i = 0; i + 18 <= m.v.size(); i += 18) {
                    const float *A = &m.v[i], *B = A + 6, *C = A + 12;
                    auto side = [&](const float* u, const float* v) { return (v[0] - u[0]) * (py - u[1]) - (v[1] - u[1]) * (px - u[0]); };
                    const double s0 = side(A, B), s1 = side(B, C), s2 = side(C, A);
                    if ((s0 >= 0 && s1 >= 0 && s2 >= 0) || (s0 <= 0 && s1 <= 0 && s2 <= 0)) cover = 1 - (1 - cover) * (1 - std::min({ A[5], B[5], C[5] }));
                }
                if (first < 5) continue;                        // (right by it is seen through more)
                asked++;
                hollow += first < 80 && cover < 0.4f;
                ghost += first > 1e8 && cover > 0.9f && d.z < 0;  // (over the horizon; trees and the falling water are there too)
            }
        }
        // The Companion's Solid walls: more and less, the same of it.
        double cov[3];
        size_t size[3];
        for (int i = 0; i < 3; i++) {
            st.cover = i == 0 ? 0.5f : i == 1 ? 1 : 1.4f;
            m.clear();
            g.draw(r.q.t, Pen(lens, within, 0.5f, &m), st);
            size[i] = m.v.size();
            cov[i] = 0;
            for (size_t j = 5; j < m.v.size(); j += 6) cov[i] += m.v[j];
        }
        CHECK(size[0] == size[1] && size[1] == size[2] && cov[0] < cov[1] && cov[1] < cov[2] * 1.0001);
    }
    std::printf("pictures: solid not seen %ld, seen not solid %ld, of %ld; most vertices %zu; allocations %ld\n", hollow, ghost, asked, most, took);
    CHECK(hollow <= asked / 200 && ghost <= asked / 20);
    CHECK(most < 30000 && took == 0);
}

int main(int c, char** v) {
    const std::string only = c > 1 ? v[1] : "";                 // (a part of it: to run them side by side)
    if (only.empty()) layout(0, 1);
    else if (only[0] >= '0' && only[0] <= '3') layout(only[0] - '0', 4);
    if (only.empty() || only == "numbers") numbers();
    if (only.empty() || only == "walls") walls();
    if (only.empty() || only == "small") small();
    if (only.empty() || only == "play") play();
    if (only.empty() || only == "picture") picture();
    std::printf(fails ? "%d failed\n" : "ar_canyon_test: all passed\n", fails);
    return fails ? 1 : 0;
}
