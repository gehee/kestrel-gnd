#include "sound/output.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace sound {

namespace {
int16_t whole(float v) { return int16_t(std::lrintf(std::clamp(v * 32768.0f, -32768.0f, 32767.0f))); }
}  // namespace

// ---- the stream that is heard with the games ---------------------------------------------------

bool Output::Input::open() {
    if (!wanted_) drop();
    wanted_ = true;
    return o_.open_;
}

// What waits here, and not what the device still has of it: the device is kept playing whatever comes
// (tick), so counted with it this never looks empty - and who fills it (sound/live_sound) has to see it
// run out, to put silence under a gap and to learn how long a cushion late pictures need.
long Output::Input::delay() {
    if (!is_open()) return -1;
    return long(head_.load(std::memory_order_relaxed) - tail_.load(std::memory_order_acquire));
}

long Output::Input::write(const int16_t* frames, size_t n) {
    if (!is_open()) return -1;
    const uint32_t head = head_.load(std::memory_order_relaxed);
    const uint32_t take = uint32_t(std::min<size_t>(n, kRing - (head - tail_.load(std::memory_order_acquire))));
    for (uint32_t i = 0; i < take; i++) {
        const size_t at = size_t((head + i) % kRing) * 2;
        ring_[at] = frames[2 * i];
        ring_[at + 1] = frames[2 * i + 1];
    }
    head_.store(head + take, std::memory_order_release);
    return long(take);
}

bool Output::Input::mix(float* lr, int16_t* exact, size_t frames) {
    const uint32_t tail = tail_.load(std::memory_order_relaxed);
    const size_t have = std::min<size_t>(frames, head_.load(std::memory_order_acquire) - tail);
    for (size_t i = 0; i < have; i++) {
        const size_t at = size_t((tail + i) % kRing) * 2;
        if (exact) { exact[2 * i] = ring_[at]; exact[2 * i + 1] = ring_[at + 1]; }
        else { lr[2 * i] += ring_[at] * (1.0f / 32768); lr[2 * i + 1] += ring_[at + 1] * (1.0f / 32768); }
        if (i + 1 == have) { last_[0] = ring_[at]; last_[1] = ring_[at + 1]; }
    }
    for (size_t i = have; i < frames; i++)      // (it ran out: no step down to nothing)
        for (size_t c = 0; c < 2; c++) {
            last_[c] *= 0.93f;
            if (std::fabs(last_[c]) < 1) last_[c] = 0;
            if (exact) exact[2 * i + c] = int16_t(last_[c]);
            else lr[2 * i + c] += last_[c] * (1.0f / 32768);
        }
    tail_.store(tail + uint32_t(have), std::memory_order_release);
    return have > 0;
}

// ---- in ----------------------------------------------------------------------------------------

bool Output::post(const base::SoundList& l, uint64_t now_us) {
    alive_us_ = now_us;
    uint32_t head = cmd_head_.load(std::memory_order_relaxed);
    bool all = true;
    for (const base::SoundCmd& c : l) {
        if (head - cmd_tail_.load(std::memory_order_acquire) >= kCmds) { all = false; break; }
        cmd_[head % kCmds] = c;
        cmd_head_.store(++head, std::memory_order_release);
    }
    return all;
}

void Output::hush(uint64_t until_us) {
    uint64_t was = hush_us_;
    while (was < until_us && !hush_us_.compare_exchange_weak(was, until_us)) {}
}

void Output::bank(std::shared_ptr<const SoundBank> b, std::shared_ptr<const SoundBank> backup) {
    std::shared_ptr<const SoundBank> was[2];      // (freed here)
    std::lock_guard<std::mutex> l(slot_mu_);
    was[0].swap(slot_[0]);
    was[1].swap(slot_[1]);
    slot_[0] = std::move(b);
    slot_[1] = std::move(backup);
    slot_full_ = true;
}

void Output::free_old() {
    std::shared_ptr<const SoundBank> was[2];
    std::lock_guard<std::mutex> l(slot_mu_);
    was[0].swap(gone_[0]);
    was[1].swap(gone_[1]);
}

// ---- out ---------------------------------------------------------------------------------------

void Output::shut() {
    if (dev_.is_open()) dev_.close();
    open_ = false;
    wrote_ = false;
    gain_ = 0;
    voices_.drop_once();                          // (what goes round goes on when there is a device again)
}

void Output::close() { shut(); }

