// The fast decoder (third_party/analogascention/aaf.c) on made-up signals
// (analog_signal.hpp), its lock through analog/picture_seen.hpp as the receiver
// polls it, every 50 ms: an empty channel and the trace a quad on another
// channel leaves never bring the screen up, a weak picture does as soon as the
// lock's time is over, and in flight it is back with the decoder's first lock.
#include "analog/picture_seen.hpp"
#include "analog_signal.hpp"
extern "C" {
#include "third_party/analogascention/aaf.h"
}
#include <cstdio>

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

struct Screen {
    AnalogSignal signal;
    aaf_t* decoder;
    analog::PictureSeen seen;
    uint8_t buf[2][AnalogSignal::kFrame];   // (the decoder reads a frame's second half with the next one)
    int n = 0, polls = 0;
    uint64_t now = 5000000, lines = 0, found = 0;
    int locks = 0, pictures = 0;            // of the last run's polls
    int first_lock = -1, first_picture = -1;   // ... in ms from its start

    explicit Screen(double off_mhz = 0) : signal(off_mhz) {
        decoder = aaf_new([](void*, const uint8_t*, const uint8_t*, int, int, double, int, uint64_t) {}, nullptr);
        aaf_set_nosignal(decoder, 2);
    }
    ~Screen() { aaf_free(decoder); }
    void run(double seconds) {
        locks = pictures = 0;
        first_lock = first_picture = -1;
        const int per = (int)(0.05 / AnalogSignal::kFrameS + 0.5);
        polls = (int)(seconds / 0.05 + 0.5);
        for (int i = 0; i < polls; i++) {
            for (int k = 0; k < per; k++) {
                uint8_t* f = buf[n++ & 1];
                signal.frame(f);
                if (aaf_frame(decoder, f, AnalogSignal::kFrame)) { CHECK(!"a frame refused"); return; }
            }
            aaf_stats_t s;
            aaf_stats(decoder, &s);
            const double pulses = s.lines > lines ? (double)(s.hsyncs - found) / (double)(s.lines - lines) : -1;
            lines = s.lines;
            found = s.hsyncs;
            now += 50000;
            const bool lock = s.locked && s.vlock && s.lev_ok;   // (aa_fast_stats, picture_flag)
            const bool picture = seen.update(lock, s.cn_db, pulses, now);
            if (lock && locks++ == 0) first_lock = i * 50;
            if (picture && pictures++ == 0) first_picture = i * 50;
        }
    }
};

int main() {
    {   // Nothing on the air.
        Screen s;
        s.signal.on = false;
        s.run(5);
        CHECK(s.pictures == 0);
    }
    {   // A trace of a quad's video off its place: the decoder locks to it again and again.
        Screen s(-8);
        s.signal.cn_db = 2;
        s.run(15);
        std::printf("a trace off its place: locked in %d polls of %d, a picture in %d\n", s.locks, s.polls, s.pictures);
        CHECK(s.locks > 20 && s.pictures == 0);
    }
    {   // One at the channel itself, too weak to see: locked without a break.
        Screen s;
        s.signal.cn_db = -5;
        s.run(8);
        std::printf("a trace too weak to see: locked in %d polls of %d, a picture in %d\n", s.locks, s.polls, s.pictures);
        CHECK(s.locks > s.polls * 8 / 10 && s.pictures == 0);
    }
    {   // A weak picture, from nothing: a second after its lock.
        Screen s;
        s.signal.cn_db = 1;
        s.run(3);
        std::printf("a weak picture: locked after %d ms, there after %d\n", s.first_lock, s.first_picture);
        CHECK(s.first_lock >= 0 && s.first_picture >= 0 && s.first_picture <= s.first_lock + 1000);
        CHECK(s.pictures >= 35);
    }
    {   // In flight: clear, gone, and back so weak it would not have come up by itself.
        Screen s;
        s.run(2);
        CHECK(s.pictures >= 30);
        s.signal.on = false;
        s.run(4);
        s.signal.on = true;
        s.signal.cn_db = -3;
        s.run(3);
        std::printf("back in flight: locked after %d ms, there after %d\n", s.first_lock, s.first_picture);
        CHECK(s.first_lock >= 0 && s.first_picture == s.first_lock && s.pictures == s.locks);
        // The channel changed to one with that trace on it: no picture there.
        s.seen.reset();
        aaf_retune(s.decoder);
        s.signal.cn_db = -5;
        s.run(4);
        CHECK(s.locks > 20 && s.pictures == 0);
    }
    if (fails) return 1;
    std::printf("analog_trace_test: ok\n");
    return 0;
}
