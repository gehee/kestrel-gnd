#pragma once
#include <atomic>
#include <string>

#include "base/settings.hpp"

// How pictures go from the radio to the screen (DISPLAY > Frame Mode, saved as
// "frame_mode"; FULL FRAME by default), in the menu from the lowest latency to
// the highest (kFrameModeOrder). Read by the source, the decoder and the renderer as they go,
// so a change applies at once. The /tmp switches still override it for tests:
// kestrel-stream-off, kestrel-early-off, kestrel-split-off.
enum FrameMode {
    kFrameSplit = 0,        // each slice decoded as it lands; the top half and the
                            // lower part go up on two planes as soon as each is decoded
    kFrameWhole = 1,        // each slice decoded as it lands; only whole pictures go up
    kFrameWholeDecode = 2,  // whole pictures to the decoder, whole pictures up
    kFrameEarly = 3,        // whole pictures, each put up before its bottom half is decoded, timed for
                            // the scan-out to get there after it is (display/chase.hpp). Two slices a
                            // picture (100 fps and up) and the screen in step; else as FULL FRAME
};
static const int kFrameModeCount = 4;
static const int kFrameModeOrder[kFrameModeCount] = {kFrameSplit, kFrameEarly, kFrameWhole, kFrameWholeDecode};
extern std::atomic<int> g_frame_mode;
// EARLY FRAME's head start, us: how much sooner than its last slice's coming a
// picture may count as ready; -1 off. Written by the renderer (/tmp/kestrel-chase.conf
// for tests, display/chase.hpp).
extern std::atomic<int> g_chase_head_us;
namespace base::setting {
inline constexpr Setting<int> frame_mode{"frame_mode", kFrameWhole};
}

// The camera's frame rate as the stream's headers give it, 0 until the first.
// Written by the source; the display follows it on Screen Mode Auto
// (DrmDevice::follow_camera).
extern std::atomic<int> g_camera_fps;
// ... and its lines (the picture's height), written before the rate.
extern std::atomic<int> g_camera_lines;
// 1 while the analog receiver's Display LOW DELAY wants the screen at the
// camera's rate (its rows race the scan-out only where the scan-out is no
// faster than they come: display/rows_race.hpp), 0 otherwise.
extern std::atomic<int> g_camera_rows_race;

static inline const char *frame_mode_label(int m) {
    switch (m) {
        case kFrameEarly: return "EARLY FRAME";
        case kFrameWhole: return "FULL FRAME";
        case kFrameWholeDecode: return "FULL DECODE";
        default: return "SPLIT";
    }
}