void Output::block(uint64_t now_us, size_t n) {
    std::memset(mix_, 0, n * 2 * sizeof(float));
    const bool game = voices_.mix(mix_, n);
    // SOUNDS, an alarm, a picture that stands still: eased over the block, so none of it clicks.
    const uint64_t alive = alive_us_;
    const bool quiet = now_us < hush_us_ || (now_us > alive + uint64_t(kStillMs) * 1000 && !(sample_us_ && now_us < sample_us_ + 2000000));
    const float ms = float(n) * 1000 / PcmSink::kRate;
    const float duck = std::clamp(duck_ + (quiet ? -ms / kDuckMs : ms / kBackMs), 0.0f, 1.0f);
    const float vol = volume_, gain = gain_ + std::clamp(vol - gain_, -ms / 20, ms / 20);
    if (!game) {
        duck_ = duck;
        gain_ = gain;
        limit_ = std::min(1.0f, limit_ + ms / 200);
        live_.mix(nullptr, out_, n);              // (nothing of a game's: the stream as it is, to the bit)
        return;
    }
    float peak = 0;
    const float g0 = gain_ * duck_, dg = (gain * duck - g0) / float(n);
    for (size_t i = 0; i < n; i++)
        for (size_t c = 0; c < 2; c++) {
            float& v = mix_[2 * i + c];
            v *= g0 + dg * float(i);
            peak = std::max(peak, std::fabs(v));
        }
    duck_ = duck;
    gain_ = gain;
    // Too much at once is turned down as a whole, and comes back slowly; what is over even so is rounded off.
    const float to = std::min(peak > 0.85f ? 0.85f / peak : 1.0f, limit_ + ms / 200);
    const float l0 = limit_, dl = (to - limit_) / float(n);
    for (size_t i = 0; i < n * 2; i++) {
        float v = mix_[i] * (l0 + dl * float(i / 2));
        const float a = std::fabs(v);
        if (a > 0.8f) v = std::copysign(0.8f + 0.19f * std::tanh((a - 0.8f) / 0.19f), v);
        mix_[i] = v;
    }
    limit_ = to;
    stats_.limited = std::min(stats_.limited, to);
    live_.mix(mix_, nullptr, n);
    for (size_t i = 0; i < n * 2; i++) out_[i] = whole(mix_[i]);
}

void Output::run_all() {
    for (uint32_t tail = cmd_tail_.load(std::memory_order_relaxed), head = cmd_head_.load(std::memory_order_acquire); tail != head;) {
        voices_.run(cmd_[tail % kCmds]);
        cmd_tail_.store(++tail, std::memory_order_release);
    }
}

// Nobody hears it: what is played once is gone, what goes round is begun when there is a device.
void Output::settle_all() {
    base::SoundList l;
    uint32_t tail = cmd_tail_.load(std::memory_order_relaxed);
    const uint32_t head = cmd_head_.load(std::memory_order_acquire);
    if (tail == head) return;
    for (; tail != head; tail++) l.add(cmd_[tail % kCmds]);
    cmd_tail_.store(tail, std::memory_order_release);
    l.settle();
    for (const base::SoundCmd& c : l) voices_.run(c);
}

bool Output::tick(uint64_t now_us) {
    const uint64_t alive = alive_us_;
    // (SOUNDS stepped through OFF does not let go of it: a screen is silent for a moment each time it opens)
    if (volume_ > 0) loud_us_ = now_us;
    const uint64_t leave = uint64_t(kLeaveMs) * 1000;
    const bool game = loud_us_ && now_us < loud_us_ + leave && alive && now_us < alive + leave;
    const bool want = game || live_.wanted_;
    // Another game's sounds, and what is done with. Not waited for: next time, then. (What was said before it came is
    // of the ones before.)
    if (slot_mu_.try_lock()) {
        if (slot_full_) {
            slot_full_ = false;
            if (open_) run_all(); else settle_all();
            voices_.bank(std::move(slot_[0]), std::move(slot_[1]));
        }
        if (voices_.has_old() && !gone_[0] && !gone_[1]) voices_.take_old(&gone_[0], &gone_[1]);
        slot_mu_.unlock();
    }
    if (!want || !open_) {
        settle_all();
        if (voices_.changing()) { float none[kBlock * 2] = {}; voices_.mix(none, kBlock); }
    }
    if (!want) {
        if (open_ || dev_.is_open()) shut();
        retry_us_ = 0;
        sample_ = false;
        return false;
    }
    if (!dev_.is_open()) {
        open_ = false;
        if (retry_us_ && now_us - retry_us_ < 1000000) return true;
        retry_us_ = now_us ? now_us : 1;
        if (!dev_.open()) return true;
        live_.drop();
        wrote_ = false;
        opened_us_ = now_us;
    }
    long d = dev_.delay();
    if (d < 0) {
        // It ran dry before this came (or had nothing yet).
        if (wrote_) {
            stats_.dry++;
            queue_ = std::min<long>(kMostQueueMs * PcmSink::kRate / 1000, queue_ + 2 * PcmSink::kRate / 1000);
        }
        if (!dev_.restart()) { shut(); return true; }
        d = 0;
    }
    open_ = true;
    while (d < queue_) {
        run_all();
        if (sample_ && voices_.knows("point") && now_us >= opened_us_ + uint64_t(kWakeMs) * 1000) {
            sample_ = false;
            sample_us_ = now_us;
            if (!voices_.playing() && now_us >= hush_us_) duck_ = 1;   // (nothing sounds: whole from its first sample)
            base::SoundCmd c;
            c.call("point");
            voices_.run(c);
        }
        const size_t n = size_t(std::min<long>(long(kBlock), queue_ - d));
        block(now_us, n);
        const long w = dev_.write(out_, n);
        if (w < 0) { shut(); return true; }
        stats_.blocks++;
        d += w;
        wrote_ = true;
        if (w < long(n)) break;
    }
    stats_.queue_ms = int(queue_ * 1000 / PcmSink::kRate);
    stats_.voices = voices_.playing();
    return true;
}

}  // namespace sound
