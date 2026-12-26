#pragma once
// A decoded picture's luma, shrunk, in memory the processor reads at its own speed.
//
// The decoder's pictures are in memory that is slow to read from the processor (the AR
// tracker's 480x270 copy took 12 ms of copying rows out, 28 ms for twice that size). The
// Rockchip's scaler (RGA) reads it as fast as the display does and writes the small picture
// into memory of the ordinary, cached kind. Where there is none, or it cannot, shrink() says no and the caller
// reads the rows itself.
#include <cstddef>
#include <cstdint>
#include <vector>

struct DecodedUnit;

namespace hal {

class GreyScaler {
public:
    ~GreyScaler();
    // du's luma (NV12, by its prime fd) as w x h bytes at out. False: not done, out is not
    // to be used. Not for pictures joined from strips (their joining uses the scaler for
    // every strip, and the picture on the screen must not wait behind this).
    bool shrink(const DecodedUnit& du, int w, int h, uint8_t* out);

private:
    struct Import { int fd; uint32_t handle; };
    std::vector<Import> imports_;
    uint32_t epoch_ = 0;
    uint8_t* buf_ = nullptr;      // what the scaler writes (a buffer of the system heap's), mapped
    int buf_fd_ = -1;
    size_t buf_len_ = 0;
    uint32_t buf_h_ = 0;          // its handle with the scaler
    int grey_ = -1;               // it writes grey alone (1), or needs NV12 (0); -1: not tried
    int fails_ = 0;
    bool off_ = false;
    void forget();
    void drop_buf();
    bool make_buf(size_t need);
};

}  // namespace hal
