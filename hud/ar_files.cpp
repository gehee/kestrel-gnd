#include "hud/ar_files.hpp"

#include <atomic>
#include <pthread.h>
#include <sched.h>
#include <sys/types.h>

struct ArFiles::Out {
    std::mutex mu;
    std::string waiting;
    FILE* file = nullptr;
    long written = 0, max_bytes = 0;
    std::function<bool()> room;
    std::atomic<bool> full{false};
};

namespace {
constexpr size_t kMostWaiting = 8u << 20;   // a card this far behind is not keeping up: the recording stops
}

ArFiles::~ArFiles() {
    {
        std::lock_guard<std::mutex> l(mu_);
        quit_ = true;
    }
    cv_.notify_all();
    if (th_.joinable()) th_.join();
}

void ArFiles::run(std::function<void()> job) {
    {
        std::lock_guard<std::mutex> l(mu_);
        if (!th_.joinable()) th_ = std::thread([this] { loop(); });
        jobs_.push_back(std::move(job));
    }
    cv_.notify_one();
}

void ArFiles::wait() {
    std::unique_lock<std::mutex> l(mu_);
    done_.wait(l, [&] { return jobs_.empty() && !busy_; });
}

void ArFiles::loop() {
    pthread_setname_np(pthread_self(), "ar-files");
    // (the HUD's thread, which starts this one, runs in real time: not this)
    struct sched_param sp = {};
    pthread_setschedparam(pthread_self(), SCHED_OTHER, &sp);
    std::unique_lock<std::mutex> l(mu_);
    for (;;) {
        cv_.wait(l, [&] { return quit_ || !jobs_.empty(); });
        if (jobs_.empty()) return;
        std::function<void()> job = std::move(jobs_.front());
        jobs_.pop_front();
        busy_ = true;
        l.unlock();
        job();
        job = nullptr;
        l.lock();
        busy_ = false;
        if (jobs_.empty()) done_.notify_all();
    }
}

// What is printed into the recording's FILE: for the thread to write. Never an error: stdio would keep and retry it.
ssize_t ArFiles::take(void* c, const char* p, size_t n) {
    Out& to = *(Out*)c;
    std::lock_guard<std::mutex> l(to.mu);
    if (to.waiting.size() + n > kMostWaiting) to.full = true;
    if (!to.full) to.waiting.append(p, n);
    return (ssize_t)n;
}

FILE* ArFiles::record(const std::string& path, long max_bytes, std::function<bool()> room) {
    auto o = std::make_shared<Out>();
    o->file = std::fopen(path.c_str(), "w");
    if (!o->file) return nullptr;
    o->max_bytes = max_bytes;
    o->room = std::move(room);
#ifdef __ANDROID__   // (the DJI Goggles 3: its C library has BSD's for it)
    FILE* f = funopen(o.get(), nullptr, [](void* c, const char* p, int n) { return (int)take(c, p, (size_t)n); }, nullptr, nullptr);
#else
    cookie_io_functions_t io = {};
    io.write = take;
    FILE* f = fopencookie(o.get(), "w", io);
#endif
    if (!f) { std::fclose(o->file); return nullptr; }
    out_ = o;
    in_ = f;
    return f;
}

// On the thread.
void ArFiles::put(const std::shared_ptr<Out>& o, bool last) {
    std::string s;
    {
        std::lock_guard<std::mutex> l(o->mu);
        s.swap(o->waiting);
    }
    if (o->file && !s.empty()) {
        if (std::fwrite(s.data(), 1, s.size(), o->file) != s.size() || std::fflush(o->file) != 0) o->full = true;
        o->written += (long)s.size();
    }
    if (o->written > o->max_bytes || (o->room && !o->room())) o->full = true;
    if (last && o->file) { std::fclose(o->file); o->file = nullptr; }
}

void ArFiles::tick() {
    if (!out_) return;
    std::fflush(in_);
    run([o = out_] { put(o, false); });
}

bool ArFiles::recording_full() const { return out_ && out_->full; }

void ArFiles::record_end(FILE* f) {
    if (!out_ || f != in_) return;
    std::fclose(f);   // the last of it into memory
    run([o = out_] { put(o, true); });
    out_.reset();
    in_ = nullptr;
}
