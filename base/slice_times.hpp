#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <memory>

#include "base/slice_stages.hpp"

// One picture's slices, each timed on its own from the moment its first row
// was captured to the moment that row is lit on the screen - no slice waits
// for another, so nothing here is "the picture's". Shared by the stages that
// fill it in: the AR8030 source (rows, capture, encoder out, arrival), the
// decoder (when each slice's rows are decoded) and the flip that shows it
// (the vblank, see DrmDevice::take_slice_flips). All on CLOCK_MONOTONIC, us;
// 0 = not (yet) known.
//
// A picture the radio could not time on our clock (no frame clock: the
// AR9311s' SDIO radio, or before its count is checked) has one with only the
// air unit's own capture stamp - height 0, no slices - for Refresh Sync LEAD
// (display/lead_runner.hpp), which needs nothing else. timed() tells them
// apart.
struct SliceTimes {
    static constexpr int kMax = 8;
    uint32_t height = 0;                       // picture rows (0: only air_cap_us, nothing timed)
    uint64_t frame_cap_us = 0;                 // the capture stamp: row 0
    uint64_t air_cap_us = 0;                   // ... as the air unit stamped it: its clock, not ours (0: none)
    uint32_t readout_us = 0;                   // the sensor's readout of all its rows (air unit's; 0: not known)
    uint32_t exposure_us = 0;                  // each row's exposure, ending at its capture (air unit's; 0: not known)
    // Kept on an untimed picture too, for the AR9311s' stats screen: the air
    // unit's own capture -> its first slice out of the encoder (its slice
    // header's; 0: not said), and the picture's rows (height is 0 there).
    uint32_t air_enc_us = 0;
    uint32_t pic_rows = 0;
    bool key = false;                          // a keyframe
    int64_t pts = -1;                          // the decoder's picture number
    std::atomic<bool> counted{false};          // its latency sample is taken (once per picture)
    int expected = 0;                          // slices a picture had, as learned when it started
    std::atomic<bool> complete{false};         // its last slice is in (or none will come)
    // Where the first slice ends, row, before the second has come to say so:
    // learned by the source (a picture that restarts the intra refresh is cut
    // higher). 0 = not known. Once there, the second slice's own row counts.
    std::atomic<uint32_t> split_row{0};
    std::atomic<int> n{0};                     // slices so far
    struct Slice {
        uint32_t row = 0;                      // its first row
        uint64_t cap_us = 0;                   // its first row captured
        uint64_t out_us = 0;                   // handed out by the air unit's encoder
        uint64_t here_us = 0;                  // received here
        std::atomic<uint64_t> in_us{0};        // handed to the decoder (0: not yet)
        std::atomic<uint64_t> done_us{0};      // its rows decoded
    } s[kMax];
    // The flips that put rows of this picture up: rows [from, to) from vblank
    // on. Kept as rows, not slices, so a slice that arrives after its rows
    // went up (decoded in place, in the buffer on screen) still finds them.
    // One writer: the thread that sees the flips land.
    struct Shown { uint32_t from, to; uint64_t vblank; };
    static constexpr int kShows = 6;
    Shown shows[kShows];
    std::atomic<int> nshows{0};
    // Its slices timed on our clock (else only the air unit's stamp).
    bool timed() const { return height != 0; }
    // When the scan-out first had row's picture to show: 0 if never.
    uint64_t lit_vblank(uint32_t row) const {
        const int k = nshows.load(std::memory_order_acquire);
        uint64_t v = 0;
        for (int i = 0; i < k; i++)
            if (row >= shows[i].from && row < shows[i].to && (!v || shows[i].vblank < v)) v = shows[i].vblank;
        return v;
    }
    // The row the first slice ends at, as far as is known now (0: not known).
    uint32_t first_end() const {
        return n.load() >= 2 ? s[1].row : split_row.load();
    }
    // A flip that landed at vblank_us showed this picture's rows [from, to).
    void shown(uint64_t vblank_us, uint32_t from, uint32_t to) {
        const int k = nshows.load(std::memory_order_relaxed);
        for (int i = 0; i < k; i++)
            if (shows[i].from <= from && shows[i].to >= to) return;   // up already
        if (k >= kShows) return;
        shows[k] = { from, to, vblank_us };
        nshows.store(k + 1, std::memory_order_release);
    }
};
using SliceTimesPtr = std::shared_ptr<SliceTimes>;

// The slices noted so far that have not reached the decoder: they do now.
inline void slices_to_decoder(SliceTimes* st, uint64_t now_us) {
    if (!st) return;
    const int n = st->n.load() < SliceTimes::kMax ? st->n.load() : SliceTimes::kMax;
    for (int i = 0; i < n; i++) {
        uint64_t z = 0;
        st->s[i].in_us.compare_exchange_strong(z, now_us);
    }
}

// One slice's way to the screen, in us: the stages the HUD shows.
struct SliceLatency {
    uint32_t enc = 0;      // first row captured -> out of the encoder
    uint32_t rf = 0;       // out of the encoder -> here
    uint32_t dec = 0;      // here -> its rows decoded
    uint32_t disp = 0;     // decoded -> the scan-out lights its first row
    // Each stage's share spent waiting rather than working (part of it, not
    // added to it): the slice waiting for the rest of its picture before the
    // decoder takes it, the decoded rows waiting for the refresh that shows
    // them. Enc has none: the sensor reading out the slice's rows is the work
    // that makes them. The radio's is not known per slice (0).
    uint32_t enc_wait = 0, rf_wait = 0, dec_wait = 0, disp_wait = 0;
    // Enc's sensor part (within it): the sensor reading the slice's rows, its
    // first to its last; the rest is the ISP, scaling and the encoder. 0: the
    // readout is not known.
    uint32_t enc_read = 0;
    // Before it all, not part of the total: the exposure that ends at the
    // capture of each row (its light is half of it older on average). 0: not
    // known.
    uint32_t exposure = 0;
    uint32_t total() const { return enc + rf + dec + disp; }
};

