#pragma once
// A front panel's tones on its box's beeper (platform/pwm_beeper.hpp). Apart
// from pwm_beeper.hpp, which the HUD includes too: the panels' headers bring
// <linux/input-event-codes.h>, whose KEY_* macros the HUD's own names clash with.
#include "platform/native_panel.hpp"
#include "platform/pwm_beeper.hpp"

namespace platform {

// What each of the UI's tones plays. Notice is played as binding starts: the
// binding pattern, which quiet() ends.
inline PwmBeeper::Tone beeper_tone(PanelTone tone) {
    switch (tone) {
    case PanelTone::Click: return PwmBeeper::Tone::Click;
    case PanelTone::Notice: return PwmBeeper::Tone::Binding;
    case PanelTone::Success: return PwmBeeper::Tone::Success;
    case PanelTone::Failure: return PwmBeeper::Tone::Failure;
    case PanelTone::Warning: return PwmBeeper::Tone::LowBattery;
    case PanelTone::Critical: return PwmBeeper::Tone::CriticalBattery;
    }
    return PwmBeeper::Tone::Click;
}

}  // namespace platform
