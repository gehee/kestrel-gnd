#pragma once
// What a mod of its own process (modhost/) has put into the world, on the goggles' side: its models as it sent them,
// and its newest list of what is where. Where things are and how much of the view they cover is the mod's to say (a mod
// is looked at before it is listed). What is held to here is that nothing it sends does harm:
//  - a list is copied first, and only the copy looked at; a figure that is none, or too large, leaves its thing out;
//  - no more triangles than the graphics chip has time for: the farthest are left out.
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "ar/draw.hpp"
#include "ar/scene.hpp"
#include "ar/stage.hpp"
#include "armod/scene_skin.hpp"
#include "armod/scene_wire.hpp"
#include "armod/shader.hpp"
#include "base/scene3d.hpp"
#include "motion/quat.hpp"

namespace armod {

class ModScene {
public:
    static constexpr size_t kMostBytes = 64u << 20;        // of models and pictures, all together
    static constexpr int kMostTriangles = 30000;           // a picture (measured: about 4 ms on the VRX Pro)
    static inline int flat_triangles = 8000;               // with no graphics chip that can: the processor has other work (the checker's has not)
    static constexpr int kMostDraws = 150;                 // pieces of one material each (measured on the VRX Pro: 0.03 ms of the processor for each); things of one model are drawn in one
    static constexpr double kShaderMs = 4;                 // what the mods' own shaders may take of a picture: what is over it is drawn without, the farthest first
    static constexpr double kCarryS = 0.25;                // a list so late still moves on; after that things stand

    struct Part {
        int level = 0, image = -1;
        uint32_t flags = 0;
        std::vector<wire::Vertex> v;
        std::vector<uint32_t> index;
        std::vector<wire::Skin> skin;                      // (of a model that moves)
    };
    using Image = scene3d::Texture;
    struct Model {
        bool done = false;
        std::vector<Image> image;                          // (until it is done: then each is with its triangles, in chip)
        std::vector<Part> part;
        // For the graphics chip: a model of its own for each picture, and one for what has none; every part of it in
        // every fineness, one after the other.
        std::vector<std::shared_ptr<scene3d::Model>> chip;
        struct Range { int chip; uint32_t first, count, lowest, highest; };
        std::vector<Range> range;                          // of each part
        scene3d::ModelRef image_of;                        // (a shape made in flight: its picture is this one's)
        mutable std::shared_ptr<scene3d::Model> edges;     // its triangles' sides as lines, each once: made when it is about to come up (kEdges)
        const Image* picture(int i) const { return image_of ? &image_of->texture : i < 0 || part.empty() ? nullptr : &chip[(size_t)i + 1]->texture; }
        int pictures() const { return (int)chip.size() - 1; }
        int levels = 1, triangles[wire::kLevels] = { 0, 0, 0 };
        float edge[wire::kLevels] = { 0, 0, 0 };           // the longest of each fineness
        ar::Vec3 middle;                                   // of the ball it fits into,
        double radius = 0;
        struct Spot { ar::Vec3 p, n; float area; int joint = -1; };        // so much of its skin, each: how much of the picture it covers
        std::vector<Spot> spot;
        bool both = false, mesh = false;                   // mesh: a shape made in flight, and it may be another one in the next picture
        size_t bytes = 0;
        // One that moves: its joints' places, frame by frame (armod/scene_skin; the first: as it stands), and what it can play.
        int joints = 0, frames = 0;
        std::shared_ptr<scene3d::Model> bones;
        std::vector<wire::Clip> clip;
        const float* frame() const { return bones->texture.real.data(); }
    };
    struct Look { scene3d::ShaderRef shader; scene3d::ModelRef image; double ns = 0; };   // ns: for a place in the picture
    // One thing as it is drawn in this picture.
    struct Placed {
        const Model* model = nullptr;
        uint32_t id = 0, model_id = 0;
        int level = 0;
        ar::Vec3 pos;
        motion::Quat turn;
        double size = 1, dist = 0;
        float alpha = 1, tint[3] = { 1, 1, 1 };
        bool target = false;
        int frame[2] = { 0, 0 };                           // between which it is, and how far
        float mix = 0;
        const Look* look = nullptr;
        const float* value = nullptr;
        bool rising = false, edges = false;                // the front is going over it; and lights its edges
    };

    ModScene();
    ~ModScene();
    ModScene(const ModScene&) = delete;
    ModScene& operator=(const ModScene&) = delete;

