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

void OSD::handle_key(kestrel_ui::Key k, bool repeat) {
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
    // Calibrate Screen running: every key is its (hud/osd_calibrate.cpp).
    if (calibration_key(key)) {
        pthread_mutex_unlock(&osd_mutex);
        return;
    }

    // A panel in the middle of the screen (hud/osd_prompt.cpp) asking:
    // every key is its.
    if (prompt_key(key)) {
        render_requested = true;
        hud_wake_.poke();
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
        if (ar_sim_key(k)) playback_ui_key_us_ = get_time_us();   // AR's panel over a recording
        else if (is_gallery_key) {
            gallery_.key(gk);
            playback_ui_key_us_ = get_time_us();   // playback's overlay comes back
        }
        render_requested = true;
        hud_wake_.poke();
        pthread_mutex_unlock(&osd_mutex);
        return;
    }
    // The analog channel page (osd_analog.cpp), opened from RADIO > Channel
    // while ANALOG: every key is its until it closes.
    if (menu_open && achan_open_) {
        achan_key(key);
        render_requested = true;
        hud_wake_.poke();
        pthread_mutex_unlock(&osd_mutex);
        return;
    }
    // AR's panel > AR Courses: its page, over the panel, has every key while it is open.
    if (menu_open && arp_open_) {
        arp_key(key);
        render_requested = true;
        hud_wake_.poke();
        pthread_mutex_unlock(&osd_mutex);
        return;
    }
    // Armed, with AR on: Up drops a gate ahead while recording a course, and Down sends you back to
    // gate 1, or starts the AR game anew. While a play area is being made, Up puts a corner where the
    // quad is and Down takes the last back. On the ground they are the strip's and the panel's
    // (ui/ar_launcher.hpp), below.
    if (!menu_open && !ui_.image.showing() && ar_power_ && ar_area_ == 2 && !analog_on() && (k == kestrel_ui::Key::Up || k == kestrel_ui::Key::Down)) {
        ar_command(k == kestrel_ui::Key::Up ? "area corner" : "area undo");
        pthread_mutex_unlock(&osd_mutex);
        return;
    }
    if (!menu_open && !ui_.image.showing() && arm_seen_ == 1 && !analog_on() && (k == kestrel_ui::Key::Up || k == kestrel_ui::Key::Down)) {
        if (k == kestrel_ui::Key::Down && (ar_gates_ || ar_game_)) ar_command("race");
        else if (k == kestrel_ui::Key::Up && ar_courses_on_ && ar_recording()) ar_command("drop 15");
        pthread_mutex_unlock(&osd_mutex);
        return;
    }
    // Back on the live picture: the next frame copies the screen, then opens
    // the gallery on it (gallery_capture_frame).
    // (with AR's strip up, on the ground, it is the strip's: AR off)
    const bool strip = !menu_open && ar_strip_up() && arm_seen_ != 1 && ar_area_ != 2 && !analog_on();
    // (VIDEO > Image has every key while it shows: the menu's below.)
    const bool image = ui_.image.showing();
    if ((key == kKeyBack || key == 27) && !menu_open && !strip && !image) {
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
    // Up and Down are AR's strip's and panel's, over the live picture on the ground (Controller::key).
    const bool opening = !menu_open && !image && (k == kestrel_ui::Key::Menu || k == kestrel_ui::Key::Enter || (strip && k == kestrel_ui::Key::Up));
    if (opening) menu_seed_on_open();
    ui_from_osd();
    ui_update(now);
    ui_key(k, repeat);
    // Ticked at the time ui_key's own update stamped the link with, not the
    // earlier `now`: a stamp newer than the tick's time reads as no link,
    // and the tick then sends VIDEO back to RADIO under the cursor.
    ui_ctl_.tick(kestrel_ui::monotonic_us());
    ui_to_osd();
    if (ar_leave_menu_) ar_leave_menu_ = menu_open = false;   // (AR's panel > Play Area: to fly)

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
    achan_open_ = false;
    lib_open_ = false;
    arl_open_ = false;
    arp_open_ = false;
    unknown_command(0xe, 0);
}

// RADIO > Receiver: HD or ANALOG, applied on OK. The switch is the radio
// thread's (it stops one session and starts the other, the radio reloaded in
// between), so this only asks. Not in the air: the picture goes for a few
// seconds.
void OSD::analog_switch(bool want) {
    if (!parts_.analog) return;
    if (want == analog_on()) return;
    if (arm_seen_ == 1) { analog_result_ = "DISARM FIRST"; return; }
    analog_result_.clear();
    // Recording: that recording ends here (saved as it is) and the next starts
    // once the other receiver is up (analog_dvr) - with its own source, the
    // screen in ANALOG, DVR > Source in HD: one file cannot hold both.
    if (DvrRecorder::instance().is_recording()) {
        DvrRecorder::instance().toggle();
        dvr_resume_ = 1;
        dvr_resume_to_ = want ? gnd::ANALOG_ON : gnd::ANALOG_OFF;
        dvr_resume_us_ = get_time_us();
        printf("menu: REC stopped for the switch - recording again once it is done\n");
    }
    if (achan_open_) achan_open_ = false;
    parts_.analog->set_analog(want);
    printf("menu: RADIO > Receiver: %s\n", want ? "ANALOG" : "HD");
}
