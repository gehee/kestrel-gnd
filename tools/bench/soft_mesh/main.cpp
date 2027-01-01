// How fast a receiver without a graphics chip draws the AR (render/soft_mesh): AR Gates by its own code on a made-up
// course, or a game's pictures recorded with modkit-check --meshes. See README.md.
//
//   soft-mesh-bench draw [GAME.mesh...]             times it, nothing on a screen
//   soft-mesh-bench lap                             where in a lap the time goes
//   soft-mesh-bench check [GAME.mesh...]            against a plain drawing of the same triangles
//   soft-mesh-bench picture OUT.ppm [SECOND|GAME.mesh N]
#include <sys/resource.h>
#include <time.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "course.hpp"
#include "render/soft_mesh.hpp"

using render::SoftMesh;

namespace {

constexpr int kW = 1920, kH = 1080;
constexpr size_t kPx = (size_t)kW * kH;

double now_ms() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}
void sleep_until(double ms) {
    timespec t = { (time_t)(ms / 1e3), (long)(std::fmod(ms, 1e3) * 1e6) };
    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, nullptr) != 0) {}
}
double cpu_ms() {   // this program's, every thread
    rusage u;
    getrusage(RUSAGE_SELF, &u);
    return (double)(u.ru_utime.tv_sec + u.ru_stime.tv_sec) * 1e3 + (double)(u.ru_utime.tv_usec + u.ru_stime.tv_usec) / 1e3;
}
struct Cores { long busy = 0, all = 0; };
Cores cores() {     // all of them together, whoever keeps them busy
    Cores c;
    if (FILE* f = fopen("/proc/stat", "r")) {
        long v[8] = {};
        if (fscanf(f, "cpu %ld %ld %ld %ld %ld %ld %ld %ld", v, v + 1, v + 2, v + 3, v + 4, v + 5, v + 6, v + 7) == 8) {
            for (long x : v) c.all += x;
            c.busy = c.all - v[3] - v[4];
        }
        fclose(f);
    }
    return c;
}

struct Times {
    std::vector<double> v;
    double at(double share) {
        if (v.empty()) return 0;
        std::sort(v.begin(), v.end());
        return v[std::min(v.size() - 1, (size_t)(share * (double)v.size()))];
    }
    double mean() const {
        double s = 0;
        for (double x : v) s += x;
        return v.empty() ? 0 : s / (double)v.size();
    }
};

// What stands in for the HUD: panels with text, in the corners and along the foot.
std::vector<uint32_t> made_up_hud() {
    std::vector<uint32_t> h(kPx);
    auto panel = [&](int x0, int y0, int w, int hh) {
        for (int y = y0; y < y0 + hh; y++)
            for (int x = x0; x < x0 + w; x++) {
                const bool ink = (y - y0) % 30 > 6 && (y - y0) % 30 < 26 && ((x * 7 + (y - y0) / 30 * 13) % 17) < 6;
                h[(size_t)y * kW + x] = ink ? 0xfff0f4f8u : 0x60101820u;
            }
    };
    panel(40, 40, 360, 90), panel(1520, 40, 360, 90), panel(40, 800, 300, 240), panel(1580, 800, 300, 240), panel(760, 980, 400, 60);
    return h;
}

