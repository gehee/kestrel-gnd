// SPDX-License-Identifier: GPL-3.0-or-later
// PandoraOS: how large the gain control lets the carrier be, in counts of the radio's 8 bit reads.
//
// FM does not care, and the VRX Pro's stream of plain reads neither: 22 to 100, set to 55. The P1's radio turns every
// read into its angle by a table of 64 KB, which its processor's data cache does not hold. The larger the carrier, the
// more of the table the reads touch and the longer a frame takes; over 272 us the radio falls behind and throws single
// frames away, each a stripe of four lines. A tester's P1: none lost in minutes at 32 to 41, 11 and 13 % at 50 to 91.
// So there 11 to 36, set to 23: 25 dB of C/N were measured at 23 as at 110, and at 11 the rounding of the reads alone
// still leaves 28.
#ifndef AA_LEVEL_H
#define AA_LEVEL_H
typedef struct { double least, most, want; } aa_level_t;
static inline aa_level_t aa_level_for(int angles, int loud) {
    const aa_level_t plain = {22, 100, 55}, small = {11, 36, 23}, trial = {60, 100, 78};   // (loud: the upper part of what was allowed before, to be compared)
    return !angles ? plain : loud ? trial : small;
}
// The automatic gain's decisions (aa_engine.c agc), apart from the radio so that tools/test can run them.
// aa_agc_look: every 50 ms, from the decoder's figures: outside least .. most (or clipping) on two looks, straight to
// want, then a rest to see the result. aa_agc_quick (the P1): a carrier of a few counts is noise all over the picture, the
// reads' own rounding, and so is one at the rail after the gain has been raised in a dip. Waiting for the second look and
// the end of a rest shows that for 50 to 350 ms. So the reader looks at every frame, and four in a row (1.1 ms) under
// AA_QUICK_LOW or over AA_QUICK_HIGH counts are acted on at once.
// But the carrier comes back, and on the raised gain it is as much larger: over 50 the P1 loses frames (above). So the gain
// before the raise is kept (base), and while it stands above that, two frames over AA_QUICK_BACK take it back at once. And
// fast fading (dips of a few ms, over before the raise can help) is not chased: a raise taken back within AA_QUICK_SHORT was
// for nothing, and the next has to wait, longer each time.
#include <math.h>
#define AA_QUICK_LOW 6.0
#define AA_QUICK_HIGH 80.0
#define AA_QUICK_BACK 45.0
#define AA_QUICK_SHORT 0.010                     // (s: a dip of walking pace, some 18 ms, is worth the raise; at 2 m/s they last 3)
#define AA_QUICK_WAIT 0.25                       // (s: the first wait; doubled up to AA_QUICK_WAIT_MOST)
#define AA_QUICK_WAIT_MOST 1.0
#define AA_QUICK_KEEP 2.0                        // (s: base is good for as long)
#define AA_QUICK_FRAMES 4
#define AA_QUICK_FRAMES_BACK 2
#define AA_QUICK_REST 0.012                      // (s: the change is in the reads a few ms later)
#define AA_QUICK_TOP 66                          // (no higher at once: above it the receiver's own noise fills the reads)
// base: the gain before it was raised, -1: not raised; t_up: when; quick: raised by the quick look; hold, wait: no quick raise before / for
typedef struct { int hi_n, lo_n, fade_gain; double quiet, quick_quiet; int base, quick; double t_up, hold, wait; } aa_agc_t;
#define AA_AGC_START {0, 0, -1, 0, 0, -1, 0, 0, 0, 0}
static inline void aa_agc_moved(aa_agc_t *g, int from, int to, double now, int quick) {
    if (to > from) { if (g->base < 0) { g->base = from; g->t_up = now; g->quick = quick; } }
    else if (to <= g->base) g->base = -1;
}
static inline int aa_agc_look(aa_agc_t *g, int hint, double now, double amp, double clip, int fade, aa_level_t lv, int go, double rest) {
    if (g->base >= 0 && now - g->t_up > AA_QUICK_KEEP) g->base = -1;
    if (now < g->quiet) return hint;
    if (fade) { if (g->fade_gain < 0) g->fade_gain = hint; } else g->fade_gain = -1;   // (after the fade: free again)
    g->hi_n = (clip > 1 || amp > lv.most) ? g->hi_n + 1 : 0;
    g->lo_n = (amp < lv.least) ? g->lo_n + 1 : 0;
    if (clip > 10 || go) g->hi_n = 2;
    if (g->hi_n < 2 && g->lo_n < 2) return hint;
    int step = (int)lrint(20 * log10(lv.want / (amp > 1 ? amp : 1)) / 1.05);
    if (g->hi_n >= 2 && clip > 10 && step > -10) step = -10;
    if (step > 14) step = 14;
    if (step < -16) step = -16;
    // (hint 97 and above all give the same gain word, 0: the loop would only wind up there; deep dive A1)
    int nh = hint + step; if (nh < 0) nh = 0; if (nh > 97) nh = 97;
    if (g->fade_gain >= 0 && nh > g->fade_gain + 6) nh = g->fade_gain + 6 > hint ? g->fade_gain + 6 : hint;
    g->hi_n = g->lo_n = 0; g->quiet = now + rest;
    aa_agc_moved(g, hint, nh, now, 0);
    return nh;
}
// Is there anything left to turn? (At gain 0 a transmitter close by may stay over AA_QUICK_HIGH for good: the gain thread sleeps on.)
static inline int aa_agc_room(int gain, int high) { return high ? gain > 0 : gain < AA_QUICK_TOP; }
// The reader's part, frame by frame: 1 low, 2 high (or, with the gain raised, back), 0 nothing to ask for. amp, clip: the
// mean of the frames it goes by.
typedef struct { int low, high; double sa, sc; } aa_quick_t;
static inline int aa_quick_frame(aa_quick_t *q, double *amp, double *clip, int raised) {
    const int lo = *amp < AA_QUICK_LOW, hi = *amp > (raised ? AA_QUICK_BACK : AA_QUICK_HIGH) || *clip > 10;
    if (!lo && !hi) { q->low = q->high = 0; return 0; }
    if (lo ? !q->low : !q->high) q->sa = q->sc = 0;
    if (lo) { q->low++; q->high = 0; } else { q->high++; q->low = 0; }
    q->sa += *amp; q->sc += *clip;
    const int n = lo ? q->low : q->high;
    if (n < (hi && raised ? AA_QUICK_FRAMES_BACK : AA_QUICK_FRAMES)) return 0;
    *amp = q->sa / n; *clip = q->sc / n; q->low = q->high = 0;
    return lo ? 1 : 2;
}
// amp, clip: as aa_quick_frame gives them
static inline int aa_agc_quick(aa_agc_t *g, int hint, double now, double amp, double clip, aa_level_t lv) {
    const int raised = g->base >= 0 && hint > g->base, back = raised && (amp > AA_QUICK_BACK || clip > 10);
    if (!back && (now < g->quick_quiet || (amp >= AA_QUICK_LOW && amp <= AA_QUICK_HIGH && clip <= 10))) return hint;
    int step = (int)lrint(20 * log10(lv.want / (amp > 1 ? amp : 1)) / 1.05), nh;
    if (amp < AA_QUICK_LOW) {
        if (now < g->hold) return hint;
        if (step > 14) step = 14;
        nh = hint + step; if (nh > AA_QUICK_TOP) nh = AA_QUICK_TOP > hint ? AA_QUICK_TOP : hint;
    } else if (back) {
        nh = hint + step; if (nh < g->base || clip > 10) nh = g->base;
        if (g->quick) {
            if (now - g->t_up < AA_QUICK_SHORT) { g->wait = g->wait > 0 ? 2 * g->wait : AA_QUICK_WAIT; if (g->wait > AA_QUICK_WAIT_MOST) g->wait = AA_QUICK_WAIT_MOST; g->hold = now + g->wait; }
            else g->wait = 0;
        }
    } else {
        if (clip > 10 && step > -14) step = -14;
        nh = hint + step; if (nh < 0) nh = 0;
    }
    if (nh == hint) return hint;
    g->hi_n = g->lo_n = 0; g->quick_quiet = now + AA_QUICK_REST; g->quiet = now + 0.05;
    aa_agc_moved(g, hint, nh, now, 1);
    return nh;
}
#endif
