// The OSD: its construction, the HUD's thread (run) and how often it draws.
#include <unistd.h>
#include "hud/osd_detail.hpp"

// ---------------------------------------------------------------------------
// Async asset prefetch.
//
// The two heaviest startup items are pure CPU/Cairo work with no GL dependency:
//   * decoding /etc/kestrel/background.png  (~260 ms for a 5.7 MB image)
//   * rendering the "KESTREL" idle title via Cairo/FreeType (~50 ms)
// They used to run on the OSD thread *after* eglInitialize() (~285 ms on Mali)
// had already returned, so the big costs were serialized.
//
// osd_prefetch_assets_async() is called once from main() before DRM/EGL
// bring-up, so the Cairo decode runs on another core while the GPU driver
// initializes. init_images() then only uploads the already-decoded pixels.
// ---------------------------------------------------------------------------
// Same idea for --menu: set before the OSD exists, read once when it starts.
static bool s_menu_at_start = false;
static int  s_menu_start_tab = -1;
void osd_set_menu_at_start(bool on) { s_menu_at_start = on; }
// Which tab --menu opens on. -1 leaves whatever the menu would pick.
void osd_set_menu_start_tab(int t) { s_menu_start_tab = t; }

OSD::OSD(const hud::Parts& parts, Settings& settings, std::shared_ptr<display::Display> dev_,
         std::unique_ptr<render::Canvas> canvas, std::unique_ptr<display::HudLayer> layer,
         int refresh_frequency_ms_, std::atomic<bool>* signal_stop, bool console_stats_) :
    settings_(settings),
    dev(dev_), 
    layer_(std::move(layer)),
    refresh_frequency_ms(refresh_frequency_ms_),
    console_stats(console_stats_),
    signal_stop(signal_stop),
    parts_(parts) {
    // The FC's raw MSP responses into the recording's JSON track (the unified
    // recording, dvr/camera_track.hpp): every frame drain_msp() parses, on
    // this OSD's thread. Set here, before that thread starts.
    msp_osd.set_frame_tap([](uint16_t f, const uint8_t* p, size_t n) {
        DvrRecorder::instance().inbox().put_msp(f, p, n, dvr::rec_now_us());
    });
    // What wakes the HUD's loop: a change to what it shows, each scan sample
    // and video rate, the FC's bytes when they start coming (taken at most
    // every 33 ms).
    parts_.radio.watch(&hud_wake_);
    parts_.air_radio.watch(&hud_wake_);
    parts_.encoder.watch(&hud_wake_);
    parts_.air_unit.watch(&hud_wake_);
    parts_.camera.watch(&hud_wake_);
    parts_.fc.watch(&hud_wake_);
    if (parts_.analog) parts_.analog->watch(&hud_wake_);
    // A trick landed, a combo banked, a flight over: the IMU thread wakes it too.
    motion::Tricks::get().watch(&hud_wake_);
    tid_dvr_menu_active = false;
    tid_dvr_menu = 0;
    
    canvas_ = std::move(canvas);
    link_ = std::make_shared<hud::LinkView>(link_view());
    
    pthread_mutex_init(&osd_mutex, NULL);
    dev->set_flip_hook([](void* c) { static_cast<OSD*>(c)->on_flip(); }, this);
    if (const char* hz = getenv("KESTREL_FLOAT_HZ")) float_hz_ = std::clamp(atof(hz), 10.0, 240.0);
    if (const char* w = getenv("KESTREL_AR_WAKE")) ar_wake_submit_ = std::string(w) != "flip";
    dev->set_submit_hook([](void* c) { static_cast<OSD*>(c)->on_submit(); }, this);

    osd_vars.ui_scale = 1.0f;
    osd_vars.slices_received = false;
    prefs_.ui_scale = 10;
    applied_ui_scale = 1.0f;

    bg_player_ = new BgVideoPlayer(osd_asset("background.mp4").c_str(), dev);
    // Wake the OSD render loop when a new background frame is ready, but cap
    // idle redraws to ~30 fps. The whole HUD is recomposited on every wake, so
    // tracking the 60 fps cinematic loop doubled idle CPU for no real benefit —
    // 30 fps looks identical for an idle background. Menu/stats/transition
    // wakeups call signal_render() directly and are unaffected by this throttle.
    bg_player_->on_new_frame = [this]() {
        uint64_t now = get_time_us();
        if (now - last_bg_signal_us_ < 32000) return; // ~31 fps
        last_bg_signal_us_ = now;
        signal_render();
    };

    // Auto Standby is not kept here: the radio keeps it per air unit and sends
    // it in every handshake (radio::setting::air_auto_standby). The menu's row
    // shows it from the air unit's state (ui/receiver_controls).
    // The OSD keeps its own copy of dvr_screen for the menu row. It was never
    // loaded from settings, so the menu could read OFF while DvrRecorder (which
    // main() does initialise from the same key) was in screen mode - two views
    // of one setting, silently disagreeing.
    dvr_screen = settings_.get(dvr::setting::dvr_screen);
    dvr_on_loss_ = settings_.get(dvr::setting::dvr_on_loss) != 0 ? 1 : 0;
    dvr_audio_ = settings_.get(dvr::setting::dvr_audio_record) ? 1 : 0;
    wind_filter_ = settings_.get(dvr::setting::wind_filter) ? 1 : 0;
    g_audio_wind = wind_filter_ != 0;
    hdmi_sound_ = settings_.get(sound::setting::hdmi_sound) ? 1 : 0;
    dvr_dir_ = settings_.get(dvr::setting::dvr_dir);
    show_all_adapters = true;
    bg_video_there_ = access(osd_asset("background.mp4").c_str(), R_OK) == 0;
    bg_video_enabled = bg_video_there_ && settings_.get(hud::setting::bg_video_enabled);
    no_signal_ = settings_.get(base::setting::no_signal);
    ar_mods_load();   // AR's games, each a mod (armod/)
    ar_load();        // AR (osd_ar_menu.cpp)
    if (!ar_on()) ar_power_ = false;   // (nothing of it chosen: Up turns it on)
    // The HUD's preferences, as every receiver keeps them (ui/settings.hpp,
    // the older keys read as before): the style, Betaflight's OSD, the
    // canopy's voltage, the clock, Dynamic HUD, Debug, the link warning.
    try { prefs_take(kestrel_ui::load_preferences(settings_, hud_defaults())); }
    catch (const std::exception& e) {
        fprintf(stderr, "hud: preferences: %s; the defaults\n", e.what());
        prefs_take(hud_defaults());
    }
    // DVR > USB Storage: the card's log closed before the partition goes to
    // the computer (the helper could not unmount it), opened again on return.
    usb_storage_.on_card = [this](bool back) { sd_log::set_enabled(back && prefs_.debug); };
    configurator_ = std::make_unique<kestrel_ui::remote_config::Watcher>(settings_);
    ar_page_start();
    if (platform::caps().wifi_ap) {
        wifi_page_ = std::make_unique<WifiPage>();
        wifi_page_->armed = [this] { return msp_osd.get_telem().arm == 1; };
        configurator_->add_page(wifi_page_.get());
    }
    configurator_->publish(prefs_);
    // The freestyle tricks: their mode, the best flight and each trick's record.
    kestrel_ui::trick_score::load(settings_);
    {
        // How far up the air unit's camera is tilted on the airframe: found each time the aircraft is
        // armed (it is level then), saved, and used to put the camera's rates into the aircraft's axes.
        msp_osd.set_cam_tilt(settings_.get(hud::setting::imu_cam_tilt_deg));
    }

    menu_open_at_start = s_menu_at_start;
    if (s_menu_start_tab >= 0 && s_menu_start_tab < kMenuTabs) menu_tab = s_menu_start_tab;
    analog_hud = std::clamp(settings_.get(hud::setting::hud_analog), 0, kAnalogHudCount - 1);
    menu_show_all_adapters = true;

    // Restore picture size. 100 is the untouched full-screen path.
    int saved_scale = settings_.get(hud::setting::picture_scale);
    if (saved_scale >= 60 && saved_scale < 100) {
        dev->set_picture_scale(saved_scale);
    }
}

