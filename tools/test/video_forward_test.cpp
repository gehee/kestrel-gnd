// Unit test of radio/video_forward: nothing goes out before goggles say hello;
// then each slice goes as it lands, in VRX1 datagrams that put the picture
// back together - the parameter sets in front of a keyframe, the last datagram
// marked, by the slice that says so or by on_picture - large slices in parts
// of at most kMaxPayload; a hello and an IDR request each ask for a keyframe;
// and the air unit is asked for whole pictures only while goggles listen.
//   cmake -DKESTREL_TESTS=ON ... && ctest
#include <arpa/inet.h>
#include <cstdio>
#include <cstring>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include <vector>

#include "radio/video_forward.hpp"

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

namespace {

uint32_t get32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

struct Datagram { uint8_t codec, flags; uint32_t no; std::vector<uint8_t> payload; };

// The goggles' end: a socket that says hello and reads what comes.
struct Goggles {
    int fd;
    sockaddr_in to{};
    explicit Goggles(uint16_t port) {
        fd = socket(AF_INET, SOCK_DGRAM, 0);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        bind(fd, (sockaddr*)&a, sizeof(a));
        timeval tv{0, 200000};
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        to.sin_family = AF_INET;
        to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        to.sin_port = htons(port);
    }
    ~Goggles() { close(fd); }
    void say(uint8_t cmd) {
        const uint8_t c[8] = {0x56, 0x52, 0x58, 0x43, cmd, 0, 0, 0};
        sendto(fd, c, sizeof(c), 0, (sockaddr*)&to, sizeof(to));
        usleep(20000);   // there before the next poll
    }
    bool read(Datagram& d) {
        uint8_t b[2048];
        const ssize_t n = recv(fd, b, sizeof(b), 0);
        if (n < 24 || get32(b) != radio::VideoForward::kMagic) return false;
        const uint32_t len = get32(b + 12);
        if ((size_t)n != 24 + len || (b[4] | b[5] << 8) != 24) return false;
        d.codec = b[6];
        d.flags = b[7];
        d.no = get32(b + 8);
        d.payload.assign(b + 24, b + 24 + len);
        return true;
    }
    // One picture's datagrams, put back together: false if any is missing.
    bool picture(std::vector<uint8_t>& out, uint32_t& no, bool& key) {
        Datagram d;
        out.clear();
        if (!read(d) || !(d.flags & radio::VideoForward::kFirst)) return false;
        no = d.no;
        key = d.flags & radio::VideoForward::kKey;
        for (;;) {
            out.insert(out.end(), d.payload.begin(), d.payload.end());
            if (d.flags & radio::VideoForward::kLast) return true;
            if (!read(d) || d.no != no || (d.flags & radio::VideoForward::kFirst)) return false;
        }
    }
};

// A picture in a pool buffer, its slices Annex-B one after another.
struct Picture {
    bus::PictureRef ref;
    std::vector<std::pair<uint32_t, uint32_t>> slices;   // off, len
    Picture(bus::PicturePool& pool, bool key, std::vector<size_t> sizes, uint8_t fill) {
        ref = pool.acquire();
        ref->keyframe = key;
        for (size_t n : sizes) {
            uint8_t* d = ref->data() + ref->len;
            d[0] = d[1] = d[2] = 0; d[3] = 1;
            d[4] = key ? 0x26 : 0x02;   // IDR_W_RADL / TRAIL_R
            memset(d + 5, fill++, n - 5);
            slices.push_back({ref->len, (uint32_t)n});
            ref->len += (uint32_t)n;
        }
    }
    // Its slices to the sink; said_last: the last one says it is.
    void to(radio::VideoForward& f, bool said_last = true) {
        for (size_t i = 0; i < slices.size(); i++) {
            const bus::SliceView v{&ref, slices[i].first, slices[i].second, said_last && i + 1 == slices.size()};
            f.on_slice(v);
        }
        f.on_picture(ref);
    }
    std::vector<uint8_t> bytes() const { return {ref->data(), ref->data() + ref->len}; }
};

}  // namespace

int main() {
    static uint8_t mem[8 * (256 * 1024 + 4096)];
    bus::PicturePool pool(mem, 8, 256 * 1024, 4096);
    radio::VideoForward f(VideoCodec::H265, 0);
    CHECK(f.port() != 0);
    Goggles g(f.port());

    const std::vector<uint8_t> vps = {0, 0, 0, 1, 0x40, 1, 0xaa}, sps = {0, 0, 0, 1, 0x42, 1, 0xbb},
                               pps = {0, 0, 0, 1, 0x44, 1, 0xcc};
    f.on_parameter_sets({pps, vps, sps});   // in any order: VPS, SPS, PPS in front of a keyframe

    // No hello: nothing goes out, and whole pictures are not asked for.
    Picture p0(pool, false, {900, 700}, 1);
    p0.to(f);
    Datagram d;
    CHECK(!g.read(d));
    CHECK(!f.needs_stream());
    CHECK(!f.take_keyframe_request());

    // A hello: forwarding, a keyframe asked for the goggles' start.
    g.say(radio::VideoForward::kHello);
    Picture p1(pool, true, {3000, 2500}, 10);   // larger than one datagram: in parts
    p1.to(f);
    CHECK(f.active());
    CHECK(f.needs_stream());
    CHECK(f.take_keyframe_request());
    CHECK(!f.take_keyframe_request());   // once per need
    std::vector<uint8_t> got, want;
    uint32_t no1 = 0, no2 = 0;
    bool key = false;
    CHECK(g.picture(got, no1, key));
    want = vps;
    want.insert(want.end(), sps.begin(), sps.end());
    want.insert(want.end(), pps.begin(), pps.end());
    const std::vector<uint8_t> b1 = p1.bytes();
    want.insert(want.end(), b1.begin(), b1.end());
    CHECK(key);
    CHECK(got == want);

    // A trailing picture whose last slice is not known: on_picture ends it.
    Picture p2(pool, false, {800, 600, 400}, 20);
    p2.to(f, false);
    CHECK(g.picture(got, no2, key));
    CHECK(!key);
    CHECK(no2 == no1 + 1);
    CHECK(got == p2.bytes());

    // The goggles ask for a keyframe (after a loss).
    g.say(radio::VideoForward::kIdr);
    Picture p3(pool, false, {500}, 30);
    p3.to(f);
    CHECK(f.take_keyframe_request());
    CHECK(g.picture(got, no2, key) && got == p3.bytes());

    // Every datagram fits one Ethernet frame; the codec is said.
    Picture p4(pool, false, {5000}, 40);
    p4.to(f);
    size_t largest = 0;
    bool all_h265 = true;
    for (;;) {
        if (!g.read(d)) break;
        largest = std::max(largest, d.payload.size());
        all_h265 = all_h265 && d.codec == 2;
        if (d.flags & radio::VideoForward::kLast) break;
    }
    CHECK(largest == radio::VideoForward::kMaxPayload);
    CHECK(all_h265);

    const auto st = f.stats();
    CHECK(st.pictures == 4 && st.dropped == 0);
    if (fails) std::printf("video_forward_test: %d failed\n", fails);
    else std::printf("video_forward_test: ok\n");
    return fails ? 1 : 0;
}
