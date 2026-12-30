#pragma once
// A sound output the live player writes to: 48 kHz, two channels, 16 bits,
// interleaved. PcmSink is what the player sees (a test has its own);
// HdmiPcm is the box's HDMI sound device, through the kernel's own sound
// interface (/dev/snd, <sound/asound.h>) - fpvOS's images carry no sound
// library, and this needs none.
#include <cstddef>
#include <cstdint>
#include <string>

namespace sound {

struct PcmSink {
    static constexpr int kRate = 48000, kChannels = 2;
    virtual ~PcmSink() = default;
    virtual bool open() = 0;            // false: not now, ask again later
    virtual void close() = 0;
    virtual bool is_open() const = 0;
    // Frames written and not played yet. Negative: it stopped (it ran dry,
    // or the screen went) - restart() before more is written.
    virtual long delay() = 0;
    virtual bool restart() = 0;
    // Frames taken, fewer than n when it is full; negative on an error.
    virtual long write(const int16_t* frames, size_t n) = 0;
    virtual long buffer_frames() const = 0;
};

class HdmiPcm : public PcmSink {
public:
    ~HdmiPcm() override { close(); }
    // The HDMI sound card's playback device, "" where the box has none.
    static std::string find_device();
    bool open() override;
    void close() override;
    bool is_open() const override { return fd_ >= 0; }
    long delay() override;
    bool restart() override;
    long write(const int16_t* frames, size_t n) override;
    long buffer_frames() const override { return buffer_; }
    const std::string& error() const { return error_; }   // why the last open() failed

private:
    int fd_ = -1;
    long buffer_ = 0, period_ = 0;
    std::string error_;
};

}  // namespace sound
