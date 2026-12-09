// The ARENA HUD's words (ui/arena.hpp), as both receivers show them: which
// rows each panel has with and without a link and video, at ARENA and ARENA
// FULL, and that a value a receiver does not have leaves its row (or figure)
// out instead of showing one nobody measured.
#include "ui/arena.hpp"
#include <cstdio>
#include <stdexcept>
#include <string>
using namespace kestrel_ui;
using namespace kestrel_ui::arena;
namespace {
void check(bool ok, const std::string& why) {
    if (!ok) throw std::runtime_error(why);
    std::printf("ok: %s\n", why.c_str());
}
std::string texts(const Panel& p) {
    std::string out;
    for (const auto& r : p.rows) out += (out.empty() ? "" : " / ") + r.lead.text + r.text.text;
    return out;
}
bool near(float a, float b) { return a > b - 1e-5f && a < b + 1e-5f; }
bool has(const Panel& p, const std::string& start) {
    for (const auto& r : p.rows) if (r.text.text.rfind(start, 0) == 0) return true;
    return false;
}
const Row* row(const Panel& p, const std::string& start) {
    for (const auto& r : p.rows) if (r.text.text.rfind(start, 0) == 0) return &r;
    return nullptr;
}
// The VRX Pro: every reading it has, linked, with video.
Input vrx_pro(bool full) {
    Input in;
    in.full = full; in.video_active = true; in.width = 1280; in.height = 720; in.fps = 60; in.mbps = 18.4f;
    in.latency_ms = 24.5f; in.latency_max_ms = 31.0f; in.to_scanout = true;
    in.bar_ms = {12, 4, 5, 3.5f};
    in.have_breakdown = in.have_air = true; in.air_ms = 12; in.dec_ms = 9; in.disp_ms = 3.5f;
    in.connected = true; in.rx_mcs = 10; in.quality = 0.8f; in.have_snr = true; in.snr = 22.0f; in.power = "500mW";
    in.have_gains = in.have_fec = in.have_rate = in.have_band = true;
    in.gains_cur = 3; in.gains_max = 7; in.fec_error = 0.05f; in.rx_mbps = 24.35f; in.freq_mhz = 5839; in.bw_step = 4;
    return in;
}
// The AR9311: the total latency only (no MAX, no breakdown); the link's own
// readings only while it is up.
Input ar9311(bool full, bool linked) {
    Input in;
    in.full = full; in.video_active = linked; in.width = 1920; in.height = 1080; in.fps = 60; in.mbps = linked ? 20.0f : 0;
    in.latency_ms = linked ? 28.0f : -1; in.have_latency_max = false; in.to_scanout = true;
    in.bar_ms = {linked ? 28.0f : 0, 0, 0, 0};
    in.connected = linked; in.rx_mcs = linked ? 12 : -1; in.quality = linked ? 1.0f : 0;
    in.have_snr = in.have_gains = in.have_fec = in.have_rate = in.have_band = linked;
    in.snr = 30; in.gains_cur = 2; in.gains_max = 7; in.fec_error = 0.02f; in.rx_mbps = 30.5f; in.freq_mhz = 5800; in.bw_step = 5;
    return in;
}
}  // namespace

