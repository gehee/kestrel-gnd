#pragma once
// What differs from quad to quad, learned from flying it and kept for it.
//
// Four things: the scale of Betaflight's accelerometer (a flight controller's chip), how the
// camera sits on the airframe, how wide its lens sees, and how often the GPS makes a fix.
//   - the accelerometer reads 1 g while it sits still;
//   - the camera turns with the airframe: the turns the two gyros (or, with no gyro in the
//     camera, the pictures and Betaflight's) make of the same moment differ by the mount;
//   - with the lens taken too wide or too narrow, the world swims in the picture as it turns;
//   - a fix is new when what it says has changed.
// Not learned, because the flights replayed could not say: the GPS's delay (the pilot can set it, QuadOwn), the drag, and how
// far off the barometer reads in a fast pitched-down pass.
//
// No clocks and no HUD here: ar/session feeds it and applies what it finds.
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "ar/fc_gyro.hpp"
#include "ar/flow.hpp"
#include "ar/geom.hpp"

namespace ar {

struct Learned {
    double acc_1g = 0;                              // the accelerometer's counts at 1 g (0: not known)
    bool mount = false;                             // the camera on the airframe, degrees
    double tilt_deg = 25, yaw_deg = 0, roll_deg = 0;
    bool lens = false;                              // the whole sensor's width seen, degrees
    double hfov_deg = 128;
    bool gps = false;                               // seconds between fixes (0: more often than it is asked)
    double gps_period_s = 0.1;

    bool ready() const { return acc_1g > 0 && mount && lens && gps; }
    // Enough to go by the picture (ar/vio): how the camera sits is found on the way.
    bool ready_by_picture() const { return acc_1g > 0 && lens; }
    Quat body_from_cam() const { return camera_mount(tilt_deg, yaw_deg, roll_deg); }
    // As a file keeps it: one line. parse: false (and nothing changed) if it is not one, or
    // says what no quad is.
    std::string text() const;
    bool parse(const std::string& line);
};

// Some of it given by the pilot for a quad, not learned (QuadOwn): laid over what was learned, which
// goes on being learned underneath.
struct Given {
    static constexpr double kNone = -1000;
    double acc_1g = kNone, tilt_deg = kNone, yaw_deg = kNone, roll_deg = kNone, gps_period_s = kNone;
    bool any() const { return acc_1g != kNone || tilt_deg != kNone || yaw_deg != kNone || roll_deg != kNone || gps_period_s != kNone; }
    // As it is used. With the tilt given the camera counts as known, straight ahead and upright until
    // more is learned; with only its yaw or roll given it is still to be learned.
    Learned over(Learned l) const;
    bool operator==(const Given& o) const {
        return acc_1g == o.acc_1g && tilt_deg == o.tilt_deg && yaw_deg == o.yaw_deg && roll_deg == o.roll_deg && gps_period_s == o.gps_period_s;
    }
};

// A quad's file. Loading one that is not there, or is spoiled: false, nothing changed. Saving:
// a new file beside it, on disk, then renamed over it.
bool load_quad(const std::string& path, Learned* l);
bool save_quad(const std::string& path, const Learned& l);

// What the pilot has set for a quad (the Companion's AR page), beside what was learned of it, in a
// file of its own, "<the air unit's address>.own": learning the quad again leaves it, and what was
// learned does not change with it. Nothing set, no file: all as without it.
struct QuadOwn {
    static constexpr int kDelayMin = 20, kDelayMax = 200;   // ms; a fix older than the tracker's pictures (vio.hpp:
                                                            // kClones of them) would not be taken at all
    static constexpr int kLensMin = 70, kLensMax = 190;     // degrees
    static constexpr int kNone = -1000;             // not set: as learned
    static constexpr int kTiltMax = 70, kSideMax = 10, kFcMax = 60;   // degrees, from 0; degrees either way; ms, from 0
    static constexpr int kM8Ms = 60;                        // an M8's: no measured figure, an M10's to start from
    int lens_deg = 0;                               // the whole sensor's width seen; 0: as known or learned
    enum Gps { kM10, kM8, kCustom } gps = kM10;     // the receiver, for how old a fix is when it is stamped
    int gps_ms = 0;                                 // kCustom's
    // Instead of what was learned: the camera's tilt, yaw and roll on the airframe (degrees), the
    // accelerometer's counts at 1 g, the GPS's fixes a second (0: more often than it is asked).
    int tilt = kNone, yaw = kNone, roll = kNone, acc = kNone, rate = kNone;
    int fc_ms = kNone;                              // how old Betaflight's attitude and height are when stamped (kNone: PoseConfig's)
    std::string model;                              // the air unit's, as it last said it: to know whose file this is

