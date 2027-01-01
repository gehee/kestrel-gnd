// A game's cover, the picture AR's page shows of it (mods/<id>/cover.jpg): drawn by the game's own code
// while a made-up quad flies it, over an evening sky. Nothing in it was ever in front of a camera.
//
//   ar_cover <game> --at SECONDS --out cover.ppm        one, 1280 x 720
//   ar_cover <game> --sheet from,step --out sheet.ppm   sixteen moments, to choose from
//     game: gates popup coins tower airrace bando snake island lockdown canyon
//     --look neon|lowpoly (neon)  --seed n  --hfov degrees (105)
//     --from ahead,right,up   seen from there, metres from the quad as it flies (0,0,0), and looking
//     --to ahead,right,up     there (without it: the way the quad looks)
//     --about thing           measured from the middle of what the game put up, north, east and up, instead
//     --roll degrees  --sky dusk|night|sunset|violet|storm
// To a JPEG: ffmpeg -i cover.ppm -q:v 4 cover.jpg
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "ar/canyon.hpp"
#include "ar/scene.hpp"
#include "ar/session.hpp"
#include "tools/test/ar_pilot.hpp"

using namespace ar;

namespace {

struct Sky { const char* name; float haze[3], zenith[3], ground[3]; };
const Sky kSkies[] = {
    { "dusk", { .86f, .77f, .70f }, { .30f, .45f, .68f }, { .33f, .37f, .35f } },
    { "night", { .16f, .34f, .44f }, { .02f, .05f, .12f }, { .03f, .07f, .10f } },
    { "sunset", { .98f, .60f, .36f }, { .20f, .20f, .42f }, { .20f, .17f, .20f } },
    { "violet", { .72f, .42f, .62f }, { .11f, .09f, .30f }, { .12f, .09f, .18f } },
    { "storm", { .52f, .60f, .62f }, { .12f, .18f, .24f }, { .12f, .16f, .17f } },
};

struct Img {
    int w, h;
    std::vector<float> px;
    Img(int w_, int h_) : w(w_), h(h_), px((size_t)w_ * h_ * 3) {}
    // Sky over hazy ground, level where the view is.
    void sky(const Lens& lens, const Pose& po, const Sky& c) {
        double m[9];
        motion::qmat(po.q, m);
        const double k = (double)lens.w / w;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                const Vec3 r = lens.ray((x + .5) * k, (y + .5) * k);
                const double el = std::asin(std::clamp(-(m[6] * r.x + m[7] * r.y + m[8] * r.z), -1., 1.));
                const float u = std::sqrt(std::clamp(el / .9, 0., 1.)), g = std::sqrt(std::clamp(-el / .5, 0., 1.));
                for (int i = 0; i < 3; i++) px[((size_t)y * w + x) * 3 + i] = el > 0 ? c.haze[i] + (c.zenith[i] - c.haze[i]) * u : c.haze[i] * .93f + (c.ground[i] - c.haze[i] * .93f) * g;
            }
    }
    void mesh(const Mesh2D& me, int lens_w) {
        const float k = (float)w / lens_w;
        for (size_t at = 0; at + 18 <= me.v.size(); at += 18) {
            const float* q = &me.v[at];
            const float a[2] = { q[0] * k, q[1] * k }, b[2] = { q[6] * k, q[7] * k }, c[2] = { q[12] * k, q[13] * k };
            const int x0 = std::max(0, (int)std::floor(std::min({ a[0], b[0], c[0] }))), x1 = std::min(w - 1, (int)std::ceil(std::max({ a[0], b[0], c[0] })));
            const int y0 = std::max(0, (int)std::floor(std::min({ a[1], b[1], c[1] }))), y1 = std::min(h - 1, (int)std::ceil(std::max({ a[1], b[1], c[1] })));
            const float d = (b[1] - c[1]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[1] - c[1]);
            if (std::fabs(d) < 1e-9f) continue;
            for (int y = y0; y <= y1; y++)
                for (int x = x0; x <= x1; x++) {
                    const float X = x + .5f, Y = y + .5f;
                    const float l0 = ((b[1] - c[1]) * (X - c[0]) + (c[0] - b[0]) * (Y - c[1])) / d, l1 = ((c[1] - a[1]) * (X - c[0]) + (a[0] - c[0]) * (Y - c[1])) / d, l2 = 1 - l0 - l1;
                    if (l0 < 0 || l1 < 0 || l2 < 0) continue;
                    const float al = l0 * q[5] + l1 * q[11] + l2 * q[17];
                    float* o = &px[((size_t)y * w + x) * 3];
                    for (int i = 0; i < 3; i++) o[i] = std::min(1.f, l0 * q[2 + i] + l1 * q[8 + i] + l2 * q[14 + i] + o[i] * (1 - al));
                }
        }
    }
    // s x s of its pixels to one of `to`, its corner at ox, oy.
    void into(Img* to, int ox, int oy, int s) const {
        for (int y = 0; y < h / s; y++)
            for (int x = 0; x < w / s; x++)
                for (int i = 0; i < 3; i++) {
                    float v = 0;
                    for (int j = 0; j < s; j++) for (int l = 0; l < s; l++) v += px[((size_t)(y * s + j) * w + x * s + l) * 3 + i];
                    to->px[((size_t)(oy + y) * to->w + ox + x) * 3 + i] = v / (s * s);
                }
    }
    bool save(const std::string& path) const {
        FILE* f = std::fopen(path.c_str(), "wb");
        if (!f) return false;
        std::fprintf(f, "P6\n%d %d\n255\n", w, h);
        for (float v : px) std::fputc((int)std::lround(std::clamp(v, 0.f, 1.f) * 255), f);
        return std::fclose(f) == 0;
    }
};

