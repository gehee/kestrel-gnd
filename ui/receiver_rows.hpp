#pragma once
// The rows each receiver fills from its own parts, made the same way on
// every one: HUD > Trick Score and Trick Library, DVR > Source, Folder and
// Space Left. Plain values in (the receiver reads its tricks, its recorder
// and its card), controls out; what a change does stays with the receiver.
#include "ui/backend_state.hpp"

#include <cstdint>
#include <string>

namespace kestrel_ui {
// Trick Score: AUTO, ON, OFF (motion::Tricks::Mode's 1, 2, 0), applied as it
// is stepped; its help says the best flight so far (0: none yet).
void trick_controls(BackendState& b, int mode, int best);
// Source: FPV or SCREEN where the screen can be recorded, else a reading.
void dvr_source_control(BackendState& b, bool screen_source, bool screen);
// Folder, and the room left there (bytes; negative: unknown, not mounted).
void dvr_storage_controls(BackendState& b, const std::string& folder, int64_t free_bytes,
                          const std::string& why_not = "");
// Bytes as the card's room reads: "12 GB", "3.4 GB", "512 MB" (binary units, as df).
std::string storage_text(int64_t bytes);
}  // namespace kestrel_ui
