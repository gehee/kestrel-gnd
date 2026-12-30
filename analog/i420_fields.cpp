#include "analog/i420_fields.hpp"

#include "analog/picture_i420.hpp"
#include "base/scheduling_helper.hpp"
#include "base/time_util.h"

#include <drm/drm.h>
#include <drm/drm_fourcc.h>
#include <drm/drm_mode.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>

namespace analog {
namespace {
constexpr int kMaxLines = 320;   // more than a field has (PAL's 313)
}  // namespace

I420Fields::~I420Fields() { stop(); }

// Dumb buffers of the display's, made on a file of our own, kept by their
// mapping and their dma-buf once it is closed.
bool I420Fields::make_buffers() {
    const int fd = open(card_.c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0) { fprintf(stderr, "analog: %s: %s\n", card_.c_str(), strerror(errno)); return false; }
    bool ok = true;
    for (auto& b : bufs_) {
        drm_mode_create_dumb c = {};
        c.width = i420::kW;
        c.height = i420::kH * 3 / 2;
        c.bpp = 8;
        ok = ioctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &c) == 0 && c.pitch == uint32_t(i420::kW);
        if (!ok) break;
        drm_mode_map_dumb mq = {};
        mq.handle = c.handle;
        drm_prime_handle ph = {};
        ph.handle = c.handle;
        ph.flags = DRM_CLOEXEC | DRM_RDWR;
        ok = ioctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &mq) == 0 && ioctl(fd, DRM_IOCTL_PRIME_HANDLE_TO_FD, &ph) == 0;
        if (!ok) break;
        b.fd = ph.fd;
        void* p = mmap(nullptr, c.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, off_t(mq.offset));
        ok = p != MAP_FAILED;
        if (!ok) break;
        b.map = static_cast<uint8_t*>(p);
        b.size = c.size;
        b.wide = false;
        b.token = std::make_shared<int>(0);
        i420::black(b.map);
    }
    if (!ok) fprintf(stderr, "analog: picture buffers: %s\n", strerror(errno));
    close(fd);
    if (!ok) free_buffers();
    return ok;
}

void I420Fields::free_buffers() {
    for (auto& b : bufs_) {
        if (b.map) munmap(b.map, b.size);
        if (b.fd >= 0) close(b.fd);
        b = Buffer();
    }
    last_ = -1;
}

bool I420Fields::start(std::shared_ptr<hal::FrameSink> sink) {
    stop();
    if (!sink || !make_buffers()) return false;
    sink_ = std::move(sink);
    waiting_ = converting_ = reading_ = false;
    quit_ = false;
    thread_ = std::thread([this] { run(); });
    return true;
}

void I420Fields::stop() {
    if (thread_.joinable()) {
        {
            std::lock_guard<std::mutex> l(m_);
            quit_ = true;
        }
        wake_.notify_all();
        thread_.join();
    }
    if (sink_) sink_->request_flush();
    sink_.reset();
    free_buffers();
    waiting_ = reading_ = false;
}

void I420Fields::read(bool on) {
    std::unique_lock<std::mutex> l(m_);
    reading_ = on;
    if (on) return;
    waiting_ = false;
    idle_.wait(l, [this] { return !converting_; });
}

void I420Fields::field(const uint8_t* luma, const uint8_t* chroma, int lines, int first, int rows, bool flip, int aspect) {
    if (!luma || !chroma || std::min(lines, kMaxLines) <= first) return;
    {
        std::lock_guard<std::mutex> l(m_);
        if (!reading_) return;
        field_ = {luma, chroma, std::min(lines, kMaxLines), first, rows, aspect, flip, get_time_us()};
        waiting_ = true;   // (one still waiting is replaced: the newest is shown)
    }
    wake_.notify_one();
}

void I420Fields::run() {
    // As the radio's thread in HD: above the screen's, below the engine's.
    SchedulingHelper::set_thread_params_max_realtime("analog-i420", 20);
    std::unique_lock<std::mutex> l(m_);
    while (true) {
        wake_.wait(l, [this] { return quit_ || waiting_; });
        if (quit_) return;
        const Field f = field_;
        waiting_ = false;
        converting_ = true;
        l.unlock();
        show(f);
        l.lock();
        converting_ = false;
        idle_.notify_all();
    }
}

void I420Fields::show(const Field& f) {
    int n = -1;
    for (int i = 0; i < int(bufs_.size()) && n < 0; i++)
        if (i != last_ && bufs_[size_t(i)].token.use_count() == 1) n = i;
    if (n < 0) return;   // every buffer still on its way: this field is dropped
    Buffer& b = bufs_[size_t(n)];
    i420::convert(b.map, {f.luma, f.chroma, f.lines, f.first, f.rows, f.flip, f.aspect}, b.wide);
    b.wide = f.aspect != 0;
    auto du = std::make_shared<DecodedUnit>();
    du->pts = ++seq_;
    du->width = i420::kW;
    du->height = i420::kH;
    du->recv_ts = du->dec_start_ts = f.in_us;
    du->dec_end_ts = get_time_us();
    du->tx_encode_delay_us = 0;
    du->tx_processing_delay_us = kAirUnknown;   // (the camera's and the VTX's own: not known)
    du->is_keyframe = true;
    du->frame_ref = b.token;
    du->drm_pixel_format = DRM_FORMAT_YUV420;
    du->pitches[0] = i420::kW;
    du->pitches[1] = du->pitches[2] = i420::kW / 2;
    du->offsets[1] = i420::kU;
    du->offsets[2] = i420::kV;
    du->has_prime_fd = true;
    du->prime_fd = b.fd;
    du->buf_epoch = 0xA0A0u;
    memset(du->data, 0, sizeof du->data);
    memset(du->linesize, 0, sizeof du->linesize);
    last_ = n;
    made_.fetch_add(1, std::memory_order_relaxed);
    sink_->queue_frame(du);
}

}  // namespace analog
