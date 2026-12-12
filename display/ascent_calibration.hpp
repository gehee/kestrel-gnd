#pragma once
// DISPLAY > Calibrate Screen on the AR9311s (app/ascent_main.cpp): the steps
// of display/calibration.hpp over the HDMI modes this firmware drives
// (display/ascent_mode.hpp). A mode change starts the display session again,
// so the run lives here, across sessions, with the Screen Mode to go back to.
// Each step's answer window starts with the session that shows it. What it
// found is the screen's profile (display/screen_profile.hpp): Screen Mode then
// offers every mode seen, the ones the EDID leaves out included, and hides the
// listed ones not seen. Screen Mode itself is left as it was.
// docs/screen-calibration.md.

#include <cstdint>
#include <cstdio>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "display/ascent_mode.hpp"
#include "display/calibration.hpp"
#include "display/mode_trial.hpp"
#include "display/screen_profile.hpp"
#include "display/settings.hpp"
#include "display/sync_verified.hpp"

namespace display {

// A mode's Screen Mode key: "1280x720@100", with "!" after it where the
// screen's EDID does not list it (display/mode_key.h's standard timing).
inline std::string ascent_cal_key(AscentMode m, bool listed) { return m.name() + (listed ? "" : "!"); }
inline std::optional<AscentMode> ascent_mode_of_key(std::string key) {
    if (!key.empty() && key.back() == '!') key.pop_back();
    for (const AscentMode m : ascent_modes)
        if (m.name() == key) return m;
    return std::nullopt;
}
inline CalMode ascent_cal_mode(AscentMode m, bool listed) {
    return {ascent_cal_key(m, listed), m.label() + (listed ? ", listed" : ", standard"), m.hz, false};
}
// The order it tries them: the full size first, fastest first.
inline constexpr std::array<AscentMode, 6> ascent_cal_order{{
    {1080, 60}, {1080, 50}, {720, 120}, {720, 100}, {720, 60}, {720, 50}
}};

struct AscentCalibration {
    enum class Phase { Off, Intro, Run, Result };
    static constexpr uint64_t kIntroGuardUs = 1000000;   // an Enter held from the menu does not start it
    static constexpr uint64_t kResultUs = 60000000;

    Phase phase = Phase::Off;
    std::unique_ptr<CalibrationRun> run;
    std::string screen_id;
    AscentMode back_to;            // Screen Mode before it
    uint64_t since_us = 0;         // the intro, this step (its session's start) or the result, from
    bool stopped = false;
    bool menu_was_open = false;
    bool follow_on = false;        // FOLLOW's step: the screen's clock moving (after kFollowSettleMs)
    bool saved = false;            // the result: what it found kept

    bool in_follow() const { return phase == Phase::Run && run && run->stage() == CalibrationRun::Stage::Follow; }
    // FOLLOW's step watched long enough for an answer.
    bool follow_ready(uint64_t now) const {
        return now >= since_us && now - since_us >= uint64_t(CalibrationRun::kFollowSettleMs) * 1000;
    }

    void open(std::unique_ptr<CalibrationRun> r, const std::string& id, AscentMode now_in, uint64_t now) {
        run = std::move(r);
        screen_id = id;
        back_to = now_in;
        phase = Phase::Intro;
        since_us = now;
        stopped = false;
        saved = false;
        follow_on = false;
    }
    void close() {
        phase = Phase::Off;
        run.reset();
    }
    // The mode the screen should be in: the step's, else the one before.
    AscentMode showing() const {
        if (phase == Phase::Run && run && run->stage() == CalibrationRun::Stage::Mode)
            if (auto m = ascent_mode_of_key(run->showing())) return *m;
        return back_to;
    }
    // The intro's Enter: the first step.
    void start(ModeTrial& mode, uint64_t now) {
        phase = Phase::Run;
        since_us = now;
        show(mode);
    }
    // The answer at this step (no answer: no); then the next, or the end,
    // saved into the screen's profile. mode.restart where the mode changes.
    void answer(bool yes, ModeTrial& mode, Settings& settings, uint64_t now) {
        if (phase != Phase::Run || !run) return;
        const std::string was = run->showing();
        const bool follow = run->stage() == CalibrationRun::Stage::Follow;
        run->answer(yes);
        printf("calibrate: %s %s\n", follow ? "Refresh Sync FOLLOW" : was.c_str(),
               follow ? (yes ? "steady" : "blinked") : yes ? "shown" : "not shown");
        since_us = now;
        // A mode next, or FOLLOW's step in the mode it was in before.
        if (run->stage() != CalibrationRun::Stage::Done) {
            show(mode);
            return;
        }
        ScreenProfile p = ScreenProfile::load(settings, screen_id);
        run->apply(p);
        p.save(settings);
        // Refresh Sync AUTO after it, as on the VRX Pro: FOLLOW where it was
        // seen, else LEAD.
        settings.set(setting::display_lock(screen_id), sync_verified::kAuto);
        settings.flush();
        saved = true;
        printf("calibrate: done - shown [%s], not [%s]\n", ScreenProfile::join(run->seen()).c_str(),
               ScreenProfile::join(run->not_seen()).c_str());
        finish(false, mode, now);
    }
    // Stopped (an arrow, arming): nothing saved, the mode as it was.
    void stop(ModeTrial& mode, uint64_t now) {
        if (phase != Phase::Run) return;
        printf("calibrate: stopped, nothing saved\n");
        finish(true, mode, now);
    }

private:
    void show(ModeTrial& mode) {
        const AscentMode m = showing();
        if (m != mode.current) {
            mode.current = m;
            mode.restart = true;
        }
    }
    void finish(bool was_stopped, ModeTrial& mode, uint64_t now) {
        phase = Phase::Result;
        stopped = was_stopped;
        since_us = now;
        if (mode.current != back_to) {
            mode.current = back_to;
            mode.restart = true;
        }
    }
};

}  // namespace display
