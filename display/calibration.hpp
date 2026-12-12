#pragma once
// DISPLAY > Calibrate Screen, as a list of steps: each mode to try, then
// Refresh Sync FOLLOW, each answered by whoever wears the screen - Enter if
// the picture shows (stays steady, for FOLLOW), Back if not, no answer in
// kAnswerMs a no (a black screen cannot be answered from). Plain logic: the
// HUD runs it (hud/osd_calibrate.cpp), the display sets each mode
// (Display::calibrate_show), and what it found is a ScreenProfile.
// docs/screen-calibration.md.

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

#include "display/cal_mode.hpp"
#include "display/screen_profile.hpp"

namespace display {


class CalibrationRun {
public:
    static constexpr int kAnswerMs = 15000;        // glasses and TVs take seconds to show a mode
    static constexpr int kFollowSettleMs = 5000;   // FOLLOW running before it is asked about
    static constexpr int kFollowMs = 15000;

    enum class Stage { Mode, Follow, Done };

    // modes: best first (Display::calibration_modes). follow_key: the mode
    // FOLLOW is tried in (the screen's fastest listed), "" not to try it.
    CalibrationRun(std::vector<CalMode> modes, std::string follow_key)
        : modes_(std::move(modes)), follow_key_(std::move(follow_key)) { settle(); }

    Stage stage() const { return stage_; }
    const CalMode& mode() const { return modes_[i_]; }
    size_t index() const { return i_; }
    size_t count() const { return modes_.size(); }
    // A key's words ("1920x1080 @ 100 Hz FAST"), or the key itself.
    std::string label(const std::string& key) const {
        for (const CalMode& m : modes_) if (m.key == key) return m.label;
        return key;
    }
    const std::string& follow_key() const { return follow_key_; }
    // The camera rate FOLLOW is held to (0: not said), for its line.
    void set_follow_fps(int fps) { follow_fps_ = fps; }
    // "1920x1080 @ 120 Hz, FOLLOW 100 fps": its mode, without how it is made.
    std::string follow_label() const {
        std::string m = label(follow_key_);
        const size_t comma = m.find(',');
        if (comma != std::string::npos) m.resize(comma);
        return m + ", FOLLOW" + (follow_fps_ > 0 ? " " + std::to_string(follow_fps_) + " fps" : std::string());
    }
    // The key the screen should show now: the mode asked about, FOLLOW's.
    std::string showing() const {
        return stage_ == Stage::Mode ? modes_[i_].key : stage_ == Stage::Follow ? follow_key_ : std::string();
    }
    // How long to wait for an answer at this step, ms.
    int answer_ms() const { return stage_ == Stage::Follow ? kFollowSettleMs + kFollowMs : kAnswerMs; }

    // The answer at this step (a timeout is a no); then the next step.
    void answer(bool yes) {
        if (stage_ == Stage::Mode) {
            const CalMode& m = modes_[i_];
            (yes ? ok_ : no_).push_back(m.key);
            if (yes && m.fast) fast_seen_.push_back(size(m.key) + "@" + std::to_string(m.hz));
            i_++;
        } else if (stage_ == Stage::Follow) {
            sync_ |= sync_verified::kFollowTried | (yes ? sync_verified::kFollowOk : 0);
            stage_ = Stage::Done;
            return;
        }
        settle();
    }

    // What was found, into the screen's profile (its other answers replaced).
    void apply(ScreenProfile& p) const {
        p.ok = ok_;
        p.no = no_;
        p.conv.clear();   // the motion test is gone: nothing marked converted
        p.sync = sync_;
    }
    // Every step and how it went, in order: the modes, then FOLLOW - for the
    // list on its panel. Skipped: a mode not asked about (a FAST one was
    // seen at its rate first).
    enum class Result { Waiting, Now, Pass, Fail, Skipped };
    struct Item { std::string label; Result result; };
    std::vector<Item> items() const {
        std::vector<Item> v;
        for (size_t j = 0; j < modes_.size(); j++) {
            const std::string& k = modes_[j].key;
            Result r = Result::Waiting;
            if (stage_ == Stage::Mode && j == i_) r = Result::Now;
            else if (std::find(ok_.begin(), ok_.end(), k) != ok_.end()) r = Result::Pass;
            else if (std::find(no_.begin(), no_.end(), k) != no_.end()) r = Result::Fail;
            else if (j < i_ || stage_ != Stage::Mode) r = Result::Skipped;
            v.push_back({modes_[j].label, r});
        }
        if (!follow_key_.empty())
            v.push_back({follow_label(),
                         stage_ == Stage::Follow ? Result::Now
                         : (sync_ & sync_verified::kFollowOk) ? Result::Pass
                         : (sync_ & sync_verified::kFollowTried) ? Result::Fail : Result::Waiting});
        return v;
    }
    const std::vector<std::string>& seen() const { return ok_; }
    const std::vector<std::string>& not_seen() const { return no_; }
    int sync() const { return sync_; }   // FOLLOW's answer (sync_verified's bits)

    // Screen Mode after it, at the size the screen is in ("1920x1080"; ""
    // any): the mode seen at the camera's rate (FAST first) - "" for Auto,
    // which takes it and follows the camera into the others confirmed - else
    // the fastest seen, fixed; "" if none. Modes at another size are kept
    // for Screen Mode's list, never picked.
    std::string pick(int camera_fps, const std::string& at_size = std::string()) const {
        auto here = [&](const std::string& k) { return at_size.empty() || size(k) == at_size; };
        for (const std::string& k : ok_)
            if (here(k) && camera_fps > 0 && rate(k) == camera_fps) return std::string();
        std::string best;
        for (const std::string& k : ok_)
            if (here(k) && (best.empty() || rate(k) > rate(best) ||
                            (rate(k) == rate(best) && key_unlisted(k) && !key_unlisted(best))))
                best = k;
        return best;
    }

    // "1920x1080" of "1920x1080@100F".
    static std::string size(const std::string& key) { return key.substr(0, key.find('@')); }
    static int rate(const std::string& key) {
        const size_t at = key.find('@');
        return at == std::string::npos ? 0 : atoi(key.c_str() + at + 1);
    }

private:
    // On to the next mode worth asking about: none at a rate a FAST one was
    // already seen at (nothing there adds anything); then FOLLOW, then done.
    void settle() {
        while (i_ < modes_.size() &&
               std::find(fast_seen_.begin(), fast_seen_.end(),
                         size(modes_[i_].key) + "@" + std::to_string(modes_[i_].hz)) != fast_seen_.end())
            i_++;
        if (stage_ == Stage::Mode && i_ >= modes_.size())
            stage_ = follow_key_.empty() ? Stage::Done : Stage::Follow;
    }

    std::vector<CalMode> modes_;
    std::string follow_key_;
    Stage stage_ = Stage::Mode;
    size_t i_ = 0;
    std::vector<std::string> ok_, no_;
    std::vector<std::string> fast_seen_;   // "WxH@Hz" a FAST mode was seen at
    int sync_ = 0;
    int follow_fps_ = 0;
};

}  // namespace display
