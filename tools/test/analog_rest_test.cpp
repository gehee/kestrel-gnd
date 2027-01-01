// The decoder resting with no picture (third_party/analogascention/aa_rest.h),
// on made-up signals as in analog_trace_test.cpp: an empty channel and a trace
// from the next one take a fraction of the time, a transmitter switched on is
// there nearly as soon as with every frame decoded, and a picture lost in
// flight is looked for with all there is.
#include "analog/picture_seen.hpp"
#include "analog_signal.hpp"
extern "C" {
#include "third_party/analogascention/aa_rest.h"
#include "third_party/analogascention/aaf.h"
}
#include <cstdio>

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

struct Receiver {
    AnalogSignal signal;
    aaf_t* decoder;
    analog::PictureSeen seen;
    aa_rest_t rest;
    uint8_t buf[2][AnalogSignal::kFrame];
    int n = 0;
    uint64_t now = 5000000, lines = 0, found = 0;
    // of the last run
    int frames = 0, decoded = 0, pictures = 0, first_picture = -1, awake = -1;

    explicit Receiver(double off_mhz = 0) : signal(off_mhz) {
        rest = {};
        rest_wake(&rest);
        decoder = aaf_new([](void*, const uint8_t*, const uint8_t*, int, int, double, int, uint64_t) {}, nullptr);
        aaf_set_nosignal(decoder, 2);
    }
    ~Receiver() { aaf_free(decoder); }
    bool resting() const { return rest.on && !rest.eye; }
    // As aa_engine.c's reader: each frame decoded or left out, a look after each burst.
    void frame() {
        frames++;
        if (!rest_take(&rest)) { signal.skip(1); return; }
        uint8_t* f = buf[n++ & 1];
        signal.frame(f);
        if (aaf_frame(decoder, f, AnalogSignal::kFrame)) CHECK(!"a frame refused");
        decoded++;
        if (!rest_due(&rest)) return;
        aaf_stats_t s;
        aaf_stats(decoder, &s);
        rest_look(&rest, s.lines, s.hsyncs, s.cn_db, s.locked && s.vlock && s.lev_ok);
    }
    void run(double seconds) {
        frames = decoded = pictures = 0;
        first_picture = awake = -1;
        const int per = (int)(0.05 / AnalogSignal::kFrameS + 0.5), polls = (int)(seconds / 0.05 + 0.5);
        for (int i = 0; i < polls; i++) {
            for (int k = 0; k < per; k++) frame();
            aaf_stats_t s;
            aaf_stats(decoder, &s);
            const double pulses = s.lines > lines ? (double)(s.hsyncs - found) / (double)(s.lines - lines) : -1;
            lines = s.lines;
            found = s.hsyncs;
            now += 50000;
            const bool lock = s.locked && s.vlock && s.lev_ok && !resting();   // (eng_stats)
            if (!resting() && awake < 0) awake = i * 50;
            if (seen.update(lock, s.cn_db, pulses, now) && pictures++ == 0) first_picture = i * 50;
        }
    }
    double share() const { return (double)decoded / frames; }
};

static void looks(aa_rest_t* s, int n, double share, double cn) {
    for (int i = 0; i < n; i++) rest_look(s, s->lines + 600, s->found + (uint64_t)(600 * share), cn, share > 0.5);
}

int main() {
    {   // Nothing on the air.
        Receiver r;
        r.signal.on = false;
        r.run(2.9);
        CHECK(r.decoded == r.frames);
        r.run(0.3);
        CHECK(r.resting());
        r.run(11);
        std::printf("nothing on the air: %.0f %% of the frames decoded\n", 100 * r.share());
        CHECK(r.share() < 0.25 && r.pictures == 0);
    }
    {   // A trace of a quad on the next channel.
        Receiver r(-8);
        r.signal.cn_db = 2;
        r.run(4);
        r.run(11);
        std::printf("a trace off its place: %.0f %% decoded, a picture in %d polls\n", 100 * r.share(), r.pictures);
        CHECK(r.share() < 0.35 && r.pictures == 0);
    }
    // A transmitter switched on, at any moment between two bursts: strong, weak, as weak as can be made out.
    const struct { double cn; int awake_ms, picture_ms; } on[] = {{20, 350, 800}, {6, 350, 1500}, {1, 350, 1500}, {-1, 700, 2200}};
    for (const auto& t : on) {
        int late = 0, there = 0, none = 0;
        for (int at = 0; at < 4; at++) {
            Receiver r;
            r.signal.on = false;
            for (int i = 0; i < REST_SHORT; i++) looks(&r.rest, 1, 0, 7);
            CHECK(r.resting());
            for (int i = 0; i < 300 + at * 220; i++) r.frame();
            r.signal.on = true;
            r.signal.cn_db = t.cn;
            r.run(2.5);
            CHECK(r.awake >= 0);
            late = std::max(late, r.awake);
            if (r.first_picture < 0) none++; else there = std::max(there, r.first_picture);
        }
        std::printf("switched on at %.0f dB: every frame after %d ms at most, the picture after %d\n", t.cn, late, there);
        CHECK(late <= t.awake_ms && there <= t.picture_ms && none == 0);
    }
    {   // In flight: rests only long after the picture, and then as from nothing.
        aa_rest_t s = {};
        rest_wake(&s);
        looks(&s, 50, 0.9, 20);
        looks(&s, REST_LONG - 1, 0, 7);
        CHECK(!s.on && REST_LONG * REST_BURST * AnalogSignal::kFrameS * 1e6 > analog::PictureSeen::kRecentUs);
        looks(&s, 1, 0, 7);
        CHECK(s.on && s.left == REST_GAP);
        // A flicker of noise: awake, and back after the short time.
        looks(&s, 1, 0.5, 7);
        CHECK(!s.on && s.left == 0);
        looks(&s, REST_SHORT, 0, 7);
        CHECK(s.on);
        // A carrier without a picture's lines is a sign too.
        looks(&s, 1, 0, 12);
        CHECK(!s.on);
        // Another channel.
        looks(&s, REST_SHORT, 0, 7);
        CHECK(s.on);
        rest_wake(&s);
        CHECK(!s.on && rest_take(&s));
        // The gain's look: readings that follow each other, about every 10 s.
        looks(&s, REST_SHORT + REST_FULL - 1, 0, 7);
        CHECK(s.on && s.eye == REST_EYE);
    }
    if (fails) return 1;
    std::printf("analog_rest_test: ok\n");
    return 0;
}
