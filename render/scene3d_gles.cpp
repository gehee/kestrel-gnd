#include "render/scene3d_gles.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>

#include <EGL/egl.h>

namespace render {

using scene3d::Draw;
using scene3d::LineVertex;
using scene3d::List;
using scene3d::Vertex;

namespace {

// The lens, and what every corner goes through on its way there. "c" is from the eye in the camera's axes: x right,
// y down, z out of the lens. A corner that cannot be drawn gets a depth past the farthest: the chip leaves that part out.
const char* const kCommon = R"(
precision highp float;
uniform mat4 mvp;
uniform mat3 cam;
uniform vec4 lens;    // f, cx, cy, the farthest off the axis (radians)
uniform vec2 bend;    // k1, k2
uniform float nearest;
vec2 in_picture(vec3 c, out float th) {
    float r = length(c.xy);
    th = atan(r, c.z);
    float t2 = th * th, k = r < 1e-6 ? 0.0 : lens.x * th * (1.0 + t2 * (bend.x + t2 * bend.y)) / r;
    return lens.yz + c.xy * k;
}
vec4 placed(vec2 uv, float th, float d) {
    vec4 o = mvp * vec4(uv, 0.0, 1.0);
    o.z = (th > lens.w ? 1.5 : 1.0 - 2.0 * nearest / max(d, 1e-3)) * o.w;
    return o;
}
float ease(float x) { x = clamp(x, 0.0, 1.0); return x * x * (3.0 - 2.0 * x); }
#ifdef WAVE
uniform vec3 fo, fn;
uniform vec4 f1;      // at, lean, foot, soft
uniform vec4 f2;      // slow, rise, by, free
uniform vec3 light;
void front(inout vec3 p, out float seen, out float glow) {
    float passed = f1.x - dot(p - fo, fn) - f1.y * (f1.z - p.z);
    float slope = f1.w + f2.x * clamp((f2.w - length(p)) / (f2.w - f2.z), 0.0, 1.0);
    seen = ease(passed / slope);
    float x = passed / f1.w;
    glow = x <= 0.0 || x >= 1.6 ? 0.0 : x < 0.3 ? ease(x / 0.3) : 1.0 - ease((x - 0.3) / 1.3);
    p.z += f2.y * (1.0 - ease(x));
}
#endif
)";

const char* const kSolidVertex = R"(
attribute vec3 pos;
attribute vec4 col;
attribute float lit;
attribute vec2 uv;
attribute vec4 nrm;
#ifdef MANY
attribute vec4 e0, e1, e2, e3;                    // (scene3d::Each)
#define TINT e3.rgb
#define COVER e3.a
#define AT vec3(e0.w, e1.w, e2.w)
vec3 turned(vec3 v) { return vec3(dot(e0.xyz, v), dot(e1.xyz, v), dot(e2.xyz, v)); }
#else
uniform vec3 tint;
uniform mat3 turn;
uniform vec3 at;
#define TINT tint
#define COVER look.x
#define AT at
vec3 turned(vec3 v) { return turn * v; }
#endif
#ifdef SKIN
attribute vec4 joint, weight, e4;
uniform highp sampler2D bones;
uniform vec2 bonez;   // 1 / its width, 1 / its height
void hang(float j, float w, inout vec4 r0, inout vec4 r1, inout vec4 r2) {
    if (w <= 0.0) return;
    vec2 a = vec2((j * 3.0 + 0.5) * bonez.x, (e4.x + 0.5) * bonez.y), b = vec2(a.x, (e4.y + 0.5) * bonez.y), o = vec2(bonez.x, 0.0);
    r0 += w * mix(texture2DLod(bones, a, 0.0), texture2DLod(bones, b, 0.0), e4.z);
    r1 += w * mix(texture2DLod(bones, a + o, 0.0), texture2DLod(bones, b + o, 0.0), e4.z);
    r2 += w * mix(texture2DLod(bones, a + 2.0 * o, 0.0), texture2DLod(bones, b + 2.0 * o, 0.0), e4.z);
}
void stand(inout vec3 p, inout vec3 n) {
    vec4 r0 = vec4(0.0), r1 = vec4(0.0), r2 = vec4(0.0);
    hang(joint.x, weight.x, r0, r1, r2);
    hang(joint.y, weight.y, r0, r1, r2);
    hang(joint.z, weight.z, r0, r1, r2);
    hang(joint.w, weight.w, r0, r1, r2);
    p = vec3(dot(r0.xyz, p) + r0.w, dot(r1.xyz, p) + r1.w, dot(r2.xyz, p) + r2.w);
    n = vec3(dot(r0.xyz, n), dot(r1.xyz, n), dot(r2.xyz, n));
}
#endif
#ifdef SHAPE
uniform float reach;
#endif
uniform vec4 look;    // alpha, bias, fades from, gone by
uniform vec3 close;   // very near: covers this much, from here, all from here
uniform vec4 fog;     // from, 1 / span, most, on
uniform vec3 fogc;
uniform vec3 thin;    // from, 1 / span, most
uniform vec4 spot;    // where, how much
uniform vec4 spotc;   // its colour, the most
uniform vec2 spotw;   // full, 1 / span
uniform float time;
varying mediump vec4 v_col;
#ifdef TEXTURE
varying highp vec2 v_uv;
#endif
#ifdef CUSTOM
varying highp vec3 v_n, v_place;
#endif
void main() {
    vec3 own = pos, face = nrm.xyz;
#ifdef SKIN
    stand(own, face);
#endif
#ifdef CUSTOM
    // (a mod's functions have the script's axes: x to its right, y the way it faces, z up; metres)
    float size = max(length(vec3(e0.x, e1.x, e2.x)), 1e-6), fl = length(face);
    vec3 place = vec3(own.y, own.x, -own.z) * size;
#ifdef SHAPE
    vec3 to = shape(place, fl < 1e-6 ? vec3(0.0, 0.0, 1.0) : vec3(face.y, face.x, -face.z) / fl, time) - place;
    float tl = length(to);
    place += tl < 1e6 ? to * min(1.0, reach / max(tl, 1e-6)) : vec3(0.0);
    own = vec3(place.y, place.x, -place.z) / size;
#endif
    v_place = place;
    vec3 wn = turned(face);
    v_n = fl < 1e-6 ? vec3(0.0, 0.0, 1.0) : vec3(wn.y, wn.x, -wn.z) / max(length(wn), 1e-6);
#endif
    vec3 p = turned(own) + AT;
    float seen = 1.0, glow = 0.0;
#ifdef WAVE
    front(p, seen, glow);
#endif
    float d = length(p), th;
    vec2 q = in_picture(cam * p, th);
    gl_Position = placed(q, th, d * (1.0 - look.y) - max(nrm.w, 0.0) * LAYERS);
    vec3 c = mix(col.rgb * TINT, fogc, fog.w * fog.z * clamp((d - fog.x) * fog.y, 0.0, 1.0));
    c = mix(c, spotc.rgb, spot.w * clamp(spotw.x - length(p - spot.xyz) * spotw.y, 0.0, spotc.a));
#ifdef SUN
    vec3 n = turned(face);
    float nl = length(n);
    n = nl < 1e-6 ? vec3(0.0, 0.0, -1.0) : n / nl;
    if (dot(n, p) > 0.0) n = -n;                  // (the back of something thin)
    c *= 0.62 - 0.12 * n.z + 0.38 * max(0.0, dot(n, vec3(0.36, 0.28, -0.89)));   // (ModScene::light)
#endif
#ifdef FLOW
    float w = lit * 0.95 - time * uv.x + uv.y * 0.5;
    c = min(vec3(1.0), c * (1.0 + 0.15 * sin(w) + 0.08 * sin(w * 2.3 + uv.y)));
#else
    c = min(vec3(1.0), c * lit);
#endif
#ifdef WAVE
    c = mix(c, light, 0.75 * glow);
#endif
    float a = col.a * COVER * seen * mix(close.x, 1.0, clamp((d - close.y) / (close.z - close.y), 0.0, 1.0));
    a *= clamp((look.w - d) / (look.w - look.z), 0.0, 1.0) * (1.0 - thin.z * clamp((d - thin.x) * thin.y, 0.0, 1.0));
#ifdef CUSTOM
    v_col = vec4(c, a);
#else
    v_col = vec4(c * a, a);
#endif
#ifdef TEXTURE
    v_uv = uv;
#endif
}
)";
const char* const kSolidPixel = R"(
precision mediump float;
varying mediump vec4 v_col;
#ifdef TEXTURE
varying highp vec2 v_uv;
uniform sampler2D tex;
uniform float whole;
#endif
void main() {
    vec4 c = v_col;
#ifdef TEXTURE
    vec4 t = texture2D(tex, v_uv);
#ifdef CUT
    if (t.a < 0.5) discard;
#endif
    t.a = max(t.a, whole);
    c = vec4(c.rgb * t.rgb, c.a) * t.a;
#endif
#ifdef WAVE
    if (c.a < 0.004) discard;
#endif
    gl_FragColor = c;
}
)";

