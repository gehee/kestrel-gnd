#pragma once
// The analog receiver's settings (see Setting, base/settings.hpp): RADIO's
// rows while the receiver is ANALOG, and RADIO > Receiver itself, which the
// box starts in.
#include "base/settings.hpp"

namespace analog::setting {

inline constexpr Setting<bool> analog_receiver{"analog_receiver", false}; // RADIO > Receiver: false HD, true ANALOG
inline constexpr Setting<int> analog_freq_mhz{"analog_freq_mhz", 5740};    // the channel, MHz (F1)
inline constexpr Setting<int> analog_antenna{"analog_antenna", 0};         // 0 auto, 1 A, 2 B
inline constexpr Setting<int> analog_standard{"analog_standard", 0};       // 0 auto, 1 NTSC, 2 PAL
inline constexpr Setting<int> analog_sharpness{"analog_sharpness", 2};     // 0 soft .. 3 crisp
inline constexpr Setting<int> analog_noise_reduction{"analog_noise_reduction", 1};
inline constexpr Setting<int> analog_colour{"analog_colour", 1};

}  // namespace analog::setting
