#pragma once
// The air unit's sound, 8 kHz mono, brought to the HDMI output's 48 kHz: a
// windowed-sinc interpolator read at any position between two samples, so
// its step can be trimmed by a fraction of a percent - how the player keeps
// its buffer at its target while the microphone's clock and the screen's
// drift apart (sound/live_sound.hpp). 16 taps: 1 ms of delay.
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace sound {

class Resampler {
public:
    static constexpr int kTaps = 16, kPhases = 64;
    static constexpr double kStep = 8000.0 / 48000.0;   // input samples per output sample

    Resampler() {
        for (int ph = 0; ph <= kPhases; ++ph) {
            const double f = double(ph) / kPhases;
            double sum = 0;
            for (int k = 0; k < kTaps; ++k) {
                const double x = (k - (kTaps / 2 - 1)) - f;          // input samples from the output's place
                const double s = std::fabs(x) < 1e-9 ? 1.0 : std::sin(M_PI * x) / (M_PI * x);
                const double w = 0.5 + 0.5 * std::cos(M_PI * x / (kTaps / 2));   // Hann over the taps
                table_[ph][k] = float(s * w);
                sum += s * w;
            }
            for (int k = 0; k < kTaps; ++k) table_[ph][k] = float(table_[ph][k] / sum);
        }
        reset();
    }
    void reset() {
        buf_.assign(kTaps, 0.0f);
        pos_ = kTaps / 2 - 1;
    }
    // All of `in` taken; what it gives is appended to `out`. step: input
    // samples per output sample (kStep, trimmed).
    void run(const int16_t* in, size_t n, double step, std::vector<int16_t>& out) {
        for (size_t i = 0; i < n; ++i) buf_.push_back(float(in[i]));
        // An output at pos_ reads buf_[i - 7 .. i + 8], i its whole part.
        while (true) {
            const size_t i = size_t(pos_);
            if (i + kTaps / 2 >= buf_.size()) break;
            const double f = (pos_ - double(i)) * kPhases;
            const int ph = int(f);
            const float t = float(f - ph);
            const float* a = table_[ph];
            const float* b = table_[ph + 1];
            const float* s = buf_.data() + i - (kTaps / 2 - 1);
            float v = 0;
            for (int k = 0; k < kTaps; ++k) v += s[k] * (a[k] + (b[k] - a[k]) * t);
            out.push_back(int16_t(v > 32767.0f ? 32767 : v < -32768.0f ? -32768 : std::lrintf(v)));
            pos_ += step;
        }
        // Keep what the next output still reads.
        const size_t keep_from = size_t(pos_) - (kTaps / 2 - 1);
        if (keep_from > 0) {
            buf_.erase(buf_.begin(), buf_.begin() + keep_from);
            pos_ -= double(keep_from);
        }
    }

private:
    float table_[kPhases + 1][kTaps];
    std::vector<float> buf_;
    double pos_ = 0;
};

}  // namespace sound
