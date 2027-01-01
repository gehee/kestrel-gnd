#include "ar/calib.hpp"

#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <mutex>
#include <sstream>

namespace ar {

using motion::qconj;
using motion::qlog;
using motion::qmul;
using motion::qnorm;

namespace {
constexpr double kPairS = 0.1;           // a turn is taken over this long
constexpr double kMinTurn = 1.0 * kDeg;  // less says nothing of the mount
constexpr size_t kMaxPairs = 800, kMinPairs = 60;
constexpr size_t kMinLooks = 40, kMaxLooks = 400;
constexpr double kMountSdDeg = 0.5;      // known this well: taken
constexpr double kMountSeenSdDeg = 0.7;   // (from the pictures, with no gyro in the camera)
constexpr double kMountMovedDeg = 2.0;   // this far from what was known, in flight: the camera was moved
constexpr double kLensTurns = 0.03;      // its width from the turns alone (no gyro in the camera): two halves of them agree this well
constexpr double kLensSd = 0.01, kLensMoved = 0.04;   // shares of its width
constexpr size_t kMinGaps = 30, kMaxGaps = 200;

Vec3 rotvec(const Quat& q) {
    double r[3];
    qlog(q, r);
    return { r[0], r[1], r[2] };
}

// The turn R that takes each a to its b best (Davenport's q method: the largest eigenvector
// of a symmetric 4x4, by repeated multiplication from a shift that makes it the largest).
template <class It, class A, class B>
bool best_turn(It lo, It hi, A a, B b, Quat* out) {
    double m[3][3] = {};
    double scale = 0;
    for (It i = lo; i != hi; ++i) {
        const Vec3 x = a(*i), y = b(*i);
        const double xv[3] = { x.x, x.y, x.z }, yv[3] = { y.x, y.y, y.z };
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 3; c++) m[r][c] += yv[r] * xv[c];
        scale += norm(x) * norm(y);
    }
    if (!(scale > 0)) return false;
    const double tr = m[0][0] + m[1][1] + m[2][2];
    const double z[3] = { m[2][1] - m[1][2], m[0][2] - m[2][0], m[1][0] - m[0][1] };
    double k[4][4];
    k[0][0] = tr;
    for (int i = 0; i < 3; i++) {
        k[0][i + 1] = k[i + 1][0] = z[i];
        for (int j = 0; j < 3; j++) k[i + 1][j + 1] = m[i][j] + m[j][i] - (i == j ? tr : 0);
    }
    for (int i = 0; i < 4; i++) k[i][i] += 2 * scale;
    // Squared again and again: the largest one alone is left, however near the next.
    for (int n = 0; n < 24; n++) {
        double s[4][4], big = 0;
        for (int i = 0; i < 4; i++)
            for (int j = 0; j < 4; j++) {
                s[i][j] = 0;
                for (int l = 0; l < 4; l++) s[i][j] += k[i][l] * k[l][j];
                big = std::max(big, std::fabs(s[i][j]));
            }
        if (!(big > 0)) return false;
        for (int i = 0; i < 4; i++)
            for (int j = 0; j < 4; j++) k[i][j] = s[i][j] / big;
    }
    int c = 0;
    for (int i = 1; i < 4; i++) if (k[i][i] > k[c][c]) c = i;
    Quat q{ k[0][c], k[1][c], k[2][c], k[3][c] };
    const double len = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
    if (!(len > 1e-9)) return false;
    q = { q.w / len, q.x / len, q.y / len, q.z / len };
    *out = qnorm(q);
    return true;
}

double median(std::vector<double> v) {
    if (v.empty()) return 0;
    std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
    return v[v.size() / 2];
}

// The mount as angles: body-from-camera less the camera's axes turned to the body's.
void angles(const Quat& body_from_cam, double* tilt, double* yaw, double* roll) {
    double m[9];
    motion::qmat(qmul(body_from_cam, qconj(camera_mount(0))), m);
    *yaw = std::atan2(m[3], m[0]) / kDeg;
    *tilt = std::asin(std::max(-1.0, std::min(1.0, -m[6]))) / kDeg;
    *roll = std::atan2(m[7], m[8]) / kDeg;
}

bool sane_mount(double tilt, double yaw, double roll) {
    return tilt > -30 && tilt < 80 && std::fabs(yaw) < 20 && std::fabs(roll) < 20;
}
bool sane_lens(double hfov) { return hfov > 60 && hfov < 200; }
bool sane_period(double s) { return s == 0 || (s > 0.03 && s < 2.1); }
}  // namespace

