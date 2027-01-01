// Test of app/ascent_controls.cpp, the AR9311s' menu controls, for the analog
// receiver's rows: there after every update, whatever the HD link does in
// between (any change of its state makes the other controls anew), and their
// change shown at the next one. And for DVR > Audio Record and Wind Filter: there only in a build that can
// encode the air unit's microphone into a recording (dvr::AudioEncoder::available(), handed in).
//   cmake -DKESTREL_TESTS=ON ... && ctest
#include <cstdio>
#include <string>

#include "app/ascent_controls.hpp"
#include "tools/test/fake_parts.hpp"
#include "ui/menu_rows.hpp"
#include "ui/model.hpp"

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

struct FakeAnalog : gnd::Analog {
    gnd::AnalogState st;
    gnd::AnalogState state() const override { return st; }
    uint32_t version() const override { return 0; }
    void watch(bus::Waker*) override {}
    void set_analog(bool on) override { st.mode = on ? gnd::ANALOG_ENTERING : gnd::ANALOG_LEAVING; }
    void tune(int mhz) override { st.freq_mhz = mhz; }
    void set_antenna(int m) override { st.ant_mode = m; }
    void set_standard(int m) override { st.standard = m; }
    void set_sharpness(int l) override { st.sharpness = l; }
    void set_noise_reduction(bool on) override { st.noise_reduction = on; }
    void set_colour(bool on) override { st.colour = on; }
    void set_no_signal(int) override {}
    int menu = 0, menu_told = 0;   // open now; how often it was told
    void set_menu_open(bool open) override { menu = open; menu_told++; }
    void search() override {}
    void search_cancel() override {}
};

static std::string names(const std::vector<kestrel_ui::MenuRow>& rows) {
    std::string all;
    for (const auto& r : rows) all += (all.empty() ? "" : ", ") + r.name;
    return all;
}
static bool has(const std::vector<kestrel_ui::MenuRow>& rows, const char* id) {
    for (const auto& r : rows) if (r.id == id) return true;
    return false;
}

int main() {
    {   // with the encoder: both rows, Wind Filter under Audio Record
        kestrel_ui::Model model;
        ascent::Controls::menu_caps(model, true, true);
        const auto rows = kestrel_ui::dvr_rows(model.menu.dvr);
        CHECK(model.menu.dvr.audio_record && model.menu.dvr.wind_filter && model.menu.beeper);
        CHECK(has(rows, "dvr_audio_record") && has(rows, "wind_filter"));
        CHECK(names(rows) == "Source, Recording, Record on Arm, Audio Record, Wind Filter, Gallery, Folder, Space Left, USB Storage, Format SD Card");
    }
    {   // without it: neither, and the rest of DVR as it is
        kestrel_ui::Model model;
        ascent::Controls::menu_caps(model, false, false);
        const auto rows = kestrel_ui::dvr_rows(model.menu.dvr);
        CHECK(!model.menu.dvr.audio_record && !model.menu.dvr.wind_filter && !model.menu.beeper);
        CHECK(!has(rows, "dvr_audio_record") && !has(rows, "wind_filter"));
        CHECK(names(rows) == "Source, Recording, Record on Arm, Gallery, Folder, Space Left, USB Storage, Format SD Card");
        // (what else the receiver offers does not go by the sound)
        CHECK(model.menu.display.calibrate_screen && model.menu.display.refresh_sync && model.menu.display.no_signal && model.menu.hud.card_logs);
    }
    fake_parts::FakeCamera camera; fake_parts::FakeEncoder encoder; fake_parts::FakeAirRadio air;
    fake_parts::FakeUnit unit; fake_parts::FakeRadio radio;
    ascent::Controls controls(camera, encoder, air, unit, radio, {});
    kestrel_ui::Model model;
    FakeAnalog analog;
    ascent::ControlFacts f;
    f.analog = &analog;
    uint64_t now = 1000000;
    auto& rows = model.backend.controls;

    // HD: the receiver's row at every turn, the link's state new at each.
    for (const bool open : {false, true}) {
        model.menu_open = open;
        const int told = analog.menu_told;
        int missing = 0;
        for (int i = 0; i < 200; i++, now += 5000) {
            radio.publish();
            controls.update(model, f, now);
            const auto at = rows.find("analog_rx");
            if (at == rows.end() || !at->second.known || !at->second.enabled || at->second.choices.size() != 2) missing++;
        }
        CHECK(missing == 0);
        CHECK(analog.menu == open && analog.menu_told - told == (open ? 1 : 0));   // at a change only
    }
    // Switched: seen at the next turn, not to be changed while the radio restarts.
    analog.set_analog(true);
    controls.update(model, f, now += 5000);
    CHECK(rows["analog_rx"].value == 1 && !rows["analog_rx"].enabled);
    CHECK(model.backend.analog.mode == gnd::ANALOG_ENTERING);   // the idle screen's word
    analog.st.mode = gnd::ANALOG_ON;
    controls.update(model, f, now += 5000);
    CHECK(rows["analog_rx"].value == 1 && rows["analog_rx"].enabled && model.backend.analog.mode == gnd::ANALOG_ON);
    // ANALOG: its other rows stay as well, and a change shows at the next turn.
    int missing = 0;
    for (int i = 0; i < 200; i++, now += 5000) {
        if (i % 3 == 0) radio.publish();
        controls.update(model, f, now);
        if (!rows.count("analog_channel") || !rows.count("analog_reset") || rows["analog_colour"].choices.size() != 2) missing++;
    }
    CHECK(missing == 0);
    const int was = rows["analog_colour"].value;
    controls.apply("analog_colour", was ? 0 : 1, model, now);
    controls.update(model, f, now += 5000);
    CHECK(rows["analog_colour"].value == (was ? 0 : 1));
    // Its HUD: HUD Style its own row, the readings once a second and steady.
    CHECK(model.menu.hud.analog && rows["analog_hud"].value == 1 && rows["analog_hud"].choices.size() == 3);
    f.analog_hud = 2;
    controls.apply("analog_hud", 2, model, now);
    controls.update(model, f, now += 5000);
    const auto& d = model.backend.analog;
    CHECK(rows["analog_hud"].value == 2 && d.hud_style == 2 && d.on && d.receiving);
    analog.st.locked = true; analog.st.cn_db = 21.0f; analog.st.quality = 83; analog.st.ant_a_pct = 53; analog.st.freq_mhz = 5658;
    controls.update(model, f, now += 1100000);
    CHECK(d.locked && d.cn_db == 21.0f && d.quality == 83 && d.ant_a_pct == 55 && d.antenna == 0);
    analog.st.cn_db = 21.6f; analog.st.ant_a_pct = 51; analog.st.antenna = 1;
    controls.update(model, f, now += 1100000);
    CHECK(d.cn_db == 21.0f && d.ant_a_pct == 55 && d.antenna == 0);   // only wavering
    analog.st.cn_db = 12.0f; analog.st.ant_a_pct = 8;
    controls.update(model, f, now += 500000);
    CHECK(d.cn_db == 21.0f);   // not yet a second
    controls.update(model, f, now += 600000);
    CHECK(d.cn_db == 12.0f && d.ant_a_pct == 10 && d.antenna == 1);
    analog.st.mode = gnd::ANALOG_OFF;
    controls.update(model, f, now += 5000);
    CHECK(!d.on && d.mode == gnd::ANALOG_OFF && !model.menu.hud.analog);
    if (!fails) std::printf("ascent_controls_test: ok\n");
    return fails != 0;
}
