#pragma once
// The AR's triangles (ar/draw.hpp's Mesh2D: x, y, premultiplied r, g, b, a) drawn by the processor, for a screen whose
// chip has no graphics: the DJI Goggles 3. Out comes what their layer over the video takes: 0xAARRGGBB with straight
// alpha, the HUD on top.
//
// What makes it quick:
//  - it is drawn at half the screen's width and height and enlarged, smoothly, where there is something;
//  - the picture is cut into bands that stay in the cache, and into tiles of 16 x 16 screen pixels: a tile that nothing
//    touches, and nothing touched before, costs nothing (the middle of a ring is one);
//  - a strip of light is one colour that gets weaker across it: one figure a pixel to work out, not four;
//  - it writes into the screen's own buffers, each of which it knows the state of. There is no picture to copy.
//
// 64-bit ARM only. Drawn from one thread; the others are its own.
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "base/soft_tri.hpp"

namespace render {

class SoftMesh {
public:
    static constexpr int kBuffers = 3;             // of the screen's, at most
    static constexpr int kTile = 8;                // drawn pixels; twice that on the screen
    static constexpr int kMostW = 1920, kMostH = 1088;

    // The screen's size, even both; threads: 1 is the caller's alone.
    SoftMesh(int w, int h, int threads);
    ~SoftMesh();
    SoftMesh(const SoftMesh&) = delete;
    SoftMesh& operator=(const SoftMesh&) = delete;

    int width() const { return w_ / 2; }           // what the triangles' places count in
    int height() const { return h_ / 2; }

    // The HUD, w x h, straight alpha, or nullptr: it is looked at while drawing, so it has to stay. Changed within this
    // part of it since the last call (all of it: with a new one).
    void set_hud(const uint32_t* px);
    void hud_changed(int x, int y, int w, int h);

    // v: n vertices of 6 floats, three to a triangle, the later ones over the earlier. out: the screen's buffer number
    // `buffer`, w x h: the same one each time it has that number. Returns how many tiles were written.
    int draw(const float* v, int n, uint32_t* out, int buffer) { return draw(nullptr, 0, v, n, out, buffer); }
    // The same, with n_models triangles of models under them (armod/scene's draw_soft), the later ones over the earlier.
    // A model's texture is kept, smaller copies with it, until it was not drawn for a while: it may be gone in between.
    int draw(const scene3d::SoftTri* models, int n_models, const float* v, int n, uint32_t* out, int buffer);
    void forget(int buffer);                       // another has written to it: all of it is written next time

private:
    using Tiles = unsigned __int128;               // a row of them, the first is bit 0
    static constexpr int kRows = 2 * kTile;        // of a band
    static constexpr int kPad = 8;                 // drawn pixels beside a row, to write four at a time
    static constexpr int kBands = (kMostH / 2 + kRows - 1) / kRows, kTileRows = kBands * 2;

    struct Picture {                               // a model's texture, and each half the size of the one before
        struct Level { int w, h; std::vector<uint32_t> px; };   // 0xAARRGGBB, premultiplied
        std::vector<Level> level;
        bool again = false;                        // it goes on past its edges
        unsigned seen = 0;                         // the last picture it was in
    };
    struct Tri {
        enum Kind : uint8_t { kFlat, kLight, kFull, kPicture };
        float x[3], y[3];                          // from the top down
        float whole, side[2];                      // across for each row down: the long side, the two short ones
        int16_t y0, y1;                            // its rows
        Kind kind;
        uint32_t colour;                           // kFlat, kLight: premultiplied
        float k, kx, ky;                           // kLight: how much of it, 0..255 at the corner, and its slopes
        float c[4], cx[4], cy[4];                  // kFull: b g r a the same; kPicture: the first two, where in it, in its pixels
        const Picture::Level* from;                // kPicture
        bool again;
    };
    struct Work;                                   // one thread's band

    static bool place(const float (&x)[3], const float (&y)[3], int w, int h, Tri* t, float* area);
    static void sides(const float (&x)[3], const float (&y)[3], Tri* t);
    bool set(const float* v, Tri* t) const;
    bool set(const scene3d::SoftTri& s, Tri* t);
    void bin(const Tri& t);
    const Picture& picture(const scene3d::Model& m, bool whole);
    void bands();
    void band(int b, Work* w);
    template <class Span> void rows(const Tri& t, int top, int foot, Work* w, Span span) const;
    void tiles_out(int tile_row, int from, int to, const Work& w, bool lit) const;
    void worker();

    int w_, h_, tiles_;
    const uint32_t* hud_ = nullptr;
    Tiles hud_has_[kTileRows] = {};                // something of the HUD is in it
    Tiles lit_[kBuffers][kTileRows] = {};          // in this buffer, something of the AR is
    Tiles due_[kBuffers][kTileRows] = {};          // and this is not as it should be
    std::vector<Tri> tri_;
    std::map<std::pair<uint32_t, bool>, std::unique_ptr<Picture>> picture_;   // by the model's id
    const Picture* last_picture_ = nullptr;
    std::pair<uint32_t, bool> last_id_;
    unsigned count_ = 0;
    std::vector<uint32_t> bin_[kBands];
    uint32_t* out_ = nullptr;
    int buffer_ = 0;
    std::atomic<int> next_{ 0 }, written_{ 0 };

    std::vector<std::thread> thread_;
    std::mutex mu_;
    std::condition_variable go_, done_;
    unsigned turn_ = 0;
    int busy_ = 0;
    bool quit_ = false;
};

}  // namespace render