std::string Learned::text() const {
    char b[200];
    std::snprintf(b, sizeof(b), "quad 1 acc %.0f mount %d %.2f %.2f %.2f lens %d %.2f gps %d %.4f", acc_1g, mount ? 1 : 0,
                  tilt_deg, yaw_deg, roll_deg, lens ? 1 : 0, hfov_deg, gps ? 1 : 0, gps_period_s);
    return b;
}

bool Learned::parse(const std::string& s) {
    Learned l;
    int m = 0, n = 0, g = 0;
    if (std::sscanf(s.c_str(), "quad 1 acc %lf mount %d %lf %lf %lf lens %d %lf gps %d %lf", &l.acc_1g, &m, &l.tilt_deg,
                    &l.yaw_deg, &l.roll_deg, &n, &l.hfov_deg, &g, &l.gps_period_s) != 9)
        return false;
    if (!std::isfinite(l.acc_1g + l.tilt_deg + l.yaw_deg + l.roll_deg + l.hfov_deg + l.gps_period_s)) return false;
    if (l.acc_1g != 0 && !(l.acc_1g >= 200 && l.acc_1g <= 5000)) return false;
    if (!sane_mount(l.tilt_deg, l.yaw_deg, l.roll_deg) || !sane_lens(l.hfov_deg) || !sane_period(l.gps_period_s)) return false;
    l.mount = m != 0;
    l.lens = n != 0;
    l.gps = g != 0;
    *this = l;
    return true;
}

Learned Given::over(Learned l) const {
    if (acc_1g != kNone) l.acc_1g = acc_1g;
    if (tilt_deg != kNone) {
        if (!l.mount) l.yaw_deg = l.roll_deg = 0;
        l.mount = true;
        l.tilt_deg = tilt_deg;
    }
    if (yaw_deg != kNone) l.yaw_deg = yaw_deg;
    if (roll_deg != kNone) l.roll_deg = roll_deg;
    if (gps_period_s != kNone) { l.gps = true; l.gps_period_s = gps_period_s; }
    return l;
}

double known_lens(const std::string& model, const std::string& sensor) {
    // Three videos of two flights of an Ascent Lite: 126 to 128 degrees each time.
    const double cv2004 = 127.0;
    // Two flights and a turn by hand of an Ascent Nexus X5: 133 to 135 degrees, by how far the picture
    // turned for Betaflight's gyro. An Ascent GT Pro 4W with an Ascent Lite+'s camera: 134 in the air.
    const double os02k10 = 134.0;
    if (sensor == "cv2004") return cv2004;
    if (sensor == "os02k10") return os02k10;
    if (!sensor.empty()) return 0.0;   // (another camera, whatever the air unit)
    if (model == "Ascent Lite") return cv2004;
    if (model == "Ascent Lite+" || model == "Ascent Nexus X5") return os02k10;
    return 0.0;
}

void Calibrator::gather_clear() {
    pairs_.clear();
    looks_.clear();
    gaps_.clear();
    poll_ = 0;
    polls_ = 0;
    m_ = Mount();
    lens_sd_ = 1;
}

bool load_quad(const std::string& path, Learned* l) {
    FILE* f = std::fopen(path.c_str(), "r");
    if (!f) return false;
    char line[512];
    bool ok = false;
    while (!ok && std::fgets(line, sizeof(line), f)) ok = l->parse(line);
    std::fclose(f);
    return ok;
}

namespace {
bool save_line(const std::string& path, const std::string& line) {
    const std::string tmp = path + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "w");
    if (!f) return false;
    const bool ok = std::fprintf(f, "%s\n", line.c_str()) > 0 && std::fflush(f) == 0 && fsync(fileno(f)) == 0;
    std::fclose(f);
    if (!ok) { std::remove(tmp.c_str()); return false; }
    return std::rename(tmp.c_str(), path.c_str()) == 0;
}
}  // namespace

bool save_quad(const std::string& path, const Learned& l) { return save_line(path, l.text()); }

