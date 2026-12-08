// The keys: the menu, the canopy, the channel page and the gallery.
#include "hud/osd_detail.hpp"

#include <pthread.h>
#include <sched.h>


namespace {
// A key from a keyboard or the evdev keys (WASD, the arrows' codes, Enter, M,
// Back/Esc) as the UI's key; false: none of them.
bool ui_key_of(int key, kestrel_ui::Key& k) {
    if      (key == 'm' || key == 'M')                                          k = kestrel_ui::Key::Menu;
    else if (key == 'w' || key == 'W' || key == 0x101)     k = kestrel_ui::Key::Up;
    else if (key == 's' || key == 'S' || key == 0x102)     k = kestrel_ui::Key::Down;
    else if (key == 'a' || key == 'A' || key == 0x104)     k = kestrel_ui::Key::Left;
    else if (key == 'd' || key == 'D' || key == 0x103)     k = kestrel_ui::Key::Right;
    else if (key == 13 || key == '\n')                                          k = kestrel_ui::Key::Enter;
    else if (key == OSD::kKeyBack || key == 27)                                 k = kestrel_ui::Key::Back;
    else return false;
    return true;
}
// The UI's key as the pages over the picture (the gallery, the trick
// library, the channel band) read keys: one code each.
int code_of(kestrel_ui::Key k) {
    switch (k) {
    case kestrel_ui::Key::Menu: return 'm';
    case kestrel_ui::Key::Up: return 'w';
    case kestrel_ui::Key::Down: return 's';
    case kestrel_ui::Key::Left: return 'a';
    case kestrel_ui::Key::Right: return 'd';
    case kestrel_ui::Key::Enter: return 13;
    case kestrel_ui::Key::Back: return OSD::kKeyBack;
    default: return 0;
    }
}
}  // namespace

void OSD::handle_key(int key) {
    kestrel_ui::Key k;
    if (ui_key_of(key, k)) handle_key(k);
}

void OSD::handle_key(kestrel_ui::Key k) {
    const int key = code_of(k);
    if (!key) return;
    // Flags set under the mutex; acted on AFTER unlock to avoid deadlock.
    // (bg_player_->stop() calls pthread_join which would block while holding
    // osd_mutex, and the decode thread calls on_new_frame → signal_render →
    // pthread_mutex_lock(&osd_mutex) → deadlock.)
    bool do_start_player = false;
    bool do_stop_player  = false;

    pthread_mutex_lock(&osd_mutex);
    sync_radio();   // the menu acts on the radio as it is now

    // Refresh Sync on trial: Enter, anywhere in the menu, keeps it. Not in the
    // gallery: there Enter plays a recording, and the trial runs out as it would.
    if (sync_confirm_ && !gallery_.active() && (key == 13 || key == '\n')) {
        sync_confirm_ = false;
        settings_.set(display::setting::display_lock(screen_id_), refresh_sync().mode);
        printf("menu: refresh sync %s kept for %s\n", refresh_sync_label(refresh_sync().mode),
               screen_id_.empty() ? "this screen" : screen_id_.c_str());
        render_requested = true;
        hud_wake_.poke();
        pthread_mutex_unlock(&osd_mutex);
        return;
    }
    // A screen mode on trial: Enter, anywhere in the menu, keeps it (not in the gallery).
    if (screen_confirm_ && !gallery_.active() && (key == 13 || key == '\n')) {
        screen_confirm_ = false;
        settings_.set(display::setting::screen_mode(screen_id_),
            screen_confirm_mode_ == "auto" ? std::string() : screen_confirm_mode_);
        printf("menu: screen mode %s kept for %s\n", screen_confirm_mode_.c_str(),
               screen_id_.empty() ? "this screen" : screen_id_.c_str());
        menu_open = false;
        render_requested = true;
        hud_wake_.poke();
        pthread_mutex_unlock(&osd_mutex);
        return;
    }
    // Back turns it down at once: the previous mode, as when the 10 s run out
    // (osd_frame.cpp).
    if (screen_confirm_ && menu_open && (key == kKeyBack || key == 27)) {
        screen_confirm_ = false;
        printf("menu: screen mode %s turned down - restarting in the previous one\n",
               screen_confirm_mode_.c_str());
        kestrel_request_restart();
        pthread_mutex_unlock(&osd_mutex);
        return;
    }
    // ...and until then the menu stays on its question, DISPLAY > Screen Mode
    // (osd_frame.cpp opens it there): every other key does nothing - no
    // closing, no other row, tab or value - so "Keep this mode?" stays on
    // screen.
    if (screen_confirm_ && menu_open) {
        pthread_mutex_unlock(&osd_mutex);
        return;
    }

    // The buttons. On the live picture the D-pad's Enter opens the menu and Back
    // opens the gallery. With the menu open they are what they were: Enter
    // applies, Back closes (as M does). With the gallery open they are its keys.
    if (gallery_.active()) {
        Gallery::Key gk = Gallery::kUp;
        bool is_gallery_key = true;
        if      (key == 'w' || key == 'W' || key == 0x101) gk = Gallery::kUp;
        else if (key == 's' || key == 'S' || key == 0x102) gk = Gallery::kDown;
        else if (key == 'a' || key == 'A' || key == 0x104) gk = Gallery::kLeft;
        else if (key == 'd' || key == 'D' || key == 0x103) gk = Gallery::kRight;
        else if (key == 13 || key == '\n')                                     gk = Gallery::kEnter;
        else if (key == kKeyBack || key == 27)                                  gk = Gallery::kBack;
        else is_gallery_key = false;   // M and the rest wait until it is closed
        if (is_gallery_key) {
            gallery_.key(gk);
            playback_ui_key_us_ = get_time_us();   // playback's overlay comes back
        }
        render_requested = true;
        hud_wake_.poke();
        pthread_mutex_unlock(&osd_mutex);
        return;
    }
    if (menu_open && lib_open_) {
        lib_key(key);
        render_requested = true;
        hud_wake_.poke();
        pthread_mutex_unlock(&osd_mutex);
        return;
    }
    if (menu_open && menu_scan_open) {
        chan_key(key);
        render_requested = true;
        hud_wake_.poke();
        pthread_mutex_unlock(&osd_mutex);
        return;
    }
    // Back on the live picture: the next frame copies the screen, then opens
    // the gallery on it (gallery_capture_frame).
    if ((key == kKeyBack || key == 27) && !menu_open) {
        gallery_capture_ = true;
        render_requested = true;
        hud_wake_.poke();
        pthread_mutex_unlock(&osd_mutex);
        return;
    }

    // The menu: the model every receiver runs (ui/, osd_ui.cpp). The canopy
    // is its picture: picking, a blade is a side (Left/Right), OK unfolds it;
    // unfolded, Left/Right walk its sections, Up/Down its rows, OK on a
    // setting starts changing it (Up/Down) and OK again applies it, OK on an
    // action does it; Back folds one step at a time.
    const uint64_t now = kestrel_ui::monotonic_us();
    const bool opening = !menu_open && (k == kestrel_ui::Key::Menu || k == kestrel_ui::Key::Enter);
    if (opening) menu_seed_on_open();
    ui_from_osd();
    ui_update(now);
    ui_key(k);
    ui_ctl_.tick(now);
    ui_to_osd();

    render_requested = true;
    hud_wake_.poke();
    do_start_player = ui_player_start_; do_stop_player = ui_player_stop_;
    ui_player_start_ = ui_player_stop_ = false;
    pthread_mutex_unlock(&osd_mutex);

    // Player start/stop MUST happen outside osd_mutex: stop() calls
    // pthread_join() which blocks until the decode thread exits, and the
    // decode thread calls on_new_frame → signal_render → locks osd_mutex.
    if (do_stop_player && bg_player_)  bg_player_->stop();
    else if (do_start_player && bg_player_) bg_player_->start();
}