    int memory() const { return fd_; }                     // for the mod's process; -1: there is none to be had
    // A piece of a model, from the window: "image 1 0 256 256", "part 1 0 -1 3 24 36", "done 1". False: it is not
    // taken, and the mod is ended (why).
    bool take_piece(const std::string& what, std::string* why);
    // The newest list, if there is another. In every picture that is flown.
    void take(double t);
    void clear() { item_.clear(); }         // nothing is up (the mod's next list is another matter)
    void hide(bool on) { hidden_ = on; }
    bool hidden() const { return hidden_; }

    // No model comes any more: they are sent to the graphics chip from now on.
    void complete() { complete_ = true; }
    // In every picture, flown or not: with a stage (Pen::stage) as models of the chip's, else worked out here.
    void draw(double t, const ar::Pen& pen, bool flying) const;
    // What is drawn at t, seen by pen: the nearest first.
    const std::vector<Placed>& place(double t, const ar::Pen& pen, int most = kMostTriangles) const;
    void draw_chip(const std::vector<Placed>& all, const ar::Pen& pen) const;
    // The same as triangles worked out here, for what has no models on a graphics chip (the kit's checker, tests).
    void draw_flat(const std::vector<Placed>& all, const ar::Pen& pen) const;
    // And for a processor that draws them with their textures (render/soft_mesh): far fewer triangles.
    void draw_soft(const std::vector<Placed>& all, const ar::Pen& pen, std::vector<scene3d::SoftTri>* out) const;
    int targets(ar::Vec3* out, int max, bool arrows = false) const;   // arrows: only those with an arrow to them
    // The words over its things, at t: the nearest first, as many as a picture has room for.
    void labels(double t, const ar::Pen& pen, ar::Scene* out) const;

    int count() const { return (int)item_.size(); }
    int copies() const { return (int)crowd_.size(); }
    int plain() const { return plain_; }                   // of the last picture: things drawn without their shader, for the time it takes
    const std::string& failed() const { return failed_; }  // a shader the graphics chip does not take: the mod is ended with this
    int refused() const { return refused_; }               // things left out for their figures
    int left_out() const { return left_out_; }             // and in the last picture, for being too many
    size_t bytes() const { return bytes_; }
    // How much of the picture last placed is behind the things, 0 to 1; middle: of its middle quarter. (The checker's: it takes a while.)
    double cover(const ar::Pen& pen, double* middle) const { return covered(placed_, pen, middle); }
    const std::map<uint32_t, Model>& models() const { return model_; }
    const std::map<uint32_t, Look>& looks() const { return look_; }

    // The light a side has that faces along n, in the world: a high sun, and the sky.
    static float light(const ar::Vec3& n);
    // The goggles' own check of one thing's figures; and what is in the common memory (tests write to it).
    static bool sane(wire::Item* i);
    static bool sane(wire::Front* f);
    bool rising() const { return front_.on; }              // something is just coming up
    wire::Shared* shared() { return shared_; }

private:
    bool finish(Model* m, std::string* why);               // all of it is there: what is to be known of it, and what goes to the chip
    ar::Vec3 stands(const Model& m, const Part& p, size_t i, const Placed* at, ar::Vec3* n = nullptr) const;
    bool ready(std::vector<scene3d::ModelRef>* models, std::vector<scene3d::Draw>* as) const;
    ar::Front front_at(double t, const ar::Vec3& eye) const;   // where the front is
    bool make_edges(const Model& m) const;
    double covered(const std::vector<Placed>& all, const ar::Pen& pen, double* middle) const;

    int fd_ = -1;
    wire::Shared* shared_ = nullptr;
    std::map<uint32_t, Model> model_;
    size_t bytes_ = 0;
    uint32_t seen_ = 0;
    double list_t_ = 0;
    bool hidden_ = false, complete_ = false;
    mutable ar::Making sent_;
    std::vector<wire::Item> item_;
    std::vector<wire::Item> copy_;
    std::vector<wire::Copy> crowd_, crowd_copy_;
    wire::Front front_{};
    bool wants_front_ = false;                             // its script has one somewhere: the programs for it are made on the ground
    mutable std::vector<scene3d::ModelRef> ahead_;         // of what rises, what is not drawn yet: it goes to the chip meanwhile
    std::map<uint32_t, Look> look_;
    mutable ShaderTrial trial_;
    mutable std::string failed_;
    mutable int plain_ = 0;
    mutable double drawn_t_ = 0;
    size_t mesh_bytes_ = 0;                                // taken in flight in this picture, or since mesh_since_
    double mesh_since_ = -1e9;
    int refused_ = 0;
    mutable std::vector<Placed> placed_;
    mutable int left_out_ = 0;
};

}  // namespace armod
