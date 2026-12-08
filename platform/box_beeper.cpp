#include "platform/box_beeper.hpp"
#include "system/gnd/radio.hpp"
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

namespace platform {

BoxBeeper::BindCue BoxBeeper::bind_cue(int state) {
    switch (state) {
    case gnd::BIND_RUNNING: return {false, Tone::Binding};
    case gnd::BIND_OK: return {false, Tone::Success};
    case gnd::BIND_FAILED: return {false, Tone::Failure};
    default: return {true, Tone::Binding};
    }
}

BoxBeeper::BoxBeeper(const bsp::Beeper &beeper, std::string lock, std::string sysfs) {
    if (!beeper.pwm.controller || !*beeper.pwm.controller) return;   // no beeper on this box
    lock_ = open(lock.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (lock_ >= 0 && flock(lock_, LOCK_EX | LOCK_NB) != 0) {
        close(lock_);
        lock_ = -1;
    }
    beeper_ = std::make_unique<PwmBeeper>(beeper, lock_ >= 0, std::move(sysfs));
}

BoxBeeper::~BoxBeeper() {
    beeper_.reset();   // unexported before the lock goes
    if (lock_ >= 0) close(lock_);
}

bool BoxBeeper::available() const { return beeper_ && beeper_->available(); }

const std::string &BoxBeeper::controller() const {
    static const std::string none;
    return beeper_ ? beeper_->controller() : none;
}

void BoxBeeper::play(Tone tone) {
    if (beeper_) beeper_->play(tone);
}

void BoxBeeper::quiet() {
    if (beeper_) beeper_->quiet();
}

void BoxBeeper::follow_bind(int state) {
    if (state == bind_) return;
    bind_ = state;
    const BindCue cue = bind_cue(state);
    if (cue.quiet) quiet();
    else play(cue.tone);
}

}  // namespace platform
