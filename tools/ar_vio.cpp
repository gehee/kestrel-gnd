// The position without GPS (ar/vio), from a recorded flight and its video: how far it wanders.
//
//   ar_vio --kar flight.kar --t0 129.80 --size 480x270 [--fps 30] [--every 2] [--fov 127] [--tilt 18] < grey.raw
//
//   --t0     the air time (the .kar's clock) of the video's first picture
//   --every  every so many pictures are given to it (the goggles look 15 to 20 times a second)
//   --gap    the video (and the samples with it) gone for so many seconds, every --gap-every (20) of them
//   --indoors 1  as in a room (VioConfig::indoors)
//   --tags 1  the video is twice as large as --size, and printed markers in it are looked for (Vio::seen)
//   --armed-at t  taken for armed only from then: a video that begins with the arming has no picture before it
//   --from   the flight begins at this air time, or the first one after it (default: the first)
//
// The video is 8-bit grey, its lowest bit 0 where the goggles' own drawing covers the world.
// Out, for each picture: the time, the place and speed (metres ahead, right and down of the
// start), which way the camera looks, how sure it is of its speed, and the corners followed. It is given the
// flight controller's gyro and accelerometer and the arming, and nothing else of the recording.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "ar/fc_gyro.hpp"
#include "ar/vio.hpp"

using namespace ar;

