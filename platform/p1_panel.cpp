#include "platform/native_panel.hpp"
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <fcntl.h>
#include <linux/input.h>
#include <mutex>
#include <optional>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <thread>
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
// The goggles' beeper, as the stock firmware drives it (arlink_fpv
// boardCommBuzzerInit(8, 260000, ...)): the SoC's second PWM controller,
// channel 0, a 260 us period (~3.85 kHz). The device tree must enable
// pwm@1002000; without it there is no beeper and beep() does nothing.
constexpr const char *beeper_controller = "1002000.pwm";
constexpr unsigned beeper_channel = 0, beeper_period_ns = 260000, critical_period_ns = 227272;
// Recorded from the stock firmware: no second harmonic, so a 50% duty cycle.
constexpr unsigned default_duty_percent = 50;

// 0, or the errno of the failed open/write.
int write_error(const std::string &path, unsigned value) {
    const int fd = open(path.c_str(), O_WRONLY | O_CLOEXEC);
    if (fd < 0) return errno;
    const auto text = std::to_string(value);
    const ssize_t n = write(fd, text.data(), text.size());
    const int err = n == ssize_t(text.size()) ? 0 : n < 0 ? errno : EIO;
    close(fd);
    return err;
}
bool write_value(const std::string &path, unsigned value) { return write_error(path, value) == 0; }

// Loudness is the duty cycle: KESTREL_BEEP_DUTY in percent (1..50), 0 mutes.
unsigned duty_percent() {
    const char *text = getenv("KESTREL_BEEP_DUTY");
    if (!text || !*text) return default_duty_percent;
    char *end = nullptr;
    const long value = strtol(text, &end, 10);
    if (*end || value < 0) return default_duty_percent;
    return value > 50 ? 50 : unsigned(value);
}

class Beeper {
  public:
    // Tones the stock firmware plays, as recorded from it: a key click 1x100 ms,
    // binding 100 ms every 530 ms until it ends (at most 120), a bind success
    // 1x1500 ms, and the 1x1500 ms beep at power on. Failure has no stock
    // counterpart. At power on these play the "Let's Go" claps instead;
    // KESTREL_BEEP_STARTUP=stock restores the single stock beep.
    enum class Tone { Click, Binding, Success, Failure, Startup, LowBattery, CriticalBattery };
    Beeper() {
        const char *startup = getenv("KESTREL_BEEP_STARTUP");
        startup_stock_ = startup && std::string(startup) == "stock";
        const char *battery = getenv("KESTREL_BEEP_BATTERY");
        battery_enabled_ = !(battery && std::string(battery) == "0");
        const unsigned duty = duty_percent();
        ready_ = duty && start(duty);
        printf("panel: P1 beeper=%s duty=%u%%\n", ready_ ? "ready" : "unavailable", duty);
        if (ready_) thread_ = std::thread([this] { play(); });
    }
    ~Beeper() {
        { std::lock_guard<std::mutex> lock(mutex_); stop_ = true; }
        wake_.notify_all();
        if (thread_.joinable()) thread_.join();
        if (owned_) {
            off();
            write_value(chip_ + "/unexport", beeper_channel);
        }
    }
    void play(Tone tone) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!ready_ || stop_) return;
        const bool is_battery = tone == Tone::LowBattery || tone == Tone::CriticalBattery;
        if (is_battery) {
            if (!battery_enabled_) return;
            const auto active = [](std::optional<Tone> t) {
                return t && (*t == Tone::Binding || *t == Tone::Success);
            };
            if (active(tone_) || active(playing_)) return;
        }
        // Notifications preempt clicks; a click during a notification is dropped.
        if (tone == Tone::Click) {
            if (tone_ || (playing_ && *playing_ != Tone::Click)) return;
        }
        tone_ = tone;
        wake_.notify_all();
    }
    // Ends the binding pattern, as the stock firmware does when binding ends;
    // a success beep already sounding plays out.
    void quiet() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (tone_ == Tone::Binding) tone_.reset();
        if (playing_ == Tone::Binding) cancel_ = true;
        wake_.notify_all();
    }
  private:
    std::string chip_, channel_;
    bool owned_ = false, ready_ = false, stop_ = false, cancel_ = false, startup_stock_ = false, battery_enabled_ = true;
    unsigned duty_percent_ = default_duty_percent, current_period_ns_ = 0;
    std::optional<Tone> tone_, playing_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::thread thread_;

    bool off() { return write_value(channel_ + "/enable", 0); }
    bool set_period(unsigned period_ns) {
        if (current_period_ns_ == period_ns) return true;
        const bool ok = off() && write_value(channel_ + "/duty_cycle", 0) &&
                        write_value(channel_ + "/period", period_ns) &&
                        write_value(channel_ + "/duty_cycle", period_ns * duty_percent_ / 100);
        if (ok) current_period_ns_ = period_ns;
        return ok;
    }
    bool start(unsigned duty) {
        duty_percent_ = duty;
        std::error_code ec;
        for (const auto &entry : std::filesystem::directory_iterator("/sys/class/pwm", ec)) {
            auto device = std::filesystem::canonical(entry.path() / "device", ec);
            if (ec || device.filename() != beeper_controller) continue;
            chip_ = entry.path();
            channel_ = chip_ + "/pwm" + std::to_string(beeper_channel);
            // The keypad's flock makes this the only kestrel-gnd, so an
            // export found in place is a dead run's: take it back.
            const int err = write_error(chip_ + "/export", beeper_channel);
            if (err == EBUSY && std::filesystem::is_directory(channel_, ec))
                fprintf(stderr, "panel: reclaiming the beeper PWM an earlier run left exported\n");
            else if (err)
                return false;
            owned_ = true;
            return set_period(beeper_period_ns);
        }
        return false;
    }
    struct Step { int on_ms, off_ms; };
    using Pattern = std::vector<Step>;
    static Pattern repeat(int count, int on_ms, int off_ms) {
        Pattern p(count, Step{on_ms, off_ms});
        p.back().off_ms = 0;
        return p;
    }
    // The "Let's Go" opening claps (The Routers, 1962) at 141 bpm, as timed
    // from the record: q q e e q | e e e (e rest) e q.
    static Pattern lets_go() {
        constexpr int q = 425, e = 212, clap = 70;
        Pattern p;
        for (int gap : {q, q, e, e, q, e, e, e, q, e}) p.push_back({clap, gap - clap});
        p.push_back({clap, 0});
        return p;
    }
    Pattern pattern(Tone tone) const {
        switch (tone) {
        case Tone::Click: return repeat(1, 100, 0);
        case Tone::Binding: return repeat(120, 100, 430);
        case Tone::Success: return repeat(1, 1500, 0);
        case Tone::Failure: return repeat(3, 200, 100);
        case Tone::Startup: return startup_stock_ ? repeat(1, 1500, 0) : lets_go();
        case Tone::LowBattery: return repeat(1, 200, 0);
        case Tone::CriticalBattery: return repeat(3, 200, 100);
        }
        return repeat(1, 100, 0);
    }
    void play() {
        std::unique_lock<std::mutex> lock(mutex_);
        const auto preempted = [this] { return stop_ || cancel_ || (tone_ && *tone_ != Tone::Click); };
        while (!stop_) {
            wake_.wait(lock, [this] { return stop_ || tone_.has_value(); });
            if (stop_) break;
            playing_ = tone_;
            cancel_ = false;
            const unsigned period_ns = (*playing_ == Tone::CriticalBattery) ? critical_period_ns : beeper_period_ns;
            const auto p = pattern(*tone_);
            tone_.reset();
            if (!set_period(period_ns)) { fail(); return; }
            for (const auto &step : p) {
                if (stop_) break;
                if (!write_value(channel_ + "/enable", 1)) { fail(); return; }
                const bool interrupted = wake_.wait_for(lock, std::chrono::milliseconds(step.on_ms), preempted);
                if (!off()) { fail(); return; }
                if (interrupted) break;
                if (step.off_ms > 0 && wake_.wait_for(lock, std::chrono::milliseconds(step.off_ms), preempted)) break;
            }
            playing_.reset();
        }
        off();
    }
    void fail() {
        fprintf(stderr, "panel: beeper PWM write failed; beeper off\n");
        off();
        ready_ = false;
        tone_.reset();
        playing_.reset();
    }
};