// With a colour function of a mod's: what it may use is declared before it, and the goggles' own after it. How much
// of the picture the thing covers is not its to say, but for less of it where it is said to be seen through.
const char* const kOwnHead = R"(
precision highp float;
precision mediump sampler2D;
uniform sampler2D image;
vec4 base;
vec3 place;
float sunlight(vec3 normal) { return 0.62 + 0.12 * normal.z + 0.38 * max(0.0, dot(normal, vec3(0.28, 0.36, 0.89))); }
)";
const char* const kOwnPixel = R"(
varying mediump vec4 v_col;
varying highp vec2 v_uv;
varying highp vec3 v_n, v_place;
uniform float time;
uniform float whole;
void main() {
    vec4 t = texture2D(image, v_uv);
#ifdef CUT
    if (t.a < 0.5) discard;
#endif
#ifdef WAVE
    if (v_col.a < 0.004) discard;
#endif
    base = vec4(v_col.rgb * t.rgb, max(t.a, whole));
    place = v_place;
    float nl = length(v_n);
    vec3 n = nl < 1e-6 ? vec3(0.0, 0.0, 1.0) : v_n / nl;
#ifdef COLOR
    vec4 c = color(v_uv, gl_FrontFacing ? n : -n, time);
#else
    vec4 c = base;
#endif
    float a = v_col.a * (CLEAR ? clamp(c.a, 0.0, 1.0) : 1.0);
    gl_FragColor = vec4(clamp(c.rgb, 0.0, 1.0) * a, a);
}
)";