// A game's pictures, kept as they are in the file: the goggles have little memory to spare.
struct Recorded {
    struct Vertex { float x, y; uint8_t c[4]; };
    struct Model { float x[3], y[3], u[3], v[3]; uint32_t colour; int32_t image, whole; };
    struct Picture { std::vector<Vertex> mesh; std::vector<Model> models; };
    std::vector<Picture> picture;
    std::map<int32_t, std::shared_ptr<scene3d::Model>> image;
    bool read(const char* path) {
        FILE* f = fopen(path, "rb");
        if (!f) return false;
        auto figure = [&](int32_t* v) { return fread(v, 4, 1, f) == 1; };
        char mark[4];
        const bool models = fread(mark, 1, 4, f) == 4 && !memcmp(mark, "SOFT", 4);   // (the older ones: meshes only)
        if (!models) rewind(f);
        int32_t n;
        while (figure(&n) && n < 300000) {
            if (n == -1) {
                int32_t id, w, h;
                if (!figure(&id) || !figure(&w) || !figure(&h) || w < 1 || h < 1 || w > 4096 || h > 4096) break;
                auto m = std::make_shared<scene3d::Model>();
                m->texture.w = w, m->texture.h = h;
                m->texture.rgba.resize((size_t)w * h * 4);
                if (fread(m->texture.rgba.data(), 1, m->texture.rgba.size(), f) != m->texture.rgba.size()) break;
                image[id] = m;
                continue;
            }
            Picture p;
            if (n < 0) break;
            p.mesh.resize((size_t)n);
            if (fread(p.mesh.data(), sizeof(Vertex), p.mesh.size(), f) != p.mesh.size()) break;
            if (models) {
                if (!figure(&n) || n < 0 || n > 300000) break;
                p.models.resize((size_t)n);
                if (fread(p.models.data(), sizeof(Model), p.models.size(), f) != p.models.size()) break;
            }
            picture.push_back(std::move(p));
        }
        fclose(f);
        return !picture.empty();
    }
    void get(size_t i, std::vector<float>* v, std::vector<scene3d::SoftTri>* models) const {   // v: 6 floats a vertex
        v->clear();
        models->clear();
        for (const Vertex& q : picture[i].mesh) {
            v->insert(v->end(), { q.x, q.y });
            for (uint8_t c : q.c) v->push_back(c / 255.0f);
        }
        for (const Model& q : picture[i].models) {
            scene3d::SoftTri t;
            memcpy(t.x, q.x, 48);
            t.colour = q.colour, t.whole = q.whole;
            const auto m = image.find(q.image);
            t.image = m == image.end() ? nullptr : m->second.get();
            models->push_back(t);
        }
    }
};

struct Screen {   // the layer's three buffers
    std::unique_ptr<uint32_t[]> b[3];
    int turn = 0;
    Screen() { for (auto& x : b) x = std::make_unique<uint32_t[]>(kPx); }
};

void run(const char* what, const Recorded* game, const uint32_t* hud, Screen& screen, int threads, int hz) {
    SoftMesh soft(kW, kH, threads);
    soft.set_hud(hud);
    Course course(soft.width(), soft.height());
    ar::Scene scene;
    Times build, draw, all;
    std::vector<float> shot;
    std::vector<scene3d::SoftTri> models;
    double triangles = 0, tiles = 0;
    int late = 0;
    const int n = hz ? hz * 4 : 200;
    for (int i = 0; i < 3; i++) soft.draw(nullptr, 0, screen.b[i].get(), i);
    const Cores was = cores();
    const double cpu0 = cpu_ms(), t0 = now_ms();
    for (int i = 0; i < n; i++) {
        if (hz) {
            const double due = t0 + i * 1e3 / hz;
            if (now_ms() > due + 1e3 / hz) { late++; continue; }   // its time is over: this picture is left out
            sleep_until(due);
        }
        if (game) game->get((size_t)i % game->picture.size(), &shot, &models);   // (not in the time)
        const double a = now_ms();
        const std::vector<float>* v = game ? &shot : &scene.mesh.v;
        if (!game) course.scene(hz ? (double)i / hz : Course::kLapS * i / n, &scene);
        const double b = now_ms();
        tiles += soft.draw(models.data(), (int)models.size(), v->data(), (int)(v->size() / 6), screen.b[screen.turn].get(), screen.turn);
        screen.turn = (screen.turn + 1) % 3;
        const double c = now_ms();
        build.v.push_back(b - a), draw.v.push_back(c - b), all.v.push_back(c - a);
        triangles += (double)(v->size() / 18 + models.size());
    }
    const double took = now_ms() - t0, cpu = cpu_ms() - cpu0, made = (double)all.v.size();
    const Cores is = cores();
    char pace[16] = "flat out";
    if (hz) snprintf(pace, sizeof pace, "%d a second", hz);
    printf("%-14s %d thread%s %-12s %6.1f a second  scene %5.2f  draw %5.2f  (95%%: %5.2f, longest %5.2f) ms  this %3.0f%% of a core, all cores %2.0f%%", what, threads,
           threads == 1 ? " " : "s", pace, made * 1e3 / took, build.mean(), draw.mean(), draw.at(0.95), draw.at(1), cpu * 100 / took,
           is.all > was.all ? 100.0 * (double)(is.busy - was.busy) / (double)(is.all - was.all) : 0.0);
    if (hz) printf("  left out %d of %d", late, n);
    printf("  (%.0f triangles, %.0f%% of the screen)\n", triangles / made, tiles / made * 25600 / (double)kPx);
    fflush(stdout);
}

