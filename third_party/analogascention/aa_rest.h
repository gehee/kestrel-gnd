// SPDX-License-Identifier: GPL-3.0-or-later
// No picture for a while: the decoder rests. (kestrel-gnd's addition, see README.md.) On an empty channel it searches
// every frame for one, which takes both cores of an AR9311 whole (BETAFPV P1 HD VRX Nano, 2027-01-01: 95 - 100 % with
// no transmitter on). Here it looks for BURST frames (40 ms, two fields and more), leaves GAP of them out (0.2 s), and so
// on: a transmitter switched on is seen within a quarter of a second. Any sign of one in a burst - sync pulses on SIGN of
// the lines, or a carrier over the empty channel's figure - and every frame is decoded again.
//
// It only begins after SHORT without such a sign (3 s), and LONG (35 s) where a picture has been: one lost in flight is
// looked for with all there is for longer than analog/picture_seen.hpp takes it back at its first lock. Another channel,
// a search: every frame (rest_wake). Every FULL bursts a look of EYE windows (0.6 s), for the gain control, which needs
// readings that follow each other.
//
// Counted in frames (271.8 us), all of it on the reader's thread.
#ifndef AA_REST_H
#define AA_REST_H
#include <stdint.h>
#include <string.h>
#define REST_BURST 147                 // frames: 40 ms, also how often the signs are looked at while awake
#define REST_GAP 736                   // 0.2 s
#define REST_SHORT 75                  // windows of BURST: 3 s
#define REST_LONG 875                  // 35 s
#define REST_PICTURE 25                // 1 s of a picture, without a break: LONG after it
#define REST_FULL 40                   // bursts: about 10 s
#define REST_EYE 15                    // windows: 0.6 s
#define REST_SIGN 0.38                 // (made-up signals: the weakest picture one can make out 0.43 and more, a trace from the next channel 0.26 at most)
#define REST_CLEAR 0.55                // (picture_seen.hpp's kPulses)
#define REST_LINES 100                 // fewer in a window say nothing
#define REST_CN 9.0                    // dB; an empty channel reads 7

typedef struct {
    int on;                            // resting: bursts only
    int left, w, quiet, need, run, bursts, eye;
    uint64_t lines, found;
} aa_rest_t;

static inline void rest_wake(aa_rest_t *s) { const uint64_t l = s->lines, f = s->found; memset(s, 0, sizeof *s); s->need = REST_SHORT; s->lines = l; s->found = f; }
// A frame came: 1 to decode it.
static inline int rest_take(aa_rest_t *s) {
    if (s->left > 0) { s->left--; return 0; }
    s->w++;
    return 1;
}
static inline int rest_due(const aa_rest_t *s) { return s->w >= REST_BURST; }
// BURST frames decoded: the lines so far, those whose sync pulse was found, the carrier to noise, line and field lock.
static inline void rest_look(aa_rest_t *s, uint64_t lines, uint64_t found, double cn_db, int locked) {
    const uint64_t dl = lines >= s->lines ? lines - s->lines : 0, df = found >= s->found ? found - s->found : 0;   // (gone back: started again)
    const double share = dl >= REST_LINES ? (double)df / (double)dl : 0;
    s->lines = lines; s->found = found; s->w = 0;
    if (share >= REST_SIGN || cn_db >= REST_CN) {
        s->run = locked && share >= REST_CLEAR ? s->run + 1 : 0;
        if (s->run >= REST_PICTURE) s->need = REST_LONG;
        s->on = s->left = s->quiet = s->bursts = s->eye = 0;
        return;
    }
    s->run = 0;
    if (!s->on) {
        if (++s->quiet < s->need) return;
        s->on = 1; s->need = REST_SHORT; s->bursts = s->eye = 0;
    }
    if (s->eye > 0) { s->eye--; return; }
    if (++s->bursts >= REST_FULL) { s->bursts = 0; s->eye = REST_EYE; return; }
    s->left = REST_GAP;
}
#endif