// A line so many pixels wide, across the way it goes in the picture there: a short step on along it says which way that is.
const char* const kLineVertex = R"(
attribute vec3 pos;
attribute vec4 along;
attribute vec3 n1, n2;
uniform mat3 turn;
uniform vec3 at;
uniform vec4 rim, inner;      // colour, alpha
uniform vec4 rimw, innerw;    // half the width in metres, least, most pixels, the farthest
uniform vec4 how;             // alpha, bias, light covers so much, only where the front is
uniform vec3 close;
uniform vec3 thin;
varying mediump vec4 v_col;
varying mediump float v_side;
void main() {
    vec3 p = turn * pos + at;
    bool a = dot(p, turn * n1) < 0.0, b = dot(p, turn * n2) < 0.0;
    vec4 c = a && b ? inner : rim, w = a && b ? innerw : rimw;
    float seen = 1.0, glow = 0.0;
#ifdef WAVE
    front(p, seen, glow);
#endif
    float d = length(p), th, th2, lit = how.w > 0.0 ? glow : min(1.6, seen + glow);
    vec2 q = in_picture(cam * p, th);
    vec2 on = in_picture(cam * (p + turn * along.xyz * (0.01 * d)), th2) - q;
    float l = length(on);
    on = l < 1e-6 ? vec2(1.0, 0.0) : on / l;
    v_side = along.w < 0.0 ? -1.0 : 1.0;
    q += vec2(-on.y, on.x) * (v_side * clamp(lens.x * w.x / max(d, 0.01), w.y, w.z));
    gl_Position = placed(q, th, d * (1.0 - how.y));
    float s = c.a * lit * how.x * mix(close.x, 1.0, clamp((d - close.y) / (close.z - close.y), 0.0, 1.0));
    s *= 1.0 - thin.z * clamp((d - thin.x) * thin.y, 0.0, 1.0);
    if (!(a || b) || d > w.w || s <= 0.0) gl_Position = vec4(0.0, 0.0, 2.0, 1.0);
    s = min(s, 1.0);
    v_col = vec4(c.rgb * s, s * how.z);
}
)";
const char* const kLinePixel = R"(
precision mediump float;
varying mediump vec4 v_col;
varying mediump float v_side;
uniform float hard;
void main() { gl_FragColor = v_col * max(hard, 1.0 - abs(v_side)); }
)";

const char* const kLooseVertex = R"(
precision highp float;
attribute vec2 pos;
attribute vec4 col;
attribute float far;
uniform mat4 mvp;
varying mediump vec4 v_col;
void main() { vec4 o = mvp * vec4(pos, 0.0, 1.0); o.z = far * o.w; gl_Position = o; v_col = col; }
)";
const char* const kLoosePixel = R"(
precision mediump float;
varying mediump vec4 v_col;
void main() { gl_FragColor = v_col; }
)";

GLuint compile(GLenum type, const std::string& src) {
    const GLuint s = glCreateShader(type);
    const char* p = src.c_str();
    glShaderSource(s, 1, &p, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(s, sizeof(log), nullptr, log);
        std::fprintf(stderr, "[models] shader: %s\n", log);
        Scene3dGles::said = log;
    }
    return s;
}

// A 3x3 matrix by rows, as GL wants it.
void rows(GLint at, const float* m) {
    const float c[9] = { m[0], m[3], m[6], m[1], m[4], m[7], m[2], m[5], m[8] };
    glUniformMatrix3fv(at, 1, GL_FALSE, c);
}

const void* offset(size_t n) { return reinterpret_cast<const void*>(n); }

enum { kPos, kCol, kLit, kUv, kNormal, kArrays, kJoint = kArrays, kWeight, kEach, kFrame = kEach + 4, kAll, kAlong = 1, kN1 = 2, kN2 = 3 };   // the vertex arrays; a line's

const char* const kEachName[] = { "e0", "e1", "e2", "e3" };
const char* const kSizes[] = { "float", "vec2", "vec3" };

}  // namespace

std::string Scene3dGles::said;

Scene3dGles::~Scene3dGles() {
    for (auto& p : program_) if (p.second.id) glDeleteProgram(p.second.id);
    if (each_) glDeleteBuffers(1, &each_);
    if (white_) glDeleteTextures(1, &white_);
    for (auto& k : kept_) drop(k.second);
}

bool Scene3dGles::frame_has_depth() {
    GLint bits = 0;
    glGetIntegerv(GL_DEPTH_BITS, &bits);
    return bits >= 16;
}

