#include "synth/wav.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace sound {
namespace {

uint32_t le(const std::string& f, size_t at, int n) {
    uint32_t v = 0;
    for (int i = 0; i < n; i++) v |= uint32_t(uint8_t(f[at + size_t(i)])) << (8 * i);
    return v;
}

constexpr int kStep[89] = { 7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190,
                            209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499,
                            2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350,
                            22385, 24623, 27086, 29794, 32767 };
constexpr int kIndex[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };

struct Adpcm {
    int v = 0, i = 0;
    int16_t next(int n) {
        const int s = kStep[i];
        const int d = (s >> 3) + (n & 1 ? s >> 2 : 0) + (n & 2 ? s >> 1 : 0) + (n & 4 ? s : 0);
        v = std::clamp(n & 8 ? v - d : v + d, -32768, 32767);
        i = std::clamp(i + kIndex[n & 7], 0, 88);
        return int16_t(v);
    }
};

}  // namespace

bool read_wav(const std::string& f, WavInfo* out, std::string* why) {
    const auto bad = [&](const std::string& s) { if (why) *why = s; return false; };
    if (f.size() < 44 || f.compare(0, 4, "RIFF") || f.compare(8, 4, "WAVE")) return bad("it is not a .wav");
    WavInfo w;
    int bits = 0, kind = 0;
    bool have = false;
    for (size_t at = 12; at + 8 <= f.size();) {
        const size_t n = le(f, at + 4, 4), body = at + 8;
        if (!f.compare(at, 4, "fmt ")) {
            if (n < 16 || body + n > f.size()) return bad("its head is cut short");
            kind = int(le(f, body, 2));
            w.channels = int(le(f, body + 2, 2));
            w.rate = int(le(f, body + 4, 4));
            w.block = int(le(f, body + 12, 2));
            bits = int(le(f, body + 14, 2));
            if (kind == 0xfffe && n >= 26) kind = int(le(f, body + 24, 2));   // (the longer head: the kind is in it)
            have = true;
        } else if (!f.compare(at, 4, "data")) {
            w.data = body;
            w.bytes = std::min(n, f.size() - body);
            break;
        }
        if (n > f.size() - body) break;
        at = body + n + (n & 1);
    }
    if (!have) return bad("its head is cut short");
    if (kind != 1 && kind != 0x11) return bad("it is neither 16-bit samples nor IMA ADPCM");
    w.adpcm = kind == 0x11;
    if (w.channels < 1 || w.channels > 2) return bad("it has " + std::to_string(w.channels) + " channels: one or two");
    if (w.rate < 8000 || w.rate > 48000) return bad("it has " + std::to_string(w.rate) + " samples a second: 8000 to 48000");
    if (!w.adpcm && bits != 16) return bad("it has " + std::to_string(bits) + "-bit samples: 16-bit, or IMA ADPCM");
    if (w.adpcm) {
        const int head = 4 * w.channels;
        if (bits != 4 || w.block <= head || (w.block - head) % head) return bad("its ADPCM blocks are not whole");
        w.per_block = (w.block - head) * 2 / w.channels + 1;
        const size_t rest = w.bytes % size_t(w.block);     // (a last block that is not full: its whole groups)
        w.frames = w.bytes / size_t(w.block) * size_t(w.per_block);
        if (rest > size_t(head)) w.frames += (rest - size_t(head)) / size_t(head) * 8 + 1;
    } else w.frames = w.bytes / size_t(2 * w.channels);
    if (!w.frames) return bad("there is no sound in it");
    *out = w;
    return true;
}

bool write_wav(const std::string& path, const Pcm& p) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const uint32_t bytes = uint32_t(p.lr.size() * 2), rate = Pcm::kRate;
    const uint32_t head[11] = { 0x46464952, 36 + bytes, 0x45564157, 0x20746d66, 16, 2u << 16 | 1, rate, rate * 4, 16u << 16 | 4, 0x61746164, bytes };
    const bool ok = std::fwrite(head, 4, 11, f) == 11 && std::fwrite(p.lr.data(), 2, p.lr.size(), f) == p.lr.size();
    return std::fclose(f) == 0 && ok;
}

