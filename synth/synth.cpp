#include "synth/synth.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace sound {
namespace {

constexpr float kRate = Pcm::kRate;
constexpr float kTurn = 6.2831853f;

struct Dice {
    uint32_t s;
    float unit() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return float(s) * (1.0f / 2147483648.0f) - 1.0f; }   // -1 to 1
};

// A state-variable filter that stays put while its cutoff is moved.
struct Svf {
    float a = 0, b = 0, g = 0, k = 1, d = 1;
    void set(float hz, float q) {
        g = std::tan(3.14159265f * std::clamp(hz, 16.0f, 20000.0f) / kRate);
        k = 1 / q;
        d = 1 / (1 + g * (g + k));
    }
    void run(float in, float* low, float* band, float* high) {
        const float h = (in - (g + k) * a - b) * d, bp = g * h + a, lp = g * bp + b;
        a = g * h + bp;
        b = g * bp + lp;
        *low = lp; *band = bp * k; *high = h;
    }
    float as(Layer::Filter f, float in) {
        float l, m, h;
        run(in, &l, &m, &h);
        return f == Layer::kLow ? l : f == Layer::kHigh ? h : m;
    }
};

// The corner of a saw or a square rounded over two samples: no overtones folded back over the top.
float blep(float t, float dt) {
    if (t < dt) { t /= dt; return t + t - t * t - 1; }
    if (t > 1 - dt) { t = (t - 1) / dt; return t * t + t + t + 1; }
    return 0;
}

struct Partial { float ratio, gain, dies; };   // dies: so many times as fast as the layer
constexpr Partial kBellP[] = { { 1, 1, 1 }, { 2, .42f, 1.5f }, { 2.76f, .34f, 2.6f }, { 5.4f, .18f, 5 }, { 8.93f, .08f, 9 } };
constexpr Partial kGlassP[] = { { 1, 1, 1 }, { 2.32f, .30f, 2 }, { 4.25f, .24f, 3.4f }, { 6.63f, .14f, 6 }, { 9.38f, .07f, 9 } };

float slid(const Slide& s, float at) { return s.from == s.to || at <= 0 ? s.from : at >= 1 ? s.to : s.from * std::pow(s.to / s.from, at); }

