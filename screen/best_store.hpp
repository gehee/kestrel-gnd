#pragma once
// What Best Settings keeps, the same on every receiver: for each air unit (by
// its radio's MAC) the goal kept last, the pilot's preset, that preset's mode
// for each screen, and what was measured; and which air unit's settings are on.
#include <cstdio>
#include <string>

#include "base/settings.hpp"
#include "screen/best_settings.hpp"
#include "ui/settings.hpp"

namespace screen::best {

inline std::string unit_key(unsigned id) {
    char b[24];
    std::snprintf(b, sizeof(b), "best_%08X", id);
    return b;
}
inline MadeSetting<int> unit_goal_setting(unsigned id) { return {unit_key(id) + "_goal", kNoGoal}; }
inline MadeSetting<std::string> preset_setting(unsigned id) { return {unit_key(id) + "_preset", ""}; }
inline MadeSetting<std::string> preset_screen_setting(unsigned id, const std::string& screen) {
    return {unit_key(id) + "_screen_" + (screen.empty() ? "none" : screen), ""};
}
inline MadeSetting<std::string> measured_setting(unsigned id) { return {unit_key(id) + "_measured", ""}; }

inline int stored_goal(Settings& s, unsigned id) {
    const int g = id ? s.get(unit_goal_setting(id)) : int(kNoGoal);
    return g >= 0 && g < kChoices ? g : kNoGoal;
}
// For f.unit_id, the air unit linked now or last. screen: the screen's ID.
inline void stored_facts(Facts& f, Settings& s, const std::string& screen) {
    const unsigned unit = f.unit_id;
    f.unit_goal = stored_goal(s, unit);
    f.goal_saved = f.unit_goal != kNoGoal ? f.unit_goal : s.get(hud::setting::best_goal);
    f.preset = Preset::parse(s.get(preset_setting(unit)));
    if (f.preset) f.preset->screen = s.get(preset_screen_setting(unit, screen));
    f.measured = parse_results(s.get(measured_setting(unit)));
    f.unit_last = unsigned(s.get(hud::setting::best_unit));
    f.last_chose = stored_goal(s, f.unit_last) != kNoGoal;
}
// Not flushed: the caller has more to save.
inline void store_kept(Settings& s, unsigned unit, const std::string& screen, int goal, const Pick& p) {
    if (goal == kNoGoal) return;   // only the screen mode, with no air unit
    s.set(hud::setting::best_goal, goal);
    s.set(hud::setting::best_unit, int(unit));
    if (unit) s.set(unit_goal_setting(unit), goal);
    if (goal == kMine) {
        const Preset m = preset_of(p);
        s.set(preset_setting(unit), m.text());
        if (!m.screen.empty()) s.set(preset_screen_setting(unit, screen), m.screen);
    }
}
inline void store_measured(Settings& s, unsigned unit, const std::vector<Result>& v) { s.set(measured_setting(unit), results_text(v)); }
inline void store_unit(Settings& s, unsigned unit) { s.set(hud::setting::best_unit, int(unit)); }

}  // namespace screen::best
