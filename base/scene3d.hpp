#pragma once
// Models that stay on the graphics chip, and the list of what is drawn of them over one picture: what, where, how
// turned. Plain figures and nothing else: no drawing API here, nor anything of the AR's. Whoever has something to
// show makes its models once and sends a List each picture (today ar/sky_rock and ar/canyon; it is laid out so that
// a mod's own process can fill one); render/scene3d_gles draws it, with the lens in the vertex shader and a depth buffer.
//
// World axes are the sender's (the AR's: north, east, down). All places in a List are from the eye on, so that single
// precision is enough wherever the world is. Long triangles have to be split when a model is made: the lens bends
// their edges, and the chip draws them straight (ar/stage does it for the AR).
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace scene3d {

constexpr float kLayerM = 0.08f;
constexpr float kNearM = 0.5f;                    // nearer to the eye than this nothing is drawn
// Something so far off, as the depth buffer has it: -1 at kNearM, 1 endlessly far.
inline float depth_of(double d) { return d > 1e-6 ? (float)(1 - 2 * kNearM / d) : -2.0f; }

struct Vertex {
    float p[3];
    int8_t n[4];                                  // the way it faces (x, y, z of 127); the fourth: lies on what is under it, as if so much nearer (kLayerM each)
    uint8_t c[4];                                 // its colour, not premultiplied, and how much it covers
    float k;                                      // how light it is there; where water runs, how far along it is
    float uv[2];                                  // in the texture; where water runs, how fast and which lane
};
struct LineVertex {                               // two of them at each end of a piece
    float p[3];
    int8_t along[4];                              // the way it goes; the fourth: -127 one side of the line, 127 the other
    int8_t n1[4], n2[4];                          // of the two faces it is between
};
struct Texture {
    int w = 0, h = 0;
    std::vector<uint8_t> rgba;                    // not premultiplied, rows from the top
    std::vector<float> real;                      // instead: figures as they are, four to a place (Draw::bones)
};
struct Skin { uint8_t j[4], w[4]; };              // the joints a corner hangs on, and how much on each, of 255

// A look of somebody's own (a mod's): two small functions, one for the shape and one for the colour, put into the
// program that has the lens. What may be in them is armod/shader's to say. Not changed once it was in a List.
struct Shader {
    Shader() : id(next()) {}
    Shader(const Shader&) = delete;
    Shader& operator=(const Shader&) = delete;
    const uint32_t id;
    std::string pixel, shape;                     // vec4 color(vec2 uv, vec3 normal, float time); vec3 shape(vec3 pos, vec3 normal, float time); either may be empty
    struct Value { std::string name; int n; };    // its own figures, one to three each, as they lie in Draw::value
    std::vector<Value> value;
    float reach = 0;                              // shape moves nothing farther than this, metres
    bool clear = false;                           // it is seen through where color says so
private:
    static uint32_t next() { static std::atomic<uint32_t> n{ 0 }; return ++n; }
};
using ShaderRef = std::shared_ptr<const Shader>;

struct Model {
    Model() : id(next()) {}
    Model(const Model&) = delete;
    Model& operator=(const Model&) = delete;
    const uint32_t id;                            // never used again: what is on the chip is known by it
    // Triangles, or lines. Not changed any more once it was in a List.
    std::vector<Vertex> v;
    std::vector<LineVertex> line;
    std::vector<Skin> skin;                       // none, or one for each of v
    std::vector<uint32_t> index;                  // three for each triangle, counter-clockwise from where it faces to
    Texture texture;                              // (w 0: none)
    // It is sent to the chip in pieces of this, one a picture: 35 ms for one of 14 MB on the goggles.
    static constexpr size_t kPieceBytes = 512 * 1024;
    size_t bytes() const { return v.size() * sizeof(Vertex) + skin.size() * sizeof(Skin) + line.size() * sizeof(LineVertex) + index.size() * sizeof(uint32_t); }
    int pictures() const { return (int)((bytes() + texture.rgba.size() + texture.real.size() * sizeof(float)) / kPieceBytes) + 4; }
private:
    static uint32_t next() { static std::atomic<uint32_t> n{ 0 }; return ++n; }
};
using ModelRef = std::shared_ptr<const Model>;

struct LineStyle {
    float c[3] = { 1, 1, 1 }, a = 0;              // a 0: not drawn
    float width_m = 0.05f, min_px = 1, max_px = 4;   // half its width, kept between so many pixels
    float farthest = 1e9f;                        // and not from farther than this
};

// One of many that are drawn together: the world's axes from its own with its size, and its place from the eye, by rows;
// its colour, how much it covers; which two rows of Draw::bones it stands between, and how far.
struct Each {
    float m[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };
    float c[4] = { 1, 1, 1, 1 };
    float frame[4] = { 0, 0, 0, 0 };
};

struct Draw {
    enum Pass : uint8_t {
        kSolid,                                   // it covers what is behind it, and what is nearer covers it
        kOn,                                      // lies on something solid (a path, a shadow): bias keeps it out of that
        kLines,
        kFading,                                  // solid, but seen through: over what is there already
        kPasses
    };
    ModelRef model;
    uint32_t first = 0, count = 0;                // of its index
    uint32_t lowest = 0, highest = 0;             // of the corners those are, where it is known: or the driver may look through them all for it (highest 0: not known)
    Pass pass = kSolid;
    bool both_sides = false, flows = false;       // flows: k and uv are a water's (Vertex)
    float at[3] = { 0, 0, 0 };                    // its origin, from the eye
    float turn[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };   // the world's axes from its own, by rows, its size with it
    float alpha = 1, tint[3] = { 1, 1, 1 };       // its own colours times this
    float bias = 0;                               // as if it were nearer by this part of the way
    bool fog = true;
    // A mod's (armod/scene): lit by a high sun as it is turned, the vertices' k with it; the texture's own alpha not
    // looked at (whole), or only for what is cut out of it (cut).
    bool sun = false, whole = false, cut = false;
    // Many of it in one go: so many of the list's each, and at, turn, alpha and tint count for nothing.
    uint32_t each = 0, many = 0;
    ModelRef image;                               // its texture is this one's
    ModelRef bones;                               // for a model with a skin: joints side by side, three places each (rows of 3 x 4), a row a frame
    ShaderRef shader;
    float value[8] = {};                          // and its figures
    float gone_from = 1e9f, gone_by = 2e9f;       // it fades from so far, and is gone at so far
    LineStyle rim, inner;                         // a line between a face seen and one not seen; between two that are seen
    bool front_only = false, hard = false;        // a line alight only where the front is; with hard edges
    bool still = false;                           // the front does nothing to it. (In List::soon_as: front_only says that its program is the one with a front.)
};

struct List {
    bool any = false;                             // there is something in it
    // The camera: its axes from the world's by rows, and the lens (ar/lens.hpp's fisheye).
    float cam[9] = {};
    float w = 0, h = 0, f = 0, cx = 0, cy = 0, k1 = 0, k2 = 0, most = 0;
    float add = 0.5f;                             // light covers this much of its brightness
    float time = 0;                               // seconds, for what runs: from 0 to kWrapS and again
    static constexpr double kWrapS = 3141.592653589793;   // (whole turns of all that runs)
    // Very near, more of the picture is seen through everything.
    float near_a = 0.3f, near_from = 0.6f, near_by = 3.6f;
    struct Fog { float c[3] = { 0, 0, 0 }, from = 0, span = 1, most = 0; } fog;
    struct Thin { float from = 0, span = 1, most = 0; } thin;   // the farther, the more of the picture is seen through it
    struct Spot { float at[3] = { 0, 0, 0 }, c[3] = { 0, 0, 0 }, k = 0, most = 0, full = 1.4f, span = 9; } spot;   // a place in another colour for a moment
    struct Front {                                // the world is just coming up behind this (ar/draw.hpp's Front)
        bool on = false;
        float o[3] = { 0, 0, 0 }, n[3] = { 1, 0, 0 }, light[3] = { 1, 1, 1 };
        float at = 0, lean = 1, foot = 0, soft = 8, slow = 0, rise = 2, by = 8, free = 25;
    } front;
    // Not drawn yet, but it will be: sent to the chip meanwhile, a large one or a few small ones a picture, after what the chip needs itself, which
    // takes so many pictures.
    static constexpr int kSoonMore = 7;
    std::vector<ModelRef> soon;
    std::vector<Draw> soon_as;                    // and what is drawn like these needs its program: one a picture, before the models
    bool mods = false;                            // (they are a mod's, and soon_as says which programs that takes)
    std::vector<Each> each;
    std::vector<Draw> draw;                       // drawn pass by pass, and in a pass in this order
    // What is another shape in every picture: triangles worked out already, x, y in the picture, then the premultiplied
    // r, g, b, a; and their depth (depth_of). Solid ones, and after everything those only to be seen through.
    struct Loose { const float* v = nullptr; const float* z = nullptr; int n = 0; } solid, clear;

    void reset() { any = false; draw.clear(); each.clear(); soon.clear(); soon_as.clear(); solid = clear = Loose(); front.on = false; mods = false; spot.k = 0; }
    size_t triangles() const {
        size_t n = (size_t)(solid.n + clear.n);
        for (const Draw& d : draw) n += (size_t)d.count * (d.many ? d.many : 1);
        return n / 3;
    }
};

}  // namespace scene3d
