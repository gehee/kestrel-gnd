#include "motion/trick_moves.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace motion {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr int kRampMs = 40;
}  // namespace

const std::vector<TrickMove>& trick_moves() {
    static const std::vector<TrickMove> k = {
        { "backflip", TrickKind::kFlip, 1, true, 0,
          "From a hover, punch up a little, then pull the right stick fully back: a quick turn over the top, "
          "nose up. Catch it level with throttle.",
          "a quick turn about pitch, nose up, faster than 120 deg/s",
          { { 500, 0, 0, 0, 1.6f }, { 490, 800, 0, 0, 0.25f }, { 700, 0, 0, 0, 1.3f } } },
        { "frontflip", TrickKind::kFlip, -1, true, 0,
          "The same the other way: right stick fully forward, nose down. Flip fast and catch it hard to lose "
          "less height.",
          "a quick turn about pitch, nose down",
          { { 500, 0, 0, 0, 1.6f }, { 560, -700, 0, 0, 0.25f }, { 700, 0, 0, 0, 1.3f } } },
        { "roll", TrickKind::kRoll, 1, true, 0,
          "Right stick fully to one side: a full turn about the roll axis. A little throttle before it keeps "
          "the height.",
          "a quick turn about roll, either way",
          { { 500, 0, 0, 0, 1.5f }, { 440, 0, 0, 900, 0.3f }, { 700, 0, 0, 0, 1.2f } } },
        { "yawspin", TrickKind::kYawSpin, 1, true, 0,
          "Left stick fully to one side while hovering: the quad spins flat about its yaw axis.",
          "a turn about yaw, 150 deg/s or faster, upright",
          { { 400, 0, 0, 0, 1.0f }, { 640, 0, 600, 0, 1.0f }, { 600, 0, 0, 0, 1.0f } } },
        { "invyawspin", TrickKind::kInvertedYawSpin, 1, true, 0,
          "Half a roll to upside down, spin on yaw while inverted with low throttle, then half a roll back.",
          "a yaw spin while down points up",
          { { 400, 0, 0, 0, 1.5f }, { 400, 0, 0, 500, 0.2f }, { 200, 0, 0, 0, 0.2f }, { 760, 0, 500, 0, 0.2f },
            { 200, 0, 0, 0, 0.2f }, { 400, 0, 0, 500, 0.4f }, { 600, 0, 0, 0, 1.4f } } },
        { "powerloop", TrickKind::kPowerLoop, 1, true, 9,
          "Flying forward, pull the right stick back slowly and hold throttle up: one big loop over the top, "
          "through a gap or around a tree.",
          "a slow turn about pitch (1.2 s or longer), over the top",
          { { 500, 0, 0, 0, 1.0f }, { 1840, 200, 0, 0, 2.0f }, { 600, 0, 0, 0, 1.0f } } },
        { "barrelroll", TrickKind::kBarrelRoll, 1, false, 8,
          "A slow roll with the nose pulled up through it: roll and pitch together, the quad corkscrewing "
          "along its path.",
          "one slow roll with the nose pulled 120 degrees or more",
          { { 400, 0, 0, 0, 1.0f }, { 1240, 180, 0, 300, 1.2f }, { 600, 0, 0, 0, 1.0f } } },
        { "trippyspin", TrickKind::kTrippySpin, 1, true, 0,
          "A fast yaw spin with a whole roll turning through it: the horizon tumbles. The hardest to read, the "
          "highest score.",
          "a yaw spin with a whole flip or roll turning in it",
          { { 400, 0, 0, 0, 1.4f }, { 600, 0, 650, 650, 0.7f }, { 600, 0, 0, 0, 1.3f } } },
        { "splits", TrickKind::kSplitS, 1, false, 8,
          "Half a roll to inverted, then pull back: half a loop down, leaving the way you came, lower.",
          "half a roll from upright, then half a loop pulling the nose through",
          { { 500, 0, 0, 0, 1.0f }, { 400, 0, 0, -500, 0.6f }, { 760, 250, 0, 0, 1.5f }, { 700, 0, 0, 0, 1.0f } } },
        // Added after the first nine: the settings keys go by id, so the order only sets the list's.
        { "halfmatty", TrickKind::kHalfMatty, 1, false, 8,
          "Half a roll to inverted, then push the right stick forward: the nose swings down and under, and "
          "you come out upright, flying backwards, facing where you came from.",
          "half a roll from upright, then half a loop with the nose pushed forward",
          { { 500, 0, 0, 0, 1.0f }, { 400, 0, 0, 500, 0.6f }, { 760, -250, 0, 0, 1.0f }, { 700, 0, 0, 0, 1.0f } } },
        { "immelmann", TrickKind::kImmelmann, 1, false, 8,
          "The split-S the other way up: pull back and climb through half a loop until you are flat and "
          "inverted, then half a roll upright. You leave higher than you came, facing back.",
          "half a loop up from upright, then half a roll back upright",
          { { 500, 0, 0, 0, 1.0f }, { 760, 250, 0, 0, 1.6f }, { 150, 0, 0, 0, 0.5f }, { 400, 0, 0, 500, 0.8f },
            { 700, 0, 0, 0, 1.0f } } },
        { "orbit", TrickKind::kOrbit, 1, true, 6,
          "Bank into a steady turn and keep the camera on something in the middle: a full circle at the same "
          "height and speed, roll and yaw together.",
          "a full turn about the vertical, banked over, slower than a spin",
          { { 400, 0, 0, 0, 1.0f }, { 300, 0, 0, 200, 1.0f }, { 3100, 94.6f, 73.9f, 0, 1.6f }, { 300, 0, 0, -200, 1.0f },
            { 500, 0, 0, 0, 1.0f } } },
        { "sideflip", TrickKind::kSideFlip, 1, true, 0,
          "Roll a quarter onto your side, then flip: the flip turns flat through the air, like a spin on its "
          "edge. Roll the quarter back to finish.",
          "a quick turn about pitch with the quad on its side",
          { { 500, 0, 0, 0, 1.5f }, { 340, 0, 0, 300, 0.8f }, { 490, 800, 0, 0, 0.3f }, { 340, 0, 0, -300, 0.8f },
            { 600, 0, 0, 0, 1.2f } } },
    };
    return k;
}

