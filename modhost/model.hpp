#pragma once
// A mod's model and picture files read into plain corners and pixels. This runs in the mod's own box and never in
// the goggles' program: a file made to break its reader breaks only the mod.
#include <cstdint>
#include <string>
#include <vector>

#include "armod/scene_skin.hpp"
#include "armod/scene_wire.hpp"

namespace modhost {

struct Image {
    int w = 0, h = 0;
    std::vector<uint8_t> rgba;                         // rows from the top, not premultiplied
};
struct Part {                                          // what is drawn in one go: one material
    int image = -1;                                    // of Model::image; -1: none
    uint32_t flags = 0;                                // wire::PartFlags
    std::vector<armod::wire::Vertex> v;
    std::vector<uint32_t> index;
    // Of a model that moves: what each corner hangs on, and where it is while it stands (v has it in its joints' own axes).
    std::vector<armod::wire::Skin> skin;
    struct At { float p[3]; };
    std::vector<At> rest;
};
// An object named gate_... or hit_... in the file: not drawn, but an opening to fly through, or something solid.
struct Hull { std::string name; bool gate; std::vector<float> corner; };   // three corners for each triangle
struct Clip { std::string name; double seconds; armod::wire::Clip at; };
struct Model {
    std::vector<Image> image;
    std::vector<Part> level[armod::wire::kLevels];     // the same shape with ever shorter edges; empty: as the one before
    float lo[3] = { 0, 0, 0 }, hi[3] = { 0, 0, 0 };    // the corners of the box it fits into
    size_t triangles = 0;
    int joints = 0;                                    // 0: it does not move
    std::vector<float> frames;                         // the joints' matrices, frame by frame (armod/scene_skin); the first: as it stands
    std::vector<Clip> clip;
    std::vector<Hull> hull;
    std::vector<std::string> notes;                    // left out, but not wrong
};

constexpr size_t kMostHulls = 64, kMostHullTriangles = 4000;
constexpr size_t kMostTriangles = 30000;               // a model's: all that is drawn of a mod's in one picture (armod/scene)

// A .png or .jpg. Larger than wire::kMostSide, or a side that is no power of two: made smaller, to one that is.
bool read_image(const uint8_t* p, size_t n, Image* out, std::string* why);
// A .glb (glTF 2.0, one file): its triangles as they stand in the file, in the goggles' axes.
bool read_glb(const uint8_t* p, size_t n, Model* out, std::string* why);
// A picture as a model: a card one metre high, upright, its middle at 0, seen from both sides.
void card(Image&& image, Model* out);
// The lens bends straight edges, and the chip draws them straight: the same model with its long edges cut.
void make_levels(Model* m);

}  // namespace modhost
