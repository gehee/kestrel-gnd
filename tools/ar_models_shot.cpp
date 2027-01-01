// A world drawn both ways - every triangle worked out on the processor, and from models the graphics chip keeps - over
// the same made-up flight, with no display: a picture of both side by side, how far apart they are, and what each took.
//
//   ar_models_shot rock|canyon SEED neon|lowpoly OUTDIR SECONDS [SECOND...]
//
// OUTDIR/<world>-<look>-<second>.png: today's on the left, the models' on the right.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "ar/scene.hpp"
#include "tools/test/ar_world_flight.hpp"
#include "tools/test/surfaceless.hpp"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "third_party/stb/stb_image_write.h"

int main(int argc, char** argv) {
    if (argc < 6) { std::fprintf(stderr, "ar_models_shot rock|canyon SEED neon|lowpoly OUTDIR SECONDS [SECOND...]\n"); return 2; }
    using Clock = std::chrono::steady_clock;
    const bool canyon = !std::strcmp(argv[1], "canyon"), low = !std::strcmp(argv[3], "lowpoly");
    const double secs = std::atof(argv[5]);
    ar_pilot::WorldFlight fl(canyon ? ar::GameId::kCanyon : ar::GameId::kSkyRock, (uint32_t)std::atoi(argv[2]), secs);
    if (!fl.up()) { std::printf("not up\n"); return 1; }
    Surfaceless s(1920, 1080);
    if (!s.init()) return 1;
    ar::SceneState st;
    st.look = low ? ar::Look::kLowPoly : ar::Look::kNeon;
    const ar::Lens lens = ar::Lens::fisheye_hfov(s.w, s.h, 128);
    ar::Scene scene[2];
    scene[1].stage.on = true;
    double us[2] = {}, most[2] = {}, made = 0;
    long tris[2] = {}, calls = 0;
    int n = 0;
    std::vector<uint8_t> px[2];
    for (int i = 0; i < fl.size(); i++) {
        fl.to(i);
        bool shot = false;
        for (int k = 6; k < argc; k++) shot |= (int)std::lround(std::atof(argv[k]) * fl.kFps) == i;
        for (int way = 0; way < 2; way++) {
            scene[way].clear();
            const auto a = Clock::now();
            ar::Pen pen(lens, fl.pose(i), 0.5f, &scene[way].mesh);
            if (way) pen.set_stage(&scene[way].stage);
            fl.game().draw(fl.time(i), pen, st);
            const double t = std::chrono::duration<double, std::micro>(Clock::now() - a).count();
            if (fl.game().wave().over()) { us[way] += t; most[way] = std::max(most[way], t); n += way; }
            else if (way) made = std::max(made, t);
            tris[way] += scene[way].mesh.vertices() / 3 + (way ? (long)scene[way].stage.whole().triangles() : 0);
            if (way) calls += (long)scene[way].stage.list.draw.size();
            if (!shot) continue;
            s.begin();
            // A plain sky and ground, as something to see through to.
            const float g[] = { 0, 0, .30f, .40f, .52f, 1, 1920, 0, .30f, .40f, .52f, 1, 0, 1080, .20f, .24f, .16f, 1, 1920, 1080, .20f, .24f, .16f, 1 };
            s.canvas.triangles(g, 4, s.mvp, true);
            if (way) s.canvas.models(scene[way].stage.whole(), s.mvp);
            if (scene[way].mesh.vertices()) s.canvas.triangles(scene[way].mesh.v.data(), scene[way].mesh.vertices(), s.mvp, false);
            px[way] = s.pixels();
        }
        if (!shot) continue;
        long diff = 0, off = 0;
        std::vector<uint8_t> both((size_t)s.w * s.h * 2 * 3);
        for (int y = 0; y < s.h; y++)
            for (int x = 0; x < s.w; x++) {
                int d = 0;
                for (int w = 0; w < 2; w++)
                    for (int c = 0; c < 3; c++) both[((size_t)y * s.w * 2 + (size_t)(w * s.w + x)) * 3 + c] = px[w][((size_t)y * s.w + x) * 4 + c];
                for (int c = 0; c < 3; c++) d = std::max(d, std::abs(px[0][((size_t)y * s.w + x) * 4 + c] - px[1][((size_t)y * s.w + x) * 4 + c]));
                diff += d;
                off += d > 40;
            }
        const std::string to = std::string(argv[4]) + "/" + argv[1] + "-" + argv[3] + "-" + std::to_string(i) + ".png";
        stbi_write_png(to.c_str(), s.w * 2, s.h, 3, both.data(), s.w * 6);
        std::printf("%s: %.2f mean difference, %.2f%% of the pixels by more than 40; %d triangles worked out, or %d and %zu of models in %zu draws\n", to.c_str(), (double)diff / (s.w * s.h),
                    100.0 * (double)off / (s.w * s.h), scene[0].mesh.vertices() / 3, scene[1].mesh.vertices() / 3, scene[1].stage.whole().triangles(), scene[1].stage.list.draw.size());
        std::fflush(stdout);
    }
    n = std::max(1, n);
    std::printf("%s %s, %d pictures: %.0f us mean %.0f most as it was, %.0f us mean %.0f most with models (%.0f at most while it comes up); %ld triangles, %ld; %.1f draws\n", argv[1], argv[3], fl.size(), us[0] / n,
                most[0], us[1] / n, most[1], made, tris[0] / fl.size(), tris[1] / fl.size(), (double)calls / fl.size());
    return 0;
}
