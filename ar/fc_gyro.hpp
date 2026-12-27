#pragma once
// The flight controller's gyro (MSP_RAW_IMU, 50 to 75 a second) as an orientation over time.
//
// Two uses. Every quad: how the airframe turned between two pictures, against how the camera
// did, says how the camera sits on it (ar/calib). An air unit without a camera IMU: turned
// into the camera's axes it stands in for the camera's gyro. Against the camera's own gyro on
// two flights (50 answers a second) it was 0.7 and 1.3 degrees off after 2 s, half the time
// more; correcting it by the turns seen in the pictures did not better that, so it is not.
#include <algorithm>
#include <cstdint>
#include <vector>

#include "ar/geom.hpp"

namespace ar {

class FcGyro {
public:
    static constexpr double kPerDps = 16.4;     // Betaflight's gyro in MSP_RAW_IMU: counts a degree a second
    static constexpr double kGapS = 0.12;       // answers farther apart than this: the turn between is not known
    static constexpr double kAheadS = 0.066;    // carried on past the newest at its rate for this long
    // An answer is stamped as it arrives; what it says was measured, filtered and sent this much
    // before. Against the camera's own gyro on six flights: 5 to 6 ms, on every one.
    static constexpr double kLateS = 0.006;

    // An answer's gyro as sent, come at t (the air unit's clock, seconds).
    void add(double t, const int16_t gyro[3]);
    void reset();
    // The airframe's orientation at t, in its own axes (forward, right, down), from an
    // arbitrary start. False with no answers around t.
    bool at(double t, Quat* q) const;
    // The turn from t1 to t2, as the airframe's axes at t1 see the ones at t2. False over a gap.
    bool turn(double t1, double t2, Quat* q) const;
    // Long gaps so far (each: the orientation does not turn over it).
    uint64_t losses() const { return losses_; }
    double newest() const { return s_.empty() ? -1e9 : s_.back().t; }

private:
    struct S { double t; Quat q; Vec3 w; uint64_t losses; };   // w: rad/s, the offset taken off
    std::vector<S> s_;
    uint64_t losses_ = 0;
    // The gyro's offset, learned while it hardly turns.
    Vec3 bias_{}, sum_{};
    double sq_ = 0;
    int n_ = 0;
};

// Which gyro turns the view (AR panel > Gyro).
enum class GyroFrom { kAuto, kCamera, kFc };
class GyroChoice {
public:
    static constexpr double kShowS = 3.0;       // the camera's is given this long to show it is there
    static constexpr double kFreshS = 1.0;
    static constexpr double kSilentS = 3.0;     // the flight controller's, asked for: silent for this long, the camera's
    // The flight controller's, true. now: seconds; camera: its gyro is live; fc_t: when an answer
    // with the flight controller's last came (below 0: never); picture: a new one is shown. Asked
    // for, the flight controller's is kept over a loss of video: its silence is counted over
    // pictures, not over the time there are none (each change of gyro has the pose found anew).
    // The camera's asked for on a quad without one: the flight controller's, as by itself.
    bool fc(GyroFrom want, double now, bool camera, double fc_t, bool picture) {
        if (first_ < 0) first_ = pic_ = now;
        if (camera) live_ = now;
        if (fc_t != fc_t_) { fc_t_ = fc_t; silent_ = 0; }
        else if (picture) silent_ += std::min(now - pic_, 0.1);
        if (picture) pic_ = now;
        if (want == GyroFrom::kFc && fc_t >= 0 && silent_ < kSilentS) return true;
        return now - std::max(first_, live_) > kShowS && fc_t >= 0 && now - fc_t < kFreshS;
    }

private:
    double first_ = -1, live_ = -1, fc_t_ = -1, pic_ = 0, silent_ = 0;
};

// That gyro standing in for the camera's.
class CameraFromFc {
public:
    void reset() { const Quat m = mount_; *this = CameraFromFc(); mount_ = m; }
    // How the camera sits on the airframe (ar::camera_mount). The orientation does not jump:
    // it goes on from where it was.
    void set_mount(const Quat& body_from_cam);
    void add(double t, const int16_t gyro[3]) { fc_.add(t, gyro); }
    // The camera's orientation at t, from an arbitrary start.
    bool at(double t, Quat* q) const;
    uint64_t losses() const { return fc_.losses(); }
    double newest() const { return fc_.newest(); }

private:
    FcGyro fc_;
    Quat mount_ = camera_mount(25.0);
    Quat start_;             // start-from-gyro's start: changed with the mount
};

}  // namespace ar
