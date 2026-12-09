#pragma once
#include <array>
#include <string>
#include <vector>

// The ARENA HUD (HUD > HUD Style ARENA, ARENA FULL): what it says, for both of
// its renderers - the VRX Pro's GLES OSD (hud/hud_arena.cpp) and the AR9311s'
// software HUD (ui_lvgl/hud_view.cpp) - so the two cannot drift apart. A panel
// on each side: latency and the video on the left, the link on the right.
// Words, colours, the bars' parts and where each sits; no drawing.
namespace kestrel_ui::arena {
using Rgb = std::array<float, 3>;

// The radio's MCS rungs, and the SNR margin each needs before it steps down
// (dB). The radio walks these seven, not MCS 0..12 continuously: the SET 36
// adaptation policy in the stock capture we replay (kStockRfSetup); the
// margins are stock's own thresholds, bytes 8..9 of those entries, read as
// dB x100 (inferred: monotonic across all seven rungs).
inline constexpr int kMcsLadder[] = {1, 2, 5, 7, 8, 10, 12};
inline constexpr float kMcsDownDb[] = {0.29f, 0.65f, 1.19f, 2.41f, 4.75f, 9.47f, 14.66f};
inline constexpr int kMcsRungs = int(sizeof(kMcsLadder) / sizeof(kMcsLadder[0]));
// The rung at or below the radio's receive MCS index; -1: below the ladder or none.
int rung(int rx_mcs);
// The gauge's blocks: the rung over the ladder. A working link never shows an
// empty bar: the lowest rung is 1/7; no rung is empty.
float rung_level(int rung);
// The link's health, 0..1: the smaller of the SNR margin above the current
// rung's downshift (full at 6 dB) and the pre-FEC codeword errors (3-8% is the
// FEC working; falls above 10%, dead at 50%). 0 without a rung.
float link_quality(int rung, float snr_db, float fec_error);
// Smoothed once, so the gauge's strip and the LINK figure cannot disagree.
// Only while connected: a dropped link would decay it with readings that mean
// nothing.
struct QualityAverage {
    float value = -1;
    float update(bool connected, float raw) {
        if (!connected) return raw;
        value = value < 0 ? raw : 0.9f * value + 0.1f * raw;
        return value;
    }
};

// What a receiver knows, in its own words; each "have" false leaves its row
// out (or its figure, where the row says more) rather than show a number
// nobody measured.
struct Input {
    bool full = false;                  // ARENA FULL: the diagnostics rows
    // The left panel: the video.
    bool video_active = false;          // pictures on screen, lately
    int width = 0, height = 0, fps = 0;
    float mbps = 0;                     // the video's rate
    float latency_ms = 0;               // > 0: measured
    bool have_latency_max = true;       // MAX beside it (a receiver that keeps none: false)
    float latency_max_ms = 0;
    bool to_scanout = false;            // capture to scan-out; else arrival to vblank, "(gnd)"
    // The bar's parts, ms: processing (or the air's whole delay), net,
    // decode, display. A receiver with only the total gives it as the first.
    std::array<float, 4> bar_ms{};
    // FULL's breakdown row ("[air:, dec:, disp:]"), only where it is measured;
    // a receiver without the ground's stages (have_stages) gives the air and
    // the rest ("[air:, ground:]").
    bool have_breakdown = false, have_air = false, have_stages = true;
    float air_ms = 0, dec_ms = 0, disp_ms = 0;
    bool rec_active = false;
    unsigned rec_secs = 0;
    std::string rec_failed;             // why recording went off by itself, lately
    // The right panel: the link.
    bool connected = false;
    int rx_mcs = -1;                    // the radio's receive MCS index; < 0: none yet
    float quality = 0;                  // link_quality, smoothed (QualityAverage)
    bool have_snr = false;
    float snr = 0;                      // dB
    std::string power;                  // the air unit's TX power, as the HUD words it; empty: "--"
    bool standby = false;               // the VTX in standby (not the Auto Standby setting)
    bool have_gains = false;
    int gains_cur = 0, gains_max = 0;
    bool have_fec = false;
    float fec_error = 0;                // pre-FEC codeword error ratio
    bool have_rate = false;
    float rx_mbps = 0;                  // what the radio receives
    bool have_band = false;
    int freq_mhz = 0;                   // 0: not known (the row gives the bandwidth alone)
    int bw_step = -1;                   // gnd::bw_step_label
};
// The colours a receiver's theme gives: the measured (cyan) and the live (lime).
// The rest are fixed: warnings, and the latency bar's stages.
struct Palette {
    Rgb data{0.0f, 0.9f, 1.0f};
    Rgb live{0.7f, 1.0f, 0.0f};
};
struct Span {
    std::string text;
    Rgb rgb{1, 1, 1};
};
// One line of type. y: its quad's bottom above the panel's first bar, and
// size: its height, both in world units at UI scale 1 (times the scale).
// lead: drawn before text, in its own colour (a mode flag: "STANDBY | ").
struct Row {
    float y = 0, size = 0.07f;
    Span text, lead;
    bool rec_mark = false;              // the red square before a REC row
};
// A bar of segments (VRX Pro stacked_bar), kBarWidth long: each part lights
// value of it, in its colour, at 0.9 alpha; past the edge it is cut.
struct Part {
    float value = 0;
    Rgb rgb{1, 1, 1};
};
struct Bar {
    float y = 0, height = 0;
    std::vector<Part> parts;
};
struct Panel {
    std::vector<Bar> bars;
    std::vector<Row> rows;
};
struct View {
    Panel left, right;                  // the right panel's rows and bars align right
};
inline constexpr float kBarWidth = 0.85f;
// The segments: kSegment wide with kSpacing after, in world units (not scaled).
inline constexpr float kSegment = 0.02f, kSpacing = 0.005f;
inline int bar_segments(float s) { return int(kBarWidth * s / (kSegment + kSpacing)); }
// How many of total segments each part lights, as stacked_bar counts them.
std::vector<int> segments(const Bar& bar, int total);
// The panels' layout at UI scale 1, world units (the VRX Pro's frustum at depth 3.2).
inline constexpr float kPanelWidth = 1.2f, kPanelHeight = 0.9f;
View view(const Input& in, const Palette& palette = {});
} // namespace kestrel_ui::arena
