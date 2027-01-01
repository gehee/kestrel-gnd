#pragma once
// A scene3d::List on the GPU: its models kept in buffers for as long as somebody holds them, the lens in the vertex
// shader (ar/draw.hpp's Pen::corner, in the same terms), what is in front sorted out by a depth buffer.
#include <GLES2/gl2.h>

#include <map>
#include <memory>
#include <string>

#include "base/scene3d.hpp"

namespace render {

class Scene3dGles {
public:
    ~Scene3dGles();
    // mvp: from the picture's pixels to the frame (CanvasGles::triangles'). The frame must have a depth buffer; what is
    // drawn before this lies under all of it. It leaves its own program bound, no buffer, and no vertex array on.
    // clear: something is in the depth buffer already.
    void draw(const scene3d::List& l, const float* mvp, bool clear = true);
    static bool frame_has_depth();
    size_t bytes() const { return bytes_; }       // of models, on the chip
    int failed() const { return failed_; }        // programs that could not be built (the log says why)
    static std::string said;                      // the last of them: what the driver has to say about it

private:
    enum { kWave = 1, kTexture = 2, kFlow = 4, kLine = 8, kLoose = 16, kSun = 32, kCut = 64, kMany = 128, kSkin = 256, kKinds = 512 };
    struct Program { GLuint id = 0; bool tried = false; uint32_t set = 0; std::weak_ptr<const scene3d::Shader> shader; std::map<const char*, GLint> at; };
    struct Kept { std::weak_ptr<const scene3d::Model> model; GLuint vbo = 0, ibo = 0, tex = 0; size_t bytes = 0, sent = 0; int rows = 0; bool whole = false; };   // rows: of its texture
    static int kind_of(const scene3d::Draw& d, bool front);
    static uint64_t key_of(int kind, const scene3d::Shader* s) { return (s ? (uint64_t)s->id * kKinds : 0) + (uint64_t)kind; }
    Program& use(int kind, const scene3d::ShaderRef& s = nullptr);
    void ask();
    GLint u(Program& p, const char* name);
    const Kept& keep(const scene3d::ModelRef& m, bool piece = false);
    void drop(Kept& k);
    void common(Program& p, const scene3d::List& l, const float* mvp);
    void loose(const scene3d::List::Loose& s, const scene3d::List& l, const float* mvp);
    std::map<uint64_t, Program> program_;
    using DrawRange = void (*)(GLenum, GLuint, GLuint, GLsizei, GLenum, const void*);
    using Discard = void (*)(GLenum, GLsizei, const GLenum*);
    using DrawMany = void (*)(GLenum, GLsizei, GLenum, const void*, GLsizei);
    using Divisor = void (*)(GLuint, GLuint);
    DrawRange ranged_ = nullptr;
    DrawMany many_ = nullptr;
    Divisor divisor_ = nullptr;
    GLuint each_ = 0, white_ = 0;
    uint32_t turn_ = 0, sending_ = 0;             // (sending_: so often something was sent to the chip)
    int failed_ = 0;
    bool three_ = false;                          // GLES 3
    Discard discard_ = nullptr;
    bool asked_ = false;
    std::map<uint32_t, Kept> kept_;
    size_t bytes_ = 0;
};

}  // namespace render
