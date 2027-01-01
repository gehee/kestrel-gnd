#pragma once
#include "platform/panel_logic.hpp"
#include "platform/pwm_beeper.hpp"
#include <memory>
#include <string>
#include <vector>

namespace platform {
// RecordStart and RecordStop: one beep when a recording starts, two when it ends.
enum class PanelTone { Click, Failure, Warning, Critical, RecordStart, RecordStop, Startup };
// Board-selected native controls. Generic evdev/control-socket input remains
// in the UI; a board without a validated hardware backend returns no events.
class NativePanel {
  public:
    virtual ~NativePanel() = default;
    virtual std::vector<PanelEvent> take() = 0;
    virtual void beep(PanelTone tone = PanelTone::Click) = 0;
    // The pairing window's tones for the radio's bind state (gnd::BindState),
    // as every target plays them (platform/box_beeper.hpp); a no-op where
    // there is no beeper.
    virtual void follow_bind(int /*state*/) {}
    // The box has a beeper and this run drives it (platform/pwm_beeper.hpp).
    virtual bool has_buzzer() const { return false; }
    virtual std::string sources() const = 0;
};
std::unique_ptr<NativePanel> make_native_panel();
} // namespace platform
