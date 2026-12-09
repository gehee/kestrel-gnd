#pragma once
// The batteries as the HUD shows them, on every receiver: the flight pack's
// CELL and SAG tracks and its low-battery warning (ALERTS > AIR UNIT > Battery), and the
// receiver's own supply. Numbers and words only - each engine draws them
// (the VRX Pro's canopy in hud/hud_canopy.cpp, the AR9311s' through
// Controller::hud_data), and the AR9311s' beeper sounds off the same levels.
#include <cstdint>

namespace kestrel_ui {
// The CELL track: 3.3 V empty, 4.2 V full; 0 with no reading.
float cell_level(float cell_v);

// The SAG track: how far the cell sits under its own 10 s average - the
// drop under load, 0.5 V a full track. The average starts again after the
// link is lost or 5 s without a reading.
class CellSag {
public:
    // Each frame: whether the link is up, and the cell as read now (have:
    // a fresh reading).
    void update(uint64_t now, bool linked, bool have, float cell_v);
    float level(float cell_v) const;
    float average() const { return avg_; }
private:
    float avg_ = 0;
    uint64_t at_ = 0;
};

// The flight pack's warning, as the flight controller judges it (BfTelem::
// batt_alert, 1 low, 2 critical): 0 unless ALERTS > AIR UNIT > Battery shows it and the
// reading is fresh.
int pack_alert(bool warnings, bool fresh, int batt_alert);
// Critical: the headline blinks, dimmed every other 200 ms.
bool pack_blink_dim(int alert, uint64_t now);
// The word the state slot shows: LOW BATT or LAND NOW, taking turns every
// 1.2 s with the state when there is one (`state`: ARMED, the flight
// timer...). nullptr: the state's turn, or no warning.
const char* pack_warning(int alert, bool state, uint64_t now);
// A warning's CELL track never reads empty: at least this much shows.
constexpr float kWarnedCellLevel = 0.12f;

// The receiver's own supply (HUD > Battery Type, Battery Cells, Voltage
// Offset). Its reading with the offset the user set: 0 with no reading.
int supply_calibrated_mv(int raw_mv, int offset_mv);
// 0 fine, 1 low, 2 critical, -1 no reading. Per cell, over the pack the user
// set (`cells` 1-6, `li_ion`), else the cells inferred from the voltage
// (canopy::supply_cells): LiPo 3.5 / 3.3 V a cell, Li-ion 3.3 / 3.1 V.
int supply_alert(int millivolts, int cells, bool li_ion);
} // namespace kestrel_ui
