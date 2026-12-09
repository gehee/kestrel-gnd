// Each target's supply, temperature and beeper facts (bsp/<box>.cpp), and the
// readers and beeper every target shares (platform/supply.hpp,
// temperature.hpp, pwm_beeper.hpp),
// against a sysfs tree of the test's own.
#include "bsp/bsp.hpp"
#include "platform/box_beeper.hpp"
#include "platform/pwm_beeper.hpp"
#include "platform/supply.hpp"
#include "platform/temperature.hpp"
#include "system/gnd/radio.hpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

namespace fs = std::filesystem;
static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static void put(const fs::path &p, const std::string &text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p) << text;
}
static std::string get(const fs::path &p) {
    std::ifstream f(p);
    std::string s;
    std::getline(f, s);
    return s;
}
struct Sysfs {
    fs::path root;
    Sysfs() {
        char tmpl[] = "/tmp/board_feedback_XXXXXX";
        root = mkdtemp(tmpl);
    }
    ~Sysfs() { std::error_code ec; fs::remove_all(root, ec); }
    // A hwmon device by name, with one input.
    void hwmon(int n, const std::string &name, const std::string &input, int mv) {
        const auto d = root / "class/hwmon" / ("hwmon" + std::to_string(n));
        put(d / "name", name + "\n");
        put(d / input, std::to_string(mv) + "\n");
    }
    // A PWM chip whose device is named `controller`, channel 0 exported.
    fs::path pwm(int n, const std::string &controller) {
        const auto device = root / "devices/platform" / controller;
        fs::create_directories(device);
        const auto chip = root / "class/pwm" / ("pwmchip" + std::to_string(n));
        fs::create_directories(chip);
        fs::create_symlink(device, chip / "device");
        put(chip / "export", ""); put(chip / "unexport", "");
        for (const char *f : {"enable", "period", "duty_cycle"}) put(chip / "pwm0" / f, "0\n");
        return chip / "pwm0";
    }
    void adc(int channel, int raw) {
        put(root / "bus/iio/devices/iio:device0" / ("in_voltage" + std::to_string(channel) + "_raw"),
            std::to_string(raw) + "\n");
    }
};

static void test_board_facts() {
    const auto &p1 = bsp::p1_goggle();
    CHECK(std::string(p1.supply_hwmon[0].name) == "vin_hwmon");
    CHECK(std::string(p1.supply_hwmon[0].input) == "in1_input");
    CHECK(std::string(p1.beeper.pwm.controller) == "1002000.pwm");
    CHECK(p1.beeper.pwm.period_ns == 260000 && p1.beeper.pwm.duty_pct == 50);
    const auto &ascent = bsp::ascent();
    CHECK(std::string(ascent.supply_hwmon[0].name) == "ar9311_temp");
    CHECK(std::string(ascent.supply_hwmon[0].input) == "in0_input");
    CHECK(std::string(ascent.beeper.pwm.controller) == "1000000.pwm");
    CHECK(ascent.beeper.pwm.period_ns == 1000000 && ascent.beeper.pwm.duty_pct == 20);
    const auto &vrx = bsp::vrx_pro();
    CHECK(*vrx.supply.adc.path && !*vrx.supply_hwmon[0].name);
    CHECK(std::string(vrx.beeper.pwm.controller) == "fe6e0020.pwm");
    CHECK(std::string(vrx.beeper.variant_pwm.controller) == "fe700010.pwm");
    const auto &pc = bsp::pc();
    CHECK(!*pc.beeper.pwm.controller && !*pc.supply.adc.path && !*pc.supply_hwmon[0].name);
    CHECK(!platform::SupplyReader(pc).fitted());
}

static void test_supply_hwmon() {
    Sysfs s;
    // P1: vin_hwmon's in1, an ar9311_temp with no supply beside it.
    s.hwmon(0, "ar9311_temp", "temp1_input", 41000);
    s.hwmon(1, "vin_hwmon", "in1_input", 7650);
    platform::SupplyReader p1(bsp::p1_goggle(), s.root.string());
    CHECK(p1.fitted());
    CHECK(p1.millivolts(0) == 7650);
    // The Ascent VRX: ar9311_temp's in0; not found on a unit without it.
    platform::SupplyReader ascent(bsp::ascent(), s.root.string());
    CHECK(ascent.millivolts(0) == 0);
    s.hwmon(0, "ar9311_temp", "in0_input", 12020);
    CHECK(ascent.millivolts(5000) == 0);        // looked for again only after 10 s
    CHECK(ascent.millivolts(10000) == 12020);
    // A value out of range drops the input; it is looked for again.
    put(s.root / "class/hwmon/hwmon1/in1_input", "0\n");
    CHECK(p1.millivolts(1000) == 0);
    put(s.root / "class/hwmon/hwmon1/in1_input", "7400\n");
    CHECK(p1.millivolts(11000) == 7400);
    // Read at most once a second.
    put(s.root / "class/hwmon/hwmon1/in1_input", "7300\n");
    CHECK(p1.millivolts(11500) == 7400);
    CHECK(p1.millivolts(12000) == 7300);
}

