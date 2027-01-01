#pragma once
// The pilot's button (Betaflight's USER1 mode), as it is polled: when it goes down, and then
// whether it was a short press or is being held. What a press does is the session's
// (Session::command, "user1 ...").
#include <cstdint>

namespace ar {

class UserButton {
public:
    static constexpr uint64_t kHoldUs = 2000000;
    enum Event { kNothing, kDown, kPress, kHold };   // a press: let go before kHoldUs; held: said once, at it
    // It is down now, and was seen to go down: a trigger's, held.
    bool held() const { return known_ && pressed_; }
    // known: it has been heard of lately. Heard of again, it is taken as it is then: no press.
    Event step(bool known, bool down, uint64_t now_us) {
        if (!known) { known_ = pressed_ = false; return kNothing; }
        if (!known_) {
            known_ = true;
            down_ = held_ = down;
            return kNothing;
        }
        const bool was = down_;
        down_ = down;
        pressed_ = down && (pressed_ || !was);
        if (down && !was) {
            since_ = now_us;
            held_ = false;
            return kDown;
        }
        if (down && !held_ && now_us - since_ >= kHoldUs) {
            held_ = true;
            return kHold;
        }
        return !down && was && !held_ ? kPress : kNothing;
    }

private:
    bool known_ = false, down_ = false, held_ = false, pressed_ = false;
    uint64_t since_ = 0;
};

}  // namespace ar
