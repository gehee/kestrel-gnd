// What a key does in the menu every receiver runs (ui/controller.hpp): rows
// applied on OK (the AR9311s' UI rows), rows applied as they are stepped (the
// VRX Pro's, MenuCaps::live_preferences, and a receiver control marked live),
// and a receiver's control taking the place of a shared row's stand-in.
#include "ui/controller.hpp"
#include "ui/format_card_flow.hpp"
#include "ui/receiver_rows.hpp"
#include "ui/menu_rows.hpp"
#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>
using namespace kestrel_ui;
namespace {
// A card for the format flow: what it says, and how often each was asked.
struct FakeCard {
    struct Result { bool ok = false; std::string text; };
    static inline int checks = 0, starts = 0;
    static inline bool ok = true;
    static inline std::string outcome;
    static Result check() { ++checks; return {ok, "32 GB card"}; }
    static Result start() { ++starts; return {true, "Formatting"}; }
    static std::string take_result() { std::string r = outcome; outcome.clear(); return r; }
    static constexpr unsigned arm_ms = 5000, gap_ms = 800;
};
void check(bool ok, const std::string& why) {
    if (!ok) throw std::runtime_error(why);
    std::printf("ok: %s\n", why.c_str());
}
const MenuRow* find(const std::vector<MenuRow>& rows, const std::string& id) {
    for (const auto& r : rows) if (r.id == id && !r.heading) return &r;
    return nullptr;
}
// The menu open on row `id`, its value being changed.
void edit(Controller& c, const std::string& id) {
    auto& m = c.model();
    c.open_menu();
    c.key(Key::Enter);   // the blade picked: its section
    check(m.focus_row(id, monotonic_us()), "the row " + id + " is listed");   // its section and row
    check(m.rows(monotonic_us())[m.selected].id == id, "on " + id);
    c.key(Key::Enter);
    check(m.stage == MenuStage::Edit, "editing " + id);
}
}
int main() {
    try {
        // The AR9311s: a UI row waits for OK.
        {
            Model m; Controller c(m);
            int saved = 0; UiPreferences last;
            c.save_preferences = [&](const UiPreferences& p) { ++saved; last = p; };
            const int before = m.preferences().clock;
            edit(c, "clock");
            c.key(Key::Down);
            check(saved == 0 && m.pending("clock"), "stepped, not saved: pending");
            c.key(Key::Enter);
            check(saved == 1 && last.clock == (before + 1) % 5 && !m.pending("clock"), "OK saves it");
        }
        // The VRX Pro: every UI row saved as it is stepped.
        {
            Model m; Controller c(m);
            m.menu.live_preferences = true;
            int saved = 0; UiPreferences last;
            c.save_preferences = [&](const UiPreferences& p) { ++saved; last = p; };
            const int before = m.preferences().clock;
            edit(c, "clock");
            c.key(Key::Down);
            check(saved == 1 && last.clock == (before + 1) % 5 && !m.pending("clock"), "stepped: saved, nothing pending");
            c.key(Key::Down);
            check(saved == 2 && last.clock == (before + 2) % 5, "each step saved");
            c.key(Key::Enter);
            check(saved == 2 && m.stage == MenuStage::Browse, "OK only closes it");
        }
        // A receiver's control: in place of the shared row's stand-in, with
        // its own help; live, applied on each step.
        {
            Model m; Controller c(m);
            std::vector<std::pair<std::string, int>> applied;
            c.apply_receiver = [&](const std::string& id, int v) { applied.push_back({id, v}); return std::string(); };
            auto& bg = m.backend.controls["bg_video"];
            bg.known = bg.enabled = bg.live = true; bg.value = 1;
            bg.choices = {{0, "OFF"}, {1, "ON"}};
            bg.help = "Its own words."; bg.warning = "Careful.";
            const auto rows = [&] { m.tab = 3; return m.rows(monotonic_us()); }();
            const MenuRow* row = find(rows, "bg_video");
            check(row && row->editable && row->value == "ON", "the control, not the AR9311's STATIC reading");
            check(row->help == "Its own words." && row->warning == "Careful." && row->live, "its help, warning and live");
            edit(c, "bg_video");
            c.key(Key::Down);
            check(applied.size() == 1 && applied[0].first == "bg_video" && applied[0].second == 0, "applied on the step");
            check(!m.pending("bg_video"), "never pending");
            bg.value = 0;   // the receiver took it
            c.key(Key::Left);
            check(m.stage == MenuStage::Browse && find(m.rows(monotonic_us()), "bg_video")->value == "OFF", "out of it, where it was put");
        }
        // A control that waits for OK, cancelled: back to where it was.
        {
            Model m; Controller c(m);
            int applied = 0;
            c.apply_receiver = [&](const std::string&, int) { ++applied; return std::string(); };
            auto& src = m.backend.controls["dvr_source"];
            src.known = src.enabled = true; src.value = 0;
            src.choices = {{0, "FPV"}, {1, "SCREEN"}};
            src.choice_help = {"The stream.", "The screen."};
            edit(c, "dvr_source");
            check(find(m.rows(monotonic_us()), "dvr_source")->help == "The stream.", "the help of the value it is on");
            c.key(Key::Down);
            check(applied == 0 && m.pending("dvr_source") && m.option_index() == 1, "stepped: pending, not applied");
            check(find(m.rows(monotonic_us()), "dvr_source")->help == "The screen.", "the help follows the value shown");
            c.key(Key::Enter);
            check(applied == 1 && !m.pending("dvr_source"), "OK applies it");
        }
        // Each blade opens on its receiver's first section.
        {
            Model m; Controller c(m);
            m.menu.first_tab[1] = 1;
            m.backend.vrx.connected = true;
            c.open_menu(); c.key(Key::Right); c.key(Key::Enter);
            check(m.tab == 1, "the air blade on RADIO");
        }
        // DVR > Format: checked when the tab is looked at, armed by a first
        // OK, started by a second (not a double press), taken back by leaving.
        {
            FormatCardFlow<FakeCard> f;
            BackendState b;
            const uint64_t t = 10000000;
            check(FakeCard::checks == 0, "nothing run at the start");
            f.update(true, false, t);
            check(FakeCard::checks == 1, "checked when the tab is looked at");
            bool refused = false;
            try { f.enter(t, "STOP RECORDING FIRST"); } catch (const std::runtime_error&) { refused = true; }
            check(refused && !f.armed(t), "not while recording");
            f.enter(t, "");
            f.control(b, t + 1000);
            check(f.armed(t + 1000) && b.controls["format_card"].hint == "ENTER: ERASE ALL", "a first OK arms it");
            f.enter(t + 100000, "");
            check(FakeCard::starts == 0, "a double press is not a second answer");
            f.update(true, false, t + 200000);
            check(!f.armed(t + 200000), "leaving the row takes it back");
            f.enter(t + 300000, "");
            f.enter(t + 1300000, "");
            check(FakeCard::starts == 1 && f.formatting(), "the second OK starts it");
            FakeCard::outcome = "Formatted";
            check(f.update(true, true, t + 2000000) && !f.formatting() && f.result() == "Formatted", "how it went, read");
        }
        // The rows every receiver makes the same way.
        {
            BackendState b;
            trick_controls(b, 2, 1234);
            check(b.controls["trick_mode"].text == "ON" && b.controls["trick_mode"].live &&
                  b.controls["trick_mode"].help.find("Best flight: 1234.") != std::string::npos, "Trick Score");
            dvr_source_control(b, true, true);
            check(b.controls["dvr_source"].text == "SCREEN" && b.controls["dvr_source"].choice_help.size() == 2, "Source");
            dvr_storage_controls(b, "/mnt/dvr", int64_t(3) << 30);
            check(b.controls["space"].text == "3.0 GB" && storage_text(-1) == "--" && storage_text(512 << 20) == "512 MB",
                  "Space Left");
        }
        std::puts("PASS: rows applied on OK or as they are stepped, and a receiver's own controls");
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
}
