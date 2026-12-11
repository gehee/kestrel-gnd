#pragma once

// DVR > Record on Arm, decided once for every receiver: the VRX Pro drives it
// from its frame timers (hud/osd_frame.cpp), the AR9311s from their main loop
// (app/ascent_main.cpp), each with its own recorder.
//
// REC starts at the arming, or at the first word, armed, after a start (the
// goggles restarted in flight). A recording started so stops 3 s after the
// disarm, if the aircraft has not armed again by then. One the pilot started
// is theirs, and one they stopped (or the card ended) stays stopped. The link
// going quiet (arm -1) stops nothing: that is when a crash is being recorded.

#include <cstdint>
#include <string>

namespace kestrel_ui {

class RecordOnArm {
public:
    enum class Action { None, Start, Stop };
    static constexpr uint64_t kStopAfterMs = 3000;   // after the disarm
    static constexpr uint64_t kOpenWithinMs = 2000;  // a start that has opened no file by then failed

    // arm: 1 armed, 0 disarmed, -1 not known. recording and file: the
    // recorder now (file "" until it has one). What to do with the recorder.
    Action update(uint64_t now_ms, int arm, bool enabled, bool recording, const std::string& file) {
        Action action = Action::None;
        if (arm == 1 && seen_ != 1) {
            disarm_ms_ = 0;
            if (enabled && !recording) {
                ours_ = true; file_.clear(); start_ms_ = now_ms; action = Action::Start;
            }
        } else if (arm == 0 && seen_ == 1 && ours_) {
            disarm_ms_ = now_ms ? now_ms : 1;
        }
        if (ours_ && action == Action::None) {
            // Ours is the file the arming opened: once it has one, any other
            // (REC pressed in between, the card ending it) is not ours to stop.
            if (file_.empty()) {
                if (recording && !file.empty()) file_ = file;
                else if (!recording && now_ms - start_ms_ >= kOpenWithinMs) ours_ = false;   // it never started
            } else if (!recording || file != file_) {
                ours_ = false;
            }
        }
        if (ours_ && disarm_ms_ && now_ms - disarm_ms_ >= kStopAfterMs) {
            if (recording && !file_.empty() && file == file_) action = Action::Stop;
            ours_ = false;
        }
        if (!ours_) { file_.clear(); disarm_ms_ = 0; }
        if (arm >= 0) seen_ = arm;
        return action;
    }
    // The file a start by arming opened ("" when none is ours).
    const std::string& file() const { return file_; }

private:
    int seen_ = -1;
    bool ours_ = false;
    std::string file_;
    uint64_t start_ms_ = 0, disarm_ms_ = 0;
};

}  // namespace kestrel_ui
