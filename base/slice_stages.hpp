#pragma once
#include <cstdint>
// A picture's slices as the latency figures keep them: the renderer's
// (display/video_listener.hpp) and the stats screen's (ui/gallery_stats.hpp),
// the VRX Pro's and the AR9311s'.

// Each slice's own latency is kept for at most this many slices; a picture
// with more keeps this many, spread from the first to the last.
static constexpr int kLatSlices = 4;

// One slice's way through, for the life-of-a-slice chart (ms): off is its first
// row's capture after the picture's (row 0), then its stages, each with the
// share of it spent waiting (within it), and Enc's share that is the sensor
// reading the slice's rows (enc_read, within it; 0: not known), and the
// exposure that ends at its first row's capture (exp, before it; 0: not known).
struct SliceStages {
    float off = 0, enc = 0, rf = 0, dec = 0, dec_wait = 0, disp = 0, disp_wait = 0, enc_read = 0, exp = 0;
};

// A picture's slices as a history keeps them (the stats screen's minutes of
// pictures): each one's total and stages in 0.01 ms steps, to 655 ms - 80
// bytes where floats took 160.
struct PackedSlices {
    static constexpr int kFields = 10;                // the total, then SliceStages' nine
    uint16_t v[kLatSlices][kFields] = {};
    static uint16_t pack(float ms) {
        const float c = ms * 100.0f + 0.5f;
        return c <= 0.0f ? 0 : c >= 65535.0f ? 65535 : uint16_t(c);
    }
    void set(int k, float total_ms, const SliceStages& s) {
        const float f[kFields] = { total_ms, s.off, s.enc, s.rf, s.dec, s.dec_wait, s.disp, s.disp_wait, s.enc_read, s.exp };
        for (int i = 0; i < kFields; i++) v[k][i] = pack(f[i]);
    }
    float total(int k) const { return v[k][0] / 100.0f; }
    SliceStages get(int k) const {
        const uint16_t* p = v[k];
        SliceStages s;
        s.off = p[1] / 100.0f; s.enc = p[2] / 100.0f; s.rf = p[3] / 100.0f; s.dec = p[4] / 100.0f;
        s.dec_wait = p[5] / 100.0f; s.disp = p[6] / 100.0f; s.disp_wait = p[7] / 100.0f;
        s.enc_read = p[8] / 100.0f; s.exp = p[9] / 100.0f;
        return s;
    }
};
