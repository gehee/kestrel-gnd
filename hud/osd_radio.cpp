// The link's parts and the air unit's as the HUD takes them (hud/parts.hpp),
// the camera's settings as the air unit reports them, the FC's bytes, and
// the link's settings as the menu shows them.
#include "hud/osd_detail.hpp"
#include "dvr/dvr.hpp"

#include <pthread.h>
#include <thread>
#include <sched.h>
#include <unistd.h>
#include <sys/syscall.h>
#include <sys/resource.h>


void OSD::apply_camera_config(int ev_x10, int sat, int contrast, int sharp,
                              int scene, int awb, int angle,
                              int dnr3d, int focus) {
    for (int i = 0; i < kEvCount; i++)      if (kEvSteps[i]    == ev_x10)  menu_cam_ev      = i;
    for (int i = 0; i < kWbCount; i++)      if (wb_kelvin(i)   == awb)     menu_cam_wb      = i;
    if (awb == -1) menu_cam_wb = kWbLock;
    menu_cam_sat      = std::min(kCamSatMax,      std::max(0, sat));
    menu_cam_contrast = std::min(kCamContrastMax, std::max(0, contrast));
    menu_cam_sharp    = std::min(kCamSharpMax,    std::max(0, sharp));
    for (int i = 0; i < kSceneCount; i++) if (kSceneVals[i] == scene) menu_cam_scene = i;
    menu_cam_flip = angle ? 1 : 0;
    for (int i = 0; i < kDnrCount; i++)   if (kDnrVals[i]   == dnr3d) menu_cam_3dnr  = i;
    if (dnr3d == 1) menu_cam_3dnr = 4;   // the old Off: the air runs the bin's, as Auto
    menu_cam_focus = focus ? 1 : 0;
}

void OSD::apply_camera_dnr(int dnr3d) {
    for (int i = 0; i < kDnrCount; i++) if (kDnrVals[i] == dnr3d) menu_cam_3dnr = i;
    if (dnr3d == 1) menu_cam_3dnr = 4;   // the bin's own: Auto
}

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
    // The analog receiver: while it runs, the HUD's link is its signal - up
    // while a picture is locked, on its frequency - and the HD link's
    // figures (whatever the radio last published) are not shown.
    if (parts_.analog) {
        radio_synced_ += parts_.analog->version();
        analog_ = parts_.analog->state();
        // Since when there has been no picture (0: there is one).
        if (analog_.locked || !analog_on()) analog_unlocked_us_ = 0;
        else if (!analog_unlocked_us_) analog_unlocked_us_ = get_time_us();
        if (analog_.mode != analog_seen_mode_ &&
            (analog_.mode == gnd::ANALOG_ON || analog_.mode == gnd::ANALOG_OFF)) {
            analog_seen_mode_ = analog_.mode;
            an_rows_.seed(analog_);
        }
        // Its settings changed (a preset loaded, the picture reset, a channel
        // tuned from the channel page): the rows show them. (A row's own
        // change comes back as the same value.)
        {
            uint32_t sig = 2166136261u;
            auto mix = [&](int v) { sig = (sig ^ (uint32_t)v) * 16777619u; };
            mix(analog_.freq_mhz); mix(analog_.sharpness); mix(analog_.noise_reduction); mix(analog_.colour);
            for (int v : analog_.opt) mix(v);
            if (sig != an_follow_sig_) {
                an_follow_sig_ = sig;
                if (analog_.mode == gnd::ANALOG_ON) an_rows_.follow(analog_);
            }
        }
        if (analog_on()) {
            gnd::LinkStats a{};
            a.state = analog_.locked ? gnd::kLinkUp : 0;
            a.active = analog_.locked;
            a.tx_freq = a.rx_freq = analog_.freq_mhz;
            a.bw_step = -1;
            a.snr = analog_.cn_db;
            a.last_update_ms = (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count();
            osd_vars.radio_link = a;
        }
    }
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
    // The mode the air unit runs, or is about to be asked for: the row shows
    // it rather than the built-in default.
    if (c.mode_n != seen.mode_n && c.video_mode >= 0 && c.video_mode < (int)video_mode_names.size())
        menu_video_mode = c.video_mode;
    if (c.camera_n != seen.camera_n)
        apply_camera_config(c.ev_x10, c.sat, c.contrast, c.sharp, c.scene, c.awb, c.angle, c.dnr3d, c.focus);
    if (c.dnr_n != seen.dnr_n) apply_camera_dnr(c.dnr3d);
    if (c.angle_n != seen.angle_n) menu_cam_flip = c.angle ? 1 : 0;
    seen = c;
    if (air_unit_.standby_n != standby_seen_n_) {
        // The row in step with the air's own report - but not while the menu
        // is open, so a force the user is dialling in is not clobbered.
        air_standby = air_unit_.standby;
        if (!menu_open) menu_ar_standby = air_unit_.standby;
    }
    standby_seen_n_ = air_unit_.standby_n;
    // Its power levels known: the TX Power row holds the power chosen, shown
    // (and sent on Enter) fitted to this air unit - not before it has said
    // what it is (a Lite+ would be offered a Lite's).
    if (air_radio_.levels_n != levels_seen_n_ && !menu_open) menu_ar_power = link_view().tx_power_want_mw;
    levels_seen_n_ = air_radio_.levels_n;
}

