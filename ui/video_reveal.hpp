#pragma once
// The idle screen giving way to the live picture, as every receiver does it:
// when the zoom into the picture starts, how long it runs, its curves, and when
// the idle screen comes back. Each engine draws it its own way - the VRX Pro's
// GLES in hud/hud_idle.cpp and hud/osd_images.cpp, the AR9311s' LVGL in
// ui_lvgl/view.cpp - from these.
#include "base/no_signal.hpp"
#include <algorithm>
#include <atomic>
#include <cstdint>

namespace kestrel_ui {

class VideoReveal {
public:
    // Background: the idle screen (its artwork or background video) over the
    // video plane. Transition: the zoom into the picture. Live: the picture.
    enum class State { Background, Transition, Live };
    VideoReveal() = default;
    // Copied with the model it belongs to (a snapshot: no thread is feeding
    // the copy).
    VideoReveal(const VideoReveal& other) { *this = other; }
    VideoReveal& operator=(const VideoReveal& other) {
        state_.store(other.state()); last_picture_us_.store(other.last_picture_us());
        wait_us_ = other.wait_us_; start_us_ = other.start_us_; waited_us_ = other.waited_us_;
        idle_return_ = other.idle_return_; timed_out_ = other.timed_out_; had_clean_ = other.had_clean_;
        return *this;
    }
    static constexpr uint64_t kDurationUs = 450000;
    // The first connection's zoom waits for a decent picture: a link comes up
    // on 5 MHz and widens from there, and its first second or two of video (a
    // Mbit/s or so) is a smear the zoom would land on. Decoding goes on under
    // the idle screen; the zoom starts once the video runs above kRevealMbps -
    // or 2 below the Max Bitrate cap when that is lower - or kTimeoutUs after
    // the first clean picture if it never does.
    static constexpr float kRevealMbps = 5.0f;
    static constexpr uint64_t kTimeoutUs = 5000000;
    // Pictures stopping this long before the zoom start the wait over.
    static constexpr uint64_t kWaitResetUs = 1500000;

    enum class Edge { None, Waiting, Started };
    // A picture decoded (clean: a keyframe, or the first picture a decoder
    // gives, which follows one); mbps the video's rate now, cap_kbps the Max
    // Bitrate cap (0: AUTO, none). Started: the zoom begins with this picture.
    // From the thread that sees the pictures; tick() from the one that draws -
    // the caller keeps the two apart (one lock, or one thread). Where taking
    // that lock for every picture costs too much, seen() alone will do while
    // the state is not Background: it only stamps the picture.
    void seen(uint64_t now) { last_picture_us_.store(now, std::memory_order_relaxed); }
    // any_rate: a picture good from the first (the analog receiver's: it has
    // no bitrate to wait for).
    Edge picture(uint64_t now, bool clean, float mbps, int cap_kbps, bool any_rate = false) {
        const uint64_t previous = last_picture_us_.exchange(now, std::memory_order_relaxed);
        if (state() != State::Background) return Edge::None;
        if (wait_us_ && previous && now - previous > kWaitResetUs) wait_us_ = 0;
        Edge edge = Edge::None;
        // Only the first clean picture counts: it says the decoder has something
        // to build on, and it keeps that through a silence. An air unit on
        // intra refresh sends no other keyframe unless it is asked, and a radio
        // link that comes back by itself within a second or two asks for none:
        // waiting for one kept the idle screen over good video in flight, for
        // as long as the link held (2026-12-30).
        if (clean) had_clean_ = true;
        if (had_clean_ && !wait_us_) { wait_us_ = now; edge = Edge::Waiting; }
        // Back from No Signal's idle screen the link was up already: the first
        // picture brings the picture in, with no wait for the rate. What the
        // silence cost it is painted over within one refresh, about as long as
        // the zoom takes.
        const bool good = idle_return_ || any_rate || mbps > reveal_mbps(cap_kbps);
        if (wait_us_ && (good || now - wait_us_ >= kTimeoutUs)) {
            waited_us_ = now - wait_us_;
            timed_out_ = !good;
            start_us_ = now;
            idle_return_ = false;
            state_.store(State::Transition, std::memory_order_release);
            return Edge::Started;
        }
        return edge;
    }
    // Each drawn frame: the zoom's progress, and DISPLAY > No Signal IDLE
    // SCREEN (no_signal_idle) taking the idle screen back once the picture has
    // been gone for base::kNoSignalIdleAfterUs. True when that happens.
    bool tick(uint64_t now, bool no_signal_idle) {
        if (state() == State::Transition && now >= start_us_ + kDurationUs)
            state_.store(State::Live, std::memory_order_release);
        const uint64_t last = last_picture_us_.load(std::memory_order_relaxed);
        if (no_signal_idle && state() != State::Background && last && now > last &&
            now - last >= base::kNoSignalIdleAfterUs) {
            state_.store(State::Background, std::memory_order_release);
            wait_us_ = 0;
            idle_return_ = true;
            return true;
        }
        return false;
    }
    // Back to the idle screen now, whatever the pictures (the analog
    // receiver's lock lost: it says so before the pictures stop). True when
    // that changes anything; the next picture zooms in at once.
    bool to_idle() {
        if (state() == State::Background) return false;
        state_.store(State::Background, std::memory_order_release);
        wait_us_ = 0;
        idle_return_ = true;
        return true;
    }
    State state() const { return state_.load(std::memory_order_acquire); }
    // Already on the picture, as of `now` (screenshots, tests and benches
    // that start on live video).
    void assume_live(uint64_t now) { state_.store(State::Live); last_picture_us_.store(now); wait_us_ = 0; idle_return_ = false; had_clean_ = true; }
    // The zoom's progress, 0 to 1 (1 once live, 0 before).
    float progress(uint64_t now) const {
        switch (state()) {
        case State::Background: return 0;
        case State::Live: return 1;
        default: return now <= start_us_ ? 0.0f : std::min(1.0f, float(now - start_us_) / float(kDurationUs));
        }
    }
    // The idle picture's size, from 1 to 9 times, and opacity, gone by t = 0.86:
    // both follow t squared, slow at first, then fast.
    static float zoom(float t) { return 1.0f + t * t * 8.0f; }
    static float alpha(float t) { return std::max(0.0f, 1.0f - t * t * 1.35f); }
    static float reveal_mbps(int cap_kbps) {
        return cap_kbps > 0 ? std::min(kRevealMbps, cap_kbps / 1000.0f - 2.0f) : kRevealMbps;
    }
    // For the log: how long the last zoom waited, and whether it gave up on the rate.
    uint64_t waited_us() const { return waited_us_; }
    bool timed_out() const { return timed_out_; }
    uint64_t last_picture_us() const { return last_picture_us_.load(std::memory_order_relaxed); }

private:
    std::atomic<State> state_{State::Background};
    std::atomic<uint64_t> last_picture_us_{0};
    uint64_t wait_us_ = 0, start_us_ = 0, waited_us_ = 0;
    bool idle_return_ = false, timed_out_ = false;
    bool had_clean_ = false;   // a clean picture seen since the start
};

}  // namespace kestrel_ui
