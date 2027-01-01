// The gallery's AR simulation (hud/ar_sim) of a DVR video, on this machine: any game over a recorded
// flight, by the same code as the goggles. Without the HUD's words (hud/osd_ar.cpp has those).
//
//   ffmpeg -ss 40 -i dvr/fpvOS_x.mp4 -vf scale=960:540 -f rawvideo -pix_fmt rgb24 - |
//     ar_sim_video --video dvr/fpvOS_x.mp4 --ar ar --from 40 --size 960x540 --game canyon |
//     ffmpeg -f rawvideo -pix_fmt rgb24 -s 960x540 -r 60 -i - out.mp4
//
//   --fps (60), --look neon|lowpoly. What it costs, and how far through the flight had to be run, on stderr.
#include <unistd.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "ar/games.hpp"
#include "hud/ar_sim.hpp"

using namespace ar;

namespace {

void tri(std::vector<uint8_t>& px, int w, int h, const float* A, const float* B, const float* C, float s) {
    const float ax = A[0] * s, ay = A[1] * s, bx = B[0] * s, by = B[1] * s, cx = C[0] * s, cy = C[1] * s;
    const int x0 = std::max(0, (int)std::floor(std::min({ ax, bx, cx }))), x1 = std::min(w - 1, (int)std::ceil(std::max({ ax, bx, cx })));
    const int y0 = std::max(0, (int)std::floor(std::min({ ay, by, cy }))), y1 = std::min(h - 1, (int)std::ceil(std::max({ ay, by, cy })));
    const float d = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy);
    if (std::fabs(d) < 1e-9f) return;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            const float X = x + 0.5f, Y = y + 0.5f;
            const float l0 = ((by - cy) * (X - cx) + (cx - bx) * (Y - cy)) / d, l1 = ((cy - ay) * (X - cx) + (ax - cx) * (Y - cy)) / d, l2 = 1 - l0 - l1;
            if (l0 < 0 || l1 < 0 || l2 < 0) continue;
            uint8_t* p = &px[((size_t)y * w + x) * 3];
            const float al = l0 * A[5] + l1 * B[5] + l2 * C[5];   // premultiplied; alpha 0 adds light
            for (int i = 0; i < 3; i++) {
                const float v = l0 * A[2 + i] + l1 * B[2 + i] + l2 * C[2 + i] + p[i] / 255.0f * (1 - al);
                p[i] = (uint8_t)std::lround(std::min(1.0f, std::max(0.0f, v)) * 255);
            }
        }
}

int usage() {
    std::fprintf(stderr, "usage: ar_sim_video --video f.mp4 --ar DIR --from S --size WxH --game popup|coins|tower|airrace|bando|snake|skyrock|lockdown|canyon|none [--fps 60] [--look neon|lowpoly]\n");
    return 2;
}

}  // namespace

int main(int argc, char** argv) {
    std::string video, dir;
    double from = 0, fps = 60;
    int w = 0, h = 0;
    Look look = (Look)0;
    hud::ArSim::Play p;
    p.home = true;
    for (int i = 1; i + 1 < argc; i += 2) {
        const std::string a = argv[i], v = argv[i + 1];
        if (a == "--video") video = v;
        else if (a == "--ar") dir = v;
        else if (a == "--from") from = std::atof(v.c_str());
        else if (a == "--fps") fps = std::atof(v.c_str());
        else if (a == "--size") { if (std::sscanf(v.c_str(), "%dx%d", &w, &h) != 2) return usage(); }
        else if (a == "--look") look = (Look)(v == "lowpoly");
        else if (a == "--game") {
            static const char* const kNames[] = { "none", "popup", nullptr, "coins", "tower", "airrace", "bando", "snake", "skyrock", "lockdown", "canyon" };
            int g = -1;
            for (int k = 0; k < 11; k++) if (kNames[k] && v == kNames[k]) g = k;
            if (g < 0) return usage();
            p.x.game = (GameId)g;
        } else return usage();
    }
    if (video.empty() || dir.empty() || w <= 0 || h <= 0) return usage();
    FILE* pictures = fdopen(dup(1), "wb");   // (what is said goes with the errors)
    dup2(2, 1);
    SessionConfig c;
    c.pose.ekf = true;
    hud::ArSim sim(video, dir, c, nullptr);
    auto ms = [] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
    while (sim.state() == hud::ArSim::State::Reading) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    if (sim.state() == hud::ArSim::State::None) { std::fprintf(stderr, "%s\n", sim.why().c_str()); return 1; }
    std::vector<uint8_t> px((size_t)w * h * 3);
    Scene sc;
    int n = 0, drawn = 0, outside = 0;
    double most = 0, all = 0, caught = 0;
    size_t vertices = 0;
    for (; std::fread(px.data(), 1, px.size(), stdin) == px.size(); n++) {
        hud::SimFlight::Shown pic;
        const double at = from + n / fps, t0 = ms();
        double took = 0;
        bool ok = false;
        while (true) {
            const double t1 = ms();
            ok = sim.frame(at, p, [&](Session& s, const hud::SimFlight::Shown&) { s.set_style(look); }, &sc, &pic);
            took = ms() - t1;
            if (ok || sim.outside()) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));   // (it is being run through)
        }
        if (n == 0) caught = ms() - t0;
        else { most = std::max(most, took); all += took; }
        if (ok) {
            drawn++;
            vertices = std::max(vertices, (size_t)sc.mesh.vertices());
            const float s = (float)w / (float)pic.w;
            for (size_t i = 0; i + 18 <= sc.mesh.v.size(); i += 18) tri(px, w, h, &sc.mesh.v[i], &sc.mesh.v[i + 6], &sc.mesh.v[i + 12], s);
        } else outside++;
        if (n % 60 == 0) std::fprintf(stderr, "%.1f s: %s, %zu vertices, %s | %s | %s\n", at, ok ? (sim.armed() ? "armed" : "not armed") : "not recorded", ok ? sc.mesh.vertices() : 0,
                                      sc.race.need.c_str(), sc.game.show ? sc.game.title : "", sc.game.show ? sc.game.sub : "");
        std::fwrite(px.data(), 1, px.size(), pictures);
    }
    std::fprintf(stderr, "%d pictures, %d drawn, %d not recorded; run through in %.0f ms; a picture %.2f ms, %.2f at most; %zu vertices at most\n",
                 n, drawn, outside, caught, n > 1 ? all / (n - 1) : 0, most, vertices);
    std::fclose(pictures);
    return 0;
}