void OSD::analog_dvr() {
    const bool on = analog_on();
    // DVR > When Signal Lost PAUSE: the screen recording takes nothing in
    // while the analog receiver has no picture.
    DvrRecorder::instance().set_paused(on && menu_dvr_on_loss == 1 && analog_.mode == gnd::ANALOG_ON &&
                                       !analog_.locked);
    if (on != analog_dvr_screen_) {
        analog_dvr_screen_ = on;
        // (No recording runs across the switch: the switch stops it, and a
        // recording cannot start before the switch has begun - the mode is
        // ENTERING by the time this sees it, and REC's screen mode is set
        // here before the picture comes.)
        DvrRecorder::instance().set_screen_mode(on || dvr_screen);
        menu_dvr_source = dvr_source_now();
        printf("osd: REC records %s\n", on || dvr_screen ? "the screen" : "the FPV stream");
    }
    // The recording the switch stopped, again once the receiver has got where
    // it was sent - or settled back after a switch that failed (seen under
    // way, or 20 s on) - with its source. Not at once: when Enter is pressed
    // the receiver is still settled in the mode it is leaving. Off the HUD's
    // thread: a start waits for the last recording to be written out.
    const int m = analog_.mode;
    const bool settled = m == gnd::ANALOG_ON || m == gnd::ANALOG_OFF;
    if (dvr_resume_ == 1 && !settled) dvr_resume_ = 2;
    if (dvr_resume_ && settled &&
        (m == dvr_resume_to_ || dvr_resume_ == 2 || get_time_us() - dvr_resume_us_ > 20000000)) {
        dvr_resume_ = 0;
        printf("osd: REC again after the switch\n");
        std::thread([] {
            if (!DvrRecorder::instance().is_recording()) DvrRecorder::instance().toggle();
        }).detach();
    }
}

// The HUD's thread at normal priority while the analog receiver runs, its
// own real-time role again once it has stopped.
void OSD::analog_sched() {
    const bool low = analog_on();
    if (low == analog_sched_low_) return;
    analog_sched_low_ = low;
    if (low) {
        // Off core 0 as well: the tracking thread keeps it busy, and a
        // normal thread pinned there (the OSD role's core) waits behind it -
        // the menu crawled. Cores 1 and 2: the demodulator workers' (nice
        // -20), which leave room; 3 is the USB reader's.
        struct sched_param z = {};
        pthread_setschedparam(pthread_self(), SCHED_OTHER, &z);
        cpu_set_t set;
        CPU_ZERO(&set);
        CPU_SET(1, &set);
        CPU_SET(2, &set);
        pthread_setaffinity_np(pthread_self(), sizeof set, &set);
        // At the workers' own weight (nice -20): at nice 0 the HUD had what
        // they left, and a frame was cut up by them - the stats screen's took
        // 20 ms on average, 92 ms at p99 (its layer rebuilt twice a second);
        // at -20 13 and 57, its 23% of a core shared fairly with them, the
        // pictures' latency unchanged.
        setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), -20);
        printf("osd: nice -20 on cores 1-2 while the analog receiver runs\n");
    } else {
        setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 0);
        SchedulingHelper::configure_thread(SchedulingHelper::ThreadRole::OSD);
    }
}
