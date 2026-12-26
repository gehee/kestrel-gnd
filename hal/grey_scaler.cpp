#include "hal/grey_scaler.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>

#include "hal/picture.hpp"

#ifdef USE_RGA
#include <fcntl.h>
#include <linux/dma-buf.h>
#include <linux/dma-heap.h>
#include <sys/ioctl.h>
#include <sys/mman.h>

#include "include/rga/im2d.hpp"

namespace hal {

namespace {
constexpr uint32_t kNv12 = 'N' | 'V' << 8 | '1' << 16 | (uint32_t)'2' << 24;   // DRM_FORMAT_NV12
constexpr uint32_t kJoined = 0x80000000u;   // RgaStripJoiner's pictures (their buf_epoch)
}  // namespace

GreyScaler::~GreyScaler() {
    forget();
    drop_buf();
}

// What the scaler writes into: it takes no ordinary memory on this board (it cannot map pages
// that lie apart), so a buffer of the system heap's, the cached kind, which the processor
// reads at its own speed.
void GreyScaler::drop_buf() {
    if (buf_h_) releasebuffer_handle(buf_h_);
    if (buf_) munmap(buf_, buf_len_);
    if (buf_fd_ >= 0) close(buf_fd_);
    buf_ = nullptr;
    buf_len_ = 0;
    buf_h_ = 0;
    buf_fd_ = -1;
}

bool GreyScaler::make_buf(size_t need) {
    drop_buf();
    const int heap = open("/dev/dma_heap/system", O_RDWR | O_CLOEXEC);
    if (heap < 0) return false;
    dma_heap_allocation_data a = {};
    a.len = need;
    a.fd_flags = O_RDWR | O_CLOEXEC;
    const int r = ioctl(heap, DMA_HEAP_IOCTL_ALLOC, &a);
    close(heap);
    if (r < 0) return false;
    buf_fd_ = (int)a.fd;
    void* m = mmap(nullptr, need, PROT_READ | PROT_WRITE, MAP_SHARED, buf_fd_, 0);
    if (m == MAP_FAILED) { close(buf_fd_); buf_fd_ = -1; return false; }
    buf_ = (uint8_t*)m;
    buf_len_ = need;
    buf_h_ = importbuffer_fd(buf_fd_, (int)need);   // (a handle on both sides, or on neither)
    return buf_h_ != 0;
}

void GreyScaler::forget() {
    for (const Import& i : imports_) releasebuffer_handle(i.handle);
    imports_.clear();
}

bool GreyScaler::shrink(const DecodedUnit& du, int w, int h, uint8_t* out) {
    if (off_ || !du.has_prime_fd || du.prime_fd < 0 || !du.pitches[0] || (du.buf_epoch & kJoined)) return false;
    if (du.drm_pixel_format && du.drm_pixel_format != kNv12) return false;
    if (w < 16 || h < 16 || (w & 1) || (h & 1) || (int)du.width < w || (int)du.height < h || (int)du.width > 16 * w || (int)du.height > 16 * h) return false;
    if (du.buf_epoch != epoch_ || imports_.size() > 32) {   // other buffers now: the numbers mean other memory
        forget();
        epoch_ = du.buf_epoch;
    }
    const int ver = du.offsets[1] >= du.pitches[0] * du.height ? (int)(du.offsets[1] / du.pitches[0]) : (int)du.height;
    uint32_t src_h = 0;
    for (const Import& i : imports_) if (i.fd == du.prime_fd) src_h = i.handle;
    if (!src_h) {
        src_h = importbuffer_fd(du.prime_fd, (int)(du.pitches[0] * ver * 3 / 2));
        if (src_h) imports_.push_back({ du.prime_fd, src_h });
    }
    // Written into whole pages of our own, the rows 16 wide at least a multiple.
    const int ws = (w + 15) & ~15;
    const size_t need = ((size_t)ws * h * 3 / 2 + 4095) & ~(size_t)4095;
    if (need > buf_len_ && !make_buf(need)) drop_buf();
    bool ok = src_h && buf_ && buf_h_;
    if (ok) {
        rga_buffer_t src = wrapbuffer_handle(src_h, (int)du.width, (int)du.height, RK_FORMAT_YCbCr_420_SP, (int)du.pitches[0], ver);
        const im_rect sr = { 0, 0, (int)du.width, (int)du.height }, dr = { 0, 0, w, h }, nr = {};
        rga_buffer_t none = {};
        ok = false;
        for (int grey = grey_ < 0 ? 1 : grey_; grey >= 0 && !ok; grey--) {
            rga_buffer_t dst = wrapbuffer_handle(buf_h_, w, h, grey ? RK_FORMAT_YCbCr_400 : RK_FORMAT_YCbCr_420_SP, ws, h);
            const IM_STATUS st = improcess(src, dst, none, sr, dr, nr, IM_SYNC);
            ok = st == IM_STATUS_SUCCESS || st == IM_STATUS_NOERROR;
            if (ok && grey_ != grey) {
                grey_ = grey;
                printf("grey scaler: %ux%u to %dx%d in RGA, written as %s\n", du.width, du.height, w, h, grey ? "grey" : "NV12");
            }
            if (grey_ >= 0) break;   // (the other way is tried only until one has worked)
        }
    }
    if (!ok) {
        if (++fails_ >= 3) {
            off_ = true;
            printf("grey scaler: RGA cannot shrink the decoder's pictures: read by the processor instead\n");
        }
        return false;
    }
    fails_ = 0;
    dma_buf_sync sy = { DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ };
    ioctl(buf_fd_, DMA_BUF_IOCTL_SYNC, &sy);
    for (int y = 0; y < h; y++) std::memcpy(out + (size_t)y * w, buf_ + (size_t)y * ws, (size_t)w);
    sy.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ;
    ioctl(buf_fd_, DMA_BUF_IOCTL_SYNC, &sy);
    return true;
}

}  // namespace hal

#else   // no RGA in this build

namespace hal {
GreyScaler::~GreyScaler() {}
void GreyScaler::forget() {}
void GreyScaler::drop_buf() {}
bool GreyScaler::make_buf(size_t) { return false; }
bool GreyScaler::shrink(const DecodedUnit&, int, int, uint8_t*) { return false; }
}  // namespace hal

#endif