void Scene3dGles::drop(Kept& k) {
    if (k.vbo) glDeleteBuffers(1, &k.vbo);
    if (k.ibo) glDeleteBuffers(1, &k.ibo);
    if (k.tex) glDeleteTextures(1, &k.tex);
    bytes_ -= k.bytes;
    k = Kept();
}

// The model on the chip. piece: only so much more of it now (List::soon); else all of it is there after this.
const Scene3dGles::Kept& Scene3dGles::keep(const scene3d::ModelRef& m, bool piece) {
    Kept& k = kept_[m->id];
    if (k.whole) return k;
    sending_++;
    const bool line = !m->line.empty();
    // One after the other: its corners, their joints, its triangles.
    struct { GLenum to; const void* p; size_t n, at; } part[3] = {
        { GL_ARRAY_BUFFER, line ? (const void*)m->line.data() : (const void*)m->v.data(), line ? m->line.size() * sizeof(LineVertex) : m->v.size() * sizeof(Vertex), 0 },
        { GL_ARRAY_BUFFER, m->skin.data(), m->skin.size() * sizeof(scene3d::Skin), 0 },
        { GL_ELEMENT_ARRAY_BUFFER, m->index.data(), m->index.size() * sizeof(uint32_t), 0 } };
    part[1].at = part[0].n;
    const size_t vb = part[0].n + part[1].n, all = vb + part[2].n;
    if (!k.model.lock()) k.model = m;
    if (!k.vbo && all) {
        glGenBuffers(1, &k.vbo);
        glGenBuffers(1, &k.ibo);
        glBindBuffer(GL_ARRAY_BUFFER, k.vbo);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)vb, nullptr, GL_STATIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, k.ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)part[2].n, nullptr, GL_STATIC_DRAW);
        k.bytes = all;
        bytes_ += k.bytes;
        if (piece) return k;
    }
    size_t left = piece ? scene3d::Model::kPieceBytes : all, from = 0;
    for (const auto& q : part) {
        if (left && k.sent >= from && k.sent < from + q.n) {
            const size_t in = k.sent - from, n = std::min(left, q.n - in);
            glBindBuffer(q.to, q.to == GL_ARRAY_BUFFER ? k.vbo : k.ibo);
            glBufferSubData(q.to, (GLintptr)(q.at + in), (GLsizeiptr)n, (const char*)q.p + in);
            k.sent += n;
            left -= n;
        }
        from += q.n;
    }
    if (k.sent < all) return k;
    const scene3d::Texture& t = m->texture;
    const size_t places = (size_t)std::max(0, t.w) * (size_t)std::max(0, t.h) * 4;
    const bool real = places && t.real.size() >= places;
    if (places && (real || t.rgba.size() >= places)) {
        const size_t row = (size_t)t.w * 4 * (real ? sizeof(float) : 1);
        const char* const px = real ? (const char*)t.real.data() : (const char*)t.rgba.data();
        const GLenum type = real ? GL_FLOAT : GL_UNSIGNED_BYTE;
        glActiveTexture(GL_TEXTURE0);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        if (!k.tex) {
            glGenTextures(1, &k.tex);
            glBindTexture(GL_TEXTURE_2D, k.tex);
            glTexImage2D(GL_TEXTURE_2D, 0, real && three_ ? 0x8814 /* GL_RGBA32F */ : GL_RGBA, t.w, t.h, 0, GL_RGBA, type, nullptr);
            if (piece) return k;
        }
        glBindTexture(GL_TEXTURE_2D, k.tex);
        if (k.rows < t.h) {
            const int n = piece ? std::min(t.h - k.rows, std::max(1, (int)(scene3d::Model::kPieceBytes / row))) : t.h - k.rows;
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, k.rows, t.w, n, GL_RGBA, type, px + (size_t)k.rows * row);
            k.rows += n;
            if (piece) return k;                     // (its smaller copies: in a picture of their own)
        }
        // (smaller copies of it only where every GLES 2 can make them)
        auto two = [](int n) { return (n & (n - 1)) == 0; };
        const bool small = !real && two(t.w) && two(t.h);
        if (small) glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, small ? GL_LINEAR_MIPMAP_LINEAR : real ? GL_NEAREST : GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, real ? GL_NEAREST : GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, small ? GL_REPEAT : GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, small ? GL_REPEAT : GL_CLAMP_TO_EDGE);
        const size_t n = real ? places * sizeof(float) : places * 4 / 3;
        k.bytes += n;
        bytes_ += n;
    }
    k.whole = true;
    return k;
}

// Which program a thing takes.
int Scene3dGles::kind_of(const Draw& d, bool front) {
    if (!d.model->line.empty()) return (front ? kWave : 0) | kLine;
    const bool texture = d.image ? d.image->texture.w > 0 : d.model->texture.w > 0;
    int kind = (front ? kWave : 0) | (texture ? kTexture : 0) | (d.cut && texture ? kCut : 0);
    if (d.many) kind |= kMany | (d.bones && !d.model->skin.empty() ? kSkin : 0);
    if (d.shader && d.many) return kind | kTexture;       // (without a picture: a white one)
    return kind | (d.flows ? kFlow : 0) | (d.sun ? kSun : 0);
}

