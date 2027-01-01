// Host test of the games' sound (sound/): what goes to the screen, sample by sample, on a made-up device with a clock of
// its own. Its voices are counted, nothing clicks or clips, an alarm is heard over it, the microphone's stream goes
// through untouched, and without a device that takes sound all of it is quiet and nothing waits.
#include <sched.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <vector>

#include "sound/game_sound.hpp"
#include "sound/live_sound.hpp"
#include "sound/output.hpp"

using namespace sound;
using base::SoundCmd;
using base::SoundList;

static int fails = 0;
#define CHECK(x) do { if (!(x)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)

namespace {

constexpr int R = 48000;

// A sound device: plays what it was given at 48 kHz as its clock goes on, and keeps all of it.
struct Fake : PcmSink {
    bool there = true, on = false;
    long queue = 0;
    int opened = 0, dry = 0;
    std::vector<int16_t> all;
    bool open() override { opened++; on = there; queue = 0; return on; }
    void close() override { on = false; }
    bool is_open() const override { return on; }
    long delay() override { return queue <= 0 ? -1 : queue; }
    bool restart() override { return on; }
    long write(const int16_t* f, size_t n) override { all.insert(all.end(), f, f + 2 * n); queue += long(n); return long(n); }
    long buffer_frames() const override { return 4096; }
    void pass(int ms) { if (on && (queue -= ms * R / 1000) <= 0) { queue = 0; dry++; } }
};

Pcm tone(double hz, double level, double secs, bool loop = false) {
    Pcm p;
    p.loop = loop;
    const size_t n = size_t(secs * R);
    p.lr.resize(2 * n);
    for (size_t i = 0; i < n; i++) {
        const double end = loop ? 1 : std::min(1.0, double(n - i) / 480);
        p.lr[2 * i] = p.lr[2 * i + 1] = int16_t(32767 * level * end * std::sin(2 * M_PI * hz * double(i) / R));
    }
    return p;
}

std::shared_ptr<SoundBank> bank() {
    auto b = std::make_shared<SoundBank>();
    b->sounds["a"] = tone(400, 0.5, 0.5);
    b->sounds["loud"] = tone(250, 0.95, 0.5);
    b->sounds["round"] = tone(200, 0.5, 0.05, true);      // (ten whole waves: no seam)
    for (int i = 0; i < 12; i++) b->sounds["n" + std::to_string(i)] = tone(300 + 20 * i, 0.3, 1);
    return b;
}

struct Rig {
    Fake dev;
    Output out{ dev };
    uint64_t now = 1000000;
    bool alive = true;
    explicit Rig(float volume = 1, std::shared_ptr<const SoundBank> backup = nullptr) {
        out.volume(volume);
        out.bank(bank(), std::move(backup));
        out.still_there(now);
        run(100);
        dev.all.clear();
    }
    void run(int ms, const std::function<void(int)>& each = nullptr) {
        for (int i = 0; i < ms; i += 2) {
            if (alive) out.still_there(now);
            if (each) each(i);
            out.tick(now);
            out.free_old();
            now += 2000;
            dev.pass(2);
        }
    }
    void post(const SoundCmd& c) { SoundList l; l.add(c); out.post(l, now); }
    void play(const char* n, uint32_t id = 0, bool loop = false, float vol = 1, float pan = 0, float pitch = 0) {
        SoundCmd c;
        c.call(n); c.id = id; c.loop = loop; c.volume = vol; c.pan = pan; c.pitch = pitch;
        post(c);
    }
    void op(SoundCmd::Op o, uint32_t id, float vol = 1, float pan = 0, float pitch = 0, float secs = 0) {
        SoundCmd c;
        c.op = o; c.id = id; c.volume = vol; c.pan = pan; c.pitch = pitch; c.seconds = secs;
        post(c);
    }
    size_t frames() const { return dev.all.size() / 2; }
    int peak(size_t from, size_t to, int ch = -1) const {
        int p = 0;
        for (size_t i = from; i < std::min(to, frames()); i++)
            for (int c = 0; c < 2; c++) if (ch < 0 || ch == c) p = std::max(p, std::abs(int(dev.all[2 * i + size_t(c)])));
        return p;
    }
    // The sharpest bend between three samples in a row: a click is one far over what the tones themselves have.
    int bend() const {
        int m = 0;
        for (size_t i = 2; i < frames(); i++)
            for (size_t c = 0; c < 2; c++)
                m = std::max(m, std::abs(int(dev.all[2 * i + c]) - 2 * int(dev.all[2 * i - 2 + c]) + int(dev.all[2 * i - 4 + c])));
        return m;
    }
    int crossings(size_t from, size_t to) const {
        int n = 0;
        for (size_t i = from + 1; i < std::min(to, frames()); i++) n += dev.all[2 * i - 2] < 0 && dev.all[2 * i] >= 0;
        return n;
    }
};

void heard_at_once() {
    Rig r;
    const size_t at = r.frames();
    r.play("a");
    r.run(600);
    size_t first = at;
    while (first < r.frames() && !r.dev.all[2 * first]) first++;
    // Behind what was written ahead already, and no later: 8 ms, and the 2 until the next look.
    CHECK(first - at <= size_t(10 * R / 1000));
    CHECK(r.out.stats().queue_ms == 8 && r.dev.dry == 0 && r.out.stats().dry == 0);
    CHECK(r.peak(at, r.frames()) > 15500 && r.peak(at, r.frames()) < 16500);     // half of all there is, as it was made
    CHECK(r.peak(at + 26000, r.frames()) == 0 && r.out.stats().voices == 0);
    CHECK(r.bend() < 200);
    // SOUNDS: low, medium, high are 6 dB apart; off is nothing at all.
    int level[4];
    for (int i = 0; i < 4; i++) {
        Rig q(GameSound::level(i));
        q.play("a");
        q.run(300);
        level[i] = q.peak(0, q.frames());
        if (!i) CHECK(!q.dev.on && q.frames() == 0);
    }
    CHECK(level[0] == 0 && std::abs(level[2] - 2 * level[1]) < 40 && std::abs(level[3] - 2 * level[2]) < 40);
}

void voices() {
    Rig r;
    for (int i = 0; i < 12; i++) r.play("a"), r.run(12);
    CHECK(r.out.stats().voices <= Voices::kMostSame);
    // Every one of the others four times over, a loop among them: the loop outlives what is played once.
    r.play("round", 77, true, 0.2f);
    for (int k = 0; k < 4; k++)
        for (int i = 0; i < 12; i++) { r.play(("n" + std::to_string(i)).c_str(), uint32_t(100 + 12 * k + i)); r.run(4); CHECK(r.out.stats().voices <= Voices::kMost); }
    CHECK(r.out.stats().voices > Voices::kMost - 4);
    r.run(1500);
    CHECK(r.out.stats().voices == 1);
    CHECK(r.peak(r.frames() - 4800, r.frames()) > 2800 && r.peak(r.frames() - 4800, r.frames()) < 3800);
    r.op(SoundCmd::kStop, 77, 1, 0, 0, 0.1f);
    r.run(300);
    CHECK(r.out.stats().voices == 0 && r.peak(r.frames() - 4800, r.frames()) == 0);
    // The same sound twice in one picture is heard once.
    Rig q;
    q.play("a"); q.play("a"); q.play("a");
    q.run(100);
    CHECK(q.out.stats().voices == 1 && q.peak(0, q.frames()) < 16500);
}

void no_clicks() {
    // One tone, and all that can be done to it at once.
    Rig r;
    r.play("round", 5, true);
    r.run(200);
    const int still = r.bend();
    CHECK(still < 110);
    const float vol[] = { 0, 1, 0.1f, 0.9f }, pan[] = { -1, 1, 0, 1 };
    for (int i = 0; i < 40; i++) { r.op(SoundCmd::kSet, 5, vol[i % 4], pan[i / 2 % 4]); r.run(6 + 2 * (i % 5)); }
    r.out.volume(0.25f); r.run(60); r.out.volume(1); r.run(60);
    r.op(SoundCmd::kStop, 5, 1, 0, 0, 0); r.run(60);
    r.play("round", 6, true); r.run(31);
    r.out.bank(bank(), nullptr);                       // another game's
    r.run(100);
    r.play("round", 7, true); r.run(50); r.out.hush(r.now + 100000); r.run(500);
    r.alive = false; r.run(1500);                      // the picture stands still
    CHECK(r.bend() < 260);                             // (a step of 1 % of all there is would be 320)
    CHECK(r.peak(r.frames() - 4800, r.frames()) == 0);
}

void no_clipping() {
    Rig r;
    for (int i = 0; i < 6; i++) { r.play("loud"); r.play("a"); r.run(12); }
    for (int i = 0; i < 12; i++) r.play(("n" + std::to_string(i)).c_str());
    r.run(900);
    int at_top = 0;
    for (const int16_t v : r.dev.all) at_top += std::abs(int(v)) >= 32700;
    CHECK(at_top == 0 && r.peak(0, r.frames()) > 25000);
    CHECK(r.out.stats().limited < 0.6f);
    // Then as loud as ever.
    r.run(400);
    const size_t at = r.frames();
    r.play("a");
    r.run(300);
    CHECK(r.peak(at, r.frames()) > 15500);
}

void moved() {
    Rig r;
    r.play("round", 1, true, 1, -1);
    r.run(200);
    CHECK(r.peak(4800, r.frames(), 0) > 15000 && r.peak(4800, r.frames(), 1) < 20);
    r.op(SoundCmd::kSet, 1, 1, 1);
    r.run(200);
    CHECK(r.peak(r.frames() - 4800, r.frames(), 0) < 20 && r.peak(r.frames() - 4800, r.frames(), 1) > 15000);
    r.op(SoundCmd::kSet, 1, 1, 0, 12);                 // an octave up
    r.run(100);
    size_t at = r.frames();
    r.run(1000);
    CHECK(std::abs(r.crossings(at, at + 48000 - 400) - 397) <= 3);
    r.op(SoundCmd::kSet, 1, 1, 0, -12);
    r.run(100);
    at = r.frames();
    r.run(1000);
    CHECK(std::abs(r.crossings(at, at + 48000 - 400) - 99) <= 2);
    CHECK(r.bend() < 160);
}

void alarms() {
    Rig r;
    r.play("round", 1, true);
    r.run(300);
    const size_t at = r.frames();
    r.out.hush(r.now + 700000);                        // a battery's tone
    r.play("loud");                                    // and the game goes on
    r.run(700);
    // Gone 10 ms after, behind the 8 written ahead: and quiet to the end of the alarm.
    CHECK(r.peak(at + size_t(20 * R / 1000), at + size_t(690 * R / 1000)) == 0);
    r.run(600);
    CHECK(r.peak(r.frames() - 4800, r.frames()) > 15500);   // what went round is back
    CHECK(r.bend() < 260);
}

// The air unit's microphone, through the same device.
void microphone() {
    const auto speak = [](size_t i) { return int16_t(9000 * std::sin(double(i) * 0.031) + 4000 * std::sin(double(i) * 0.17)); };
    Rig r(0);                                          // the games are off
    Output::Input& in = r.out.live();
    size_t said = 0;
    const auto feed = [&](int) {
        if (!in.open()) return;
        long d = in.delay();
        CHECK(d >= 0);
        std::vector<int16_t> x;
        for (long k = d; k < 20 * R / 1000; k++, said++) { x.push_back(speak(said)); x.push_back(int16_t(-speak(said))); }
        CHECK(in.write(x.data(), x.size() / 2) == long(x.size() / 2));
    };
    r.run(500, feed);
    CHECK(r.dev.on && r.dev.opened == 1);
    const auto exact = [&](size_t from) {              // (from where it began: silence before)
        size_t z = 0;
        while (z < r.frames() && !r.dev.all[2 * z + 1] && !r.dev.all[2 * z + 3]) z++;
        size_t bad = 0;
        for (size_t i = from; z + i < r.frames(); i++) bad += r.dev.all[2 * (z + i)] != speak(i) || r.dev.all[2 * (z + i) + 1] != int16_t(-speak(i));
        return r.frames() > 20000 && bad == 0;
    };
    CHECK(exact(0));                                   // to the bit
    r.out.hush(r.now + 200000);                        // (an alarm quiets the games, not the pilot's surroundings)
    r.run(300, feed);
    CHECK(exact(0));
    // With a game: both, one device, neither ever dry.
    r.out.volume(1);
    r.run(20, feed);
    r.play("a");
    r.run(400, feed);
    CHECK(!exact(0) && r.dev.opened == 1 && r.out.stats().dry == 0);
    CHECK(r.peak(0, r.frames()) > 20000);
    // It ends in the middle of a wave: dies away, no step.
    r.run(1200, feed);
    r.dev.all.clear();
    r.run(200);
    CHECK(r.peak(r.frames() - 480, r.frames()) == 0 && r.bend() < 1400);
    in.close();
    r.out.volume(0);
    r.run(Output::kLeaveMs + 20);
    CHECK(!r.dev.on);                                  // nobody wants it: let go of
}

// The live player on the output (DISPLAY > HDMI Sound) and a game at the same time: one device, opened once; the
// microphone never runs out for the game, and either goes on when the other stops.
void microphone_and_game() {
    Rig r;
    LivePlayer mic(r.out.live());
    uint32_t sample = 0;
    bool on = true;
    const auto pass = [&](int ms) {
        for (int i = 0; i < ms; i += 2) {
            if (i % 10 == 0) {
                dvr::rec::AudioMsg m;
                m.codec = 3;
                m.first = sample;
                m.samples = 80;
                m.codes.assign(30, uint8_t(0x5a + sample % 7));
                mic.push(m);
                sample += 80;
            }
            mic.tick(on, r.now);
            r.run(2);
        }
    };
    pass(4000);
    CHECK(mic.stats().played > uint64_t(R));
    CHECK(r.dev.opened == 1);
    const auto before = mic.stats();
    SoundCmd c;
    c.call("round");
    c.id = 5;
    c.loop = true;
    SoundList l;
    l.add(c);
    CHECK(r.out.post(l, r.now));
    pass(3000);
    const auto with = mic.stats();
    CHECK(r.out.stats().voices == 1);
    CHECK(with.played - before.played > uint64_t(R) * 28 / 10);
    CHECK(with.dry == before.dry && with.dropped == before.dropped && with.mutes == 0);
    on = false;                                             // the microphone off: the game goes on
    pass(500);
    CHECK(r.dev.on && r.out.stats().voices == 1);
    on = true;                                              // and on again, the game's sound off
    r.out.volume(0);
    pass(12000);
    CHECK(mic.stats().played > with.played + uint64_t(R) * 9);
    CHECK(r.dev.on && r.dev.opened == 1);
}

void no_device() {
    Rig r;
    Fake dev;
    dev.there = false;
    Output out(dev);
    out.volume(1);
    out.bank(bank(), nullptr);
    uint64_t now = 5000000;
    SoundList l;
    SoundCmd c;
    c.call("round"); c.id = 9; c.loop = true;
    l.add(c);
    l.play("a");
    for (int i = 0; i < 2000; i++) { CHECK(out.post(l, now)); l.clear(); CHECK(out.tick(now)); now += 2000; }
    CHECK(!out.open() && dev.all.empty() && dev.opened >= 3 && dev.opened <= 5);   // asked again once a second
    // A screen that takes sound is put on: what goes round is heard, what was played once is long gone.
    dev.there = true;
    for (int i = 0; i < 1000; i++) { out.post(l, now); out.tick(now); now += 2000; dev.pass(2); }
    CHECK(out.open() && out.stats().voices == 1 && dev.all.size() > 48000);
    // The screen goes: closed, and nothing is stuck.
    dev.on = dev.there = false;
    out.tick(now);
    CHECK(!out.open());
}

void late() {
    Rig r;
    r.play("round", 1, true);
    r.run(100);
    // The thread did not get to run for 30 ms, twice: it goes on, and keeps a little more written ahead.
    for (int i = 0; i < 2; i++) { r.dev.pass(30); r.now += 30000; r.run(100); }
    CHECK(r.out.stats().dry == 2 && r.out.stats().queue_ms == 12);
    CHECK(r.peak(r.frames() - 2400, r.frames()) > 15000);
    for (int i = 0; i < 20; i++) { r.dev.pass(30); r.now += 30000; r.run(10); }
    CHECK(r.out.stats().queue_ms == Output::kMostQueueMs);
}

void another_game() {
    auto spare = std::make_shared<SoundBank>();
    spare->sounds["pass"] = tone(500, 0.4, 0.2);
    Rig r(1, spare);
    r.play("pass");                                    // the goggles' own, for what it has not
    r.run(50);
    CHECK(r.out.stats().voices == 1);
    r.play("nothing"); r.play("nothing", 3, true);     // (a name nobody has)
    r.run(400);
    CHECK(r.out.stats().voices == 0);
    // Another one is chosen, and starts a sound that goes round before its sounds are made.
    r.op(SoundCmd::kNew, 0);
    r.play("humming", 4, true);
    r.run(60);
    CHECK(r.out.stats().voices == 0);
    auto b = std::make_shared<SoundBank>();
    b->sounds["humming"] = tone(200, 0.5, 0.05, true);
    std::weak_ptr<const SoundBank> gone = b;
    r.out.bank(b, spare);
    b.reset();
    r.run(60);
    CHECK(r.out.stats().voices == 1);
    r.op(SoundCmd::kNew, 0);
    r.run(100);
    CHECK(r.out.stats().voices == 0);
    r.out.bank(bank(), spare);
    r.run(100);
    CHECK(gone.expired());                             // and its memory is free again
    r.play("a");
    r.run(30);
    CHECK(r.out.stats().voices == 1);
}

void lists() {
    SoundList l;
    SoundCmd c;
    c.call("engine"); c.id = 3; c.loop = true;
    l.add(c);
    for (int i = 0; i < 500; i++) { SoundCmd s; s.op = SoundCmd::kSet; s.id = 3; s.pitch = float(i); l.add(s); }
    CHECK(l.size() == 1 && l.begin()->pitch == 499);   // (a pitch that follows the throttle fills no list)
    for (int i = 0; i < 200; i++) l.play("pass");
    CHECK(l.size() == SoundList::kMost);
    SoundCmd two;
    two.call("wind"); two.id = 4; two.loop = true;
    l.add(two);                                        // full: what is played once makes room for it
    CHECK(l.size() == 2 && l.begin()[1].id == 4);
    SoundCmd end;
    end.op = SoundCmd::kStop; end.id = 3;
    l.add(end);
    l.settle();
    CHECK(l.size() == 1 && l.begin()->id == 4);
    end.id = 0;                                        // all that goes round
    l.add(end);
    l.settle();
    CHECK(l.size() == 1 && l.begin()->op == SoundCmd::kStop && !l.begin()->id);
    SoundCmd n;
    n.call("a name that is far longer than one can be");
    CHECK(std::strlen(n.name) == size_t(SoundCmd::kMostName));
}

void screens() {
    std::vector<uint8_t> e(256, 0);
    for (int i = 1; i < 7; i++) e[size_t(i)] = 255;
    CHECK(edid_sound(e.data(), 0) == ScreenSound::kUnknown && edid_sound(e.data() + 1, 255) == ScreenSound::kUnknown);
    CHECK(edid_sound(e.data(), 128) == ScreenSound::kNone);         // one block: a DVI screen
    e[126] = 1;
    CHECK(edid_sound(e.data(), 128) == ScreenSound::kUnknown);      // (its second block was not read)
    e[128] = 2; e[129] = 3; e[130] = 4;
    CHECK(edid_sound(e.data(), 256) == ScreenSound::kNone);
    e[131] = 0x40;
    CHECK(edid_sound(e.data(), 256) == ScreenSound::kTakes);
    e[131] = 0; e[130] = 10;
    e[132] = 2 << 5 | 1; e[133] = 0x90;                             // a video mode, then the sound it takes
    e[134] = 1 << 5 | 3; e[135] = 9; e[136] = 7; e[137] = 7;
    CHECK(edid_sound(e.data(), 256) == ScreenSound::kTakes);
    e[134] = 2 << 5 | 3;
    CHECK(edid_sound(e.data(), 256) == ScreenSound::kNone);
    char dir[] = "/tmp/screen_soundXXXXXX";
    CHECK(mkdtemp(dir));
    const std::string root = dir, card = root + "/class/drm/card0-HDMI-A-1";
    CHECK(!std::system(("mkdir -p " + card).c_str()));
    const auto put = [&](const char* f, const void* d, size_t n) { FILE* o = std::fopen((card + "/" + f).c_str(), "wb"); std::fwrite(d, 1, n, o); std::fclose(o); };
    CHECK(screen_sound(root) == ScreenSound::kUnknown);
    put("status", "connected\n", 10);
    put("edid", e.data(), e.size());
    CHECK(screen_sound(root) == ScreenSound::kNone);
    put("status", "disconnected\n", 13);
    CHECK(screen_sound(root) == ScreenSound::kUnknown);
    CHECK(!std::system(("rm -r " + root).c_str()));
}

// SOUNDS in the menu, with no game on: the sounds come after it was asked for, and the screen needs a moment.
void menu() {
    Fake dev;
    Output out(dev);
    uint64_t now = 1000000;
    const auto run = [&](int ms) { for (int i = 0; i < ms; i += 2) { out.tick(now); now += 2000; dev.pass(2); } };
    const auto peak = [&](size_t from) { int p = 0; for (size_t i = 2 * from; i < dev.all.size(); i++) p = std::max(p, std::abs(int(dev.all[i]))); return p; };
    out.volume(1);
    out.still_there(now);
    out.sample();
    run(300);
    CHECK(dev.on && peak(0) == 0);
    auto b = std::make_shared<SoundBank>();
    b->sounds["point"] = tone(500, 0.5, 1.2);
    out.bank(nullptr, b);
    run(250);
    CHECK(peak(0) == 0);                               // made by now, but the screen just woke up
    run(700);
    CHECK(peak(0) > 15000);
    size_t at = dev.all.size() / 2;
    run(300);
    CHECK(peak(at) > 15000);                           // to its end, with no picture of a game
    // Through OFF and up again: the same opening of the device, and heard at once.
    run(1500);
    out.volume(0);
    run(400);
    out.volume(1);
    at = dev.all.size() / 2;
    out.still_there(now);
    out.sample();
    run(100);
    CHECK(dev.opened == 1 && peak(at) > 12000);
    out.volume(0);
    run(Output::kLeaveMs + 100);
    CHECK(!dev.on);
}

// The whole of it, where there is no HDMI sound: said so, and nobody waits.
void whole() {
    GameSound& g = GameSound::instance();
#ifdef __linux__
    // Begun by a thread held to one core, as the HUD's is: the sound's are not.
    cpu_set_t was, one;
    sched_getaffinity(0, sizeof was, &was);
    CPU_ZERO(&one);
    for (int i = 0; i < CPU_SETSIZE; i++) if (CPU_ISSET(i, &was)) { CPU_SET(i, &one); break; }
    sched_setaffinity(0, sizeof one, &one);
#endif
    if (!HdmiPcm::find_device().empty()) return;       // (this machine has one: not to be played on)
    auto set = std::make_shared<SoundSet>();
    set->key = "one";
    Recipe r;
    r.layers.resize(1);
    set->sounds["bed"].recipe = r;
    g.defaults(set);
    g.loud(3);
    g.sample();                                        // (in the menu: no game was ever on)
    for (int i = 0; i < 1000 && !g.made(); i++) usleep(2000);
    CHECK(g.made());
#ifdef __linux__
    int seen = 0;
    for (const auto& t : std::filesystem::directory_iterator("/proc/self/task")) {
        std::string name;
        std::ifstream(t.path() / "comm") >> name;
        if (name != "sound_load" && name != "game_sound") continue;
        seen++;
        cpu_set_t has;
        CHECK(!sched_getaffinity(std::stoi(t.path().filename()), sizeof has, &has) && CPU_EQUAL(&has, &was));
        if (name == "sound_load") CHECK(sched_getscheduler(std::stoi(t.path().filename())) == SCHED_OTHER);
    }
    CHECK(seen == 2);
    sched_setaffinity(0, sizeof was, &was);
#endif
    SoundList l;
    l.play("bed");
    for (int i = 0; i < 50; i++) { g.picture(i < 25 ? set : nullptr, 1, i % 10 < 5, l); g.hush(10); usleep(2000); }
    g.sample();
    CHECK(std::string(g.trouble()) == "NO SOUND OVER HDMI HERE");
}

}  // namespace

int main() {
    heard_at_once();
    voices();
    no_clicks();
    no_clipping();
    moved();
    alarms();
    microphone();
    microphone_and_game();
    no_device();
    late();
    another_game();
    lists();
    screens();
    menu();
    whole();
    std::printf("sound_test: %s\n", fails ? "FAILED" : "ok");
    return fails != 0;
}