    static bool acc_ok(int counts) { return counts == 256 || counts == 512 || counts == 1024 || counts == 2048 || counts == 4096; }
    static bool rate_ok(int hz) { return hz == 0 || (hz >= 5 && hz <= 25); }
    bool set() const { return lens_deg > 0 || gps != kM10 || fc_ms != kNone || given().any(); }
    Given given() const;
    double fc_delay_s() const { return fc_ms == kNone ? -1 : fc_ms / 1000.0; }   // <0: PoseConfig's
    double gps_delay_s() const { return gps == kCustom ? gps_ms / 1000.0 : gps == kM8 ? kM8Ms / 1000.0 : 0; }   // 0: PoseConfig's (an M10's)
    // A line, and a second for what is set of the rest ("fine 1 tilt 30 rate 5"): goggles older than
    // that read the first alone.
    std::string text() const;
    bool parse(const std::string& text);            // false (and nothing changed): not one, or out of its range
};
// The file as it is ({}: none, or spoiled). change_own: read, changed and written again, one at a time
// whichever threads ask (the HUD's, its files' and the Companion's); false: not written.
QuadOwn load_own(const std::string& path);
bool change_own(const std::string& path, const std::function<void(QuadOwn&)>& change);

// How wide the whole sensor sees on an air unit whose camera is known (degrees); 0: not known, to be
// learned. By the sensor it says it has: cameras are swapped between air units, and the lens goes with
// its sensor. By its model only where it does not say (stock, or an older kestrel-air).
double known_lens(const std::string& model, const std::string& sensor);

class Calibrator {
public:
    // From what is known of this quad (a file's, or nothing).
    void start(const Learned& known);
    // The picture's lens is given (hfov) and not to be learned; 0: it is to be learned again.
    void fix_lens(double hfov_deg);
    // Given for this quad: used instead of what is learned, which is learned all the same.
    void give(const Given& g) { if (!(g == given_)) { given_ = g; changed_ = true; } }
    const Given& given() const { return given_; }

    void fc_imu(double t, const int16_t acc[3], const int16_t gyro[3]);
    // The camera's orientation by its own gyro at a picture.
    void camera(double t, const Quat& q);
    void camera_lost();                // samples of it lost, or started over
    // What was seen between two pictures with the lens taken as hfov wide (whole sensor): the
    // turn (ar/flow's fit_travel) and, with some turn, how each lens swims (ar::swim; else null).
    void seen(double t1, double t2, const Quat& turn, int used, double hfov_deg, const float* swim);
    // Each GPS answer, repeats too.
    void fix(double t, const Vec3& ne, double speed, double course);
    // Armed: what this flight says is gathered from here. Disarmed: taken, if it says it well; and
    // from then on the lens is left as it is until the next flight (a quad carried about, its camera
    // at the ground or a hand, says it wrong). One never known can still be learned by hand.
    void armed(bool on);

    const Learned& now() const { return now_; }        // learned
    Learned in_use() const { return given_.over(now_); }
    // now() or what is given changed since the last call.
    bool take_change() { const bool c = changed_; changed_ = false; return c; }
    // How far along the learning is, 0 to 100.
    int percent(bool by_picture = false) const;
    std::string debug() const;

private:
    struct Pair { Vec3 cam, body; double hfov; };   // the same turn, camera's and airframe's axes (rad); hfov: seen in
                                                    // the picture through a lens taken this wide (0: the camera's gyro)
    struct Mount { bool ok = false; Quat q; double sd_deg = 99; double tilt = 0, yaw = 0, roll = 0;
                   double hfov = 0; };   // hfov: about how wide the lens is, found with it from the pictures (0: not)
    void solve(double t);
    Mount solve_mount(std::vector<Pair> p) const;
    bool turns_lens(double* hfov) const;
    bool solve_lens(double* hfov, double* sd) const;
    void gather_clear();

    Learned now_;
    Given given_;
    bool changed_ = false, lens_given_ = false, armed_ = false;
    bool lens_flown_ = false;                    // the lens is a file's, or a flight's: not changed on the ground
    bool lens_held() const { return lens_given_ || (lens_flown_ && now_.lens && !armed_); }
    FcGyro fc_;
    int still_n_ = 0;
    double still_g_ = 0;
    // the mount
    std::vector<Pair> pairs_;
    bool cam_ok_ = false, cam_live_ = false;
    double cam_t_ = 0, cam_seen_t_ = -1e9;
    Quat cam_q_;
    struct CamAt { double t; Quat q; };
    std::vector<CamAt> cams_;                    // waiting for Betaflight's answers to cover them
    double solved_t_ = -1e9;
    Mount m_;
    // the lens
    struct Look { float s[kSwimN]; };
    std::vector<Look> looks_;                    // through lenses about look_hfov_ wide
    double look_hfov_ = 0;
    double lens_sd_ = 1;
    // the GPS
    bool fx_ok_ = false;
    Vec3 fx_;
    double fx_speed_ = 0, fx_course_ = 0, fx_t_ = 0, new_t_ = -1;
    std::vector<double> gaps_;
    double poll_ = 0;
    int polls_ = 0;
};

}  // namespace ar
