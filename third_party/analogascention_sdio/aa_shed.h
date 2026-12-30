// SPDX-License-Identifier: GPL-3.0-or-later
// PandoraOS: how much of the P1's two cores the analog decoder may take, and what is left out for it.
//
// The decoder is real-time and wants about 70 % of each core (800 MHz, two of them). Unbounded, everything else on the
// box starved (a tester's P1, 1.13-t4: the menu crawled, the picture was old, the fan went up). Here each stage may take
// a share of its core (cap), and what does not fit is left out before it is decoded, in an order that keeps a picture:
//
// - with a picture whole fields: all are decoded, one of two, one of four, or, hot, one of six (shed_rate: what each takes is measured, and
//   the next better one is tried whenever it may fit). The decoder counts its lines on over a field that
//   is not there (aaf.c GAP_MAX), so the picture stays in its place; an even number, so the same half of the lines each
//   time. Decoding begins again MARGIN before the next field's start, which the decoder has to see.
// - without a picture windows: WINDOW decoded, then a pause. For RECENT after a picture as many as the cap allows, so a
//   dropout is over as fast as before; then at most IDLE of the time.
// - whatever happens, never more than the cap for longer than DEBT (a bank of the time taken). One field of four is the
//   least for a cap from HOT on, one of six below: where that takes more than the cap, FLOOR or FLOOR6 holds instead. (Paid off at a smaller cap, the
//   debt made pauses of 83 to 145 ms, more than aaf.c's GAP_MAX, and every one of them lost the lines.)
// - nothing old: a packet that waited longer than OLD in the driver is not decoded, nor those behind it, until the reader
//   is within FRESH of the radio or nothing more waits.
//
// One packet is six frames of 271.8 us. All of this runs on the reader's thread; cap may be set from any other.
#ifndef AA_SHED_H
#define AA_SHED_H
#include <stdint.h>
#include <string.h>
#define SHED_FRAME_US 271.8
#define SHED_PACKET 6
#define SHED_MARGIN 12                 // frames: 3.3 ms, 50 lines
#define SHED_MARGIN2 4                 // with one field of two, where every frame counts: 1.1 ms (12 took 6 % more of a core for the same picture;
                                       // with one of four 4 lost pictures where packets were missing)
#define SHED_WINDOW 240                // frames: 65 ms, four fields
#define SHED_IDLE 0.30
#define SHED_HOLE 0.15                 // what the second stage spends on a frame left out (its lines are counted on), of a decoded one's
#define SHED_SCAN_WINDOW 60            // frames, while channels are searched: 60 ms are spent on each, so short windows and pauses
#define SHED_SURE_NS 500000000ll       // a picture shorter than this was noise: no RECENT after it
#define SHED_RECENT_NS 2000000000ll
#define SHED_DEBT_US 30000.0
#define SHED_FLOOR 0.55
#define SHED_FLOOR6 0.42                // with one of six: a decoded field and the counting over five others (a fifth each at worst), never cut in the middle
#define SHED_HOT 0.30                  // a cap below this is there for the heat: one field of six, eight pictures a second, is allowed
#define SHED_FULL 0.70                 // all fields only within this much, whatever the cap: one of two may take the rest, all of them would heat the box
#define SHED_LOOK 1840                 // frames: 0.5 s, the load is measured over
#define SHED_SETTLE 460                // frames after a change, not measured
#define SHED_TRY 0.62                  // a better rate not seen yet is tried when its load may be the estimate times this: what a
                                       // left-out frame costs differs (0.2 to 0.4 of a decoded one), so the estimate runs high
