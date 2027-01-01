// Host test of app/ascent_controls: what the AR9311 receivers' menu offers. DVR > Audio Record and
// Wind Filter are there only in a build that can encode the air unit's microphone into a recording
// (dvr::AudioEncoder::available(), handed in): without it the rows did nothing but have the air unit
// asked for sound that was thrown away.
#include <cstdio>
#include <string>

#include "app/ascent_controls.hpp"
#include "ui/menu_rows.hpp"
#include "ui/model.hpp"

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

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
    std::printf(fails ? "ascent_controls_test: %d FAILED\n" : "ascent_controls_test: ok\n", fails);
    return fails ? 1 : 0;
}
