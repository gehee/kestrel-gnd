// The UI's preferences in the settings file: a round trip, the keys as the
// VRX Pro writes them, and the AR9311s' older file moved in once.
#include "ui/preferences.hpp"
#include "ui/settings.hpp"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <stdexcept>
#include <string>
#include <unistd.h>
#include <vector>
using namespace kestrel_ui;
namespace {
void check(bool ok, const std::string& why) {
    if (!ok) throw std::runtime_error(why);
    std::printf("ok: %s\n", why.c_str());
}
void write(const std::string& path, const std::string& text) { std::ofstream(path) << text; }
bool exists(const std::string& path) { return access(path.c_str(), F_OK) == 0; }
}  // namespace

int main() {
    try {
        const char* root = std::getenv("TMPDIR");
        std::string pattern = std::string(root ? root : "/tmp") + "/kestrel-ui-prefs-XXXXXX";
        std::vector<char> dir(pattern.begin(), pattern.end()); dir.push_back('\0');
        if (!mkdtemp(dir.data())) throw std::runtime_error("Cannot create a test directory");
        const std::string conf = std::string(dir.data()) + "/receiver.conf";
        const std::string old = std::string(dir.data()) + "/ui.conf";

        {   // Nothing saved: the defaults given, untouched.
            Settings s; s.load(conf);
            check(load_preferences(s) == UiPreferences{}, "An empty settings file gives the defaults");
            UiPreferences c;
            bool clocks = true;
            const int when[] = {0, 1, 1, 2, 2};
            for (int i = 0; i <= 4; ++i) { c.clock = i; clocks &= c.clock_when() == when[i] && (i == 0 || c.clock_24h() == (i % 2 == 0)); }
            check(clocks, "The clock's row as when (never, idle, always) and how (12H, 24H)");
            UiPreferences mine; mine.dynamic = 2; mine.clock = 2;
            check(load_preferences(s, mine) == mine, "A receiver's own defaults hold until the user picks");
        }
        UiPreferences p;
        p.theme = 2; p.fps = 30; p.details = false; p.repeat = false; p.per_cell = false; p.clock = 3;
        p.bf_osd = true; p.debug = true; p.dynamic = 3; p.ui_scale = 13; p.link_edge_warning = false;
        p.fps_counter = true; p.battery = 1; p.battery_cells = 4; p.voltage_offset_mv = 850; p.hud_warnings = true;
        p.beeps = kBeepKeys | kBeepPairing; p.supply_warning = false; p.rec_on_arm = true;
        {
            Settings s; s.load(conf); store_preferences(s, p); s.flush();
            Settings back; back.load(conf);
            check(load_preferences(back) == p, "Every preference survives the settings file");
            check(load_preferences(back).hud == 1 && back.get(hud::setting::hud_warnings),
                  "ALERTS > Craft Battery's SCREEN is hud_warnings, beside the canopy");
            check(!back.get(hud::setting::supply_warning), "Receiver Battery's SCREEN off is supply_warning false");
            check(back.get(hud::setting::clock_show) == 2 && back.get(hud::setting::clock_mode) == 1,
                  "ON 12H is clock_show ALWAYS, clock_mode 12H, as the VRX Pro keeps them");
            check(back.get(hud::setting::volt_mode) == 1, "PACK is the VRX Pro's volt_mode 1");
            check(back.get(hud::setting::beeps) == 10, "ALERTS: Key Press and Pairing Tones on, as beeps 10");
        }
        {   // Only what is in the file or not the receiver's default: no keys of the other receiver's rows.
            write(conf, "");
            Settings s; s.load(conf); store_preferences(s, UiPreferences{}); s.flush();
            Settings back; back.load(conf);
            check(back.all_text().empty(), "The defaults write nothing");
            UiPreferences vrx; vrx.hud = 1; vrx.bf_osd = true; vrx.clock = 2; vrx.dynamic = 2;
            UiPreferences mine = vrx; mine.hud = 2;
            store_preferences(back, mine, vrx); back.flush();
            Settings again; again.load(conf);
            check(again.text(hud::setting::hud_overlay) == "2" && again.text(hud::setting::key_repeat).empty() &&
                  again.text(hud::setting::rx_battery).empty() && again.text(hud::setting::ui_fps).empty(),
                  "A change writes its own key, not the other receiver's");
            check(load_preferences(again, vrx) == mine, "...and reads back the same");
            mine.hud = 1; store_preferences(again, mine, vrx); again.flush();
            Settings last; last.load(conf);
            check(last.text(hud::setting::hud_overlay) == "1", "Back to the default is written over the old choice");
        }
        {   // Only older keys in the file: a choice back to the default is written over them.
            write(conf, "hud_style: 0\nhud_detail: 1\nmsp_mode: 0\nshow_clock: false\n");
            Settings s; s.load(conf);
            UiPreferences vrx; vrx.hud = 1; vrx.bf_osd = true; vrx.clock = 2;
            const UiPreferences old = load_preferences(s, vrx);
            check(old.hud == 2 && !old.bf_osd && old.clock == 0, "The older keys read as ARENA, no OSD, no clock");
            store_preferences(s, vrx, vrx); s.flush();
            Settings back; back.load(conf);
            check(load_preferences(back, vrx) == vrx, "Back to the defaults sticks over the older keys");
        }
        {   // A file the VRX Pro wrote, older keys and all.
            write(conf, "hud_overlay: 2\nclock_show: 1\nclock_mode: 2\nvolt_mode: 0\nui_scale: 1.200000\n"
                        "hud_reactivity: true\nbf_osd: -1\nmsp_mode: 0\nhud_theme: 1\n");
            Settings s; s.load(conf);
            const auto v = load_preferences(s);
            check(v.hud == 2 && v.clock == 2 && v.per_cell && v.ui_scale == 12 && v.dynamic == 2 && !v.bf_osd && v.theme == 1,
                  "The VRX Pro's keys read as the same choices");
            store_preferences(s, v); s.flush();
            Settings back; back.load(conf);
            check(back.get(hud::setting::hud_overlay) == 2, "ARENA is kept as ARENA");
            auto canopy = v; canopy.hud = 1; store_preferences(back, canopy);
            check(back.get(hud::setting::hud_overlay) == 1, "CANOPY chosen over ARENA is CANOPY");
            auto off = v; off.hud = 0; store_preferences(back, off);
            check(back.get(hud::setting::hud_overlay) == 0, "The HUD off is OFF");
        }
        {
            write(conf, "hud_detail: 0\nshow_clock: false\n");
            Settings s; s.load(conf);
            const auto v = load_preferences(s);
            check(!v.hud && v.clock == 0, "The oldest keys (hud_detail, show_clock) are read as the VRX Pro reads them");
        }
        {   // The AR9311s' older file moves in once.
            unlink(conf.c_str());
            write(old, "KESTREL_UI_SETTINGS=1\ntheme=2\nhud=2\nclock=4\nper_cell=0\nvoltage_offset_mv=100\n");
            Settings s; s.load(conf);
            check(migrate_preferences_file(old, s, conf), "The older file is moved in");
            check(!exists(old) && exists(old + ".migrated"), "It is set aside once its values are in the settings file");
            Settings back; back.load(conf);
            const auto v = load_preferences(back);
            check(v.theme == 2 && v.hud && v.hud_warnings && v.clock == 4 && !v.per_cell && v.voltage_offset_mv == 100,
                  "Its values read back from the settings file");
            check(!migrate_preferences_file(old, s, conf), "Only once");
            write(old, "UNRELATED=1\n");
            bool refused = false;
            try { migrate_preferences_file(old, s, conf); } catch (const std::exception&) { refused = true; }
            check(refused && exists(old), "A file it cannot read is refused and left where it is");
            unlink(old.c_str()); unlink((old + ".migrated").c_str());
        }
        unlink(conf.c_str()); rmdir(dir.data());
        std::puts("PASS: UI preferences in the settings file");
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
}