#define SHED_BAN_MIN 10                // looks (5 s) a rate that did not fit is not tried again, doubled each time up to MAX (80 s)
#define SHED_BAN_MAX 160
#define SHED_BAN_ALL 20                // all fields: 10 s, four times as long each time, up to MAX (10 min). Each try is seen: half a second of
#define SHED_BAN_ALL_MAX 1280          // twice the fields. Sooner where the rate below costs this much less than after the try that failed:
#define SHED_EASED 0.85
#define SHED_FORGET_NS 10000000000ll   // a picture gone this long: what was measured before it holds no more
#define SHED_DEBT_PIC_US 120000.0      // with a picture: this much taken too much, and the rate goes down at once
#define SHED_OLD_NS 20000000ll         // (a field may be decoded slower than it comes: what is left out after it makes up for that)
#define SHED_OLD6_NS 35000000ll        // with one of six: the lines of five fields are counted on at once, up to 25 ms, and the field after them is the one wanted
#define SHED_FRESH_NS 2500000ll

typedef struct {
    volatile double cap;               // the share of a core each stage may take; <= 0: no limit
    double front_us, back_us;          // CPU time a decoded frame costs on each core, smoothed (the second one's without what the holes took)
    double bank_us;                    // stream time x cap less the time taken by the busier stage
    int n;                             // with a picture: one field of n is decoded (1, 2, 4, 6)
    int skip, window, extended, late, out;   // out: frames left out since the last decoded one; frames to leave out; frames of the window decoded
    int look, settle, ban[4], banned[4]; double sum_front, sum_back, seen[4], cap_was, failed[4], after[4]; int pal;   // (by rate: all, one of 2, of 4, of 6) looks until it may be tried again, the last ban; its load as measured; the limit it failed at, the load of the rate below just after
    double field;                      // frames a field has
    uint64_t fields; int64_t picture_ns, since_ns; volatile int scan;   // scan: channels are being searched
    unsigned long c_all, c_shed, c_late;      // packets, since the caller last took them
} aa_shed_t;

static inline void shed_init(aa_shed_t *s, double cap) { memset(s, 0, sizeof *s); s->cap = cap; s->n = 1; }
// the busier core's load with this share of the frames decoded
static inline double shed_load(const aa_shed_t *s, double part) {
    const double f = s->front_us * part, b = s->back_us * (part + SHED_HOLE * (1 - part));
    return (f > b ? f : b) / SHED_FRAME_US;
}