int trick_move_index(TrickKind kind, int dir) {
    const std::vector<TrickMove>& k = trick_moves();
    for (size_t i = 0; i < k.size(); i++) {
        if (k[i].kind != kind) continue;
        // Flips are two entries, one each way; the rest are one entry whichever way round.
        if (kind == TrickKind::kFlip && (dir > 0) != (k[i].dir > 0)) continue;
        return (int)i;
    }
    return -1;
}

void trick_move_name(const TrickMove& m, char* out, size_t cap) { trick_name(m.kind, 1, m.dir, out, cap); }

int trick_move_points(const TrickMove& m, int turns) { return trick_points(m.kind, turns); }

int trick_move_level(const TrickMove& m) {
    switch (m.kind) {
        case TrickKind::kTrippySpin:
            return 2;
        case TrickKind::kInvertedYawSpin:
        case TrickKind::kPowerLoop:
        case TrickKind::kHalfMatty:
        case TrickKind::kImmelmann:
        case TrickKind::kSideFlip:
            return 1;
        default:
            return 0;
    }
}

int trick_move_goal(int landed) {
    static const int kSteps[] = { 1, 5, 10, 25, 50, 100, 250 };
    for (int s : kSteps)
        if (landed < s) return s;
    return (landed / 250 + 1) * 250;
}

namespace {
// a = a * b, 3x3 row-major.
void mul(float a[9], const double b[9]) {
    float r[9];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) r[i * 3 + j] = (float)(a[i * 3] * b[j] + a[i * 3 + 1] * b[3 + j] + a[i * 3 + 2] * b[6 + j]);
    for (int i = 0; i < 9; i++) a[i] = r[i];
}
// The rotation by ang about the unit axis k.
void axis_angle(const double k[3], double ang, double out[9]) {
    const double c = std::cos(ang), s = std::sin(ang), t = 1 - c, x = k[0], y = k[1], z = k[2];
    const double r[9] = { t * x * x + c, t * x * y - s * z, t * x * z + s * y,
                          t * x * y + s * z, t * y * y + c, t * y * z - s * x,
                          t * x * z - s * y, t * y * z + s * x, t * z * z + c };
    for (int i = 0; i < 9; i++) out[i] = r[i];
}
}  // namespace

std::vector<MovePose> fly_move(const TrickMove& m, int hz) {
    std::vector<MovePose> out;
    const double dt = 1.0 / hz;
    MovePose q = {};
    q.R[0] = q.R[4] = q.R[8] = 1;
    double vy = 0;
    for (const MoveSeg& s : m.segs) {
        const int n = (int)std::lround(s.ms * 1e-3 * hz);
        const int ramp = std::max(1, std::min(n / 2, (int)std::lround(kRampMs * 1e-3 * hz)));
        for (int i = 0; i < n; i++) {
            double k = 1;
            if (i < ramp) k = (i + 0.5) / ramp;
            if (n - i < ramp) k = std::min(k, (n - i - 0.5) / ramp);
            // In these axes (x right, y up, z ahead): nose up turns about -x, a right yaw about +y,
            // right side down about -z.
            const double w[3] = { -s.pitch * k * kPi / 180, s.yaw * k * kPi / 180, -s.roll * k * kPi / 180 };
            const double wn = std::sqrt(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
            if (wn > 1e-9) {
                const double ax[3] = { w[0] / wn, w[1] / wn, w[2] / wn };
                double r[9];
                axis_angle(ax, wn * dt, r);
                mul(q.R, r);
            }
            if (m.fwd > 0) {
                // Where the nose points: the body's z in the world, the third column.
                q.p[0] += (float)(q.R[2] * m.fwd * dt);
                q.p[1] += (float)(q.R[5] * m.fwd * dt);
                q.p[2] += (float)(q.R[8] * m.fwd * dt);
            } else {
                // A hop: thrust's upward part against gravity, damped, sprung back to the start.
                const double up_y = q.R[4];
                vy += ((s.thrust * up_y - 1) * 9.81 * 0.5 - 1.6 * vy - 3.0 * q.p[1]) * dt;
                q.p[1] += (float)(vy * dt);
            }
            q.pitch = (float)(s.pitch * k);
            q.yaw = (float)(s.yaw * k);
            q.roll = (float)(s.roll * k);
            q.thrust = s.thrust;
            out.push_back(q);
        }
    }
    return out;
}

}  // namespace motion
