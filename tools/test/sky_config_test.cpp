// Host test of the handshake's SET_CONFIG frames (sky::build_config_frame,
// radio/ar8030_sky) and the air unit's Auto Standby they carry: body byte 48,
// bit 0, which went out as the stock capture had it (1) and turned Auto
// Standby back on at every link-up. The frame built from each of the two
// captured frames has the setting as asked, the other fields as given, the
// bytes not identified as captured, and its framing and CRC right; and the
// setting kept per air unit (radio::setting::air_auto_standby) comes back
// from the settings file.
//   cmake -DKESTREL_TESTS=ON ... && ctest -R sky_config_test
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <unistd.h>
#include <vector>

#include "base/settings.hpp"
#include "radio/ar8030_handshake.h"
#include "radio/ar8030_sky.hpp"
#include "radio/settings.hpp"

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

// A frame is a 6-byte header, the command, its body, a pad byte and a CRC.
static const size_t kBody = 7, kBodyLen = 59;
static const size_t kStandby = 48, kTxMw = 45;

static bool framed(const std::vector<uint8_t>& f) {
    uint8_t cmd = 0, status = 0;
    bool ack = true;
    if (!sky::Proto::parse(f.data(), f.size(), &cmd, &ack, &status)) return false;   // lengths, header sum, CRC
    const size_t n = f.size();
    const uint32_t crc = (uint32_t)f[n - 4] | ((uint32_t)f[n - 3] << 8) | ((uint32_t)f[n - 2] << 16) |
                         ((uint32_t)f[n - 1] << 24);
    return cmd == sky::CMD_SET_CONFIG && !ack && crc == sky::Proto::crc32c(f.data(), n - 4);
}

