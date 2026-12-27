// How well what is drawn turns with the picture it goes up with, from a recorded flight (.kar,
// with the camera's samples in it: ar_record_imu).
//
//   ar_ahead --kar flight.kar [--old 1] [--lead 0.010] [--fov 127] [--gyro camera|fc]
//
// The goggles draw for a picture later than the one they have (HudLead), so the camera's turn
// up to then is partly a guess. Here each frame's drawn attitude is held against hindsight: the
// tracker's answer for the picture nearest that time, turned to it by the camera's samples, all
// of which are known afterwards. Out: how far off, and how much that changes from one frame to
// the next (what is seen as shaking), in 1080p pixels at the middle of the picture.
//   --old 1   as before: the tracker's answer carried on by the flight controller's samples
//   --gyro    the view turned by the camera's gyro or the flight controller's, whichever it was flown with
//             (tools/ar_gyro.hpp); hindsight goes by the camera's samples either way
//   --lead    drawn for so long after the picture shown, in place of what the recording has
// A recording without GA lines (made before them) is given what the goggles would have had:
// the samples that are before each frame in the file.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "ar/session.hpp"
#include "tools/ar_gyro.hpp"
#include "tools/ar_samples.hpp"

using namespace ar;

namespace {
double pct(std::vector<double> v, double p) {
    if (v.empty()) return 0;
    const size_t k = std::min(v.size() - 1, (size_t)(p * v.size()));
    std::nth_element(v.begin(), v.begin() + k, v.end());
    return v[k];
}
}  // namespace