void OSD::on_flip() {
    last_flip_seen_us_.store(get_time_us(), std::memory_order_relaxed);
    if (!phase_lock_.load(std::memory_order_relaxed)) return;
    if (ar_pace_.load(std::memory_order_relaxed)) return;   // (on_submit starts those)
    flip_tick_ = true;
    hud_wake_.poke();
}

void OSD::on_submit() {
    if (!ar_pace_.load(std::memory_order_relaxed)) return;
    flip_tick_ = true;
    hud_wake_.poke();
}

OSD::~OSD() {
    motion::Tricks::get().watch(nullptr);
    if (parts_.analog) parts_.analog->watch(nullptr);
    dev->set_flip_hook(nullptr, nullptr);
    dev->set_submit_hook(nullptr, nullptr);
    canvas_->bind_thread();   // the images go here, what it draws with with the canvas
    ar_covers_.reset();      // joins its thread likewise
    canvas_->free_image(fps_tex);
    canvas_->free_image(lat_tex);
    canvas_->free_image(net_tex);
    canvas_->free_image(logo_tex);
    canvas_->free_image(bg_tex);
    canvas_->free_image(idle_word_tex_);
    canvas_->free_image(blades_tex_);
    canvas_->free_image(arl_kept_tex_);
    canvas_->free_image(idle_bg_tex_);
    canvas_->free_image(bg_video_tex_);
    canvas_->free_image(bg_ext_tex_);
    clip_player_.reset();    // joins its decoder before the images go
    canvas_->free_image(clip_ext_tex_);
    canvas_->free_image(live_ext_tex_);
    canvas_->free_image(gallery_snap_tex_);
    for (auto& th : gallery_thumbs_) canvas_->free_image(th.second.tex);
    if (bg_player_) { bg_player_->stop(); delete bg_player_; bg_player_ = nullptr; }

    // /tmp/kestrel-adapt.csv was lazy-opened and never closed, so the last rows
    // of a run were lost in stdio's buffer on exit.
    if (csv_fp) { fclose((FILE *)csv_fp); csv_fp = nullptr; }

    if (dvr) {
        dvr->stop();
        if (tid_dvr_menu_active) {
            pthread_join(tid_dvr_menu, NULL);
            tid_dvr_menu_active = false;
        }
        dvr = nullptr;
    }

    pthread_mutex_destroy(&osd_mutex);
}

