#pragma once
// DISPLAY > Calibrate Screen on the AR9311s (app/ascent_main.cpp): the steps
// of display/calibration.hpp over the HDMI modes this firmware drives
// (display/ascent_mode.hpp). A mode change starts the display session again,
// so the run lives here, across sessions, with the Screen Mode to go back to.
// Each step's answer window starts with the session that shows it. What it
// found is the screen's profile (display/screen_profile.hpp): Screen Mode then
// offers every mode seen, the ones the EDID leaves out included, and hides the
// listed ones not seen. Screen Mode itself is left as it was. After a no, the
// mode it was in (back_to) is shown and asked about; not seen there, the
// screen is stuck: nothing kept, and that mode skipped from then on. So is a
// screen whose EDID ID goes or changes between steps.
// docs/screen-calibration.md.

#include <algorithm>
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
    bool stuck = false;            // the result: the screen stopped showing anything
    std::string stuck_after;       // ... after this mode (its words)
    bool stuck_skipped = false;    // ... and that mode is skipped from now on
    std::vector<std::string> skipped;   // the intro: modes an earlier run left the screen stuck at
    bool retry = false;                 // ... tried this time too
    bool menu_was_open = false;
    std::string reason;            // the intro: why it is offered ("New screen"; "" from the menu)
    uint64_t offer_until_us = 0;   // ... and gone by itself then (0: never)
    bool offered = false;          // offered by itself once this run
    bool found = false;            // the result: a run done and saved (Best Settings next)
    bool follow_on = false;        // FOLLOW's step: the screen's clock moving (after kFollowSettleMs)
    bool saved = false;            // the result: what it found kept

    bool in_follow() const { return phase == Phase::Run && run && run->stage() == CalibrationRun::Stage::Follow; }
    // FOLLOW's step watched long enough for an answer.
    bool follow_ready(uint64_t now) const {
        return now >= since_us && now - since_us >= uint64_t(CalibrationRun::kFollowSettleMs) * 1000;
    }

    // r: its steps; skip: the screen's profile's modes to skip (the intro
    // offers to try them too).
    void open(std::unique_ptr<CalibrationRun> r, const std::string& id, AscentMode now_in, uint64_t now,
              std::vector<std::string> skip = {}) {
        run = std::move(r);
        screen_id = id;
        back_to = now_in;
        retry = false;
        if (run) {
            run->set_skip(skip);
            skipped = run->skipping();
        }
        phase = Phase::Intro;
        since_us = now;
        reason.clear();
        offer_until_us = 0;
        found = false;
        stopped = false;
        stuck = false;
        stuck_after.clear();
        stuck_skipped = false;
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
    // The intro's RIGHT: the skipped modes tried too, or not.
    void toggle_retry() {
        if (phase != Phase::Intro || !run || skipped.empty()) return;
        retry = !retry;
        run->set_skip(retry ? std::vector<std::string>() : skipped);
        printf("calibrate: skipped modes %s\n", retry ? "tried too" : "skipped");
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
        const bool check = run->stage() == CalibrationRun::Stage::Check;
        run->answer(yes);
        if (check)
            printf("calibrate: back in %s - %s\n", was.c_str(), yes ? "the picture is back" : "still nothing");
        else
            printf("calibrate: %s %s\n", follow ? "Refresh Sync FOLLOW" : was.c_str(),
                   follow ? (yes ? "steady" : "blinked") : yes ? "shown" : "not shown");
        since_us = now;
        if (run->stage() == CalibrationRun::Stage::Stuck) {
            stuck_at(run->stuck_key(), run->skip_after_stuck(), mode, settings, now);
            return;
        }
        // A mode next, or FOLLOW's step in the mode it was in before.
        if (run->stage() != CalibrationRun::Stage::Done) {
            show(mode);
            return;
        }
        ScreenProfile p = ScreenProfile::load(settings, screen_id);
        run->apply(p);
        p.save(settings);
        // Refresh Sync AUTO after it, as on the VRX Pro: LEAD, whatever
        // FOLLOW's step said - that only puts FOLLOW in the menu.
        settings.set(setting::display_lock(screen_id), sync_verified::kAuto);
        settings.flush();
        saved = found = true;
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
    // A step's session read the screen's EDID ID as id_now. None: the screen
    // stopped answering in the step's mode - stuck there (but not skipped
    // from then on: one EDID read is less sure than a check). Another: a
    // different screen - stopped. Both: nothing saved. True if it ended.
    bool screen_now(const std::string& id_now, ModeTrial& mode, Settings& settings, uint64_t now) {
        if (phase != Phase::Run || !run || id_now == screen_id) return false;
        if (!id_now.empty()) {
            printf("calibrate: the screen is now %s, not %s - stopped, nothing saved\n", id_now.c_str(),
                   screen_id.c_str());
            finish(true, mode, now);
            return true;
        }
        printf("calibrate: the screen's EDID went in %s\n", run->showing().c_str());
        stuck_at(run->showing(), std::string(), mode, settings, now);
        return true;
    }

private:
    // The screen shows nothing since `after`: nothing kept but `skip` (""
    // none), not tried again on this screen; the mode back as it was.
    void stuck_at(const std::string& after, const std::string& skip, ModeTrial& mode, Settings& settings,
                  uint64_t now) {
        stuck = true;
        stuck_after = run ? run->label(after) : after;
        stuck_skipped = !skip.empty();
        if (!skip.empty()) {
            ScreenProfile p = ScreenProfile::load(settings, screen_id);
            if (std::find(p.skip.begin(), p.skip.end(), skip) == p.skip.end()) p.skip.push_back(skip);
            p.save(settings);
            settings.flush();
        }
        printf("calibrate: screen stuck after %s, nothing saved%s%s\n", after.c_str(),
               skip.empty() ? "" : "; skipped from now on: ", skip.c_str());
        finish(true, mode, now);
    }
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