static void test_supply_adc() {
    Sysfs s;
    // The VRX Pro, as stock: raw * 1800 / 1024 at the pin, x 16, - 300 mV.
    s.adc(5, 453);
    platform::SupplyReader vrx(bsp::vrx_pro(), s.root.string());
    CHECK(vrx.millivolts(0) == 796 * 16 - 300);
    // Averaged over ten samples, a read at most every 400 ms.
    s.adc(5, 0);
    CHECK(vrx.millivolts(100) == 796 * 16 - 300);
    const int two = vrx.millivolts(500);
    CHECK(two == 796 / 2 * 16 - 300);
}

static void test_temperature() {
    using platform::TemperatureReader;
    Sysfs s;
    // The AR9311 receivers: ar9311_temp's temp1_input, beside its supply.
    TemperatureReader ascent(bsp::ascent(), s.root.string());
    CHECK(ascent.fitted() && TemperatureReader(bsp::p1_goggle()).fitted());
    CHECK(ascent.millidegrees(0) == TemperatureReader::none);       // no device yet
    s.hwmon(0, "vin_hwmon", "in1_input", 7650);
    s.hwmon(1, "ar9311_temp", "temp1_input", 50988);
    CHECK(ascent.millidegrees(5000) == TemperatureReader::none);    // looked for again only after 10 s
    CHECK(ascent.millidegrees(10000) == 50988);
    // Read at most once a second.
    put(s.root / "class/hwmon/hwmon1/temp1_input", "52000\n");
    CHECK(ascent.millidegrees(10500) == 50988);
    CHECK(ascent.millidegrees(11000) == 52000);
    // Out of range: none, and the device looked for again.
    put(s.root / "class/hwmon/hwmon1/temp1_input", "200000\n");
    CHECK(ascent.millidegrees(12000) == TemperatureReader::none);
    put(s.root / "class/hwmon/hwmon1/temp1_input", "-5000\n");
    CHECK(ascent.millidegrees(13000) == TemperatureReader::none);   // not before the 10 s
    CHECK(ascent.millidegrees(22000) == -5000);
    // The VRX Pro: its thermal zone, a fixed file.
    TemperatureReader vrx(bsp::vrx_pro(), s.root.string());
    CHECK(vrx.fitted() && vrx.millidegrees(0) == TemperatureReader::none);
    put(s.root / "class/thermal/thermal_zone0/temp", "47500\n");
    CHECK(vrx.millidegrees(1000) == 47500);
    // The supply's hwmon search still takes the BSP's own input only.
    platform::SupplyReader supply(bsp::p1_goggle(), s.root.string());
    CHECK(supply.millivolts(0) == 7650);
}

