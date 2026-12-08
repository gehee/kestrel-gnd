// Unit test of the board support: the VRX Pro's tables, the front-panel and
// bind readings that use them (bsp/adc_keys.hpp), and the supply-voltage
// arithmetic. The ADC channels are stood in for by a temp file holding a raw
// count, which is all the readers ever see of the real sysfs attribute.
//   cmake -DKESTREL_TESTS=ON ... && ctest     (or run the binary on the unit)
#include <cstdio>
#include <cstdlib>
#include <string>

#include "bsp/bsp.hpp"
#include "kestrel_gnd_features.h"
#include "bsp/adc_keys.hpp"

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

// A fake ADC channel: a file the readers open by path.
struct FakeAdc {
    std::string path;
    FakeAdc() {
        char tmpl[] = "/tmp/bsp_test_adc_XXXXXX";
        int fd = mkstemp(tmpl);
        if (fd >= 0) close(fd);
        path = tmpl;
    }
    ~FakeAdc() { unlink(path.c_str()); }
    void set(int raw) const {
        if (FILE *f = fopen(path.c_str(), "w")) { fprintf(f, "%d\n", raw); fclose(f); }
    }
    // The raw count that reads back as `mv` on `adc`.
    static int raw_for(const bsp::AdcChannel &adc, int mv) {
        return (int)(((long)mv * adc.full_raw + adc.ref_mv - 1) / adc.ref_mv);
    }
};

static void test_vrx_pro_tables() {
    const bsp::Board &b = bsp::vrx_pro();
    CHECK(std::string(b.name) == "vrx_pro");

    // Every panel key once, and no two match windows overlap.
    const bsp::AdcLadder &l = b.buttons;
    CHECK(l.n_keys == 7);
    int seen[7] = {};
    for (size_t i = 0; i < l.n_keys; i++) {
        CHECK(l.keys[i].key >= 0 && l.keys[i].key < 7);
        seen[l.keys[i].key]++;
        CHECK(l.keys[i].mv - l.tolerance_mv > l.floor_mv);
        CHECK(l.keys[i].mv + l.tolerance_mv <= l.adc.ref_mv + l.tolerance_mv);
        for (size_t j = i + 1; j < l.n_keys; j++) {
            int d = l.keys[i].mv - l.keys[j].mv; if (d < 0) d = -d;
            CHECK(d > 2 * l.tolerance_mv);
        }
    }
    for (int k = 0; k < 7; k++) CHECK(seen[k] == 1);

    // The bind key's press window is well below its idle level.
    CHECK(b.bind.press_max_mv > 0 && b.bind.press_max_mv < b.bind.adc.ref_mv / 2);

    // Stock's supply scaling: 10 samples, 16:1, 300 mV trim. Raw 443 is what
    // a unit on a 3S pack read on 2026-10-26, which its HUD showed as 12.1 V.
    CHECK(b.supply.average == 10);
    CHECK(bsp::adc_mv(b.supply.adc, 443) == 778);
    CHECK(bsp::supply_mv(b.supply, 778) == 12148);
    CHECK(bsp::supply_mv(b.supply, bsp::adc_mv(b.supply.adc, 1023)) == 28468);  // full scale, 6S

    CHECK(std::string(b.radio.open8030_fw) == "/lib/firmware/open8030-vrxpro-usb.img");
    CHECK(*b.backlight == 0);   // HDMI: the connector's brightness, not a backlight
}

static void test_pc_board_has_nothing() {
    const bsp::Board &b = bsp::pc();
    CHECK(std::string(b.name) == "pc");
    CHECK(bsp::read_adc_mv(b.buttons.adc) < 0);
    CHECK(bsp::read_adc_mv(b.bind.adc) < 0);
    CHECK(*b.supply.adc.path == 0);
    CHECK(*b.radio.open8030_fw == 0);
    CHECK(*b.backlight == 0);
}

// What each reading of the ladder is (the debouncing and repeats are every
// panel's, tools/test/ascent_panel_test.cpp).
static void test_panel() {
    FakeAdc adc;
    bsp::AdcLadder l = bsp::vrx_pro().buttons;
    l.adc.path = adc.path.c_str();
    auto key = [&](int raw) { adc.set(raw); return bsp::ladder_key(l, bsp::read_adc_mv(l.adc)); };

    // Idle (a unit reads 11 counts, about 19 mV) is no key.
    CHECK(key(11) == -1);
    // Each key at its centre.
    for (size_t i = 0; i < l.n_keys; i++) CHECK(key(FakeAdc::raw_for(l.adc, l.keys[i].mv)) == l.keys[i].key);
    // Just inside and just outside a key's window.
    const int ok_mv = 1400;
    CHECK(key(FakeAdc::raw_for(l.adc, ok_mv + l.tolerance_mv - 3)) == bsp::kKeyOk);
    CHECK(key(FakeAdc::raw_for(l.adc, ok_mv + l.tolerance_mv + 5)) == -1);
    // At the floor nothing is down.
    CHECK(key(FakeAdc::raw_for(l.adc, l.floor_mv) - 1) == -1);
}

static void test_bind() {
    FakeAdc adc;
    bsp::AdcButton bb = bsp::vrx_pro().bind;
    bb.adc.path = adc.path.c_str();
    adc.set(1023);   // idle high
    CHECK(!bsp::bind_down(bb, bsp::read_adc_mv(bb.adc)));
    adc.set(10);     // pulled low
    CHECK(bsp::bind_down(bb, bsp::read_adc_mv(bb.adc)));
    // A channel that can't be read is never pressed.
    bsp::AdcButton gone = bb;
    gone.adc.path = "/nonexistent/in_voltage0_raw";
    CHECK(bsp::read_adc_mv(gone.adc) < 0 && !bsp::bind_down(gone, bsp::read_adc_mv(gone.adc)));
}

// The build's box is the one board() gives.
static void test_build_board() {
    const std::string name = bsp::board().name;
#if KESTREL_BOARD_VRXPRO
    CHECK(name == "vrx_pro");
#else
    CHECK(name == "pc");
#endif
    CHECK(&bsp::board() == &bsp::board());
}

int main() {
    test_build_board();
    test_vrx_pro_tables();
    test_pc_board_has_nothing();
    test_panel();
    test_bind();
    std::printf(fails ? "bsp_test: %d FAILED\n" : "bsp_test: all passed\n", fails);
    return fails ? 1 : 0;
}
