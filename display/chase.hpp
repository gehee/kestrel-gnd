#pragma once
// Frame Mode EARLY FRAME: the scan-out chased. A picture goes up whole, but before its bottom half is decoded: at a vblank
// from which the scan-out reaches that half only once it is. Two ways:
//   head 0   only with its last slice here (Renderer::early_safe's own rule);
//   head > 0 up to that many us sooner, on a bet that the last slice comes as
//            the recent ones did. Lost, the screen shows for one refresh
//            whatever the buffer held below the first slice - so not after
//            too many lost, for a while, and only in step with the camera.
// Measured at 864p120 on 120 Hz (2026-12-29): head 3000 3 ms sooner than FULL
// FRAME, 1 picture in 400 lost; head 0 no gain to speak of.
// 720p100 on 100 Hz gains 2 ms on few bets; 1080p100 2.4, with more pictures
// skipped (up to 50 in 5 s against 3 to 9), why is not known.
// /tmp/kestrel-chase.conf "head_us [lost in 1000]" for tests.
// One thread (the renderer's) but for betting(). Header only: tools/test/chase_test.cpp.
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <vector>

namespace display {

struct ChaseConf {
    int head_us = 3000;        // -1: off
    int lost_permille = 20;    // more bets lost than this in 2 s: a pause. 1000: never one, not for kSteadyLost either
    bool operator==(const ChaseConf& o) const { return head_us == o.head_us && lost_permille == o.lost_permille; }
    // "head_us [lost_permille]"; anything else is off.
    static ChaseConf parse(const char* s) {
        ChaseConf c;
        c.head_us = -1;
        int h = -1, l = c.lost_permille;
        const int n = s ? std::sscanf(s, "%d %d", &h, &l) : 0;
        if (n < 1 || h < 0 || h > 8000) return c;
        c.head_us = h;
        if (n == 2 && l >= 0 && l <= 1000) c.lost_permille = l;
        return c;
    }
};

// When a picture counts as ready for the display lock, us: its last slice's
// time less the head start, but no sooner than lets the scan-out, reach_us
// from the vblank to the missing rows, find them decoded (done_us) margin_us
// before. The vblank comes commit_us after "ready" at the soonest.
inline uint64_t chase_ready_us(uint64_t last_in_us, uint64_t done_us, double head_us, double reach_us, double margin_us,
                               double commit_us) {
    const double soonest = double(done_us) + margin_us - reach_us - commit_us;
    const double r = std::min(double(last_in_us), std::max(double(last_in_us) - head_us, soonest));
    return r > 0 ? uint64_t(r) : 0;
}

class Chase {
public:
    static constexpr uint64_t kWindowUs = 2000000, kPauseUs = 5000000;
    static constexpr size_t kMinGaps = 60, kGaps = 256;
    static constexpr int kMinLost = 3;     // one or two in the window prove nothing
    // A steady loss under lost_permille, too: this many lost in 10 s are one
    // wrong picture a second to look at, whatever their share. A good link's
    // 1 in 400 at 120 fps is 3 in 10 s.
    static constexpr uint64_t kSteadyUs = 10000000;
    static constexpr int kSteadyLost = 10;
    // Paused again before kCalmUs of betting: twice as long each time, up to
    // kMaxPauseUs. A link that goes on losing is then hardly bet on.
    static constexpr uint64_t kCalmUs = 30000000, kMaxPauseUs = 80000000;

    void set(const ChaseConf& c) {
        if (c == conf_) return;
        conf_ = c;
        bets_.clear();
        lost_.clear();
        pause_until_ = 0;
        pause_us_ = 0;
        publish(0);
    }
    const ChaseConf& conf() const { return conf_; }

    // A picture's top decoded, and all of it: what the bottom usually takes.
    void top(uint64_t pts, uint64_t t_us) {
        tops_.push_back({pts, t_us});
        if (tops_.size() > 8) tops_.pop_front();
    }
    void whole(uint64_t pts, uint64_t t_us) {
        for (const Top& t : tops_) {
            if (t.pts != pts || t_us < t.t_us) continue;
            const uint32_t g = uint32_t(std::min<uint64_t>(t_us - t.t_us, 1000000));
            if (gaps_.size() < kGaps) gaps_.push_back(g); else gaps_[n_ % kGaps] = g;
            if (++n_ % 16 == 0 || !gap_) {
                std::vector<uint32_t> v(gaps_);
                std::sort(v.begin(), v.end());
                gap_ = v[std::min(v.size() - 1, v.size() / 2)];
            }
            return;
        }
    }
    // When a picture's bottom should be decoded, its last slice not here yet:
    // as long after its top as usual (the median), never sooner than a decode
    // from now. 0: no telling. The room for the late ones is in the vblank's
    // place already (chase_ready_us): asked for here again (a p95), every
    // uneven picture was refused, and a refusal is a picture skipped.
    uint64_t guess(uint64_t top_us, uint64_t now_us) const {
        return gaps_.size() < kMinGaps ? 0 : std::max(top_us + gap_, now_us + kDecodeUs);
    }

    // A bet's end: won, or lost (decoded late, or never).
    void bet(bool lost, uint64_t now_us) {
        bets_.push_back({now_us, lost});
        while (bets_.front().t_us + kWindowUs < now_us) bets_.pop_front();
        if (lost) lost_.push_back(now_us);
        while (!lost_.empty() && lost_.front() + kSteadyUs < now_us) lost_.pop_front();
        const int n = int(std::count_if(bets_.begin(), bets_.end(), [](const Bet& b) { return b.lost; }));
        const bool many = n >= kMinLost && n * 1000 > conf_.lost_permille * int(bets_.size());
        const bool steady = int(lost_.size()) >= kSteadyLost && conf_.lost_permille < 1000;
        if (many || steady) {
            const bool again = pause_us_ && now_us < pause_until_ + kCalmUs;
            pause_us_ = again ? std::min(pause_us_ * 2, kMaxPauseUs) : kPauseUs;
            pause_until_ = now_us + pause_us_;
            pauses_++;
            bets_.clear();
            lost_.clear();
        }
        publish(now_us);
    }
    // Bets taken now? publish() each pass keeps betting() for other threads.
    void publish(uint64_t now_us) { betting_.store(conf_.head_us > 0 && now_us >= pause_until_ && gaps_.size() >= kMinGaps, std::memory_order_relaxed); }
    bool betting() const { return betting_.load(std::memory_order_relaxed); }
    unsigned take_pauses() { const unsigned p = pauses_; pauses_ = 0; return p; }
    uint32_t gap_us() const { return gap_; }

private:
    static constexpr uint64_t kDecodeUs = 700;
    struct Top { uint64_t pts, t_us; };
    struct Bet { uint64_t t_us; bool lost; };
    ChaseConf conf_;
    std::deque<Top> tops_;
    std::vector<uint32_t> gaps_;
    size_t n_ = 0;
    uint32_t gap_ = 0;
    std::deque<Bet> bets_;
    std::deque<uint64_t> lost_;      // when each was lost, kSteadyUs back
    uint64_t pause_until_ = 0, pause_us_ = 0;   // the last pause's end and length
    unsigned pauses_ = 0;
    std::atomic<bool> betting_{false};
};

}  // namespace display
