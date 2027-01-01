#pragma once
// When the HUD's next frame starts and goes to the screen while no video
// flows (the idle screen, its menu): counted in the screen's own refreshes
// from the one its last frame landed on, so that each stays up equally long.
// With video its flips carry the HUD's frames and start them (OSD::on_flip).
// Header only, times in microseconds.
#include <algorithm>
#include <cstdint>

namespace hud {

struct RefreshPace {
    int every = 0;             // a frame every so many refreshes (0: not paced)
    uint64_t start_us = 0;     // its drawing starts
    uint64_t commit_us = 0;    // not handed to the screen before: it would go up a refresh early
    uint64_t shown_us = 0;     // the refresh it is for

    // The fewest refreshes a frame that stay at or under max_hz (a 59.94 or
    // 60.1 Hz screen counts as 60).
    static int refreshes(double period_us, double max_hz) {
        int n = 1;
        while (n < 16 && 1e6 / (n * period_us) > max_hz * 1.03) n++;
        return n;
    }

    // landed_us: the refresh the last frame went up on; now_us: now. A frame
    // that landed late, or a pause, moves the ones after it along whole
    // refreshes: never two close together to catch up.
    static RefreshPace next(uint64_t landed_us, double period_us, double max_hz, uint64_t now_us,
                            uint64_t room_us = kRoomUs) {
        RefreshPace p;
        if (!landed_us || period_us < 2000 || period_us > 100000) return p;
        p.every = refreshes(period_us, max_hz);
        const auto after = [&](double n) { return landed_us + (uint64_t)(n * period_us); };
        // Begun kRoomUs ahead where there is that much: the GPU's clock falls
        // with the load, and a frame takes longer. (Not all that there is: a
        // key pressed meanwhile is in it.)
        p.shown_us = after(p.every);
        p.start_us = std::max(landed_us, p.shown_us - std::min<uint64_t>(p.shown_us, room_us));
        p.commit_us = p.every > 1 ? after(p.every - 1) + kAfterUs : 0;
        // Too late for that one (nothing was drawn for a while): the refresh after next.
        if (now_us + (uint64_t)(period_us / 2) > p.shown_us) {
            const double n = (double)(now_us - landed_us) / period_us;
            p.shown_us = after((double)(uint64_t)n + 2);
            p.commit_us = after((double)(uint64_t)n + 1) + kAfterUs;
            p.start_us = now_us;
        }
        return p;
    }

    static constexpr uint64_t kRoomUs = 12500;
    static constexpr uint64_t kAllRoomUs = 100000;   // begun as the last one lands: a menu moving, drawn whole
    static constexpr uint64_t kAfterUs = 300;   // into the refresh before, clear of its start
};

// What of a frame has to be drawn again when only the floating logo has moved
// since the buffer it is drawn into was last used: everywhere the logo has
// been since. Pixels, y up.
struct Box {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    bool empty() const { return x1 <= x0 || y1 <= y0; }
    Box with(const Box& o) const {
        if (empty()) return o;
        if (o.empty()) return *this;
        return { std::min(x0, o.x0), std::min(y0, o.y0), std::max(x1, o.x1), std::max(y1, o.y1) };
    }
    Box inside(const Box& o) const {
        return { std::max(x0, o.x0), std::max(y0, o.y0), std::min(x1, o.x1), std::min(y1, o.y1) };
    }
    // To whole 16-pixel tiles, as the GPU draws them.
    Box tiles() const { return { x0 & ~15, y0 & ~15, (x1 + 15) & ~15, (y1 + 15) & ~15 }; }
};

class FloatArea {
public:
    // The frame about to be drawn: only_logo, nothing else on it has changed
    // since the frame before; age, how many frames ago its buffer was drawn (0:
    // not known); logo, where the logo is on it. The area to draw, or an empty
    // box: all of it.
    Box frame(bool only_logo, int age, const Box& logo) {
        // Frames since something else changed, this one included.
        since_ = !only_logo || logo.empty() ? 0 : since_ + 1;
        at_[n_++ % kKept] = logo;
        if (since_ == 0 || age < 1 || age > since_ || age >= kKept) return {};
        Box b;
        for (int i = 0; i <= age; i++) b = b.with(at_[(n_ - 1 - i) % kKept]);
        return b.tiles();
    }
    // Where the logo came to be drawn on that frame, if not there.
    void at(const Box& logo) { at_[(n_ - 1) % kKept] = logo; }

private:
    static constexpr int kKept = 8;
    Box at_[kKept];
    unsigned n_ = kKept;
    int since_ = -1;
};

}  // namespace hud
