#include "hud/ar_covers.hpp"

#include <algorithm>
#include <pthread.h>
#include <sched.h>
#include <sys/resource.h>
#include <unistd.h>

// JPEG alone, and this file's own: dvr/thumbnails.cpp, which has one, is only in the AR9311's build.
#define STB_IMAGE_STATIC
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_MAX_DIMENSIONS 2048
#define STB_IMAGE_IMPLEMENTATION
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "third_party/stb/stb_image.h"
#pragma GCC diagnostic pop
#include "base/time_util.h"

ArCovers::~ArCovers() {
    { std::lock_guard<std::mutex> l(mu_); quit_ = true; }
    wake_.notify_one();
    if (thread_.joinable()) thread_.join();
    for (auto& p : pics_) canvas_.free_image(p.second.tex);
}

const std::string* ArCovers::bytes(const armod::Library& l, const std::string& name) {
    const size_t cut = name.find('/');
    if (cut == std::string::npos) return nullptr;
    const armod::Mod* m = l.find(name.substr(0, cut));
    return m && m->pkg ? m->pkg->file(name.substr(cut + 1)) : nullptr;
}

std::vector<uint32_t> ArCovers::unpack(const std::string& jpeg, bool small, int* w, int* h) {
    const armod::PackageLimits lim;
    int sw = 0, sh = 0, c = 0;
    const auto* d = reinterpret_cast<const unsigned char*>(jpeg.data());
    if (jpeg.size() > lim.most_cover || !stbi_info_from_memory(d, (int)jpeg.size(), &sw, &sh, &c) || sw < 1 || sh < 1 || sw > lim.most_cover_w || sh > lim.most_cover_h) return {};
    unsigned char* rgb = stbi_load_from_memory(d, (int)jpeg.size(), &sw, &sh, &c, 3);
    if (!rgb) return {};
    // Small: every pixel of it the mean of the ones it stands for.
    const int ow = small ? std::min(sw, kSmallW) : sw, oh = small ? std::min(sh, kSmallH) : sh;
    std::vector<uint32_t> px((size_t)ow * oh);
    for (int y = 0; y < oh; y++) {
        const int y0 = y * sh / oh, y1 = std::max(y0 + 1, (y + 1) * sh / oh);
        for (int x = 0; x < ow; x++) {
            const int x0 = x * sw / ow, x1 = std::max(x0 + 1, (x + 1) * sw / ow);
            uint32_t s[3] = { 0, 0, 0 };
            for (int j = y0; j < y1; j++)
                for (int i = x0; i < x1; i++) for (int k = 0; k < 3; k++) s[k] += rgb[((size_t)j * sw + i) * 3 + k];
            const uint32_t n = (uint32_t)((y1 - y0) * (x1 - x0));
            px[(size_t)y * ow + x] = 0xff000000u | s[0] / n << 16 | s[1] / n << 8 | s[2] / n;
        }
    }
    stbi_image_free(rgb);
    *w = ow;
    *h = oh;
    return px;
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
        const std::string* b = mods_ ? bytes(*mods_, name) : nullptr;
        if (!b) p.bad = true;
        else if (at_once_) {
            const auto px = unpack(*b, small, &p.w, &p.h);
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
        if (const std::string* b = bytes(*j.mods, j.name)) d.px = unpack(*b, j.small, &d.w, &d.h);
        l.lock();
        if (d.gen == gen_) done_.push_back(std::move(d));
    }
}
