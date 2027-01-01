// A recorded flight (.kar) and its video through a Session as the goggles have it: the camera's
// pose at each picture, to be held against a reference made some other way.
//   ar_score --kar F --t0 S [--fps 30] [--from S --until S] [--eye gps|ground|one] [--no-gps S --no-for S --no-every S] < pictures.grey > poses.txt
// The pictures: 480x270, 8-bit grey, the lowest bit 1 where it is the world and not the HUD drawn on it.
// --t0 is when their first one was taken, to a few milliseconds: 40 ms off and what follows the picture
// shakes twice as much. (ffmpeg's fps filter shifts pictures by up to half a step: check them against the video's own.)
// A line each: t, the turn (w x y z), place, speed, and whether level, north and place are known.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <deque>
#include <string>
#include <vector>

#include "ar/session.hpp"
#include "tools/ar_samples.hpp"

using namespace ar;

int main(int argc, char** argv) {
    std::string kar, eye = "ground";
    double t0 = 0, fps = 30, from = 0, until = 1e18, fov = 127, tilt = 17.8, late = 0.05, hz = 0, no_from = 1e18, no_for = 0, no_every = 1e18;
    VioConfig vc;
    bool ahead = true;
    std::string dump, seats;
    bool seat = true;
    bool no_baro = false;
    double alone = 1e18;
    for (int i = 1; i + 1 < argc; i += 2) {
        const std::string a = argv[i];
        const char* v = argv[i + 1];
        if (a == "--kar") kar = v;
        else if (a == "--eye") eye = v;
        else if (a == "--t0") t0 = atof(v);
        else if (a == "--fps") fps = atof(v);
        else if (a == "--from") from = atof(v);
        else if (a == "--until") until = atof(v);
        else if (a == "--fov") fov = atof(v);
        else if (a == "--tilt") tilt = atof(v);
        else if (a == "--late") late = atof(v);
        else if (a == "--hz") hz = atof(v);
        else if (a == "--no-gps") no_from = atof(v);        // no fix from here on, for so long, and again so often
        else if (a == "--no-for") no_for = atof(v);
        else if (a == "--no-every") no_every = atof(v);
        else if (a == "--acc") vc.acc = atof(v);
        else if (a == "--gyro") vc.gyro_dps = atof(v);
        else if (a == "--gps") vc.gps_m = atof(v);
        else if (a == "--gpsv") vc.gps_ms = atof(v);
        else if (a == "--baro") vc.baro_m = atof(v);
        else if (a == "--px") vc.px = atof(v);
        else if (a == "--drag") vc.drag = atof(v);
        else if (a == "--north") vc.find_north = atoi(v) != 0;   // 0: the heading at take-off believed, as before
        else if (a == "--no-baro") no_baro = atoi(v) != 0;
        else if (a == "--plane") vc.plane = atoi(v);
        else if (a == "--plane-m") vc.plane_m = atof(v);
        else if (a == "--plane-baro") vc.plane_baro_m = atof(v);
        else if (a == "--plane-far") vc.plane_far = atof(v);
        else if (a == "--plane-walk") vc.plane_walk = atof(v);
        else if (a == "--plane-lean") vc.plane_lean = atof(v);
        else if (a == "--plane-sure") vc.plane_sure = atof(v);
        else if (a == "--plane-reach") vc.plane_reach = atof(v);
        else if (a == "--plane-down") vc.plane_down = atof(v);
        else if (a == "--alone") alone = atof(v);              // from here on the tracker is told of no fix and no height
        else if (a == "--dump") dump = v;                    // the plane and the corners placed, a line each
        else if (a == "--seats") seats = v;                  // a gate dropped every 40 m: when it goes up (D), is moved (M), comes in sight (V)
        else if (a == "--seat") seat = atoi(v) != 0;
        else if (a == "--ahead") ahead = atoi(v) != 0;       // 0: as before the camera's samples turned what is drawn
        else { std::fprintf(stderr, "ar_score: %s?\n", argv[i]); return 1; }
    }
    constexpr int kW = 480, kH = 270;
    if (hz <= 0) hz = 30;
    SessionConfig sc;
    sc.pose.tilt_deg = tilt;
    sc.lens = Lens::fisheye_hfov(1920, 1080, fov);
    sc.cam_turn = ahead;
    sc.seat = seat;
    const Lens small = Lens::fisheye_hfov(kW, kH, fov);
    Session s;
    s.configure(sc);
    const bool one = eye == "one";
    s.set_together(0, one);
    if (no_baro) s.set_baro(0, false);
    VioFlight fl;
    fl.configure(vc);
    FILE* f = std::fopen(kar.c_str(), "r");
    if (!f) { std::perror(kar.c_str()); return 1; }
    FILE* df = dump.empty() ? nullptr : std::fopen(dump.c_str(), "w");
    FILE* sf = seats.empty() ? nullptr : std::fopen(seats.c_str(), "w");
    std::vector<GateNed> was;
    std::vector<double> gone;   // since when each gate is out of sight
    Vec3 dropped{ 1e9, 0, 0 };
    GroundTracker g;
    Session::Epoch ep;
    struct Late { double t; Correction c; Session::Epoch e; VioFlight::Out v; };
    std::deque<Late> out;
    std::vector<uint8_t> px((size_t)kW * kH), mask(px.size());
    long have = -1;
    double next = -1e18, last = -1e18, ms = 0;
    int n = 0, known = 0, begun = 0;
    bool more = true;
    std::vector<Sample> cam;
    double pic = -1e18;
    char l[1024];
    while (std::fgets(l, sizeof l, f)) {
        double t = -1, at = 0;
        // The camera's samples the goggles had when they drew this frame: its turn up to then, below.
        if (take_sample(l, &cam)) continue;
        if (l[0] == 'G' && l[1] == ' ') std::sscanf(l + 1, "%lf", &pic);
        if (l[0] == 'G' && l[1] == 'A') continue;
        if (l[0] == 'O' && l[1] == 'S') continue;   // (what the tracker answered in that flight: here it is this one that answers)
        if (l[0] == 'P' && std::sscanf(l + 1, "%lf", &at) == 1 && at >= no_from && std::fmod(at - no_from, no_every) < no_for) continue;
        s.play(l, &t);
        if (t < 0) continue;
        while (!out.empty() && out.front().t + late <= t) {
            if (one) s.vio(out.front().v.s, out.front().v.flight);
            else s.correct(out.front().c, out.front().e);
            out.pop_front();
        }
        // The picture nearest this one's time.
        const long k = (long)std::floor((t - t0) * fps + 0.5);
        if (more && t >= from - 3 && t <= until && t >= next && k > have && std::fabs(t0 + k / fps - t) < 0.5 / 60) {
            while (more && have < k) {
                more = std::fread(px.data(), 1, px.size(), stdin) == px.size();
                have++;
            }
            const Pose p = s.filter_pose(t);
            if (more && one) {
                for (size_t i = 0; i < px.size(); i++) mask[i] = px[i] & 1;
                VioFeed feed;
                s.take_feed(t, &feed);
                feed.mount = camera_mount(tilt);
                if (t >= alone) { feed.told.clear(); feed.have_pose = false; }
                feed.mount_known = feed.lens_known = true;
                const auto a = std::chrono::steady_clock::now();
                const VioFlight::Out o = fl.step(feed, px.data(), mask.data(), kW, kH, small, t);
                ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count();
                n++;
                if (df && o.s.ok) {
                    const Vio::Plane pl = fl.vio().plane();
                    const Quat cq = motion::qmul(o.s.q, o.s.cam);
                    std::fprintf(df, "P %.4f %.3f %.3f %.3f %.3f %.4f %.4f %.3f %d %d %d %.6f %.6f %.6f %.6f %d\n", o.s.t - o.s.late, o.s.p.x, o.s.p.y, o.s.p.z, pl.z, pl.a, pl.b, pl.sd, pl.on, pl.off, o.flight, cq.w, cq.x, cq.y, cq.z, o.s.ground.ok);
                    for (const Vio::Placed& c : fl.vio().corners_placed()) std::fprintf(df, "C %.4f %.3f %.3f %.3f %.3f %.2f %d\n", o.s.t - o.s.late, c.x.x, c.x.y, c.x.z, c.sd, c.dist, c.on);
                }
                known += o.s.ok && o.s.placed;
                begun = o.flight;
                out.push_back({ t, {}, {}, o });
                next = t + 0.9 / hz;
            }
            if (more && eye == "ground" && p.pos && p.att && p.north) {
                for (size_t i = 0; i < px.size(); i++) mask[i] = px[i] & 1;
                if (s.epoch().all != ep.all) g.reset();
                else if (!(s.epoch() == ep)) g.lost(s.epoch().turn != ep.turn, s.epoch().height != ep.height);
                ep = s.epoch();
                const auto a = std::chrono::steady_clock::now();
                g.step(px.data(), mask.data(), kW, kH, small, t, p.q, p.p);
                ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count();
                n++;
                out.push_back({ t, g.correction(), ep, {} });
                next = t + 0.9 / hz;
            }
        }
        // (after the tracker has been given its picture: on the goggles that is the one shown, not the one drawn for)
        if (ahead && t > pic && t - pic < 0.05 && !cam.empty() && cam.back().t > pic - 0.02) s.ahead(pic, t, turn(cam, cam.size(), pic, t));
        s.frame(t, nullptr);
        const Pose now = s.pose(t);
        if (sf && t >= from && t <= until && now.pos && now.att && now.north && s.placed(t)) {
            std::string why;
            if (std::hypot(now.p.x - dropped.x, now.p.y - dropped.y) > 40 && s.command(t, "drop 0", &why)) dropped = now.p;
            const std::vector<GateNed>& gs = s.gates();
            for (size_t i = 0; i < gs.size(); i++) {
                bool sees = false;
                for (int k = 0; k < 16; k++) {
                    double u, w;
                    const Vec3 at = hoop_of(gs[i]).at(std::cos(k * kPi / 8), std::sin(k * kPi / 8));
                    sees |= sc.lens.project(rotate(motion::qconj(now.q), at - now.p), &u, &w) && sc.lens.inside(u, w);
                }
                const char* what = i >= was.size() ? "D" : gs[i].c.z != was[i].c.z ? "M" : sees && t - gone[i] < 0.1 && gone[i] > 0 ? "V" : nullptr;
                if (what) std::fprintf(sf, "%s %.4f %zu %.3f %.3f %.4f %.3f %d %.2f\n", what, t, i, gs[i].c.x, gs[i].c.y, gs[i].c.z, gs[i].over, sees, norm(gs[i].c - now.p));
                if (i >= gone.size()) gone.push_back(-1);
                gone[i] = sees ? -1 : t;
            }
            was = gs;
        }
        if (t < from || t > until || t - last < 0.008) continue;
        last = t;
        const Pose p = s.pose(t);
        std::printf("%.4f %.6f %.6f %.6f %.6f %.3f %.3f %.3f %.3f %.3f %.3f %d %d %d 0\n", t, p.q.w, p.q.x, p.q.y, p.q.z,
                    p.p.x, p.p.y, p.p.z, p.v.x, p.v.y, p.v.z, p.att, p.north, p.pos);
    }
    std::fclose(f);
    if (sf) std::fclose(sf);
    std::fprintf(stderr, "ar_score: %d pictures, %.2f ms each, known in %d, begun %d\n", n, n ? ms / n : 0, known, begun);
    const Vio::Cost& c = fl.vio().cost();
    if (one && c.pictures)
        std::fprintf(stderr, "ar_score: of %d pictures, ms each: samples %.3f, sizes %.3f, following %.3f, fitting %.3f, new corners %.3f\n", c.pictures,
                     c.imu * 1e-3 / c.pictures, c.pyramid * 1e-3 / c.pictures, c.follow * 1e-3 / c.pictures, c.fit * 1e-3 / c.pictures, c.corners * 1e-3 / c.pictures);
}