namespace {
// The second line's: their names, where they go, and what they may be.
struct Fine { const char* name; int QuadOwn::*at; bool (*ok)(int); };
const Fine kFine[] = {
    { "tilt", &QuadOwn::tilt, [](int v) { return v >= 0 && v <= QuadOwn::kTiltMax; } },
    { "yaw", &QuadOwn::yaw, [](int v) { return std::abs(v) <= QuadOwn::kSideMax; } },
    { "roll", &QuadOwn::roll, [](int v) { return std::abs(v) <= QuadOwn::kSideMax; } },
    { "acc", &QuadOwn::acc, QuadOwn::acc_ok },
    { "rate", &QuadOwn::rate, QuadOwn::rate_ok },
    { "fc", &QuadOwn::fc_ms, [](int v) { return v >= 0 && v <= QuadOwn::kFcMax; } },
};
bool parse_fine(const std::string& line, QuadOwn* to) {
    std::istringstream in(line);
    std::string word;
    int v = 0;
    QuadOwn o = *to;
    if (!(in >> word >> v) || word != "fine" || v != 1) return false;
    while (in >> word) {
        const Fine* f = std::find_if(std::begin(kFine), std::end(kFine), [&](const Fine& x) { return word == x.name; });
        if (f == std::end(kFine) || !(in >> v) || !f->ok(v)) return false;
        o.*f->at = v;
    }
    *to = o;
    return true;
}
}  // namespace

Given QuadOwn::given() const {
    Given g;
    if (tilt != kNone) g.tilt_deg = tilt;
    if (yaw != kNone) g.yaw_deg = yaw;
    if (roll != kNone) g.roll_deg = roll;
    if (acc != kNone) g.acc_1g = acc;
    if (rate != kNone) g.gps_period_s = rate > 0 ? 1.0 / rate : 0;
    return g;
}

// "own 1 lens 0 gps m10 0 model Ascent Lite"
std::string QuadOwn::text() const {
    static const char* const kGps[] = { "m10", "m8", "custom" };
    std::string m;
    for (char c : model) if (c >= 0x20 && c <= 0x7e && m.size() < 40) m += c;
    std::string fine;
    for (const Fine& f : kFine) if (this->*f.at != kNone) fine += std::string(" ") + f.name + " " + std::to_string(this->*f.at);
    return "own 1 lens " + std::to_string(lens_deg) + " gps " + kGps[gps] + " " + std::to_string(gps == kCustom ? gps_ms : 0) + " model " + m +
           (fine.empty() ? "" : "\nfine 1" + fine);
}

bool QuadOwn::parse(const std::string& text) {
    QuadOwn o;
    const size_t end = text.find('\n');
    const std::string s = text.substr(0, end);
    char g[16] = "";
    int at = 0;
    if (std::sscanf(s.c_str(), "own 1 lens %d gps %15s %d model%n", &o.lens_deg, g, &o.gps_ms, &at) != 3 || !at) return false;
    const std::string gps = g;
    if (gps == "m8") o.gps = kM8;
    else if (gps == "custom") o.gps = kCustom;
    else if (gps != "m10") return false;
    if (o.lens_deg != 0 && (o.lens_deg < kLensMin || o.lens_deg > kLensMax)) return false;
    if (o.gps == kCustom ? o.gps_ms < kDelayMin || o.gps_ms > kDelayMax : o.gps_ms != 0) return false;
    o.model = s.substr((size_t)at);
    o.model.erase(0, o.model.find_first_not_of(' ') == std::string::npos ? o.model.size() : o.model.find_first_not_of(' '));
    while (!o.model.empty() && (unsigned char)o.model.back() <= ' ') o.model.pop_back();
    // (a second line that is spoiled: none of it, the first stands)
    if (end != std::string::npos) parse_fine(text.substr(end + 1, text.find('\n', end + 1) - end - 1), &o);
    *this = o;
    return true;
}

QuadOwn load_own(const std::string& path) {
    QuadOwn o;
    FILE* f = std::fopen(path.c_str(), "r");
    if (!f) return o;
    char text[512];
    text[std::fread(text, 1, sizeof(text) - 1, f)] = 0;
    o.parse(text);
    std::fclose(f);
    return o;
}

bool change_own(const std::string& path, const std::function<void(QuadOwn&)>& change) {
    static std::mutex one;
    std::lock_guard<std::mutex> l(one);
    QuadOwn o = load_own(path);
    change(o);
    return save_line(path, o.text());
}