Pcm decode_wav(const std::string& f, const WavInfo& w) {
    std::vector<int16_t> lr(w.frames * 2);
    const auto put = [&](size_t i, int c, int16_t v) {
        if (i >= w.frames) return;
        if (w.channels == 1) lr[2 * i] = lr[2 * i + 1] = v;
        else lr[2 * i + size_t(c)] = v;
    };
    if (!w.adpcm) {
        for (size_t i = 0; i < w.frames; i++)
            for (int c = 0; c < w.channels; c++) put(i, c, int16_t(le(f, w.data + (i * size_t(w.channels) + size_t(c)) * 2, 2)));
    } else {
        const size_t head = size_t(4 * w.channels);
        for (size_t b = 0, i0 = 0; b + head <= w.bytes && i0 < w.frames; b += size_t(w.block), i0 += size_t(w.per_block)) {
            const size_t end = std::min(b + size_t(w.block), w.bytes);
            Adpcm a[2];
            for (int c = 0; c < w.channels; c++) {
                a[c].v = int16_t(le(f, w.data + b + size_t(4 * c), 2));
                a[c].i = std::min<int>(uint8_t(f[w.data + b + size_t(4 * c) + 2]), 88);
                put(i0, c, int16_t(a[c].v));
            }
            size_t i = i0 + 1;
            for (size_t g = b + head; g + head <= end; g += head, i += 8)
                for (int c = 0; c < w.channels; c++)
                    for (size_t k = 0; k < 8; k++) {
                        const int by = uint8_t(f[w.data + g + size_t(4 * c) + k / 2]);
                        put(i + k, c, a[c].next(k & 1 ? by >> 4 : by & 15));
                    }
        }
    }
    Pcm p;
    if (w.rate == Pcm::kRate) { p.lr = std::move(lr); return p; }
    // Up to 48 kHz through a windowed sinc, 16 samples wide.
    const double step = double(w.rate) / Pcm::kRate;
    const size_t n = size_t(double(w.frames) / step);
    static constexpr int kTaps = 16, kPhases = 128;
    static const std::vector<float> table = [] {
        std::vector<float> t(size_t((kPhases + 1) * kTaps));
        for (int ph = 0; ph <= kPhases; ph++) {
            double sum = 0;
            for (int k = 0; k < kTaps; k++) {
                const double x = k - (kTaps / 2 - 1) - double(ph) / kPhases;
                const double s = (std::fabs(x) < 1e-9 ? 1 : std::sin(M_PI * x) / (M_PI * x)) * (0.5 + 0.5 * std::cos(M_PI * x / (kTaps / 2)));
                t[size_t(ph * kTaps + k)] = float(s);
                sum += s;
            }
            for (int k = 0; k < kTaps; k++) t[size_t(ph * kTaps + k)] /= float(sum);
        }
        return t;
    }();
    p.lr.resize(n * 2);
    for (size_t i = 0; i < n; i++) {
        const double at = double(i) * step;
        const long from = long(at) - (kTaps / 2 - 1);
        const float* t = &table[size_t(std::lround((at - std::floor(at)) * kPhases) * kTaps)];
        float s[2] = { 0, 0 };
        for (int k = 0; k < kTaps; k++) {
            const long q = std::clamp<long>(from + k, 0, long(w.frames) - 1);
            s[0] += t[k] * lr[size_t(2 * q)];
            s[1] += t[k] * lr[size_t(2 * q + 1)];
        }
        for (int c = 0; c < 2; c++) p.lr[2 * i + size_t(c)] = int16_t(std::lround(std::clamp(s[c], -32768.f, 32767.f)));
    }
    return p;
}

}  // namespace sound
