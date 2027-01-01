#include "hud/ar_covers.hpp"

#include <algorithm>
#include <pthread.h>
#include <sched.h>
#include <sys/resource.h>
#include <unistd.h>

#include "base/time_util.h"

ArCovers::~ArCovers() {
    { std::lock_guard<std::mutex> l(mu_); quit_ = true; }
    wake_.notify_one();
    if (thread_.joinable()) thread_.join();
    for (auto& p : pics_) canvas_.free_image(p.second.tex);
}

void ArCovers::begin(std::shared_ptr<const armod::Library> mods, bool at_once, bool hold) {
    frame_++;
    unseen_ = 0;
    at_once_ = at_once;
    if (mods != mods_) {
        mods_ = std::move(mods);
        for (auto& p : pics_) canvas_.free_image(p.second.tex);
        pics_.clear();
        std::lock_guard<std::mutex> l(mu_);
        jobs_.clear();
        done_.clear();
        gen_++;
    }
    // One of those that are ready becomes the canvas's: it copies it, a few milliseconds for a whole one.
    Done d;
    {
        std::lock_guard<std::mutex> l(mu_);
        const auto next = std::find_if(done_.begin(), done_.end(), [&](const Done& x) { return !hold || x.key.compare(0, 2, "w:") != 0; });
        if (next == done_.end()) return;
        d = std::move(*next);
        done_.erase(next);
        if (d.gen != gen_) return;
    }
    const auto it = pics_.find(d.key);
    if (it == pics_.end()) return;   // (let go since)
    Pic& p = it->second;
    p.bad = d.px.empty();
    if (p.bad) return;
    p.tex = canvas_.make_image(d.w, d.h, d.px.data());
    p.w = d.w;
    p.h = d.h;
    p.since = get_time_us();
}

render::ImageId ArCovers::get(const std::string& name, bool small, float* w, float* h, float* there) {
    const std::string key = (small ? "s:" : "w:") + name;
    Pic& p = pics_[key];
    p.used = frame_;
    if (!p.asked) {
        p.asked = true;
        const std::string* b = mods_ ? ar_cover::bytes(*mods_, name) : nullptr;
        if (!b) p.bad = true;
        else if (at_once_) {
            const auto px = ar_cover::unpack(*b, small, &p.w, &p.h);
            p.bad = px.empty();
            if (!p.bad) p.tex = canvas_.make_image(p.w, p.h, px.data());
        } else {
            std::lock_guard<std::mutex> l(mu_);
            // (the whole one of the game shown before the small ones, the last asked for first)
            jobs_.push_back({ key, name, small, mods_, gen_ });
            if (!thread_.joinable()) thread_ = std::thread([this] { run(); });
            wake_.notify_one();
        }
        trim(small, small ? kMostSmall : kMostWhole);
    }
    *w = (float)p.w;
    *h = (float)p.h;
    *there = p.bad || at_once_ ? 1.0f : !p.tex ? 0.0f : std::min(1.0f, (float)(get_time_us() - p.since) / 160000.0f);
    return p.tex;
}

// No more of a size than so many: the longest unseen go, never one of this picture of the page.
void ArCovers::trim(bool small, size_t most) {
    const char* const of = small ? "s:" : "w:";
    while (true) {
        size_t n = 0;
        auto old = pics_.end();
        for (auto i = pics_.begin(); i != pics_.end(); ++i) {
            if (i->first.compare(0, 2, of) != 0) continue;
            n++;
            if (i->second.used != frame_ && (old == pics_.end() || i->second.used < old->second.used)) old = i;
        }
        if (n <= most || old == pics_.end()) return;
        canvas_.free_image(old->second.tex);
        pics_.erase(old);
    }
}

void ArCovers::tick() {
    if (++unseen_ != 60) return;
    for (auto i = pics_.begin(); i != pics_.end();) {
        if (i->first.compare(0, 2, "w:") != 0) { ++i; continue; }
        canvas_.free_image(i->second.tex);
        i = pics_.erase(i);
    }
}

// A thread begins with what the one that made it has, and this one is made by the HUD's: held to one core and above
// nearly all others (base/scheduling_helper, the OSD's part), where a nice value means nothing. Unpacking a picture
// there would take the HUD's own core at the HUD's own rank. So first an ordinary thread, on any core (as the
// sound's, sound/game_sound.cpp) - then after the drawing and the video.
void ArCovers::run() {
#ifdef __linux__
    pthread_setname_np(pthread_self(), "ar_covers");
    sched_param none{};
    pthread_setschedparam(pthread_self(), SCHED_OTHER, &none);
    cpu_set_t all;
    CPU_ZERO(&all);
    for (long i = 0, n = sysconf(_SC_NPROCESSORS_CONF); i < n && i < CPU_SETSIZE; i++) CPU_SET(size_t(i), &all);
    sched_setaffinity(0, sizeof all, &all);
#endif
    setpriority(PRIO_PROCESS, 0, 10);   // (this thread's alone, on Linux)
    std::unique_lock<std::mutex> l(mu_);
    while (true) {
        wake_.wait(l, [this] { return quit_ || !jobs_.empty(); });
        if (quit_) return;
        auto pick = jobs_.begin();
        for (auto i = jobs_.begin(); i != jobs_.end(); ++i) if (!i->small && (pick->small || i > pick)) pick = i;
        const Job j = *pick;
        jobs_.erase(pick);
        l.unlock();
        Done d{ j.key, 0, 0, {}, j.gen };
        if (const std::string* b = ar_cover::bytes(*j.mods, j.name)) d.px = ar_cover::unpack(*b, j.small, &d.w, &d.h);
        l.lock();
        if (d.gen == gen_) done_.push_back(std::move(d));
    }
}
