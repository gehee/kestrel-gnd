// Host test of motion/tricks.cpp: flights flown in a small simulator - the aircraft's rates
// about its own axes, its thrust, which way is down - read as the Ascent Lite's camera IMU reads
// them (1000 samples a second, the camera tilted up on the airframe, gyro noise and the motors'
// vibration on the accelerometer), through the detector, the score and the HUD's view.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "motion/imu_stream.hpp"
#include "motion/trick_moves.hpp"
#include "motion/tricks.hpp"

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

using motion::Trick;
using motion::TrickDetector;
using motion::TrickKind;

namespace {

constexpr double kPi = 3.14159265358979323846;

// An aircraft flown sample by sample. Axes as the detector's: x right, y down, z forward;
// rates in deg/s about them (pitch nose up, yaw right, roll right side down).
struct Sim {
    TrickDetector* det = nullptr;
    motion::Tricks* tricks = nullptr;    // or the facade, as the IMU thread feeds it
    double tilt = 25.0;                  // the camera, up on the airframe
    int64_t t = 1000000;
    double down[3] = {0, 1, 0};          // true down, in the aircraft's axes
    bool on_ground = true;
    double gyro_noise = 1.5, vib_g = 0.35;
    double vib_dps = 0;                  // the motors' buzz on the gyro: 180 Hz, this high
    std::mt19937 rng{7};
    std::vector<Trick> got;
    int64_t hole_at = -1, hole_us = 0;   // samples lost (a picture lost on the link)
    // Or read as the Lite+ reads them: the flight controller's IMU (MSP_RAW_IMU) polled fc_hz
    // times a second, on kestrel-air's uneven slots, in Betaflight's axes and units (16.4 a deg/s,
    // acc_1g a g), arriving in bursts - the radio's frames, 120 a second, and a few ms more.
    int fc_hz = 0;
    int acc_1g = 512;
    double fc_gyro_per_dps = motion::FcImuFeed::kGyroPerDps;   // Betaflight's
    motion::FcImuFeed* fc = nullptr;    // with det: the detector fed through it
    int64_t fc_next = 0;
    struct FcAnswer { int64_t rx; int16_t acc[3], gyro[3]; };
    std::vector<FcAnswer> fc_air;

