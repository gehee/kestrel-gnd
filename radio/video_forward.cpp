#include "radio/video_forward.hpp"

#include <algorithm>
#include <arpa/inet.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

namespace radio {
namespace {

uint64_t now_us() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}

void put16(uint8_t* p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
void put32(uint8_t* p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }
void put64(uint8_t* p, uint64_t v) { for (int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (8 * i)); }
uint32_t get32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

// The NAL type of a parameter set kept Annex-B (after its start code).
int nal_type(const std::vector<uint8_t>& n, VideoCodec codec) {
    size_t i = 0;
    while (i < n.size() && n[i] == 0) i++;
    if (i + 1 >= n.size()) return -1;   // i is the start code's 1
    const uint8_t b = n[i + 1];
    return codec == VideoCodec::H265 ? (b >> 1) & 0x3f : b & 0x1f;
}

constexpr size_t kHeader = 24;

}  // namespace

VideoForward::VideoForward(VideoCodec codec, uint16_t port) : codec_(codec) {
    fd_ = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd_ < 0) {
        printf("video forward: no socket (%s) - off\n", strerror(errno));
        return;
    }
    fcntl(fd_, F_SETFL, fcntl(fd_, F_GETFL) | O_NONBLOCK);
    const int one = 1, sndbuf = 1 << 20;
    setsockopt(fd_, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    setsockopt(fd_, SOL_SOCKET, SO_SNDBUF, &sndbuf, sizeof(sndbuf));
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    a.sin_port = htons(port);
    if (bind(fd_, (sockaddr*)&a, sizeof(a)) != 0) {
        printf("video forward: UDP %u taken (%s) - off\n", port, strerror(errno));
        close(fd_);
        fd_ = -1;
        return;
    }
    socklen_t n = sizeof(a);
    getsockname(fd_, (sockaddr*)&a, &n);
    port_ = ntohs(a.sin_port);
    printf("video forward: waiting for goggles on UDP %u\n", port_);
}

VideoForward::~VideoForward() {
    if (fd_ >= 0) close(fd_);
}

bool VideoForward::active() const {
    return have_goggles_ && now_us() - last_hello_us_ < kIdleUs;
}

void VideoForward::poll() {
    if (fd_ < 0) return;
    uint8_t b[64];
    for (;;) {
        sockaddr_in from{};
        socklen_t fl = sizeof(from);
        const ssize_t n = recvfrom(fd_, b, sizeof(b), 0, (sockaddr*)&from, &fl);
        if (n < 0) return;   // EAGAIN: none waiting
        if (n < 5 || get32(b) != kCmdMagic) continue;
        const bool was = active();
        const bool moved = have_goggles_ && (from.sin_addr.s_addr != goggles_.sin_addr.s_addr ||
                                             from.sin_port != goggles_.sin_port);
        goggles_ = from;
        have_goggles_ = true;
        last_hello_us_ = now_us();
        if (!was || moved) {
            char ip[INET_ADDRSTRLEN];
            inet_ntop(AF_INET, &from.sin_addr, ip, sizeof(ip));
            printf("video forward: goggles at %s:%u - forwarding the video\n", ip, ntohs(from.sin_port));
            report_us_ = last_hello_us_;
            report_pictures_ = pictures_; report_bytes_ = bytes_; report_dropped_ = dropped_;
        }
        // Goggles starting need a keyframe (their decoder starts on one); later
        // ones are asked after a loss. The radio asks at most every 1.5 s.
        if (!was || moved || b[4] == kIdr) {
            keyframe_wanted_ = true;
            keyframes_asked_++;
        }
    }
}

void VideoForward::on_parameter_sets(const std::vector<std::vector<uint8_t>>& ps) {
    // VPS, SPS, PPS (H.264: SPS, PPS): in front of each keyframe, in that order.
    std::vector<const std::vector<uint8_t>*> sorted;
    for (const auto& n : ps) sorted.push_back(&n);
    std::stable_sort(sorted.begin(), sorted.end(), [this](const std::vector<uint8_t>* a, const std::vector<uint8_t>* b) {
        return nal_type(*a, codec_) < nal_type(*b, codec_);
    });
    param_sets_.clear();
    for (const auto* n : sorted) param_sets_.insert(param_sets_.end(), n->begin(), n->end());
}

void VideoForward::send(const uint8_t* data, size_t len, uint8_t flags, bool last) {
    uint8_t d[kHeader + kMaxPayload];
    size_t off = 0;
    do {
        const size_t part = std::min(len - off, kMaxPayload);
        uint8_t f = flags;
        if (pic_first_) { f |= kFirst; pic_first_ = false; }
        if (last && off + part == len) f |= kLast;
        put32(d, kMagic);
        put16(d + 4, (uint16_t)kHeader);
        d[6] = codec_ == VideoCodec::H265 ? 2 : 1;
        d[7] = f;
        put32(d + 8, pic_no_);
        put32(d + 12, (uint32_t)part);
        put64(d + 16, pic_us_);
        if (part) memcpy(d + kHeader, data + off, part);
        if (sendto(fd_, d, kHeader + part, 0, (const sockaddr*)&goggles_, sizeof(goggles_)) ==
            (ssize_t)(kHeader + part)) {
            datagrams_++;
            bytes_ += part;
        } else {
            dropped_++;
        }
        off += part;
    } while (off < len);
}

void VideoForward::on_slice(const bus::SliceView& s) {
    if (fd_ < 0 || !s.pic || !*s.pic) return;
    const bus::PictureBuf* p = s.pic->get();
    if (s.off == 0) {   // a picture's first slice
        poll();
        if (!active()) {
            if (pic_ && have_goggles_ && !pic_skip_)
                printf("video forward: no word from the goggles for %llu s - stopped\n",
                       (unsigned long long)(kIdleUs / 1000000));
            pic_ = p;
            pic_skip_ = true;
            pic_open_ = false;
            return;
        }
        // A picture still open lost its end (the radio dropped it): its number
        // goes unfinished, and the goggles drop it at this one's first datagram.
        pic_ = p;
        pic_skip_ = false;
        pic_no_++;
        pic_us_ = now_us();
        pic_key_ = p->keyframe;
        pic_first_ = true;
        pic_open_ = true;
        if (pic_key_ && !param_sets_.empty())
            send(param_sets_.data(), param_sets_.size(), kKey, false);
        report(pic_us_);
    } else if (p != pic_ || pic_skip_ || !pic_open_) {
        return;   // joined in the middle of a picture, or one already ended
    }
    send(s.data(), s.len, pic_key_ ? kKey : 0, s.last);
    if (s.last) {
        pic_open_ = false;
        pictures_++;
    }
}

void VideoForward::on_picture(const bus::PictureRef& pic) {
    // The radio did not know which slice was the last (still learning): the
    // picture ends here, with an empty datagram.
    if (pic_open_ && pic.get() == pic_ && !pic_skip_) end_picture();
}

void VideoForward::end_picture() {
    send(nullptr, 0, pic_key_ ? kKey : 0, true);
    pic_open_ = false;
    pictures_++;
}

void VideoForward::report(uint64_t now) {
    if (now - report_us_ < 10000000) return;
    const double s = (now - report_us_) / 1e6;
    char ip[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &goggles_.sin_addr, ip, sizeof(ip));
    printf("video forward: %.0f pictures/s, %.1f Mb/s to %s, %llu datagrams dropped, %llu keyframes asked\n",
           (pictures_ - report_pictures_) / s, (bytes_ - report_bytes_) * 8 / s / 1e6, ip,
           (unsigned long long)(dropped_ - report_dropped_), (unsigned long long)keyframes_asked_);
    report_us_ = now;
    report_pictures_ = pictures_; report_bytes_ = bytes_; report_dropped_ = dropped_;
}

}  // namespace radio
