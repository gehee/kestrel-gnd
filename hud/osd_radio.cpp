// The link's parts and the air unit's as the HUD takes them (hud/parts.hpp),
// the camera's settings as the air unit reports them, the FC's bytes, and
// the link's settings as the menu shows them.
#include "hud/osd_detail.hpp"


void OSD::drain_msp() {
    air::FcChunk c;
    while (parts_.fc.take(c)) {
        // The FC's screen starts over here (a new link, another aircraft):
        // what came before was parsed first, so none of it lands on the
        // clean grid.
        if (c.screen_reset) msp_osd.reset_screen();
        if (c.n) msp_osd.parse_bytes(c.b, c.n);
    }
}

// ---- the link -------------------------------------------------------------

void OSD::unknown_command(int code, int value) { printf("Unknown command 0x%x = %d\n", code, value); }

hud::LinkView OSD::link_view() const {
    return hud::link_view(parts_.radio.state(), parts_.air_radio.state(), parts_.encoder.state(), asked_);
}


void OSD::sync_radio() {
    // The renderer's latency samples too: this runs at every wake of the HUD's
    // loop, whatever it then draws (the gallery returns before the HUD's frame).
    drain_latency_frames();

    // Each version before its state: a newer state is never taken as seen.
    radio_synced_ = parts_.radio.version() + parts_.air_radio.version() + parts_.encoder.version();
    air_synced_ = parts_.air_unit.version() + parts_.camera.version();
    const gnd::RadioState rs = parts_.radio.state();
    osd_vars.radio_link = rs.link;
    link_distance_raw = rs.dist_raw;
    dist_m_ = rs.dist_m;
    rf_caps = rs.rf_caps;
    gnd_live_dbm_.store(rs.live_dbm, std::memory_order_relaxed);

    air_radio_ = parts_.air_radio.state();
    air_live_dbm_.store(air_radio_.live_dbm, std::memory_order_relaxed);
    air_unit_ = parts_.air_unit.state();
    const air::UnitState& as = air_unit_;
    air_feat_ = as.features;
    air_modes_said_ = as.modes_said;
    air_modes_ = as.video_modes;
    air_cam_ = as.cam_settings;
    air_stock_ = as.stock;
    air_max_bw_ = as.max_bw;
    vtx_low_power = as.low_power;
    vtx_temp_valid = as.vtx_temp_valid;
    vtx_cpu_c = as.vtx_cpu_c;
    handshake_sent_us_ = as.handshake_sent_us;
    follow_air(parts_.camera.state());

    const gnd::TimingState vt = parts_.timing.state();
    air_delay_ms = vt.air_delay_ms;
    air_delay_valid = vt.air_delay_valid;
    rsm_latency_ms = vt.rsm_ms;

    float mbps;
    while (parts_.radio.take_rate(mbps)) {
        osd_vars.video_bandwidth = mbps;
        osd_vars.bitrate_history.push_back(mbps);
        if (osd_vars.bitrate_history.size() > 50) osd_vars.bitrate_history.erase(osd_vars.bitrate_history.begin());
        log_csv_row();
    }
    gnd::ScanSample sc;
    while (parts_.radio.take_scan(sc)) apply_chan_scan(sc);
    air::Resend r;
    while (parts_.air_radio.take_resend(r)) {
        resend_hist_.push_back(r);
        if (resend_hist_.size() > 16384) resend_hist_.pop_front();
    }
    const uint64_t drops = parts_.radio.dropped() + parts_.air_radio.resends_dropped();
    if (drops != radio_drops_seen_) {
        printf("[OSD] the radio's rates, scans or resends came faster than the HUD took them: %llu dropped\n",
               (unsigned long long)drops);
        radio_drops_seen_ = drops;
    }
}

// The air unit's settings as it reports them, each report once: the menu
// follows its own values.
void OSD::follow_air(const air::CameraState& c) {
    air::CameraState& seen = camera_seen_;
    seen = c;
    if (air_unit_.standby_n != standby_seen_n_) {
        air_standby = air_unit_.standby;
    }
    standby_seen_n_ = air_unit_.standby_n;
    levels_seen_n_ = air_radio_.levels_n;
}