int usage() {
    std::fprintf(stderr, "usage: ar_cover gates|popup|coins|tower|airrace|bando|snake|island|lockdown|canyon --at S | --sheet FROM,STEP --out f.ppm\n"
                         "       [--look neon|lowpoly] [--seed n] [--hfov deg] [--from a,r,u] [--to a,r,u] [--roll deg] [--about thing] [--sky dusk|night|sunset|violet|storm]\n");
    return 2;
}

}  // namespace

int main(int argc, char** argv) {
    static const char* const kNames[] = { "gates", "popup", nullptr, "coins", "tower", "airrace", "bando", "snake", "island", "lockdown", "canyon" };
    if (argc < 2) return usage();
    int which = -1;
    for (int i = 0; i < 11; i++) if (kNames[i] && !std::strcmp(argv[1], kNames[i])) which = i;
    if (which < 0) return usage();
    double at = -1, from = 0, step = 0, hfov = 105, roll = 0;
    uint32_t seed = 1;
    Vec3 eye, to;
    bool aimed = false, about = false;
    const Sky* sky = &kSkies[0];
    std::string out;
    SceneState st;
    for (int i = 2; i + 1 < argc; i += 2) {
        const std::string a = argv[i];
        const char* v = argv[i + 1];
        auto place = [&](Vec3* p) { double u = 0; const bool ok = std::sscanf(v, "%lf,%lf,%lf", &p->x, &p->y, &u) == 3; p->z = -u; return ok; };
        if (a == "--at") at = std::atof(v);
        else if (a == "--sheet") { if (std::sscanf(v, "%lf,%lf", &from, &step) != 2) return usage(); }
        else if (a == "--out") out = v;
        else if (a == "--look") st.look = std::strcmp(v, "neon") ? Look::kLowPoly : Look::kNeon;
        else if (a == "--seed") seed = (uint32_t)std::atoi(v);
        else if (a == "--hfov") hfov = std::atof(v);
        else if (a == "--about") about = !std::strcmp(v, "thing");
        else if (a == "--sky") { for (const Sky& k : kSkies) if (!std::strcmp(k.name, v)) sky = &k; }
        else if (a == "--roll") roll = std::atof(v);
        else if (a == "--from") { if (!place(&eye)) return usage(); }
        else if (a == "--to") { if (!place(&to)) return usage(); aimed = true; }
        else return usage();
    }
    if (out.empty() || (at < 0 && step <= 0)) return usage();
    const Lens lens = Lens::fisheye_hfov(1920, 1080, hfov);

    // The course: a made-up one, gates in a bend.
    std::vector<GateNed> course;
    for (int i = 0; i < 6; i++) {
        const double a = i * 60 * kDeg;
        GateNed g;
        g.c = { 34 * std::sin(a), 34 - 34 * std::cos(a), -7 - 2.5 * std::sin(2 * a) };
        g.heading = i * 60;
        g.size = 6;
        course.push_back(g);
    }
    st.pass_t.assign(course.size(), -1e9);
    st.pass_p.assign(course.size(), Vec3());

    Games games;
    if (which) games.set((GameId)which, seed);
    Game* g = games.game();
    Field f;
    f.known = true;
    f.radius = f.limit = 120;
    f.lens = lens;
    ar_pilot::Pilot q;
    Race race;
    race.set_gates(course);
    double way = 0;
    auto fly = [&] {
        Vec3 t[2];
        int n = g ? g->targets(t, 2) : 0;
        if (which == 3 && static_cast<const CoinRun*>(g)->set() < CoinRun::kCoins) n = 0;   // (still setting them)
        if (!which) {   // round the course, on its circle
            way += 9 * 0.01 / 34;
            q.to({ 34 * std::sin(way + 0.12), 34 - 34 * std::cos(way + 0.12), -7 - 2.5 * std::sin(2 * (way + 0.12)) }, 9);
            std::vector<RaceEvent> ev;
            race.step(q.t, q.p, &ev);
        } else if (g->wave().waiting() || g->wave().running()) q.to({ 0, 0, -10 }, 5, true);
        else if (which == 7) ar_pilot::fly_snake(q, *static_cast<const Snake*>(g), 9);
        else if (which == 8) ar_pilot::fly_rock(q, *static_cast<const SkyRock*>(g), 9);
        else if (which == 9) ar_pilot::fly_lockdown(q, *static_cast<const Lockdown*>(g), { 25, 0, -10 });
        else if (which == 10) ar_pilot::fly_canyon(q, *static_cast<const Canyon*>(g), 7);
        else {
            if (which == 5) ar_pilot::bank_for(q, *static_cast<const AirRace*>(g));
            if (-q.p.z < 9 && q.t < 4) q.to({ 0, 0, -10 }, 6);
            else if (n) q.to(t[0], 10);
            else q.to({ 45 * std::cos(q.t / 4), 45 * std::sin(q.t / 4), -11 }, 10);
        }
        f.flown.add(q.p);
        if (g) g->step(q.t, q.pose(), f);
    };
    auto draw = [&](Img* to_img) {
        Pose po = q.pose();
        if (aimed || norm(eye) > 0) {
            const double way_to = about ? 0 : q.yaw * kDeg;
            const Vec3 fw{ std::cos(way_to), std::sin(way_to), 0 }, rt{ -fw.y, fw.x, 0 };
            const Vec3 mid = !about || !g ? q.p : which == 4 ? static_cast<const DiveTower*>(g)->ring(1).c : g->wave().middle();
            auto place = [&](const Vec3& v) { return mid + fw * v.x + rt * v.y + Vec3{ 0, 0, v.z }; };
            po.p = place(eye);
            if (aimed) {
                const Vec3 d = place(to) - po.p;
                po.q = motion::qmul(from_euler(roll, -std::atan2(d.z, std::hypot(d.x, d.y)) / kDeg, std::atan2(d.y, d.x) / kDeg), camera_mount(0));
            }
        }
        to_img->sky(lens, po, *sky);
        Mesh2D me;
        if (which) g->draw(q.t, Pen(lens, po, .5f, &me), st);
        else {
            Scene sc;
            build_scene(lens, po, course, race, q.t, st, &sc);
            me = sc.mesh;
        }
        to_img->mesh(me, lens.w);
    };
    if (at >= 0) {
        while (q.t < at) fly();
        Img big(2560, 1440), small(1280, 720);
        draw(&big);
        big.into(&small, 0, 0, 2);
        return small.save(out) ? 0 : 1;
    }
    Img sheet(4 * 480, 4 * 270);
    for (int i = 0; i < 16; i++) {
        while (q.t < from + i * step) fly();
        Img one(480, 270);
        draw(&one);
        one.into(&sheet, i % 4 * 480, i / 4 * 270, 1);
    }
    return sheet.save(out) ? 0 : 1;
}
