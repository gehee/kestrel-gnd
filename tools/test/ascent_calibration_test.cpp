// Host test of display/ascent_calibration.hpp: Calibrate Screen on the AR9311s
// - its keys, the steps across session restarts, a stop, what it saves.
#include <cstdio>
#include "display/ascent_calibration.hpp"

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

using namespace display;
using Phase = AscentCalibration::Phase;

int main() {
    CHECK(ascent_cal_key({720, 100}, true) == "1280x720@100");
    CHECK(ascent_cal_key({720, 100}, false) == "1280x720@100!");
    CHECK(key_unlisted(ascent_cal_key({720, 100}, false)) && !key_unlisted(ascent_cal_key({720, 100}, true)));
    CHECK(ascent_mode_of_key("1280x720@100!") == AscentMode(720, 100));
    CHECK(ascent_mode_of_key("1920x1080@60") == AscentMode(1080, 60));
    CHECK(!ascent_mode_of_key("1920x1080@120"));
    CHECK(ascent_cal_mode({720, 120}, false).label == "1280x720 @ 120 Hz, standard");

    // In 1080p60; tries 1080p60 (listed), 720p120 (not listed), 720p60.
    auto plan = [] {
        return std::make_unique<CalibrationRun>(std::vector<CalMode>{ascent_cal_mode({1080, 60}, true),
                                                                     ascent_cal_mode({720, 120}, false),
                                                                     ascent_cal_mode({720, 60}, true)},
                                                std::string());
    };
    {
        Settings s;
        ModeTrial mode({1080, 60});
        AscentCalibration cal;
        cal.open(plan(), "ABC1234", mode.current, 0);
        CHECK(cal.phase == Phase::Intro && cal.showing() == AscentMode(1080, 60));
        cal.start(mode, 10);
        CHECK(cal.phase == Phase::Run && !mode.restart);   // the first is the one it is in
        cal.answer(true, mode, s, 20);
        CHECK(mode.current == AscentMode(720, 120) && mode.restart && mode.confirmed == AscentMode(1080, 60));
        mode.restart = false;
        cal.answer(false, mode, s, 30);
        CHECK(mode.current == AscentMode(720, 60) && mode.restart);
        mode.restart = false;
        cal.answer(true, mode, s, 40);
        CHECK(cal.phase == Phase::Result && !cal.stopped);
        CHECK(mode.current == AscentMode(1080, 60) && mode.restart && !mode.pending);   // back as it was
        const ScreenProfile p = ScreenProfile::load(s, "ABC1234");
        CHECK(p.seen("1920x1080@60") && p.seen("1280x720@60") && p.said_no("1280x720@120!"));
        CHECK(p.usable("1920x1080@60") && !p.usable("1280x720@120!") && p.usable("1280x720@50"));
        cal.close();
        CHECK(cal.phase == Phase::Off);
    }
    {
        Settings s;
        ModeTrial mode({1080, 60});
        AscentCalibration cal;
        cal.open(plan(), "ABC1234", mode.current, 0);
        cal.start(mode, 0);
        cal.answer(true, mode, s, 1);
        mode.restart = false;
        cal.answer(true, mode, s, 2);   // 720p120 shown, not listed: seen
        mode.restart = false;
        cal.stop(mode, 3);
        CHECK(cal.phase == Phase::Result && cal.stopped && mode.current == AscentMode(1080, 60) && mode.restart);
        CHECK(!ScreenProfile::load(s, "ABC1234").calibrated());   // stopped: nothing saved
    }
    // With FOLLOW: after the modes, back in the mode it was in; its answer
    // kept with the profile, and Refresh Sync AUTO.
    for (const bool steady : {true, false}) {
        Settings s;
        s.set(display::setting::display_lock("ABC1234"), display::sync_verified::kOff);
        ModeTrial mode({1080, 60});
        AscentCalibration cal;
        cal.open(std::make_unique<CalibrationRun>(std::vector<CalMode>{ascent_cal_mode({1080, 60}, true),
                                                                       ascent_cal_mode({720, 120}, false)},
                                                  ascent_cal_key({1080, 60}, true)),
                 "ABC1234", mode.current, 0);
        cal.start(mode, 0);
        cal.answer(true, mode, s, 1);
        mode.restart = false;
        cal.answer(true, mode, s, 2);
        CHECK(cal.in_follow() && cal.phase == Phase::Run);
        CHECK(mode.current == AscentMode(1080, 60) && mode.restart);   // FOLLOW in the mode it was in
        CHECK(!cal.follow_ready(2 + 4999999) && cal.follow_ready(2 + 5000000));
        mode.restart = false;
        cal.answer(steady, mode, s, 3);
        CHECK(cal.phase == Phase::Result && cal.saved && !mode.restart);
        const ScreenProfile p = ScreenProfile::load(s, "ABC1234");
        CHECK(p.follow_ok() == steady && (p.sync & display::sync_verified::kFollowTried));
        CHECK(s.get(display::setting::display_lock("ABC1234")) == display::sync_verified::kAuto);
    }
    if (fails) return 1;
    std::printf("ascent calibration: ok\n");
    return 0;
}