// Slice i, through the flip that first put its rows up (lit_vblank). row_us(r)
// is when the scan-out reaches screen row r after a vblank, screen_rows how
// many there are, period_us a refresh. A slice decoded after the scan-out
// passed its rows shows at the next refresh. False if it is not complete.
template <typename RowTime>
bool slice_latency(const SliceTimes& st, int i, double period_us,
                   int screen_rows, RowTime row_us, SliceLatency& out) {
    const SliceTimes::Slice& s = st.s[i];
    const uint64_t done = s.done_us.load(), vblank_us = st.lit_vblank(s.row);
    if (!s.cap_us || !s.out_us || !s.here_us || !done || !vblank_us || !st.height) return false;
    if (s.out_us < s.cap_us || s.here_us < s.out_us || done < s.here_us) return false;
    // As if the picture filled the screen: in a gallery tile, the stats
    // screen's live picture or a smaller Picture Size this is the live
    // view's figure, not the tile's own scan-out.
    const int srow = (int)((uint64_t)s.row * (uint64_t)screen_rows / st.height);
    double lit = (double)vblank_us + row_us(srow);
    for (int k = 0; k < 4 && period_us > 0 && (double)done > lit; k++) lit += period_us;
    if ((double)done > lit) return false;
    out.enc = (uint32_t)(s.out_us - s.cap_us);
    out.rf = (uint32_t)(s.here_us - s.out_us);
    out.dec = (uint32_t)(done - s.here_us);
    out.disp = (uint32_t)(lit - (double)done);
    out.exposure = st.exposure_us;
    // Enc's read: the sensor's readout over the slice's rows (they end where
    // the next slice starts, or where the first is known to end, or at the
    // bottom).
    if (st.readout_us) {
        const int n = st.n.load() < SliceTimes::kMax ? st.n.load() : SliceTimes::kMax;
        uint32_t end = i + 1 < n ? st.s[i + 1].row : st.height;
        if (i == 0 && n < 2 && st.split_row.load()) end = st.split_row.load();
        if (end > s.row && end <= st.height)
            out.enc_read = std::min<uint32_t>(out.enc, (uint32_t)((uint64_t)st.readout_us * (end - s.row) / st.height));
    }
    // Dec's wait: here until the decoder had it (unknown: at once).
    uint64_t in = s.in_us.load();
    if (in >= s.here_us && in <= done) out.dec_wait = (uint32_t)(in - s.here_us);
    // Disp's wait: decoded until its frame started; the rest is the scan-out
    // reaching its row.
    const double frame_start = lit - row_us(srow);
    if (frame_start > (double)done) out.disp_wait = (uint32_t)(frame_start - (double)done);
    return true;
}

// A picture's slices for the stats (the HUD and the stats screen, both
// receivers'): kLatSlices of them at most, spread from the first to the last
// when there are more, each one's total (ms) and stages; each(i, e) for each
// one measured. How many, or 0 when not all of them could be.
template <typename RowTime, typename Each>
int picture_slices(const SliceTimes& st, double period_us, int screen_rows, RowTime row_us,
                   float slice_ms[kLatSlices], SliceStages sl[kLatSlices], Each each) {
    const int n = st.n.load() < SliceTimes::kMax ? st.n.load() : SliceTimes::kMax;
    if (n < 1) return 0;
    const int m = n < kLatSlices ? n : kLatSlices;
    bool all = true;
    for (int k = 0; k < m; k++) {
        const int i = m == n ? k : (int)((double)k * (n - 1) / (m - 1) + 0.5);
        SliceLatency e;
        if (!slice_latency(st, i, period_us, screen_rows, row_us, e)) { all = false; continue; }
        slice_ms[k] = e.total() / 1000.0f;
        sl[k].off = st.s[i].cap_us > st.frame_cap_us ? (st.s[i].cap_us - st.frame_cap_us) / 1000.0f : 0.0f;
        sl[k].enc = e.enc / 1000.0f;
        sl[k].rf = e.rf / 1000.0f;
        sl[k].dec = e.dec / 1000.0f;
        sl[k].dec_wait = e.dec_wait / 1000.0f;
        sl[k].disp = e.disp / 1000.0f;
        sl[k].disp_wait = e.disp_wait / 1000.0f;
        sl[k].enc_read = e.enc_read / 1000.0f;
        sl[k].exp = e.exposure / 1000.0f;
        each(i, e);
    }
    return all ? m : 0;
}

// A decoder that takes whole pictures: all of this one's slices went in at
// now_us (slices_to_decoder), or came out decoded.
inline void slices_decoded(SliceTimes* st, uint64_t now_us) {
    if (!st) return;
    const int n = st->n.load() < SliceTimes::kMax ? st->n.load() : SliceTimes::kMax;
    for (int i = 0; i < n; i++)
        if (!st->s[i].done_us.load()) st->s[i].done_us.store(now_us);
}

// The slowest of a picture's slices (see slice_latency); *which is its index.
template <typename RowTime>
bool slowest_slice(const SliceTimes& st, double period_us,
                   int screen_rows, RowTime row_us, SliceLatency& out, int* which = nullptr) {
    const int n = st.n.load() < SliceTimes::kMax ? st.n.load() : SliceTimes::kMax;
    bool any = false;
    for (int i = 0; i < n; i++) {
        SliceLatency l;
        if (!slice_latency(st, i, period_us, screen_rows, row_us, l)) continue;
        if (!any || l.total() > out.total()) {
            out = l;
            if (which) *which = i;
        }
        any = true;
    }
    return any;
}
