#pragma once
// The AR gates' files, written by a thread of their own: the HUD's thread, which draws the
// frame, never waits for the flash or the card (a sync of either can take a second).
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <sys/types.h>
#include <thread>

class ArFiles {
public:
    ~ArFiles();   // what is waiting is written first
    // Done in the order given.
    void run(std::function<void()> job);
    // Until everything given so far is done (before the menu reads or deletes what a job writes).
    void wait();

    // A recording: writing to the FILE only puts it in memory; tick(), now and then, hands
    // what came to the thread. room: asked there; false, and the recording stops.
    FILE* record(const std::string& path, long max_bytes, std::function<bool()> room);
    void tick();
    bool recording_full() const;
    void record_end(FILE* f);     // closes it

private:
    static ssize_t take(void* out, const char* p, size_t n);
    struct Out;
    static void put(const std::shared_ptr<Out>& o, bool last);
    void loop();
    std::mutex mu_;
    std::condition_variable cv_, done_;
    std::deque<std::function<void()>> jobs_;
    std::thread th_;
    bool quit_ = false, busy_ = false;
    std::shared_ptr<Out> out_;
    FILE* in_ = nullptr;
};