void OSD::signal_render(prof::Wake why) {
    prof::wake(why);
    // A video frame alone is no reason to redraw: the video has its own plane
    // and the HUD is not redrawn to show it. This used to render the HUD once
    // per video frame, 60-120 times a second, mostly to identical pictures.
    // notify_video_frame() wakes the loop on the video edges that do change
    // the HUD (first keyframe, resume after a stall, video confirmed).
    if (why == prof::kWakeVideo) return;

    if (why == prof::kWakeAnim) {
        // From inside a frame: another frame is wanted, one refresh from now,
        // not the instant this one finishes.
        pthread_mutex_lock(&osd_mutex);
        anim_pending_ = true;
        pthread_mutex_unlock(&osd_mutex);
    } else {
        render_requested = true;      // the radio's wakes: no lock
        hud_wake_.poke();
    }
}

void OSD::set_ui_scale(float v) {
    pthread_mutex_lock(&osd_mutex);
    osd_vars.ui_scale = v;
    prefs_.ui_scale = std::clamp((int)std::lround(v * 10), 5, 20);
    applied_ui_scale = v;
    pthread_mutex_unlock(&osd_mutex);
}

void OSD::run() {
    SchedulingHelper::configure_thread(SchedulingHelper::ThreadRole::OSD);

    canvas_->bind_thread();
    init_images();
    canvas_->init();

    printf("OSD::run GL start (Handled on video frame update).\n");

    // Paint the idle screen immediately instead of waiting for the first
    // background-video frame (or the 1 s refresh timeout) — gets pixels on the
    // display ~200 ms sooner at cold start.
    if (layer_ready_) render_frame();

    // Render pacing. The HUD is redrawn when something on it changes, at a
    // rate that fits what is changing, and never just because a video frame
    // arrived (the video is on its own plane):
    //   - an animation in progress asks for its next frame 16.7 ms out
    //   - input, link events and video edges are drawn promptly, but never
    //     closer than 16 ms to the previous frame (bursts coalesce)
    //   - new MSP data is parsed, and drawn only if it changed the HUD
    //   - otherwise a steady refresh: see next_render_interval_us()
    // With no video flowing there are no flips to start frames by: the idle
    // screen's logo and the menu over it are paced by the refreshes the HUD's
    // own frames land on (frame_pace), each frame up equally long.
    // Each frame costs a full-screen GPU pass, and on battery the frames not
    // drawn are the saving.
    constexpr uint64_t kMinGapUs = 16000;
    constexpr uint64_t kAnalogGapUs = 28000;   // (a 60 Hz flip cycle's second flip is due at 33.4 ms)
    while(!*signal_stop) {
        uint64_t interval = next_render_interval_us();
        // Phase-locked to the display's flips while the gallery animates: a flip starts the
        // next frame, and the timer is only the fallback for when none comes (video stalled).
        const bool lock_flips = phase_lock_.load(std::memory_order_relaxed);
        if (lock_flips && interval < 30000) interval = 30000;
        const bool paced = frame_pace(get_time_us()).every > 0;
        uint64_t due = paced ? frame_pace(get_time_us()).start_us : loop_start_us_ + interval;

        pthread_mutex_lock(&osd_mutex);
        // The FC's bytes are taken at most every 33 ms: waiting, they are due
        // one throttle period after the last take.
        auto wake_at = [&] {
            return parts_.fc.pending() ? std::min<uint64_t>(due, last_msp_signal_us_ + 33000) : due;
        };
        sync_radio();   // what the radio published since (an event may ask for a frame)
        analog_sched();
        analog_dvr();
        uint64_t now = get_time_us();
        // Sleep on the waker, without the lock: every wake reason is a flag
        // (or queued data) set before its poke, and a poke that comes before
        // the sleep is kept.
        for (;;) {
            // (Paced, whatever else changed goes with the next frame, a
            // refresh or two away, not in one of its own between two.)
            if ((!paced && (render_requested || radio_changed() || (lock_flips && flip_tick_ && anim_pending_))) || *signal_stop)
                break;
            const uint64_t until = paced ? due : wake_at();    // under the lock: what the sleep below waits for
            if (now >= until) break;
            pthread_mutex_unlock(&osd_mutex);
            hud_wake_.wait(until - now);         // > 0: a timeout, never "forever"
            pthread_mutex_lock(&osd_mutex);
            sync_radio();
            now = get_time_us();
        }
        now = get_time_us();
        bool requested = render_requested.exchange(false);
        if (radio_changed()) {   // the radio or the air unit moved: as signal_render(kWakeLink)
            radio_drawn_ = radio_synced_;
            air_drawn_ = air_synced_;
            prof::wake(prof::kWakeLink);
            requested = true;
        }
        const bool msp = parts_.fc.pending() && now >= last_msp_signal_us_ + 33000;
        const bool tick = lock_flips && flip_tick_ && anim_pending_;
        bool heartbeat = now >= due || tick;
        flip_tick_ = false;
        if (msp) last_msp_signal_us_ = now;
        pthread_mutex_unlock(&osd_mutex);

        if (*signal_stop) break;

        // Parse whatever the RX thread staged since the last repaint, so the
        // grid is current before it is drawn.
        drain_msp();
        uint32_t msp_ver = msp_osd.content_version();
        const uint32_t tricks_ver = motion::Tricks::get().version();
        if (!requested && !heartbeat && msp_ver == last_msp_ver_ && tricks_ver == last_tricks_ver_)
            continue;   // MSP arrived, nothing the HUD shows changed
        // Locked for the AR gates, a frame starts on a flip: whatever else changed is drawn
        // with it, at most a picture later, not in a frame of its own between two (the bench
        // on 12-10: 173 frames a second for 100 pictures, most drawn twice).
        // (Each frame draws all of it: nothing is lost by waiting.)
        if (lock_flips && ar_flips_.load(std::memory_order_relaxed) && !tick && now < due) continue;
        const bool tricks_same = tricks_ver == last_tricks_ver_;
        last_tricks_ver_ = tricks_ver;
        bool timed_out = heartbeat && !requested;

        if (timed_out) prof::wake(prof::kWakeTimeout);
        else if (!requested) prof::wake(prof::kWakeOther);   // MSP change

        now = get_time_us();
        // Locked to the flips, the flip decides when a frame starts: the usual 16 ms minimum
        // is shorter than a 60 fps flip cycle, so any frame started a little late would set
        // the next by the clock and the phase would slide off the flips for good.
        // ANALOG: at least kAnalogGapUs between frames, flips or not - the
        // HUD shares cores 1 and 2 with the demodulator's workers (nice -20)
        // there, and at the display's rate the stats screen alone took 39%
        // of a core and waited for one another 29%: every frame was late,
        // and the screen lagged. Every other flip (30 fps) fits.
        // The AR gates' lock lets a frame follow every flip at 100-120 Hz: the flip paces it.
        const uint64_t min_gap = paced ? 0 : analog_sched_low_ ? kAnalogGapUs : !lock_flips ? kMinGapUs
            : ar_flips_.load(std::memory_order_relaxed) ? 5000 : 12000;
        if (now - loop_start_us_ < min_gap) usleep((useconds_t)(min_gap - (now - loop_start_us_)));

        const bool msp_same = msp_ver == last_msp_ver_;
        last_msp_ver_ = msp_ver;
        now = get_time_us();
        const hud::RefreshPace pace = paced ? frame_pace(now) : hud::RefreshPace();
        frame_shown_us_ = pace.every ? pace.shown_us : now;
        if (pace.commit_us) layer_->hold_until(pace.commit_us);
        pthread_mutex_lock(&osd_mutex);
        // An animation's end may be drawn by a frame or two after the last it
        // asked for: all of the screen until it has settled.
        if (anim_pending_ || !idle_floats_) anim_last_us_ = now;
        frame_only_logo_ = pace.every && idle_floats_ && now - anim_last_us_ > 300000 && !requested && !anim_pending_ && msp_same && tricks_same &&
                           now - frame_whole_us_ < still_interval_us();
        anim_pending_ = false;   // this frame answers it; render_frame asks again if still animating
        pthread_mutex_unlock(&osd_mutex);
        loop_start_us_ = get_time_us();
        if (layer_ready_) render_frame();
        // (kept between frames: each frame clears ar_flips_ and its lock while it draws, and a
        // picture handed over meanwhile must still start the next)
        ar_pace_.store(ar_wake_submit_ && ar_flips_.load(std::memory_order_relaxed) && phase_lock_.load(std::memory_order_relaxed), std::memory_order_relaxed);
        // The FPS counter: frames drawn, and the slowest one's drawing.
        if (!prefs_.fps_counter) frame_rate_.reset();
        else if (layer_ready_) {
            const uint64_t ended = get_time_us();
            if (frame_rate_.frame(ended, ended - loop_start_us_)) signal_render();   // the new reading on screen
        }
        resources_.set_enabled(prefs_.fps_counter && !test_resources_);
        if (resources_.version() != resources_seen_) {   // a new reading (or none, off): on screen
            resources_seen_ = resources_.version();
            signal_render();
        }
    }
}