Scene3dGles::Program& Scene3dGles::use(int kind, const scene3d::ShaderRef& own) {
    Program& p = program_[key_of(kind, own.get())];
    if (!p.tried) {
        p.tried = true;
        p.shader = own;
        std::string head = "#version 100\n#define LAYERS " + std::to_string(127 * scene3d::kLayerM) + "\n";
        if (kind & kWave) head += "#define WAVE\n";
        if (kind & kTexture) head += "#define TEXTURE\n";
        if (kind & kFlow) head += "#define FLOW\n";
        if (kind & kSun) head += "#define SUN\n";
        if (kind & kCut) head += "#define CUT\n";
        if (kind & kMany) head += "#define MANY\n";
        if (kind & kSkin) head += "#define SKIN\n";
        const bool line = kind & kLine, loose = kind & kLoose;
        std::string vertex = loose ? kLooseVertex : std::string(kCommon) + (line ? kLineVertex : kSolidVertex), pixel = loose ? kLoosePixel : line ? kLinePixel : kSolidPixel;
        if (own) {
            std::string values;
            for (const auto& v : own->value) values += std::string("uniform highp ") + kSizes[std::clamp(v.n, 1, 3) - 1] + " " + v.name + ";\n";
            head += std::string("#define CUSTOM\n#define CLEAR ") + (own->clear ? "true" : "false") + "\n";
            if (!own->shape.empty()) head += "#define SHAPE\n";
            if (!own->pixel.empty()) head += "#define COLOR\n";
            // (its lines are counted from its own first one, in what the driver says)
            if (!own->shape.empty()) vertex = "precision highp float;\nprecision mediump sampler2D;\nuniform sampler2D image;\n" + values + "#line 1\n" + own->shape + "\n#line 10000\n" + vertex;
            pixel = kOwnHead + values + (own->pixel.empty() ? "" : "#line 1\n" + own->pixel + "\n#line 10000\n") + kOwnPixel;
        }
        const GLuint vs = compile(GL_VERTEX_SHADER, head + vertex);
        const GLuint fs = compile(GL_FRAGMENT_SHADER, head + pixel);
        p.id = glCreateProgram();
        glAttachShader(p.id, vs);
        glAttachShader(p.id, fs);
        glBindAttribLocation(p.id, kPos, "pos");
        if (line) {
            glBindAttribLocation(p.id, kAlong, "along");
            glBindAttribLocation(p.id, kN1, "n1");
            glBindAttribLocation(p.id, kN2, "n2");
        } else {
            glBindAttribLocation(p.id, kCol, "col");
            glBindAttribLocation(p.id, kLit, loose ? "far" : "lit");
            if (!loose) { glBindAttribLocation(p.id, kUv, "uv"); glBindAttribLocation(p.id, kNormal, "nrm"); }
            if (kind & kMany) for (int i = 0; i < 4; i++) glBindAttribLocation(p.id, (GLuint)(kEach + i), kEachName[i]);
            if (kind & kSkin) { glBindAttribLocation(p.id, kJoint, "joint"); glBindAttribLocation(p.id, kWeight, "weight"); glBindAttribLocation(p.id, kFrame, "e4"); }
        }
        glLinkProgram(p.id);
        glDeleteShader(vs);
        glDeleteShader(fs);
        GLint ok = 0;
        glGetProgramiv(p.id, GL_LINK_STATUS, &ok);
        if (!ok) {
            char log[1024];
            glGetProgramInfoLog(p.id, sizeof(log), nullptr, log);
            std::fprintf(stderr, "[models] program %d: %s\n", kind, log);
            if (said.empty()) said = log;
            failed_++;
            glDeleteProgram(p.id);
            p.id = 0;
        }
    }
    if (p.id) glUseProgram(p.id);
    return p;
}

GLint Scene3dGles::u(Program& p, const char* name) {   // (name: always a literal of this file)
    const auto k = p.at.find(name);
    return k != p.at.end() ? k->second : p.at[name] = glGetUniformLocation(p.id, name);
}

