#pragma once
// The games' own pictures (cover.jpg, armod/package.hpp) as AR's panel shows them: read from the mods,
// unpacked on a thread of its own - a tenth of a second for one, which no frame can wait for - and
// handed to the canvas when they are there. Each in two sizes: whole, for the game shown, and small,
// for the row of them. Of the whole ones only the last few are kept.
#include <condition_variable>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "armod/library.hpp"
#include "render/canvas.hpp"

class ArCovers {
public:
    static constexpr int kMostWhole = 4, kMostSmall = 24, kSmallW = 320, kSmallH = 180;
    explicit ArCovers(render::Canvas& canvas) : canvas_(canvas) {}
    ~ArCovers();
    // A picture of the page starts: the mods there are. Others than the last time: every picture anew.
    // at_once: unpacked where it is asked for (the tests' pictures, which must not depend on when).
    // hold: the page is moving; no whole picture is handed to the canvas, which would make it stop for a moment.
    void begin(std::shared_ptr<const armod::Library> mods, bool at_once, bool hold = false);
    // One of them, "<mod>/<file>"; 0: not there yet, or it cannot be read. there: how far it has come up, 0 to 1
    // (1 too where it never will).
    render::ImageId get(const std::string& name, bool small, float* w, float* h, float* there);
    // A picture of the HUD, with the panel in it or not: some of them without it, and the whole ones are let go.
    void tick();

    // B, G, R, A bytes, w x h: a JPEG unpacked, or made small. Empty: it cannot be.
    static std::vector<uint32_t> unpack(const std::string& jpeg, bool small, int* w, int* h);

private:
    struct Pic {
        render::ImageId tex = 0;
        int w = 0, h = 0;
        uint64_t since = 0, used = 0;
        bool asked = false, bad = false;
        std::vector<uint32_t> px;       // unpacked, not yet the canvas's
    };
    struct Job { std::string key, name; bool small; std::shared_ptr<const armod::Library> mods; uint64_t gen; };
    static const std::string* bytes(const armod::Library& l, const std::string& name);
    void trim(bool small, size_t most);
    void run();

    render::Canvas& canvas_;
    std::shared_ptr<const armod::Library> mods_;
    bool at_once_ = false;
    uint64_t frame_ = 0;
    int unseen_ = 0;                    // tick()s since the last begin()
    std::map<std::string, Pic> pics_;   // by size and name; the drawing thread's
    std::mutex mu_;                     // jobs_, done_, quit_
    std::condition_variable wake_;
    std::vector<Job> jobs_;
    struct Done { std::string key; int w, h; std::vector<uint32_t> px; uint64_t gen; };
    std::vector<Done> done_;
    uint64_t gen_ = 1;
    bool quit_ = false;
    std::thread thread_;
};
