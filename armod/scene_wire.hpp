#pragma once
// The piece of memory a mod's own process (modhost/) and the goggles have in common: what the mod made of its model
// and picture files, a piece at a time, and for each picture the list of what is where. Plain figures only.
//
// Nothing in it is believed (armod/scene): the mod can write to it at any moment. The goggles take a copy, and
// look at the copy alone.
//
// Axes: metres from the take-off, x north, y east, z down (the goggles' own; modhost turns the script's into them).
// A model's own: x the way it faces, y to its right, z down.
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace armod {
namespace wire {

constexpr uint32_t kMagic = 0x6b6d7334;                // "4smk"
constexpr int kMostItems = 1000, kSlots = 3;
constexpr int kMostModels = 128, kMostImages = 128, kMostParts = 64, kLevels = 3;
constexpr int kMostSide = 1024;                        // a texture's
constexpr size_t kWindow = 4u << 20;                   // one piece: a texture's pixels, or a part's corners
constexpr uint32_t kMostCorners = 60000, kMostIndex = 360000;   // of a part (they fit into it)
constexpr int kMostCopies = 2000;                      // of all crowds together (scene.many)
constexpr int kMostJoints = 64, kMostFrames = 1024, kMostClips = 32;
constexpr double kFramesS = 30;                        // an animation is kept as so many places of its joints a second
constexpr uint32_t kMostMesh = 3000;                   // triangles of a shape made in flight
constexpr size_t kMeshBytes = 320u << 10;              // of such shapes in one picture: the first may be larger, the next has to wait
constexpr int kMostShaders = 16, kValues = 8;          // a shader's own figures
constexpr int kLabel = 32;
constexpr size_t kShaderText = 16u << 10;              // each of its two texts

struct Vertex {
    float p[3];
    int8_t n[4];                                       // the way it faces, of 127
    uint8_t c[4];                                      // red, green, blue, how much it covers
    float uv[2];
};
static_assert(sizeof(Vertex) == 28, "both sides have it so");
struct Skin { uint8_t j[4], w[4]; };                   // the joints a corner hangs on, and how much on each (of 255)
static_assert(kMostCorners * (sizeof(Vertex) + sizeof(Skin)) + kMostIndex * 4 <= kWindow, "a part fits into the window");
struct Clip { uint32_t first, count; };                // which of the frames
static_assert(size_t(kMostJoints) * kMostFrames * 48 + kMostClips * sizeof(Clip) <= kWindow, "so do a model's animations");

enum PartFlags { kBlend = 1, kMask = 2, kBothSides = 4, kUnlit = 8, kSkinned = 16, kPartFlags = 31 };   // (kSkinned: a Skin for each corner, after the triangles)
enum ItemFlags { kTarget = 1, kFacesYou = 2, kLoop = 4, kInView = 8, kDot = 16, kRises = 32, kEdges = 64, kItemFlags = 127 };   // kRises: it comes up behind the front (Front); kEdges: with its edges alight there
// kDot: a target on the map alone, with no arrow to it. kInView: its places are the camera's: x ahead, y to the right, z down

struct Item {                                          // one thing in the picture
    uint32_t id, model, flags;                         // its own number for as long as it is there; models from 1
    float pos[3], turn[4];                             // where, and how turned (w, x, y, z)
    float vel[3], spin[3];                             // how fast it moves, m/s, and turns (radians a second about the world's axes)
    float size, alpha, tint[3];
    uint32_t shader;                                   // from 1; 0: drawn as the goggles draw
    uint32_t clip;                                     // what it plays, from 1; 0: it stands
    float clip_at, clip_rate;                          // how far into it at the list's time, seconds, and how fast it goes on
    uint32_t first, many;                              // many: a crowd, of so many of the slot's copies (its own pos and turn count for nothing)
    float value[kValues];                              // its shader's figures
    char label[kLabel];                                // words over it, in the goggles' own letters; "": none
    float label_tint[3], label_alpha, label_px;        // its colour, how much of it covers, and how high it is, pixels at 1080p
};
static_assert(sizeof(Item) == 192, "both sides have it so");

struct Copy {                                          // one of a crowd
    float pos[3], vel[3];
    int16_t turn[4];                                   // w, x, y, z of 32767
    float size, clip_at;                               // times the crowd's; so much farther into what it plays
    uint8_t tint[4];                                   // of 64 (to 4 times as bright), and how much it covers, of 255
};
static_assert(sizeof(Copy) == 44, "both sides have it so");

struct Front {                                         // what is marked so (kRises) is just coming up behind this (ar/draw.hpp's Front)
    uint32_t on;
    float o[3], n[3];                                  // it goes along n, from o
    float at, speed;                                   // so far at the list's time, and how fast it goes on
    float lean, foot;                                  // so much later for each metre over the foot (a z)
    float soft, slow, by, free;                        // so long is its slope; and so much longer nearer to the quad than by, gone at free
    float rise;                                        // from so far below what is behind it comes up
    float light[3];
};
static_assert(sizeof(Front) == 76, "both sides have it so");

struct Slot {
    double t;                                          // the time its places are of
    uint32_t n, copies;
    Front front;
    uint32_t pad;
    Item item[kMostItems];
    Copy copy[kMostCopies];
};

struct Shared {
    uint32_t magic, pad;
    std::atomic<uint32_t> newest;                      // so many lists were finished; the last is slot[(newest - 1) % kSlots]
    uint32_t pad2;
    Slot slot[kSlots];
    alignas(64) uint8_t window[kWindow];
};
static_assert(std::atomic<uint32_t>::is_always_lock_free, "two processes share it");

}  // namespace wire
}  // namespace armod
