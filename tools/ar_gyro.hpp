#pragma once
// A recording (.kar) played with the other gyro than the one it was flown with (AR panel > Gyro):
// its lines as they would have been, for the tools' --gyro camera|fc.
//
// The flight controller's: its answers as the air unit stamped them (S lines, command 102) turned
// into the camera's axes, as hud/osd_ar.cpp does. The camera's: its samples (I lines, ar_record_imu),
// where the flight went by the other. The tracker's answers (OS) stay as they came: it goes by the
// flight controller's gyro and accelerometer whichever is chosen.
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "ar/fc_gyro.hpp"
#include "ar/session.hpp"
#include "tools/ar_samples.hpp"

namespace ar {

class GyroLines {
public:
    enum Which { kRecorded, kCamera, kFc };
    static bool parse(const char* v, Which* w) {
        if (!std::strcmp(v, "camera")) *w = kCamera;
        else if (!std::strcmp(v, "fc")) *w = kFc;
        else return false;
        return true;
    }
    GyroLines(FILE* f, Which w) : f_(f), which_(w) {}

    // The next line, into a buffer of 1024. s: the session they are played into (how the camera
    // sits, as known by then).
    bool next(char* out, const Session& s) {
        while (at_ >= lines_.size()) {
            if (!fill(s)) return false;
        }
        std::snprintf(out, 1024, "%s", lines_[at_++].c_str());
        return true;
    }
    // Pictures given the gyro asked for, and those it had nothing for.
    size_t given() const { return given_; }
    size_t without() const { return without_; }

private:
    // One picture's lines, up to its F: what came with it was all there when it was drawn.
    bool fill(const Session& s) {
        lines_.clear();
        at_ = 0;
        char l[1024];
        std::vector<std::string> in;
        while (std::fgets(l, sizeof l, f_)) {
            in.push_back(l);
            if (l[0] == 'F' && l[1] == ' ') break;
        }
        if (in.empty()) return false;
        if (which_ == kRecorded) { lines_ = std::move(in); return true; }
        for (const std::string& x : in) {
            if (which_ == kFc) answer(x.c_str());
            else take_sample(x.c_str(), &imu_);
        }
        for (const std::string& x : in) which_ == kFc ? by_fc(x, s) : by_camera(x);
        return true;
    }
    void answer(const char* l) {
        double t;
        int cmd, n = 0;
        if (l[0] != 'S' || std::sscanf(l + 1, "%lf %d %n", &t, &cmd, &n) != 2 || cmd != 102 || !n) return;
        unsigned b[12];
        const char* p = l + 1 + n;
        for (unsigned& x : b) { if (std::sscanf(p, "%2x", &x) != 1) return; p += 2; }
        const int16_t g[3] = { (int16_t)(b[6] | b[7] << 8), (int16_t)(b[8] | b[9] << 8), (int16_t)(b[10] | b[11] << 8) };
        stand_.add(t, g);
    }
    void put(const char* fmt, double t, const Quat& q) {
        char l[160];
        std::snprintf(l, sizeof l, fmt, t, q.w, q.x, q.y, q.z);
        lines_.push_back(l);
    }
    void mark(const char* fmt, double t) { put(fmt, t, Quat()); }
    static bool is(const std::string& l, const char* kind) { return !l.compare(0, std::strlen(kind), kind); }

    void by_fc(const std::string& l, const Session& s) {
        // (the camera's: its turn ahead, its accelerometer, its losses)
        if (is(l, "GA ") || is(l, "U ") || is(l, "Z ") || is(l, "J ") || is(l, "T ")) return;
        double t;
        if (!is(l, "G ") || std::sscanf(l.c_str() + 1, "%lf", &t) != 1) { lines_.push_back(l); return; }
        const Learned& k = s.quad();
        if (!mounted_ || k.tilt_deg != mount_.tilt_deg || k.yaw_deg != mount_.yaw_deg || k.roll_deg != mount_.roll_deg) {
            stand_.set_mount(k.body_from_cam());
            mount_ = k;
            mounted_ = true;
        }
        if (!began_) {
            mark("Z %.4f\n", t);
            mark("T %.4f 1\n", t);
            began_ = true;
            losses_ = stand_.losses();
        }
        if (stand_.losses() != losses_) { mark("J %.4f\n", t); losses_ = stand_.losses(); }
        Quat q;
        if (stand_.at(t, &q)) { put("G %.4f %.6f %.6f %.6f %.6f\n", t, q); given_++; }
        else without_++;
    }

    void by_camera(const std::string& l) {
        double t;
        int on;
        if (is(l, "T ") && std::sscanf(l.c_str() + 1, "%lf %d", &t, &on) == 2) {
            fc_ = on != 0;
            pic_ = -1;
            if (t > 0) mark("Z %.4f\n", t);
            return;
        }
        if (!fc_) { if (is(l, "G ")) given_++; lines_.push_back(l); return; }
        if (is(l, "Z ") || is(l, "J ")) return;   // (the flight controller's)
        if (is(l, "G ") && std::sscanf(l.c_str() + 1, "%lf", &t) == 1) {
            if (imu_.empty() || imu_.front().t > t || imu_.back().t < t - 0.02) { without_++; return; }
            if (pic_ >= 0 && t > pic_) {
                if (t - pic_ > 0.5) mark("J %.4f\n", t);
                q_ = motion::qnorm(motion::qmul(q_, turn(imu_, imu_.size(), pic_, t)));
            }
            pic_ = t;
            put("G %.4f %.6f %.6f %.6f %.6f\n", t, q_);
            given_++;
            return;
        }
        if (is(l, "F ") && std::sscanf(l.c_str() + 1, "%lf", &t) == 1 && pic_ >= 0 && t > pic_ && t - pic_ < 0.05 && imu_.back().t > pic_ - 0.02) {
            const Quat q = turn(imu_, imu_.size(), pic_, t);
            char g[160];
            std::snprintf(g, sizeof g, "GA %.4f %.4f %.6f %.6f %.6f %.6f\n", pic_, t, q.w, q.x, q.y, q.z);
            lines_.push_back(g);
        }
        lines_.push_back(l);
    }

    FILE* f_;
    Which which_;
    std::vector<std::string> lines_;
    size_t at_ = 0, given_ = 0, without_ = 0;
    CameraFromFc stand_;
    Learned mount_;
    bool mounted_ = false, began_ = false, fc_ = false;
    uint64_t losses_ = 0;
    std::vector<Sample> imu_;
    double pic_ = -1;
    Quat q_;
};

}  // namespace ar
