#pragma once
// The analog fields on their way to an AR9311's screen: it scans out I420
// (picture_i420.hpp), and making that from a field takes over 1 ms of a core.
// The engine's thread only says that a field is there; a thread of its own
// converts it, out of the engine's own rows, into a display buffer and hands
// it to the screen.
#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "hal/vdec.hpp"

namespace analog {

class I420Fields {
public:
    explicit I420Fields(std::string card = "/dev/dri/card0") : card_(std::move(card)) {}
    ~I420Fields();
    // The buffers made and the thread running; false: no memory for them (the
    // HD decoder must have let go of its own first).
    bool start(std::shared_ptr<hal::FrameSink> sink);
    // The engine's rows may be read (true: it runs), or no longer: once this is
    // back, nothing reads them (before aa_stop(), which frees them). Off at
    // first, and after start() and stop().
    void read(bool on);
    // The thread ended, the screen's pictures and the buffers let go.
    void stop();
    // A field, from the engine's thread: rows of 720, `first` the picture's
    // first and `rows` how many; aspect as gnd::kOptAspect. Its rows are not
    // copied: the engine writes a row again a field (16 ms) later, from the top
    // down, and the thread is at the first within 0.3 ms and through in 1.5
    // (P1 Nano VRX: the latest of 2400 fields 1.1 ms). Were it ever later, the
    // top of the picture would be the next field's.
    void field(const uint8_t* luma, const uint8_t* chroma, int lines, int first, int rows, bool flip, int aspect);
    uint64_t converted() const { return made_.load(std::memory_order_relaxed); }

private:
    struct Buffer {
        uint8_t* map = nullptr;
        size_t size = 0;
        int fd = -1;
        bool wide = false;            // its last picture filled the width: the sides are not black
        std::shared_ptr<int> token;   // held by every picture made from it: free while only we hold it
    };
    struct Field {
        const uint8_t *luma = nullptr, *chroma = nullptr;
        int lines = 0, first = 0, rows = 0, aspect = 0;
        bool flip = false;
        uint64_t in_us = 0;
    };
    bool make_buffers();
    void free_buffers();
    void run();
    void show(const Field& f);

    const std::string card_;
    std::shared_ptr<hal::FrameSink> sink_;
    std::array<Buffer, 4> bufs_;
    int last_ = -1;
    uint64_t seq_ = 0;
    std::atomic<uint64_t> made_{0};
    std::mutex m_;
    std::condition_variable wake_;
    std::condition_variable idle_;    // read(false) waits for the field being converted
    Field field_;                     // the newest, while waiting_
    bool waiting_ = false, converting_ = false, reading_ = false;
    bool quit_ = false;
    std::thread thread_;
};

}  // namespace analog
