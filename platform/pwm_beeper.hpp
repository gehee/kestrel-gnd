#pragma once
// A beeper on one PWM channel through sysfs, as each box's BSP describes it
// (bsp::Beeper): the P1 ground units', the Ascent VRX's and the VRX Pro's.
// One player for every target, its tones the same everywhere; each target's
// module says only which controller, channel, pitch and loudness.
#include "bsp/bsp.hpp"
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace platform {

class PwmBeeper {
  public:
    // The tones, as the P1 stock firmware plays them where it has one: a key
    // click 1x100 ms; binding 100 ms every 530 ms until quiet() (at most
    // 120); a bind success 1x1500 ms; failure 3x200 ms; the start-up claps
    // ("Let's Go", KESTREL_BEEP_STARTUP=stock for stock's single 1500 ms);
    // a low battery 1x200 ms, critical 3x200 ms a step higher.
    enum class Tone { Click, Binding, Success, Failure, Startup, LowBattery, CriticalBattery, RecordStart, RecordStop };

    // reclaim: this process alone drives the panel (it holds its lock), so a
    // channel found exported is a dead run's and is taken back. sysfs: where
    // /sys is (a test's own tree). Loudness is KESTREL_BEEP_DUTY (percent,
    // 1..50; 0 mutes) over the BSP's duty; KESTREL_BEEP_BATTERY=0 silences
    // the battery tones.
    PwmBeeper(const bsp::Beeper &beeper, bool reclaim, std::string sysfs = "/sys");
    ~PwmBeeper();
    PwmBeeper(const PwmBeeper &) = delete;
    PwmBeeper &operator=(const PwmBeeper &) = delete;

    // The box has a beeper and its channel is driven.
    bool available() const;
    // The controller this unit's beeper is on ("" if none).
    const std::string &controller() const { return controller_; }
    void play(Tone tone);
    // Ends the binding pattern; a success beep already sounding plays out.
    void quiet();
    // The PWM period of a note `semitones` from base_ns (a step's pitch).
    static unsigned step_period(unsigned base_ns, int semitones);

  private:
    // A step's pitch: semitones from the tone's own (the box's pitch, or the
    // critical alarm's), 0 for that pitch itself.
    struct Step { int on_ms, off_ms, semitones = 0; };
    bool start(const bsp::BeeperPwm &pwm, bool reclaim);
    bool off();
    bool set_period(unsigned period_ns, unsigned duty_pct);
    std::vector<Step> pattern(Tone tone) const;
    void run();
    void fail();

    std::string sysfs_, controller_, chip_, channel_path_;
    unsigned channel_ = 0, period_ns_ = 0, alert_period_ns_ = 0, duty_pct_ = 0, current_period_ns_ = 0, current_duty_ = 0;
    bool owned_ = false, ready_ = false, stop_ = false, cancel_ = false;
    bool startup_stock_ = false, battery_enabled_ = true;
    std::optional<Tone> tone_, playing_;
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::thread thread_;
};

}  // namespace platform
