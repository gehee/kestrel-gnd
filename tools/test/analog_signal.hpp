#pragma once
// A made-up analog video signal as the radio's DMA stream hands it to the fast
// decoder (aaf.h: mode 59, 'AAD1'): a camera's NTSC bars on an FM carrier, the
// receiver's noise, 22.4 MS/s read every 24 radio cycles in bursts of 8, and
// the gain that keeps the reads' size. After AnalogAscention's
// engine/tests/aaf_test.c, with tables to run many times faster than the air.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

class AnalogSignal {
public:
    static constexpr int kReads = 2016;                                  // a unit's
    static constexpr size_t kFrame = 78 + 4 * kReads;
    static constexpr double kFrameS = 2.0 * 2270 * 24 / 400e6;           // a frame on air

    bool on = true;        // false: the receiver's noise alone
    double cn_db = 20;     // carrier to noise

    // off_mhz: how far the carrier is from where the receiver is tuned.
    explicit AnalogSignal(double off_mhz = 0) : noise_(1 << 20), step_(kTwoFrames), cos_(4096) {
        for (int i = 0; i < 4096; i++) cos_[i] = (float)std::cos(2 * M_PI * i / 4096);
        for (auto& v : noise_) v = (float)(std::sqrt(-2 * std::log(rnd() + 1e-12)) * std::cos(2 * M_PI * rnd()));
        for (size_t i = noise_.size() - 1; i; i--) noise_[i] = (noise_[i] + noise_[i - 1]) * (float)M_SQRT1_2;   // (its channel filter)
        double before = 0;
        for (int i = 0; i < kTwoFrames; i++) {
            const double ire = camera(i / kRate);
            step_[i] = (float)((0.6e6 - 1.88e6 / 40 * ((ire + before) / 2 + 40) + off_mhz * 1e6) / kRate);
            before = ire;
        }
        at_ = (int)(rnd() * kTwoFrames);
    }
    void frame(uint8_t* f) {
        const double n = on ? std::pow(10, -cn_db / 10) : 1, whole = 45 / std::sqrt(n + (on ? 1 : 0));
        const float a = on ? (float)whole : 0, b = (float)(whole * std::sqrt(n / 2));
        const uint32_t two = 2 * kReads, start = (uint32_t)(pos_ / 7);
        memset(f, 0, 78);
        memcpy(f, "AAD1", 4); memcpy(f + 4, &seq_, 4); memcpy(f + 8, &two, 4); memcpy(f + 16, &start, 4);
        f[24] = 59; f[27] = 5;
        seq_++;
        for (int u = 0; u < 2; u++) {
            uint8_t* q = f + 78 + 2 * kReads * u;
            for (int i = 0; i < kReads; i++) {
                const int64_t at = pos_ + 168 * (int64_t)(i + i / 8), s = at / 125;   // (1/7 radio cycles; native samples)
                if (i == 8) {
                    const uint16_t r = 8;
                    const uint32_t mc = (uint32_t)(at / 7);
                    memcpy(f + (u ? 54 : 44), &r, 2); memcpy(f + (u ? 50 : 46), &mc, 4);
                }
                for (; done_ <= s; done_++) {
                    phase_ += step_[at_];
                    if (++at_ == kTwoFrames) at_ = 0;
                }
                phase_ -= std::floor(phase_);
                const int p = (int)(phase_ * 4096);
                if (!(s >> 18 == block_)) { block_ = s >> 18; ni_ = (uint32_t)(rnd() * 1e6); nq_ = (uint32_t)(rnd() * 1e6); }
                const uint32_t m = (uint32_t)noise_.size() - 1;
                q[2 * i] = byte(a * cos_[p & 4095] + b * noise_[(ni_ + (uint32_t)s) & m]);
                q[2 * i + 1] = byte(a * cos_[(p + 3072) & 4095] + b * noise_[(nq_ + (uint32_t)s) & m]);
            }
            pos_ += 168 * (int64_t)(kReads - 1 + (kReads - 1) / 8 + 4);
        }
    }
    // Frames on air that nobody reads.
    void skip(int frames) {
        seq_ += (uint32_t)frames;
        pos_ += (int64_t)frames * 2 * 168 * (kReads - 1 + (kReads - 1) / 8 + 4);
        for (const int64_t s = pos_ / 125; done_ < s; done_++) {
            phase_ += step_[at_];
            if (++at_ == kTwoFrames) at_ = 0;
        }
    }

private:
    static constexpr double kRate = 22.4e6, kLine = 286 / 4.5e6, kSc = 3579545.45;
    static constexpr int kTwoFrames = (int)(1050 * kLine * kRate + 0.5);   // (the colour's phase comes round in two)
    static uint8_t byte(float v) { return (uint8_t)(int8_t)(int)(std::max(-128.0f, std::min(127.0f, v)) + (v < 0 ? -0.5f : 0.5f)); }
    double rnd() { rng_ ^= rng_ << 13; rng_ ^= rng_ >> 7; rng_ ^= rng_ << 17; return (double)(rng_ >> 11) / 9007199254740992.0; }
    // The composite signal in IRE: sync -40, white 100.
    static double camera(double t) {
        const int half = (int)(t / (kLine / 2)), h = half % 525;
        const double in_half = t - half * (kLine / 2), l = std::fmod(t, kLine);
        if (h < 18) return in_half < (h >= 6 && h < 12 ? kLine / 2 - 4.7e-6 : 2.3e-6) ? -40 : 0;
        if (l < 4.7e-6) return (half & 1) ? 0 : -40;
        if (l >= 5.3e-6 && l < 7.8e-6) return 20 * std::sin(2 * M_PI * kSc * t);
        if (h < 42 || l < 10.9e-6 || l > 62e-6) return 0;
        static const double bar[7] = {77, 69, 56, 48, 36, 28, 15};
        const int b = (int)((l - 10.9e-6) / 51.2e-6 * 7);
        return bar[b] + (b ? 25 * std::sin(2 * M_PI * kSc * t + b) : 0);
    }
    uint64_t rng_ = 88172645463325252ull;
    std::vector<float> noise_, step_, cos_;
    int at_ = 0;
    double phase_ = 0;
    int64_t pos_ = 7000, done_ = 0, block_ = -1;
    uint32_t seq_ = 0, ni_ = 0, nq_ = 0;
};
