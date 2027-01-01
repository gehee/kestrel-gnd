#include "sound/live_sound.hpp"

#include "base/scheduling_helper.hpp"
#include "sound/game_sound.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <pthread.h>
#include <unistd.h>

namespace sound {

namespace {
constexpr long ms_frames(int ms) { return long(PcmSink::kRate) * ms / 1000; }
uint64_t steady_us() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return uint64_t(t.tv_sec) * 1000000u + uint64_t(t.tv_nsec) / 1000u;
}
}  // namespace

// ---- in: the radio's thread ----------------------------------------------------------------

void LivePlayer::push(const dvr::rec::AudioMsg& m) {
    if (m.codec != 3 || !m.samples || m.codes.empty()) return;
    // A number that goes back is a new capture on the air unit: its encoder
    // started again, so this decoder does. A jump ahead is sound the link
    // lost: nothing is put in its place, the cushion's silence covers it.
    const int32_t gap = numbered_ ? int32_t(m.first - next_sample_) : 0;
    if (gap < 0) g726_.reset();
    if (gap > 0) in_lost_.fetch_add(uint64_t(gap), std::memory_order_relaxed);
    pcm_.resize(m.samples);
    const size_t n = g726_.decode(m.codes.data(), m.codes.size(), pcm_.data());
    next_sample_ = m.first + uint32_t(n);
    numbered_ = true;
    in_msgs_.fetch_add(1, std::memory_order_relaxed);
    in_samples_.fetch_add(n, std::memory_order_relaxed);
    const uint32_t head = head_.load(std::memory_order_relaxed);
    const uint32_t room = kRing - (head - tail_.load(std::memory_order_acquire));
    const uint32_t take = uint32_t(std::min<size_t>(n, room));
    for (uint32_t i = 0; i < take; ++i) ring_[(head + i) % kRing] = pcm_[i];
    head_.store(head + take, std::memory_order_release);
    if (take < n) in_overflow_.fetch_add(n - take, std::memory_order_relaxed);
}

// ---- out: the player's thread --------------------------------------------------------------

void LivePlayer::silence(long frames) {
    if (frames <= 0) return;
    stereo_.assign(size_t(frames) * PcmSink::kChannels, 0);
    const long w = sink_.write(stereo_.data(), size_t(frames));
    if (w > 0) stats_.silence += uint64_t(w);
}

long LivePlayer::out(const int16_t* mono, size_t n) {
    stereo_.resize(n * PcmSink::kChannels);
    for (size_t i = 0; i < n; ++i)
        for (int c = 0; c < PcmSink::kChannels; ++c) stereo_[i * PcmSink::kChannels + c] = mono[i];
    return sink_.write(stereo_.data(), n);
}