static inline double shed_floor(int n) { return n == 6 ? SHED_FLOOR6 : SHED_FLOOR; }
// Is this packet old enough to ask whether another waits behind it?
static inline int shed_ask(const aa_shed_t *s, int64_t now_ns, int64_t rx_ns) { return s->late || (rx_ns > 0 && now_ns - rx_ns > (s->n == 6 ? SHED_OLD6_NS : SHED_OLD_NS)); }
static inline int shed_rate_i(int n) { return n == 1 ? 0 : n == 2 ? 1 : n == 4 ? 2 : 3; }
static inline int shed_most(double cap) { return cap < SHED_HOT ? 6 : 4; }   // of how many fields one is decoded at least
static inline void shed_go(aa_shed_t *s, int n) { s->n = n; s->look = 0; s->settle = 1; s->sum_front = s->sum_back = 0; s->bank_us = 0; }
// The share this rate may take, and whether it is not to be tried yet: it failed at this limit or a higher one.
static inline double shed_limit(int i, double cap) { return i == 0 && cap > SHED_FULL ? SHED_FULL : cap; }
static inline int shed_barred(const aa_shed_t *s, int i, double cap) { return s->ban[i] > 0 && shed_limit(i, cap) <= s->failed[i] * 1.02; }
// This rate does not fit: the next lower one, and this one not again for a while.
static inline void shed_worse(aa_shed_t *s) {
    const int i = shed_rate_i(s->n);
    if (s->look >= 300) { const double l = (s->sum_front > s->sum_back ? s->sum_front : s->sum_back) / (s->look * SHED_FRAME_US); if (l > shed_limit(i, s->cap)) s->seen[i] = l; }
    const int least = i ? SHED_BAN_MIN : SHED_BAN_ALL, most = i ? SHED_BAN_MAX : SHED_BAN_ALL_MAX, next = s->banned[i] * (i ? 2 : 4);
    s->ban[i] = s->banned[i] = next < least ? least : next > most ? most : next;
    s->failed[i] = shed_limit(i, s->cap); s->after[i] = 0;
    shed_go(s, s->n == 4 ? 6 : 2 * s->n);   // (always an even number of fields)
}
// With a picture, every half second: the busier stage's load as it was, and whether the rate stays.
static inline void shed_rate(aa_shed_t *s, double cap) {
    if (s->settle ? s->look < SHED_SETTLE : s->look < SHED_LOOK) return;
    if (s->settle) { s->settle = 0; s->look = 0; s->sum_front = s->sum_back = 0; return; }
    const double load = (s->sum_front > s->sum_back ? s->sum_front : s->sum_back) / (s->look * SHED_FRAME_US);
    const int i = shed_rate_i(s->n);
    const double was = s->seen[i];
    s->look = 0; s->sum_front = s->sum_back = 0; s->seen[i] = load;
    for (int k = 0; k < 4; k++) if (s->ban[k] > 0) s->ban[k]--;
    if (load > shed_limit(i, cap) * 1.03 && s->n < shed_most(cap)) { shed_worse(s); return; }
    if (load <= shed_limit(i, cap) && s->banned[i] > (i ? SHED_BAN_MIN : SHED_BAN_ALL)) s->banned[i]--;   // (it fits: the next ban shorter again, slowly)
    if (s->n == 1) return;
    // The better rate's load: as measured last, moved with what this one's changed by since; never seen: the estimate, taken low.
    const int b = i - 1;
    const double f = s->field, part = b == 0 ? 1.0 : b == 1 ? (f + SHED_MARGIN2) / (2 * f) : (f + SHED_MARGIN) / (4 * f);
    if (was > 0) for (int k = 0; k < i; k++) s->seen[k] *= load / was;
    if (!(s->after[b] > 0)) s->after[b] = load;
    if (load < SHED_EASED * s->after[b]) { s->ban[b] = 0; s->after[b] = load; }
    const double next = s->seen[b] > 0 ? s->seen[b] : shed_load(s, part) * SHED_TRY;
    if (!shed_barred(s, b, cap) && next <= (s->banned[b] ? 1.05 : 1.0) * shed_limit(b, cap)) shed_go(s, s->n == 6 ? 4 : s->n / 2);
}

// A packet came that the radio finished at rx_ns, more: another waits behind it (the newest there is is never too old): 1 decode it.
static inline int shed_take(aa_shed_t *s, int64_t now_ns, int64_t rx_ns, int more) {
    const int64_t age = rx_ns > 0 && now_ns > rx_ns ? now_ns - rx_ns : 0;
    const double cap = s->cap > 0 && s->since_ns && s->n >= shed_most(s->cap) && s->cap < shed_floor(s->n) ? shed_floor(s->n) : s->cap;
    s->look += SHED_PACKET;
    s->c_all++; s->out += SHED_PACKET;                      // (taken back in shed_done)
    if (cap > 0) { s->bank_us += SHED_PACKET * SHED_FRAME_US * cap; if (s->bank_us > SHED_DEBT_US / 2) s->bank_us = SHED_DEBT_US / 2; }
    else { s->bank_us = 0; s->skip = 0; }
    if (!more || age < SHED_FRESH_NS) s->late = 0; else if (age > (s->n == 6 ? SHED_OLD6_NS : SHED_OLD_NS)) s->late = 1;
    if (s->skip > 0) { s->skip -= SHED_PACKET; s->c_shed++; return 0; }
    if (s->late) { s->c_late++; return 0; }
    if (s->since_ns && s->n < shed_most(s->cap)) {                          // (whole fields are left out, not a stretch wherever the time ran out)
        if (cap > 0 && s->bank_us < -SHED_DEBT_PIC_US) shed_worse(s);
        return 1;
    }
    if (cap > 0 && s->bank_us < -SHED_DEBT_US) { s->skip = SHED_PACKET * (int)(-s->bank_us / (SHED_PACKET * SHED_FRAME_US * cap)); s->c_shed++; return 0; }
    return 1;
}

