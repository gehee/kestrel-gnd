// Host test of display/calibration.hpp: Calibrate Screen's steps, what it
// skips, what it keeps and the Screen Mode it leaves.
#include <cstdio>
#include "display/calibration.hpp"

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

using display::CalibrationRun;
using display::CalMode;
using Stage = CalibrationRun::Stage;

int main() {
    const std::vector<CalMode> modes = {
        {"1920x1080@100!", "100 standard", 100, false},
        {"1920x1080@100F", "100 FAST", 100, true},
        {"1920x1080@100F90", "100 FAST from 90", 100, true},
        {"1920x1080@120", "120 listed", 120, false},
        {"1920x1080@60", "60 listed", 60, false},
    };
    // Every mode asked about in order; a FAST one seen at a rate skips the
    // rest at that rate; then FOLLOW, then done.
    {
        CalibrationRun r(modes, "1920x1080@120");
        CHECK(r.stage() == Stage::Mode && r.showing() == "1920x1080@100!" && r.answer_ms() == CalibrationRun::kAnswerMs);
        r.answer(false);
        CHECK(r.showing() == "1920x1080@100F");
        r.answer(true);                        // FAST seen at 100: @100F90 skipped
        CHECK(r.showing() == "1920x1080@120" && r.index() == 3);
        {
            // The panel's list: done, skipped, the one asked now, those to come, FOLLOW.
            using R = CalibrationRun::Result;
            const auto it = r.items();
            CHECK(it.size() == 6 && it[0].result == R::Fail && it[1].result == R::Pass && it[2].result == R::Skipped);
            CHECK(it[3].result == R::Now && it[3].label == "120 listed" && it[4].result == R::Waiting);
            CHECK(it[5].label == "120 listed, FOLLOW" && it[5].result == R::Waiting);
        }
        r.answer(true);
        r.answer(false);                       // 60 not seen
        CHECK(r.stage() == Stage::Follow && r.showing() == "1920x1080@120");
        CHECK(r.answer_ms() == CalibrationRun::kFollowSettleMs + CalibrationRun::kFollowMs);
        r.answer(true);
        CHECK(r.stage() == Stage::Done && r.showing().empty());
        r.set_follow_fps(100);
        CHECK(r.items()[5].label == "120 listed, FOLLOW 100 fps");
        CHECK(r.items()[4].result == CalibrationRun::Result::Fail && r.items()[5].result == CalibrationRun::Result::Pass);
        display::ScreenProfile p;
        p.id = "X";
        p.conv = {"1920x1080@120"};
        r.apply(p);
        CHECK(display::ScreenProfile::join(p.ok) == "1920x1080@100F,1920x1080@120");
        CHECK(display::ScreenProfile::join(p.no) == "1920x1080@100!,1920x1080@60");
        CHECK(p.conv.empty() && p.follow_ok() && p.native("1920x1080@120"));
        // Screen Mode: Auto with one seen at the camera's rate; else the fastest seen.
        CHECK(r.pick(100).empty() && r.pick(120).empty());
        CHECK(r.pick(60) == "1920x1080@120");
    }
    // No FOLLOW to try: done after the modes; FOLLOW blanked: tried, not ok.
    {
        CalibrationRun r({modes[3]}, "");
        r.answer(false);
        CHECK(r.stage() == Stage::Done && r.pick(100).empty());
        CalibrationRun f({}, "1920x1080@120");
        CHECK(f.stage() == Stage::Follow);
        f.answer(false);
        display::ScreenProfile p;
        f.apply(p);
        CHECK(!p.follow_ok() && (p.sync & display::sync_verified::kFollowTried));
        CalibrationRun none({}, "");
        CHECK(none.stage() == Stage::Done);
    }
    // FAST beats the standard timing at the same rate for a fixed pick.
    {
        CalibrationRun r({{"1920x1080@120!", "", 120, false}, {"1920x1080@100", "", 100, false}}, "");
        r.answer(true);
        r.answer(true);
        CHECK(r.pick(60) == "1920x1080@120!");
        CHECK(CalibrationRun::rate("1920x1080@100F120") == 100);
    }
    // 720p beside 1080p: a FAST one seen at 1080p skips nothing at 720p,
    // and the pick stays at the size it was started at.
    {
        CalibrationRun r({{"1920x1080@100F", "", 100, true}, {"1920x1080@100!", "", 100, false},
                          {"1280x720@100F", "", 100, true}, {"1280x720@120", "", 120, false}}, "");
        r.answer(true);                                   // 1080p100 FAST seen: 1080p100 standard skipped
        CHECK(r.mode().key == "1280x720@100F");           // ... but not 720p100
        r.answer(true);
        r.answer(true);
        CHECK(r.stage() == Stage::Done);
        CHECK(r.pick(100, "1920x1080").empty());          // Auto: 1080p100 seen
        CHECK(r.pick(60, "1920x1080") == "1920x1080@100F");   // never 720p120, the fastest
        CHECK(r.pick(60) == "1280x720@120");
        CHECK(CalibrationRun::size("1280x720@100F120") == "1280x720");
    }
    std::printf(fails ? "calibration_test: %d FAILED\n" : "calibration_test: all passed\n", fails);
    return fails != 0;
}
