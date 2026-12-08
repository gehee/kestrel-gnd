#include "app/input.hpp"

#include <errno.h>
#include <poll.h>
#include <unistd.h>

#include <cstdio>
#include <vector>

#include "app/signals.hpp"
#include "app/term.h"
#include "base/prof.hpp"
#include "base/scheduling_helper.hpp"
#include "base/time_util.h"
#include "bsp/bsp.hpp"
#include "dvr/dvr.hpp"
#include "hud/osd.hpp"
#include "platform/native_panel.hpp"
#include "ui/model.hpp"
#include "system/gnd/radio.hpp"
// After the OSD: <linux/input.h> defines KEY_UP and the like as macros,
// which its own key names are.
#include "app/input_reader.hpp"

// Our radio, made in main() before the button threads start: the BIND button
// opens its pairing window.
static gnd::Radio* g_radio = nullptr;

void input_set_radio(gnd::Radio* r) { g_radio = r; }

// The box's front panel (platform/native_panel.hpp), owned by the front
// buttons' thread: its keys, and its beeper - the keys click, REC clicks (or
// sounds a failure when a recording would not start), and the pairing window
// plays what every target plays for it, whichever BIND button opened it. A
// box without them (the PC) has no keys and plays nothing.
namespace {

// REC: a click, or the failure tone when a recording was asked for and none started.
void toggle_recording(platform::NativePanel& panel, const char* who, OSD* osd) {
	const bool was = DvrRecorder::instance().is_recording();
	const bool on = DvrRecorder::instance().toggle();
	printf("%s: rec -> %s\n", who, on ? "RECORDING" : "stopped");
	fflush(stdout);
	panel.beep(!was && !on ? platform::PanelTone::Failure : platform::PanelTone::Click);
	if (osd) osd->signal_render(prof::kWakeInput);
}

}  // namespace

// The front panel's keys as every receiver takes them (platform::PanelEvent,
// then the UI's keys, kestrel_ui::Key):
//   up/down, left/right  the menu's
//   ok                   apply; on the live picture, open the menu
//   back                 on the live picture, open the gallery; in the menu, back out
//   rec                  starts or stops a recording (DvrRecorder), not a key
//   link (BIND)          opens the radio's pairing window, menu or not
// Each press clicks on the beeper; a held direction's repeats do not.
void* vrx_button_thread_func(void* arg) {
	OSD* osd = (OSD*)arg;
	SchedulingHelper::set_thread_params_max_realtime("VRX_BTN", 10);
	const std::unique_ptr<platform::NativePanel> panel = platform::make_native_panel();
	uint32_t radio_version = 0;
	while (!signal_stop) {
		// The signal handler only sets a flag: DvrRecorder::toggle() takes a
		// lock and opens files, none of which is safe inside a signal.
		// kill -USR1 is how the DVR is driven over ssh.
		if (signals_take_rec_toggle()) toggle_recording(*panel, "SIGUSR1", osd);
		if (g_radio && g_radio->version() != radio_version) {
			radio_version = g_radio->version();
			panel->follow_bind(g_radio->state().bind_state);
		}
		for (const platform::PanelEvent& e : panel->take()) {
			if (e.key == platform::PanelKey::Rec) {
				if (!e.repeat) toggle_recording(*panel, "panel", osd);
				continue;
			}
			if (e.key == platform::PanelKey::Link || e.key == platform::PanelKey::Upgrade) {
				// Binding is not a menu action: it has to work with the menu
				// shut, which is the state anyone reaching for this button is in.
				printf("panel: bind -> requesting bind\n");
				fflush(stdout);
				if (g_radio) g_radio->bind();
				panel->beep();
				if (osd) osd->signal_render(prof::kWakeInput);
				continue;
			}
			kestrel_ui::Key key;
			if (!kestrel_ui::parse_key(bsp::ascent_panel::name(e.key), key)) continue;
			if (!e.repeat) panel->beep();
			if (osd) osd->handle_key(key);   // no OSD (--no-osd): only REC and BIND
		}
		usleep(20000);   // 50 Hz, as the debouncing takes it (and stock polls)
	}
	return nullptr;
}

