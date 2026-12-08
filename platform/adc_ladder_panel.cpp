// The front panel of a box whose keys are a resistor ladder on one ADC
// channel and BIND alone on another (bsp::Board::buttons, bind): the VRX Pro.
// Neither is on the kernel input layer (stock polls them through
// /sys/bus/iio), so they are read here, 50 times a second as the AR9311s'
// panels are, through the same debouncing (panel_logic.hpp): a press counts
// once it has held 40 ms, the directions repeat after 450 ms every 140 ms,
// BIND (LINK) acts on its release. The box without them (the PC) gets no keys.
#include "platform/native_panel.hpp"
#include "platform/panel_beeper.hpp"
#include "bsp/adc_keys.hpp"

#include <chrono>
#include <cstdio>

namespace platform {
namespace {
bool readable(const bsp::AdcChannel& adc) { return bsp::read_adc_mv(adc) >= 0; }

PanelKey key_of(bsp::PanelKey k) {
    switch (k) {
    case bsp::kKeyUp: return PanelKey::Up;
    case bsp::kKeyDown: return PanelKey::Down;
    case bsp::kKeyLeft: return PanelKey::Left;
    case bsp::kKeyRight: return PanelKey::Right;
    case bsp::kKeyOk: return PanelKey::Ok;
    case bsp::kKeyRec: return PanelKey::Rec;
    case bsp::kKeyEsc: return PanelKey::Back;
    }
    return PanelKey::None;
}

class AdcLadderPanel final : public NativePanel {
    const bsp::AdcLadder& ladder_;
    const bsp::AdcButton& bind_;
    bool have_keys_, have_bind_;
    PanelDebouncer keys_, link_;
    BoxBeeper beeper_;

  public:
    AdcLadderPanel()
        : ladder_(bsp::board().buttons), bind_(bsp::board().bind),
          have_keys_(readable(ladder_.adc)), have_bind_(readable(bind_.adc)), beeper_(bsp::board().beeper) {
        printf("panel: front keys %s, bind %s, beeper %s%s\n", have_keys_ ? "ADC ladder" : "unavailable",
               have_bind_ ? "ADC" : "unavailable - bind via the menu", beeper_.available() ? "on " : "unavailable",
               beeper_.controller().c_str());
    }
    std::vector<PanelEvent> take() override {
        std::vector<PanelEvent> out;
        const uint64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        if (have_keys_) {
            const int mv = bsp::read_adc_mv(ladder_.adc);
            const int k = bsp::ladder_key(ladder_, mv);
            if (auto e = keys_.sample(k < 0 ? PanelKey::None : key_of(bsp::PanelKey(k)), mv >= 0, now)) out.push_back(*e);
        }
        if (have_bind_) {
            const int mv = bsp::read_adc_mv(bind_.adc);
            if (auto e = link_.sample(bsp::bind_down(bind_, mv) ? PanelKey::Link : PanelKey::None, mv >= 0, now))
                out.push_back(*e);
        }
        return out;
    }
    void beep(PanelTone tone) override { beeper_.play(beeper_tone(tone)); }
    void follow_bind(int state) override { beeper_.follow_bind(state); }
    bool has_buzzer() const override { return beeper_.available(); }
    std::string sources() const override {
        return std::string(have_keys_ ? ", front keys (ADC)" : "") + (have_bind_ ? ", bind (ADC)" : "");
    }
};
}  // namespace
std::unique_ptr<NativePanel> make_native_panel() { return std::make_unique<AdcLadderPanel>(); }
}  // namespace platform
