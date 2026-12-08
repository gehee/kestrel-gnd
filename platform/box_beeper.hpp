#pragma once
// The box's beeper for this run of kestrel-gnd, the same on every target: the
// one PWM player (platform/pwm_beeper.hpp) on what the box's BSP names, who
// may take back a channel a dead run left exported, and what the pairing
// window plays. Each target's runtime only says when: the P1 and Ascent
// panels own one for ascent_main, the VRX Pro's front buttons' thread for
// main (app/input.cpp).
#include "bsp/bsp.hpp"
#include "platform/pwm_beeper.hpp"
#include <memory>
#include <string>

namespace platform {

class BoxBeeper {
  public:
    using Tone = PwmBeeper::Tone;

    // Where the run that drives the beeper holds its lock. Only that run
    // reclaims a channel found exported (a crash or a SIGKILL leaves it so);
    // any other leaves the beeper alone.
    static constexpr const char *kLock = "/run/kestrel-gnd-beeper.lock";

    // What the pairing window plays as the radio's bind state
    // (gnd::BindState) changes to `state`: the binding pattern while it runs,
    // success, failure; anything else (ended, or linked on its own) ends the
    // pattern.
    struct BindCue {
        bool quiet;   // end the binding pattern instead of playing `tone`
        Tone tone;
    };
    static BindCue bind_cue(int state);

    // lock and sysfs: a test's own. A box without a beeper takes no lock.
    explicit BoxBeeper(const bsp::Beeper &beeper, std::string lock = kLock, std::string sysfs = "/sys");
    ~BoxBeeper();
    BoxBeeper(const BoxBeeper &) = delete;
    BoxBeeper &operator=(const BoxBeeper &) = delete;

    // The box has a beeper and this run drives it.
    bool available() const;
    // This run holds the lock, so it is the one that reclaims.
    bool holds_lock() const { return lock_ >= 0; }
    // The controller the beeper is on ("" if none).
    const std::string &controller() const;

    void play(Tone tone);
    void quiet();
    // The pairing window's tone for the radio's bind state, played when the
    // state differs from the last one given (it starts idle).
    void follow_bind(int state);

  private:
    std::unique_ptr<PwmBeeper> beeper_;
    int lock_ = -1;
    int bind_ = 0;   // gnd::BIND_IDLE
};

}  // namespace platform
