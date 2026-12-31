#pragma once
// Whether the engine's lock is a picture. On an empty channel the line loop
// takes other transmitters' noise for one now and then, for a moment; taken at
// its word, each of these put the snow on the screen in place of the idle
// screen, and back again. So a lock has to last before it counts: a clear
// signal's a third of a second, a weak one's a second more than it was missing
// (a weak picture's lock comes and goes).
//
// A quad on another channel, close by, is the harder one: a trace of its video
// comes through, far too weak to see, and the decoder locks to it for seconds
// at a time - its lock says nothing against it. What does is the share of the
// lines whose sync pulse was found: 0.65 and more on the weakest picture one
// can make out, under 0.5 on such a trace (tools/test/picture_seen_test.cpp).
// A lock under that does not count towards the time above, and each time such
// a trace got through for a moment the next one has to last twice as long.
//
// None of that is asked of a picture that has shown itself (proven_: a second
// of it clear, or five of it weak). In flight it comes back at its first lock
// when lost less than half a minute ago, and after that by the time alone. A
// picture is never let go sooner for its pulses.
#include <algorithm>
#include <cstdint>

namespace analog {

class PictureSeen {
public:
    static constexpr uint64_t kGoneUs = 1500000;       // no lock this long: gone (base::kNoSignalIdleAfterUs)
    static constexpr uint64_t kRecentUs = 30000000;    // lost less than this ago: back at the first lock
    static constexpr double kClearDb = 12.0;           // an empty channel reads about 7
    static constexpr int64_t kClearUs = 300000, kWeakUs = 1000000, kWeakMaxUs = 4000000;
    static constexpr double kPulses = 0.55;            // (the decoder's own mark for a weak lock nothing bears out)
    static constexpr int64_t kProvenClearUs = 1000000, kProvenWeakUs = 5000000;

    // Each poll of the engine: true while its lock counts as a picture.
    // pulses: the share of the lines since the last poll whose sync pulse was
    // found, below 0 where the engine does not say (the lock is then enough).
    bool update(bool locked, double cn_db, double pulses, uint64_t now) {
        const int64_t dt = last_us_ ? (int64_t)std::min<uint64_t>(now - last_us_, 100000) : 0;
        last_us_ = now;
        // (over about half a second of lock: in a fast fade it jumps from poll to poll)
        if (locked && pulses >= 0) pulses_ = pulses_ < 0 ? pulses : pulses_ + (pulses - pulses_) * 0.1;
        const bool good = locked && (proven_ || pulses < 0 || pulses_ >= kPulses);
        const bool clear = good && cn_db >= kClearDb;
        weak_us_ = good ? weak_us_ + dt : std::max<int64_t>(0, weak_us_ - dt);
        clear_us_ = clear ? clear_us_ + dt : 0;
        if (there_) {
            if (clear_us_ >= kProvenClearUs || weak_us_ >= kProvenWeakUs) proven_ = true;
            if (locked) { lock_us_ = now; return true; }
            if (now - lock_us_ >= kGoneUs) {
                there_ = false;
                weak_us_ = clear_us_ = 0;
                pulses_ = -1;
                need_us_ = proven_ ? kWeakUs : std::min(2 * need_us_, kWeakMaxUs);
            }
            return false;
        }
        if (!locked) return false;
        if (clear_us_ >= kClearUs || weak_us_ >= need_us_) {
            there_ = true;
            lock_us_ = now;
            return true;
        }
        // Just lost: this lock counts as it is, but does not start the time
        // again (noise would hold it open for good).
        return proven_ && now - lock_us_ < kRecentUs;
    }
    // Another channel: the last picture was not this one's.
    void reset() { *this = PictureSeen(); }

private:
    bool there_ = false, proven_ = false;
    uint64_t last_us_ = 0, lock_us_ = 0;   // the last poll; the picture's last lock
    double pulses_ = -1;                   // the share of lines with a pulse, smoothed (below 0: none yet)
    int64_t need_us_ = kWeakUs;            // how long a weak lock has to last now
    int64_t weak_us_ = 0, clear_us_ = 0;   // how long it has been good, less the time it was not; clear, without a break
};

}  // namespace analog