void Calibrator::start(const Learned& known) {
    const bool given = lens_given_;
    const double hfov = now_.hfov_deg;
    const Given g = given_;
    *this = Calibrator();
    now_ = known;
    given_ = g;
    lens_flown_ = known.lens;
    if (given) fix_lens(hfov);
    changed_ = true;
}

void Calibrator::fix_lens(double hfov) {
    if (hfov == 0) lens_given_ = false;
    if (!sane_lens(hfov) || (lens_given_ && now_.hfov_deg == hfov)) return;
    lens_given_ = true;
    now_.lens = true;
    now_.hfov_deg = hfov;
    changed_ = true;
}

void Calibrator::armed(bool on) {
    if (on == armed_) return;
    armed_ = on;
    if (on) {
        // A quad already known: this flight on its own, in case its camera was turned since.
        if (in_use().ready()) gather_clear();
        return;
    }
    // Landed: this flight's say, refined on the ground so that nothing moves in the air.
    lens_flown_ = true;
    if (!in_use().ready()) return;
    const Mount m = m_ = solve_mount(pairs_);
    if (m.ok) {
        now_.mount = true;
        now_.tilt_deg = m.tilt;
        now_.yaw_deg = m.yaw;
        now_.roll_deg = m.roll;
        changed_ = true;
    }
    double h, sd;
    if (!lens_given_ && solve_lens(&h, &sd) && sd < kLensSd) {
        now_.hfov_deg = h;
        changed_ = true;
    }
}

void Calibrator::fc_imu(double t, const int16_t acc[3], const int16_t gyro[3]) {
    if (!std::isfinite(t)) return;
    fc_.add(t, gyro);
    // Still for a while: what it reads is 1 g, and says which of the usual scales it is in.
    const double still = 10 * FcGyro::kPerDps;
    if (std::abs(gyro[0]) < still && std::abs(gyro[1]) < still && std::abs(gyro[2]) < still) {
        const double m = std::sqrt((double)acc[0] * acc[0] + (double)acc[1] * acc[1] + (double)acc[2] * acc[2]);
        double g = 0;
        for (double s : { 256.0, 512.0, 1024.0, 2048.0, 4096.0 }) if (std::fabs(m / s - 1.0) < 0.12) g = s;
        still_n_ = g > 0 && g == still_g_ ? still_n_ + 1 : g > 0 ? 1 : 0;
        still_g_ = g;
        if (still_n_ >= 25 && g != now_.acc_1g && (!armed_ || now_.acc_1g <= 0)) { now_.acc_1g = g; changed_ = true; }
    } else {
        still_n_ = 0;
    }
    // Pairs from the camera's own gyro, once Betaflight's covers them.
    size_t n = 0;
    for (; n < cams_.size() && cams_[n].t <= fc_.newest(); n++) {
        const CamAt& c = cams_[n];
        if (!cam_ok_) { cam_ok_ = true; cam_t_ = c.t; cam_q_ = c.q; continue; }
        if (c.t - cam_t_ < kPairS) continue;
        Quat b;
        if (c.t - cam_t_ < 3 * kPairS && fc_.turn(cam_t_, c.t, &b)) {
            const Pair p{ rotvec(qmul(qconj(cam_q_), c.q)), rotvec(b), 0 };
            if (norm(p.cam) > kMinTurn && norm(p.body) < 1.0) {
                if (pairs_.size() >= kMaxPairs) pairs_.erase(pairs_.begin(), pairs_.begin() + kMaxPairs / 4);
                pairs_.push_back(p);
            }
        }
        cam_t_ = c.t;
        cam_q_ = c.q;
    }
    cams_.erase(cams_.begin(), cams_.begin() + n);
    solve(t);
}

void Calibrator::camera(double t, const Quat& q) {
    if (!std::isfinite(t) || !sane(q)) return;
    if (!cams_.empty() && t <= cams_.back().t) { if (cams_.back().t - t > 0.5) camera_lost(); else return; }
    cam_live_ = true;
    cam_seen_t_ = t;
    if (cams_.size() >= 400) cams_.erase(cams_.begin(), cams_.begin() + 200);
    cams_.push_back({ t, q });
}

void Calibrator::camera_lost() {
    cams_.clear();
    cam_ok_ = false;
}

