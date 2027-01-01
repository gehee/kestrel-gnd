#include "sound/game_sound.hpp"

#include <pthread.h>
#include <sched.h>
#include <sys/resource.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdio>

#include "base/scheduling_helper.hpp"

namespace sound {

namespace {
uint64_t steady_us() {
    return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

// A thread begins with what the one that made it has: the HUD's is held to one core, above nearly all others. Neither
// is for the sound: on any core, and an ordinary thread to begin with.
void own_thread(const char* name) {
#ifdef __linux__
    pthread_setname_np(pthread_self(), name);
    sched_param none{};
    pthread_setschedparam(pthread_self(), SCHED_OTHER, &none);
    cpu_set_t all;
    CPU_ZERO(&all);
    for (long i = 0, n = sysconf(_SC_NPROCESSORS_CONF); i < n && i < CPU_SETSIZE; i++) CPU_SET(size_t(i), &all);
    sched_setaffinity(0, sizeof all, &all);
#else
    (void)name;
#endif
}
}  // namespace

GameSound& GameSound::instance() {
    static GameSound s;
    return s;
}

GameSound::~GameSound() {
    quit_ = true;
    want_gen_++;
    { std::lock_guard<std::mutex> l(mu_); }
    wake_.notify_all();
    if (player_.joinable()) player_.join();
    if (loader_.joinable()) loader_.join();
}

float GameSound::level(int loud) {
    static constexpr float kLevel[] = { 0, 0.25f, 0.5f, 1 };   // 6 dB a step
    return kLevel[std::clamp(loud, 0, 3)];
}

void GameSound::defaults(std::shared_ptr<const SoundSet> s) {
    std::lock_guard<std::mutex> l(mu_);
    defaults_ = std::move(s);
}

void GameSound::start() {
    std::call_once(once_, [this] {
        player_ = std::thread([this] { play(); });
        loader_ = std::thread([this] { load(); });
    });
}

void GameSound::picture(const std::shared_ptr<const SoundSet>& set, uint32_t game, bool flying, const base::SoundList& l) {
    start();
    const std::string key = set ? set->key : std::string();
    const bool other = !have_ || key != key_;
    if (other || game != game_) bed_ = false;
    if (other) {
        base::SoundList l0;
        base::SoundCmd c;
        c.op = base::SoundCmd::kNew;
        l0.add(c);
        // (it has to be heard of, before the sounds it speaks of are there)
        if (!out_.post(l0, steady_us())) return;
        have_ = true;
        key_ = key;
        { std::lock_guard<std::mutex> g(mu_); want_ = set; want_gen_++; }
        wake_.notify_all();
    }
    const bool bed = flying && set && set->sounds.count("bed");
    base::SoundList all;
    if (game != game_ && !other) {                            // (another one of the same: what went round for the one before ends)
        base::SoundCmd c;
        c.op = base::SoundCmd::kStop;
        c.seconds = 0.15f;
        all.add(c);
    }
    game_ = game;
    if (bed != bed_) {
        base::SoundCmd c;
        c.op = bed ? base::SoundCmd::kPlay : base::SoundCmd::kStop;
        c.id = kBedId;
        c.loop = true;
        c.seconds = 1.5f;
        c.call("bed");
        all.add(c);
        bed_ = bed;
    }
    for (const base::SoundCmd& c : l) all.add(c);
    out_.post(all, steady_us());
}

void GameSound::loud(int level_) { out_.volume(level(level_)); }

void GameSound::sample() {
    start();
    out_.still_there(steady_us());
    out_.sample();
}

void GameSound::warm() {
    start();
    out_.still_there(steady_us());
}

void GameSound::hush(int ms) { out_.hush(steady_us() + uint64_t(ms) * 1000); }

const char* GameSound::trouble() {
    std::lock_guard<std::mutex> l(look_mu_);
    const uint64_t now = steady_us();
    if (look_us_ && now - look_us_ < 2000000) return trouble_;
    look_us_ = now;
    if (HdmiPcm::find_device().empty()) return trouble_ = "NO SOUND OVER HDMI HERE";
    if (screen_sound() == ScreenSound::kNone) return trouble_ = "SCREEN TAKES NO SOUND";
    if (!out_.open() && !out_.error().empty()) return trouble_ = "SCREEN TAKES NO SOUND";
    return trouble_ = "";
}

void GameSound::play() {
    own_thread("game_sound");
    // Above the ordinary threads: a tick that comes late is a gap in the sound.
    SchedulingHelper::set_thread_params_max_realtime("game_sound", 12);
    bool said = false;
    while (!quit_) {
        const uint64_t now = steady_us();
        const bool on = out_.tick(now);
        const Output::Stats s = out_.stats();
        ahead_ms_ = s.queue_ms;
        dry_ = uint32_t(s.dry);                                // (said by load(): a line on the card can take longer than there is sound)
        if (on && !out_.open() && !dev_.error().empty() && !said) {
            printf("sound: HDMI not playing: %s\n", dev_.error().c_str());
            out_.error(dev_.error());
            said = true;
        } else if (out_.open() && said) {
            out_.error("");
            said = false;
        }
        usleep(!on ? 20000 : out_.open() ? 2000 : 50000);
    }
    out_.close();
}

// The sounds, made: a fraction of a second for a game's, at the lowest priority there is.
void GameSound::load() {
    own_thread("sound_load");
#ifdef __linux__
    setpriority(PRIO_PROCESS, 0, 15);
#endif
    std::shared_ptr<const SoundBank> backup;
    uint32_t done = 0, dry = 0;
    uint64_t screen_us = 0;
    ScreenSound screen = ScreenSound::kUnknown;
    struct Ask { GameSound* g; uint32_t gen; };
    while (!quit_) {
        std::shared_ptr<const SoundSet> set, def;
        uint32_t gen;
        {
            std::unique_lock<std::mutex> l(mu_);
            wake_.wait_for(l, std::chrono::seconds(1), [&] { return quit_ || want_gen_ != done || (!backup && defaults_); });
            gen = want_gen_;
            set = want_;
            if (!backup) def = defaults_;
        }
        out_.free_old();
        if (const uint32_t n = dry_; n != dry) {
            dry = n;
            printf("sound: HDMI ran dry (%u times); %d ms ahead from now on\n", n, ahead_ms_.load());
        }
        // What the screen says of itself, once for each screen: the first thing to know of one that stays silent.
        if (const uint64_t now = steady_us(); now - screen_us > 5000000) {
            screen_us = now;
            if (const ScreenSound is = screen_sound(); is != screen) {
                screen = is;
                printf("sound: %s\n", is == ScreenSound::kTakes ? "the screen says it takes sound" : is == ScreenSound::kNone ? "the screen says it takes NO sound (its EDID)"
                                                                                                    : "what the screen says of sound is not known");
            }
        }
        // (the goggles' own are made without a game too: the menu plays one)
        if (quit_ || (gen == done && !def)) continue;
        Ask ask{ this, gen };
        const auto left = [](void* a) { const Ask* q = (const Ask*)a; return bool(q->g->quit_) || q->g->want_gen_ != q->gen; };
        const uint64_t t0 = steady_us();
        const auto make_all = [&](const SoundSet& s) -> std::shared_ptr<const SoundBank> {
            auto b = std::make_shared<SoundBank>();
            b->key = s.key;
            for (const auto& e : s.sounds) {
                if (left(&ask)) return nullptr;
                b->sounds[e.first] = make(e.second, left, &ask);
            }
            return left(&ask) ? nullptr : b;
        };
        if (!backup && def) backup = make_all(*def);
        std::shared_ptr<const SoundBank> b;
        if (set) b = make_all(*set);
        if (left(&ask)) continue;                              // (another one by now)
        done = gen;
        if (b) printf("sound: %s, %zu sounds, %zu KB, made in %llu ms\n", b->key.c_str(), b->sounds.size(), b->bytes() >> 10, (unsigned long long)((steady_us() - t0) / 1000));
        out_.bank(b, backup);
        if (backup && !made_.exchange(true)) printf("sound: the goggles' own, %zu sounds, made\n", backup->sounds.size());
    }
}

}  // namespace sound