class P1Panel final : public NativePanel {
    int fd_ = -1;
    PanelDebouncer debounce_;
    std::string path_;
    std::unique_ptr<Beeper> beeper_;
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
            break;
        }
        printf("panel: P1 evdev=%s\n", fd_ >= 0 ? path_.c_str() : "unavailable");
        // Only the run that owns the keypad drives the beeper: a second
        // instance stays quiet. The stock goggles beep once as they come up;
        // so do these.
        if (fd_ >= 0) {
            beeper_ = std::make_unique<Beeper>();
            beeper_->play(Beeper::Tone::Startup);
        }
    }
    ~P1Panel() override { if (fd_ >= 0) close(fd_); }
    std::vector<PanelEvent> take() override {
        if (fd_ < 0) return {};
        // Drain events, then query the current bitmap. This also recovers from
        // SYN_DROPPED and prevents queued repeats firing after a UI stall.
        input_event event{};
        while (read(fd_, &event, sizeof(event)) == sizeof(event)) {}
        unsigned char keys[(KEY_MAX + 8) / 8]{};
        const bool valid = ioctl(fd_, EVIOCGKEY(sizeof(keys)), keys) >= 0;
        PanelKey key = PanelKey::None;
        for (unsigned code = 0; code <= KEY_MAX; ++code) {
            if (!(keys[code / 8] & (1u << (code % 8)))) continue;
            const auto next = mapped(code);
            if (next == PanelKey::None) continue;
            if (key != PanelKey::None) { debounce_.reset(); return {}; }
            key = next;
        }
        const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        if (auto e = debounce_.sample(key, valid, now)) return {*e};
        return {};
    }
    void beep(PanelTone tone) override {
        if (!beeper_) return;
        switch (tone) {
        case PanelTone::Click: beeper_->play(Beeper::Tone::Click); break;
        // Notice is only played as binding starts: give it the stock binding
        // pattern, which quiet() ends.
        case PanelTone::Notice: beeper_->play(Beeper::Tone::Binding); break;
        case PanelTone::Success: beeper_->play(Beeper::Tone::Success); break;
        case PanelTone::Failure: beeper_->play(Beeper::Tone::Failure); break;
        case PanelTone::Warning: beeper_->play(Beeper::Tone::LowBattery); break;
        case PanelTone::Critical: beeper_->play(Beeper::Tone::CriticalBattery); break;
        }
    }
    void quiet() override { if (beeper_) beeper_->quiet(); }
    std::string sources() const override { return fd_ >= 0 ? ", P1 keypad" : ""; }
};
}
std::unique_ptr<NativePanel> make_native_panel() { return std::make_unique<P1Panel>(); }
} // namespace platform