    void feed(const double w[3], double thrust) {
        // The specific force: on the ground, the ground's push (up); flying, the thrust (up,
        // along the aircraft's -y), whatever the attitude.
        double f[3];
        if (on_ground) { for (int i = 0; i < 3; i++) f[i] = -down[i]; }
        else { f[0] = 0; f[1] = -thrust; f[2] = 0; }
        std::normal_distribution<double> gn(0.0, gyro_noise), an(0.0, vib_g);
        double wa[3], fa[3];
        for (int i = 0; i < 3; i++) {
            wa[i] = w[i] + gn(rng) + vib_dps * std::sin(2 * kPi * 180.0 * t * 1e-6 + i * 2.1);
            fa[i] = f[i] + (on_ground ? 0.01 * an(rng) : an(rng));
        }
        // Into the camera's axes: the inverse of to_aircraft_rates.
        const double c = std::cos(tilt * kPi / 180), s = std::sin(tilt * kPi / 180);
        const double wc[3] = { wa[0] * kPi / 180, (c * wa[1] + s * wa[2]) * kPi / 180, (-s * wa[1] + c * wa[2]) * kPi / 180 };
        const double ac[3] = { fa[0], c * fa[1] + s * fa[2], -s * fa[1] + c * fa[2] };
        const bool lost = hole_at >= 0 && t >= hole_at && t < hole_at + hole_us;
        if (fc_hz > 0) {
            if (t >= fc_next) {
                // Betaflight's x forward, y left, z up: from the aircraft's x right, y down, z forward.
                FcAnswer q;
                const double bw[3] = { wa[2], -wa[0], -wa[1] }, bf[3] = { fa[2], -fa[0], -fa[1] };
                for (int i = 0; i < 3; i++) {
                    q.gyro[i] = (int16_t)std::lround(bw[i] * fc_gyro_per_dps);
                    q.acc[i] = (int16_t)std::lround(bf[i] * acc_1g);
                }
                // To the ground with the next radio frame (8.3 ms apart), 2-8 ms on.
                std::uniform_int_distribution<int> lat(2000, 8000);
                q.rx = ((t + 2000) / 8333 + 1) * 8333 + lat(rng);
                if (!lost) fc_air.push_back(q);
                // kestrel-air's slots: 80 a second at 50 Hz (12.5 ms), the IMU in one or two.
                std::uniform_int_distribution<int> slot(0, 1);
                const int64_t base = 1000000 / fc_hz;
                fc_next = t + (fc_hz == 50 ? (slot(rng) ? 25000 : 12500) : base);
                if (fc_hz == 50 && fc_next - t == 12500 && slot(rng)) fc_next = t + 25000;
            }
            for (size_t i = 0; i < fc_air.size();) {
                if (fc_air[i].rx > t) { i++; continue; }
                const FcAnswer q = fc_air[i];
                fc_air.erase(fc_air.begin() + (long)i);
                if (det && fc) {
                    int64_t ts;
                    double w2[3], a2[3];
                    fc->convert(q.rx, q.acc, q.gyro, &ts, w2, a2);
                    det->sample(ts, w2, a2);
                    Trick tr;
                    while (det->take(&tr)) got.push_back(tr);
                }
                if (tricks) tricks->sample_fc(q.rx, q.acc, q.gyro);
            }
        } else if (!lost) {
            if (det) {
                det->sample(t, wc, ac);
                Trick tr;
                while (det->take(&tr)) got.push_back(tr);
            }
            if (tricks) tricks->sample(t, wc, ac, t / 1000);
        }
        // True down turns the other way.
        const double n = std::sqrt(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
        if (n > 1e-9) {
            const double ang = -n * 1e-3 * kPi / 180, k[3] = { w[0] / n, w[1] / n, w[2] / n };
            const double cc = std::cos(ang), ss = std::sin(ang);
            const double kv = k[0] * down[0] + k[1] * down[1] + k[2] * down[2];
            const double x[3] = { k[1] * down[2] - k[2] * down[1], k[2] * down[0] - k[0] * down[2], k[0] * down[1] - k[1] * down[0] };
            for (int i = 0; i < 3; i++) down[i] = down[i] * cc + x[i] * ss + k[i] * kv * (1 - cc);
        }
        t += 1000;
    }
    // Still for ms: on the ground, or hovering level (thrust 1 g).
    void hold(int ms, double thrust = 1.0) {
        const double w[3] = {0, 0, 0};
        for (int i = 0; i < ms; i++) feed(w, thrust);
    }
    void takeoff() { on_ground = false; }
    // Turning about the axes at once, at these rates for ms (ramped in and out over ramp ms).
    void turn(double p, double y, double r, int ms, double thrust = 0.6, int ramp = 40) {
        for (int i = 0; i < ms; i++) {
            double k = 1.0;
            if (i < ramp) k = (i + 0.5) / ramp;
            if (ms - i < ramp) k = std::min(k, (ms - i - 0.5) / ramp);
            const double w[3] = { p * k, y * k, r * k };
            feed(w, thrust);
        }
    }
    // deg about one axis at dps: the time it takes, ramps included.
    void spin(int axis, double deg, double dps, double thrust = 0.6) {
        const int ramp = 40;
        const int ms = (int)std::lround(std::fabs(deg) / dps * 1000.0 + ramp);
        double w[3] = {0, 0, 0};
        w[axis] = deg > 0 ? dps : -dps;
        turn(w[0], w[1], w[2], ms, thrust, ramp);
    }
    // A level, coordinated turn about the vertical: banked, turning at dps for ms.
    void orbit(double bank_deg, double dps, int ms) {
        spin(TrickDetector::kRoll, bank_deg, 150);
        const double k = bank_deg >= 0 ? dps : -dps;      // about down: right, banked right
        for (int i = 0; i < ms; i++) {
            const double w[3] = { k * down[0], k * down[1], k * down[2] };
            feed(w, 1.0 / std::cos(bank_deg * kPi / 180));
        }
        spin(TrickDetector::kRoll, -bank_deg, 150);
    }
    // Long enough for anything pending to be read.
    void settle() { hold(1500); }
    std::vector<std::string> names() const {
        std::vector<std::string> v;
        for (const Trick& tr : got) v.push_back(tr.name);
        return v;
    }
};

bool only(const Sim& s, const char* name) {
    if (s.got.size() == 1 && std::string(s.got[0].name) == name) return true;
    std::printf("  expected %s, got:", name);
    for (const Trick& tr : s.got) std::printf(" [%s %.0f deg %.2f s]", tr.name, tr.deg, tr.secs);
    std::printf("%s\n", s.got.empty() ? " nothing" : "");
    return false;
}

bool none(const Sim& s) {
    if (s.got.empty()) return true;
    std::printf("  expected nothing, got:");
    for (const Trick& tr : s.got) std::printf(" [%s %.0f deg %.2f s]", tr.name, tr.deg, tr.secs);
    std::printf("\n");
    return false;
}

// A fresh detector on the ground for a second (down known), then airborne, hovering.
// FcFlight: the same, read from the flight controller's IMU at hz (the Lite+).
struct FcFlight;
struct Flight {
    TrickDetector det;
    Sim sim;
    explicit Flight(double tilt = 25.0) {
        det.set_cam_tilt(tilt);
        sim.det = &det;
        sim.tilt = tilt;
        sim.hold(1000);
        sim.takeoff();
        sim.hold(500);
    }
};

struct FcFlight {
    TrickDetector det;
    motion::FcImuFeed feed;
    Sim sim;
    explicit FcFlight(int hz, int acc_1g = 512) {
        det.set_cam_tilt(0);
        sim.det = &det;
        sim.fc = &feed;
        sim.tilt = 0;
        sim.fc_hz = hz;
        sim.acc_1g = acc_1g;
        sim.vib_g = 0.05;                 // Betaflight's accelerometer is filtered
        sim.hold(1000);
        sim.takeoff();
        sim.hold(500);
    }
};

// The tricks, flown from a hover on a fresh flight of type F: each the trick it should be.
template <typename F, typename... A>
int fly_all(const char* what, A... args) {
    int bad = 0;
    auto one = [&](const char* name, auto fly) {
        F f(args...);
        fly(f.sim);
        f.sim.settle();
        if (name ? !only(f.sim, name) : !none(f.sim)) {
            std::printf("  (%s: %s)\n", what, name ? name : "nothing");
            bad++;
        }
    };
    one("BACKFLIP", [](Sim& s) { s.spin(TrickDetector::kPitch, 360, 800); });
    one("FRONT FLIP", [](Sim& s) { s.spin(TrickDetector::kPitch, -360, 700); });
    one("DOUBLE BACKFLIP", [](Sim& s) { s.spin(TrickDetector::kPitch, 720, 900); });
    one("BACKFLIP", [](Sim& s) { s.spin(TrickDetector::kPitch, 360, 1200); });
    one("ROLL", [](Sim& s) { s.spin(TrickDetector::kRoll, 360, 900); });
    one("TRIPLE ROLL", [](Sim& s) { s.spin(TrickDetector::kRoll, -1080, 1000); });
    one("DOUBLE ROLL", [](Sim& s) { s.spin(TrickDetector::kRoll, 720, 1500); });
    one("DOUBLE YAW SPIN", [](Sim& s) { s.spin(TrickDetector::kYaw, 720, 600); });
    one("INVERTED YAW SPIN", [](Sim& s) {
        s.spin(TrickDetector::kRoll, 180, 500);
        s.hold(200, 0.2);
        s.spin(TrickDetector::kYaw, 360, 500, 0.2);
        s.hold(200, 0.2);
        s.spin(TrickDetector::kRoll, 180, 500);
    });
    one("POWER LOOP", [](Sim& s) { s.spin(TrickDetector::kPitch, 360, 200, 2.0); });
    one("BARREL ROLL", [](Sim& s) { s.turn(180, 0, 300, 1240, 1.2); });
    one("DOUBLE TRIPPY SPIN", [](Sim& s) { s.turn(0, 700, 350, 1060); });
    one("SPLIT-S", [](Sim& s) {
        s.spin(TrickDetector::kRoll, -180, 500);
        s.spin(TrickDetector::kPitch, 180, 250, 1.5);
    });
    one(nullptr, [](Sim& s) { s.spin(TrickDetector::kYaw, 360, 90, 1.0); });
    one("ORBIT", [](Sim& s) { s.orbit(70, 150, 3000); });
    one(nullptr, [](Sim& s) { s.spin(TrickDetector::kPitch, 280, 800); });
    // A quick wave a quarter of the way round and back, about each axis (a quad turned in the
    // hand): nothing.
    one(nullptr, [](Sim& s) {
        for (int ax = 0; ax < 3; ax++) {
            s.spin(ax, 90, 500);
            s.spin(ax, -90, 500);
            s.hold(300, 1.0);
        }
    });
    one(nullptr, [](Sim& s) {
        for (int k = 0; k < 10; k++) {
            s.turn(60 * std::sin(k), 80, 70 * std::cos(k * 1.7), 300, 1.1);
            s.turn(-60 * std::sin(k), -40, -70 * std::cos(k * 1.7), 300, 1.1);
        }
    });
    return bad;
}

}  // namespace

int main() {
    // Points and names.
    CHECK(motion::trick_points(TrickKind::kFlip, 1) == 100);
    CHECK(motion::trick_points(TrickKind::kFlip, 2) == 300);
    CHECK(motion::trick_points(TrickKind::kRoll, 3) == 600);
    CHECK(motion::trick_points(TrickKind::kRoll, 4) == 1000);
    {
        char n[32];
        motion::trick_name(TrickKind::kFlip, 2, 1, n, sizeof(n));      CHECK(!strcmp(n, "DOUBLE BACKFLIP"));
        motion::trick_name(TrickKind::kFlip, 1, -1, n, sizeof(n));     CHECK(!strcmp(n, "FRONT FLIP"));
        motion::trick_name(TrickKind::kRoll, 6, 1, n, sizeof(n));      CHECK(!strcmp(n, "6x ROLL"));
        motion::trick_name(TrickKind::kInvertedYawSpin, 2, 1, n, sizeof(n)); CHECK(!strcmp(n, "DOUBLE INVERTED YAW SPIN"));
    }

    // On the ground: down is known (level), nothing scores.
    {
        Flight f;
        double d[3];
        CHECK(f.det.down(d) && std::fabs(d[1] - 1.0) < 0.05);
        f.sim.settle();
        CHECK(none(f.sim));
    }
    // Flips, both ways, and a double.
    { Flight f; f.sim.spin(TrickDetector::kPitch, 360, 800); f.sim.settle(); CHECK(only(f.sim, "BACKFLIP")); }
    { Flight f; f.sim.spin(TrickDetector::kPitch, -360, 700); f.sim.settle(); CHECK(only(f.sim, "FRONT FLIP")); }
    {
        Flight f;
        f.sim.spin(TrickDetector::kPitch, 720, 900);
        f.sim.settle();
        CHECK(only(f.sim, "DOUBLE BACKFLIP") && f.sim.got[0].points == 300);
    }
    // Under-rotated a little still counts; most of a turn does not.
    { Flight f; f.sim.spin(TrickDetector::kPitch, 320, 800); f.sim.settle(); CHECK(only(f.sim, "BACKFLIP")); }
    { Flight f; f.sim.spin(TrickDetector::kPitch, 280, 800); f.sim.settle(); CHECK(none(f.sim)); }
    // Rolls.
    { Flight f; f.sim.spin(TrickDetector::kRoll, 360, 900); f.sim.settle(); CHECK(only(f.sim, "ROLL") && f.sim.got[0].dir == 1); }
    { Flight f; f.sim.spin(TrickDetector::kRoll, -1080, 1000); f.sim.settle(); CHECK(only(f.sim, "TRIPLE ROLL") && f.sim.got[0].dir == -1); }
    // A flip faster than the gyro's range is not this test's: 1800 deg/s is within it.
    { Flight f; f.sim.spin(TrickDetector::kRoll, 720, 1800); f.sim.settle(); CHECK(only(f.sim, "DOUBLE ROLL")); }
    // Yaw spins: upright, and inverted (half a roll over, the spin, half a roll back).
    { Flight f; f.sim.spin(TrickDetector::kYaw, 720, 600); f.sim.settle(); CHECK(only(f.sim, "DOUBLE YAW SPIN")); }
    {
        Flight f;
        f.sim.spin(TrickDetector::kRoll, 180, 500);
        double d[3];
        CHECK(f.det.down(d) && d[1] < -0.9);                 // followed through the half roll
        f.sim.hold(200, 0.2);
        f.sim.spin(TrickDetector::kYaw, 360, 500, 0.2);
        f.sim.hold(200, 0.2);
        f.sim.spin(TrickDetector::kRoll, 180, 500);
        f.sim.settle();
        CHECK(only(f.sim, "INVERTED YAW SPIN"));
    }
    // A slow yaw all the way round is a turn, not a spin.
    { Flight f; f.sim.spin(TrickDetector::kYaw, 360, 90, 1.0); f.sim.settle(); CHECK(none(f.sim)); }
    // A power loop: slow, nose up, over the top.
    {
        Flight f;
        f.sim.spin(TrickDetector::kPitch, 360, 200, 2.0);
        f.sim.settle();
        CHECK(only(f.sim, "POWER LOOP") && f.sim.got[0].points == 200);
    }
    // A steep orbit pitches the aircraft round as much, but about the vertical: nothing.
    // ...and as it goes all the way round, banked: an orbit.
    { Flight f; f.sim.orbit(70, 150, 3000); f.sim.settle(); CHECK(only(f.sim, "ORBIT")); }
    { Flight f; f.sim.orbit(-80, 200, 2500); f.sim.settle(); CHECK(only(f.sim, "ORBIT") && f.sim.got[0].dir == -1); }
    // Not all the way round, or flat: no orbit.
    { Flight f; f.sim.orbit(50, 100, 2500); f.sim.settle(); CHECK(none(f.sim)); }
    { Flight f; f.sim.spin(TrickDetector::kYaw, 400, 120, 1.0); f.sim.settle(); CHECK(none(f.sim)); }
    // A half Matty: half a roll, then the nose pushed through half a loop.
    {
        Flight f;
        f.sim.spin(TrickDetector::kRoll, 180, 500);
        f.sim.spin(TrickDetector::kPitch, -180, 250, 1.0);
        f.sim.settle();
        CHECK(only(f.sim, "HALF MATTY"));
    }
    // An Immelmann: half a loop up, then half a roll upright.
    {
        Flight f;
        f.sim.spin(TrickDetector::kPitch, 180, 250, 1.6);
        f.sim.hold(150, 0.5);
        f.sim.spin(TrickDetector::kRoll, 180, 500, 0.8);
        f.sim.settle();
        CHECK(only(f.sim, "IMMELMANN"));
    }
    // Half a loop up and half a roll, but the roll first: a split-S is not an Immelmann's.
    // (The roll is from upright, the loop after it.) And a half loop alone: nothing.
    { Flight f; f.sim.spin(TrickDetector::kPitch, 180, 250, 1.6); f.sim.hold(1500, 0.4); f.sim.settle(); CHECK(none(f.sim)); }
    // A sideways flip: on its side, a full flip, back.
    {
        Flight f;
        f.sim.spin(TrickDetector::kRoll, 90, 300);
        f.sim.spin(TrickDetector::kPitch, 360, 800);
        f.sim.spin(TrickDetector::kRoll, -90, 300);
        f.sim.settle();
        CHECK(only(f.sim, "SIDEWAYS FLIP"));
    }
    // A barrel roll: a slow roll, the nose pulled up through it.
    {
        Flight f;
        f.sim.turn(180, 0, 300, 1240, 1.2);
        f.sim.settle();
        CHECK(only(f.sim, "BARREL ROLL"));
    }
    // A trippy spin: a quick yaw spin with a roll turning in it.
    {
        Flight f;
        f.sim.turn(0, 700, 350, 1060);
        f.sim.settle();
        CHECK(only(f.sim, "DOUBLE TRIPPY SPIN") && f.sim.got[0].points == 900);
    }
    // A split-S: half a roll to inverted, then half a loop down.
    {
        Flight f;
        f.sim.spin(TrickDetector::kRoll, -180, 500);
        f.sim.spin(TrickDetector::kPitch, 180, 250, 1.5);
        f.sim.settle();
        CHECK(only(f.sim, "SPLIT-S"));
    }
    // Half a roll alone, and a half loop alone: nothing.
    {
        Flight f;
        f.sim.spin(TrickDetector::kRoll, 180, 500);
        f.sim.hold(1000, 0.3);
        f.sim.spin(TrickDetector::kRoll, -180, 500);
        f.sim.hold(1000);
        f.sim.spin(TrickDetector::kPitch, 180, 250, 1.5);
        f.sim.settle();
        CHECK(none(f.sim));
    }
    // A roll then a flip, back to back: two tricks, in order.
    {
        Flight f;
        f.sim.spin(TrickDetector::kRoll, 360, 900);
        f.sim.hold(80, 0.5);
        f.sim.spin(TrickDetector::kPitch, 360, 900);
        f.sim.settle();
        CHECK(f.sim.names() == (std::vector<std::string>{ "ROLL", "BACKFLIP" }));
    }
    // A flip, then the same flip again at once the other way (a flick back): one each.
    {
        Flight f;
        f.sim.spin(TrickDetector::kPitch, 360, 900);
        f.sim.spin(TrickDetector::kPitch, -360, 900);
        f.sim.settle();
        CHECK(f.sim.names() == (std::vector<std::string>{ "BACKFLIP", "FRONT FLIP" }));
    }
    // Hovering with the sticks busy - wobbles, a gentle carve: nothing.
    {
        Flight f;
        for (int k = 0; k < 10; k++) {
            f.sim.turn(60 * std::sin(k), 80, 70 * std::cos(k * 1.7), 300, 1.1);
            f.sim.turn(-60 * std::sin(k), -40, -70 * std::cos(k * 1.7), 300, 1.1);
        }
        f.sim.settle();
        CHECK(none(f.sim));
    }
    // A picture lost on the link mid-flip (its 60 ms of samples): bridged, still a flip.
    {
        Flight f;
        f.sim.hole_at = f.sim.t + 200000;
        f.sim.hole_us = 60000;
        f.sim.spin(TrickDetector::kPitch, 360, 800);
        f.sim.settle();
        CHECK(only(f.sim, "BACKFLIP"));
    }
    // The motors buzzing on the gyro (25 deg/s at 180 Hz): hovering is still nothing, a flip
    // still one flip.
    {
        Flight f;
        f.sim.vib_dps = 25;
        f.sim.hold(3000, 1.0);
        f.sim.spin(TrickDetector::kPitch, 360, 700);
        f.sim.settle();
        CHECK(only(f.sim, "BACKFLIP"));
    }
    // A power loop slowing over the top: 300 deg/s in, 90 at the top, 300 out.
    {
        Flight f;
        for (int i = 0; i < 2000; i++) {
            const double ang = i / 2000.0;
            f.sim.turn(90 + 210 * std::fabs(std::cos(kPi * ang)), 0, 0, 1, 1.8, 0);
        }
        f.sim.hold(300, 1.0);
        f.sim.settle();
        CHECK(only(f.sim, "POWER LOOP"));
    }
    // Two flips with a breath between them (150 ms below 40 deg/s): two flips, not a double.
    {
        Flight f;
        f.sim.spin(TrickDetector::kPitch, 360, 800);
        f.sim.hold(150, 0.5);
        f.sim.spin(TrickDetector::kPitch, 360, 800);
        f.sim.settle();
        CHECK(f.sim.names() == (std::vector<std::string>{ "BACKFLIP", "BACKFLIP" }));
    }
    // A run of freestyle, back to back.
    {
        Flight f;
        f.sim.vib_dps = 15;
        f.sim.spin(TrickDetector::kRoll, 360, 800);
        f.sim.hold(300, 1.0);
        f.sim.spin(TrickDetector::kPitch, -360, 750);
        f.sim.hold(400, 1.0);
        f.sim.spin(TrickDetector::kRoll, 180, 500);
        f.sim.spin(TrickDetector::kPitch, 180, 300, 1.6);
        f.sim.hold(700, 1.0);
        f.sim.spin(TrickDetector::kPitch, 360, 220, 1.8);
        f.sim.hold(500, 1.0);
        f.sim.spin(TrickDetector::kYaw, 1080, 800);
        f.sim.hold(400, 1.0);
        f.sim.orbit(65, 160, 2500);
        f.sim.settle();
        CHECK(f.sim.names() == (std::vector<std::string>{ "ROLL", "FRONT FLIP", "SPLIT-S", "POWER LOOP", "TRIPLE YAW SPIN", "ORBIT" }));
        if (f.sim.names().size() != 6) for (const std::string& n : f.sim.names()) std::printf("  got %s\n", n.c_str());
    }
    // The camera tilted 40 degrees: a yaw spin is still a yaw spin, a roll a roll.
    { Flight f(40.0); f.sim.spin(TrickDetector::kYaw, 360, 600); f.sim.settle(); CHECK(only(f.sim, "YAW SPIN")); }
    { Flight f(40.0); f.sim.spin(TrickDetector::kRoll, 360, 800); f.sim.settle(); CHECK(only(f.sim, "ROLL")); }

    // The trick library: each entry's script, flown through the detector - from the camera's IMU
    // and from the flight controller's at 50 a second - is that entry's trick, once.
    for (const motion::TrickMove& m : motion::trick_moves()) {
        char want[32];
        motion::trick_move_name(m, want, sizeof(want));
        auto fly = [&](Sim& s) {
            for (const motion::MoveSeg& g : m.segs) s.turn(g.pitch, g.yaw, g.roll, g.ms, g.thrust, 40);
            s.settle();
        };
        { Flight f; fly(f.sim); if (!only(f.sim, want)) { std::printf("  (library, camera IMU: %s)\n", want); fails++; } }
        { FcFlight f(50); fly(f.sim); if (!only(f.sim, want)) { std::printf("  (library, FC IMU: %s)\n", want); fails++; } }
        CHECK(motion::trick_move_index(m.kind, m.dir) == (int)(&m - &motion::trick_moves()[0]));
    }
    CHECK(motion::trick_moves().size() == 13);
    CHECK(motion::trick_move_goal(0) == 1 && motion::trick_move_goal(1) == 5 && motion::trick_move_goal(23) == 25);
    CHECK(motion::trick_move_goal(250) == 500 && motion::trick_move_goal(612) == 750);
    CHECK(motion::trick_move_level(motion::trick_moves()[0]) == 0 && motion::trick_move_level(motion::trick_moves()[7]) == 2);
    CHECK(motion::trick_move_index(TrickKind::kFlip, -1) == 1 && motion::trick_move_index(TrickKind::kPowerLoop, -1) == 5);
    // Its animation: a backflip ends level, upside down halfway; a yaw spin stays upright; a power
    // loop climbs and comes back round.
    {
        const std::vector<motion::TrickMove>& k = motion::trick_moves();
        std::vector<motion::MovePose> v = motion::fly_move(k[0], 60);
        float min_up = 1;
        for (const motion::MovePose& q : v) min_up = std::min(min_up, q.R[4]);
        CHECK(min_up < -0.95f && v.back().R[4] > 0.98f && std::fabs(v.back().R[8] - 1) < 0.03f);
        v = motion::fly_move(k[3], 60);
        min_up = 1;
        for (const motion::MovePose& q : v) min_up = std::min(min_up, q.R[4]);
        CHECK(min_up > 0.999f);
        v = motion::fly_move(k[5], 60);
        float top = 0;
        for (const motion::MovePose& q : v) top = std::max(top, q.p[1]);
        CHECK(top > 4 && std::fabs(v.back().p[1]) < 1.0f && v.back().R[4] > 0.98f);
        CHECK(std::fabs((float)v.size() - 60 * 2.94f) < 2);
    }

    // The same tricks read from the flight controller's IMU, as on the Lite+: 50 a second (the
    // default), on kestrel-air's uneven slots, arriving in bursts; with a 1024-a-g accelerometer
    // too (learned when still).
    CHECK(fly_all<Flight>("camera IMU") == 0);
    CHECK(fly_all<FcFlight>("FC IMU, 50 a second", 50) == 0);
    CHECK(fly_all<FcFlight>("FC IMU, 50 a second, 1024 a g", 50, 1024) == 0);
    {
        // 20 a second (a kestrel-air before --fc-imu-hz): reported, not required.
        const int bad = fly_all<FcFlight>("FC IMU, 20 a second", 20);
        std::printf("FC IMU at 20 a second: %d of 19 wrong\n", bad);
    }
    // The gyro's units by firmware: Betaflight's counts (16.4 a deg/s), INAV's deg/s - and a flip
    // read right in each.
    CHECK(motion::FcImuFeed::gyro_per_dps("BTFL") == 16.4 && motion::FcImuFeed::gyro_per_dps("EMUF") == 16.4);
    CHECK(motion::FcImuFeed::gyro_per_dps("INAV") == 1.0 && motion::FcImuFeed::gyro_per_dps("????") == 16.4);
    {
        FcFlight f(50);
        f.sim.fc_gyro_per_dps = 1.0;            // INAV
        f.feed.set_gyro_per_dps(1.0);
        f.sim.spin(TrickDetector::kRoll, 360, 900);
        f.sim.settle();
        CHECK(only(f.sim, "ROLL") && std::fabs(f.sim.got[0].deg - 360) < 40);
        f.feed.reset();
        CHECK(f.feed.gyro_per_dps() == 1.0);    // kept across a reset
    }
    // The feed's clock: bursts put back as far apart as they come on average, the scale learned.
    {
        FcFlight f(50, 1024);
        CHECK(f.feed.period_us() > 18000 && f.feed.period_us() < 24000 && f.feed.acc_1g() == 1024);   // the slots average 22 ms
        double d[3];
        CHECK(f.det.down(d) && std::fabs(d[1] - 1.0) < 0.05);
    }
    // Through the facade: the flight controller's samples score; while the camera's IMU sends
    // they are ignored (one or the other), and back on the camera's its tilt is used again.
    {
        motion::Tricks& tk = motion::Tricks::get();
        tk.test_reset();
        tk.set_cam_tilt(25.0);
        Sim sim;
        sim.tricks = &tk;
        sim.tilt = 0;
        sim.fc_hz = 50;
        sim.vib_g = 0.05;
        sim.hold(1000);
        sim.takeoff();
        sim.hold(500);
        sim.spin(TrickDetector::kRoll, 360, 900);
        sim.settle();
        motion::TrickView v = tk.view(sim.t / 1000);
        CHECK(v.have_last && v.last.kind == TrickKind::kRoll);
        // The library's record: one ROLL landed, entry 2 to save, once.
        CHECK(tk.move_stat(2).landed == 1 && tk.move_stat(2).turns == 1 && tk.move_stat(0).landed == 0);
        CHECK(tk.take_move_stats_to_save() == (1u << 2) && tk.take_move_stats_to_save() == 0);
        // A camera sample now: the FC's are ignored for a second.
        const double w0[3] = {0, 0, 0}, a0[3] = {0, -1, 0};
        tk.sample(sim.t, w0, a0, sim.t / 1000);
        sim.spin(TrickDetector::kPitch, 360, 900);
        sim.settle();
        CHECK(tk.view(sim.t / 1000).last.kind == TrickKind::kRoll);
    }

    // ---- the score ----
    {
        motion::TrickScore s;
        s.set_best(1000);
        Trick a, b;
        a.points = 100; snprintf(a.name, sizeof(a.name), "ROLL");
        b.points = 300; snprintf(b.name, sizeof(b.name), "DOUBLE BACKFLIP");
        s.start(0);
        s.add(a, 1000);
        s.add(b, 2500);
        s.add(a, 4000);                                   // within 2.5 s of the last: x3
        CHECK(s.combo().n == 3 && s.flight().score == 0);
        CHECK(!s.tick(6000));
        CHECK(s.tick(6600) && s.flight().score == 1500 && s.banked_points == 1500 && s.banked_n == 3);
        CHECK(s.flight().best_combo == 1500 && s.flight().new_best && s.best() == 1500);
        s.add(a, 20000);                                  // alone
        CHECK(s.finish(21000) && s.flight().score == 1600 && s.flight().tricks == 4);
        CHECK(!strcmp(s.flight().best_trick, "DOUBLE BACKFLIP"));
        // Six in a row: the multiplier stops at 5.
        s.start(0);
        for (int i = 0; i < 6; i++) s.add(a, 1000 + i * 1000);
        CHECK(s.finish(7500) && s.flight().score == 3000);
    }

    // ---- through the facade, as the IMU thread and MSP_STATUS drive it ----
    {
        motion::Tricks& tk = motion::Tricks::get();
        tk.test_reset();
        tk.set_cam_tilt(25.0);
        tk.set_best(400);
        Sim sim;
        sim.tricks = &tk;
        tk.set_armed(0, sim.t / 1000);
        sim.hold(1000);
        sim.spin(TrickDetector::kRoll, 360, 900);         // disarmed, in a hand: not scored
        sim.settle();
        CHECK(!tk.view(sim.t / 1000).have_last && !tk.view(sim.t / 1000).flying);
        const uint32_t v0 = tk.version();
        tk.set_armed(1, sim.t / 1000);
        CHECK(tk.version() != v0 && tk.view(sim.t / 1000).flying);
        sim.takeoff();
        sim.hold(300);
        sim.spin(TrickDetector::kPitch, 360, 800);
        sim.hold(600);
        sim.spin(TrickDetector::kRoll, 360, 900);
        sim.hold(500);
        motion::TrickView v = tk.view(sim.t / 1000);
        CHECK(v.have_last && !strcmp(v.last.name, "ROLL") && v.combo_n == 2 && v.combo_mult == 2);
        CHECK(v.score == 0 && v.combo_points == 200);
        sim.hold(3000);
        v = tk.view(sim.t / 1000);
        CHECK(v.combo_n == 0 && v.score == 400 && v.banked_points == 400 && v.banked_n == 2);
        sim.spin(TrickDetector::kPitch, 720, 900);
        sim.settle();
        tk.set_armed(0, sim.t / 1000);                    // landed: the combo banked, the card up
        v = tk.view(sim.t / 1000);
        CHECK(v.summary && !v.flying && v.ended.score == 700 && v.ended.tricks == 3 && v.ended.new_best);
        CHECK(!strcmp(v.ended.best_trick, "DOUBLE BACKFLIP"));
        int best = 0;
        CHECK(tk.take_best_to_save(&best) && best == 700 && !tk.take_best_to_save(&best));
        CHECK(!tk.view(sim.t / 1000 + motion::Tricks::kSummaryMs + 1).summary);   // the card goes
        // Armed again: a new flight, the card gone at once.
        tk.set_armed(1, sim.t / 1000);
        v = tk.view(sim.t / 1000);
        CHECK(v.flying && !v.summary && v.score == 0 && v.best == 700);
        // Off: nothing read.
        tk.set_mode(motion::Tricks::kOff);
        sim.spin(TrickDetector::kPitch, 360, 800);
        sim.settle();
        CHECK(!tk.view(sim.t / 1000).have_last);
        tk.set_mode(motion::Tricks::kAuto);
    }
    // No arm state at all (no flight controller link): the first trick starts a flight, sitting
    // still on the ground for 5 s ends it.
    {
        motion::Tricks& tk = motion::Tricks::get();
        tk.test_reset();
        Sim sim;
        sim.tricks = &tk;
        sim.hold(1000);
        sim.takeoff();
        sim.hold(300);
        sim.spin(TrickDetector::kRoll, 360, 900);
        sim.settle();
        CHECK(tk.view(sim.t / 1000).flying);
        // Hovering dead still for 6 s is not landing: the motors are still buzzing.
        sim.hold(6000, 1.0);
        CHECK(tk.view(sim.t / 1000).flying);
        sim.on_ground = true;
        sim.hold(6000);
        motion::TrickView v = tk.view(sim.t / 1000);
        CHECK(!v.flying && v.summary && v.ended.score == 100);
    }
    // ON: disarmed scores too (a quad turned in the hand on the bench), and putting it down for 5 s
    // ends the flight. Back to AUTO, disarmed scores nothing again - and a bench flight still under
    // way when it switches ends at rest all the same.
    {
        motion::Tricks& tk = motion::Tricks::get();
        tk.test_reset();
        Sim sim;
        sim.tricks = &tk;
        tk.set_armed(0, sim.t / 1000);
        tk.set_mode(motion::Tricks::kOn);
        CHECK(tk.mode() == motion::Tricks::kOn && tk.enabled());
        sim.hold(1000);
        sim.spin(TrickDetector::kRoll, 360, 900);
        sim.settle();
        motion::TrickView v = tk.view(sim.t / 1000);
        CHECK(v.have_last && v.flying && v.last.kind == motion::TrickKind::kRoll);
        sim.hold(6000);
        v = tk.view(sim.t / 1000);
        CHECK(!v.flying && v.summary && v.ended.score == 100);
        // ON -> AUTO mid bench flight: it ends at rest.
        sim.spin(TrickDetector::kPitch, 360, 800);
        sim.settle();
        CHECK(tk.view(sim.t / 1000).flying);
        tk.set_mode(motion::Tricks::kAuto);
        sim.hold(6000);
        CHECK(!tk.view(sim.t / 1000).flying);
        // AUTO, disarmed: nothing.
        sim.spin(TrickDetector::kRoll, 360, 900);
        sim.settle();
        v = tk.view(sim.t / 1000);
        CHECK(!v.flying && v.last.kind == motion::TrickKind::kFlip);
        // ON, armed: as AUTO - disarming ends the flight.
        tk.set_mode(motion::Tricks::kOn);
        tk.set_armed(1, sim.t / 1000);
        sim.takeoff();
        sim.spin(TrickDetector::kRoll, 360, 900);
        sim.settle();
        CHECK(tk.view(sim.t / 1000).flying);
        tk.set_armed(0, sim.t / 1000);
        v = tk.view(sim.t / 1000);
        CHECK(!v.flying && v.summary && v.ended.score == 100);
    }

    std::printf(fails ? "%d failed\n" : "all passed\n", fails);
    return fails != 0;
}
