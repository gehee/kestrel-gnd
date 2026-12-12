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

// Before it runs: what it does and the modes it will try. reason: why it is
// offered ("New screen"; "" from the menu). left_s >= 0: it closes by itself
// in that many seconds.
inline kestrel_ui::Prompt cal_intro(const display::CalibrationRun* run, const std::string& reason, int left_s) {
    kestrel_ui::Prompt p = cal_panel(reason.empty() ? "CALIBRATE SCREEN" : "CALIBRATE SCREEN  -  " + cal_upper(reason),
                                     {"Each mode below is tried in turn, with a beep.",
                                      "The screen can go black for a few seconds while it switches.",
                                      "Then: ENTER if the picture is stable, BACK if not, an arrow stops."},
                                     {{"ENTER", "Start"}, {"BACK", "Not now"}}, run);
    if (left_s >= 0) {
        p.countdown = sync_text("%d s", left_s);
        p.footer = "Then it closes by itself";
    } else {
        p.footer = "No answer counts as no";
    }
    return p;
}

// A mode on trial, left_s to answer.
inline kestrel_ui::Prompt cal_step(const display::CalibrationRun& run, int left_s) {
    kestrel_ui::Prompt p = cal_panel(sync_text("CALIBRATE SCREEN  -  TEST %zu OF %zu", run.index() + 1, run.count()),
                                     {"Is the picture stable?", "The screen can take a few seconds to show a new mode."},
                                     {{"ENTER", "Yes"}, {"BACK", "No"}, {"ARROW", "Stop"}}, &run);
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
                                     bool clock = false) {
    std::vector<std::string> lines;
    if (!on)
        lines = {"The screen's own mode first, steady, for it to lock on.",
                 clock ? "Then Refresh Sync FOLLOW starts moving its clock." : "Then Refresh Sync FOLLOW starts moving its frames."};
    else
        lines = {clock ? std::string("FOLLOW now moves the screen's clock, as it does for a camera.")
                 : sim_fps ? sync_text("Refresh Sync FOLLOW now times the screen to a %d fps video, made up.", sim_fps)
                           : std::string("Refresh Sync FOLLOW now times the screen to the camera."),
                 "Does the picture stay steady, with no blinking and no black frames?"};
    kestrel_ui::Prompt p = cal_panel("CALIBRATE SCREEN  -  REFRESH SYNC FOLLOW", std::move(lines), {}, &run);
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
                                   std::vector<std::string> then) {
    std::vector<std::string> lines = {sync_text("%zu of %zu modes shown.", seen, all)};
    for (std::string& l : then) lines.push_back(std::move(l));
    return cal_panel("SCREEN CALIBRATED", std::move(lines), {{"ENTER", "Close"}}, run);
}

// Stopped (an arrow, M): nothing saved.
inline kestrel_ui::Prompt cal_stopped(const display::CalibrationRun* run) {
    return cal_panel("CALIBRATION STOPPED", {"Nothing saved: the screen is back as it was."}, {{"ENTER", "Close"}}, run);
}

// Where it cannot run, why.
inline kestrel_ui::Prompt cal_not_possible(const std::string& why) {
    return cal_panel("CALIBRATE SCREEN", {"Not possible here.", why}, {{"ENTER", "Close"}});
}

}  // namespace screen