int main(int argc, char** argv) {
    std::string kar;
    double t0 = 0, fps = 30, fov = 127, tilt = 18, yaw = 0, roll = 0, one = 2048, from = -1, late = FcGyro::kLateS, k1 = 0, k2 = 0, until = 1e18, gap = 0, gap_every = 20, indoors = 0, armed_at = -1, tags = 0;
    int w = 480, h = 270, every = 2;
    VioConfig c;
    for (int i = 1; i + 1 < argc; i += 2) {
        const std::string a = argv[i];
        const char* v = argv[i + 1];
        if (a == "--kar") kar = v;
        else if (a == "--size") std::sscanf(v, "%dx%d", &w, &h);
        else if (a == "--every") every = std::max(1, atoi(v));
        else if (a == "--points") c.max_points = atoi(v);
        else if (a == "--plane") c.plane = atoi(v);
        else {
            const struct { const char* n; double* d; } o[] = {
                { "--t0", &t0 }, { "--fps", &fps }, { "--fov", &fov }, { "--tilt", &tilt }, { "--yaw", &yaw }, { "--roll", &roll },
                { "--acc1g", &one }, { "--from", &from }, { "--until", &until }, { "--late", &late }, { "--k1", &k1 }, { "--k2", &k2 }, { "--px", &c.px }, { "--plane-m", &c.plane_m }, { "--plane-far", &c.plane_far }, { "--plane-walk", &c.plane_walk }, { "--plane-sure", &c.plane_sure }, { "--plane-lean", &c.plane_lean }, { "--plane-reach", &c.plane_reach },
                { "--gyro", &c.gyro_dps }, { "--acc", &c.acc }, { "--gwalk", &c.gyro_walk_dps }, { "--awalk", &c.acc_walk }, { "--ascale", &c.acc_scale },
                { "--drag", &c.drag }, { "--wind", &c.wind_sd }, { "--gate", &c.gate },
                { "--msd", &c.mount_sd_deg }, { "--tsd", &c.tilt_sd_deg }, { "--lsd", &c.late_sd_s }, { "--fsd", &c.lens_sd },
                { "--read", &c.readout_s }, { "--gap", &gap }, { "--indoors", &indoors }, { "--armed-at", &armed_at }, { "--tags", &tags }, { "--tagpx", &c.tag_px }, { "--gap-every", &gap_every }, { "--dsd", &c.drag_sd }, { "--dread", &c.drag_read }, { "--wwalk", &c.wind_walk } };
            bool known = false;
            for (const auto& x : o) if (a == x.n) { *x.d = atof(v); known = true; }
            if (!known) { std::fprintf(stderr, "ar_vio: %s?\n", a.c_str()); return 2; }
        }
    }
    std::vector<ImuSample> imu;
    std::vector<double> arms;
    struct Level { double t, r, p, h; };
    std::vector<Level> levels;
    FILE* f = std::fopen(kar.c_str(), "r");
    if (!f) { std::perror(kar.c_str()); return 1; }
    char l[1024];
    while (std::fgets(l, sizeof l, f)) {
        double t;
        int cmd, on;
        char hex[256];
        if (l[0] == 'R' && std::sscanf(l + 1, "%lf %d", &t, &on) == 2 && on) arms.push_back(t);
        Level a;
        if (l[0] == 'A' && std::sscanf(l + 1, "%lf %lf %lf %lf", &a.t, &a.r, &a.p, &a.h) == 4) levels.push_back(a);
        if (l[0] != 'S' || std::sscanf(l + 1, "%lf %d %255s", &t, &cmd, hex) != 3 || cmd != 102 || std::string(hex).size() < 24) continue;
        double x[6];
        for (int i = 0; i < 6; i++) {
            const long b = std::strtol(std::string(hex + 4 * i, 4).c_str(), nullptr, 16);
            x[i] = (int16_t)((b >> 8 & 255) | (b & 255) << 8);
        }
        const double g = 9.80665 / one, r = kDeg / FcGyro::kPerDps;
        imu.push_back({ t - late, { x[3] * r, -x[4] * r, -x[5] * r }, { x[0] * g, -x[1] * g, -x[2] * g } });
    }
    std::fclose(f);
    double arm = -1;
    for (double a : arms) if (a >= std::max(from, armed_at > 0 ? t0 - 1 : t0) && arm < 0) arm = a;
    if (arm < 0) { std::fprintf(stderr, "ar_vio: no arming in the video\n"); return 1; }
    if (armed_at > 0) arm = armed_at;
    Lens lens = Lens::fisheye_hfov(w, h, fov);
    lens.k1 = k1;
    lens.k2 = k2;
    VioFlight eye;
    eye.configure(c);
    VioFeed feed;
    feed.indoors = indoors != 0;
    feed.mount = camera_mount(tilt, yaw, roll);
    feed.mount_known = feed.lens_known = true;     // (as given; their --msd, --tsd and --fsd)
    std::vector<uint8_t> px((size_t)w * h * (tags ? 4 : 1)), small((size_t)w * h), mask((size_t)w * h);
    MarkerEye reader;
    std::vector<Known> none;
    double read_ms = 0;
    int n_seen = 0;
    size_t at = 0, la = 0;
    double ms = 0, worst = 0;
    int n = 0, lost = 0;
    const double begin = arm - 8;                  // standing before it is armed
    const Vio& v = eye.vio();
    if (begin - t0 > 1) std::fseek(stdin, (long)((begin - t0) * fps) * (long)px.size(), SEEK_SET);
    for (long k = begin - t0 > 1 ? (long)((begin - t0) * fps) : 0; std::fread(px.data(), 1, px.size(), stdin) == px.size(); k++) {
        const double t = t0 + k / fps;
        if (t > until) break;
        if (k % every) continue;
        if (gap > 0 && t - arm > 5 && std::fmod(t - arm, gap_every) < gap) {   // the video gone, and what comes with it
            while (at < imu.size() && imu[at].t <= t + 0.005) at++;
            continue;
        }
        feed.imu.clear();
        feed.level.clear();
        for (; at < imu.size() && imu[at].t <= t + 0.005; at++) feed.imu.push_back(imu[at]);
        for (; la < levels.size() && levels[la].t <= t; la++) feed.level.push_back({ levels[la].t, levels[la].r, levels[la].p, levels[la].h });
        feed.armed = t >= arm;
        if (tags) {
            const size_t W = 2 * (size_t)w;
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++) {
                    const uint8_t* p = &px[2 * y * W + 2 * x];
                    small[(size_t)y * w + x] = (uint8_t)((p[0] + p[1] + p[W] + p[W + 1] + 2) >> 2);
                    mask[(size_t)y * w + x] = p[0] & 1;
                }
            const auto r0 = std::chrono::steady_clock::now();
            const TagReader::Pic full{ px.data(), 2 * w, 2 * h };
            reader.look({ small.data(), w, h }, &full, lens, t, {}, &feed.seen, &none);
            read_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - r0).count();
            n_seen += !feed.seen.empty();
        } else {
            small = px;
            for (size_t i = 0; i < px.size(); i++) mask[i] = px[i] & 1;
        }
        const auto a = std::chrono::steady_clock::now();
        const VioFlight::Out o = eye.step(feed, small.data(), mask.data(), w, h, lens, t);
        const double d = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count();
        ms += d;
        worst = std::max(worst, d);
        n++;
        if (feed.armed && o.word != VioFlight::kOk) lost++;
        const VioState& s = o.s;
        if (!s.ok || !feed.armed || !(s.t > arm)) continue;
        const Quat cam = motion::qmul(s.q, v.mount());
        const Vec3 look = rotate(cam, { 0, 0, 1 });
        std::printf("%.4f %.3f %.3f %.3f %.3f %.3f %.3f %.2f %.3f %d %d %d %.3f %.3f %.3f %.5f %.5f %.5f %.5f\n", s.t - s.late, s.p.x, s.p.y, s.p.z, s.v.x, s.v.y, s.v.z, std::atan2(look.y, look.x) / kDeg, s.sd_v,
                    v.followed(), v.used(), v.refused(), s.ba.x, s.ba.y, s.ba.z, cam.w, cam.x, cam.y, cam.z);
    }
    const Quat dm = motion::qmul(v.mount(), motion::qconj(camera_mount(tilt, yaw, roll)));
    std::fprintf(stderr, "ar_vio: the camera turned %.2f %.2f %.2f deg, late %.1f ms, the lens %.1f deg, drag %.2f, wind %.1f %.1f m/s\n", dm.x * 2 / kDeg, dm.y * 2 / kDeg, dm.z * 2 / kDeg,
                 v.late() * 1e3, fov * v.wide(), v.drag(), v.wind().x, v.wind().y);
    std::fprintf(stderr, "ar_vio: %d pictures, %.2f ms each, %.2f at most%s\n", n, n ? ms / n : 0, worst, lost ? ", LOST or not still before it was armed" : "");
    std::fprintf(stderr, "ar_vio: %d corners remembered, put right by them %d times\n", v.remembered(), v.known_again());
    if (tags) std::fprintf(stderr, "ar_vio: markers seen in %d pictures, %d placed, set right by them in %d, put back %d times; %.2f ms a picture to look for them\n", n_seen, v.tags(), v.tagged(), v.retagged(), n ? read_ms / n : 0);
    return 0;
}