void Calibrator::seen(double t1, double t2, const Quat& turn, int used, double hfov, const float* sw) {
    if (!std::isfinite(t1 + t2) || !(t2 > t1) || !sane(turn) || used < 40 || !sane_lens(hfov)) return;
    if (!cam_live_) {
        // No gyro in the camera: the pictures say how it turned (solve_mount).
        const Vec3 v = rotvec(turn);
        Quat b;
        if (fc_.turn(t1, t2, &b)) {
            const Vec3 body = rotvec(b);
            if (norm(v) > kMinTurn && norm(body) > kMinTurn && norm(body) < 1.0) {
                if (pairs_.size() >= kMaxPairs) pairs_.erase(pairs_.begin(), pairs_.begin() + kMaxPairs / 4);
                pairs_.push_back({ v, body, hfov });
            }
        }
        // The turn the lens is judged by is Betaflight's gyro's, through the mount: only once that is known.
        if (!in_use().mount) return;
    }
    if (!sw || lens_held()) return;
    Look l;
    for (int k = 0; k < kSwimN; k++) {
        if (!(sw[k] >= 0 && sw[k] < 10)) return;
        l.s[k] = sw[k];
    }
    if (std::fabs(hfov / look_hfov_ - 1.0) > 1e-3) { looks_.clear(); look_hfov_ = hfov; }   // about another width: over again
    if (looks_.size() >= kMaxLooks) looks_.erase(looks_.begin(), looks_.begin() + kMaxLooks / 4);
    looks_.push_back(l);
}

// How wide the lens is by the turns alone: the picture's against Betaflight's gyro's. It takes no well
// known mount, which a quad that shakes never gives. Taken when the first half and the second say the same.
bool Calibrator::turns_lens(double* hfov) const {
    if (cam_live_ || pairs_.size() < 2 * kMinPairs || !(pairs_.front().hfov > 0)) return false;
    const auto mid = pairs_.begin() + (long)(pairs_.size() / 2);
    const double a = solve_mount({ pairs_.begin(), mid }).hfov, b = solve_mount({ mid, pairs_.end() }).hfov, all = m_.hfov;
    if (!(a > 0 && b > 0 && all > 0) || std::fabs(a / b - 1.0) > kLensTurns) return false;
    *hfov = all;
    return true;
}

Calibrator::Mount Calibrator::solve_mount(std::vector<Pair> p) const {
    Mount m;
    if (p.size() < kMinPairs) return m;
    // From pictures the lens is unknown too: a turn about the camera's x or y is seen as many
    // times too large as the lens is taken too wide. Found in turn with the mount.
    const bool pictures = p.front().hfov > 0;
    double wide = 0;
    auto cam = [&](const Pair& x) {
        if (x.hfov <= 0) return x.cam;
        const double k = wide / x.hfov;
        return Vec3{ x.cam.x * k, x.cam.y * k, x.cam.z };
    };
    auto body = [](const Pair& x) { return x.body; };
    if (pictures) wide = lens_given_ || now_.lens ? now_.hfov_deg : p.back().hfov;
    double s2 = 0;
    for (int round = 0; round < (pictures ? 12 : 3); round++) {
        if (p.size() < kMinPairs / 2 || !best_turn(p.begin(), p.end(), cam, body, &m.q)) return m;
        if (pictures && !lens_given_) {
            // Both have their noise: the ratio of their sizes, not either fitted to the other.
            double gg = 0, vv = 0;
            for (const Pair& x : p) {
                const Vec3 g = rotate(qconj(m.q), x.body), v = cam(x);
                gg += g.x * g.x + g.y * g.y;
                vv += v.x * v.x + v.y * v.y;
            }
            if (!(vv > 0) || !(gg > 0)) return m;
            wide *= std::sqrt(gg / vv);
            if (!sane_lens(wide)) return m;
            if (round < 8) continue;   // settled first, then without the ones that do not fit
        }
        std::vector<double> e;
        for (const Pair& x : p) e.push_back(norm(x.body - rotate(m.q, cam(x))) / norm(x.body));
        const double lim = 3 * median(e);
        std::vector<Pair> good;
        s2 = 0;
        for (size_t i = 0; i < p.size(); i++)
            if (e[i] <= lim) {
                good.push_back(p[i]);
                const Vec3 r = p[i].body - rotate(m.q, cam(p[i]));
                s2 += dot(r, r) / 3;
            }
        if (good.size() == p.size()) break;
        p.swap(good);
    }
    s2 /= p.size();
    // How well it is known about the axis the turns say least of: turns about one axis only
    // leave the mount free to turn about that same axis.
    double c[3][3] = {}, tr = 0;
    for (const Pair& x : p) {
        const double v[3] = { x.body.x, x.body.y, x.body.z };
        for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) c[i][j] += v[i] * v[j];
    }
    tr = c[0][0] + c[1][1] + c[2][2];
    Vec3 v{ 0.6, 0.5, 0.62 };
    double big = 0;
    for (int n = 0; n < 60; n++) {
        const Vec3 w{ c[0][0] * v.x + c[0][1] * v.y + c[0][2] * v.z, c[1][0] * v.x + c[1][1] * v.y + c[1][2] * v.z,
                      c[2][0] * v.x + c[2][1] * v.y + c[2][2] * v.z };
        big = norm(w);
        if (!(big > 0)) return m;
        v = w * (1.0 / big);
    }
    m.sd_deg = 2 * std::sqrt(s2 / std::max(tr - big, 1e-12)) / kDeg;   // (twice: neighbouring pairs err alike)
    angles(m.q, &m.tilt, &m.yaw, &m.roll);
    m.ok = m.sd_deg < (pictures ? kMountSeenSdDeg : kMountSdDeg) && sane_mount(m.tilt, m.yaw, m.roll);
    if (pictures) {
        m.hfov = wide;
    }
    return m;
}

