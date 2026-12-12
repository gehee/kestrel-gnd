// Host test of display/kms/std_modes.h: Screen Mode's "not listed" choices,
// the standard HDMI timings Caddx's stock app drives (ar_ldy_gnd 18.21.10's
// table), each at the rate it is named for.
//   g++ -std=c++17 -I. $(pkg-config --cflags libdrm) -o std_modes_test tools/test/std_modes_test.cpp
#include <cmath>
#include <cstdio>
#include <string>
#include "display/kms/std_modes.h"

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

int main() {
    // Every entry runs at the rate it is named for, to the mHz.
    for (int i = 0; i < KMS_STD_MODE_COUNT; i++) {
        const struct kms_std_mode& s = kms_std_modes[i];
        const double hz = s.clock * 1000.0 / s.ht / s.vt;
        CHECK(std::fabs(hz - s.hz) < 0.001);
        CHECK(s.hd < s.hss && s.hss < s.hse && s.hse <= s.ht);
        CHECK(s.vd < s.vss && s.vss < s.vse && s.vse <= s.vt);
    }
    // 1080p100: stock's, CEA VIC 64 - 1080p120's clock, longer lines.
    drmModeModeInfo m;
    CHECK(kms_std_mode(1920, 1080, 100, &m));
    CHECK(m.clock == 297000 && m.htotal == 2640 && m.vtotal == 1125 && m.hsync_start == 2448 && m.hsync_end == 2492);
    CHECK(m.vsync_start == 1084 && m.vsync_end == 1089 && m.vrefresh == 100);
    CHECK(m.flags == (DRM_MODE_FLAG_PHSYNC | DRM_MODE_FLAG_PVSYNC));
    CHECK(std::string(m.name) == "1920x1080");
    CHECK(kms_std_mode(1280, 720, 120, &m) && m.clock == 148500 && m.htotal == 1650);
    // None for what the table does not have.
    CHECK(!kms_std_mode(1920, 1080, 144, &m));
    CHECK(!kms_std_mode(2560, 1440, 100, &m));
    // Listed: progressive, at that size and rate.
    drmModeModeInfo modes[3] = {};
    modes[0].hdisplay = 1920; modes[0].vdisplay = 1080; modes[0].vrefresh = 120;
    modes[1].hdisplay = 1920; modes[1].vdisplay = 1080; modes[1].vrefresh = 100; modes[1].flags = DRM_MODE_FLAG_INTERLACE;
    modes[2].hdisplay = 1280; modes[2].vdisplay = 720; modes[2].vrefresh = 60;
    drmModeConnector c = {};
    c.count_modes = 3;
    c.modes = modes;
    CHECK(kms_mode_listed(&c, 1920, 1080, 120));
    CHECK(!kms_mode_listed(&c, 1920, 1080, 100));     // interlaced only: not listed
    CHECK(kms_mode_listed(&c, 1280, 720, 60));
    CHECK(!kms_mode_listed(nullptr, 1280, 720, 60));
    // FAST: from the Alienware's 240 Hz mode (DELA24D: 584.64 MHz, 2100 x 1160),
    // 100 Hz is 2784 lines - the extra ones after the picture, the sync as far
    // from the end as before - and the picture drawn in 3.88 ms.
    drmModeModeInfo aw[2] = {};
    aw[0].clock = 584640; aw[0].hdisplay = 1920; aw[0].hsync_start = 1984; aw[0].hsync_end = 2048; aw[0].htotal = 2100;
    aw[0].vdisplay = 1080; aw[0].vsync_start = 1083; aw[0].vsync_end = 1088; aw[0].vtotal = 1160; aw[0].vrefresh = 240;
    aw[0].flags = 0x9;
    aw[1] = modes[0];                              // a listed 120 too (no clock: never the base)
    drmModeConnector a = {};
    a.count_modes = 2;
    a.modes = aw;
    CHECK(kms_fast_mode(&a, 1920, 1080, 100, &m));
    CHECK(m.clock == 584640 && m.htotal == 2100 && m.hsync_start == 1984 && m.vtotal == 2784);
    CHECK(m.vsync_start == 2707 && m.vsync_end == 2712 && m.vrefresh == 100 && m.flags == 0x9);
    CHECK(std::fabs(m.clock * 1000.0 / m.htotal / m.vtotal - 100.0) < 0.01);
    CHECK(std::fabs(m.vdisplay * (double)m.htotal / m.clock - 3.879) < 0.001);   // ms
    CHECK(kms_fast_mode(&a, 1920, 1080, 120, &m) && m.vtotal == 2320);   // 120 too, from 240
    CHECK(!kms_fast_mode(&a, 1920, 1080, 220, &m));    // under 15% faster: not worth it
    CHECK(!kms_fast_mode(&a, 1280, 720, 100, &m));     // no listed mode at that size
    // From a standard 1080p120 (297 MHz, 2200 x 1125): 100 Hz is 1350 lines.
    drmModeModeInfo s120 = {};
    CHECK(kms_std_mode(1920, 1080, 120, &s120));
    drmModeConnector b = {};
    b.count_modes = 1;
    b.modes = &s120;
    CHECK(kms_fast_mode(&b, 1920, 1080, 100, &m) && m.vtotal == 1350 && m.vsync_start == 1309);
    // FAST from each faster listed rate: 240 and 120 on a screen listing both
    // (the CPO1F41-like 120 at 286 MHz), fastest first; from the 120 one,
    // 100 Hz at or just under it - never over (the camera speeds up only by
    // its mode's headroom): 286000/(2080*100) = 1375.0 lines, 100.000 Hz.
    {
        drmModeModeInfo two[2] = {aw[0], {}};
        two[1].hdisplay = 1920; two[1].vdisplay = 1080; two[1].vrefresh = 120;
        two[1].clock = 286000; two[1].htotal = 2080; two[1].hsync_start = 2008; two[1].hsync_end = 2052;
        two[1].vtotal = 1144; two[1].vsync_start = 1084; two[1].vsync_end = 1089;
        drmModeConnector c = {};
        c.count_modes = 2;
        c.modes = two;
        uint32_t bases[8];
        CHECK(kms_fast_bases(&c, 1920, 1080, 100, bases, 8) == 2 && bases[0] == 240 && bases[1] == 120);
        CHECK(kms_fast_bases(&c, 1920, 1080, 120, bases, 8) == 1 && bases[0] == 240);   // 120 not 15% faster
        CHECK(kms_fast_mode_from(&c, 1920, 1080, 100, 120, &m) && m.clock == 286000 && m.vtotal == 1375);
        CHECK(kms_fast_mode_from(&c, 1920, 1080, 100, 0, &m) && m.clock == 584640);    // 0: the fastest
        CHECK(!kms_fast_mode_from(&c, 1920, 1080, 100, 144, &m));                      // no listed 144
        // A clock that does not divide evenly: the frame a line longer, under 100.
        two[1].clock = 286001;
        CHECK(kms_fast_mode_from(&c, 1920, 1080, 100, 120, &m) && m.vtotal == 1376);
        CHECK(m.clock * 1000.0 / m.htotal / m.vtotal <= 100.0);
    }
    // Screen Mode's keys (display/mode_key.h), read back as written.
    {
        struct kms_mode_key k;
        char out[40];
        CHECK(kms_parse_mode_key("1920x1080@100", &k) && k.kind == 0 && k.hz == 100 && k.w == 1920);
        CHECK(kms_parse_mode_key("1920x1080@100!", &k) && k.kind == 1);
        CHECK(kms_parse_mode_key("1920x1080@100F", &k) && k.kind == 2 && k.fast_base == 0);
        CHECK(kms_parse_mode_key("1920x1080@100F120", &k) && k.kind == 2 && k.fast_base == 120);
        CHECK(!kms_parse_mode_key("1920x1080@100X", &k) && !kms_parse_mode_key("auto", &k) &&
              !kms_parse_mode_key("1920x1080@100!x", &k));
        kms_format_mode_key(out, sizeof(out), 1920, 1080, 100, 2, 120);
        CHECK(std::string(out) == "1920x1080@100F120");
        kms_format_mode_key(out, sizeof(out), 1920, 1080, 100, 2, 0);
        CHECK(std::string(out) == "1920x1080@100F");
        kms_format_mode_key(out, sizeof(out), 1280, 720, 60, 1, 0);
        CHECK(std::string(out) == "1280x720@60!");
    }
    // Listed exactly or not: a CPO1F41's own 1080p120 runs at 120.192 Hz (286
    // MHz), so the standard 120.000 is not listed exactly and is offered too;
    // a screen listing the CEA timing itself lists it exactly.
    {
        drmModeModeInfo cpo = {};
        cpo.hdisplay = 1920; cpo.vdisplay = 1080; cpo.vrefresh = 120;
        cpo.clock = 286000; cpo.htotal = 2080; cpo.vtotal = 1144;      // 120.19 Hz
        drmModeConnector k = {};
        k.count_modes = 1;
        k.modes = &cpo;
        drmModeModeInfo s120;
        CHECK(kms_std_mode(1920, 1080, 120, &s120));
        CHECK(!kms_std_listed_exactly(&k, &s120));
        k.modes = &s120;
        CHECK(kms_std_listed_exactly(&k, &s120));
        CHECK(!kms_std_listed_exactly(nullptr, &s120));
    }
    std::printf(fails ? "std_modes_test: %d FAILED\n" : "std_modes_test: all passed\n", fails);
    return fails != 0;
}
