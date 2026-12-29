#pragma once
// The UI simulator's Calibrate Screen steps (ui/sim_scenes.hpp's
// Scene::calibrate), the same for both engines.
#include "screen/calibration_panel.hpp"

namespace cal_scene {

inline kestrel_ui::Prompt prompt(int step, float sweep = -1) {
    if (!step) return {};
    display::CalibrationRun run({{"1920x1080@120", "1920x1080 @ 120 Hz, listed", 120, false},
                                 {"1920x1080@60", "1920x1080 @ 60 Hz, listed", 60, false},
                                 {"1920x1080@100!", "1920x1080 @ 100 Hz, standard", 100, false},
                                 {"1280x720@100!", "1280x720 @ 100 Hz, standard", 100, false}}, "1920x1080@120");
    run.answer(true);
    run.set_home("1920x1080@120", "1920x1080 @ 120 Hz, listed");
    if (step == 1) return screen::cal_step(run, 11, sweep < 0 ? 0.3f : sweep);
    if (step == 2) return screen::cal_check(run, 9, sweep < 0 ? 0.98f : sweep);
    while (run.stage() == display::CalibrationRun::Stage::Mode) run.answer(true);
    return screen::cal_follow(run, true, 100, true, 12, sweep < 0 ? 0.02f : sweep);
}

}  // namespace cal_scene