void OSD::test_init() {
    canvas_->bind_thread();
    init_images();
    canvas_->init();
}

void OSD::test_frame() {
    pthread_mutex_lock(&osd_mutex);
    sync_radio();
    radio_drawn_ = radio_synced_;
    air_drawn_ = air_synced_;
    anim_pending_ = false;
    pthread_mutex_unlock(&osd_mutex);
    drain_msp();
    last_msp_ver_ = msp_osd.content_version();
    loop_start_us_ = get_time_us();
    if (!test_float_) { frame_shown_us_ = loop_start_us_; frame_only_logo_ = false; }
    test_float_ = false;   // (for this frame)
    if (layer_ready_) render_frame();
}

// The next frame while something moves and no video flows: a frame for every
// second refresh of a 120 Hz screen, for each of a 60 Hz one's. None (a timer
// then, or the video's flips) otherwise.
hud::RefreshPace OSD::frame_pace(uint64_t now) {
    const uint64_t landed = dev->hud_landed_us();
    if (!landed || ar_flips_.load(std::memory_order_relaxed)) return {};
    pthread_mutex_lock(&osd_mutex);
    const bool anim = anim_pending_;
    pthread_mutex_unlock(&osd_mutex);
    if (!anim && !idle_floats_) return {};
    // ANALOG: the HUD shares its cores with the demodulator (kAnalogGapUs).
    // AR's panel moving, as one image: 9 ms a frame. At 120 every other one was late, which
    // is worse to look at than fewer, evenly apart; 80 is every third refresh of a 240 Hz screen.
    // Recorded, 60 as the recording is: of 80 it would have every third step double.
    const double most = analog_sched_low_ ? 35 : anim ? (arl_kept_ == Kept::Yes && !DvrRecorder::instance().is_recording() ? 80 : 60) : float_hz_;
    return hud::RefreshPace::next(landed, dev->frame_period_us(), most, now,
                                  anim ? hud::RefreshPace::kAllRoomUs : hud::RefreshPace::kRoomUs);
}

// How long the loop may go without drawing when nothing asks it to.
uint64_t OSD::next_render_interval_us() {
    pthread_mutex_lock(&osd_mutex);
    bool anim = anim_pending_;
    pthread_mutex_unlock(&osd_mutex);
    if (anim) return 16667;                                  // animating: 60 Hz
    if (idle_floats_) return 33333;                          // the wordmark's slow drift, until frame_pace has a refresh to go by
    return still_interval_us();
}

uint64_t OSD::still_interval_us() const {
    uint64_t us = (uint64_t)refresh_frequency_ms * 1000;    // idle: 1 s
    // (The HUD moving with the craft asks for frames itself while its spring
    // is settling - see render_frame.)
    // Connected: figures, freshness and stall detection (the red rails come
    // up 400 ms into a stall) - 10 Hz is ample for all of them.
    if (link_watch_ || hud_connected_)
        us = std::min<uint64_t>(us, 100000);
    return us;
}


void OSD::set_dvr(std::shared_ptr<DVR> dvr_, bool dvr_screen_) {
    pthread_mutex_lock(&osd_mutex);
    dvr = dvr_;
    dvr_screen = dvr_screen_;
    pthread_mutex_unlock(&osd_mutex);
}