void lay(const Layer& l, uint32_t dice, std::vector<float>& L, std::vector<float>& R) {
    const size_t from = size_t(l.at * kRate), n = size_t(l.length() * kRate);
    const int notes = std::max(1, l.n_notes), voices = std::clamp(l.voices, 1, Layer::kMostVoices);
    float share = l.level / std::sqrt(float(notes * voices));
    if (l.wave == Layer::kNoise && l.filter) {    // (as loud at its level with a narrow filter as with a wide one)
        const float mid = std::sqrt(l.cutoff.from * l.cutoff.to);
        const float left = l.filter == Layer::kLow ? mid : l.filter == Layer::kHigh ? 24000 - mid : mid / l.q;
        share *= std::min(6.0f, std::sqrt(24000 / left));
    }
    const float pitch_s = l.glide > 0 ? l.glide : l.length(), sweep_s = l.sweep > 0 ? l.sweep : l.length();
    const float die = l.decay > 0 ? 6.9078f / l.decay : 0;
    const float edge = std::min(0.004f, l.decay * 0.25f);
    const float drive = 1 + l.drive * l.drive * 24, undrive = l.drive > 0 ? 1 / std::tanh(std::min(3.0f, drive * 0.5f)) : 1;
    for (int note = 0; note < notes; note++)
        for (int v = 0; v < voices; v++) {
            Dice d{ dice + uint32_t(note * 977 + v * 7919 + 1) * 2654435761u | 1u };
            const float off = voices > 1 ? float(v) / float(voices - 1) * 2 - 1 : 0;   // -1 to 1
            const float up = std::exp2(((l.n_notes ? l.notes[note] : 0) + off * l.detune / 200) / 12);
            const float pan = std::clamp(l.pan + off * l.width, -1.0f, 1.0f);
            const float gl = share * std::sqrt((1 - pan) / 2) * 1.41421f, gr = share * std::sqrt((1 + pan) / 2) * 1.41421f;
            float phase = voices > 1 ? (d.unit() + 1) / 2 : 0, fm_phase = 0;
            std::array<float, 5> ph{};
            Svf f1, f2;
            float inc = 0, amp = 0, amp_step = 0, fm_amp = 0;
            const Partial* part = l.wave == Layer::kBell ? kBellP : kGlassP;
            std::array<float, 5> pa{};
            constexpr size_t kStep = 16;       // what moves slowly is worked out every so many samples
            const auto level_at = [&](float t) {
                if (t < l.attack) { const float a = t / l.attack; return l.swell ? a * a * a : a; }
                const float o = t - l.attack - l.hold;
                return o <= 0 ? 1.0f : std::exp(-o * die);
            };
            for (size_t i = 0; i < n; i++) {
                const float t = float(i) / kRate;
                if (i % kStep == 0) {
                    float hz = slid(l.hz, t / pitch_s) * up;
                    if (l.vibrato > 0) hz *= std::exp2(l.vibrato * std::sin(kTurn * l.vibrato_hz * t) / 12);
                    inc = std::min(hz / kRate, 0.45f);
                    float now = level_at(t), next = level_at(t + kStep / kRate);
                    if (l.tremolo > 0) {
                        const auto trem = [&](float s) { return 1 - l.tremolo * (0.5f - 0.5f * std::cos(kTurn * l.tremolo_hz * s)); };
                        now *= trem(t); next *= trem(t + kStep / kRate);
                    }
                    if (i == 0) amp = l.attack > 0 ? 0 : now;
                    amp_step = (next - amp) / kStep;
                    fm_amp = l.fm > 0 ? l.fm * (l.fm_decay > 0 ? std::exp(-t * 6.9078f / l.fm_decay) : 1) : 0;
                    if (l.filter) { const float c = slid(l.cutoff, t / sweep_s); f1.set(c, l.q); f2.set(c, 0.7f); }
                    if (l.wave == Layer::kBell || l.wave == Layer::kGlass)
                        for (size_t k = 0; k < 5; k++)
                            pa[k] = hz * part[k].ratio < 18000 ? part[k].gain * std::exp(-std::max(0.0f, t - l.attack - l.hold) * die * (part[k].dies - 1)) : 0;
                }
                float s = 0, p = phase;
                if (fm_amp > 0) {
                    fm_phase += inc * l.fm_ratio;
                    fm_phase -= std::floor(fm_phase);
                    p += fm_amp * std::sin(kTurn * fm_phase) / kTurn;
                    p -= std::floor(p);
                }
                switch (l.wave) {
                case Layer::kSine: s = std::sin(kTurn * p); break;
                case Layer::kTriangle: s = 4 * std::fabs(p - 0.5f) - 1; break;
                case Layer::kSaw: s = (2 * p - 1 - blep(p, inc)) * 0.7f; break;
                case Layer::kSquare: { const float q = p + 0.5f - std::floor(p + 0.5f); s = ((p < 0.5f ? 1 : -1) + blep(p, inc) - blep(q, inc)) * 0.6f; break; }
                case Layer::kNoise: s = d.unit(); break;
                default:
                    for (size_t k = 0; k < 5; k++) {
                        if (pa[k] <= 0) continue;
                        s += pa[k] * std::sin(kTurn * ph[k] + (fm_amp > 0 && k == 0 ? fm_amp * std::sin(kTurn * fm_phase) : 0));
                        ph[k] += inc * part[k].ratio;
                        ph[k] -= std::floor(ph[k]);
                    }
                    s *= 0.6f;
                }
                phase += inc;
                phase -= std::floor(phase);
                if (l.filter) s = l.filter == Layer::kBand ? f1.as(l.filter, s) : f2.as(l.filter, f1.as(l.filter, s));
                if (l.drive > 0) s = std::tanh(s * drive) * undrive * 0.7f;
                amp += amp_step;
                const float end = std::min(1.0f, (l.length() - t) / edge);
                s *= amp * end;
                L[from + i] += s * gl;
                R[from + i] += s * gr;
            }
        }
}