void write_picture(const char* path, const uint32_t* px) {   // over a made-up sky and ground
    FILE* f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", kW, kH);
    std::vector<uint8_t> row(kW * 3);
    for (int y = 0; y < kH; y++) {
        for (int x = 0; x < kW; x++) {
            const uint32_t p = px[(size_t)y * kW + x], a = p >> 24;
            const int sky[3] = { 96, 132, 170 }, land[3] = { 62, 92, 58 };
            for (int k = 0; k < 3; k++) row[(size_t)x * 3 + k] = (uint8_t)(((p >> (16 - 8 * k) & 255) * a + (y < 560 ? sky : land)[k] * (255 - a)) / 255);
        }
        fwrite(row.data(), 1, row.size(), f);
    }
    fclose(f);
}

// What a texture has there, premultiplied: of its copy that is 2, 4, 8... times as small, between the four places around.
void looked_up(const scene3d::SoftTri& m, double u, double v, double crowded, double* out) {
    const scene3d::Texture& x = m.image->texture;
    int l = 0;
    while ((std::max(x.w, x.h) >> l) > 1 && crowded > 2 * std::pow(4, l)) l++;
    const int w = std::max(1, x.w >> l), h = std::max(1, x.h >> l), bw = x.w / w, bh = x.h / h;
    const bool again = !(x.w & (x.w - 1)) && !(x.h & (x.h - 1));
    const double px = u * w - 0.5, py = v * h - 0.5, fx = px - std::floor(px), fy = py - std::floor(py);
    for (int k = 0; k < 4; k++) out[k] = 0;
    for (int q = 0; q < 4; q++) {
        int sx = (int)std::floor(px) + (q & 1), sy = (int)std::floor(py) + (q >> 1);
        sx = again ? sx & (w - 1) : std::clamp(sx, 0, w - 1), sy = again ? sy & (h - 1) : std::clamp(sy, 0, h - 1);
        const double part = (q & 1 ? fx : 1 - fx) * (q >> 1 ? fy : 1 - fy) / (bw * bh);
        for (int yy = sy * bh; yy < (sy + 1) * bh; yy++)
            for (int xx = sx * bw; xx < (sx + 1) * bw; xx++) {
                const uint8_t* c = &x.rgba[((size_t)yy * x.w + xx) * 4];
                const double al = m.whole ? 1 : c[3] / 255.0;
                for (int k = 0; k < 3; k++) out[k] += part * al * c[k] / 255;
                out[3] += part * al;
            }
    }
}