static std::string slurp(const std::string& path) {
    std::ifstream f(path);
    return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

int main() {
    // The handshake has two SET_CONFIG frames, and both are rebuilt.
    std::vector<const ar_hs_frame*> cfgs;
    for (size_t i = 0; i < ar_handshake_n; i++)
        if (ar_handshake[i].data[6] == sky::CMD_SET_CONFIG) cfgs.push_back(&ar_handshake[i]);
    CHECK(cfgs.size() == 2 && cfgs[0]->data == ar_hs_5 && cfgs[1]->data == ar_hs_9);

    for (const ar_hs_frame* t : cfgs) {
        const uint8_t* tmpl = t->data;
        const size_t len = t->len;
        CHECK(len == kBody + kBodyLen + 5);
        // The capture's own: Auto Standby on, stock's 500 mW Auto (501).
        sky::SkyConfig stock;
        CHECK(sky::read_config_payload(tmpl + kBody, kBodyLen, &stock));
        CHECK(stock.auto_standby == 1 && tmpl[kBody + kStandby] == 1);
        CHECK(tmpl[kBody + kTxMw] == 0xF5 && tmpl[kBody + kTxMw + 1] == 0x01);
        CHECK(sky::SkyConfig().auto_standby == 1);   // the default, before anything is read

        for (int standby = 0; standby <= 1; standby++) {
            sky::Proto proto;
            sky::SkyConfig cfg = stock;
            cfg.auto_standby = (uint8_t)standby;
            const std::vector<uint8_t> f = sky::build_config_frame(proto, tmpl, len, cfg, 501);
            CHECK(f.size() == len && framed(f));
            CHECK(f[kBody + kStandby] == standby);
            // The capture's header again: its sequence number, its length;
            // the next frame built carries on from it.
            CHECK(!std::memcmp(f.data(), tmpl, kBody));
            CHECK(proto.seq() == (uint8_t)(tmpl[3] + 1));
            // Everything else as captured, but the time stamp (body 1-8).
            for (size_t i = 0; i < kBodyLen; i++) {
                if ((i >= 1 && i <= 8) || i == kStandby) continue;
                if (f[kBody + i] != tmpl[kBody + i]) {
                    fails++;
                    std::printf("FAIL: body byte %zu is 0x%02X, captured 0x%02X (standby %d)\n", i, f[kBody + i],
                                tmpl[kBody + i], standby);
                }
            }
            CHECK(f[kBody + kBodyLen] == 0);   // the pad
            sky::SkyConfig back;
            CHECK(sky::read_config_payload(f.data() + kBody, kBodyLen, &back) && back.auto_standby == standby);
        }

        // With settings of our own: each known field as given, Auto Standby
        // beside them, the TX power in bytes 45-46.
        for (int standby = 0; standby <= 1; standby++) {
            sky::Proto proto;
            sky::SkyConfig cfg = stock;
            cfg.ch0_w = 1280; cfg.ch0_h = 720; cfg.ch0_fps = 60;
            cfg.ev_x10 = -10; cfg.scenes = 2; cfg.saturation = 7; cfg.sharpness = 9; cfg.awb_cct = 5600;
            cfg.angle = 1; cfg.focus_en = 1; cfg.anti_flicker = 2; cfg.contrast = 11;
            cfg.auto_standby = (uint8_t)standby;
            const std::vector<uint8_t> f = sky::build_config_frame(proto, tmpl, len, cfg, 100);
            CHECK(f.size() == len && framed(f));
            CHECK(f[kBody + kStandby] == standby);
            CHECK(f[kBody + kTxMw] == 100 && f[kBody + kTxMw + 1] == 0);
            sky::SkyConfig back;
            CHECK(sky::read_config_payload(f.data() + kBody, kBodyLen, &back));
            CHECK(back.ch0_w == 1280 && back.ch0_h == 720 && back.ch0_fps == 60);
            CHECK(back.ch1_w == stock.ch1_w && back.ch1_h == stock.ch1_h && back.ch1_fps == stock.ch1_fps);
            CHECK(back.ev_x10 == -10 && back.scenes == 2 && back.saturation == 7 && back.sharpness == 9);
            CHECK(back.awb_cct == 5600 && back.angle == 1 && back.focus_en == 1 && back.anti_flicker == 2);
            CHECK(back.contrast == 11 && back.video_strategy == stock.video_strategy);
            CHECK(back.image_ratio == stock.image_ratio && back.dnr_3d == stock.dnr_3d);
            CHECK(back.auto_standby == standby);
            // A power above one byte: little-endian, and the byte after it
            // (strategy and contrast) is not its.
            sky::Proto p2;
            const std::vector<uint8_t> g = sky::build_config_frame(p2, tmpl, len, cfg, 1001);
            CHECK(framed(g) && g[kBody + kTxMw] == 0xE9 && g[kBody + kTxMw + 1] == 0x03 &&
                  g[kBody + 47] == f[kBody + 47] && g[kBody + kStandby] == standby);
        }

        // Bit 0 alone: whatever else a capture holds in that byte stays.
        {
            std::vector<uint8_t> odd(tmpl, tmpl + len);
            odd[kBody + kStandby] = 0xA4;
            sky::SkyConfig cfg = stock;
            sky::Proto proto;
            cfg.auto_standby = 1;
            CHECK(sky::build_config_frame(proto, odd.data(), odd.size(), cfg, 501)[kBody + kStandby] == 0xA5);
            cfg.auto_standby = 0;
            CHECK(sky::build_config_frame(proto, odd.data(), odd.size(), cfg, 501)[kBody + kStandby] == 0xA4);
            odd[kBody + kStandby] = 0xA5;
            CHECK(sky::build_config_frame(proto, odd.data(), odd.size(), cfg, 501)[kBody + kStandby] == 0xA4);
        }

        // Not a whole frame: left as it is, nothing read past it.
        {
            sky::Proto proto;
            const std::vector<uint8_t> cut = sky::build_config_frame(proto, tmpl, 20, stock, 501);
            CHECK(cut.size() == 20 && !std::memcmp(cut.data(), tmpl, 20));
        }
    }

    // A body too short for the fields is not written to.
    {
        uint8_t body[58];
        std::memset(body, 0xEE, sizeof(body));
        sky::SkyConfig cfg;
        cfg.auto_standby = 0;
        CHECK(!sky::patch_config_payload(body, sizeof(body), cfg) && body[kStandby] == 0xEE);
    }

    // Kept per air unit: on until chosen, the value chosen back from the
    // file, another unit's untouched; and into the frame from there.
    {
        char path[] = "/tmp/sky_config_test_XXXXXX";
        const int fd = mkstemp(path);
        if (fd < 0) { std::printf("FAIL: no temp file\n"); return 1; }
        close(fd);
        const std::string a = "sky_E5DA0008", b = "sky_E6A4739A";
        CHECK(radio::setting::air_auto_standby(a).key == "sky_E5DA0008_standby");
        {
            Settings s;
            s.load(path);
            CHECK(s.get(radio::setting::air_auto_standby(a)) == 1);   // nothing kept: on
            CHECK(s.text(radio::setting::air_auto_standby(a)).empty());
            s.set(radio::setting::air_auto_standby(a), 0);
            CHECK(s.get(radio::setting::air_auto_standby(a)) == 0);
            CHECK(s.get(radio::setting::air_auto_standby(b)) == 1);
            s.flush();
        }
        CHECK(slurp(path).find("sky_E5DA0008_standby: 0\n") != std::string::npos);
        CHECK(slurp(path).find("sky_E6A4739A") == std::string::npos);
        {
            Settings s;
            s.load(path);
            CHECK(s.get(radio::setting::air_auto_standby(a)) == 0);
            CHECK(s.get(radio::setting::air_auto_standby(b)) == 1);
            for (const std::string& unit : {a, b}) {
                sky::SkyConfig cfg;
                sky::read_config_payload(ar_hs_5 + kBody, kBodyLen, &cfg);
                cfg.auto_standby = s.get(radio::setting::air_auto_standby(unit)) ? 1 : 0;
                sky::Proto proto;
                const std::vector<uint8_t> f = sky::build_config_frame(proto, ar_hs_5, sizeof(ar_hs_5), cfg, 501);
                CHECK(framed(f) && f[kBody + kStandby] == (unit == a ? 0 : 1));
            }
            s.set(radio::setting::air_auto_standby(a), 1);
            s.flush();
        }
        {
            Settings s;
            s.load(path);
            CHECK(s.get(radio::setting::air_auto_standby(a)) == 1);
        }
        CHECK(slurp(path).find("sky_E5DA0008_standby: 1\n") != std::string::npos);
        unlink(path);
    }

    if (fails) { std::printf("%d check(s) failed\n", fails); return 1; }
    std::printf("sky_config_test: ok\n");
    return 0;
}