// A room: eight lines of delay fed into each other, each a little duller on every way round.
void room(std::vector<float>& L, std::vector<float>& R, float mix, float seconds, float tone) {
    static constexpr int kLen[8] = { 1433, 1601, 1867, 2053, 2251, 2399, 2617, 2797 };
    std::array<std::vector<float>, 8> line;
    std::array<size_t, 8> at{};
    std::array<float, 8> dull{}, back;
    const float soft = 1 - std::exp(-kTurn * tone / kRate);
    for (size_t k = 0; k < 8; k++) { line[k].assign(size_t(kLen[k]), 0); back[k] = std::pow(10.0f, -3 * float(kLen[k]) / kRate / seconds); }
    // It is spread out first (two short all-passes a side), so that a click comes back as a wash and not as clicks.
    struct Pass { std::vector<float> b; size_t i = 0; float run(float x) { const float y = b[i]; const float v = x + 0.62f * y; b[i] = v; i = (i + 1) % b.size(); return y - 0.62f * v; } };
    std::array<Pass, 6> ap;
    static constexpr int kAp[6] = { 241, 557, 811, 263, 601, 773 };
    for (size_t k = 0; k < 6; k++) ap[k].b.assign(size_t(kAp[k]), 0);
    const size_t pre = 480;                       // 10 ms before it answers
    std::vector<float> dl(pre, 0), dr(pre, 0);
    Svf ll, lr;                                   // (lows stay out of it: they would only blur)
    ll.set(220, 0.7f); lr.set(220, 0.7f);
    for (size_t i = 0; i < L.size(); i++) {
        const float il = dl[i % pre], ir = dr[i % pre];
        dl[i % pre] = ll.as(Layer::kHigh, L[i]); dr[i % pre] = lr.as(Layer::kHigh, R[i]);
        const float a = ap[2].run(ap[1].run(ap[0].run(il))), b = ap[5].run(ap[4].run(ap[3].run(ir)));
        std::array<float, 8> o;
        float sum = 0;
        for (size_t k = 0; k < 8; k++) {
            dull[k] += (line[k][at[k]] - dull[k]) * soft;
            o[k] = dull[k] * back[k];
            sum += o[k];
        }
        sum *= 0.25f;
        for (size_t k = 0; k < 8; k++) {
            line[k][at[k]] = o[k] - sum + (k & 1 ? b : a) * 0.5f;
            at[k] = (at[k] + 1) % line[k].size();
        }
        L[i] += mix * (o[0] + o[2] - o[4] + o[6]);
        R[i] += mix * (o[1] - o[3] + o[5] + o[7]);
    }
}

// How loud it is to an ear, by its loudest 60 ms: lows count for less, highs for a little more.
float loudness(const std::vector<float>& L, const std::vector<float>& R) {
    Svf hl, hr, tl, tr;
    hl.set(90, 0.6f); hr.set(90, 0.6f); tl.set(1700, 0.7f); tr.set(1700, 0.7f);
    float sum = 0, most = 0;
    const size_t w = 2880;
    std::vector<float> e(L.size());
    for (size_t i = 0; i < L.size(); i++) {
        const float a = hl.as(Layer::kHigh, L[i]), b = hr.as(Layer::kHigh, R[i]);
        const float x = a + 0.58f * tl.as(Layer::kHigh, a), y = b + 0.58f * tr.as(Layer::kHigh, b);
        e[i] = x * x + y * y;
        sum += e[i];
        if (i >= w) sum -= e[i - w];
        most = std::max(most, sum);
    }
    return std::sqrt(most / float(2 * w));
}

}  // namespace

float length(const Recipe& r) {
    float dry = 0;
    for (const Layer& l : r.layers) dry = std::max(dry, l.at + l.length());
    const float tail = std::max(r.room > 0 ? r.room_seconds : 0.0f, r.echo > 0 ? r.echo_seconds * 6 : 0.0f);
    return std::min(Recipe::kMostSeconds, r.seconds > 0 ? r.seconds : r.loop ? dry : dry + tail);
}

