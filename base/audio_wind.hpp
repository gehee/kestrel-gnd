#pragma once
#include <atomic>

// DVR > Wind Filter, between the menu (which holds the choice) and the radio
// link (which tells the air unit, with each request for its sound:
// kestrel-air's KA_CMD_AUDIO, bit 1) - neither knows the other. The filter
// itself is the air unit's, before its sound is encoded (kestrel-air's
// audio/wind.h): a high-pass whose cutoff follows the wind.
inline std::atomic<bool> g_audio_wind{false};
