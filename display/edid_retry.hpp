#pragma once
// A screen the VRX Pro set up with no EDID ID, and what to do about it from
// then on (DrmDevice::check_display_hotplug). Goggles answer no EDID read
// until they are up (an HDZero's HDMI input, with the receiver powered first
// or off the same lead). With their hot-plug line high all the while nothing
// says the EDID is there now, so it is asked for again. Decisions only: no
// DRM, no threads. The AR9311s have their own (display/screen_watch.hpp).
#include <cstdint>

namespace display {

// When to ask: 2, 5, 10 and 20 s after the screen was set up, then every 30 s
// for as long as it gives none: goggles switched on minutes later are found
// too. One EDID read a time.
class EdidRetry {
  public:
    explicit EdidRetry(uint64_t now_ms = 0) { restart(now_ms); }
    void restart(uint64_t now_ms) {
        tries_ = 0;
        next_ms_ = now_ms + kFirstMs[0];
    }
    // True when a read is due. A stretch it was not asked over (held in
    // flight) is not caught up on.
    bool due(uint64_t now_ms) {
        if (now_ms < next_ms_) return false;
        ++tries_;
        next_ms_ = now_ms + (tries_ < kFirst ? kFirstMs[tries_] - kFirstMs[tries_ - 1] : kEveryMs);
        return true;
    }
    int tries() const { return tries_; }

  private:
    static constexpr int kFirst = 4;
    static constexpr uint64_t kFirstMs[kFirst] = {2000, 5000, 10000, 20000};
    static constexpr uint64_t kEveryMs = 30000;
    uint64_t next_ms_ = 0;
    int tries_ = 0;
};

class LateEdid {
  public:
    enum class Do { Nothing, Ask, SetUp };
    // again: how many starts in a row a late EDID has brought about that found
    // none after all. An EDID that is there for every look and gone at every
    // start would have the receiver start again and again: no more than
    // kMostAgain, and the screen stays as it was set up.
    static constexpr int kMostAgain = 3;
    void restart(uint64_t now_ms, int again = 0) {
        retry_.restart(now_ms);
        again_ = again;
    }
    int again() const { return again_; }
    // On every look at a screen that has been there since the last one.
    // set_up_as: the ID it was set up by, "" for none; id: the one the kernel
    // holds now. held: armed, recording and so on (Display::hold_setup).
    // Ask: read the EDID again. SetUp: it is there at last, and the receiver
    // is to start again in that screen's own mode. A screen read at the start
    // gets neither, ever.
    Do poll(const char* set_up_as, const char* id, bool held, uint64_t now_ms) {
        if (*set_up_as || held) return Do::Nothing;
        if (*id) return again_ < kMostAgain ? Do::SetUp : Do::Nothing;
        return retry_.due(now_ms) ? Do::Ask : Do::Nothing;
    }
    int tries() const { return retry_.tries(); }

  private:
    EdidRetry retry_;
    int again_ = 0;
};

}  // namespace display
