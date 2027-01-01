// What a key does in the menu every receiver runs (ui/controller.hpp): rows
// applied on OK (the AR9311s' UI rows), rows applied as they are stepped (the
// VRX Pro's, MenuCaps::live_preferences, and a receiver control marked live),
// and a receiver's control taking the place of a shared row's stand-in.
#include "ui/controller.hpp"
#include "ui/canopy.hpp"
#include "ui/format_card_flow.hpp"
#include "ui/usb_storage_flow.hpp"
#include "ui/receiver_rows.hpp"
#include "ui/menu_rows.hpp"
#include "ui/right_panel_text.hpp"
#include "ui/battery_alarm.hpp"
#include "ui/idle_float.hpp"
#include "ui/idle_screen.hpp"
#include "ui/video_reveal.hpp"
#include "ui/frame_rate.hpp"
#include "ui/text_wrap.hpp"
#include "ui/bind_guard.hpp"
#include "ui/record_on_arm.hpp"
#include <array>
#include <algorithm>
#include <cstring>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
using namespace kestrel_ui;
namespace {
// A card for the format flow: what it says, and how often each was asked.
struct FakeCard {
    struct Result { bool ok = false; std::string text; };
    static inline int checks = 0, starts = 0;
    static inline bool ok = true;
    static inline std::string outcome;
    static Result check() { ++checks; return {ok, "32 GB card"}; }
    static inline bool start_ok = true;
    static Result start() { ++starts; return {start_ok, start_ok ? "Formatting" : "No card"}; }
    static std::string take_result() { std::string r = outcome; outcome.clear(); return r; }
    static constexpr unsigned arm_ms = 5000, gap_ms = 800;
};
// The USB Storage helper: its status line, as the worker would write it.
struct FakeUsb {
    struct Result { bool ok = false; std::string text; };
    static inline std::string line;
    static inline bool away = false;
    static inline int ons = 0, offs = 0;
    static Result check() { return {true, "SD card, 63.9 GB"}; }
    static Result on() { ++ons; line = "starting"; return {true, "Sharing the SD card, 63.9 GB"}; }
    static Result off() { ++offs; return {true, "Giving the card back"}; }
    static std::string status() { return line; }
    static void set_away(bool a) { away = a; }
};
void check(bool ok, const std::string& why) {
    if (!ok) throw std::runtime_error(why);
    std::printf("ok: %s\n", why.c_str());
}
const MenuRow* find(const std::vector<MenuRow>& rows, const std::string& id) {
    for (const auto& r : rows) if (r.id == id && !r.heading) return &r;
    return nullptr;
}
// The menu open on row `id`, its value being changed.
void edit(Controller& c, const std::string& id) {
    auto& m = c.model();
    c.open_menu();
    c.key(Key::Enter);   // the blade picked: its section
    check(m.focus_row(id, monotonic_us()), "the row " + id + " is listed");   // its section and row
    check(m.rows(monotonic_us())[m.selected].id == id, "on " + id);
    c.key(Key::Enter);
    check(m.stage == MenuStage::Edit, "editing " + id);
}
#ifdef KESTREL_AR
// A row of a game's page, as the goggles fill one (hud/osd_ar_launcher.cpp): asked for as "opt." and its id.
ArLauncher::Option ar_row(const char* id, const char* name, const char* value, int now, int less, int more, int ok) {
    ArLauncher::Option o;
    o.id = id; o.set = std::string("opt.") + id; o.name = name; o.value = value;
    o.help = std::string("helps with ") + id + ".";
    o.now = now; o.less = less; o.more = more; o.ok = ok;
    return o;
}
// AR's cards with so many of the pilot's mods after them: "mod:ring-0" and on.
ArLauncher ar_with_mods(int mods) {
    ArLauncher a = ar_launcher_base();
    // (what a game is, beside its page: as long as the longest that came with the goggles)
    std::string game;
    while (game.size() + 9 < 290) game += "gameword ";
    for (auto& c : a.cards) c.help = game + "gameword.";
    for (int i = 0; i < mods; i++) {
        ArLauncher::Card c;
        c.id = "mod:ring-" + std::to_string(i); c.name = "TEN RINGS " + std::to_string(i + 1);
        c.help = game + "gameword.";
        a.cards.push_back(c);
    }
    return a;
}
#endif
}
int main() {
    try {
        // The AR9311s: a UI row waits for OK.
        {
            Model m; Controller c(m);
            int saved = 0; UiPreferences last;
            c.save_preferences = [&](const UiPreferences& p) { ++saved; last = p; };
            const int before = m.preferences().clock;
            edit(c, "clock");
            c.key(Key::Down);
            check(saved == 0 && m.pending("clock"), "stepped, not saved: pending");
            c.key(Key::Enter);
            check(saved == 1 && last.clock == (before + 1) % 5 && !m.pending("clock"), "OK saves it");
        }
        // The VRX Pro: every UI row saved as it is stepped.
        {
            Model m; Controller c(m);
            m.menu.live_preferences = true;
            int saved = 0; UiPreferences last;
            c.save_preferences = [&](const UiPreferences& p) { ++saved; last = p; };
            const int before = m.preferences().clock;
            edit(c, "clock");
            c.key(Key::Down);
            check(saved == 1 && last.clock == (before + 1) % 5 && !m.pending("clock"), "stepped: saved, nothing pending");
            c.key(Key::Down);
            check(saved == 2 && last.clock == (before + 2) % 5, "each step saved");
            c.key(Key::Enter);
            check(saved == 2 && m.stage == MenuStage::Browse, "OK only closes it");
        }
        // A receiver's control: in place of the shared row's stand-in, with
        // its own help; live, applied on each step.
        {
            Model m; Controller c(m);
            std::vector<std::pair<std::string, int>> applied;
            c.apply_receiver = [&](const std::string& id, int v) { applied.push_back({id, v}); return std::string(); };
            auto& bg = m.backend.controls["bg_video"];
            bg.known = bg.enabled = bg.live = true; bg.value = 1;
            bg.choices = {{0, "OFF"}, {1, "ON"}};
            bg.help = "Its own words."; bg.warning = "Careful.";
            const auto rows = [&] { m.tab = 3; return m.rows(monotonic_us()); }();
            const MenuRow* row = find(rows, "bg_video");
            check(row && row->editable && row->value == "ON", "the control, not the AR9311's STATIC reading");
            check(row->help == "Its own words." && row->warning == "Careful." && row->live, "its help, warning and live");
            edit(c, "bg_video");
            c.key(Key::Down);
            check(applied.size() == 1 && applied[0].first == "bg_video" && applied[0].second == 0, "applied on the step");
            check(!m.pending("bg_video"), "never pending");
            bg.value = 0;   // the receiver took it
            c.key(Key::Left);
            check(m.stage == MenuStage::Browse && find(m.rows(monotonic_us()), "bg_video")->value == "OFF", "out of it, where it was put");
        }
        // A control that waits for OK, cancelled: back to where it was.
        {
            Model m; Controller c(m);
            int applied = 0;
            c.apply_receiver = [&](const std::string&, int) { ++applied; return std::string(); };
            auto& src = m.backend.controls["dvr_source"];
            src.known = src.enabled = true; src.value = 0;
            src.choices = {{0, "FPV"}, {1, "SCREEN"}};
            src.choice_help = {"The stream.", "The screen."};
            edit(c, "dvr_source");
            check(find(m.rows(monotonic_us()), "dvr_source")->help == "The stream.", "the help of the value it is on");
            c.key(Key::Down);
            check(applied == 0 && m.pending("dvr_source") && m.option_index() == 1, "stepped: pending, not applied");
            check(find(m.rows(monotonic_us()), "dvr_source")->help == "The screen.", "the help follows the value shown");
            c.key(Key::Enter);
            check(applied == 1 && !m.pending("dvr_source"), "OK applies it");
        }
        // Each blade opens on its receiver's first section.
        {
            Model m; Controller c(m);
            m.menu.first_tab[1] = 1;
            m.backend.vrx.connected = true;
            c.open_menu(); c.key(Key::Right); c.key(Key::Enter);
            check(m.tab == 1, "the air blade on RADIO");
        }
        // DVR > Format: checked when the tab is looked at, armed by a first
        // OK, started by a second (not a double press), taken back by leaving.
        {
            FormatCardFlow<FakeCard> f;
            std::string card;   // what on_card was told, in order
            f.on_card = [&](bool back) { card += back ? "back " : (FakeCard::starts ? "late " : "away "); };
            BackendState b;
            const uint64_t t = 10000000;
            check(FakeCard::checks == 0, "nothing run at the start");
            f.update(true, false, t);
            check(FakeCard::checks == 1, "checked when the tab is looked at");
            bool refused = false;
            try { f.enter(t, "STOP RECORDING FIRST"); } catch (const std::runtime_error&) { refused = true; }
            check(refused && !f.armed(t), "not while recording");
            f.enter(t, "");
            f.control(b, t + 1000);
            check(f.armed(t + 1000) && b.controls["format_card"].hint == "ENTER: ERASE ALL", "a first OK arms it");
            f.enter(t + 100000, "");
            check(FakeCard::starts == 0, "a double press is not a second answer");
            f.update(true, false, t + 200000);
            check(!f.armed(t + 200000), "leaving the row takes it back");
            f.enter(t + 300000, "");
            f.enter(t + 1300000, "");
            check(FakeCard::starts == 1 && f.formatting(), "the second OK starts it");
            check(card == "away ", "the receiver's own files on the card let go of before it starts");
            FakeCard::outcome = "Formatted";
            check(f.update(true, true, t + 2000000) && !f.formatting() && f.result() == "Formatted", "how it went, read");
            check(card == "away back ", "and taken up again once it has ended");
            FakeCard::start_ok = false;
            FakeCard::starts = 0;
            f.enter(t + 3000000, "");
            bool failed = false;
            try { f.enter(t + 4000000, ""); } catch (const std::runtime_error&) { failed = true; }
            check(failed && !f.formatting() && card == "away back away back ", "a format that did not start: taken up again");
            FakeCard::start_ok = true;
        }
        // DVR > USB Storage: the card let go of before the helper is asked,
        // the panel while it is away, back on ENTER or by itself (ejected).
        {
            FakeUsb::line = "off turned off";
            UsbStorageFlow<FakeUsb> u;
            check(!u.active() && u.said().empty() && !FakeUsb::away, "an old line is not news at the start");
            std::vector<bool> card;
            u.on_card = [&](bool back) { card.push_back(back); };
            bool refused = false;
            try { u.enter("Stop recording first"); } catch (const std::runtime_error&) { refused = true; }
            check(refused && FakeUsb::ons == 0 && card.empty(), "not while recording");
            const uint64_t t = 10000000;
            u.enter("");
            check(FakeUsb::ons == 1 && card == std::vector<bool>{false} && FakeUsb::away && u.active(),
                  "files closed, then shared; recorders refuse");
            check(u.prompt().subject == "Sharing the card" && u.prompt().keys.empty(), "the panel while it starts");
            FakeUsb::line = "on SD card, 63.9 GB";
            check(u.update(false, t) == UsbStorageFlow<FakeUsb>::Event::None && u.phase() == UsbStorageFlow<FakeUsb>::Phase::On,
                  "on, read");
            check(u.prompt().subject == "SD card, 63.9 GB" && u.prompt().keys.size() == 1, "the panel while it is on");
            BackendState b;
            u.control(b);
            check(b.controls["usb_storage"].text == "ON" && b.controls["usb_storage"].hint == "ENTER: TURN OFF", "the row");
            check(u.key(false) && FakeUsb::offs == 0, "the panel takes every key, BACK does nothing");
            check(u.key(true) && FakeUsb::offs == 1 && u.phase() == UsbStorageFlow<FakeUsb>::Phase::Stopping, "ENTER gives it back");
            FakeUsb::line = "off turned off";
            check(u.update(false, t + 1000000) == UsbStorageFlow<FakeUsb>::Event::Back && !u.active() && !FakeUsb::away &&
                  card.back() && u.said().empty(), "back for recording, nothing to say");
            // Ejected on the computer: the helper ends it by itself.
            u.enter("");
            FakeUsb::line = "on SD card, 63.9 GB";
            u.update(false, t + 2000000);
            FakeUsb::line = "off ejected on the computer";
            check(u.update(false, t + 2100000) == UsbStorageFlow<FakeUsb>::Event::None, "read twice a second, no more");
            check(u.update(false, t + 2600000) == UsbStorageFlow<FakeUsb>::Event::Back &&
                  u.said() == "USB Storage off: ejected on the computer.", "ejected");
            // A failure (the card busy): said on the panel until a key.
            u.enter("");
            FakeUsb::line = "failed the card is in use";
            check(u.update(false, t + 3200000) == UsbStorageFlow<FakeUsb>::Event::Back && !u.active() && u.showing() &&
                  u.prompt().subject == "Not shared", "a failure said on the panel");
            check(u.key(false, false) && u.showing(), "the failure panel stays for other keys");
            check(u.key(false, true) && !u.showing() && u.prompt().empty(), "BACK puts it away");
            // Restarted while shared: it knows.
            FakeUsb::line = "on SD card, 63.9 GB";
            UsbStorageFlow<FakeUsb> again;
            check(again.active() && FakeUsb::away && !again.prompt().empty(), "a restart while shared");
            FakeUsb::line = "off turned off"; FakeUsb::away = false;
        }
        // The rows every receiver makes the same way.
        {
            BackendState b;
            trick_controls(b, 2, 1234);
            check(b.controls["trick_mode"].text == "ON" && b.controls["trick_mode"].live &&
                  b.controls["trick_mode"].help.find("Best flight: 1234.") != std::string::npos, "Trick Score");
            dvr_source_control(b, true, true);
            check(b.controls["dvr_source"].text == "SCREEN" && b.controls["dvr_source"].choice_help.size() == 2, "Source");
            dvr_storage_controls(b, "/mnt/dvr", int64_t(3) << 30);
            check(b.controls["space"].text == "3.0 GB" && storage_text(-1) == "--" && storage_text(512 << 20) == "512 MB",
                  "Space Left");
        }
        {
            // The pairing window is not opened while the quad is armed
            // (ui/bind_guard.hpp): the flight controller's last word, kept
            // half a minute past it; an open window can always be closed.
            BfTelem f;
            check(!bind_refused(f, 5000000, false), "No flight controller heard: binding is allowed");
            f.arm = 0; f.stamp_us = 4000000;
            check(!bind_refused(f, 5000000, false), "Disarmed: binding is allowed");
            f.arm = 1;
            check(bind_refused(f, 5000000, false), "Armed: no pairing window is opened");
            check(!bind_refused(f, 5000000, true), "Armed: an open pairing window can be closed");
            check(bind_refused(f, 4000000 + kBindArmedHoldUs - 1, false), "A link lost in flight: still refused");
            check(!bind_refused(f, 4000000 + kBindArmedHoldUs, false), "A quad gone quiet for good: binding is allowed again");
            // may_fly: what takes the picture away by itself waits.
            BfTelem none, q;
            check(may_fly(none, 5000000, 4990000), "Live pictures and no flight controller heard: it may be in the air");
            check(!may_fly(none, 5000000, 0) && !may_fly(none, 5000000, 3000000), "No pictures, or none any more: nothing to lose");
            q.arm = 0; q.stamp_us = 4900000;
            check(!may_fly(q, 5000000, 4990000), "Said to be disarmed just now: on the ground");
            check(may_fly(q, 4900000 + kDisarmedSaidUs, 4890000 + kDisarmedSaidUs), "Said too long ago: not known any more");
            q.arm = 1;
            check(may_fly(q, 5000000, 5000001), "Armed, a picture newer than the time read");
        }
        // DVR > Record on Arm, as both receivers drive it.
        {
            using A = RecordOnArm::Action;
            RecordOnArm r;
            check(r.update(0, 1, false, false, "") == A::None, "Off: arming records nothing");
            check(r.update(100, 0, true, false, "") == A::None, "On: disarmed, nothing");
            check(r.update(200, 1, true, false, "") == A::Start, "On: the arming starts REC");
            check(r.update(300, 1, true, true, "a.mp4") == A::None && r.file() == "a.mp4", "Its file is ours");
            check(r.update(400, -1, true, true, "a.mp4") == A::None && r.update(5000, -1, true, true, "a.mp4") == A::None,
                  "The link quiet stops nothing");
            check(r.update(5100, 1, true, true, "a.mp4") == A::None, "Armed again after the quiet: no second start");
            check(r.update(6000, 0, true, true, "a.mp4") == A::None && r.update(8000, 1, true, true, "a.mp4") == A::None &&
                  r.update(9000, 0, true, true, "a.mp4") == A::None && r.update(11999, 0, true, true, "a.mp4") == A::None,
                  "Re-armed within 3 s keeps recording; 3 s from the last disarm not yet up");
            check(r.update(12000, 0, true, true, "a.mp4") == A::Stop && r.file().empty(), "3 s after the disarm it stops");
            RecordOnArm g;   // the goggles started with the craft already armed
            check(g.update(0, 1, true, false, "") == A::Start, "The first word, armed, starts REC");
            RecordOnArm mine;   // a recording the pilot started
            check(mine.update(0, 1, true, true, "p.mp4") == A::None && mine.update(100, 0, true, true, "p.mp4") == A::None &&
                  mine.update(5000, 0, true, true, "p.mp4") == A::None, "One the pilot started is theirs");
            RecordOnArm stopped;   // REC pressed while it records
            stopped.update(0, 1, true, false, ""); stopped.update(100, 1, true, true, "b.mp4");
            check(stopped.update(200, 1, true, false, "") == A::None && stopped.file().empty() &&
                  stopped.update(300, 1, true, true, "c.mp4") == A::None && stopped.update(400, 0, true, true, "c.mp4") == A::None &&
                  stopped.update(5000, 0, true, true, "c.mp4") == A::None, "Stopped with REC, the next one is the pilot's");
            RecordOnArm split;   // the stream's sets changed: the recording goes on in a new file
            split.update(0, 1, true, false, ""); split.update(100, 1, true, true, "s1.mp4");
            check(split.update(200, 1, true, true, "s2.mp4") == A::None && split.file() == "s2.mp4" &&
                  split.update(300, 0, true, true, "s2.mp4") == A::None && split.update(3300, 0, true, true, "s2.mp4") == A::Stop,
                  "A split recording is still ours: its new file stops 3 s after the disarm");
            RecordOnArm split_after;   // split after the disarm, in the 3 s
            split_after.update(0, 1, true, false, ""); split_after.update(100, 1, true, true, "t1.mp4"); split_after.update(200, 0, true, true, "t1.mp4");
            check(split_after.update(1000, 0, true, true, "t2.mp4") == A::None && split_after.update(3200, 0, true, true, "t2.mp4") == A::Stop,
                  "Split in the 3 s after the disarm: the new file stops");
            RecordOnArm failed;   // the recorder would not start
            failed.update(0, 1, true, false, "");
            check(failed.update(1999, 1, true, false, "") == A::None && failed.update(2000, 1, true, false, "") == A::Start && failed.starts() == 2 &&
                  failed.update(4000, 1, true, false, "") == A::Start && failed.update(6000, 1, true, false, "") == A::Start &&
                  failed.starts() == RecordOnArm::kStarts && failed.update(7000, 1, true, false, "") == A::None,
                  "A start that opened no file in 2 s is asked again while armed");
            check(failed.update(8000, 1, true, false, "") == A::None && failed.update(10000, 1, true, false, "") == A::None &&
                  failed.update(10100, 1, true, true, "d.mp4") == A::None && failed.update(10200, 0, true, true, "d.mp4") == A::None &&
                  failed.update(15000, 0, true, true, "d.mp4") == A::None,
                  "Given up after its last repeat: it claims no later recording");
            RecordOnArm late;   // refused at the arming, taken at the repeat
            late.update(0, 1, true, false, "");
            check(late.update(2000, 1, true, false, "") == A::Start && late.update(2100, 1, true, true, "e.mp4") == A::None &&
                  late.file() == "e.mp4" && late.update(3000, 0, true, true, "e.mp4") == A::None &&
                  late.update(6000, 0, true, true, "e.mp4") == A::Stop,
                  "A repeat that starts is the arming's recording: it stops 3 s after the disarm");
            RecordOnArm landed;   // disarmed before the repeat was due
            landed.update(0, 1, true, false, "");
            check(landed.update(1000, 0, true, false, "") == A::None && landed.update(2000, 0, true, false, "") == A::None &&
                  landed.update(2100, 0, true, true, "f.mp4") == A::None && landed.update(9000, 0, true, true, "f.mp4") == A::None,
                  "Disarmed first: no repeat, and no later recording is its");
        }
        {   // no row of AR's in the menu; and where the build has no AR, Up on the live picture is nothing
            Model m; m.tab = 2;
            for (const auto& r : m.rows(monotonic_us())) check(r.id.compare(0, 3, "ar_") != 0, "No AR row in the menu");
#ifndef KESTREL_AR
            Controller c(m);
            int asked = 0;
            c.apply_receiver = [&](const std::string&, int) { asked++; return std::string(); };
            c.key(Key::Up); c.key(Key::Up); c.key(Key::Down);
            check(!asked && !m.menu_open, "Without AR, Up and Down on the live picture do nothing");
#endif
        }
#ifdef KESTREL_AR
        // AR's strip and panel: their keys.
        {
            Model m; m.tab = 2; m.menu.hud.ar_gates = true;
            for (const auto& r : m.rows(monotonic_us())) check(r.id.compare(0, 3, "ar_") != 0, "No AR row in the menu: it is the panel's");
        }
        {   // AR's strip and panel: Up, Up, and Down or Back a step at a time
            Model m; Controller c(m);
            auto& a = m.backend.ar;
            m.ar_main = true;
            a = ar_launcher_base();
            check(int(a.cards.size()) == ArLauncher::kCards && a.cards[ArLauncher::kNone].id == "ar_none" && a.options.empty(),
                  "The games that came with the goggles, NONE with them, and no page");
            a.chosen = 1;
            std::string said; int with = -1;
            c.apply_receiver = [&](const std::string& id, int v) { said = id; with = v; if (id == "ar_on") a.on = a.strip = v != 0; return std::string(); };
            c.key(Key::Up); c.key(Key::Down);
            check(said.empty() && !m.menu_open, "No AR here: Up and Down do nothing");
            m.menu.hud.ar_gates = true;
            c.key(Key::Down);
            check(said.empty(), "AR off: Down does nothing");
            m.ar_main = false;
            c.key(Key::Up); c.key(Key::Up); c.key(Key::Down);
            check(said.empty() && !m.menu_open && !m.launcher_open, "Not the main screen: Up and Down do nothing");
            a.on = a.strip = true;
            c.key(Key::Up); c.key(Key::Down); c.key(Key::Enter);
            check(said.empty() && !m.launcher_open, "AR on, not the main screen: no panel, and it is not turned off either");
            c.key(Key::Menu);
            a.on = a.strip = m.menu_open = false;
            m.stage = MenuStage::Pick; m.scene = SceneMode::Live;
            m.ar_main = true;
            c.key(Key::Up);
            check(said == "ar_on" && with == 1 && !m.menu_open, "Up: AR on, the strip");
            c.key(Key::Up, true);
            check(!m.launcher_open, "Held, Up goes no further");
            c.key(Key::Up);
            check(m.launcher_open && m.menu_open && m.launcher_at.card == 1 && m.launcher_at.where == ArCursor::Games,
                  "Up again: the panel, on the game that is on");
            c.key(Key::Up); c.key(Key::Up, true);
            check(m.launcher_open && m.launcher_at.card == 1 && m.launcher_at.where == ArCursor::Games, "Up goes no further than the games");
            c.key(Key::Right); a.cards[2].off = true; said.clear(); c.key(Key::Enter);
            check(said.empty() && m.launcher_open, "OK on a game this quad cannot play does nothing");
            a.cards[2].off = false; c.key(Key::Enter);
            check(said == "ar_coins" && with == 1 && m.launcher_open && m.launcher_at.where == ArCursor::Games, "OK on another game chooses it, the panel stays");
            for (int i = 0; i < 30; i++) c.key(Key::Left, i > 0);
            check(m.launcher_at.card == ArLauncher::kNone, "Left, held too, to the first, NONE, and no further");
            c.key(Key::Right);
            check(m.launcher_at.card == 0, "...the first game beside it");
            for (int i = 0; i < 30; i++) c.key(Key::Right, i > 0);
            check(m.launcher_at.card == ArLauncher::kNone - 1, "Right to the last game and no further");
            for (int i = 0; i < 6; i++) c.key(Key::Left);
            // What is set for every game: the row under them, and the page of all of it.
            c.key(Key::Down); said.clear();
            check(m.launcher_open && m.launcher_at.where == ArCursor::Chips && m.launcher_at.chip == 0 && m.launcher_at.card == 2, "Down: the row under the games");
            c.key(Key::Down, true);
            check(m.launcher_open, "Held, Down stops there");
            const int home = ar_chip_tile(a, 1), ceiling = ar_chip_tile(a, 2);
            const auto chips_say = [&](std::vector<std::string> ids) {
                bool ok = ar_chips(a) == int(ids.size()) + 1 && ar_chip_tile(a, int(ids.size())) < 0;
                for (int i = 0; ok && i < int(ids.size()); i++) { const int t = ar_chip_tile(a, i); ok = t >= 0 && a.tiles[size_t(t)].id == ids[size_t(i)]; }
                return ok;
            };
            check(chips_say({"ar_area", "ar_home", "ar_ceiling", "ar_map", "ar_signal"}), "...the play area, what can be in the picture beside a game, and ALL SETTINGS the last");
            a.tiles[size_t(home)].off = true;
            check(chips_say({"ar_room_m", "ar_sounds", "ar_gyro"}), "Without a GPS: what is set in a room");
            a.tiles[size_t(home)].off = false;
            c.key(Key::Left); c.key(Key::Right); c.key(Key::Right);
            a.tiles[size_t(ceiling)].off = true; c.key(Key::Enter);
            check(said.empty() && m.launcher_at.chip == 2, "OK on one with no use does nothing");
            a.tiles[size_t(ceiling)].off = false; a.tiles[size_t(ceiling)].next = 1; c.key(Key::Enter);
            check(said == "ar_ceiling" && with == 1 && m.launcher_open && m.launcher_at.where == ArCursor::Chips, "With a use, OK sets it to its next");
            said.clear(); c.key(Key::Enter, true);
            check(said.empty(), "Held, OK steps nothing on");
            for (int i = 0; i < 9; i++) c.key(Key::Right, i > 0);
            check(m.launcher_at.chip == ar_chips(a) - 1 && said.empty(), "Right to ALL SETTINGS, the last, and no further; nothing is changed on the way");
            c.key(Key::Enter);
            check(m.launcher_at.where == ArCursor::Settings && m.launcher_at.tile == 0 && said.empty(), "OK there: all settings, on the first");
            c.key(Key::Back);
            check(m.launcher_open && m.launcher_at.where == ArCursor::Chips && m.launcher_at.chip == ar_chips(a) - 1, "Back: the row under the games, on ALL SETTINGS");
            c.key(Key::Enter);
            check(m.launcher_at.where == ArCursor::Settings && m.launcher_at.tile == 0, "OK on ALL SETTINGS: on the first of them");
            {   // a game's own options are rows of its page (below), no settings of all games
                bool none = true;
                for (const auto& t : a.tiles)
                    for (const char* id : {"ar_air_race_level", "ar_lockdown_fire", "ar_lockdown_aim", "ar_canyon_no", "ar_courses", "ar_style", "ar_ghost", "ar_lines", "ar_rabbit", "ar_mods"}) none = none && t.id != id;
                check(none, "No game's own option is one of them");
            }
            for (int i = 0; i < 20; i++) c.key(Key::Down, i > 0);
            check(m.launcher_open && m.launcher_at.tile == ArLauncher::kPlaceTiles - 1, "Down to the foot of its column and no further");
            c.key(Key::Right);
            check(m.launcher_at.tile == ArLauncher::kTiles - 1, "Right: the extras, the last where that column is shorter");
            a.tiles[ArLauncher::kTiles - 1].next = 1; c.key(Key::Enter);
            check(said == "ar_ceiling" && with == 1 && m.launcher_at.where == ArCursor::Settings, "OK sets one to its next");
            c.key(Key::Right); for (int i = 0; i < 9; i++) c.key(Key::Up);
            check(m.launcher_at.tile == ArLauncher::kPlaceTiles, "Up to the first extra and no further");
            c.key(Key::Left);
            check(m.launcher_at.tile == 0, "Left: the first column");
            c.key(Key::Back, true);
            check(m.launcher_at.where == ArCursor::Settings, "Held, Back closes no page");
            c.key(Key::Back); c.key(Key::Up);
            check(m.launcher_at.where == ArCursor::Games && m.launcher_at.card == 2, "Back, and Up: the game it was on");
            c.key(Key::Down); c.key(Key::Down);
            check(!m.launcher_open && !m.menu_open && a.on, "Down past the last row: the strip");
            c.key(Key::Down, true);
            check(a.on, "Held, Down does not turn AR off");
            c.key(Key::Down);
            check(said == "ar_on" && with == 0 && !a.on, "Down on the strip: AR off");
            c.key(Key::Up); c.key(Key::Up); c.key(Key::Back);
            check(!m.launcher_open && !m.menu_open && a.on, "Back on the panel: the strip");
            c.key(Key::Back);
            check(!a.on && m.scene == SceneMode::Live, "Back on the strip: AR off, not the gallery");
            c.key(Key::Up); c.key(Key::Up); c.key(Key::Enter);
            check(!m.launcher_open && !m.menu_open && a.on, "OK on the game that is on: done, the strip");
            a.strip = false; said.clear(); c.key(Key::Down);
            check(said.empty(), "The strip out of the picture: Down is not its");
            c.key(Key::Up);
            check(said == "ar_on" && !m.launcher_open, "...and Up brings it back first");
            a.armed = true; said.clear(); c.key(Key::Up); c.key(Key::Down); c.key(Key::Back);
            check(said.empty() && !m.launcher_open, "Armed, none of it is the strip's");
            a.armed = false; a.making = true; c.key(Key::Down); c.key(Key::Up);
            check(a.on && !m.launcher_open, "Making a play area, the arrows are its");
            c.key(Key::Enter);
            check(m.launcher_open && m.launcher_at.where == ArCursor::Chips && a.tiles[size_t(ar_chip_tile(a, m.launcher_at.chip))].id == "ar_area", "...and OK opens the panel on it, to finish");
            c.key(Key::Back);
            check(!m.launcher_open, "Back from there: the picture, to go on with it");
            a.making = false; m.menu.analog.on = true; c.key(Key::Up);
            check(!m.launcher_open, "In ANALOG Up is not AR's");
        }
        {   // the page of the game that is on: OK on its card where it has options, a row for each, and what each key asks for
            Model m; Controller c(m);
            auto& a = m.backend.ar;
            m.ar_main = true;
            auto& at = m.launcher_at;
            a = ar_launcher_base();
            a.on = a.strip = true; m.menu.hud.ar_gates = true;
            const int game = 4;
            check(a.cards[size_t(game)].id == "ar_air_race", "(Air Race's card)");
            a.chosen = game;
            const auto rows = [] {
                std::vector<ArLauncher::Option> o{
                    ar_row("level", "RACE LEVEL", "EASY", 0, 0, 1, 1),                 // a choice, on its first
                    ar_row("distance", "GATE DISTANCE", "100 %", 100, 90, 110, 100),   // a number: OK has nothing to do
                    ar_row("laps", "LAPS", "5", 2, 1, 2, 0),                           // a choice, on its last: OK goes round to the first
                    ar_row("courses", "AR COURSES", "THE BIG OAK", 0, -1, 1, 0),       // a page of the goggles' own
                    ar_row("ghost", "GHOST QUAD", "OFF", 0, -1, 1, 1),                 // of no use as things are
                };
                o[3].open = true; o[3].set = "ar_courses";
                o[4].off = true; o[4].note = "NEEDS GPS";
                return o;
            };
            std::vector<std::pair<std::string, int>> asked;
            // The receiver, as far as the page goes: Gate Distance, 50 to 150 by 10, is as it was last asked for.
            c.apply_receiver = [&](const std::string& id, int v) {
                asked.push_back({id, v});
                for (auto& o : a.options)
                    if (id == "opt.distance" && o.set == id) {
                        o.now = o.ok = v; o.less = std::max(50, v - 10); o.more = std::min(150, v + 10);
                        o.value = std::to_string(v) + " %"; o.changed = v != 100;
                    }
                return std::string();
            };
            const auto last = [&](size_t n, const std::string& id, int v) { return asked.size() == n && asked.back() == std::make_pair(id, v); };
            c.key(Key::Up);
            check(m.launcher_open && at.card == game && at.where != ArCursor::Page, "The panel, on Air Race");
            c.key(Key::Enter);
            check(!m.launcher_open && !m.menu_open && at.where != ArCursor::Page && asked.empty(), "A game with no options: OK on it closes the panel, as before");
            a.options = rows();
            c.key(Key::Up);
            check(m.launcher_open && at.card == game && at.where != ArCursor::Page, "With options: the panel still opens as the panel");
            c.key(Key::Left); c.key(Key::Enter);
            check(last(1, "ar_tower", 1) && at.where != ArCursor::Page && m.launcher_open, "OK on a game that is not on chooses it: no page");
            c.key(Key::Down); c.key(Key::Right); c.key(Key::Right);
            const auto& look = a.tiles[size_t(ar_chip_tile(a, 2))];
            a.tiles[size_t(ar_chip_tile(a, 2))].next = 2; c.key(Key::Enter);
            check(at.where == ArCursor::Chips && last(2, look.id, 2), "OK under the games is that setting's: no page");
            c.key(Key::Up);
            check(at.where == ArCursor::Games && at.card == 3, "Up: the game it was on");
            c.key(Key::Right);
            asked.clear(); c.key(Key::Enter, true);
            check(at.card == game && at.where != ArCursor::Page && m.launcher_open, "Held, OK opens no page");
            c.key(Key::Enter);
            check(m.launcher_open && m.menu_open && at.where == ArCursor::Page && at.row == 0 && at.card == game && asked.empty(),
                  "OK on the game that is on: its page, on the first row, nothing asked");
            // The first row, a choice on its first value.
            c.key(Key::Up); c.key(Key::Up, true);
            check(at.where == ArCursor::Page && at.row == 0 && asked.empty(), "Up stops at the first row");
            c.key(Key::Left); c.key(Key::Left, true);
            check(asked.empty(), "Left at the first value asks for nothing");
            c.key(Key::Right);
            check(last(1, "opt.level", 1), "Right asks for the next value, by the row's own name for it");
            c.key(Key::Right, true);
            check(last(2, "opt.level", 1), "Held, Right still asks");
            c.key(Key::Enter);
            check(last(3, "opt.level", 1), "OK asks for the row's next");
            c.key(Key::Enter, true);
            check(asked.size() == 3, "Held, OK asks for nothing");
            // A number: held, it steps on, as far as it goes.
            c.key(Key::Down); asked.clear();
            c.key(Key::Enter);
            check(at.row == 1 && asked.empty(), "OK where its next is what it is already: nothing");
            c.key(Key::Right);
            check(last(1, "opt.distance", 110), "Right: a step more");
            for (int i = 0; i < 3; i++) c.key(Key::Right, true);
            check(last(4, "opt.distance", 140), "Held, Right steps the number on and on");
            c.key(Key::Right); c.key(Key::Right); c.key(Key::Right, true);
            check(last(5, "opt.distance", 150) && a.options[1].value == "150 %", "Right at the last value asks for nothing");
            c.key(Key::Left, true); c.key(Key::Left, true);
            check(last(7, "opt.distance", 130), "Held, Left steps it back");
            // A choice on its last value.
            c.key(Key::Down); asked.clear();
            c.key(Key::Right); c.key(Key::Right, true);
            check(at.row == 2 && asked.empty(), "Right at a choice's last asks for nothing");
            c.key(Key::Left);
            check(last(1, "opt.laps", 1), "Left: the one before");
            c.key(Key::Enter);
            check(last(2, "opt.laps", 0), "OK at the last: round to the first");
            // A row that opens a page of the goggles' own.
            c.key(Key::Down); asked.clear();
            c.key(Key::Left); c.key(Key::Right); c.key(Key::Left, true); c.key(Key::Right, true);
            check(at.row == 3 && asked.empty(), "A row that opens a page: Left and Right are not its");
            c.key(Key::Enter);
            check(last(1, "ar_courses", 0) && at.where == ArCursor::Page && m.launcher_open, "...OK asks for it, whatever its numbers");
            c.key(Key::Enter, true);
            check(asked.size() == 1, "...a press at a time");
            // A row of no use as things are.
            c.key(Key::Down); asked.clear();
            c.key(Key::Left); c.key(Key::Right); c.key(Key::Enter); c.key(Key::Left, true); c.key(Key::Right, true); c.key(Key::Enter, true);
            check(at.row == 4 && at.where == ArCursor::Page && asked.empty(), "A greyed row: nothing from any key");
            // Under the rows, BACK TO DEFAULTS.
            c.key(Key::Down);
            check(at.row == int(a.options.size()) && at.where == ArCursor::Page, "Down past the last option: BACK TO DEFAULTS");
            c.key(Key::Down); c.key(Key::Down, true);
            check(at.row == int(a.options.size()) && at.where == ArCursor::Page && m.launcher_open, "Down stops there: not the tiles, not the strip");
            for (auto& o : a.options) o.changed = false;
            asked.clear();
            c.key(Key::Enter); c.key(Key::Left); c.key(Key::Right);
            check(asked.empty(), "BACK TO DEFAULTS with every option as it came: nothing");
            a.options[4].changed = true;
            c.key(Key::Left); c.key(Key::Right);
            check(asked.empty(), "...Left and Right are never its");
            c.key(Key::Enter);
            check(last(1, "opt.defaults", 1), "...with one changed, OK asks for them all back");
            c.key(Key::Enter, true);
            check(asked.size() == 1, "...a press at a time");
            for (int i = 0; i < 8; i++) c.key(Key::Up, i > 2);
            check(at.row == 0 && at.where == ArCursor::Page, "Up, held too, back to the first row and no further");
            c.key(Key::Down); c.key(Key::Down);
            // Back, a step at a time.
            asked.clear(); c.key(Key::Back, true);
            check(at.where == ArCursor::Page && at.row == 2 && m.launcher_open, "Held, Back does nothing");
            c.key(Key::Back);
            check(m.launcher_open && m.menu_open && at.where != ArCursor::Page && at.card == game && asked.empty(), "Back: the page closed, the panel still up, the cursor on the game");
            c.key(Key::Back, true);
            check(m.launcher_open, "Held, Back does not close the panel either");
            c.key(Key::Back);
            check(!m.launcher_open && !m.menu_open && a.on && asked.empty(), "Back again: the panel closed, the strip");
            c.key(Key::Up);
            check(m.launcher_open && at.where != ArCursor::Page && at.card == game, "Opened again: the panel, not the page");
            c.key(Key::Enter);
            check(at.where == ArCursor::Page && at.row == 0, "...and its page on its first row again");
            c.key(Key::Down); c.key(Key::Menu);
            check(!m.launcher_open && !m.menu_open && at.where != ArCursor::Page && m.scene == SceneMode::Live && a.on && asked.empty(), "Menu on the page: all of it closed at once");
            c.key(Key::Up);
            check(m.launcher_open && at.where != ArCursor::Page, "...and the panel next time");
            // The game stopped, or another chosen, under the open page: the next key finds the panel.
            c.key(Key::Enter);
            a.options.clear();
            c.key(Key::Up);
            check(m.launcher_open && at.where != ArCursor::Page && at.card == game && asked.empty(), "The game's options gone under the page: the panel, nothing asked");
            a.options = rows();
            c.key(Key::Enter);
            check(at.where == ArCursor::Page, "(the page again)");
            a.chosen = 2;
            c.key(Key::Down);
            check(m.launcher_open && at.where != ArCursor::Page && asked.empty(), "Another game on under the page: the panel, nothing asked");
        }
        {   // a setting with all it can be on a page (Room Size): from the row under the games or from all settings
            ArLauncher a = ar_launcher_base();
            for (auto& t : a.tiles) if (t.id == "ar_home") t.off = true;   // (no GPS: Room Size is the first of the row)
            auto& room = a.tiles[size_t(ar_chip_tile(a, 0))];
            check(room.id == "ar_room_m", "Room Size, the first without a GPS");
            room.picks = {{-1, "OUTDOORS", ""}, {0, "NOT SET", ""}, {4, "4 M", ""}, {6, "6 M", ""}, {10, "10 M", ""}};
            room.now = 6;
            ArCursor at = ar_cursor_at(a, 1);
            ar_panel_key(a, &at, ArKey::Down, false);
            ArAsk k = ar_panel_key(a, &at, ArKey::Ok, false);
            check(k.what == ArAsk::kNothing && at.where == ArCursor::Pick && at.pick == 3, "OK: all of them, on the one it is, nothing changed");
            k = ar_panel_key(a, &at, ArKey::Ok, true);
            check(k.what == ArAsk::kNothing && at.where == ArCursor::Pick, "Held, OK takes none");
            for (int i = 0; i < 5; i++) k = ar_panel_key(a, &at, ArKey::Right, i > 0);
            check(k.what == ArAsk::kNothing && at.pick == 4, "Right to the last and no further, nothing changed on the way");
            k = ar_panel_key(a, &at, ArKey::Back, false);
            check(k.what == ArAsk::kNothing && at.where == ArCursor::Chips && at.chip == 0, "Back: as it was, where it was opened");
            ar_panel_key(a, &at, ArKey::Ok, false);
            for (int i = 0; i < 9; i++) ar_panel_key(a, &at, ArKey::Left, i > 0);
            check(at.pick == 0, "Left, held, to the first");
            k = ar_panel_key(a, &at, ArKey::Ok, false);
            check(k.what == ArAsk::kSet && k.id == "ar_room_m" && k.value == -1 && at.where == ArCursor::Chips, "OK takes the one it is on, and is back");
            for (int i = 0; i < 9; i++) ar_panel_key(a, &at, ArKey::Right, i > 0);
            ar_panel_key(a, &at, ArKey::Ok, false);
            check(at.where == ArCursor::Settings && at.tile == 0, "All settings, on Room Size");
            ar_panel_key(a, &at, ArKey::Ok, false);
            check(at.where == ArCursor::Pick, "...OK opens it there too");
            k = ar_panel_key(a, &at, ArKey::Ok, false);
            check(k.what == ArAsk::kNothing && at.where == ArCursor::Settings && at.tile == 0, "OK on the one it is: back, nothing to change");
            ar_panel_key(a, &at, ArKey::Ok, false);
            room.picks.clear();
            ar_cursor_fit(a, &at);
            check(at.where == ArCursor::Settings, "None of them any more: back where it was opened");
        }
        {   // ar_panel_key itself: held, a key moves and steps a number on, and does nothing a press should be needed for
            ArLauncher a = ar_launcher_base();
            a.chosen = 5;
            a.options = {ar_row("distance", "GATE DISTANCE", "100 %", 100, 90, 110, 120)};
            ArCursor at = ar_cursor_at(a, a.chosen);
            check(at.card == 5 && at.where != ArCursor::Page && at.row == 0, "As the panel opens: on the game that is on, no page");
            ArAsk k = ar_panel_key(a, &at, ArKey::Ok, true);
            check(k.what == ArAsk::kNothing && at.where != ArCursor::Page, "Held, OK opens no page");
            k = ar_panel_key(a, &at, ArKey::Ok, false);
            check(k.what == ArAsk::kNothing && at.where == ArCursor::Page && at.row == 0, "OK: the page, nothing asked");
            k = ar_panel_key(a, &at, ArKey::Right, true);
            check(k.what == ArAsk::kSet && k.id == "opt.distance" && k.value == 110, "Held, Right asks for more");
            k = ar_panel_key(a, &at, ArKey::Left, true);
            check(k.what == ArAsk::kSet && k.id == "opt.distance" && k.value == 90, "Held, Left asks for less");
            k = ar_panel_key(a, &at, ArKey::Ok, true);
            check(k.what == ArAsk::kNothing, "Held, OK on a row asks for nothing");
            k = ar_panel_key(a, &at, ArKey::Ok, false);
            check(k.what == ArAsk::kSet && k.id == "opt.distance" && k.value == 120, "OK asks for what the row says is its next");
            k = ar_panel_key(a, &at, ArKey::Down, true);
            check(k.what == ArAsk::kNothing && at.row == 1, "Held, Down moves over the rows");
            k = ar_panel_key(a, &at, ArKey::Down, false);
            check(k.what == ArAsk::kNothing && at.row == 1 && at.where == ArCursor::Page, "Down on BACK TO DEFAULTS: nothing, and not the strip");
            k = ar_panel_key(a, &at, ArKey::Ok, true);
            check(k.what == ArAsk::kNothing, "Held, OK on BACK TO DEFAULTS asks for nothing");
            a.options[0].changed = true;
            k = ar_panel_key(a, &at, ArKey::Ok, true);
            check(k.what == ArAsk::kNothing, "...changed or not");
            k = ar_panel_key(a, &at, ArKey::Back, false);
            check(k.what == ArAsk::kNothing && at.where != ArCursor::Page && at.card == 5, "Back on the page: the panel, the cursor on the game");
            k = ar_panel_key(a, &at, ArKey::Back, false);
            check(k.what == ArAsk::kLeave && at.card == 5, "Back on the panel: leave");
        }
        {   // armed with the page open: all of it out of the way, nothing asked; and the panel, not the page, after the landing
            Model m; Controller c(m);
            auto& a = m.backend.ar;
            m.ar_main = true;
            a = ar_launcher_base();
            a.on = a.strip = true; m.menu.hud.ar_gates = true;
            a.chosen = 5;
            a.options = {ar_row("level", "RACE LEVEL", "MEDIUM", 1, 0, 2, 2), ar_row("distance", "GATE DISTANCE", "100 %", 100, 90, 110, 110)};
            int asked = 0;
            c.apply_receiver = [&](const std::string&, int) { asked++; return std::string(); };
            uint64_t t = 100000000;
            const auto fc = [&](int arm) { t += 10000; m.backend.flight.stamp_us = t; m.backend.flight.arm = arm; a.armed = arm == 1; c.tick(t); };
            fc(0);
            c.key(Key::Up); c.key(Key::Enter); c.key(Key::Down);
            fc(0);
            check(m.launcher_open && m.menu_open && m.launcher_at.where == ArCursor::Page && m.launcher_at.row == 1 && !asked, "Disarmed: the page stays open");
            fc(1);
            check(!m.launcher_open && !m.menu_open && m.scene == SceneMode::Live && !asked, "Armed with the page open: the panel and the page closed, nothing asked");
            c.key(Key::Up); c.key(Key::Down); c.key(Key::Left); c.key(Key::Right); c.key(Key::Back);
            check(!m.launcher_open && !m.menu_open && !asked, "Armed, nothing of AR's opens and nothing is asked");
            c.key(Key::Enter);
            check(m.menu_open && !m.launcher_open && !asked, "...OK is the menu's then, not the page's");
            c.key(Key::Menu);
            check(!m.menu_open && !m.launcher_open && !asked, "...and Menu closes that");
            fc(1); fc(0);
            c.key(Key::Up);
            check(m.launcher_open && m.launcher_at.where != ArCursor::Page && m.launcher_at.card == 5 && !asked, "Landed, Up: the panel on the game, not the page it was closed on");
            c.key(Key::Right, true); c.key(Key::Left); c.key(Key::Left);
            check(!asked && m.launcher_at.where != ArCursor::Page && m.launcher_at.card == 4, "...its arrows the panel's, no option's");
        }
        {   // when the strip shows
            ArStrip s; const uint64_t sec = 1000000; uint64_t t = 100 * sec;
            check(!s.update(t, false, true, false, 0), "AR off: no strip");
            check(s.update(t += sec, true, true, false, 0) && s.update(t += 60 * sec, true, true, false, 3), "On the ground it stays");
            check(s.update(t += sec, true, true, true, 0) && s.update(t + 3 * sec, true, true, true, 0), "Armed, still there for a moment");
            check(!s.update(t += 5 * sec, true, true, true, 0), "...then out of the picture");
            check(s.update(t += sec, true, true, true, 11) && s.update(t + 7 * sec, true, true, true, 11), "Something wrong: back");
            check(!s.update(t += 9 * sec, true, true, true, 11), "...not for the whole flight");
            check(s.update(t += sec, true, true, true, 8), "Something else wrong: back again");
            check(!s.update(t += 20 * sec, true, true, true, 0) && s.update(t += sec, true, true, false, 0), "Landed: back");
            check(!s.update(t += 20 * sec, true, false, false, 0), "No quad: not over the idle screen for good");
            s.asked(t);
            check(s.update(t += sec, true, false, false, 0), "...but there when asked for");
            ArStrip k;
            check(k.update(t, true, true, false, 0) && k.hints(t), "Come up, it says what the buttons do");
            k.update(t += 9 * sec, true, true, false, 0);
            check(!k.hints(t), "...for a moment");
            k.update(t += sec, true, true, true, 0); k.update(t += 9 * sec, true, true, true, 0);
            check(k.update(t += sec, true, true, true, 5) && !k.hints(t), "...not in the air");
            k.update(t += 9 * sec, true, true, true, 5); k.update(t += sec, true, true, false, 0);
            check(k.hints(t), "...and again after a landing");
        }
        {   // the pilot's mods, further games in the row, NONE the first: every step of the cursor stays on something, and all of it is reached
            for (int mods : {0, 1, 6, 13}) {
                const ArLauncher a = ar_with_mods(mods);
                const int n = ArLauncher::kCards + mods;
                const std::string with = " (" + std::to_string(mods) + " mods)";
                std::set<int> cards;
                bool round = true;
                for (int i = 0; i < n; i++) { cards.insert(ar_card_at(a, i)); round = round && ar_place_of(a, ar_card_at(a, i)) == i; }
                check(int(cards.size()) == n && *cards.begin() == 0 && *cards.rbegin() == n - 1 && round, "Every card has a place in the row of its own" + with);
                check(ar_card_at(a, 0) == ArLauncher::kNone && ar_card_at(a, 1) == 0 && ar_card_at(a, n - 1) == (mods ? n - 1 : ArLauncher::kNone - 1) && (!mods || ar_card_at(a, ArLauncher::kCards) == ArLauncher::kCards), "NONE is the first, then the games, then the mods" + with);
                std::set<int> card, chip, tile;
                std::set<std::array<int, 4>> seen;
                std::vector<ArCursor> next{ar_cursor_at(a, 0)};
                bool on = true, quiet = true;
                while (!next.empty()) {
                    const ArCursor at = next.back(); next.pop_back();
                    // (the places it keeps of where it is not are left out: they are only looked at again there)
                    if (!seen.insert({at.where, at.where == ArCursor::Games ? at.card : 0, at.where == ArCursor::Chips ? at.chip : 0, at.where == ArCursor::Settings ? at.tile : 0}).second) continue;
                    if (at.where == ArCursor::Games) card.insert(at.card);
                    if (at.where == ArCursor::Chips) chip.insert(at.chip);
                    if (at.where == ArCursor::Settings) tile.insert(at.tile);
                    for (ArKey key : {ArKey::Up, ArKey::Down, ArKey::Left, ArKey::Right})
                        for (bool held : {false, true}) {
                            ArCursor to = at;
                            const ArAsk ask = ar_panel_key(a, &to, key, held);
                            const bool past = at.where == ArCursor::Chips && key == ArKey::Down && !held;
                            quiet = quiet && ask.what == (past ? ArAsk::kLeave : ArAsk::kNothing) && ask.id.empty();
                            on = on && to.where != ArCursor::Page && to.card >= 0 && to.card < n && to.chip >= 0 && to.chip < ar_chips(a) && to.tile >= 0 && to.tile < ArLauncher::kTiles;
                            next.push_back(to);
                        }
                    if (at.where == ArCursor::Chips && ar_chip_tile(a, at.chip) < 0) { ArCursor to = at; ar_panel_key(a, &to, ArKey::Ok, false); next.push_back(to); }
                }
                check(on, "The cursor stays on what there is" + with);
                check(quiet, "The arrows ask for nothing but, past the last row, the strip" + with);
                check(int(card.size()) == n && int(chip.size()) == ar_chips(a) && int(tile.size()) == ArLauncher::kTiles, "Every game and every setting is reached" + with);
            }
        }
        {   // Quad Check: from ALL SETTINGS, on the first thing to put right; the arrows along its lines; Back to where it was
            ArLauncher a = ar_launcher_base();
            ArCursor at = ar_cursor_at(a, 0);
            at.where = ArCursor::Settings;
            while (a.tiles[size_t(at.tile)].id != "ar_check") at.tile++;
            const int tile = at.tile;
            check(ar_panel_key(a, &at, ArKey::Ok, false).what == ArAsk::kNothing && at.where == ArCursor::Settings, "Quad Check with nothing known: it stays shut");
            for (int i = 0; i < 4; i++) a.checks.push_back({"LINE", "OK", "", "", i < 2 ? ArLauncher::State::Ready : ArLauncher::State::Missing});
            check(a.to_fix() == 2, "...two of its lines to put right");
            check(ar_panel_key(a, &at, ArKey::Ok, false).what == ArAsk::kNothing && at.where == ArCursor::Check && at.check == 2, "...OK: on the first of them");
            bool quiet = true;
            for (const ArKey k : {ArKey::Ok, ArKey::Left, ArKey::Right, ArKey::Down, ArKey::Down, ArKey::Down}) quiet = quiet && ar_panel_key(a, &at, k, false).what == ArAsk::kNothing;
            check(quiet && at.where == ArCursor::Check && at.check == 3, "...nothing is set from it, and Down stops at the last");
            for (int i = 0; i < 9; i++) ar_panel_key(a, &at, ArKey::Up, true);
            check(at.check == 0, "...Up at the first");
            ar_panel_key(a, &at, ArKey::Back, true);
            check(at.where == ArCursor::Check, "...Back held does nothing");
            ar_panel_key(a, &at, ArKey::Back, false);
            check(at.where == ArCursor::Settings && at.tile == tile, "...Back: its row again");
        }
        {   // the panel's own movement
            const ArLauncher a = ar_with_mods(3);
            ArEase e;
            ArCursor at = ar_cursor_at(a, int(a.cards.size()) - 1);
            ArRise r;
            check(!e.step(a, at, 0.016f) && e.place == float(a.cards.size() - 1), "Opened: on its game at once, nothing moving");
            at.card = ArLauncher::kNone;
            check(e.step(a, at, 0.016f) && e.place < 12 && e.place > 8, "Another game: the row on its way to it");
            float was = e.place;
            bool back = false;
            int n = 0;
            for (; n < 200 && e.step(a, at, 0.016f); n++) { back = back || e.place > was; was = e.place; }
            check(e.place == 0 && !back && n > 5 && n < 60, "...there within a second, and it stops");
            at.where = ArCursor::Settings; e.step(a, at, 0.05f); e.to(&r);
            check(r.settings > 0 && r.settings < 1 && r.page == 0 && r.place == 0, "A page comes up");
            e.closed();
            check(e.place < 0 && e.settings == 0, "The panel gone: from the start again");
        }
        {   // a mod's card is chosen as any other is, and has a page as any other has
            Model m; Controller c(m);
            auto& a = m.backend.ar;
            m.ar_main = true;
            a = ar_with_mods(9);
            a.on = a.strip = true; m.menu.hud.ar_gates = true;
            a.chosen = 13;
            std::string said; int with = -1, times = 0;
            c.apply_receiver = [&](const std::string& id, int v) { said = id; with = v; times++; return std::string(); };
            c.key(Key::Up);
            check(m.launcher_open && m.launcher_at.card == 13, "The panel on a mod that is on");
            c.key(Key::Right); c.key(Key::Enter);
            check(times == 1 && said == a.cards[14].id && said == "mod:ring-4" && with == 1 && m.launcher_open, "OK on a mod's card chooses it: its id, 1");
            for (int i = 0; i < 4; i++) c.key(Key::Right);
            c.key(Key::Enter);
            check(m.launcher_at.card == 18 && times == 2 && said == "mod:ring-8" && with == 1, "...the last mod too");
            a.cards[18].off = true; c.key(Key::Enter);
            check(times == 2, "...not one this quad cannot play");
            a.cards[18].dead = true; c.key(Key::Enter);
            check(times == 3 && said == "ar_mods" && m.launcher_open, "One these goggles cannot run at all: the list it is taken off in");
            a.cards[18].dead = false; times = 2;
            for (int i = 0; i < 5; i++) c.key(Key::Left);
            check(m.launcher_at.card == 13, "(back on the mod that is on)");
            a.options = {ar_row("rings", "RINGS", "10", 10, 5, 15, 15)};
            c.key(Key::Enter);
            check(m.launcher_at.where == ArCursor::Page && times == 2, "A mod that is on, with options: its page");
            c.key(Key::Right);
            check(times == 3 && said == "opt.rings" && with == 15, "...and its rows asked for as any game's");
            c.key(Key::Back); a.options.clear(); c.key(Key::Enter);
            check(!m.launcher_open && times == 3, "A mod that is on, with none: OK closes the panel");
        }
        {   // what the cursor is on taken away under it
            ArLauncher a = ar_with_mods(9);
            ArCursor at = ar_cursor_at(a, 18);
            check(at.card == 18, "On the last mod");
            a.cards.resize(13);
            ar_cursor_fit(a, &at);
            check(at.card == 12 && at.where == ArCursor::Games, "Mods taken off under the cursor: on the last of them");
            a.cards.resize(ArLauncher::kCards);
            ar_cursor_fit(a, &at);
            check(at.card == ArLauncher::kNone, "The last mod taken off: on NONE");
            a = ar_with_mods(9); at = ar_cursor_at(a, 18); at.where = ArCursor::Settings; at.tile = 7;
            a.cards.resize(ArLauncher::kCards);
            ar_cursor_fit(a, &at);
            check(at.where == ArCursor::Settings && at.tile == 7 && at.card == ArLauncher::kNone, "On a setting: it stays there, over a game there is");
            const std::vector<ArLauncher::Option> three{ar_row("a", "A", "1", 1, 0, 2, 2), ar_row("b", "B", "ON", 1, 0, 1, 0), ar_row("c", "C", "5 M", 5, 4, 6, 6)};
            const auto opened = [&](int mods, int chosen) {   // the page of a game that is on, the cursor on its third row
                a = ar_with_mods(mods); a.chosen = chosen; a.options = three;
                at = ar_cursor_at(a, chosen);
                ar_panel_key(a, &at, ArKey::Ok, false); ar_panel_key(a, &at, ArKey::Down, false); ar_panel_key(a, &at, ArKey::Down, false);
                return at.where == ArCursor::Page && at.row == 2 && at.card == chosen;
            };
            check(opened(3, 12), "(a mod's page open)");
            a.options.resize(1);
            ar_cursor_fit(a, &at);
            check(at.where == ArCursor::Page && at.row == 1 && at.card == 12, "Fewer options under the cursor: on BACK TO DEFAULTS, the page still open");
            a.options.clear();
            ar_cursor_fit(a, &at);
            check(at.where != ArCursor::Page && at.card == 12, "The game stopped, no options left: the page closed, the cursor on its card");
            check(opened(3, 12), "(open again)");
            a.chosen = 3;
            ar_cursor_fit(a, &at);
            check(at.where != ArCursor::Page && at.card == 12, "Another game on: the page closed");
            check(opened(3, 12), "(open again)");
            a.cards.resize(ArLauncher::kCards); a.chosen = ArLauncher::kNone; a.options.clear();
            ar_cursor_fit(a, &at);
            check(at.where != ArCursor::Page && at.card == ArLauncher::kNone, "The mod taken off with its page open: closed, on the last card");
            check(opened(3, 12), "(open again)");
            a.cards.resize(ArLauncher::kCards);   // (the cards said before what is on)
            ar_cursor_fit(a, &at);
            check(at.where != ArCursor::Page && at.card == ArLauncher::kNone, "...closed as soon as its card is gone");
            check(opened(0, 4), "(a built-in game's page open)");
            ArCursor same = at;
            ar_cursor_fit(a, &same);
            check(same.where == ArCursor::Page && same.row == at.row && same.card == at.card, "Nothing changed: the cursor where it was");
        }
        {   // the strip's words, and all of them inside the picture at every UI Scaling
            ArLauncher a = ar_launcher_base();
            check(ar_launcher_line(a) == "NO GAME CHOSEN", "Nothing on");
            a.tiles[ArLauncher::kTiles - 2].on = true; a.tiles[ArLauncher::kTiles - 1].on = true;
            check(ar_launcher_line(a) == "MINI-MAP  \xE2\x80\xA2  CEILING", "Extras alone");
            a.chosen = 3;
            check(ar_launcher_line(a, 1) == "FREESTYLE PLAYGROUND  \xE2\x80\xA2  MINI-MAP  \xE2\x80\xA2  1 MORE", "The game, the extras, the rest counted");
            a.on = a.strip = true; a.place = "GPS 17 SATS"; a.need = "NO FLIGHT CONTROLLER DATA";
            for (auto& c : a.cards) { c.pill = "NO FLIGHT CONTROLLER DATA"; c.best = "1:02.40"; }
            for (auto& t : a.tiles) { t.value = "OFF"; t.note = t.id == "ar_area" ? "WAITING FOR GPS" : t.id == "ar_ceiling" ? "NO HEIGHT KNOWN" : t.opens ? "10 TO FIX" : t.extra ? "NEEDS GPS" : "FLY A LAP FIRST"; t.on = t.extra; }   // (the longest each can say)
            for (const char* name : {"AIR UNIT", "BETAFLIGHT", "ANSWER SPEED", "ACCELEROMETER", "BAROMETER", "GPS", "GPS SPEED", "SATELLITES", "USER1 BUTTON", "USER1 SWITCH"})
                a.checks.push_back({name, "NOT MEASURED YET", "Your button in the games: it fires, records a course and marks a play area. Not every game uses it. "
                    "If pinio_box already holds other numbers, keep them and put 40 in a place that says 255.", "set serial_update_rate_hz = 1000", ArLauncher::State(a.checks.size() % 3)});
            const PageWidth wide = [](const std::string& s, float px) { return float(s.size()) * px * 0.62f; };
            // A word's ends: from where to where it is, left to right.
            const auto ends = [&](const PageOp& o) {
                const float w = wide(o.text, o.size), x0 = o.align == 1 ? o.x - w / 2 : o.align == 2 ? o.x - w : o.x;
                return std::make_pair(x0, x0 + w);
            };
            const auto in_picture = [&](const PageOp& o) {
                const auto e = ends(o);
                return e.first >= 10 && e.second <= 1271 && o.y > 20 && o.y < 719 && (o.size > 5 || o.text == "1" || o.text == "2");   // (the posts' numbers in AR Gates' sign: drawn, not read)
            };
            const float kScales[] = {0.5f, 0.8f, 1.0f, 1.3f, 2.0f};
            bool inside = true, apart = true, between = true, clear = true;
            float top = 0;
            // The games alone, and with nine of the pilot's mods among them.
            ArLauncher more = a;
            for (const auto& c : ar_with_mods(9).cards) if (c.sign < 0) { more.cards.push_back(c); more.cards.back().pill = "MADE FOR OTHER GOGGLES"; }
            more.chosen = 16;
            for (const ArLauncher* l : {&a, &more})
                for (float scale : kScales) {
                    std::vector<ArCursor> places(1);   // the strip alone, then every place of the cursor
                    for (int i = 0; i < int(l->cards.size()); i++) places.push_back(ar_cursor_at(*l, i));
                    for (int i = 0; i < ar_chips(*l); i++) { ArCursor k = ar_cursor_at(*l, 7); k.where = ArCursor::Chips; k.chip = i; places.push_back(k); }
                    for (int i = 0; i < ArLauncher::kTiles; i++) { ArCursor k = ar_cursor_at(*l, 7); k.where = ArCursor::Settings; k.tile = i; places.push_back(k); }
                    for (int i = 0; i < int(l->checks.size()); i++) { ArCursor k = ar_cursor_at(*l, 7); k.where = ArCursor::Check; k.check = i; places.push_back(k); }
                    for (int f = -1; f + 1 < int(places.size()); f++) {
                        const ArCursor& at = places[size_t(f + 1)];
                        std::vector<std::pair<float, float>> strip;
                        ArRise up; up.strip = up.hints = 1; up.panel = f >= 0 ? 1 : 0; up.settings = at.where == ArCursor::Settings ? 1 : 0; up.check = at.where == ArCursor::Check ? 1 : 0;
                        const StripEnd end = ar_strip_end(1280, 720, scale);
                        // (each word's box: over the capitals, under the base line; and the side of the page it is on)
                        std::vector<std::array<float, 4>> words;
                        for (const auto& o : ar_panel_page(*l, at, up, 0, 0, 1280, 720, scale, end, hud_theme_at(0), wide)) {
                            if (o.kind == PageOp::Slab) top = o.y;
                            if (o.kind != PageOp::Text || o.alpha <= 0.003f) continue;
                            const auto e = ends(o);
                            if (!in_picture(o) && inside) std::printf("  \"%s\" x %.1f to %.1f, y %.1f, size %.1f; scale %.1f, place %d\n", o.text.c_str(), e.first, e.second, o.y, o.size, scale, f);
                            inside = inside && in_picture(o);
                            if (f < 0) between = between && e.first >= end.at + (720 - o.y) * end.lean && e.second <= 1280 - end.at - (720 - o.y) * end.lean;
                            if (f < 0 ? o.y < top + 34 * std::min(1.0f, scale) : o.y > 720 - 34 * std::min(1.0f, scale)) strip.push_back(e);
                            if (f >= 0) words.push_back({e.first, o.y - 0.68f * o.size, e.second, o.y});
                        }
                        std::sort(strip.begin(), strip.end());
                        for (size_t i = 1; i < strip.size(); i++) apart = apart && strip[i].first >= strip[i - 1].second - 1;
                        for (size_t i = 0; i < words.size(); i++)
                            for (size_t j = 0; j < i; j++) {
                                const auto& p = words[i]; const auto& q = words[j];
                                if (p[0] + 1 < q[2] && q[0] + 1 < p[2] && p[1] + 0.5f < q[3] && q[1] + 0.5f < p[3] && clear) {
                                    std::printf("  words over each other at x %.1f, y %.1f and x %.1f, y %.1f; scale %.1f, place %d\n", p[0], p[3], q[0], q[3], scale, f);
                                    clear = false;
                                }
                            }
                    }
                }
            check(inside, "The panel's words stay in the picture");
            check(clear, "...and none is over another");
            check(apart, "The strip's words do not run into each other");
            check(between, "...nor over its slanted ends");
            check(ar_panel_page(a, ArCursor(), ArRise(), 0, 0, 1280, 720, 1, ar_strip_end(1280, 720, 1), hud_theme_at(0), wide).empty(), "Down: nothing drawn");
            {   // The panel folding into the strip, and back: no step anywhere, and at its end the strip itself.
                bool even = true, held = true, same = true, one = true;
                for (float scale : {0.5f, 0.8f, 1.0f, 1.3f}) for (float hints : {0.0f, 1.0f}) {
                    const StripEnd end = ar_strip_end(1920, 1080, scale);
                    const auto page = [&](float panel) {
                        ArRise up; up.strip = 1; up.hints = hints; up.panel = panel;
                        return ar_panel_page(a, ar_cursor_at(a, 7), up, 0, 0, 1920, 1080, scale, end, hud_theme_at(0), wide);
                    };
                    float edge = -1, side = 0;
                    for (int i = 1000; i >= 4; i--) {
                        const float panel = i / 1000.0f;
                        const auto ops = page(panel);
                        ArRise up; up.strip = 1; up.hints = hints; up.panel = panel;
                        const int covers = ar_panel_covers(up, 0, 1080, scale);
                        const PageOp& body = ops[ops[0].alpha < 0.5f ? 1 : 0];   // (after the picture's dimming)
                        const bool slab = body.kind == PageOp::Slab;
                        held = held && (covers < 0) == slab && (slab || (body.alpha == 1 && body.x <= 0 && body.w >= 1920 && int(body.y) == covers));
                        if (edge >= 0) even = even && body.y >= edge && body.y - edge < 4 && body.x - side < 12 && body.x >= side - 1;
                        edge = body.y; side = std::max(0.0f, body.x);
                        up.kept = true;      // as one image: the same body, and the image on it wherever its words show
                        const auto kept = ar_panel_page(a, ar_cursor_at(a, 7), up, 0, 0, 1920, 1080, scale, end, hud_theme_at(0), wide);
                        const auto whole = std::count_if(kept.begin(), kept.end(), [&](const PageOp& o) { return o.kind == PageOp::Whole && o.y == body.y; });
                        const PageOp& under = kept[kept[0].alpha < 0.5f ? 1 : 0];
                        const bool title = std::any_of(ops.begin(), ops.end(), [](const PageOp& o) { return o.kind == PageOp::Text && o.size > 46; });
                        one = one && under.kind == body.kind && under.y == body.y && under.x == body.x && (whole == 1) == title && whole <= 1;
                    }
                    const auto last = page(0.004f), strip = page(0);
                    same = same && !strip.empty() && last.size() == strip.size() + 1;
                    for (size_t i = 0; same && i < strip.size(); i++) {
                        const PageOp& p = last[i + 1]; const PageOp& q = strip[i];
                        same = p.kind == q.kind && p.text == q.text && std::fabs(p.x - q.x) < 6 && std::fabs(p.y - q.y) < 6 && std::fabs(p.alpha - q.alpha) < 0.02f;
                    }
                }
                check(even, "The panel closing: its edge and its sides move without a step");
                check(held, "...what is behind it is left out only where it hides it");
                check(same, "...and its last picture is the strip");
                check(one, "...the same moved as one image");
            }
            {   // The pictures: the one of the game shown, large, and small ones in the row; two large ones between two games; a drawing where there is none.
                ArLauncher g = ar_with_mods(9);
                for (size_t i = 0; i < g.cards.size(); i++) if (int(i) != ArLauncher::kNone && i != 5) g.cards[i].cover = "m" + std::to_string(i) + "/cover.jpg";
                const auto shown = [&](int card, float place, bool small) {
                    ArRise up; up.strip = up.panel = 1; up.place = place;
                    std::vector<PageOp> v;
                    for (const auto& o : ar_panel_page(g, ar_cursor_at(g, card), up, 0, 0, 1920, 1080, 1, ar_strip_end(1920, 1080, 1), hud_theme_at(0), wide))
                        if (o.kind == PageOp::Image && o.small == small) v.push_back(o);
                    return v;
                };
                const auto lit = [](const std::vector<PageOp>& v) { std::vector<std::string> n; for (const auto& o : v) if (o.alpha > 0.003f) n.push_back(o.text); return n; };
                using Names = std::vector<std::string>;
                check(lit(shown(2, -1, false)) == Names{"m2/cover.jpg"}, "The game shown has its picture");
                check(shown(2, -1, false).size() == 3, "...and those beside it are made ready");
                check(lit(shown(3, 3.5f, false)) == Names({"m2/cover.jpg", "m3/cover.jpg"}), "Between two games: both");
                check(lit(shown(5, -1, false)).empty() && lit(shown(ArLauncher::kNone, -1, false)).empty(), "A game without one: none");
                const auto row = shown(2, -1, true), last = shown(18, -1, true);
                bool in = !row.empty() && !last.empty() && row[0].text == "m0/cover.jpg" && last.back().text == "m18/cover.jpg";
                for (const auto& o : row) in = in && o.clip0 == 0 && o.clip1 == 1920 && o.x < 1920 && o.x + o.w > 0 && o.w > o.h;
                check(in, "The row: small ones, only those on the screen, to the last mod at its end");
                check(row[2].w > row[1].w * 1.2f && row[2].h > row[1].h * 1.2f, "...the one shown larger");
            }
            {   // A game's page, on its way out of the card and open: nine rows, their words as long as they come.
                ArLauncher g = more;
                for (auto& c : g.cards) c.help = more.cards.back().help;   // (words that are found again beside the rows)
                // A name is 20 letters at the most, a choice 12, a number's word for 0 is 16 (armod/package.cpp);
                // a course's name and what a row lacks are the goggles' own.
                g.options = {
                    ar_row("level", "DIFFICULTY OF A RACE", "UPSIDE DOWN!", 2, 1, 2, 0),
                    ar_row("distance", "GATE DISTANCE FACTOR", "-9999 KM/H", 100, 90, 110, 110),
                    ar_row("courses", "COURSES RECORDED NOW", "THE BIG OAK BY THE RIVER", 0, 0, 0, 1),
                    ar_row("ghost", "GHOST QUAD OF A LAP!", "ON", 1, 0, 1, 0),
                    ar_row("rabbit", "PACE RABBIT IS AHEAD", "NO RABBIT AT ALL", 0, 0, 5, 5),
                    ar_row("wide", "WWWWWWWWWWWWWWWWWWWW", "WWWWWWWWWWWW", 0, 0, 1, 1),
                    ar_row("switch", "A SWITCH OF THE GAME", "OFF", 0, 0, 1, 1),
                    ar_row("number", "NUMBER OF THE CANYON", "KEEP NO. 9999", 9999, 9998, 9999, 0),
                    ar_row("remove", "REMOVE THIS MOD, NOW", "", 0, 0, 0, 1),
                };
                g.options[0].changed = g.options[5].changed = true;
                g.options[2].open = g.options[8].open = true; g.options[2].set = "ar_courses";
                g.cards[17].third = true; g.cards[17].by = "SOMEBODY WITH A NAME THAT DOES NOT END, AND SONS";
                g.options[3].note = "NEEDS A COURSE RECORDED HERE";
                g.options[4].note = "FLY A LAP FIRST"; g.options[4].off = true;
                g.options[5].note = "NEEDS GPS";
                bool twenty = int(g.options.size()) == ArLauncher::kMostOptions;
                for (auto& c : g.cards) c.best = "";   // (its best has that place: the longest pill beside it is looked at above)
                for (auto& o : g.options) {
                    twenty = twenty && o.name.size() == 20;
                    o.help.clear();   // one line of 120 letters, said under the rows
                    while (o.help.size() + 6 < 120) o.help += "helps ";
                    o.help += "helps.";
                }
                check(twenty, "(nine rows, each name as long as a mod may make it)");
                const int rows = int(g.options.size());
                bool page_inside = true, found = true, rows_apart = true, rows_wide = true, under_head = true, over_help = true, help_over_foot = true;
                bool words_in_row = true, words_apart = true, marks_clear = true, game_over = true, foot_apart = true, marked = true;
                std::map<const bool*, std::string> why;   // (the first thing found wrong for each, with its numbers)
                const auto wrong = [&](bool* ok, const std::string& what) { if (*ok) why[ok] = what; *ok = false; };
                const auto num = [](float v) { char b[32]; std::snprintf(b, sizeof(b), "%.1f", v); return std::string(b); };
                for (int chosen : {4, 0, 17}) {   // in the first row; its first card; a mod in the last of four
                    g.chosen = chosen;
                    for (float scale : kScales)
                        for (float page : {0.0f, 0.5f, 1.0f})
                            for (int row = 0; row <= rows; row++) {
                                ArCursor at = ar_cursor_at(g, chosen);
                                at.where = ArCursor::Page; at.row = row;
                                ArRise up; up.strip = up.hints = up.panel = 1; up.page = page;
                                const std::string where = " (game " + std::to_string(chosen) + ", UI scale " + num(scale) + ", page " + num(page) + ", cursor on row " + std::to_string(row) + ")";
                                const auto ops = ar_panel_page(g, at, up, 0, 0, 1280, 720, scale, ar_strip_end(1280, 720, scale), hud_theme_at(0), wide);
                                // (what has faded out altogether is not there: the tiles and the other cards, once the page is open)
                                const auto there = [](const PageOp& o) { return o.alpha > 0.003f; };
                                for (const auto& o : ops)
                                    if (o.kind == PageOp::Text && there(o) && !in_picture(o))
                                        wrong(&page_inside, "\"" + o.text + "\" from x " + num(ends(o).first) + " to " + num(ends(o).second) + ", y " + num(o.y) + ", size " + num(o.size) + where);
                                if (page < 1) continue;
                                // The page open. Its foot: the last band from edge to edge.
                                float foot = 0;
                                for (const auto& o : ops) if (o.kind == PageOp::Fill && o.x == 0 && o.w == 1280) foot = std::max(foot, o.y);
                                // Its head: down to what the game lacks, the lowest outline over the rows. Its rows: the box each name is written on.
                                struct Box { float x0, y0, x1, y1; };
                                Box head{0, 0, 0, 0};
                                std::vector<Box> boxes;
                                for (size_t i = 0; i < ops.size(); i++) {
                                    const auto& o = ops[i];
                                    if (o.kind == PageOp::Frame && there(o) && o.y < 720 - 550 * std::min(1.0f, scale)) head = {0, 0, 1280, std::max(head.y1, o.y + o.h)};
                                    if (o.kind != PageOp::Text || !there(o)) continue;
                                    bool name = o.text == "BACK TO DEFAULTS";
                                    for (const auto& q : g.options) name = name || o.text == q.name;
                                    if (!name) continue;
                                    size_t k = i;
                                    while (k > 0 && !(ops[k].kind == PageOp::Fill && ops[k].w > 20)) k--;
                                    boxes.push_back({ops[k].x, ops[k].y, ops[k].x + ops[k].w, ops[k].y + ops[k].h});
                                }
                                if (int(boxes.size()) != rows + 1 || foot <= 0 || head.x1 <= head.x0) { wrong(&found, std::to_string(boxes.size()) + " rows found" + where); continue; }
                                for (size_t i = 0; i < boxes.size(); i++) {
                                    const Box& b = boxes[i];
                                    if (i && b.y0 < boxes[i - 1].y1) wrong(&rows_apart, "row " + std::to_string(i) + " from y " + num(b.y0) + ", the one over it to " + num(boxes[i - 1].y1) + where);
                                    if (b.x0 < head.x0 || b.x1 > head.x1 || b.x1 - b.x0 < 100 * std::min(1.0f, scale)) wrong(&rows_wide, "row " + std::to_string(i) + " from x " + num(b.x0) + " to " + num(b.x1) + where);
                                }
                                if (boxes.front().y0 < head.y1) wrong(&under_head, "the first row from y " + num(boxes.front().y0) + ", the head to " + num(head.y1) + where);
                                // The help of the row with the cursor, and what the game is: the lines of each (0.8 of a size up, 0.25 down).
                                float help_top = 1e9f, help_foot = 0, game_foot = 0;
                                for (const auto& o : ops) {
                                    if (o.kind != PageOp::Text || !there(o)) continue;
                                    if (o.text.find("helps") != std::string::npos || o.text.find("Every option") != std::string::npos) {
                                        help_top = std::min(help_top, o.y - 0.8f * o.size); help_foot = std::max(help_foot, o.y + 0.25f * o.size);
                                    } else if (o.text.find("gameword") != std::string::npos) {
                                        game_foot = std::max(game_foot, o.y + 0.25f * o.size);
                                    }
                                }
                                if (help_foot <= 0 || game_foot <= 0) { wrong(&found, "no help line, or no line of the game's" + where); continue; }
                                if (boxes.back().y1 > help_top) wrong(&over_help, "BACK TO DEFAULTS to y " + num(boxes.back().y1) + ", the help from " + num(help_top) + where);
                                if (help_foot > foot || boxes.back().y1 > foot) wrong(&help_over_foot, "the help to y " + num(help_foot) + ", the foot from " + num(foot) + where);
                                if (game_foot > boxes.front().y0) wrong(&game_over, "the game's lines to y " + num(game_foot) + ", the first row from " + num(boxes.front().y0) + where);
                                // Each row's words: inside its box, clear of each other and of the marks of Left and Right.
                                for (int i = 0; i < int(boxes.size()); i++) {
                                    const Box& b = boxes[size_t(i)];
                                    std::vector<std::pair<float, float>> words, marks;
                                    for (const auto& o : ops) {
                                        if (o.kind == PageOp::Text && there(o) && o.y > b.y0 && o.y < b.y1 && ends(o).first < b.x1) {
                                            words.push_back(ends(o));
                                            if (o.y - 0.8f * o.size < b.y0 || o.y + 0.25f * o.size > b.y1 || ends(o).first < b.x0 || ends(o).second > b.x1)
                                                wrong(&words_in_row, "\"" + o.text + "\" from x " + num(ends(o).first) + " to " + num(ends(o).second) + ", y " + num(o.y) + ", size " + num(o.size) +
                                                      "; its row x " + num(b.x0) + " to " + num(b.x1) + ", y " + num(b.y0) + " to " + num(b.y1) + where);
                                        }
                                        if (o.kind == PageOp::Line && there(o) && o.y > b.y0 && o.y < b.y1 && o.h > b.y0 && o.h < b.y1 && o.x < b.x1) {
                                            // (as wide as it is drawn: half its width out, across the way it goes)
                                            const float len = std::hypot(o.w - o.x, o.h - o.y), out = len > 0 ? o.size / 2 * std::fabs(o.h - o.y) / len : 0;
                                            marks.push_back({std::min(o.x, o.w) - out, std::max(o.x, o.w) + out});
                                            if (marks.back().first < b.x0 || marks.back().second > b.x1) wrong(&marks_clear, "a mark from x " + num(marks.back().first) + " to " + num(marks.back().second) + " outside its row" + where);
                                        }
                                    }
                                    std::sort(words.begin(), words.end());
                                    for (size_t k = 1; k < words.size(); k++)
                                        if (words[k].first < words[k - 1].second - 1) wrong(&words_apart, "row " + std::to_string(i) + ": a word to x " + num(words[k - 1].second) + ", the next from " + num(words[k].first) + where);
                                    for (const auto& mk : marks)
                                        for (const auto& w : words)
                                            if (mk.second > w.first && mk.first < w.second) wrong(&marks_clear, "row " + std::to_string(i) + ": a mark from x " + num(mk.first) + " to " + num(mk.second) + ", a word from " + num(w.first) + " to " + num(w.second) + where);
                                    // The row with the cursor says what Left and Right would do: none greyed, one that opens, else two.
                                    const bool here = i == row && i < rows && !g.options[size_t(i)].off;
                                    if (int(marks.size()) != (here ? g.options[size_t(i)].open ? 2 : 4 : 0)) wrong(&marked, "row " + std::to_string(i) + ": " + std::to_string(marks.size()) + " strokes of marks" + where);
                                }
                                std::vector<std::pair<float, float>> low;
                                for (const auto& o : ops) if (o.kind == PageOp::Text && there(o) && o.y > foot) low.push_back(ends(o));
                                std::sort(low.begin(), low.end());
                                for (size_t k = 1; k < low.size(); k++)
                                    if (low[k].first < low[k - 1].second - 1) wrong(&foot_apart, "a word of the foot to x " + num(low[k - 1].second) + ", the next from " + num(low[k].first) + where);
                            }
                }
                const auto said = [&](const bool& ok, const char* what) { return std::string(what) + (why.count(&ok) ? ": " + why[&ok] : ""); };
                check(found, said(found, "The page's head, rows, help and foot are all there"));
                check(page_inside, said(page_inside, "A game's page, closed, half open and open: its words stay in the picture"));
                check(rows_apart, said(rows_apart, "No row of the page runs into the next"));
                check(rows_wide, said(rows_wide, "...each as wide as it should be, inside the head's width"));
                check(under_head, said(under_head, "...the first under the head"));
                check(over_help, said(over_help, "...BACK TO DEFAULTS over the help lines"));
                check(help_over_foot, said(help_over_foot, "...and the help over the foot"));
                check(game_over, said(game_over, "What the game is, over the rows"));
                check(words_in_row, said(words_in_row, "A row's words are inside it"));
                check(words_apart, said(words_apart, "...and do not run into each other"));
                check(marks_clear, said(marks_clear, "...nor into the marks of Left and Right"));
                check(marked, said(marked, "Only the row with the cursor has the marks: two, or the one of a row that opens"));
                check(foot_apart, said(foot_apart, "The foot's words, the page's keys among them, do not run into each other"));
                // Drawn before the cursor is put where there is something (a mod taken off, the game stopped): nothing breaks.
                ArCursor stale = ar_cursor_at(g, 17);
                stale.where = ArCursor::Page; stale.row = rows;
                g.cards.resize(ArLauncher::kCards); g.options.resize(1);
                ArRise up; up.strip = up.panel = up.page = 1;
                bool drawn = true;
                for (int chosen : {17, int(ArLauncher::kNone), 4}) {
                    g.chosen = chosen;
                    const auto ops = ar_panel_page(g, stale, up, 0, 0, 1280, 720, 1, ar_strip_end(1280, 720, 1), hud_theme_at(0), wide);
                    drawn = drawn && !ops.empty();
                    for (const auto& o : ops) if (o.kind == PageOp::Text && o.alpha > 0.003f) drawn = drawn && in_picture(o);
                }
                check(drawn, "A cursor on what is no longer there is drawn all the same, in the picture");
            }
            // Its ends: beside the blades at their own slant, at every size and place they can have.
            const StripEnd e = ar_strip_end(1920, 1080, 1);
            const auto tip = canopy::project(1920, 1080, true, 300, 526), foot = canopy::project(1920, 1080, true, 252, 590);
            check(std::abs(e.lean - (tip.x - foot.x) / (foot.y - tip.y)) < 0.001f && std::abs(e.at + (1080 - foot.y) * e.lean - foot.x - 40) < 0.5f,
                  "40 pixels off the blade, along it");
            for (float scale : {0.5f, 1.0f, 1.5f, 2.0f})
                for (int inset : {0, 10, 20}) for (int height : {-20, 0, 20}) {
                    hud_place::Placement pl; pl.inset = inset; pl.height = height;
                    const StripEnd s = ar_strip_end(1920, 1080, scale, hud_place::edges(pl));
                    check(s.lean > 0 && s.lean < 2 && 960 - s.at >= 399.5f && s.at > 0, "The strip keeps a width its words fit in");
                }
        }
#endif
        // HUD > Trick Library's page, as both receivers take its keys.
        {
            Model m; Controller c(m);
            m.backend.trick_library = std::make_shared<const std::vector<TrickLibraryMove>>(3);
            c.open_menu();
            m.library_open = true; m.library_selected = 0;
            c.key(Key::Up);
            check(m.library_open && m.library_selected == 2, "Up from the first trick: the last");
            c.key(Key::Down);
            check(m.library_selected == 0, "Down from the last: the first");
            m.library_since_us = 0;
            c.key(Key::Enter);
            check(m.library_since_us > 0, "OK flies it again");
            c.key(Key::Menu);
            check(!m.library_open && m.menu_open, "M closes the page, not the menu");
            m.library_open = true;
            c.key(Key::Left);
            check(!m.library_open, "Left closes it too");
        }
        // A list wrapped where ", " allows (ui/text_wrap.hpp): one character, one unit.
        {
            auto chars = [](const std::string& t) { return float(t.size()); };
            const auto l = wrap_list("Radio Clock, Auto Hop, IMU, Anti-Flicker", 24, chars);
            check(l == std::vector<std::string>{"Radio Clock, Auto Hop,", "IMU, Anti-Flicker"}, "Wrap: at the commas, each kept");
            check(wrap_list("A, B", 100, chars) == std::vector<std::string>{"A, B"}, "Wrap: a short list on one line");
            check(wrap_list("Longer than the room", 5, chars) == std::vector<std::string>{"Longer than the room"},
                  "Wrap: an item longer than the room on its own line");
        }
        // The FPS counter, as both engines count it (ui/frame_rate.hpp).
        {
            FrameRate r;
            check(!r.frame(1000000, 0) && r.text().empty(), "FPS: the first frame only starts the count");
            bool out = false;
            for (int i = 1; i <= 60; ++i) out = r.frame(1000000 + i * 16667, i == 30 ? 4200 : 1000);
            check(out && r.text() == "60 FPS  MAX 4.2 MS", "FPS: frames a second and the slowest one's work");
            check(!r.frame(2100000, 1000) && r.text() == "60 FPS  MAX 4.2 MS", "FPS: the reading held until the next second");
            r.reset();
            check(r.text().empty() && !r.frame(5000000, 0) && !r.frame(5500000, 0) && r.frame(6000000, 2000) &&
                  r.text() == "2 FPS  MAX 2.0 MS", "FPS: switched off and on, counted afresh");
        }
        // The right panel's rows, as both engines show them (ui/right_panel_text.hpp).
        {
            const std::string dot = " \xE2\x80\xA2 ";
            check(vtx_power_text(0, 20, false).empty() && vtx_power_text(200, 0, false) == "200mW" &&
                  vtx_power_text(501, 0, false) == "500mW (A)" && vtx_power_text(501, 22, false) == "200mW (A)" &&
                  vtx_power_text(200, 0, true) == "25mW" &&
                  vtx_power_text(4001, 35, false) == "4W (A)" && vtx_power_text(4001, 13, false) == "25mW (A)" &&
                  vtx_power_text(2000, 0, false) == "2.5W" && vtx_power_text(1000, 29, false) == "1W", "VTX power: live, else set; standby's level; (A) for AUTO");
            VtxLine l = vtx_line(5800, 4, "200mW", true, 47.6f);
            check(l.head == "VTX 5800@20MHz" + dot + "200mW" + dot && l.temp == "48C", "VTX: channel@width, power, temperature");
            l = vtx_line(5800, -1, "", false, 0);
            check(l.head == "VTX 5800MHz" && l.temp.empty(), "VTX: the channel alone");
            l = vtx_line(0, -1, "", true, 50);
            check(l.head == "VTX " && l.temp == "50C", "VTX: the temperature alone");
            check(vtx_line(0, -1, "", false, 0).head.empty(), "VTX: nothing known, nothing said");
            check(rate_line(11.24f, 44.9f, 23.4f, nullptr, 0, 1080, 59) == "11.2/44.9Mbps" + dot + "23ms" + dot + "1080p60",
                  "rate: video/link, latency, mode at the snapped rate");
            const float slices[] = {23, 27};
            check(rate_line(8, 0, 25, slices, 2, 720, 0) == "8.0Mbps" + dot + "23|27ms" + dot + "720p", "rate: each slice's latency");
            check(rate_line(26, 44.9f, 23, nullptr, 0, 1044, 120) == "26.0/44.9Mbps" + dot + "23ms" + dot + "1080p120",
                  "rate: 1044 lines is 1080p120, as the menu names it");
            for (int fps : {49, 50, 51, 52})
                check(rate_line(26, 0, 23, nullptr, 0, 1080, fps) == "26.0Mbps" + dot + "23ms" + dot + "1080p50",
                      "rate: a 50 fps camera is 1080p50, measured 49 too");
            check(rate_line(26, 0, 23, nullptr, 0, 1080, 48) == "26.0Mbps" + dot + "23ms" + dot + "1080p48", "rate: 48 is 48");
            // The camera's mode, whatever the screen shows of it.
            auto mode = [&](int lines, int fps, int h, int measured, bool arriving) {
                const auto m = shown_mode(lines, fps, h, measured, arriving);
                return rate_line(0, 0, -1, nullptr, 0, m.height, m.fps).substr(std::strlen("--") * 2 + dot.size() * 2);
            };
            check(mode(864, 120, 864, 60, true) == "864p120", "rate: 864p120 on a 60 Hz screen");
            check(mode(1056, 60, 1040, 60, true) == "1056p60", "rate: a 4:3 picture's own height");
            check(mode(1044, 120, 1044, 60, true) == "1080p120", "rate: 1080p120 on a 60 Hz screen");
            check(mode(0, 0, 720, 59, true) == "720p60", "rate: measured where the stream does not say");
            check(mode(864, 120, 864, 60, false) == "864p", "rate: none while no pictures arrive");
            check(mode(864, 120, 0, 0, false) == "--", "rate: no picture yet");
            check(rate_line(0, 0, -1, nullptr, 0, 0, 0) == "--" + dot + "--" + dot + "--", "rate: nothing known");
        }
        // The VRX Pro's wordmark and octagon, floating (ui/idle_float.hpp).
        {
            namespace fl = kestrel_ui::idle_float;
            const fl::Pose start = fl::pose(0);
            check(start.word_h == 0.663f && start.word_x == 0 && start.word_y == 0.08f && start.in == 0,
                  "starts as the boot splash left it: its size and place, no octagon");
            float jump = 0, reach = 0, side = 0, apart = 0;
            fl::Pose was = start;
            for (int i = 1; i < 30 * 600; ++i) {
                const fl::Pose p = fl::pose(i / 30.0f);
                if (i > 90) jump = std::max({jump, std::abs(p.word_x - was.word_x), std::abs(p.word_y - was.word_y), std::abs(p.ring_x - was.ring_x)});
                for (const auto& at : fl::ring(p, fl::kOuter)) {
                    reach = std::max(reach, std::abs(p.ring_y + at.y * p.ring_scale));
                    side = std::max(side, std::abs(p.ring_x + at.x * p.ring_scale));
                }
                apart = std::max(apart, std::abs(p.word_x - p.ring_x));
                was = p;
            }
            check(jump * 540 < 1.0f, "slow: under a pixel a frame at 30 a second");
            check(reach < 0.85f && side < 1.0f, "never off the screen, a 4:3 one's either");
            check(apart > 0.05f, "the two drift apart");
        }
        // The idle screen and the bind words, as every receiver says them (ui/idle_screen.hpp).
        {
            const uint64_t t = 20000000;
            // The idle screen giving way to the picture (ui/video_reveal.hpp).
            VideoReveal r;
            using RS = VideoReveal::State;
            check(r.state() == RS::Background && r.progress(t) == 0, "starts on the idle screen");
            check(r.picture(t, false, 9, 0) == VideoReveal::Edge::None && r.state() == RS::Background, "no clean picture yet: no wait");
            check(r.picture(t + 20000, true, 1, 0) == VideoReveal::Edge::Waiting, "the first clean picture starts the wait");
            check(r.picture(t + 40000, false, 4.9f, 0) == VideoReveal::Edge::None, "below 5 Mbit/s: still waiting");
            check(r.picture(t + 60000, false, 5.1f, 0) == VideoReveal::Edge::Started && r.state() == RS::Transition,
                  "above 5 Mbit/s: the zoom starts");
            r.tick(t + 60000 + 225000, true);
            check(std::abs(r.progress(t + 60000 + 225000) - 0.5f) < 1e-3f, "half way at 225 ms");
            check(VideoReveal::zoom(0) == 1 && VideoReveal::zoom(1) == 9 && VideoReveal::alpha(0) == 1 && VideoReveal::alpha(1) == 0,
                  "zoom 1 to 9, opacity 1 to 0");
            r.tick(t + 60000 + 450000, true);
            check(r.state() == RS::Live && r.progress(t + 600000) == 1, "live after 450 ms");
            check(!r.tick(t + 60000 + 1400000, true) && r.state() == RS::Live, "a picture 1.4 s late: still live");
            check(r.tick(t + 60000 + 1500000, true) && r.state() == RS::Background, "1.5 s without one: the idle screen again");
            check(r.picture(t + 3000000, true, 0.5f, 0) == VideoReveal::Edge::Started, "back from it: the first clean picture zooms in");
            VideoReveal last;
            last.picture(t, true, 9, 0);
            last.tick(t + 500000, false);
            check(!last.tick(t + 9000000, false) && last.state() == RS::Live, "LAST PICTURE: no idle screen on a stall");
            VideoReveal slow;
            slow.picture(t, true, 1, 0);
            bool started = false;
            for (uint64_t at = t + 20000; at < t + 5000000; at += 20000) started |= slow.picture(at, false, 1, 0) == VideoReveal::Edge::Started;
            check(!started, "a slow link waits");
            check(slow.picture(t + 5000000, false, 1, 0) == VideoReveal::Edge::Started && slow.timed_out(), "up to 5 s");
            VideoReveal capped;
            capped.picture(t, true, 1, 0);
            check(VideoReveal::reveal_mbps(4000) == 2.0f && capped.picture(t + 20000, false, 2.1f, 4000) == VideoReveal::Edge::Started,
                  "a 4 Mbit/s cap: 2 below it is enough");
            VideoReveal gap;
            gap.picture(t, true, 1, 0);
            gap.picture(t + 4000000, false, 1, 0);
            check(gap.picture(t + 6000000, false, 1, 0) == VideoReveal::Edge::Waiting, "pictures stopping start the wait over");
            check(gap.picture(t + 6020000, false, 1, 0) == VideoReveal::Edge::None, "at the next picture, a keyframe or not");
            check(gap.picture(t + 6040000, false, 6, 0) == VideoReveal::Edge::Started, "and it ends as the first one would");
            // An air unit on intra refresh sends no keyframe unless asked, and a
            // radio link back in under two seconds asks for none. Made-up times
            // after a tester's flight: 60 fps, 1.4 s of silence and a little
            // decoding, then pictures at 1.5 Mbit/s, not one a keyframe.
            VideoReveal flight;
            uint64_t at = t;
            for (int k = 0; k < 120; k++, at += 16667) { flight.picture(at, k == 0, 8, 0); flight.tick(at, true); }
            check(flight.state() == RS::Live, "in flight, live");
            const uint64_t back = at + 1600000;
            bool idle = false;
            for (; at < back; at += 16667) idle |= flight.tick(at, true);
            check(idle && flight.state() == RS::Background, "the radio silent for 1.6 s: the idle screen");
            check(flight.picture(back, false, 1.5f, 0) == VideoReveal::Edge::Started, "the first picture back brings the picture, no keyframe needed");
            for (at = back; at < back + 500000; at += 16667) { flight.picture(at, false, 1.5f, 0); flight.tick(at, true); }
            check(flight.state() == RS::Live, "and half a second later it is live");
            check(lock_stage(false, 0, false, false) == "SEARCHING" && lock_stage(true, 5800, false, false) == "LINK 5800 MHz" &&
                  lock_stage(true, 0, false, false) == "LINK UP" && lock_stage(true, 5800, true, false) == "HANDSHAKE" &&
                  lock_stage(true, 5800, true, true) == "WAITING FOR KEYFRAME", "the lock screen's stages");
            check(bind_text(gnd::BIND_IDLE, 0, 0).head.empty(), "no pairing window, no words");
            check(bind_text(gnd::BIND_RUNNING, 87, 0).head == "BINDING   87s" &&
                  bind_text(gnd::BIND_RUNNING, 87, 0).sub.find("bind again to cancel") != std::string::npos, "binding, and how to cancel");
            check(bind_text(gnd::BIND_OK, 0, 0x0A1B2C3Du).sub == "0A:1B:2C:3D   saved", "bound: the peer, saved");
            check(bind_text(gnd::BIND_LINKED, 0, 0).head == "ALREADY LINKED" && bind_text(gnd::BIND_FAILED, 0, 0).head == "NO AIR UNIT FOUND",
                  "the pairing window's other results");
            std::tm tm{}; tm.tm_hour = 9; tm.tm_min = 5;
            check(clock_text(tm, true) == "09:05" && clock_text(tm, false) == "9:05 AM", "24H padded, 12H not");
            tm.tm_hour = 0; check(clock_text(tm, false) == "12:05 AM", "midnight is 12");
            tm.tm_hour = 12; check(clock_text(tm, false) == "12:05 PM", "noon is 12");
            check(std::string(idle_ready().lead) + " " + idle_ready().word == "HD Ready", "HD Ready");
            auto word_for = [](int mode) { const auto r = idle_ready(mode); return std::string(r.lead) + " " + r.word + (r.ready ? "" : " ..."); };
            check(word_for(gnd::ANALOG_ENTERING) == "Analog Starting ..." && word_for(gnd::ANALOG_ON) == "Analog Ready" &&
                  word_for(gnd::ANALOG_LEAVING) == "HD Starting ..." && word_for(gnd::ANALOG_OFF) == "HD Ready", "the receiver on the idle screen");
        }
        check(bind_text(gnd::BIND_RUNNING, 87, 0, "BACK to cancel").sub.find("BACK to cancel") != std::string::npos, "cancelled as this receiver has it");
        check(charge_alert(-1) == 0 && charge_alert(21) == 0 && charge_alert(20) == 1 && charge_alert(10) == 2 && charge_alert(0) == 2,
              "a pack's charge: low from 20%, critical from 10%");
        // The low-battery alarm, as every receiver sounds it (ui/battery_alarm.hpp).
        {
            BatteryAlarms alarms;
            BfTelem fc;
            uint64_t t = 50000000;
            check(alarms.update(t, 16800, 4, false, fc) == 0, "a full 4S supply, no FC: quiet");
            int heard = 0;
            for (int i = 0; i <= 35; ++i) heard = std::max(heard, alarms.update(t + i * 100000ULL, 13600, 4, false, fc));
            check(heard == 1, "a low 4S supply held 3 s: the low tone");
            check(alarms.update(t + 4000000, 13600, 4, true, fc) == 0, "Li-ion's 3.4 V a cell is no alarm");
            BatteryAlarms quad;
            fc.have_cell_v = true; fc.cell_v = 3.2f; fc.batt_alert = 2;
            heard = 0;
            for (int i = 0; i <= 35; ++i) {
                fc.stamp_us = t + i * 100000ULL;
                heard = std::max(heard, quad.update(t + i * 100000ULL, 0, 0, false, fc));
            }
            check(heard == 2, "the FC's critical batt_alert held 3 s: the critical tone");
            // ALERTS: each battery's sound on its own.
            BatteryAlarms craft_off, rx_off;
            int craft_heard = 0, rx_heard = 0;
            for (int i = 0; i <= 35; ++i) {
                fc.stamp_us = t + i * 100000ULL;
                craft_heard = std::max(craft_heard, craft_off.update(t + i * 100000ULL, 16800, 4, false, fc, kBeepReceiverBattery));
                rx_heard = std::max(rx_heard, rx_off.update(t + i * 100000ULL, 13600, 4, false, BfTelem{}, kBeepCraftBattery));
            }
            check(craft_heard == 0 && rx_heard == 0, "Craft Battery's sound off: no FC alarm; Receiver Battery's off: no supply alarm");
            fc.stamp_us = t;
            check(quad.update(t + 10000000, 0, 0, false, fc) == 0, "stale FC telemetry: no alarm");
        }
        // The batteries, as both engines show them (ui/hud_battery.hpp).
        {
            check(cell_level(4.2f) > 0.999f && cell_level(3.3f) < 0.001f && cell_level(2.0f) == 0.0f, "CELL: 3.3 to 4.2 V");
            CellSag sag;
            const uint64_t t = 100000000;
            sag.update(t, true, true, 4.0f);
            check(sag.average() == 4.0f && std::fabs(sag.level(3.75f) - 0.5f) < 1e-4f, "SAG: the first reading is the average; 0.25 V under is half");
            sag.update(t + 1000000, true, true, 3.0f);
            check(sag.average() > 3.85f && sag.average() < 3.95f, "SAG: a 10 s average, not a peak");
            sag.update(t + 1000000 + 6000000, true, true, 3.5f);
            check(sag.average() == 3.5f, "SAG: starts again after 5 s without a reading");
            sag.update(t + 8000000, false, true, 3.5f);
            check(sag.average() == 0 && sag.level(3.0f) == 0, "SAG: none once the link is lost");
            check(pack_alert(false, true, 2) == 0 && pack_alert(true, false, 2) == 0 && pack_alert(true, true, 5) == 2,
                  "the pack warning: Craft Battery SCREEN and a fresh reading only");
            check(pack_blink_dim(2, 200000) && !pack_blink_dim(2, 0) && !pack_blink_dim(1, 200000), "critical blinks");
            check(std::string(pack_warning(1, false, 0)) == "LOW BATT" && std::string(pack_warning(2, true, 0)) == "LAND NOW" &&
                  !pack_warning(2, true, 1200000) && std::string(pack_warning(2, true, 5000000, 4000000)) == "LAND NOW" &&
                  !pack_warning(0, false, 0),
                  "LOW BATT / LAND NOW, turn about with the state, the warning first from its start");
            check(pack_warning_since(0, 1, false, 7) == 7 && pack_warning_since(7, 1, false, 9) == 7 &&
                  pack_warning_since(7, 1, true, 9) == 0 && pack_warning_since(7, 0, false, 9) == 0,
                  "the warning's start: kept, and none through ARMED's hold");
            {
                using canopy::vtx_heat_warning;
                const auto said = [](const char* s) { return std::string(s ? s : ""); };
                check(!vtx_heat_warning(true, 89.9f, false, true, 0) && !vtx_heat_warning(false, 95.0f, false, true, 0) &&
                      said(vtx_heat_warning(true, 90.0f, false, true, 0)) == "VTX HOT" &&
                      said(vtx_heat_warning(true, 90.0f, false, true, 1200000)) == "CAM OFF SOON" &&
                      said(vtx_heat_warning(true, 88.0f, true, true, 0)) == "VTX HOT" &&
                      said(vtx_heat_warning(false, 0.0f, true, true, 1200000)) == "CAM OFF",
                      "VTX heat: a warning from 90 C, then why the camera is off");
                check(said(vtx_heat_warning(true, 92.0f, false, false, 0)) == "VTX HOT" &&
                      said(vtx_heat_warning(true, 92.0f, false, false, 1200000)) == "VTX HOT" &&
                      !vtx_heat_warning(true, 89.0f, false, false, 1200000),
                      "VTX heat: stock or armed, VTX HOT alone - no CAM OFF SOON it will not do");
                check(canopy::vtx_heat_since(0, true, 4500000) == 4500000 && canopy::vtx_heat_since(4500000, true, 9000000) == 4500000 &&
                      !canopy::vtx_heat_since(4500000, false, 9000000) && !canopy::vtx_heat_on(false, true, 99.0f, true) &&
                      said(vtx_heat_warning(true, 92.0f, false, true, 5000000, 4500000)) == "VTX HOT" &&
                      said(vtx_heat_warning(true, 92.0f, false, true, 5800000, 4500000)) == "CAM OFF SOON",
                      "VTX heat: turns from its start, VTX HOT first; nothing unlinked");
            }
            check(supply_alert(0, 0, false) == -1 && supply_alert(16800, 0, false) == 0 && supply_alert(13600, 4, false) == 1 &&
                  supply_alert(13600, 4, true) == 0 && supply_alert(9600, 0, false) == 2, "the receiver's supply");
            {
                // Battery Cells on AUTO: the pack's cells are those of its
                // highest voltage, so a 6S falling through 21.5 V is no 5S.
                SupplyCells pack;
                check(pack.update(0.0f) == 0 && pack.update(25.2f) == 6 && pack.update(11.1f) == 3, "no pack settled: each reading's own cells");
                for (int i = 0; i < SupplyCells::kSettle; i++) pack.update(25.0f);
                check(pack.cells() == 6 && pack.update(21.0f) == 6 && canopy::cell_alert(21.0f / pack.update(21.0f)) == 1 &&
                      canopy::cell_alert(19.8f / pack.update(19.8f)) == 2 && pack.update(0.0f) == 6,
                      "a 6S stays a 6S as it sags: low at 3.5 V a cell, critical at 3.3");
                SupplyCells four;
                for (int i = 0; i < SupplyCells::kSettle; i++) four.update(16.6f);
                for (int i = 0; i < SupplyCells::kSettle - 1; i++) four.update(17.8f);
                check(four.update(16.6f) == 4 && four.cells() == 4, "a spike short of the settling time is not a bigger pack");
                for (int i = 0; i < SupplyCells::kSettle; i++) four.update(20.5f);
                check(four.cells() == 5 && four.update(13.4f) == 5, "a higher voltage that holds is: the count only rises");
            }
            check(supply_calibrated_mv(0, 500) == 0 && supply_calibrated_mv(12000, -250) == 11750 &&
                  supply_calibrated_mv(200, -1000) == 0, "Voltage Offset: on a reading, never below 0");
            check(supply_alert(supply_calibrated_mv(14000, 0), 4, false) == 1 &&
                  supply_alert(supply_calibrated_mv(14000, 500), 4, false) == 0 &&
                  supply_alert(supply_calibrated_mv(14000, 0), 4, true) == 0 &&
                  supply_alert(supply_calibrated_mv(12400, 0), 4, true) == 2,
                  "the supply judged by offset, cells and type together");
            Model m; Controller c(m);
            const uint64_t now = monotonic_us();
            m.hud_warnings = true;
            m.backend.vrx.stamp_us = now; m.backend.vrx.connected = true; m.backend.vrx.mcs = 3;
            auto& f = m.backend.flight;
            f.stamp_us = now; f.have_cell_v = true; f.cell_v = 3.4f; f.arm = 0; f.batt_alert = 2;
            c.tick(now);
            auto left = c.hud_data(now).panels[0];
            check(left.content.figures[0].alert == 2 && left.content.tracks[0].alert == 2 && left.content.tracks[0].level >= kWarnedCellLevel,
                  "the canopy's headline and CELL in the crit colour");
            check(left.state == "LAND NOW", "LAND NOW first, then turns with DISARMED");
            m.hud_warnings = false;
            left = c.hud_data(now).panels[0];
            check(left.content.figures[0].alert == 0 && left.state == "DISARMED", "Craft Battery's SCREEN off: no warning");
            m.backend.vrx.local_stamp_us = now; m.backend.vrx.voltage_mv = 13600; m.battery_cells = 4;
            check(c.hud_data(now).panels[0].content.rows[1].parts.back().alert == 1, "a low supply in amber");
            m.supply_warning = false;
            check(c.hud_data(now).panels[0].content.rows[1].parts.back().alert == 0, "Receiver Battery's SCREEN off: the supply uncoloured");
        }
        {
            // The gallery's strip (ui/gallery_strip), as the VRX Pro's: the
            // recordings oldest to newest, the live tile, STATS.
            // Each key goes straight to its view: no motion on these receivers.
            Model m; Controller c(m);
            std::vector<std::string> asked;
            c.apply_receiver = [&](const std::string& id, int) { asked.push_back(id); return std::string(); };
            m.backend.recordings = {{"c.mp4", 3}, {"b.mp4", 2}, {"a.mp4", 1}};   // newest first, as the card lists them
            c.set_scene(SceneMode::GalleryBrowse);
            const auto at_rest = [&] { const auto p = m.gallery_place(); return p.k == 1 && p.scroll == float(m.gallery_selected) && p.gap == 0; };
            check(m.gallery_selected == 3 && m.gallery_tile == Model::GalleryTile::Live && at_rest(),
                  "the strip opens on the live tile, already in place");
            c.key(Key::Left);
            check(m.gallery_selected == 2 && m.gallery_selected_name == "c.mp4" && at_rest(), "left of the live tile: the newest recording, at once");
            for (int i = 0; i < 5; ++i) c.key(Key::Left);
            check(m.gallery_selected == 0 && m.gallery_selected_name == "a.mp4", "the oldest at the left end");
            for (int i = 0; i < 9; ++i) c.key(Key::Right);
            check(m.gallery_selected == 4 && m.gallery_tile == Model::GalleryTile::Stats, "STATS at the right end");
            c.key(Key::Down);
            check(asked.empty() && m.gallery_delete_name.empty(), "STATS: nothing to delete");
            c.key(Key::Enter);
            check(m.stats_open && m.scene == SceneMode::GalleryBrowse && m.stats_window == 2, "OK on STATS opens the stats page, 10 s");
            c.key(Key::Up); c.key(Key::Right);
            check(m.stats_open && m.stats_window == 1 && m.gallery_selected == 4, "the page has the keys: up closer in, the strip stays");
            c.key(Key::Back);
            check(!m.stats_open && m.scene == SceneMode::GalleryBrowse && m.gallery_tile == Model::GalleryTile::Stats,
                  "Back: the strip again, on STATS");
            c.key(Key::Left); c.key(Key::Down);
            check(m.gallery_delete_name.empty(), "the live tile has nothing to delete");
            c.key(Key::Left); c.key(Key::Down);
            check(m.gallery_delete_name == "c.mp4" && !m.gallery_delete_chosen, "Down on a recording asks to delete it, CANCEL lit");
            c.key(Key::Back);
            check(m.gallery_delete_name.empty() && m.scene == SceneMode::GalleryBrowse, "Back closes it, the strip stays");
            c.key(Key::Enter);
            check(m.scene == SceneMode::GalleryPlayback && asked.back() == "play:c.mp4", "OK plays it");
            c.key(Key::Back);
            check(m.scene == SceneMode::GalleryBrowse && m.gallery_selected == 2 && at_rest(),
                  "Back from playback: the strip, on the same recording");
            // A recording saved meanwhile: it goes in left of the live tile; the selection stays.
            m.backend.recordings.insert(m.backend.recordings.begin(), {"d.mp4", 4});
            c.gallery_listed();
            check(m.gallery_selected == 2 && m.gallery_selected_name == "c.mp4" && at_rest(),
                  "a new recording leaves the selection where it was");
            c.key(Key::Right); c.key(Key::Right);
            check(m.gallery_tile == Model::GalleryTile::Live && m.gallery_selected == 4, "the live tile moved right");
            m.backend.recordings.insert(m.backend.recordings.begin(), {"e.mp4", 5});
            c.gallery_listed();
            check(m.gallery_selected == 5 && at_rest(), "on the live tile it stays on it");
            // Deleted (here or elsewhere): the next newer one takes its place.
            for (int i = 0; i < 4; ++i) c.key(Key::Left);
            check(m.gallery_selected_name == "b.mp4", "b selected");
            m.backend.recordings.erase(m.backend.recordings.begin() + 3);
            c.gallery_listed();
            check(m.gallery_selected == 1 && m.gallery_selected_name == "c.mp4" && at_rest(),
                  "a deleted recording's place goes to the next newer, at once");
            c.key(Key::Back);
            check(m.scene == SceneMode::Live && m.hud_visible(), "Back: the live picture and its HUD, at once");
            c.set_scene(SceneMode::GalleryBrowse); c.key(Key::Enter);
            check(m.scene == SceneMode::Live, "OK on the live tile closes too");
            // An empty card: the live and STATS tiles only.
            m.backend.recordings.clear(); c.set_scene(SceneMode::GalleryBrowse);
            check(m.gallery_selected == 0 && m.gallery_tiles() == 2, "no recordings: live and STATS");
            c.key(Key::Left); c.key(Key::Record);
            check(m.gallery_selected == 0 && m.gallery_delete_name.empty(), "nothing left of it, nothing to delete");
            // The shared geometry: the selected tile in the middle, the live
            // one filling the screen at k = 0, its neighbours 66% apart.
            const gallery::Rect full{960, 540, 1920, 1080};
            gallery::Place p; p.scroll = 3; p.sel = 3; p.k = 1;
            const auto mid = gallery::tile_rect(p, 3, true, 1920, 1080, full);
            const auto left = gallery::tile_rect(p, 2, false, 1920, 1080, full);
            check(std::fabs(mid.x - 960) < 0.01f && std::fabs(mid.w - 1152) < 0.01f && std::fabs(mid.y - 453.6f) < 0.01f &&
                  std::fabs(left.x - (960 - 1267.2f)) < 0.01f, "tiles 60% wide, 66% apart, centred at 42%");
            p.k = 0;
            const auto whole = gallery::tile_rect(p, 3, true, 1920, 1080, full);
            check(whole.w == 1920 && whole.h == 1080 && whole.x == 960, "the live tile is the whole picture at k = 0");
            check(gallery::stamp_label("fpvOS_20261003_164012.mp4") == "2026-10-03  16:40:12" &&
                  gallery::stamp_label("clip.mp4").empty() && gallery::duration_label(67) == "1:07" &&
                  gallery::duration_label(3723) == "1:02:03" && gallery::size_label(43u << 20) == "43 MB", "the tiles' words");
        }
        // AIR UNIT > SERIAL's rates, as the VRX Pro measures them: twice a
        // second, only with the tab open, over the time since the last.
        {
            SerialTelemetry s; SerialRate r;
            s.frames = 10; s.bytes = 100;
            r.update(s, 1000000, false);
            check(r.at_us == 0, "no measuring with the SERIAL tab shut");
            r.update(s, 1000000, true);
            check(r.at_us == 1000000 && s.frame_rate == 0, "the first measurement only starts the count");
            s.frames = 20; s.bytes = 200;
            r.update(s, 1400000, true);
            check(s.frame_rate == 0 && r.frames == 10, "not again within half a second");
            r.update(s, 1500000, true);
            check(std::fabs(s.frame_rate - 20) < 0.01f && std::fabs(s.byte_rate - 200) < 0.01f, "10 frames in 0.5 s: 20/s");
            s.frames = 24; s.bytes = 240;
            r.update(s, 3000000, false);
            r.update(s, 3500000, true);
            check(std::fabs(s.frame_rate - 2) < 0.01f, "a shut tab's gap counted in the next: 4 frames in 2 s");
        }
        // VIDEO > Image: the camera's settings over the picture.
        {
            Model m; Controller c(m);
            std::vector<std::pair<std::string, int>> sent;
            auto& b = m.backend;
            // The camera takes what it is sent, and says so.
            c.apply_receiver = [&](const std::string& id, int v) { sent.push_back({id, v}); b.controls[id].value = v; return std::string(); };
            auto control = [&](const char* id, int value, std::vector<ReceiverChoice> choices) {
                auto& k = b.controls[id];
                k.known = k.enabled = true; k.value = value; k.choices = std::move(choices);
            };
            auto link = [&](uint64_t t, bool up) { b.vrx.connected = up; b.vrx.mcs = up ? 5 : -1; b.vrx.stamp_us = t; };
            auto lose = [&] { for (auto& k : b.controls) k.second.enabled = k.second.known = false; };
            auto back = [&] { for (auto& k : b.controls) k.second.enabled = k.second.known = true; };
            uint64_t t = 100000000;
            auto at = [&](uint64_t ms) { t += ms * 1000; link(t, true); c.tick(t); };
            b.air_info["model"] = "Lite+"; b.air_info["sn"] = "1";
            control("EV", 0, {{-3, "-0.3 EV"}, {0, "0 EV"}, {3, "+0.3 EV"}, {7, "+0.7 EV"}});
            control("Saturation", 0, {{0, "Auto"}, {1, "1"}, {2, "2"}, {3, "3"}, {4, "4"}});
            control("White Balance", 0, {{0, "Auto"}, {4000, "4000K"}, {-1, "Lock"}});
            at(0);
            c.open_menu(); m.side = 1; m.tab = 0; m.stage = MenuStage::Browse;
            check(m.focus_row("image", t) && m.rows(t)[m.selected].action, "Image is a row that opens");
            const int row = m.selected;
            c.key(Key::Enter);
            check(m.image.showing() && !m.menu_open && !m.hud_visible(), "Image: the menu and the HUD away");
            ImageBar bar = m.image_prompt(t).image;
            check(bar.on && bar.items.size() == 3 && bar.items[0].first == "Brightness" && bar.items[0].second == "0" &&
                  bar.options == std::vector<std::string>{"-0.3", "0", "+0.3", "+0.7"} && bar.option == 1 && bar.was == 1 && !bar.can_compare,
                  "every option of the one picked, only what the air unit has");
            c.key(Key::Right);
            check(sent.size() == 1 && sent[0] == std::make_pair(std::string("EV"), 3), "a press: on the camera at once");
            at(50); c.key(Key::Right); at(50); c.key(Key::Right);
            check(sent.size() == 1, "quick presses wait for the key to rest");
            at(250);
            check(sent.size() == 2 && sent[1].second == 7, "then the last one alone, held at the end");
            // Before and after.
            at(1000); c.key(Key::Enter); bar = m.image_prompt(t).image;
            check(sent.size() == 3 && sent[2].second == 0 && bar.before && bar.items[0].second == "0", "Enter: as it was");
            at(1000); c.key(Key::Enter);
            check(sent.size() == 4 && sent[3].second == 7 && !m.image.before(), "Enter again: as picked");
            // Lock is not put back, so not compared.
            c.key(Key::Down); at(1000); c.key(Key::Left); at(1000);
            check(m.image.bar(true).items[1].second == "Auto", "held at the first");
            c.key(Key::Right); at(1000); c.key(Key::Right); at(1000);
            check(sent.back() == std::make_pair(std::string("White Balance"), -1), "Lock sent");
            size_t n = sent.size();
            c.key(Key::Enter); at(1000);
            check(sent.size() == n + 1 && sent.back().first == "EV", "the comparison leaves Lock as it is");
            // Back while the old picture shows keeps what was picked.
            c.key(Key::Back);
            check(sent.back() == std::make_pair(std::string("EV"), 7) && m.menu_open && m.stage == MenuStage::Browse && m.selected == row,
                  "Back: what was picked is on, the menu on Image");
            c.key(Key::Enter);
            check(m.image.showing() && m.image.bar(true).at == 1, "opened again on the setting it was left on");
            // The air unit refuses one: what it runs shows.
            c.apply_receiver = [&](const std::string& id, int v) { sent.push_back({id, v}); return std::string(); };
            c.key(Key::Down); at(1000); c.key(Key::Right); at(3000);
            check(m.image.bar(true).items[2].second == "1", "asked for, waited for");
            at(4000);
            check(m.image.bar(true).items[2].second == "Auto", "not taken: the value it runs");
            c.apply_receiver = [&](const std::string& id, int v) { sent.push_back({id, v}); b.controls[id].value = v; return std::string(); };
            // The link gone while the old picture shows: what was picked goes on once it is back.
            c.key(Key::Right); at(1000); c.key(Key::Enter); at(1000);
            check(b.controls["Saturation"].value == 0 && m.image.before(), "showing it as it was");
            lose(); n = sent.size();
            auto dark = [&](uint64_t ms) { t += ms * 1000; link(t, false); c.tick(t); };
            dark(500);
            check(m.image.showing() && !m.image_prompt(t).image.warn.empty(), "a moment without link: said, still open");
            dark(2500);
            check(!m.image.showing() && !m.menu_open && sent.size() == n, "gone: closed, nothing sent");
            back(); at(1000);
            check(sent.size() == n + 1 && sent.back() == std::make_pair(std::string("Saturation"), 1), "back: what was picked");
            at(1000);
            check(sent.size() == n + 1, "once");
            // Not on another air unit.
            c.open_image(); c.key(Key::Right); at(1000); c.key(Key::Enter); at(1000); lose(); dark(3000); n = sent.size();
            b.air_info["sn"] = "2"; back(); at(1000);
            check(sent.size() == n, "another air unit: not sent");
            // Armed: away, on what was picked.
            b.flight.stamp_us = t; b.flight.arm = 0; at(10);
            c.open_image(); c.key(Key::Left); at(1000); c.key(Key::Enter); at(500);
            const int picked = sent[sent.size() - 2].second;
            b.flight.stamp_us = t; b.flight.arm = 1; at(10);
            check(!m.image.showing() && !m.menu_open && sent.back().second == picked, "armed: closed on what was picked");
            m.tab = 0; m.side = 1; lose();
            check(!find(m.rows(t), "image")->action && find(m.rows(t), "image")->disabled, "nothing to change: Image does not open");
        }
        std::puts("PASS: rows applied on OK or as they are stepped, and a receiver's own controls");
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
}