bool Calibrator::solve_lens(double* hfov, double* sd) const {
    // The width that swims least over all the looks; how surely, from how far four parts of
    // them, taken in turn, are apart.
    if (looks_.size() < kMinLooks) return false;
    bool edge = false;
    auto least = [&](size_t from, size_t step) {
        double sum[kSwimN] = {};
        for (size_t i = from; i < looks_.size(); i += step) for (int k = 0; k < kSwimN; k++) sum[k] += looks_[i].s[k];
        const int k = (int)(std::min_element(sum, sum + kSwimN) - sum);
        if (k == 0 || k == kSwimN - 1) { edge = true; return swim_hfov(look_hfov_, k); }
        const double a = sum[k - 1], b = sum[k], c = sum[k + 1], d = a - 2 * b + c;
        const double at = k + (d > 1e-12 ? 0.5 * (a - c) / d : 0);
        return look_hfov_ * (1.0 + kSwimStep * (at - kSwimN / 2));
    };
    *hfov = least(0, 1);
    if (edge) { *sd = 1; return sane_lens(*hfov); }   // farther that way: from there again
    double m = 0, v = 0, x[4];
    for (int i = 0; i < 4; i++) m += (x[i] = least(i, 4)) / 4;
    for (double y : x) v += (y - m) * (y - m) / 3;
    *sd = std::sqrt(v / 4) / m;
    return *sd < kLensSd && sane_lens(*hfov);
}

// Once a second: what has been gathered, applied if it says enough.
void Calibrator::solve(double t) {
    if (t - solved_t_ < 1.0 && t >= solved_t_) return;
    solved_t_ = t;
    if (cam_live_ && t - cam_seen_t_ > 5.0) cam_live_ = false;
    m_ = solve_mount(pairs_);
    const bool known = in_use().ready();
    if (m_.ok) {
        const double off = norm(rotvec(qmul(qconj(now_.body_from_cam()), m_.q))) / kDeg;
        if (!now_.mount || off > (known ? kMountMovedDeg : 0.3)) {
            now_.mount = true;
            now_.tilt_deg = m_.tilt;
            now_.yaw_deg = m_.yaw;
            now_.roll_deg = m_.roll;
            changed_ = true;
        }
    }
    if (lens_held()) return;
    double h = 0;
    lens_sd_ = 1;
    if (solve_lens(&h, &lens_sd_)) {
        const double off = std::fabs(h / now_.hfov_deg - 1.0);
        if (!now_.lens || off > (known ? kLensMoved : 0.01)) {
            now_.hfov_deg = h;
            // Judged about a width far from this one: looked at again about this one before it is taken.
            if (off <= kLensMoved && lens_sd_ < kLensSd) now_.lens = true;
            else if (!known) now_.lens = false;
            looks_.clear();
            changed_ = true;
        }
    } else if (!now_.lens && turns_lens(&h)) {
        now_.hfov_deg = h;   // (and the looks go on, through the mount once it is known: they say it better)
        now_.lens = true;
        looks_.clear();
        changed_ = true;
    } else if (!cam_live_ && !now_.lens && m_.ok && m_.hfov > 0 && std::fabs(m_.hfov / now_.hfov_deg - 1.0) > 0.05) {
        now_.hfov_deg = m_.hfov;   // about right from the turns alone, to look from
        looks_.clear();
        changed_ = true;
    }
}

