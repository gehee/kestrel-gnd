#include "bsp/bsp.hpp"
namespace bsp {
// Native Linux owns the panel, backlight and ADC keypad (evdev).
// LED and RF wiring must not inherit Ascent VRX hardware paths.
// The backlight is the VR04 HD's PWM one (fpvOS p1-goggle, levels 0-10). The
// same runtime runs the VR04 HD Pro and the Nano VRX (fpvOS p1-gnd), which
// have none: the node is absent there, so DISPLAY > Brightness stays read-only.
// The SoC's temperature is fpvOS's ar9311_temp, as on the Ascent.
// Supply and beeper are the same on every P1 ground unit (fpvOS p1-gnd):
// SAR ADC channel 1 behind its 100k/5.1k divider, which the kernel gives as
// vin_hwmon (iio-hwmon numbers its voltage channels from 1); the beeper as
// stock sets it up (arlink_fpv hamingVrxGndInit: boardCommBuzzerInit(8,
// 260000, 10)) - the second PWM controller, channel 0, 260 us, half duty
// (no second harmonic in a recording of stock), the critical alarm a step
// higher.
static const Board kP1Goggle = {
    "p1goggle", {{"", 0, 1}, 0, 0, nullptr, 0}, {{"", 0, 1}, 0},
    {{"", 0, 1}, 1, 0, 1}, {"", "ar9311_temp", "temp1_input"}, {""}, "/sys/class/backlight/backlight",
    {{"vin_hwmon", "in1_input", 0}, {"", "", 0}},
    {{"1002000.pwm", 0, 260000, 50, 227272}, {"", 0, 1}, 0, 0, {"", 0, 0, 0, 0}}};
const Board &p1_goggle() { return kP1Goggle; }
} // namespace bsp