// Work of a thread that belongs to neither core, us: to the core with less, until both have the same; the rest in halves.
static inline void shed_spread(double *front, double *back, double any) {
    if (!(any > 0)) return;
    double *lo = *front < *back ? front : back, *hi = lo == front ? back : front; const double d = *hi - *lo, t = any < d ? any : d;
    *lo += t; any -= t; *lo += any * 0.5; *hi += any * 0.5;
}
// So many frames were thrown away by the radio since the packet before: they took their time all the same. Counted as if they
// had not been, a field left out ended late, by 1 ms with 5 % gone and by 2.6 with 13 %: the next one's start was missed, and its
// first 16 to 40 lines stayed the picture before's.
static inline void shed_gone(aa_shed_t *s, uint32_t n) { if (s->skip > 0 && n < 100000u) s->skip = (int)n < s->skip ? s->skip - (int)n : 0; }

// It was decoded: what it cost, whether there is a picture (line and field lock) or a line lock at least, the fresh
// fields finished so far (not those made of a field left out).
static inline void shed_done(aa_shed_t *s, int64_t now_ns, double front_us, double back_us, int picture, int line_lock, int pal, uint64_t fields) {
    const double a = s->front_us > 0 ? 1.0 / 64 : 1.0, cap = s->cap;
    s->front_us += a * (front_us / SHED_PACKET - s->front_us); 
    const int out = s->out - SHED_PACKET; s->out = 0;
    s->back_us += a * (back_us / (SHED_PACKET + SHED_HOLE * (out < 0 ? 0 : out > 400 ? 400 : out)) - s->back_us);
    s->bank_us -= front_us > back_us ? front_us : back_us;
    const int ended = fields != s->fields; s->fields = fields;
    s->sum_front += front_us; s->sum_back += back_us;
    if (cap <= 0) { s->n = 1; s->window = 0; return; }
    const double load = shed_load(s, 1);
    if (picture) {
        const int first = !s->since_ns;
        if (first) s->since_ns = now_ns;
        if (now_ns - s->since_ns >= SHED_SURE_NS) s->picture_ns = now_ns;
        s->window = s->extended = 0;
        const double f = s->field = pal ? 73.6 : 61.4;
        if (first || cap != s->cap_was) {                             // (a new picture, the menu opened: as measured before, else by the estimate)
            if (first && (pal != s->pal || !s->picture_ns || now_ns - s->picture_ns > SHED_FORGET_NS))
                for (int k = 0; k < 4; k++) s->ban[k] = s->banned[k] = 0, s->seen[k] = s->failed[k] = s->after[k] = 0;
            s->cap_was = cap; s->pal = pal;
            const double l1 = s->seen[0] > 0 ? s->seen[0] : load, l2 = s->seen[1] > 0 ? s->seen[1] : shed_load(s, (f + SHED_MARGIN2) / (2 * f)) * SHED_TRY;
            shed_go(s, !shed_barred(s, 0, cap) && l1 <= shed_limit(0, cap) ? 1 : !shed_barred(s, 1, cap) && l2 <= cap ? 2 : s->n == 6 && shed_most(cap) == 6 ? 6 : 4);
        }
        shed_rate(s, cap);
        if (ended && s->n > 1) s->skip = (int)((s->n - 1) * f) - (s->n == 2 ? SHED_MARGIN2 : SHED_MARGIN);
        return;
    }
    s->since_ns = 0; s->window += SHED_PACKET;
    if (s->window < (s->scan ? SHED_SCAN_WINDOW : SHED_WINDOW)) return;
    if (line_lock && !s->scan && s->extended < 2) { s->extended++; s->window = SHED_WINDOW / 2; return; }   // (lines, not yet a field: a little longer)
    double duty = load > cap ? cap / load : 1.0;
    if (!s->scan && (!s->picture_ns || now_ns - s->picture_ns > SHED_RECENT_NS) && duty > SHED_IDLE) duty = SHED_IDLE;
    s->skip = duty < 1 ? (int)((s->window + s->extended * SHED_WINDOW / 2) * (1 / duty - 1)) : 0;
    s->window = s->extended = 0;
}
#endif
