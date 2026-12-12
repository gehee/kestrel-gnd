#include "platform/native_panel.hpp"
#include "platform/panel_beeper.hpp"
#include "bsp/bsp.hpp"
#include <cerrno>
#include <chrono>
#include <ctime>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <vector>

namespace platform {
namespace {
PanelKey mapped(unsigned code) {
    switch (code) {
    case KEY_UP: return PanelKey::Up;
    case KEY_DOWN: return PanelKey::Down;
    case KEY_LEFT: return PanelKey::Left;
    case KEY_RIGHT: return PanelKey::Right;
    case KEY_ENTER: return PanelKey::Ok;
    case KEY_BACK: return PanelKey::Back;
    case KEY_RECORD: return PanelKey::Rec;
    case KEY_CONNECT: return PanelKey::Link;
    default: return PanelKey::None;
    }
}
class P1Panel final : public NativePanel {
    int fd_ = -1;
    bool timed_ = false;  // the events carry CLOCK_MONOTONIC times (steady_clock's)
    PanelReplay replay_;
    std::string path_;
    std::unique_ptr<BoxBeeper> beeper_;
  public:
    P1Panel() {
        std::error_code ec;
        for (const auto& entry : std::filesystem::directory_iterator("/sys/class/input", ec)) {
            const auto name = entry.path().filename().string();
            if (name.rfind("event", 0) != 0) continue;
            std::ifstream file(entry.path() / "device/name");
            std::string device; std::getline(file, device);
            if (device != "p1-goggle-keys") continue;
            path_ = "/dev/input/" + name;
            fd_ = open(path_.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
            if (fd_ >= 0 && flock(fd_, LOCK_EX | LOCK_NB) != 0) {
                close(fd_); fd_ = -1;
            }
            int clock = CLOCK_MONOTONIC;
            timed_ = fd_ >= 0 && ioctl(fd_, EVIOCSCLOCKID, &clock) == 0;
            break;
        }
        printf("panel: P1 evdev=%s\n", fd_ >= 0 ? path_.c_str() : "unavailable");
        // Only the run that owns the keypad drives the beeper: a second
        // instance stays quiet. The stock goggles beep once as they come up;
        // so do these - once per process: a session recreated in place (a new
        // Picture Size, a screen mode trial) builds a new panel but is no new
        // start, so it plays nothing.
        if (fd_ >= 0) {
            beeper_ = std::make_unique<BoxBeeper>(bsp::board().beeper);
            static bool started = false;
            if (!started) beeper_->play(BoxBeeper::Tone::Startup);
            started = true;
        }
    }
    ~P1Panel() override { if (fd_ >= 0) close(fd_); }
    std::vector<PanelEvent> take() override {
        if (fd_ < 0) return {};
        // Drain the events, keeping the key changes and their times, then
        // query the current bitmap: the truth for now, which also recovers
        // from SYN_DROPPED. The changes are played back over a long main loop
        // iteration (platform/panel_logic.hpp, PanelReplay); the driver's own
        // repeats are never used.
        std::vector<PanelReplay::Change> changes;
        bool dropped = false;
        input_event event{};
        while (read(fd_, &event, sizeof(event)) == sizeof(event)) {
            if (event.type == EV_SYN && event.code == SYN_DROPPED) dropped = true;
            if (event.type != EV_KEY || event.value > 1) continue;
            const auto key = mapped(event.code);
            if (key == PanelKey::None) continue;
            changes.push_back({uint64_t(event.input_event_sec) * 1000 + uint64_t(event.input_event_usec) / 1000,
                               key, event.value == 1});
        }
        unsigned char keys[(KEY_MAX + 8) / 8]{};
        const bool valid = ioctl(fd_, EVIOCGKEY(sizeof(keys)), keys) >= 0;
        unsigned held = 0;
        for (unsigned code = 0; code <= KEY_MAX; ++code)
            if (keys[code / 8] & (1u << (code % 8)))
                if (const auto key = mapped(code); key != PanelKey::None) held |= PanelReplay::bit(key);
        const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        return replay_.take(changes, timed_ && !dropped, held, valid, uint64_t(now));
    }
    void beep(PanelTone tone) override { if (beeper_) beeper_->play(beeper_tone(tone)); }
    void follow_bind(int state) override { if (beeper_) beeper_->follow_bind(state); }
    bool has_buzzer() const override { return beeper_ && beeper_->available(); }
    std::string sources() const override { return fd_ >= 0 ? ", P1 keypad" : ""; }
};
}
std::unique_ptr<NativePanel> make_native_panel() { return std::make_unique<P1Panel>(); }
} // namespace platform
