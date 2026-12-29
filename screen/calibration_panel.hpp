#pragma once
// DISPLAY > Calibrate Screen's panel in the middle of the screen, the same on
// every receiver: its intro, each step and FOLLOW's, the result, and the list
// of modes with how each went, kept one size from the intro to the result.
// The VRX Pro's HUD (hud/osd_calibrate.cpp, hud/osd_prompt.cpp) and the
// AR9311s' (app/ascent_main.cpp) both show it; the run itself is
// display/calibration.hpp.
#include <string>
#include <vector>

#include "display/calibration.hpp"
#include "screen/refresh_sync_menu.hpp"   // sync_text
#include "ui/prompt.hpp"

namespace screen {

constexpr int kCalPanelLines = 3;

// The steps on the panel: each mode and FOLLOW, and how it went.
inline std::vector<kestrel_ui::PromptItem> cal_items(const display::CalibrationRun& run) {
    using R = display::CalibrationRun::Result;
    using T = kestrel_ui::PromptItem;
    std::vector<T> v;
    for (const auto& it : run.items())
        switch (it.result) {
        case R::Now: v.push_back({it.label, "TESTING", T::Now}); break;
        case R::Pass: v.push_back({it.label, "PASS", T::Good}); break;
        case R::Fail: v.push_back({it.label, "FAIL", T::Bad}); break;
        case R::Skipped: v.push_back({it.label, "SKIPPED", T::Quiet}); break;
        default: v.push_back({it.label, "", T::Waiting}); break;
        }
    return v;
}

inline kestrel_ui::Prompt cal_panel(std::string title, std::vector<std::string> lines,
                                    std::vector<kestrel_ui::PromptKey> keys, const display::CalibrationRun* run = nullptr) {
    kestrel_ui::Prompt p;
    p.title = std::move(title);
    p.lines = std::move(lines);
    p.keys = std::move(keys);
    p.min_lines = kCalPanelLines;
    if (run) p.items = cal_items(*run);
    return p;
}

inline std::string cal_upper(std::string s) {
    for (char& c : s) c = (char)toupper((unsigned char)c);
    return s;
}

// "1280x720 @ 120 Hz, 1280x720 @ 100 Hz": the modes' words, without how
// each is made.
inline std::string cal_modes_text(const display::CalibrationRun& run, const std::vector<std::string>& keys) {
    std::string s;
    for (const std::string& k : keys) {
        std::string l = run.label(k);
        const size_t comma = l.find(',');
        if (comma != std::string::npos) l.resize(comma);
        s += (s.empty() ? "" : ", ") + l;
    }
    return s;
}

// Before it runs: what it does and the modes it will try. reason: why it is
// offered ("New screen"; "" from the menu). left_s >= 0: it closes by itself
// in that many seconds. skipped: modes an earlier run left this screen
// stuck at, and retry whether they are tried this time (RIGHT turns it).
inline kestrel_ui::Prompt cal_intro(const display::CalibrationRun* run, const std::string& reason, int left_s,
                                    const std::vector<std::string>& skipped = {}, bool retry = false) {
    kestrel_ui::Prompt p = cal_panel(reason.empty() ? "CALIBRATE SCREEN" : "CALIBRATE SCREEN  -  " + cal_upper(reason),
                                     {"Each mode below is tried in turn, with a beep.",
                                      "The screen can go black for a few seconds while it switches.",
                                      "Then: ENTER if the bar keeps moving, BACK if not, an arrow stops."},
                                     {{"ENTER", "Start"}, {"BACK", "Not now"}}, run);
    if (run && !skipped.empty()) {
        const std::string modes = cal_modes_text(*run, skipped);
        p.lines.push_back(retry ? "Tried again this time: " + modes + "."
                                : "Skipped: " + modes + " - it left this screen stuck before.");
        p.keys.push_back({"RIGHT", retry ? "Skip them" : "Try them too"});
    }
    if (left_s >= 0) {
        p.countdown = sync_text("%d s", left_s);
        p.footer = "Then it closes by itself";
    } else {
        p.footer = "No answer counts as no";
    }
    return p;
}

// A mode on trial, left_s to answer. sweep: the moving bar (Prompt::sweep), as
// in the steps below.
inline kestrel_ui::Prompt cal_step(const display::CalibrationRun& run, int left_s, float sweep) {
    kestrel_ui::Prompt p = cal_panel(sync_text("CALIBRATE SCREEN  -  TEST %zu OF %zu", run.index() + 1, run.count()),
                                     {"Does the bar keep moving, with no black or blinking?",
                                      "Small stutters are fine. A new mode can take a few seconds to show."},
                                     {{"ENTER", "Yes"}, {"BACK", "No"}, {"ARROW", "Stop"}}, &run);
    p.sweep = sweep;
    p.countdown = sync_text("%d s", left_s);
    p.footer = "No answer counts as no";
    return p;
}

// After a no: back in the mode it was in before, which it showed - is the
// picture back? left_s to answer.
inline kestrel_ui::Prompt cal_check(const display::CalibrationRun& run, int left_s, float sweep) {
    kestrel_ui::Prompt p = cal_panel("CALIBRATE SCREEN  -  BACK TO " + cal_upper(run.home_label()),
                                     {"Is the picture back, and the bar moving?",
                                      "If not, the screen is stuck in the last mode: the run stops."},
                                     {{"ENTER", "Yes"}, {"BACK", "No"}, {"ARROW", "Stop"}}, &run);
    p.sweep = sweep;
    p.countdown = sync_text("%d s", left_s);
    p.footer = "No answer counts as no";
    return p;
}

// Refresh Sync FOLLOW on trial: first the screen's own mode held (on false),
// then FOLLOW moving it. What moves: the VRX Pro its frames - to the camera,
// or made-up pictures at sim_fps (0: the camera's); clock (the AR9311s) the
// screen's pixel clock, as FOLLOW does. ready: watched long enough to be
// answered.
inline kestrel_ui::Prompt cal_follow(const display::CalibrationRun& run, bool on, int sim_fps, bool ready, int left_s,
                                     float sweep, bool clock = false) {
    std::vector<std::string> lines;
    if (!on)
        lines = {"The screen's own mode first, steady, for it to lock on.",
                 clock ? "Then Refresh Sync FOLLOW starts moving its clock." : "Then Refresh Sync FOLLOW starts moving its frames."};
    else
        lines = {clock ? std::string("FOLLOW now moves the screen's clock, as it does for a camera.")
                 : sim_fps ? sync_text("Refresh Sync FOLLOW now times the screen to a %d fps video, made up.", sim_fps)
                           : std::string("Refresh Sync FOLLOW now times the screen to the camera."),
                 "Does the bar keep moving, with no blinking and no black frames?"};
    kestrel_ui::Prompt p = cal_panel("CALIBRATE SCREEN  -  REFRESH SYNC FOLLOW", std::move(lines), {}, &run);
    p.sweep = sweep;
    if (!on || !ready) {
        p.keys = {{"ARROW", "Stop"}};
        p.countdown = "Preparing...";
    } else {
        p.keys = {{"ENTER", "Steady"}, {"BACK", "Blinked"}, {"ARROW", "Stop"}};
        p.countdown = sync_text("%d s", left_s);
        p.footer = "No answer counts as blinked";
    }
    return p;
}

// Done and saved: how many modes were shown, and what the screen is set to.
inline kestrel_ui::Prompt cal_done(const display::CalibrationRun* run, size_t seen, size_t all,
                                   std::vector<std::string> then, bool best = false) {
    std::vector<std::string> lines = {sync_text("%zu of %zu modes shown.", seen, all)};
    for (std::string& l : then) lines.push_back(std::move(l));
    return cal_panel("SCREEN CALIBRATED", std::move(lines),
                     best ? std::vector<kestrel_ui::PromptKey>{{"ENTER", "Best Settings"}, {"BACK", "Close"}}
                          : std::vector<kestrel_ui::PromptKey>{{"ENTER", "Close"}}, run);
}

// Stopped (an arrow, M): nothing saved.
inline kestrel_ui::Prompt cal_stopped(const display::CalibrationRun* run) {
    return cal_panel("CALIBRATION STOPPED", {"Nothing saved: the screen is back as it was."}, {{"ENTER", "Close"}}, run);
}

// The screen stopped showing anything after `after` (its words), even back in
// the mode it was in: nothing saved. skipped: that mode is not tried again.
inline kestrel_ui::Prompt cal_stuck(const display::CalibrationRun* run, const std::string& after, bool skipped) {
    std::vector<std::string> lines = {"The screen stopped showing a picture after " + after + ".",
                                      "Turn the screen off and on (or unplug it), then calibrate again."};
    lines.push_back(skipped ? "Nothing saved. That mode is skipped from now on." : "Nothing saved.");
    return cal_panel("SCREEN STUCK", std::move(lines), {{"ENTER", "Close"}}, run);
}

// Where it cannot run, why.
inline kestrel_ui::Prompt cal_not_possible(const std::string& why) {
    return cal_panel("CALIBRATE SCREEN", {"Not possible here.", why}, {{"ENTER", "Close"}});
}

}  // namespace screen
