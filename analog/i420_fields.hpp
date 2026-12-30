#pragma once
// The analog fields on their way to an AR9311's screen: it scans out I420
// (picture_i420.hpp), and making that from a field takes 1.5 ms of a core.
// The engine's thread only copies the field; a thread of its own converts it
// into a display buffer and hands it to the screen.
#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "hal/vdec.hpp"

namespace analog {

class I420Fields {
public:
    explicit I420Fields(std::string card = "/dev/dri/card0") : card_(std::move(card)) {}
    ~I420Fields();
    // The buffers made and the thread running; false: no memory for them (the
    // HD decoder must have let go of its own first).
    bool start(std::shared_ptr<hal::FrameSink> sink);
    // The thread ended, the screen's pictures and the buffers let go.
    void stop();
    // A field, from the engine's thread: rows of 720, `first` the picture's
    // first and `rows` how many; aspect as gnd::kOptAspect.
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
        std::vector<uint8_t> luma, chroma;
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
    std::array<Field, 3> fields_;     // one written, one waiting, one converted
    int writing_ = 0, waiting_ = -1, converting_ = -1;
    bool quit_ = false;
    std::thread thread_;
};

}  // namespace analog
