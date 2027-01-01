// What the AR9311's receiver leaves out for the CPU's sake, on made-up signals:
// every second field while the menu is open (third_party/analogascention/
// aa_late.h's least), the picture locked all along, and the noise filter on a
// picture without noise (aaf_nr_idle).
#include "analog_signal.hpp"
extern "C" {
#include "third_party/analogascention/aa_late.h"
#include "third_party/analogascention/aaf.h"
}
#include <cstdio>

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

struct Receiver {
    AnalogSignal signal;
    aaf_t* decoder;
    aa_late_t late;
    uint8_t buf[2][AnalogSignal::kFrame];
    int n = 0;
    // of the last run
    int frames = 0, decoded = 0, unlocked = 0, fields = 0, stale = 0, rows = 0, idle = 0;

    Receiver() {
        late_init(&late);
        decoder = aaf_new([](void* u, const uint8_t*, const uint8_t*, int, int, double, int, uint64_t) {
            auto* r = (Receiver*)u;
            (aaf_field_holes(r->decoder) >= AAF_STALE_PCT ? r->stale : r->fields)++;
        }, this);
        aaf_set_line_cb(decoder, [](void* u, int, const uint8_t*, const uint8_t*, int) {
            auto* r = (Receiver*)u;
            r->rows++;
            r->idle += aaf_nr_idle(r->decoder);
        });
        aaf_set_nosignal(decoder, 2);
        CHECK(aaf_set_split(decoder, 8, -2, nullptr) == 0);   // (its two stages, in turn)
    }
    ~Receiver() { aaf_free(decoder); }
    // As aa_engine.c's reader.
    void run(double seconds, int least) {
        frames = decoded = unlocked = fields = stale = rows = idle = 0;
        for (int i = (int)(seconds / AnalogSignal::kFrameS); i > 0; i--) {
            frames++;
            late.least = least;
            if (!late_take(&late, 0, 0, 0)) { signal.skip(1); continue; }
            uint8_t* f = buf[n++ & 1];
            signal.frame(f);
            if (aaf_frame(decoder, f, AnalogSignal::kFrame)) CHECK(!"a frame refused");
            decoded++;
            const int st = aaf_picture_now(decoder);
            unlocked += st != 2;
            late_field(&late, st == 2, aaf_pal_now(decoder), aaf_fresh_fields(decoder));
        }
    }
    double share() const { return (double)decoded / frames; }
};

int main() {
    for (double cn : {30., 12., 7.}) {
        Receiver r;
        r.signal.cn_db = cn;
        r.run(0.6, 0);
        r.run(0.5, 0);
        const int all = r.fields;
        CHECK(r.decoded == r.frames && r.unlocked == 0 && all >= 29 && all <= 31 && r.stale == 0);
        r.run(0.1, 2);
        r.run(1.0, 2);
        std::printf("%.0f dB, the menu open: %.0f %% of the frames decoded, %d fields a second, %d frames without a lock\n",
                    cn, 100 * r.share(), r.fields, r.unlocked);
        CHECK(r.share() < 0.62 && r.unlocked == 0 && r.fields >= 29 && r.fields <= 31);
        // Closed: every field again, from the next one on.
        r.run(0.03, 0);
        r.run(0.5, 0);
        CHECK(r.decoded == r.frames && r.unlocked == 0 && r.fields >= 29 && r.fields <= 31);
    }
    {   // No picture: it is looked for with all there is.
        Receiver r;
        r.signal.on = false;
        r.run(0.3, 2);
        CHECK(r.decoded == r.frames);
    }
    {   // One field of four, the decoder too slow even so: the menu makes it no more.
        aa_late_t s;
        late_init(&s);
        CHECK(late_of(&s) == 1);
        s.least = 2;
        CHECK(late_of(&s) == 2);
        s.n = 4;
        CHECK(late_of(&s) == 4);
    }
    {   // The noise filter: none on a clear signal, every row at 20 dB, and back.
        Receiver r;
        r.signal.cn_db = 45;
        r.run(0.6, 0);
        r.run(0.2, 0);
        CHECK(r.rows > 0 && r.idle == r.rows);
        r.signal.cn_db = 20;
        r.run(0.2, 0);
        r.run(0.2, 0);
        CHECK(r.rows > 0 && r.idle == 0);
        r.signal.cn_db = 45;
        r.run(0.6, 0);
        r.run(0.2, 0);
        CHECK(r.idle == r.rows);
    }
    if (fails) return 1;
    std::printf("analog_half_test: ok\n");
    return 0;
}
