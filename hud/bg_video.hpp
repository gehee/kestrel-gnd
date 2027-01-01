#pragma once
#include <stdint.h>
#include <pthread.h>
#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include "render/canvas.hpp"

// Forward declarations only - including the decoder headers here would
// create an include cycle (vdec -> renderer.hpp -> osd.hpp -> bg_video.hpp).
class Vdec;
namespace hal { class Scanout; }

// Metadata for a hardware-decoded frame that lives in VPU memory (DRM_PRIME).
// The shared_ptr `ref` keeps the AVFrame (and thus the DRM fd) alive.
struct BgDrmFrame {
    int      fd        = -1;
    int      width     = 0,  height    = 0;
    uint32_t stride_y  = 0,  stride_uv = 0;
    uint32_t offset_uv = 0;
    uint64_t modifier  = 0;
    uint32_t drm_fmt   = 0;   // DRM_FORMAT_NV12 etc.
    double   at_s      = -1;  // the picture's own time in the file; below 0: not known
    std::shared_ptr<void> ref; // keeps AVFrame alive so fd stays valid
    bool valid = false;
};

// Looping background video player.
// Decodes an MP4/video in a background thread using the best available
// decoder (h264_rkmpp on RK3588).
//
// Two frame delivery paths, selected automatically:
//   DRM path  (the HAL's hardware decoder, where it has one):
//     get_latest_drm_frame() — returns VPU DMA-BUF metadata for zero-copy
//     EGL import by the caller; no CPU pixel copy.
//   CPU path  (software decoder fallback):
//     upload_latest_frame()  — the BGRA data into an image of the canvas.
class BgVideoPlayer {
public:
    // `dev` is needed to construct the hardware decoder (DRM buffer
    // allocation). The decoder feeds frames back through a sink into the same
    // zero-copy DRM path (get_latest_drm_frame) the GL/OSD layer already uses.
    //
    // `loop` is the idle background: it wraps round at the end and runs at its
    // own frame rate. Without it the player is a recording player (the gallery):
    // it plays once at the recording's own pace, can pause and seek, and stops
    // on the last picture.
    BgVideoPlayer(const char* path, std::shared_ptr<hal::Scanout> dev, bool loop = true);
    ~BgVideoPlayer();

    void start();
    void stop();

    // Fired by decode thread each time a new frame is ready — drives OSD wakeup.
    std::function<void()> on_new_frame;

    // --- DRM / zero-copy path (hardware decoder) ---
    bool is_drm() const { return is_drm_; }
    // Returns true and fills `out` when a new DRM frame is available.
    // `out.ref` keeps the AVFrame alive; safe to drop after eglCreateImageKHR.
    bool get_latest_drm_frame(BgDrmFrame& out);

    // --- CPU / BGRA path (software decoder fallback) ---
    // The HUD's thread: the latest decoded BGRA frame into `image`.
    bool upload_latest_frame(render::Canvas& canvas, render::ImageId image);

    int width()  const { return w_; }
    int height() const { return h_; }

    // --- Recording playback (loop == false) ---
    // The recording's length, when the caller knows it better than the container.
    void set_duration_ms(int ms) { duration_ms_ = ms; }
    void set_paused(bool p) { paused_ = p; }
    // Jump by `delta_ms` from where playback is (negative: back). INT_MIN/2 and
    // below is "to the start". Takes effect on the feed thread.
    void seek_by_ms(int delta_ms) { seek_delta_ms_ += delta_ms; }
    // The picture time of the last access unit fed to the decoder.
    int  position_ms() const { return (int)pos_ms_; }
    // The last picture has been fed (a seek clears it).
    bool ended() const { return ended_; }
    // A seek has been asked for and not taken up yet; `ended()` is stale until it is.
    bool seek_pending() const { return seek_delta_ms_ != 0; }
    // Decoded pictures delivered so far; 0 until the first one lands.
    uint64_t frames() const { return frames_; }

private:
    static void* thread_func(void* arg);
    void decode_loop();

    std::string path_;
    const bool loop_;
    std::atomic<bool> running_{false};   // true while the feed/demux loop runs
    std::atomic<bool> vdec_stop_{false}; // VdecRK::run_frame stop signal (true = stop)
    // start() and stop() come from the HUD's thread and the keys' thread. started_
    // says thread_ is there to join: running_ alone did not, since the loop clears
    // it itself when it ends early, and stop() then returned with the thread still
    // tearing down - and the gallery freed the player under it.
    std::mutex ctl_mu_;
    bool started_ = false;             // under ctl_mu_
    pthread_t thread_;                 // feed/demux thread (decode_loop)
    pthread_t vdec_thread_ = 0;        // VdecRK::run_frame output thread
    pthread_mutex_t mu_;

    // Direct MPP hardware decoder (created in decode_loop once the codec is
    // known). Reuses the same path as the live FPV feed; its output is routed
    // to front_drm_ via a frame sink instead of the video plane.
    std::shared_ptr<hal::Scanout> dev_;
    std::unique_ptr<Vdec> vdec_;   // the HAL's background decoder

    // DRM double-buffer (hardware path)
    BgDrmFrame front_drm_, back_drm_;
    bool is_drm_ = false;

    // CPU double-buffer (software path)
    uint8_t* front_ = nullptr;
    uint8_t* back_  = nullptr;

    bool new_frame_ = false;
    // The pictures' own times: the decoder is given a number for each, that never starts over.
    static constexpr int kTimes = 256;
    std::array<double, kTimes> times_{};   // under mu_
    int w_ = 0, h_ = 0;

    std::atomic<bool> paused_{false};
    std::atomic<bool> ended_{false};
    std::atomic<int>  seek_delta_ms_{0};
    std::atomic<int>  pos_ms_{0};
    std::atomic<int>  duration_ms_{0};
    std::atomic<uint64_t> frames_{0};
};
