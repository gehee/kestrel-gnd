#pragma once
// The radio's video, forwarded as it lands to a pair of goggles on the VRX's
// USB network (or its WiFi) that decode it themselves - DJI Goggles 2 running
// HaloOS. Nothing is decoded or encoded again here: each H.265 slice goes on
// unchanged the moment the radio hands it over, so the goggles see the air
// unit's own stream one USB hop later.
//
// Idle until goggles say hello: a "VRXC" datagram to UDP 5701 (HELLO, or IDR
// for a keyframe). Then every slice goes to the address the hello came from,
// in datagrams of at most kMaxPayload bytes, each after a 24-byte VRX1 header:
//
//   u32 magic 'VRX1'  u16 header length (24)  u8 codec (1 H.264, 2 H.265)
//   u8 flags (1 keyframe, 2 the picture's first datagram, 4 its last)
//   u32 picture number  u32 payload length  u64 time (us, this box's clock)
//
// all little-endian. A picture's datagrams share its number; a keyframe has
// the stream's VPS/SPS/PPS in front of its first slice. The goggles repeat
// HELLO every second; three seconds without one and the forwarding stops.
// While it runs the air unit is asked for whole pictures (needs_stream: a
// picture in strips is no one stream).
//
// Called on the radio thread only; it never blocks it (a non-blocking socket,
// a datagram the kernel has no room for is dropped and counted).
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

#include <netinet/in.h>

#include "base/bus.hpp"
#include "base/video_codec.hpp"

namespace radio {

class VideoForward : public bus::VideoSink {
public:
    static constexpr uint16_t kHelloPort = 5701;     // goggles -> here
    static constexpr size_t kMaxPayload = 1400;      // one datagram's video, under a 1500-byte MTU
    static constexpr uint64_t kIdleUs = 3000000;     // no HELLO for this long: stopped
    static constexpr uint32_t kMagic = 0x31585256;   // "VRX1"
    static constexpr uint32_t kCmdMagic = 0x43585256;  // "VRXC"
    enum Cmd : uint8_t { kHello = 0, kIdr = 1 };
    enum Flag : uint8_t { kKey = 1, kFirst = 2, kLast = 4 };

    // port: where the hellos come (0: an ephemeral one, for the tests).
    explicit VideoForward(VideoCodec codec, uint16_t port = kHelloPort);
    ~VideoForward() override;
    VideoForward(const VideoForward&) = delete;
    VideoForward& operator=(const VideoForward&) = delete;

    void on_slice(const bus::SliceView& s) override;
    void on_picture(const bus::PictureRef& pic) override;
    void on_parameter_sets(const std::vector<std::vector<uint8_t>>& ps) override;
    bool take_keyframe_request() override { return keyframe_wanted_.exchange(false); }
    bool needs_stream() const override { return active(); }

    // Reads the hellos waiting (also done on each picture's first slice).
    void poll();
    bool active() const;
    uint16_t port() const { return port_; }

    struct Stats { uint64_t pictures, datagrams, bytes, dropped, keyframes_asked; };
    Stats stats() const { return {pictures_, datagrams_, bytes_, dropped_, keyframes_asked_}; }

private:
    void send(const uint8_t* data, size_t len, uint8_t flags, bool last);
    void end_picture();   // its last datagram, if its last slice did not say so
    void report(uint64_t now);

    const VideoCodec codec_;
    int fd_ = -1;
    uint16_t port_ = 0;
    sockaddr_in goggles_{};
    bool have_goggles_ = false;
    uint64_t last_hello_us_ = 0;
    std::vector<uint8_t> param_sets_;      // Annex-B, VPS then SPS then PPS
    std::atomic<bool> keyframe_wanted_{false};

    // The picture going out.
    const bus::PictureBuf* pic_ = nullptr;
    uint32_t pic_no_ = 0;
    uint64_t pic_us_ = 0;
    bool pic_key_ = false;
    bool pic_first_ = false;               // its first datagram still to go
    bool pic_open_ = false;                // its last datagram still to go
    bool pic_skip_ = false;                // joined in the middle: not sent

    uint64_t pictures_ = 0, datagrams_ = 0, bytes_ = 0, dropped_ = 0, keyframes_asked_ = 0;
    uint64_t report_us_ = 0, report_pictures_ = 0, report_bytes_ = 0, report_dropped_ = 0;
};

}  // namespace radio