void LivePlayer::tick(bool on, uint64_t now_us) {
    // What came since the last tick, whatever happens to it.
    in_.clear();
    {
        const uint32_t tail = tail_.load(std::memory_order_relaxed);
        const uint32_t n = head_.load(std::memory_order_acquire) - tail;
        in_.resize(n);
        for (uint32_t i = 0; i < n; ++i) in_[i] = ring_[(tail + i) % kRing];
        tail_.store(tail + n, std::memory_order_release);
    }
    stats_.msgs = in_msgs_.load(std::memory_order_relaxed);
    stats_.samples = in_samples_.load(std::memory_order_relaxed);
    stats_.lost = in_lost_.load(std::memory_order_relaxed);
    stats_.overflow = in_overflow_.load(std::memory_order_relaxed);

    // How much of the last second's sound came, in whole slices of 100 ms:
    // a link that carries it in pieces is muted, one whole second brings it back.
    {
        const uint64_t at = now_us / 100000;
        bool turned = false;
        if (at - slice_at_ >= uint64_t(kSlices)) {
            for (auto& s : slice_) s = 0;
            slice_at_ = at;
            turned = true;
        }
        while (slice_at_ < at) {
            slice_[++slice_at_ % kSlices] = 0;
            turned = true;
        }
        slice_[at % kSlices] += uint32_t(in_.size());
        if (turned) {
            uint32_t got = 0;
            for (int i = 1; i < kSlices; ++i) got += slice_[(at + uint64_t(i)) % kSlices];   // all but the one being filled
            stats_.came = int(got * 100 / kInRate);
            if (!muted_ && stats_.came < kMuteUnder) {
                muted_ = true;
                ++stats_.mutes;
                if (on) printf("sound: HDMI sound muted - %d%% of the last second's sound came\n", stats_.came);
            } else if (muted_ && stats_.came >= kPlayOver) {
                muted_ = false;
                if (on && stats_.mutes) printf("sound: HDMI sound back - the last second's came whole\n");
            }
        }
        stats_.muted = muted_;
    }

    if (!on) {
        if (was_on_) {
            sink_.close();
            printf("sound: HDMI sound off\n");
        }
        was_on_ = false;
        stats_.delay = -1;
        return;
    }
    if (!was_on_) {
        was_on_ = true;
        retry_us_ = 0;
    }
    if (!sink_.is_open()) {
        // Not there, or the screen took it away (a mode change): again each second.
        if (retry_us_ && now_us - retry_us_ < 1000000) return;
        retry_us_ = now_us ? now_us : 1;
        if (!sink_.open()) return;
        resampler_.reset();
        playing_ = false;
        avg_delay_ = 0;
        trim_ = drift_;
    }

    const long target = ms_frames(target_ms_);
    long delay = sink_.delay();
    if (delay < 0) {
        // It stopped (it ran dry before a tick came): started again, the
        // cushion put back below.
        if (!sink_.restart()) {
            sink_.close();
            return;
        }
        delay = 0;
    }

    if (muted_ || in_.empty()) {
        // Nothing to play: the output is kept running on silence.
        if (delay < ms_frames(kLowMs)) {
            if (playing_) {
                // The cushion ran out under sound that was playing.
                ++stats_.dry;
                ran_out_us_ = now_us ? now_us : 1;
                ran_out_since_ = true;
            }
            silence(target - delay);
            playing_ = false;
            trim_ = drift_;
        }
        if (muted_) {
            playing_ = false;
            ran_out_us_ = 0;
        }
        stats_.delay = sink_.delay();
        stats_.trim = trim_;
        stats_.target_ms = target_ms_;
        return;
    }

    long goal = target;
    if (!playing_) {
        // Sound again. Pictures were only late if it is back this soon:
        // the cushion was too short for them.
        if (ran_out_us_ && now_us - ran_out_us_ < uint64_t(kJitterMs) * 1000 && target_ms_ < kMaxMs) {
            target_ms_ = std::min(kMaxMs, target_ms_ + kGrowMs);
            goal = ms_frames(target_ms_);
        }
        ran_out_us_ = 0;
        resampler_.reset();
    }
    mono_.clear();
    resampler_.run(in_.data(), in_.size(), Resampler::kStep * (1.0 + trim_), mono_);
    const bool first = !playing_;
    if (!playing_) {
        // On a full cushion, and in over a few ms.
        if (delay < goal) {
            silence(goal - delay);
            delay = goal;
        }
        playing_ = true;
        fade_ = ms_frames(kFadeMs);
    } else if (low_seen_ < 0 || delay < low_seen_) {
        low_seen_ = delay;
    }
    for (size_t i = 0; i < mono_.size() && fade_ > 0; ++i, --fade_)
        mono_[i] = int16_t(long(mono_[i]) * (ms_frames(kFadeMs) - fade_) / ms_frames(kFadeMs));
    // Sound that came late in a burst: the excess over the target goes, its
    // oldest part, or the cushion would stay that long.
    size_t from = 0;
    const long after = delay + long(mono_.size());
    if (after > goal + ms_frames(kSlackMs)) {
        from = size_t(std::min<long>(long(mono_.size()), after - goal));
        stats_.dropped += from;
    }
    const size_t n = mono_.size() - from;
    const long w = n ? out(mono_.data() + from, n) : 0;
    if (w < 0) {
        sink_.close();
        return;
    }
    stats_.played += uint64_t(w);
    if (size_t(w) < n) stats_.dropped += n - size_t(w);

    // The cushion towards its target, slowly: measured as each write leaves
    // it, which is half a message over what it averages.
    // What is over is played off a little faster; what stays over is the two
    // clocks' drift, learnt and kept (drift_), so the cushion sits on its
    // target and not beside it.
    const long now_delay = delay + w;
    if (first) avg_delay_ = double(now_delay);
    else avg_delay_ += (double(now_delay) - avg_delay_) * 0.02;
    const double over_s = (avg_delay_ - double(goal) - double(w) / 2) / PcmSink::kRate;
    const double dt = first || !ctl_us_ ? 0.0 : std::min(0.1, double(now_us - ctl_us_) * 1e-6);
    ctl_us_ = now_us;
    drift_ = std::clamp(drift_ + 0.01 * over_s * dt, -kMaxTrim, kMaxTrim);
    trim_ = std::clamp(0.2 * over_s + drift_, -kMaxTrim, kMaxTrim);

    // Each ten seconds: a cushion that never came near running out is
    // longer than these pictures need.
    if (!review_us_) review_us_ = now_us;
    if (now_us - review_us_ >= 10000000) {
        if (!ran_out_since_ && low_seen_ - ms_frames(kLowMs) > ms_frames(8) && target_ms_ > kMinMs)
            target_ms_ = std::max(kMinMs, target_ms_ - 2);
        stats_.low = low_seen_;
        review_us_ = now_us;
        ran_out_since_ = false;
        low_seen_ = -1;
    }
    stats_.delay = now_delay;
    stats_.trim = trim_;
    stats_.target_ms = target_ms_;
}