static bool settles(const fs::path &file, const std::string &want, int ms) {
    for (int i = 0; i < ms / 5; i++) {
        if (get(file) == want) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return get(file) == want;
}

static void test_beeper() {
    unsetenv("KESTREL_BEEP_DUTY");
    {
        Sysfs s;
        s.pwm(0, "1000000.pwm");                      // another controller first
        const auto ch = s.pwm(1, "1002000.pwm");
        platform::PwmBeeper b(bsp::p1_goggle().beeper, true, s.root.string());
        CHECK(b.available() && b.controller() == "1002000.pwm");
        CHECK(get(ch / "period") == "260000" && get(ch / "duty_cycle") == "130000");
        b.play(platform::PwmBeeper::Tone::Click);
        CHECK(settles(ch / "enable", "1", 80));
        CHECK(settles(ch / "enable", "0", 300));
        // The critical alarm a step higher; back to the tone's pitch after.
        b.play(platform::PwmBeeper::Tone::CriticalBattery);
        CHECK(settles(ch / "period", "227272", 100));
        CHECK(settles(ch / "enable", "1", 100));
        std::this_thread::sleep_for(std::chrono::milliseconds(900));
        b.play(platform::PwmBeeper::Tone::Click);
        CHECK(settles(ch / "period", "260000", 200));
    }
    {
        // A unit whose tree lacks the controller (the SteadyDigital) has none.
        Sysfs s;
        s.pwm(0, "fe6e0020.pwm");
        platform::PwmBeeper b(bsp::ascent().beeper, true, s.root.string());
        CHECK(!b.available() && b.controller().empty());
        b.play(platform::PwmBeeper::Tone::Click);   // and playing does nothing
    }
    {
        // The VRX Pro, and the Pro2 its product ADC names.
        Sysfs s;
        s.pwm(3, "fe6e0020.pwm");
        s.pwm(4, "fe700010.pwm");
        s.adc(1, 15);                                // channel 1 is not the product's
        s.adc(2, 15);                                // product 0: a VRX Pro
        {
            platform::PwmBeeper b(bsp::vrx_pro().beeper, true, s.root.string());
            CHECK(b.available() && b.controller() == "fe6e0020.pwm");
        }
        {
            s.adc(1, 213);                           // a Pro2's level on channel 1 names nothing
            platform::PwmBeeper b(bsp::vrx_pro().beeper, true, s.root.string());
            CHECK(b.available() && b.controller() == "fe6e0020.pwm");
            s.adc(1, 15);
        }
        s.adc(2, 183);                               // 321 mV, as a Pro2 reads: product 2
        platform::PwmBeeper b(bsp::vrx_pro().beeper, true, s.root.string());
        CHECK(b.available() && b.controller() == "fe700010.pwm");
    }
    {
        // KESTREL_BEEP_DUTY=0 mutes, and a box with no beeper has none.
        Sysfs s;
        s.pwm(0, "1002000.pwm");
        setenv("KESTREL_BEEP_DUTY", "0", 1);
        platform::PwmBeeper muted(bsp::p1_goggle().beeper, true, s.root.string());
        CHECK(!muted.available());
        unsetenv("KESTREL_BEEP_DUTY");
        platform::PwmBeeper none(bsp::pc().beeper, true, s.root.string());
        CHECK(!none.available());
    }
}

// `file` reads `want` throughout the next `ms`.
static bool stays(const fs::path &file, const std::string &want, int ms) {
    for (int i = 0; i < ms / 5; i++) {
        if (get(file) != want) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return true;
}

static void test_box_beeper() {
    unsetenv("KESTREL_BEEP_DUTY");
    using Tone = platform::BoxBeeper::Tone;
    // The pairing window plays the same on every target.
    auto cue = platform::BoxBeeper::bind_cue(gnd::BIND_RUNNING);
    CHECK(!cue.quiet && cue.tone == Tone::Binding);
    cue = platform::BoxBeeper::bind_cue(gnd::BIND_OK);
    CHECK(!cue.quiet && cue.tone == Tone::Success);
    cue = platform::BoxBeeper::bind_cue(gnd::BIND_FAILED);
    CHECK(!cue.quiet && cue.tone == Tone::Failure);
    CHECK(platform::BoxBeeper::bind_cue(gnd::BIND_IDLE).quiet);
    CHECK(platform::BoxBeeper::bind_cue(gnd::BIND_LINKED).quiet);   // linked on its own: the pattern ends

    Sysfs s;
    const auto ch = s.pwm(3, "fe6e0020.pwm");
    s.adc(1, 15);                                    // a VRX Pro, not a Pro2
    const std::string lock = (s.root / "beeper.lock").string();
    {
        // The first run takes the lock and drives the beeper; a second one
        // does not take it, so would never reclaim the first one's channel.
        platform::BoxBeeper first(bsp::vrx_pro().beeper, lock, s.root.string());
        CHECK(first.available() && first.holds_lock() && first.controller() == "fe6e0020.pwm");
        platform::BoxBeeper second(bsp::vrx_pro().beeper, lock, s.root.string());
        CHECK(!second.holds_lock());

        // follow_bind plays on a change only: the binding pattern starts...
        first.follow_bind(gnd::BIND_RUNNING);
        CHECK(settles(ch / "enable", "1", 100));
        CHECK(settles(ch / "enable", "0", 300));
        // ...and ends when the window does, however the radio closed it.
        first.follow_bind(gnd::BIND_LINKED);
        CHECK(stays(ch / "enable", "0", 700));   // the pattern repeats every 530 ms
        // The same state again plays nothing.
        first.follow_bind(gnd::BIND_LINKED);
        CHECK(stays(ch / "enable", "0", 150));
    }
    // The lock goes with its run.
    platform::BoxBeeper next(bsp::vrx_pro().beeper, lock, s.root.string());
    CHECK(next.holds_lock());
    // A box with no beeper takes no lock and plays nothing.
    platform::BoxBeeper none(bsp::pc().beeper, lock, s.root.string());
    CHECK(!none.available() && !none.holds_lock());
    none.follow_bind(gnd::BIND_RUNNING);
}

int main() {
    test_board_facts();
    test_supply_hwmon();
    test_supply_adc();
    test_temperature();
    test_beeper();
    test_box_beeper();
    std::printf("%s\n", fails ? "FAILED" : "OK");
    return fails ? 1 : 0;
}