void* kb_thread_func(void* arg) {
    OSD* osd = (OSD*)arg;
    SchedulingHelper::set_thread_params_max_realtime("KB_THREAD", 10); // Low RT priority
    // Only treat stdin as a key source when it's an interactive terminal.
    // Under systemd (StandardInput=null) stdin is /dev/null, which polls as
    // always-readable and reads as EOF — polling it would spin this thread at
    // 100% CPU. As a service we rely solely on the evdev devices below.
    bool stdin_is_tty = isatty(STDIN_FILENO);
    if (stdin_is_tty) set_terminal_mode(1);

    InputReader input_reader;
    std::vector<unsigned char> esc_buf;
    int rescan_tick = 0;

    while (!signal_stop) {
        // Pick up input devices that appear at runtime (SSH menu bridge, USB
        // keyboard hotplug) — the startup scan alone would miss them.
        if (++rescan_tick >= 20) {   // every ~2s at the 100ms poll cadence
            rescan_tick = 0;
            input_reader.rescan();
        }

        std::vector<struct pollfd> pfds;
        int stdin_idx = -1;
        if (stdin_is_tty) {
            stdin_idx = (int)pfds.size();
            pfds.push_back({ STDIN_FILENO, POLLIN, 0 });
        }
        size_t evdev_start = pfds.size();
        for (int fd : input_reader.get_fds()) {
            pfds.push_back({ fd, POLLIN, 0 });
        }

        if (pfds.empty()) {
            // No input sources (service with no evdev keyboard attached) —
            // sleep instead of spinning on a zero-fd poll.
            usleep(100000); // 100ms, matches the poll timeout below
            continue;
        }

        int ret = poll(pfds.data(), pfds.size(), 100); // 100ms timeout
        if (ret < 0 && errno == EINTR) continue;
        if (ret <= 0) {
            if (!esc_buf.empty()) {
                for (auto c : esc_buf) osd->handle_key(c);
                esc_buf.clear();
            }
            continue;
        }

        // 1. Check STDIN (Normal terminal)
        if (stdin_idx >= 0 && (pfds[stdin_idx].revents & POLLIN)) {
            unsigned char buf[16];
            int n = read(STDIN_FILENO, buf, sizeof(buf));
            if (n > 0) {
                for (int i = 0; i < n; i++) {
                    unsigned char c = buf[i];
                    if (!esc_buf.empty() || c == 27) {
                        esc_buf.push_back(c);
                        if (esc_buf.size() >= 3) {
                            if (esc_buf[0] == 27 && esc_buf[1] == 91) {
                                int code = esc_buf[2];
                                if (code == 65) osd->handle_key(0x101); // Up
                                else if (code == 66) osd->handle_key(0x102); // Down
                                else if (code == 67) osd->handle_key(0x103); // Right
                                else if (code == 68) osd->handle_key(0x104); // Left
                                else osd->handle_key(code);
                            } else {
                                // Not an arrow sequence we recognize, flush buffer
                                for (auto b : esc_buf) osd->handle_key(b);
                            }
                            esc_buf.clear();
                        } else if (esc_buf.size() == 2 && esc_buf[1] != 91) {
                            // Sequence like Alt+Key, flush
                            for (auto b : esc_buf) osd->handle_key(b);
                            esc_buf.clear();
                        }
                    } else {
                        osd->handle_key(c);
                    }
                }
            }
        }

        // 2. Check Evdev devices (Raw USB Keyboard/HID, even if service)
        std::vector<int> dead_fds;
        for (size_t i = evdev_start; i < pfds.size(); i++) {
            if (pfds[i].revents & (POLLERR | POLLHUP)) {
                dead_fds.push_back(pfds[i].fd);   // device node went away
                continue;
            }
            if (pfds[i].revents & POLLIN) {
                struct input_event ev;
                while (read(pfds[i].fd, &ev, sizeof(ev)) > 0) {
                    if (ev.type == EV_KEY) {
                        printf("[main-evdev] Event: code=%d, value=%d\n", ev.code, ev.value);
                        fflush(stdout);
                    }
                    if (ev.type == EV_KEY && ev.value == 1) { // Key Down
                        // The VRX Pro's BIND button. It is not on the front
                        // panel's SARADC ladder (see bsp/vrx_buttons.hpp) but
                        // on the separate "adc-keys" input device, SARADC
                        // channel 0 - and the device tree labels that node's
                        // keys "volume up/down/menu/back", a stock RK3568 node
                        // Caddx reused rather than renamed. This goggle has no
                        // volume control, so KEY_VOLUMEUP is the bind button
                        // and nothing else. Verified by capture: press drives
                        // channel 0 from 1023 to ~10 and emits code 115.
                        //
                        // Handled here rather than through handle_key() because
                        // binding is not a menu action - it has to work with
                        // the menu shut, which is the state anyone reaching for
                        // this button is already in.
                        if (ev.code == KEY_VOLUMEUP) {
                            printf("[main-evdev] BIND button -> requesting bind\n");
                            fflush(stdout);
                            g_radio->bind();
                            if (osd) osd->signal_render(prof::kWakeInput);
                            continue;
                        }
                        int key = 0;
                        switch (ev.code) {
                            case KEY_UP: key = 0x101; break;
                            case KEY_DOWN: key = 0x102; break;
                            case KEY_RIGHT: key = 0x103; break;
                            case KEY_LEFT: key = 0x104; break;
                            case KEY_ENTER: key = 13; break;
                            case KEY_ESC: key = OSD::kKeyBack; break; // Esc is the Back button
                            case KEY_M: key = 'm'; break;
                            case KEY_W: key = 'w'; break;
                            case KEY_S: key = 's'; break;
                            case KEY_A: key = 'a'; break;
                            case KEY_D: key = 'd'; break;
                            case KEY_G: key = 'g'; break;
                            case KEY_TAB: key = 9; break;
                            case KEY_BACKSPACE: key = 8; break;
                        }
                        if (key != 0) {
                            printf("[main-evdev] Handling key: 0x%x\n", key);
                            fflush(stdout);
                            osd->handle_key(key);
                        }
                    }
                }
            }
        }
        for (int fd : dead_fds) input_reader.remove(fd);
    }
    if (stdin_is_tty) set_terminal_mode(0);
    return NULL;
}