// ---- the receiver's one player -------------------------------------------------------------

LiveSound::LiveSound() : pcm_(GameSound::instance().live()) {}

LiveSound& LiveSound::instance() {
    static LiveSound s;
    return s;
}

bool LiveSound::available() {
    static const bool have = !HdmiPcm::find_device().empty();
    return have;
}

void LiveSound::start() {
    if (thread_.joinable() || !available()) return;
    quit_ = false;
    thread_ = std::thread(&LiveSound::run, this);
    running_ = true;
}

void LiveSound::stop() {
    running_ = false;
    quit_ = true;
    if (thread_.joinable()) thread_.join();
}

void LiveSound::on_suffix_sei(const uint8_t* nal, size_t len, uint64_t) {
    if (!wants_sound() || len < 24 || !memmem(nal, std::min<size_t>(len, 64), dvr::rec::kAudioUuid, 16)) return;
    msgs_.clear();
    if (!dvr::rec::parse_audio_sei(nal, len, msgs_)) return;
    for (const auto& m : msgs_) player_.push(m);
}

void LiveSound::run() {
    // Above the ordinary threads: a tick that comes late is a gap in the sound.
    SchedulingHelper::set_thread_params_max_realtime("live_sound", 12);
    uint64_t said_us = 0;
    bool said_error = false;
    LivePlayer::Stats last{};
    while (!quit_) {
        const bool on = on_.load();
        if (on) GameSound::instance().run();   // (the output's own thread: not before anything is to be heard)
        const uint64_t now = steady_us();
        player_.tick(on, now);
        if (on && !pcm_.is_open()) {
            if (!said_error && !pcm_.error().empty()) printf("sound: HDMI sound not playing: %s\n", pcm_.error().c_str());
            said_error = true;
        } else {
            said_error = false;
        }
        if (on && pcm_.is_open() && now - said_us >= 10000000) {
            const LivePlayer::Stats s = player_.stats();
            if (said_us)
                printf("sound: HDMI in 10 s: %llu messages, %llu samples in (%llu lost on the way, %llu late for the player), "
                       "%.2f s played, %.0f ms dropped, %.2f s of silence, ran out %llu times, muted %llu times%s; "
                       "cushion %ld ms of %d (least %ld), trim %+.2f%%\n",
                       (unsigned long long)(s.msgs - last.msgs), (unsigned long long)(s.samples - last.samples),
                       (unsigned long long)(s.lost - last.lost), (unsigned long long)(s.overflow - last.overflow),
                       double(s.played - last.played) / PcmSink::kRate,
                       double(s.dropped - last.dropped) * 1000.0 / PcmSink::kRate,
                       double(s.silence - last.silence) / PcmSink::kRate, (unsigned long long)(s.dry - last.dry),
                       (unsigned long long)(s.mutes - last.mutes), s.muted ? " (muted now)" : "",
                       s.delay < 0 ? -1 : s.delay * 1000 / PcmSink::kRate, s.target_ms,
                       s.low < 0 ? -1 : s.low * 1000 / PcmSink::kRate, s.trim * 100.0);
            last = s;
            said_us = now;
        }
        if (!on) said_us = 0;
        usleep(on ? 2000 : 100000);
    }
    player_.tick(false, steady_us());
}

}  // namespace sound