// Every pixel asks every triangle, in doubles; enlarged as the real one does it.
void plain(const std::vector<scene3d::SoftTri>& models, const std::vector<float>& v, std::vector<double>* big) {
    const int w = kW / 2, h = kH / 2;
    std::vector<double> px((size_t)(w + 2) * (h + 2) * 4);
    auto at = [&](int x, int y) { return &px[((size_t)(y + 1) * (w + 2) + x + 1) * 4]; };
    for (size_t i = 0; i < models.size() + v.size() / 18; i++) {
        const scene3d::SoftTri* const m = i < models.size() ? &models[i] : nullptr;
        float own[18];
        if (m) for (int k = 0; k < 3; k++) {
            own[6 * k] = m->x[k], own[6 * k + 1] = m->y[k];
            for (int q = 0; q < 4; q++) own[6 * k + 2 + q] = (float)(m->colour >> (q == 3 ? 24 : 16 - 8 * q) & 255) / 255;
        }
        const float *a = m ? own : &v[(i - models.size()) * 18], *b = a + 6, *c = a + 12;
        const double area = ((double)b[0] - a[0]) * (c[1] - a[1]) - ((double)c[0] - a[0]) * (b[1] - a[1]);
        if (std::fabs(area) < 1e-5) continue;
        double crowded = 0;                        // the texture's pixels to one that is drawn, squared, the way there are most
        if (m && m->image) {
            const double tw = m->image->texture.w / area, th = m->image->texture.h / area, x1 = b[0] - a[0], y1 = b[1] - a[1], x2 = c[0] - a[0], y2 = c[1] - a[1];
            const double u1 = m->u[1] - m->u[0], u2 = m->u[2] - m->u[0], v1 = m->v[1] - m->v[0], v2 = m->v[2] - m->v[0];
            const double right = std::hypot((u1 * y2 - u2 * y1) * tw, (v1 * y2 - v2 * y1) * th), down = std::hypot((u2 * x1 - u1 * x2) * tw, (v2 * x1 - v1 * x2) * th);
            crowded = std::max(right * right, down * down);
        }
        const int y0 = std::max(0, (int)std::floor(std::min({ a[1], b[1], c[1] }))), y1 = std::min(h - 1, (int)std::ceil(std::max({ a[1], b[1], c[1] })));
        const int x0 = std::max(0, (int)std::floor(std::min({ a[0], b[0], c[0] }))), x1 = std::min(w - 1, (int)std::ceil(std::max({ a[0], b[0], c[0] })));
        for (int y = y0; y <= y1; y++)
            for (int x = x0; x <= x1; x++) {
                const double X = x + 0.5, Y = y + 0.5;
                const double wb = ((X - a[0]) * (c[1] - a[1]) - ((double)c[0] - a[0]) * (Y - a[1])) / area;
                const double wc = (((double)b[0] - a[0]) * (Y - a[1]) - (X - a[0]) * (b[1] - a[1])) / area, wa = 1 - wb - wc;
                if (wa < 0 || wb < 0 || wc < 0) continue;
                double* d = at(x, y);
                double t[4] = { 1, 1, 1, 1 };
                if (m && m->image) looked_up(*m, wa * m->u[0] + wb * m->u[1] + wc * m->u[2], wa * m->v[0] + wb * m->v[1] + wc * m->v[2],
                                             crowded, t);
                const double al = (wa * a[5] + wb * b[5] + wc * c[5]) * t[3];
                for (int k = 0; k < 4; k++) d[k] = std::min(1.0, (wa * a[2 + k] + wb * b[2 + k] + wc * c[2 + k]) * t[k] + d[k] * (1 - al));
            }
    }
    big->assign(kPx * 4, 0);
    for (int y = 0; y < kH; y++)
        for (int x = 0; x < kW; x++)
            for (int k = 0; k < 4; k++) {
                const int cx = x / 2, cy = y / 2, nx = cx + (x & 1 ? 1 : -1), ny = cy + (y & 1 ? 1 : -1);
                (*big)[((size_t)y * kW + x) * 4 + k] = (9 * at(cx, cy)[k] + 3 * at(nx, cy)[k] + 3 * at(cx, ny)[k] + at(nx, ny)[k]) / 16;
            }
}

// How many of the lit pixels are off by more than `most` of 255, as they look over black and over white.
bool same(const char* what, const std::vector<scene3d::SoftTri>& m, const std::vector<float>& v, const uint32_t* px, int most) {
    std::vector<double> ref;
    plain(m, v, &ref);
    size_t lit = 0, off = 0;
    double sum = 0, worst = 0, worst_a = 0;
    for (size_t i = 0; i < kPx; i++) {
        const double* r = &ref[i * 4];
        const uint32_t p = px[i];
        const double a = p >> 24;
        lit += r[3] > 0 || a > 0;
        double d = std::fabs(a - 255 * r[3]);
        worst_a = std::max(worst_a, d);
        for (int k = 0; k < 3; k++) d = std::max(d, std::fabs((p >> (16 - 8 * k) & 255) * a / 255 - std::min(255 * r[k], 255 * r[3])));
        sum += d, off += d > most, worst = std::max(worst, d);
    }
    // (Colours are worked out before they are enlarged: a pixel at the edge of something solid over something you see
    // through is a little off. None by much: under 2 of 255 on average, 6 where a picture is nothing but thin
    // lines, each bright one beside its dark rim: up to 4 in 100 are off by more than `most` there. How much is covered is right everywhere.)
    const bool ok = lit > 1000 && worst_a < 10 && off * 25 < lit && worst < 80 && sum < 8 * (double)lit;
    printf("%-22s %7zu pixels lit, %5zu off by more than %d, %.2f off on average, %.0f at most (how much it covers: %.0f): %s\n", what, lit, off, most, sum / (double)std::max<size_t>(lit, 1), worst, worst_a, ok ? "ok" : "WRONG");
    return ok;
}

