#include "bsp/bsp.hpp"
namespace bsp {
// Native fpvOS owns pinmux and power sequencing. Panel I2C/GPIO/PWM facts
// live in ascent_panel.hpp; these legacy IIO fields are intentionally empty.
// The Ascent VRX (Gnd485) and the SteadyDigital share this runtime. Both
// have fpvOS's ar9311_temp, the SoC's temperature as temp1_input. The
// Ascent VRX's supply is SAR ADC channel 1 through stock's fit, which fpvOS's
// ar9311_temp gives as in0_input; its beeper is the first PWM controller,
// channel 0, a 1 kHz tone at a fifth duty. The SteadyDigital has neither (its
// stock tree disables both PWM controllers and reads no supply): nothing is
// found there.
static const Board kAscent = {
    "ascent", {{"", 0, 1}, 0, 0, nullptr, 0}, {{"", 0, 1}, 0}, {{"", 0, 1}, 1, 0, 1},
    {"", "ar9311_temp", "temp1_input"}, {""}, "",
    {{"ar9311_temp", "in0_input", 0}, {"", "", 0}},
    {{"1000000.pwm", 0, 1000000, 20, 0}, {"", 0, 1}, 0, 0, {"", 0, 0, 0, 0}}};
const Board &ascent() {
    return kAscent;
}
} // namespace bsp
