#pragma once
#include <algorithm>
#include <cstdint>

namespace kestrel_ui {
// The levels are the VRX Pro's: range_level is gnd::LinkRange::warning()
// (system/gnd/link_range.hpp: amber at 5-7 of twelve range blocks, red at 4 or
// fewer), and no frame for 400 ms on a link that was delivering them is red. A
// frame must have arrived on this connection before a stall counts. Worse at
// once; better only after `hold_us` of it - two seconds on the AR9311s, none
// on the VRX Pro (its screen edge fades out by itself).
class LinkWarning {
public:
    // settle_us: a new link warns of nothing until that long after its first
    // picture (or settle_us + 7 s after link-up without one): its first
    // pictures come in fits. Its MCS starts low and climbs, so the range
    // counts only once it has been fine (level 0) after that, or 15 s in -
    // amber/red for nothing at every battery change otherwise.
    explicit LinkWarning(uint64_t hold_us = 2000000, uint64_t settle_us = 0)
        : hold_us_(hold_us), settle_us_(settle_us) {}
    void update(uint64_t now, bool linked, int range_level, bool monitored, uint64_t frame, bool playback) {
        if (linked && !linked_) {
            connected_at_ = now; first_picture_at_ = 0; settled_ = settle_us_ == 0; range_settled_ = settled_;
        }
        linked_ = linked;
        int raw = 0;
        if (linked) {
            if (!first_picture_at_ && frame && frame >= connected_at_) first_picture_at_ = now;
            if (!settled_ && ((first_picture_at_ && now - first_picture_at_ >= settle_us_) ||
                              now - connected_at_ >= settle_us_ + 7000000)) settled_ = true;
            // range_level -1: no MCS reading yet - not "fine".
            if (settled_ && !range_settled_ && (range_level == 0 || now - connected_at_ >= 15000000))
                range_settled_ = true;
            raw = range_settled_ ? std::clamp(range_level, 0, 2) : 0;
            if (monitored && !playback && frame >= connected_at_ && frame && now >= frame && now - frame > 400000)
                raw = 2;
            if (!settled_) raw = 0;
        }
        if (raw >= level_) { level_ = raw; better_at_ = 0; }
        else {
            if (!better_at_) better_at_ = now;
            if (now >= better_at_ && now - better_at_ >= hold_us_) { level_ = raw; better_at_ = 0; }
        }
    }
    int level() const { return level_; }
private:
    uint64_t hold_us_, settle_us_;
    int level_ = 0;
    bool linked_ = false, settled_ = true, range_settled_ = true;
    uint64_t connected_at_ = 0, better_at_ = 0, first_picture_at_ = 0;
};
} // namespace kestrel_ui