Pcm render(const Recipe& r, bool (*give_up)(void*), void* arg) {
    Pcm out;
    out.loop = r.loop;
    float dry = 0;
    for (const Layer& l : r.layers) dry = std::max(dry, l.at + l.length());
    if (r.layers.empty() || dry <= 0) return out;
    const float seam = r.loop ? std::min(0.5f, (r.seconds > 0 ? r.seconds : dry) * 0.25f) : 0;
    const float whole = length(r);
    const size_t n = size_t(whole * kRate), work = size_t((std::max(whole, std::min(dry, Recipe::kMostSeconds)) + seam + 0.02f) * kRate);
    std::vector<float> L(std::max(work, size_t((dry + 0.02f) * kRate)), 0.f), R(L.size(), 0.f);
    uint32_t dice = 0x9E3779B9u;
    for (const Layer& l : r.layers) {
        if (give_up && give_up(arg)) return Pcm();
        lay(l, dice += 0x61C88647u, L, R);
    }
    if (r.punch > 0) {                          // (a fast follower over a slow one: what is above it is an attack)
        float fast = 0, slow = 0;
        for (size_t i = 0; i < L.size(); i++) {
            const float x = std::max(std::fabs(L[i]), std::fabs(R[i]));
            fast += (x - fast) * (x > fast ? 0.08f : 0.0012f);
            slow += (x - slow) * (x > slow ? 0.0012f : 0.0012f);
            const float g = 1 + r.punch * std::clamp((fast - slow) / (fast + 1e-4f), 0.0f, 1.0f) * 1.2f;
            L[i] *= g; R[i] *= g;
        }
    }
    if (r.echo > 0) {
        const size_t d = std::max<size_t>(1, size_t(r.echo_seconds * kRate));
        float sl = 0, sr = 0;
        std::vector<float> el(L.size(), 0.f), er(L.size(), 0.f);
        for (size_t i = d; i < L.size(); i++) {   // (the left's comes back on the right, a little duller)
            sl += ((L[i - d] * 0.5f + R[i - d] * 0.5f) * r.echo + er[i - d] * r.echo - sl) * 0.45f;
            sr += (el[i - d] - sr) * 0.45f;
            el[i] = sl; er[i] = sr * 0.9f;
        }
        for (size_t i = 0; i < L.size(); i++) { L[i] += el[i]; R[i] += er[i]; }
    }
    if (give_up && give_up(arg)) return Pcm();
    if (r.room > 0) room(L, R, r.room, r.room_seconds, r.room_tone);
    // What no loudspeaker plays, and what sits still, is taken out.
    Svf hl, hr;
    hl.set(28, 0.7f); hr.set(28, 0.7f);
    for (size_t i = 0; i < L.size(); i++) { L[i] = hl.as(Layer::kHigh, L[i]); R[i] = hr.as(Layer::kHigh, R[i]); }
    if (r.loop) {                               // what is past the end goes under the beginning
        const size_t s = std::min(size_t(seam * kRate), L.size() - n);
        for (size_t i = 0; i < s; i++) {
            const float a = float(i) / float(s), in = std::sin(a * kTurn / 4), o = std::cos(a * kTurn / 4);
            L[i] = L[i] * in + L[n + i] * o;
            R[i] = R[i] * in + R[n + i] * o;
        }
    }
    L.resize(n); R.resize(n);
    const float loud = loudness(L, R);
    if (loud <= 0) return out;
    const float gain = r.volume * 0.30f / loud;   // (every recipe as loud as the next at the same volume)
    size_t end = n;
    if (!r.loop) {                              // the silence at its end is not kept
        while (end > 480 && std::fabs(L[end - 1]) * gain < 2e-4f && std::fabs(R[end - 1]) * gain < 2e-4f) end--;
    }
    out.lr.resize(end * 2);
    const auto held = [](float x) {             // straight up to half, and never over
        const float a = std::fabs(x);
        return a <= 0.5f ? x : std::copysign(0.5f + 0.47f * std::tanh((a - 0.5f) / 0.47f), x);
    };
    const size_t fade = std::min<size_t>(960, end / 8);
    for (size_t i = 0; i < end; i++) {
        const float f = !r.loop && end - i < fade ? float(end - i) / float(fade) : 1;
        out.lr[2 * i] = int16_t(std::lrintf(held(L[i] * gain) * f * 32767));
        out.lr[2 * i + 1] = int16_t(std::lrintf(held(R[i] * gain) * f * 32767));
    }
    return out;
}

}  // namespace sound
