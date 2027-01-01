#pragma once
#include "system/flight_telemetry.hpp"
#include <cstdint>

namespace kestrel_ui {
// The pairing window holds the link off for as long as it is open (two
// minutes, or until bind is pressed again): a known air unit does not link
// meanwhile. The bind button works with the menu shut, so one press in
// flight took the picture away. A window is therefore not opened while the
// quad is armed - the flight controller's last word, kept kBindArmedHoldUs
// past it: a link lost in flight is when a press costs the most (the link
// cannot come back), and a quad that stays out of reach (crashed, its
// battery out) stops refusing the bind to another after that. A window that
// is open can always be closed.
constexpr uint64_t kBindArmedHoldUs = 30000000;
constexpr const char* kBindRefusal = "Disarm first";
inline bool bind_refused(const BfTelem& flight, uint64_t now_us, bool window_open) {
    if (window_open || flight.arm != 1 || !flight.stamp_us) return false;
    return now_us <= flight.stamp_us || now_us - flight.stamp_us < kBindArmedHoldUs;
}
// Whether the quad may be in the air for all that is known: its pictures are
// coming, and no flight controller has just said that it is disarmed. Many
// fly with none that says anything (no MSP wire, an analog quad): for what
// takes the picture away by itself, and can as well wait.
constexpr uint64_t kPicturesUs = 1500000, kDisarmedSaidUs = 5000000;
inline bool may_fly(const BfTelem& flight, uint64_t now_us, uint64_t last_picture_us) {
    const auto within = [&](uint64_t at, uint64_t us) { return at && (now_us <= at || now_us - at < us); };
    return within(last_picture_us, kPicturesUs) && !(flight.arm == 0 && within(flight.stamp_us, kDisarmedSaidUs));
}
}
