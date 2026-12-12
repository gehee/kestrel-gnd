#pragma once
#include <atomic>
#include <cstdint>

// DISPLAY > Refresh Sync LEAD, between the display (which works out when the
// camera should capture: display/lead_lock.hpp) and the radio link (which
// tells the air unit, kestrel-air's KA_CMD_CAM_LOCK) - neither knows the other.

// What the display asks of the air unit's camera: its frames on a grid -
// a frame's length (us x 256) in the high 32 bits, the low 32 bits of a
// capture time on it (us, the air unit's clock) in the low. 0: no lock.
extern std::atomic<uint64_t> g_camera_lead;
// New with each g_camera_lead to be said - the same one again too (the air
// unit lets go after 30 s without a word).
extern std::atomic<uint32_t> g_camera_lead_seq;
// What the air unit linked now can do: the fastest its camera is held at in
// the mode it runs, fps x 1000 (its info's camlock=). 0: it takes no lock, or
// there is none.
extern std::atomic<uint32_t> g_camera_lead_mfps;
