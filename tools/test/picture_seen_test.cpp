// analog/picture_seen.hpp: which of the engine's locks count as a picture. The
// shares of sync pulses are those the fast decoder gave on made-up signals
// (analog_trace_test.cpp): 0.2 to 0.5 on a trace, 0.67 at 0 dB, 0.92 at 3 dB.
#include "analog/picture_seen.hpp"
#include "ui/video_reveal.hpp"
#include <cstdio>

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

struct Run {
    analog::PictureSeen seen;
    uint64_t now = 5000000;
    // ms of polls, 50 ms apart; how many of them counted as a picture.
    int polls(int ms, bool locked, double cn, double pulses = -1) {
        int n = 0;
        for (int t = 0; t < ms; t += 50) { now += 50000; n += seen.update(locked, cn, pulses, now); }
        return n;
    }
};

int main() {
    {   // An empty channel: short locks on noise, every few seconds, for minutes.
        Run r;
        int n = 0;
        for (int i = 0; i < 60; i++) n += r.polls(3000, false, 7) + r.polls(200 + i % 5 * 150, true, 7.5);
        CHECK(n == 0);
        // Noise that reads strong, shorter than a clear picture's third of a second
        for (int i = 0; i < 60; i++) n += r.polls(3000, false, 7) + r.polls(250, true, 20);
        CHECK(n == 0);
    }
    {   // A clear picture comes up in a third of a second, a weak one in one.
        Run r;
        r.polls(5000, false, 7);
        CHECK(r.polls(1000, true, 25) >= 14);
        Run w;
        w.polls(5000, false, 7);
        CHECK(w.polls(1000, true, 9) <= 1);
        CHECK(w.polls(1000, true, 9) == 20);
        Run f;                                  // its lock coming and going
        f.polls(5000, false, 7);
        for (int i = 0; i < 10; i++) { f.polls(300, true, 9); f.polls(100, false, 8); }
        CHECK(f.polls(300, true, 9) == 6);
    }
    {   // In flight: dropouts pass the engine's lock on as it is, and a picture
        // lost for longer is back at its first lock.
        Run r;
        r.polls(5000, true, 25);
        r.polls(1000, false, 7);
        CHECK(r.polls(50, true, 8) == 1);
        r.polls(20000, false, 7);
        CHECK(r.polls(50, true, 8) == 1);
        // Those locks do not hold the half minute open: noise after a landing
        // stops counting.
        int late = 0;
        for (int i = 0; i < 40; i++) { const int n = r.polls(3000, false, 7) + r.polls(200, true, 7.5); if (i >= 5) late += n; }
        CHECK(late == 0);
    }
    {   // A strong quad on another channel: its trace locks for seconds at a time.
        Run r;
        int n = 0;
        for (int i = 0; i < 60; i++) n += r.polls(2000, true, 7.1, 0.25 + i % 6 * 0.05) + r.polls(1700, false, 7);
        n += r.polls(60000, true, 7.1, 0.45);
        CHECK(n == 0);
        // It gets through for a moment now and then: each asks for longer, and
        // none leaves half a minute in which any lock will do.
        CHECK(r.polls(1500, true, 7.5, 0.8) > 0);
        r.polls(2000, false, 7);
        CHECK(r.polls(500, true, 7.1, 0.4) == 0);
        r.polls(3000, false, 7);
        CHECK(r.polls(1500, true, 7.5, 0.8) == 0);
        r.polls(3000, false, 7);
        // The quad's own channel's picture is there as ever.
        CHECK(r.polls(1000, true, 25, 1.0) >= 14);
    }
    {   // A weak picture with its pulses: as soon as by the lock alone, also
        // where a fast fade throws the share about.
        Run w;
        w.polls(5000, false, 7);
        CHECK(w.polls(1000, true, 7.2, 0.67) <= 1);
        CHECK(w.polls(1000, true, 7.2, 0.67) == 20);
        Run f;
        f.polls(5000, false, 7);
        for (int i = 0; i < 10; i++) { f.polls(50, true, 7.2, 0.8); f.polls(50, true, 7.2, 0.45); }
        CHECK(f.polls(1000, true, 7.2, 0.67) >= 19);
    }
    {   // In flight the pulses are not asked for: held through any lock, let go
        // 1.5 s after the last, back at the first, and after half a minute by
        // the time alone.
        Run r;
        r.polls(3000, true, 25, 1.0);
        CHECK(r.polls(20000, true, 7, 0.2) == 400);
        int n = 0;
        for (int i = 0; i < 20; i++) { r.polls(1400, false, 7); n += r.polls(50, true, 7, 0.2); }
        CHECK(n == 20);
        r.polls(20000, false, 7);
        CHECK(r.polls(50, true, 7, 0.2) == 1);
        r.polls(60000, false, 7);
        CHECK(r.polls(1000, true, 7, 0.2) <= 1);
        CHECK(r.polls(1000, true, 7, 0.2) == 20);
        // Weak from the start: the same once it held for five seconds.
        Run w;
        w.polls(7000, true, 7.2, 0.67);
        w.polls(5000, false, 7);
        CHECK(w.polls(50, true, 7, 0.2) == 1);
        // Another channel: all of it asked for again.
        w.seen.reset();
        CHECK(w.polls(10000, true, 7, 0.3) == 0);
    }
    {   // DISPLAY > No Signal SNOW: the first field of snow brings the screen in
        // from the idle screen, and nothing takes it back there.
        kestrel_ui::VideoReveal v;
        CHECK(v.picture(5000000, true, 0, 0, true) == kestrel_ui::VideoReveal::Edge::Started);
        CHECK(!v.tick(5500000, false) && v.state() == kestrel_ui::VideoReveal::State::Live);
        CHECK(!v.tick(60000000, false) && v.state() == kestrel_ui::VideoReveal::State::Live);
    }
    {   // Another channel starts from nothing.
        Run r;
        r.polls(5000, true, 25);
        r.seen.reset();
        CHECK(r.polls(200, true, 7.5) == 0);
    }
    if (fails) return 1;
    std::printf("picture_seen_test: ok\n");
    return 0;
}
