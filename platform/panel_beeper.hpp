#pragma once
// A front panel's tones on its box's beeper (platform/box_beeper.hpp). Apart
// from pwm_beeper.hpp, which the HUD includes too: the panels' headers bring
// <linux/input-event-codes.h>, whose KEY_* macros the HUD's own names clash with.
#include "platform/box_beeper.hpp"
#include "platform/native_panel.hpp"

namespace platform {

// What each of the UI's tones plays. The pairing window's are the panel's
// follow_bind(), the same on every target (BoxBeeper::bind_cue).
inline PwmBeeper::Tone beeper_tone(PanelTone tone) {
    switch (tone) {
    case PanelTone::Click: return PwmBeeper::Tone::Click;
    case PanelTone::Failure: return PwmBeeper::Tone::Failure;
    case PanelTone::Warning: return PwmBeeper::Tone::LowBattery;
    case PanelTone::Critical: return PwmBeeper::Tone::CriticalBattery;
    case PanelTone::RecordStart: return PwmBeeper::Tone::RecordStart;
    case PanelTone::RecordStop: return PwmBeeper::Tone::RecordStop;
    }
    return PwmBeeper::Tone::Click;
}

}  // namespace platform
