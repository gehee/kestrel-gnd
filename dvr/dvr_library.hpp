#pragma once

#include <cstdint>
#include <string>
#include <vector>

// The DVR folder as the web gallery and the goggle's own gallery both see it.
namespace dvr_lib {

// A recording name that is safe to touch: a plain file name, nothing that
// could climb out of the DVR folder.
bool safe_name(const std::string& n);
bool ends_with(const std::string& s, const char* suffix);

void set_dir(const std::string& dir);                 // main(): the dvr_dir setting
std::string dir();                                    // it ("/media/dvr" until set)
// Whether dir is a mounted partition of its own, not a plain folder of the one above it: the
// recordings partition's folder is there without it (S35dvrpart makes it first), and writing
// into that would fill the root file system.
bool mounted(const std::string& dir);
std::string thumb_dir();                              // <dir>/.thumbs
std::string thumb_path(const std::string& name);      // <dir>/.thumbs/<name>.jpg
// A recording's companions, by every part that makes, reads or deletes them
// (the galleries, the Ascent's thumbnails and telemetry, the card's clean-up):
// its thumbnail in a given folder, and its telemetry sidecar beside the video.
inline std::string thumb_dir(const std::string& folder) { return folder + "/.thumbs"; }
inline std::string thumb_path(const std::string& folder, const std::string& name) {
    return thumb_dir(folder) + "/" + name + ".jpg";
}
inline std::string telemetry_path(const std::string& video) { return video + ".telemetry.jsonl"; }

// Length of an MP4 in seconds, or -1 (a recording still being written, or one
// that was cut short and has no readable length).
double mp4_duration(const std::string& path);

// Make a thumbnail of a recording in the background, if it has none yet. A
// no-op for one that is queued or being made.
void request_thumbnail(const std::string& name);

struct Recording {
    std::string name;
    uint64_t    size;
    int64_t     mtime;
};

// Delete a recording and its thumbnail, as the web gallery does: 0 when it is
// gone, else the errno (EINVAL: not a recording name, EBUSY: `active`, the one
// being written, ENOENT: not there, or what unlink said).
int delete_recording(const std::string& name, const std::string& active);

// The recordings (.mp4 and .h265), newest first.
std::vector<Recording> list_recordings();

// The "YYYYMMDD_HHMMSS" in a recording's name, or its mtime in that form.
std::string stamp_of(const Recording& r);

// Receivers with no clock: the time reads as 1970 (or 2017) after every boot,
// so the time in a name does not order recordings made on different days. A
// recording made while the clock reads before 2024 also gets a number that
// only grows, "_nNNNNNN" in its name, kept on the card in <dir>/.recording-number
// (and never below the highest one there), and those order by it.
bool clock_unset(int64_t unix_time);
int64_t number_of(const std::string& name);          // -1: none
int64_t next_number(const std::string& folder);      // the next, and keeps it
// Whether a was recorded before b: those without a date (made with no clock)
// first - the unnumbered by their time, then the numbered by number - then
// the dated by date. A total order (sorting needs one).
bool older(const Recording& a, const Recording& b);

} // namespace dvr_lib