// What is the same for all that is drawn with a program over this picture.
void Scene3dGles::common(Program& p, const List& l, const float* mvp) {
    glUniformMatrix4fv(u(p, "mvp"), 1, GL_FALSE, mvp);
    rows(u(p, "cam"), l.cam);
    glUniform4f(u(p, "lens"), l.f, l.cx, l.cy, l.most);
    glUniform2f(u(p, "bend"), l.k1, l.k2);
    glUniform1f(u(p, "nearest"), scene3d::kNearM);
    glUniform3f(u(p, "close"), l.near_a, l.near_from, l.near_by);
    glUniform3f(u(p, "thin"), l.thin.from, 1 / l.thin.span, l.thin.most);
    glUniform3fv(u(p, "fogc"), 1, l.fog.c);
    glUniform4f(u(p, "spot"), l.spot.at[0], l.spot.at[1], l.spot.at[2], l.spot.k);
    glUniform4f(u(p, "spotc"), l.spot.c[0], l.spot.c[1], l.spot.c[2], l.spot.most);
    glUniform2f(u(p, "spotw"), l.spot.full, 1 / l.spot.span);
    glUniform1f(u(p, "time"), l.time);
    glUniform1i(u(p, "tex"), 0);
    glUniform1i(u(p, "image"), 0);
    glUniform1i(u(p, "bones"), 1);
    if (l.front.on) {
        const List::Front& f = l.front;
        glUniform3fv(u(p, "fo"), 1, f.o);
        glUniform3fv(u(p, "fn"), 1, f.n);
        glUniform3fv(u(p, "light"), 1, f.light);
        glUniform4f(u(p, "f1"), f.at, f.lean, f.foot, f.soft);
        glUniform4f(u(p, "f2"), f.slow, f.rise, f.by, f.free);
    }
}

void Scene3dGles::loose(const List::Loose& s, const List&, const float* mvp) {
    if (s.n < 3 || !s.v || !s.z) return;
    Program& p = use(kLoose);
    if (!p.id) return;
    glUniformMatrix4fv(u(p, "mvp"), 1, GL_FALSE, mvp);
    glBindBuffer(GL_ARRAY_BUFFER, 0);             // (from memory, as CanvasGles::submit_strip)
    for (int i = 0; i < kEach; i++) i >= kUv ? glDisableVertexAttribArray(i) : glEnableVertexAttribArray(i);
    glVertexAttribPointer(kPos, 2, GL_FLOAT, GL_FALSE, 6 * sizeof(float), s.v);
    glVertexAttribPointer(kCol, 4, GL_FLOAT, GL_FALSE, 6 * sizeof(float), s.v + 2);
    glVertexAttribPointer(kLit, 1, GL_FLOAT, GL_FALSE, sizeof(float), s.z);
    glDrawArrays(GL_TRIANGLES, 0, s.n);
}

// What this context can do (GLES 3, which one asked for as 2 may well be).
void Scene3dGles::ask() {
    if (asked_) return;
    asked_ = true;
    const char* v = (const char*)glGetString(GL_VERSION);
    three_ = v && !std::strncmp(v, "OpenGL ES ", 10) && v[10] >= '3';
    if (three_) {
        ranged_ = (DrawRange)eglGetProcAddress("glDrawRangeElements");
        many_ = (DrawMany)eglGetProcAddress("glDrawElementsInstanced");
        divisor_ = (Divisor)eglGetProcAddress("glVertexAttribDivisor");
    }
    if (!many_ || !divisor_) { many_ = nullptr; divisor_ = nullptr; }
    const char* x = (const char*)glGetString(GL_EXTENSIONS);
    if (x && std::strstr(x, "GL_EXT_discard_framebuffer")) discard_ = (Discard)eglGetProcAddress("glDiscardFramebufferEXT");
}