void Calibrator::fix(double t, const Vec3& ne, double speed, double course) {
    if (!std::isfinite(t + speed + course) || !finite(ne)) return;
    const bool fresh = !fx_ok_ || ne.x != fx_.x || ne.y != fx_.y || speed != fx_speed_ || course != fx_course_;
    const double since = t - fx_t_;
    const bool on = fx_ok_ && since > 0 && since < 0.35;   // no answer lost since the last
    if (on) { poll_ += (since - poll_) / (++polls_ < 50 ? polls_ : 50); }
    if (fresh) {
        // Moving, every fix differs from the one before; standing still some do not.
        if (new_t_ >= 0 && on && speed > 2.0 && fx_speed_ > 2.0 && t - new_t_ < 2.2) {
            if (gaps_.size() >= kMaxGaps) gaps_.erase(gaps_.begin(), gaps_.begin() + kMaxGaps / 2);
            gaps_.push_back(t - new_t_);
        }
        new_t_ = t;
    }
    if (!on || speed <= 2.0) new_t_ = fresh && speed > 2.0 ? t : -1;
    fx_ok_ = true;
    fx_ = ne;
    fx_speed_ = speed;
    fx_course_ = course;
    fx_t_ = t;
    if (gaps_.size() < kMinGaps || (armed_ && now_.gps)) return;
    // The mean gap, without the few a lost answer made long; the usual rate nearest it.
    const double mid = median(gaps_);
    double sum = 0;
    int n = 0;
    for (double g : gaps_) if (g < 1.8 * mid) { sum += g; n++; }
    const double mean = sum / n;
    double period = 0;   // new at every question: as often as it is asked, or more
    if (mean > 1.2 * poll_) {
        double best = 1e9;
        for (double p : { 1.0, 0.5, 0.25, 0.2, 0.125, 0.1, 1.0 / 15, 1.0 / 18, 0.05 }) {
            const double e = std::fabs(std::log(mean / p));
            if (e < best) { best = e; period = p; }
        }
    }
    if (!now_.gps || period != now_.gps_period_s) {
        now_.gps = true;
        now_.gps_period_s = period;
        changed_ = true;
    }
    gaps_.clear();
}

int Calibrator::percent(bool by_picture) const {
    const Learned use = in_use();
    if (by_picture ? use.ready_by_picture() : use.ready()) return 100;
    auto part = [](double x) { return std::min(1.0, std::max(0.0, x)); };
    const double acc = use.acc_1g > 0 ? 1 : part(still_n_ / 25.0);
    const double mount = use.mount ? 1 : 0.9 * std::min(part((double)pairs_.size() / kMinPairs), part((cam_live_ ? kMountSdDeg : kMountSeenSdDeg) / std::max(m_.sd_deg, 1e-6)));
    const double lens = now_.lens ? 1 : 0.9 * std::min(part((double)looks_.size() / kMinLooks), part(kLensSd / std::max(lens_sd_, 1e-6)));
    if (by_picture) return std::min(99, (int)(100 * (0.2 * acc + 0.8 * (cam_live_ ? lens : std::max(lens, 0.9 * part((double)pairs_.size() / (2 * kMinPairs)))))));
    const double gps = use.gps ? 1 : 0.9 * part((double)gaps_.size() / kMinGaps);
    return std::min(99, (int)(100 * (0.1 * acc + 0.35 * mount + 0.4 * lens + 0.15 * gps)));
}

std::string Calibrator::debug() const {
    char b[200];
    std::snprintf(b, sizeof(b), "%d pairs, mount to %.2f deg; %d of the lens, to %.1f%%; %d gaps, asked every %.0f ms", (int)pairs_.size(),
                  m_.sd_deg, (int)looks_.size(), lens_sd_ * 100, (int)gaps_.size(), poll_ * 1e3);
    return b;
}

}  // namespace ar