int main(int argc, char** argv) {
    std::string kar;
    double lead = -1, fov = 127;
    bool old = false;
    GyroLines::Which which = GyroLines::kRecorded;
    for (int i = 1; i + 1 < argc; i += 2) {
        const std::string a = argv[i];
        if (a == "--kar") kar = argv[i + 1];
        else if (a == "--old") old = atoi(argv[i + 1]) != 0;
        else if (a == "--lead") lead = atof(argv[i + 1]);
        else if (a == "--gyro" && GyroLines::parse(argv[i + 1], &which)) {}
        else if (a == "--fov") fov = atof(argv[i + 1]);
        else { std::fprintf(stderr, "ar_ahead: %s?\n", argv[i]); return 2; }
    }
    FILE* f = std::fopen(kar.c_str(), "r");
    if (!f) { std::perror(kar.c_str()); return 1; }
    SessionConfig sc;
    sc.lens = Lens::fisheye_hfov(1920, 1080, fov);
    sc.cam_turn = !old;
    Session s;
    s.configure(sc);
    std::vector<Sample> imu;
    struct Answer { double t; Quat q; };        // the tracker's, for the picture taken at t: world from camera
    std::vector<Answer> said;
    struct Frame { double t, pic; Quat q; double reach; };
    std::vector<Frame> frames;
    double pic = -1;
    bool given = false;                         // the recording has its own GA lines
    char l[1024];
    GyroLines lines(f, which);
    while (lines.next(l, s)) {
        if (take_sample(l, &imu)) continue;
        if (l[0] == 'G' && l[1] == 'A') { given = true; if (old || lead >= 0) continue; }
        if (l[0] == 'G' && l[1] == ' ') std::sscanf(l + 1, "%lf", &pic);
        if (l[0] == 'O' && l[1] == 'S') {
            double t, x[23];
            int flight, state;
            if (std::sscanf(l + 2, "%lf %d %d %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf", &t, &flight, &state, x, x + 1, x + 2, x + 3,
                            x + 4, x + 5, x + 6, x + 7, x + 8, x + 9, x + 10, x + 11, x + 12, x + 13, x + 14, x + 15, x + 16, x + 17, x + 18, x + 19, x + 20) == 24 && state == 2)
                said.push_back({ t - x[20], motion::qnorm(motion::qmul(Quat{ x[0], x[1], x[2], x[3] }, Quat{ x[16], x[17], x[18], x[19] })) });
        }
        double t = -1;
        if (l[0] == 'F' && l[1] == ' ' && pic >= 0 && std::sscanf(l + 1, "%lf", &t) == 1) {
            if (lead >= 0) { t = pic + lead; std::snprintf(l, sizeof l, "F %.4f\n", t); }
            const double newest = imu.empty() ? -1e18 : imu.back().t;
            if (!old && which != GyroLines::kFc && (!given || lead >= 0) && t > pic && t - pic < 0.05 && newest > pic - 0.02) s.ahead(pic, t, turn(imu, imu.size(), pic, t));
            t = -1;
            s.play(l, &t);
            if (t < 0) continue;
            const Pose p = s.pose(t);
            if (p.att && p.north && p.pos && s.placed(t)) frames.push_back({ t, pic, p.q, newest - pic });
            continue;
        }
        s.play(l, &t);
    }
    std::fclose(f);
    if (which != GyroLines::kRecorded) std::printf("ar_ahead: that gyro for %zu pictures, none of it for %zu\n", lines.given(), lines.without());
    if (imu.empty() || said.empty()) { std::fprintf(stderr, "ar_ahead: no camera samples or no tracker answers in it\n"); return 1; }
    const double px = sc.lens.f;
    std::vector<double> off, shake, ahead, guessed, shake_fast, off_fast, rate;
    double prev[3] = {}, prev_t = -1e18;
    for (const Frame& x : frames) {
        auto it = std::lower_bound(said.begin(), said.end(), x.t, [](const Answer& a, double t) { return a.t < t; });
        if (it == said.end() || (it != said.begin() && x.t - (it - 1)->t < it->t - x.t)) --it;
        if (std::fabs(it->t - x.t) > 0.03 || x.t > imu.back().t || it->t < imu.front().t) continue;
        const Quat h = it->t <= x.t ? motion::qmul(it->q, turn(imu, imu.size(), it->t, x.t)) : motion::qmul(it->q, motion::qconj(turn(imu, imu.size(), x.t, it->t)));
        double e[3];
        motion::qlog(motion::qmul(motion::qconj(x.q), motion::qnorm(h)), e);
        for (double& v : e) v *= px;
        const double n = std::sqrt(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]);
        double r[3];
        motion::qlog(turn(imu, imu.size(), x.t - 0.01, x.t), r);
        const double dps = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]) / 0.01 / kDeg;
        off.push_back(n);
        rate.push_back(dps);
        ahead.push_back((x.t - x.pic) * 1e3);
        guessed.push_back(std::max(0.0, x.t - x.pic - x.reach) * 1e3);
        if (x.t - prev_t < 0.025) {
            const double d = std::sqrt((e[0] - prev[0]) * (e[0] - prev[0]) + (e[1] - prev[1]) * (e[1] - prev[1]) + (e[2] - prev[2]) * (e[2] - prev[2]));
            shake.push_back(d);
            if (dps > 60) shake_fast.push_back(d);
        }
        if (dps > 60) off_fast.push_back(n);
        std::copy(e, e + 3, prev);
        prev_t = x.t;
    }
    std::printf("ar_ahead: %zu frames held against hindsight (%s), drawn %.1f ms ahead of the picture shown (median), %.1f ms of it past the newest sample; turning %.0f deg/s (median), %.0f (fastest tenth)\n",
                off.size(), old ? "as before" : s.stand_in() ? "by the flight controller's gyro" : "by the camera's gyro", pct(ahead, 0.5), pct(guessed, 0.5), pct(rate, 0.5), pct(rate, 0.9));
    std::printf("  off, px: median %.2f, worst tenth %.2f, worst hundredth %.2f; turning over 60 deg/s (%zu frames): median %.2f, worst tenth %.2f\n",
                pct(off, 0.5), pct(off, 0.9), pct(off, 0.99), off_fast.size(), pct(off_fast, 0.5), pct(off_fast, 0.9));
    std::printf("  shake from a frame to the next, px: median %.2f, worst tenth %.2f, worst hundredth %.2f; turning over 60 deg/s: median %.2f, worst tenth %.2f\n",
                pct(shake, 0.5), pct(shake, 0.9), pct(shake, 0.99), pct(shake_fast, 0.5), pct(shake_fast, 0.9));
}