int main() {
    try {
        // The rungs and the health.
        check(rung(-1) == -1 && rung(0) == -1 && rung(1) == 0 && rung(4) == 1 && rung(12) == 6 && rung(14) == 6, "MCS rungs: at or below");
        check(rung_level(-1) == 0 && rung_level(6) == 1.0f, "Gauge: no rung empty, top rung full");
        check(link_quality(-1, 30, 0) == 0, "Health: none without a rung");
        check(near(link_quality(6, kMcsDownDb[6] + 3, 0.05f), 0.5f), "Health: 3 dB of margin is half");
        check(near(link_quality(6, 40, 0.30f), 0.5f), "Health: 30% LDPC errors is half, whatever the margin");
        QualityAverage avg;
        check(avg.update(true, 1.0f) == 1.0f && near(avg.update(true, 0.0f), 0.9f) && avg.update(false, 0.2f) == 0.2f && near(avg.value, 0.9f),
              "Health: smoothed while connected, the raw reading (unsmoothed) without");

        // VRX Pro, ARENA: three rows on the right (power on the LINK row), the latency and video on the left.
        auto v = view(vrx_pro(false));
        check(texts(v.left) == "LATENCY (to scan-out): 24.5ms | MAX: 31.0ms / 1280x720 | 60 FPS | 18.4 Mbps", "VRX Pro ARENA left: " + texts(v.left));
        check(texts(v.right) == "LINK 80%  +12.5 dB  500mW / RX MCS8  24.35 Mbps", "VRX Pro ARENA right: " + texts(v.right));
        check(v.left.bars.size() == 1 && v.left.bars[0].parts.size() == 4 && v.left.bars[0].parts[0].value == 12 / 50.0f,
              "VRX Pro: the latency bar in four stages, each its share of 50 ms");
        check(v.right.bars.size() == 2 && v.right.bars[0].parts[0].value == rung_level(rung(10)) && v.right.bars[1].parts[0].value == 0.8f,
              "VRX Pro: the gauge is the rung over the health strip");
        // ARENA FULL: the diagnostics.
        v = view(vrx_pro(true));
        check(texts(v.left) == "LATENCY (to scan-out): 24.5ms | MAX: 31.0ms / [air:12.0, dec:9.0, disp:3.5] / 1280x720 | 60 FPS | 18.4 Mbps",
              "VRX Pro ARENA FULL left: " + texts(v.left));
        check(texts(v.right) == "LINK 80%  +12.5 dB / SNR: 22.0 dB  PWR: 500mW / Gain: 3/7  LDPC: 95.00% / RX MCS8  24.35 Mbps / 5839 MHz  BW: 20 MHz",
              "VRX Pro ARENA FULL right: " + texts(v.right));
        // Rows rise from the bar, one step each.
        check(row(v.left, "LATENCY")->y == 0.07f && row(v.left, "[air")->size == 0.058f && row(v.right, "LINK")->y == 0.075f,
              "Rows rise from the bars as the VRX Pro drew them");

        // The VRX Pro without video and link: grey, and its words for nothing.
        Input idle = vrx_pro(true);
        idle.video_active = idle.connected = false; idle.rx_mcs = -1; idle.quality = 0;
        v = view(idle);
        check(has(v.left, "LATENCY (gnd): 0.0ms | MAX: 0.0ms") && has(v.left, "- | 0 FPS | 0.0 Mbps") && has(v.left, "[dec:0.0, disp:0.0]  (ground)"),
              "VRX Pro, no video: " + texts(v.left));
        check(texts(v.right).rfind("IDLE | LINK 0%", 0) == 0 && has(v.right, "RX MCS-  24.35 Mbps"), "VRX Pro, no link: " + texts(v.right));
        check(v.right.bars.size() == 1 && v.right.bars[0].parts[0].value == 1 && v.right.rows[0].text.rgb[0] == 0.5f,
              "No link: the gauge full in amber, the rows at half");
        check(v.left.rows[0].text.rgb[0] == 0.5f, "No video: the left panel at half");
        Input standby = vrx_pro(false); standby.standby = true;
        check(view(standby).right.rows[0].lead.text == "STANDBY | ", "The VTX in standby flags the LINK row");
        Input video_only = vrx_pro(false); video_only.latency_ms = 0;
        check(has(view(video_only).left, "LATENCY (gnd): -- | MAX: --"), "Video, no latency measured: --, not a number");
        Input rec = vrx_pro(false); rec.rec_active = true; rec.rec_secs = 75;
        v = view(rec);
        check(v.left.rows.back().text.text == "   REC  1:15" && v.left.rows.back().rec_mark, "Recording: REC and the time, with the mark");
        rec.rec_active = false; rec.rec_failed = "CARD FULL";
        check(view(rec).left.rows.back().text.text == "   CARD FULL", "Recording off by itself: why");
        check(!has(view(vrx_pro(false)).left, "   REC"), "Not recording: no REC row");

        // The AR9311, linked: no MAX, no breakdown; every FULL row on the right from the radio.
        v = view(ar9311(true, true));
        check(texts(v.left) == "LATENCY (to scan-out): 28.0ms / 1920x1080 | 60 FPS | 20.0 Mbps", "AR9311 ARENA FULL left: " + texts(v.left));
        check(texts(v.right) == "LINK 100%  +15.3 dB / SNR: 30.0 dB  PWR: -- / Gain: 2/7  LDPC: 98.00% / RX MCS10  30.50 Mbps / 5800 MHz  BW: 40 MHz",
              "AR9311 ARENA FULL right: " + texts(v.right));
        check(v.left.bars[0].parts[0].value == 28 / 50.0f && v.left.bars[0].parts[1].value == 0, "AR9311: the latency bar in one part, the total");
        // No link: only what is known.
        v = view(ar9311(true, false));
        check(texts(v.left) == "LATENCY (to scan-out): -- / - | 0 FPS | 0.0 Mbps", "AR9311 no link left: " + texts(v.left));
        check(texts(v.right) == "IDLE | LINK 0% / RX MCS-", "AR9311 no link right, no FULL rows: " + texts(v.right));
        check(v.left.bars[0].parts[0].value == 0, "AR9311 no link: the latency bar empty");
        // Linked, a value missing: its row goes, or only its figure.
        Input part = ar9311(true, true);
        part.have_snr = false; part.have_band = false; part.have_fec = false; part.have_rate = false;
        v = view(part);
        check(texts(v.right) == "LINK 100% / Gain: 2/7 / RX MCS10", "AR9311 missing SNR, LDPC, rate, band: " + texts(v.right));
        part.have_gains = false;
        check(!has(view(part).right, "Gain") && !has(view(part).right, "LDPC"), "Neither gains nor LDPC: no such row");
        // With the air delay from the radio: the bar air + ground, FULL's row the two.
        Input air = ar9311(true, true); air.have_air = air.have_breakdown = true; air.have_stages = false; air.air_ms = 20;
        air.bar_ms = {20, 0, 8, 0};
        v = view(air);
        check(texts(v.left) == "LATENCY (to scan-out): 28.0ms / [air:20.0, ground:8.0] / 1920x1080 | 60 FPS | 20.0 Mbps", "AR9311 with the air delay: " + texts(v.left));
        air.full = false;
        check(!has(view(air).left, "[air"), "ARENA: no breakdown row");
        air.full = true; air.video_active = false;
        check(!has(view(air).left, "[air"), "No video: no breakdown row (nothing measured)");
        Input video_no_latency = ar9311(false, true); video_no_latency.latency_ms = -1;
        check(has(view(video_no_latency).left, "LATENCY (to scan-out): --") && view(video_no_latency).left.rows[0].text.text.find("MAX") == std::string::npos,
              "AR9311 video without a latency: --, no MAX");

        // The segments as stacked_bar lit them.
        Bar bar{0, 0.04f, {{0.5f, {}}, {0.25f, {}}}};
        auto c = segments(bar, 34);
        check(c[0] == 17 && c[1] == 8, "Segments: each part its share, rounded down");
        bar.parts = {{1.6f, {}}};
        c = segments(bar, 34);
        check(c[0] >= 33 && c[0] <= 34, "Segments: past the end, cut to the bar (as stacked_bar)");
        check(bar_segments(1.0f) == 34 && bar_segments(2.0f) == 68, "34 segments at 1.0x, twice at 2.0x");
        std::printf("arena: all passed\n");
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
}