void Scene3dGles::draw(const List& l, const float* mvp, bool clear) {
    ask();
    for (auto k = kept_.begin(); k != kept_.end();) {
        if (k->second.model.expired()) { drop(k->second); k = kept_.erase(k); }
        else ++k;
    }
    for (auto p = program_.begin(); p != program_.end();) {
        if (p->first >= kKinds && p->second.shader.expired()) { if (p->second.id) glDeleteProgram(p->second.id); p = program_.erase(p); }
        else ++p;
    }
    // What is wanted soon: a program or a model for each picture (List::kSoonMore).
    if (!l.soon.empty() || !l.soon_as.empty()) {
        static constexpr int kAlways[scene3d::List::kSoonMore] = { 0, kFlow, kLine, kLoose, kWave, kWave | kFlow, kWave | kLine };
        bool built = false;
        const auto want = [&](int kind, const scene3d::ShaderRef& s) {
            if (built || program_[key_of(kind, s.get())].tried) return;
            use(kind, s);
            glUseProgram(0);
            built = true;
        };
        if (l.mods) { for (const Draw& d : l.soon_as) want(kind_of(d, d.front_only), d.shader); }
        else for (int k : kAlways) want(k, nullptr);
        if (!built) {
            // A piece of a large one, or a few small ones: no more bytes than one piece has.
            size_t left = scene3d::Model::kPieceBytes;
            int more = 8;
            for (const scene3d::ModelRef& m : l.soon) {
                if (!m || (kept_.count(m->id) && kept_[m->id].whole)) continue;
                const size_t all = m->v.size() * sizeof(Vertex) + m->line.size() * sizeof(LineVertex) + m->skin.size() * sizeof(scene3d::Skin) + m->index.size() * sizeof(uint32_t);
                const bool small = !m->texture.w && all <= scene3d::Model::kPieceBytes;
                if (more < 8 && (!small || all > left)) break;
                more--;
                keep(m, true);
                if (small && !kept_[m->id].whole) keep(m, true);   // (its place, then what it is)
                if (!small || !more) break;
                left -= all;
            }
            glBindBuffer(GL_ARRAY_BUFFER, 0);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
        }
    }
    if (!l.any) return;
    if (!l.each.empty() && many_) {
        if (!each_) glGenBuffers(1, &each_);
        glBindBuffer(GL_ARRAY_BUFFER, each_);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(l.each.size() * sizeof(scene3d::Each)), l.each.data(), GL_STREAM_DRAW);
    }
    for (int i = 0; i < 8; i++) glDisableVertexAttribArray(i);
    glDepthMask(GL_TRUE);
    if (clear) { glClearDepthf(1); glClear(GL_DEPTH_BUFFER_BIT); }
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glFrontFace(mvp[0] * mvp[5] - mvp[1] * mvp[4] < 0 ? GL_CCW : GL_CW);   // (the picture's y goes down)
    glCullFace(GL_BACK);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    uint64_t bound = ~0ull;
    uint32_t model = 0;
    GLuint picture = 0;
    bool skinned = false;
    turn_++;
    for (int pass = 0; pass < Draw::kPasses; pass++) {
        // (what changes with every picture is solid, or nearly: before what fades)
        if (pass == Draw::kFading) {
            glEnable(GL_BLEND);
            glDepthMask(GL_TRUE);
            glDisable(GL_CULL_FACE);
            loose(l.solid, l, mvp);
            bound = ~0ull;
            model = 0;
        }
        for (const Draw& d : l.draw) {
            if (d.pass != pass || !d.model || !d.count || d.first + (size_t)d.count > d.model->index.size()) continue;
            const bool line = !d.model->line.empty();
            if (line != (pass == Draw::kLines)) continue;
            if (d.many && d.each + (size_t)d.many > l.each.size()) continue;
            const uint32_t was = sending_;
            const Kept& k = keep(d.model);
            const Kept* const of = d.image ? &keep(d.image) : &k;
            const Kept* const bones = d.many && d.bones ? &keep(d.bones) : nullptr;
            if (sending_ != was) model = picture = 0;   // (one was sent just now: other buffers and another texture are bound)
            GLuint tex = of->tex;
            const scene3d::ShaderRef own = d.many ? d.shader : nullptr;
            const bool waved = l.front.on && !d.still;
            const int kind = kind_of(d, waved);
            if ((kind & kSkin) && !bones->tex) continue;
            const uint64_t key = key_of(kind, own.get());
            Program& p = program_[key];
            if (key != bound) { use(kind, own); bound = key; }
            if (!p.id) continue;
            if (p.set != turn_) { common(p, l, mvp); p.set = turn_; }
            if (own && !tex) {
                if (!white_) {
                    const uint32_t px = 0xffffffff;
                    glGenTextures(1, &white_);
                    glActiveTexture(GL_TEXTURE0);
                    glBindTexture(GL_TEXTURE_2D, white_);
                    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, &px);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                }
                tex = white_;
            }
            if (model != d.model->id) {
                model = d.model->id;
                picture = 0;                       // (keep() may have had another one there)
                glBindBuffer(GL_ARRAY_BUFFER, k.vbo);
                glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, k.ibo);
                for (int i = 0; i < kArrays; i++) line && i >= 4 ? glDisableVertexAttribArray(i) : glEnableVertexAttribArray(i);
                if (line) {
                    constexpr GLsizei n = sizeof(LineVertex);
                    glVertexAttribPointer(kPos, 3, GL_FLOAT, GL_FALSE, n, offset(offsetof(LineVertex, p)));
                    glVertexAttribPointer(kAlong, 4, GL_BYTE, GL_TRUE, n, offset(offsetof(LineVertex, along)));
                    glVertexAttribPointer(kN1, 3, GL_BYTE, GL_TRUE, n, offset(offsetof(LineVertex, n1)));
                    glVertexAttribPointer(kN2, 3, GL_BYTE, GL_TRUE, n, offset(offsetof(LineVertex, n2)));
                } else {
                    constexpr GLsizei n = sizeof(Vertex);
                    glVertexAttribPointer(kPos, 3, GL_FLOAT, GL_FALSE, n, offset(offsetof(Vertex, p)));
                    glVertexAttribPointer(kCol, 4, GL_UNSIGNED_BYTE, GL_TRUE, n, offset(offsetof(Vertex, c)));
                    glVertexAttribPointer(kLit, 1, GL_FLOAT, GL_FALSE, n, offset(offsetof(Vertex, k)));
                    glVertexAttribPointer(kUv, 2, GL_FLOAT, GL_FALSE, n, offset(offsetof(Vertex, uv)));
                    glVertexAttribPointer(kNormal, 4, GL_BYTE, GL_TRUE, n, offset(offsetof(Vertex, n)));
                }
                skinned = !line && !d.model->skin.empty();
                for (int i : { (int)kJoint, (int)kWeight }) skinned ? glEnableVertexAttribArray(i) : glDisableVertexAttribArray(i);
                if (skinned) {
                    const size_t at = d.model->v.size() * sizeof(Vertex);
                    glVertexAttribPointer(kJoint, 4, GL_UNSIGNED_BYTE, GL_FALSE, sizeof(scene3d::Skin), offset(at));
                    glVertexAttribPointer(kWeight, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(scene3d::Skin), offset(at + 4));
                }
            }
            if (tex && tex != picture) { glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, tex); picture = tex; }
            if (kind & kSkin) {
                glActiveTexture(GL_TEXTURE1);
                glBindTexture(GL_TEXTURE_2D, bones->tex);
                glActiveTexture(GL_TEXTURE0);
                glUniform2f(u(p, "bonez"), 1.0f / (float)d.bones->texture.w, 1.0f / (float)d.bones->texture.h);
            }
            if (own) {
                glUniform1f(u(p, "reach"), own->reach);
                int at = 0;
                for (const auto& v : own->value) {
                    const GLint where = u(p, v.name.c_str());
                    if (at + v.n > 8) break;
                    if (v.n == 1) glUniform1fv(where, 1, d.value + at);
                    else if (v.n == 2) glUniform2fv(where, 1, d.value + at);
                    else glUniform3fv(where, 1, d.value + at);
                    at += v.n;
                }
            }
            pass == Draw::kSolid && !waved ? glDisable(GL_BLEND) : glEnable(GL_BLEND);
            glDepthMask(pass == Draw::kSolid || pass == Draw::kFading ? GL_TRUE : GL_FALSE);
            d.both_sides || line ? glDisable(GL_CULL_FACE) : glEnable(GL_CULL_FACE);
            rows(u(p, "turn"), d.turn);
            glUniform3fv(u(p, "at"), 1, d.at);
            if (line) {
                auto style = [&](const char* c, const char* w, const scene3d::LineStyle& s) {
                    glUniform4f(u(p, c), s.c[0], s.c[1], s.c[2], s.a);
                    glUniform4f(u(p, w), s.width_m, s.min_px, s.max_px, s.farthest);
                };
                style("rim", "rimw", d.rim);
                style("inner", "innerw", d.inner);
                glUniform4f(u(p, "how"), d.alpha, d.bias, l.add, d.front_only ? 1.0f : 0.0f);
                glUniform1f(u(p, "hard"), d.hard ? 1.0f : 0.0f);
            } else {
                glUniform3fv(u(p, "tint"), 1, d.tint);
                if (tex) glUniform1f(u(p, "whole"), d.whole || d.cut ? 1.0f : 0.0f);
                glUniform4f(u(p, "look"), d.alpha, d.bias, d.gone_from, std::max(d.gone_by, d.gone_from * 1.001f + 1e-3f));
                glUniform4f(u(p, "fog"), l.fog.from, 1 / l.fog.span, l.fog.most, d.fog ? 1.0f : 0.0f);
            }
            if (d.many && many_) {
                glBindBuffer(GL_ARRAY_BUFFER, each_);
                for (int i = 0; i < 5; i++) {
                    glEnableVertexAttribArray((GLuint)(kEach + i));
                    divisor_((GLuint)(kEach + i), 1);
                    glVertexAttribPointer((GLuint)(kEach + i), 4, GL_FLOAT, GL_FALSE, sizeof(scene3d::Each), offset(d.each * sizeof(scene3d::Each) + (size_t)i * 16));
                }
                many_(GL_TRIANGLES, (GLsizei)d.count, GL_UNSIGNED_INT, offset(d.first * sizeof(uint32_t)), (GLsizei)d.many);
                for (int i = 0; i < 5; i++) { divisor_((GLuint)(kEach + i), 0); glDisableVertexAttribArray((GLuint)(kEach + i)); }
                glBindBuffer(GL_ARRAY_BUFFER, k.vbo);
                continue;
            }
            for (uint32_t n = 0; n < std::max(1u, d.many); n++) {
                if (d.many) for (int i = 0; i < 5; i++) glVertexAttrib4fv((GLuint)(kEach + i), (const float*)&l.each[d.each + n] + 4 * i);
                if (ranged_ && d.highest) ranged_(GL_TRIANGLES, d.lowest, d.highest, (GLsizei)d.count, GL_UNSIGNED_INT, offset(d.first * sizeof(uint32_t)));
                else glDrawElements(GL_TRIANGLES, (GLsizei)d.count, GL_UNSIGNED_INT, offset(d.first * sizeof(uint32_t)));
            }
        }
    }
    glEnable(GL_BLEND);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    loose(l.clear, l, mvp);
    glDepthMask(GL_TRUE);
    glDisable(GL_DEPTH_TEST);
    // How deep it all was is not needed any more: not to be written out to memory with the picture.
    GLint fb = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fb);
    const GLenum depth = fb ? GL_DEPTH_ATTACHMENT : 0x1801;   // (GL_DEPTH_EXT: the window's)
    if (discard_) discard_(GL_FRAMEBUFFER, 1, &depth);
    for (int i = 0; i < kAll; i++) glDisableVertexAttribArray(i);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
}

}  // namespace render