// The menu woken: what it shows read in again from what is in force now -
// the screen's modes, the HUD's preferences, the region, the screen's own
// settings, the air unit's and the radio's.
void OSD::menu_seed_on_open() {
    // The canopy wakes with a blade picked - the one used last - and
    // nothing unfolded yet.
    ui_stage_ = 0;
    // DISPLAY > Screen Mode lists what the connector offers at this open: a
    // display plugged in since brings modes of its own. The HUD's thread
    // makes the list again (refill_screen_modes): it reads it while drawing,
    // without the lock this holds.
    screen_modes_stale_ = true;
    menu_scan_open = false;
    lib_open_ = false;
    unknown_command(0xe, 0);
    menu_hud_ = hud_live();
}

// RADIO > Analog Receiver: hands the VRX to AnalogAscention's control script,
// which stops kestrel-gnd. So it runs in a session of its own and is not
// waited for: it has to outlive this process, and this process has to be free
// to exit when S70kestrel tells it to (waiting here, under osd_mutex, would
// hold that up until the kill -9). Not in the air and not while recording,
// as Format: the picture goes, and with it the recording.
void OSD::analog_enter() {
    if (arm_seen_ == 1) { analog_result_ = "DISARM FIRST"; return; }
    if (DvrRecorder::instance().is_recording()) { analog_result_ = "STOP RECORDING FIRST"; return; }
    const std::string command = std::string("setsid ") + kAnalogCtl + " start </dev/null >/dev/null 2>&1 &";
    // This is the key thread, real-time (SCHED_FIFO 10), and posix_spawn hands
    // the calling thread's scheduling to the shell and everything it starts:
    // the receiver's threads would run real-time, into the kernel's real-time
    // limit, and stall once a second. Ordinary scheduling for the spawn (as
    // DvrRecorder's OrdinaryScheduling does for a recording), back afterwards;
    // run_shell does not wait for the detached script.
    int policy = SCHED_OTHER;
    struct sched_param was = {};
    const bool rt = pthread_getschedparam(pthread_self(), &policy, &was) == 0 && policy != SCHED_OTHER;
    if (rt) {
        struct sched_param ordinary = {};
        pthread_setschedparam(pthread_self(), SCHED_OTHER, &ordinary);
    }
    analog_result_ = run_shell(command.c_str()) == 0 ? "STARTING" : "COULD NOT START";
    if (rt) pthread_setschedparam(pthread_self(), policy, &was);
    printf("menu: RADIO > Analog Receiver: %s\n", analog_result_.c_str());
}
