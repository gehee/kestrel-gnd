#pragma once
// What of the AR the graphics chip draws from models it keeps (base/scene3d): the list for one picture, and
// how a world's models are made. A pen with a stage (Pen::stage) has them; without one all is drawn as before, every
// triangle worked out on the processor.
//
// What stays as it is - rock, trees, houses - is cut into Parts once. What is another shape in every picture is drawn
// with a pen onto solid or clear: worked out as ever, but with its depth, so that it stands among the rest.
#include <chrono>
#include <memory>
#include <vector>

#include "ar/draw.hpp"
#include "base/scene3d.hpp"

namespace ar {

// A model in parts, each of them there in several finenesses: the chip draws straight what the lens bends, so the
// nearer a part is the shorter its edges have to be. An edge is halved by its own length alone: the parts on both
// sides of it do the same.
class Parts {
public:
    static constexpr int kLevels = 3;
    static constexpr double kEdgeM[kLevels] = { 4.8, 2.4, 1.2 };   // no edge is longer than this
    static constexpr double kBend = 0.34;         // nor than this part of the way to it (as solid.hpp cuts them)
    static constexpr int kNot = -1;
    static int level(double nearest) { for (int i = 0; i < kLevels - 1; i++) if (kEdgeM[i] <= kBend * nearest) return i; return kLevels - 1; }

    explicit Parts(const Vec3& origin) : o_(origin) { for (auto& m : model_) m = std::make_shared<scene3d::Model>(); }
    struct Look { Rgb c; float a = 1; const float* k = nullptr; const float (*uv)[2] = nullptr; int layer = 0; };
    // It is made in rounds, all of its parts in each: the coarse ones first, which is a small part of the work, and all
    // is drawn with those until the finest is there as well (finest()).
    static constexpr int kRounds = 2;
    static int from(int round) { return round ? kLevels - 1 : 0; }
    static int to(int round) { return round ? kLevels : kLevels - 1; }
    void round(int r) { round_ = r; at_ = -1; }
    int next();                                   // what is added from now on is another part (its number)
    // A flat shape that faces along normal; most: its edges no longer than this, at any distance.
    void shape(const Vec3* v, int n, const Vec3& normal, const Look& l, double most = 1e9);
    void finest(int level) { finest_ = level; if (level == kLevels - 1) { tmp_ = {}; mid_ = {}; mine_ = {}; cut_ = {}; } }   // made up to this: it can be drawn
    void close() { finest(kLevels - 1); }
    int parts() const { return (int)part_.size(); }
    // At each fineness a model of its own: a chip may work out every corner between the first and the last of a draw,
    // wanted or not (Panfrost's does), so those of the others must not be among them.
    scene3d::ModelRef ref(int level) const { return model_[level]; }
    void send(int round, std::vector<scene3d::ModelRef>* soon) const { for (int i = from(round); i < to(round); i++) if (!model_[i]->index.empty()) soon->push_back(model_[i]); }   // what of it is wanted next

    // Every part at its fineness (kNot: not drawn; it is, all the same, where that saves a call: seldom, and only where
    // nothing is lost by it - kHidden instead: it must not be), as d says otherwise.
    static constexpr int kHidden = -2;
    void draw(scene3d::List* l, const Vec3& eye, const int8_t* level, const scene3d::Draw& d) const;

private:
    struct Range { uint32_t first = 0, count = 0, lowest = 0, highest = 0; };   // (its corners are one after the other)
    struct Part { Range at[kLevels]; };
    uint32_t half(uint32_t a, uint32_t b);
    void cut(uint32_t a, uint32_t b, uint32_t c, double most, int deep);
    Vec3 o_;
    std::shared_ptr<scene3d::Model> model_[kLevels];
    std::vector<Part> part_;
    struct Mid { uint64_t edge; uint32_t at; };
    // Of the shape that is being cut: its corners, those halfway, each one's number in the model, and its triangles.
    std::vector<scene3d::Vertex> tmp_;
    std::vector<Mid> mid_;
    std::vector<uint32_t> mine_, cut_;
    int round_ = -1, at_ = -1, finest_ = -1;      // (round -1: all at once)
};

// Edges as a model of lines, in parts.
class Lines {
public:
    explicit Lines(const Vec3& origin) : o_(origin), model_(std::make_shared<scene3d::Model>()) {}
    void next() { part_.push_back((uint32_t)model_->index.size()); }
    void edge(const Vec3& a, const Vec3& b, const Vec3& face1, const Vec3& face2, double most);
    scene3d::ModelRef ref() const { return model_; }
    // wanted: a byte for each part (null: all of them).
    void draw(scene3d::List* l, const Vec3& eye, scene3d::Draw d, const uint8_t* wanted = nullptr) const;
private:
    Vec3 o_;
    std::shared_ptr<scene3d::Model> model_;
    std::vector<uint32_t> part_;                  // where each begins
};

// How far a world's models are: worked out a little in each picture, then sent to the chip one by one; until that is
// done it is drawn as without them, and never is all of the work in one picture.
class Making {
public:
    bool ready() const { return sent_ > wait_; }
    // more: does the next piece of the work, false when there is none. ms: for so long now.
    template <class F> bool work(double ms, F&& more) {
        const auto till = std::chrono::steady_clock::now() + std::chrono::duration<double, std::milli>(ms);
        while (!made_ && std::chrono::steady_clock::now() < till) made_ = !more();
        return made_;
    }
    void sending(const std::vector<scene3d::ModelRef>& soon, int programs = scene3d::List::kSoonMore) {
        wait_ = programs;
        for (const auto& m : soon) wait_ += m->pictures();
        sent_++;
    }   // each picture, once it is made
private:
    bool made_ = false;
    int wait_ = 1 << 30, sent_ = 0;
};

class Stage {
public:
    Stage() { solid.deep = clear.deep = true; }
    bool on = false;                              // what draws the scene can draw models
    mutable scene3d::List list;                   // (whole() puts in where the meshes are)
    Mesh2D solid, clear;                          // (their pens: Pen::onto)

    void reset() { list.reset(); solid.clear(); clear.clear(); }
    bool any() const { return !list.draw.empty() || !solid.z.empty() || !clear.z.empty(); }   // is there something to see
    void look(const Pen& pen, double t);          // it is drawn as this pen sees it: once a picture, before anything is
    // The list to be drawn, with what is in the meshes.
    const scene3d::List& whole() const {
        list.solid = { solid.v.data(), solid.z.data(), (int)solid.z.size() };
        list.clear = { clear.v.data(), clear.z.data(), (int)clear.z.size() };
        return list;
    }
};

inline void put3(float* o, const Vec3& v) { o[0] = (float)v.x; o[1] = (float)v.y; o[2] = (float)v.z; }
inline void put3(float* o, const Rgb& c) { o[0] = c.r; o[1] = c.g; o[2] = c.b; }

}  // namespace ar