int check(int games, char** path) {
    bool ok = true;
    auto hud = made_up_hud();
    Screen s;
    uint32_t seed = 7;
    auto rnd = [&](float lo, float hi) { return seed = seed * 1103515245u + 12345u, lo + (hi - lo) * (float)(seed >> 8 & 0xffff) / 65535.0f; };
    std::vector<float> v;
    for (int i = 0; i < 60; i++) {   // every kind, some over the edges of the screen
        const float x = rnd(-50, 1010), y = rnd(-50, 590), size = i % 3 ? 45.0f : 350.0f, a = i % 4 ? rnd(0.1f, 1) : 1;
        float c[3] = { a * rnd(0, 1), a * rnd(0, 1), a * rnd(0, 1) };
        for (int k = 0; k < 3; k++) {
            const float l = i % 3 == 0 ? 1 : rnd(0, 1);
            if (i % 3 == 2) for (float& q : c) q = a * l * rnd(0, 1);
            v.insert(v.end(), { x + rnd(-size, size), y + rnd(-size, size) });
            for (float q : c) v.push_back(i % 3 == 1 ? q * l : q);
            v.push_back(i % 3 ? a * l : a);
        }
    }
    SoftMesh one(kW, kH, 1), three(kW, kH, 3);
    one.draw(v.data(), (int)v.size() / 6, s.b[0].get(), 0);
    three.draw(v.data(), (int)v.size() / 6, s.b[1].get(), 1);
    const bool alike = !memcmp(s.b[0].get(), s.b[1].get(), kPx * 4);
    printf("one thread and three   %s\n", alike ? "the same: ok" : "WRONG");
    ok = ok && alike && same("made-up triangles", {}, v, s.b[0].get(), 24);

    // AR Gates, and games: after many pictures into the same buffers, it is as if drawn for the first time.
    Course course(one.width(), one.height());
    ar::Scene scene;
    for (int i = 0; i <= 300; i++) {
        course.scene(i / 60.0, &scene);
        one.draw(scene.mesh.v.data(), scene.mesh.vertices(), s.b[i % 3].get(), i % 3);
    }
    ok = same("AR Gates", {}, scene.mesh.v, s.b[0].get(), 24) && ok;
    for (int g = 0; g < games; g++) {
        Recorded r;
        if (!r.read(path[g])) { printf("cannot read %s\n", path[g]); return 1; }
        const size_t n = std::min<size_t>(r.picture.size(), 301);
        std::vector<float> v;
        std::vector<scene3d::SoftTri> m;
        for (size_t i = 0; i < n; i++) r.get(i, &v, &m), one.draw(m.data(), (int)m.size(), v.data(), (int)v.size() / 6, s.b[i % 3].get(), (int)(i % 3));
        ok = same(strrchr(path[g], '/') ? strrchr(path[g], '/') + 1 : path[g], m, v, s.b[(n - 1) % 3].get(), 24) && ok;
    }

    // The HUD stays on top, and is back as it was once the AR is gone.
    SoftMesh h(kW, kH, 2);
    h.set_hud(hud.data());
    for (int i = 0; i < 6; i++) h.draw(scene.mesh.v.data(), scene.mesh.vertices(), s.b[i % 3].get(), i % 3);
    bool top = true;
    for (size_t i = 0; i < kPx; i++) top = top && (hud[i] >> 24 != 255 || s.b[0][i] == hud[i]);
    for (int i = 0; i < 3; i++) h.draw(nullptr, 0, s.b[i].get(), i);
    bool back = true;
    for (auto& b : s.b) back = back && !memcmp(b.get(), hud.data(), kPx * 4);
    for (int y = 100; y < 140; y++) for (int x = 900; x < 1000; x++) hud[(size_t)y * kW + x] = 0xffff0000u;
    h.hud_changed(900, 100, 100, 40);
    const int few = h.draw(nullptr, 0, s.b[0].get(), 0);
    const bool fresh = !memcmp(s.b[0].get(), hud.data(), kPx * 4) && few > 0 && few < 60;
    printf("HUD on top %s, back after the AR %s, changed in part %s\n", top ? "ok" : "WRONG", back ? "ok" : "WRONG", fresh ? "ok" : "WRONG");
    ok = ok && top && back && fresh;
    puts(ok ? "soft_mesh: ok" : "soft_mesh: FAILED");
    return ok ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "count") {   // for a profiler: one thread, a lap in 40 pictures (or: one moment of it, or a game)
        Screen s;
        SoftMesh soft(kW, kH, 1);
        Course course(soft.width(), soft.height());
        ar::Scene scene;
        Recorded r;
        std::vector<float> v;
        std::vector<scene3d::SoftTri> models;
        const bool game = argc > 2 && r.read(argv[2]);
        const double at = argc > 2 && !game ? atof(argv[2]) : -1;
        for (int i = 0; i < 40; i++) {
            if (game) r.get((size_t)i % r.picture.size(), &v, &models);
            else course.scene(at >= 0 ? at + i / 60.0 : Course::kLapS * i / 40, &scene);
            const std::vector<float>& m = game ? v : scene.mesh.v;
            soft.draw(models.data(), (int)models.size(), m.data(), (int)m.size() / 6, s.b[i % 3].get(), i % 3);
        }
        return 0;
    }
    if (mode == "lap") {   // where in a lap of AR Gates the time goes, and what the streaks and the rest take
        Screen sc;
        SoftMesh soft(kW, kH, 1);
        Course lean(soft.width(), soft.height()), full(soft.width(), soft.height(), false);
        puts("second   lean ms  triangles  of the screen     as elsewhere ms  triangles  of the screen");
        for (int i = 0; i < 200; i++) {
            printf("%5.1f", i * 0.1);
            for (Course* c : { &lean, &full }) {
                ar::Scene scene;
                c->scene(i * 0.1, &scene);
                Times t;
                int tiles = 0;
                for (int k = 0; k < 9; k++) {
                    const double t0 = now_ms();
                    tiles = soft.draw(scene.mesh.v.data(), scene.mesh.vertices(), sc.b[k % 3].get(), k % 3);
                    t.v.push_back(now_ms() - t0);
                }
                printf("   %8.3f  %6d  %3.0f%%         ", t.at(0.5), scene.mesh.vertices() / 3, tiles * 25600.0 / (double)kPx);
            }
            puts("");
        }
        return 0;
    }
    if (mode == "check") return check(argc - 2, argv + 2);
    Screen screen;
    std::vector<uint32_t> hud = made_up_hud();
    if (mode == "picture" && argc > 2) {
        SoftMesh soft(kW, kH, 2);
        soft.set_hud(hud.data());
        if (argc > 4) {
            Recorded r;
            if (!r.read(argv[3])) return 1;
            std::vector<float> v;
            std::vector<scene3d::SoftTri> m;
            r.get(std::min((size_t)atoi(argv[4]), r.picture.size() - 1), &v, &m);
            soft.draw(m.data(), (int)m.size(), v.data(), (int)v.size() / 6, screen.b[0].get(), 0);
        } else {
            Course course(soft.width(), soft.height(), !getenv("NOT_LEAN"));   // (to compare)
            ar::Scene scene;
            const double at = argc > 3 ? atof(argv[3]) : 3;
            for (double t = 0; t < at; t += 1 / 60.0) course.scene(t, &scene);
            course.scene(at, &scene);
            soft.draw(scene.mesh.v.data(), scene.mesh.vertices(), screen.b[0].get(), 0);
        }
        write_picture(argv[2], screen.b[0].get());
        return 0;
    }
    if (mode != "draw") {
        fprintf(stderr, "usage: soft-mesh-bench draw [GAME.mesh...] | check [GAME.mesh...] | picture OUT.ppm [SECOND | GAME.mesh N]\n");
        return 2;
    }
    printf("The AR drawn by the processor: %dx%d, drawn at half that, with a HUD over it\n", kW, kH);
    for (int threads = 1; threads <= 3; threads++) run("AR Gates", nullptr, hud.data(), screen, threads, 0);
    for (int hz : { 60, 100 }) run("AR Gates", nullptr, hud.data(), screen, 2, hz);
    for (int i = 2; i < argc; i++) {
        Recorded r;
        if (!r.read(argv[i])) { fprintf(stderr, "cannot read %s\n", argv[i]); continue; }
        std::string name = strrchr(argv[i], '/') ? strrchr(argv[i], '/') + 1 : argv[i];
        name = name.substr(0, name.find('.'));
        run(name.c_str(), &r, hud.data(), screen, 2, 0);
        run(name.c_str(), &r, hud.data(), screen, 2, 60);
    }
    rusage u;
    getrusage(RUSAGE_SELF, &u);
    printf("memory: %ld MB at the most\n", u.ru_maxrss / 1024);
    return 0;
}
