#include "app/shader_trial.hpp"

#include <GLES2/gl2.h>
#include <sched.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "armod/shader.hpp"
#include "render/gl_context.hpp"
#include "render/scene3d_gles.hpp"

namespace render {

namespace {
double ms() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// A wall in front of the eye that covers all of the picture. boned: it hangs on one joint, which stands still.
std::shared_ptr<scene3d::Model> wall(bool boned) {
    auto m = std::make_shared<scene3d::Model>();
    const int W = 32, H = 18;
    for (int y = 0; y <= H; y++)
        for (int x = 0; x <= W; x++) {
            scene3d::Vertex v{};
            v.p[1] = 24.0f * (float)(x - W / 2) / W;
            v.p[2] = 14.0f * (float)(y - H / 2) / H;
            v.n[0] = -127;
            for (uint8_t& c : v.c) c = 255;
            v.k = 1;
            v.uv[0] = (float)x / W;
            v.uv[1] = (float)y / H;
            m->v.push_back(v);
            if (boned) m->skin.push_back({ { 0, 0, 0, 0 }, { 255, 0, 0, 0 } });
        }
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            const uint32_t a = (uint32_t)(y * (W + 1) + x), b = a + 1, c = a + W + 1, d = c + 1;
            for (uint32_t i : { a, b, d, a, d, c }) m->index.push_back(i);
        }
    return m;
}
void say(const std::string& s) { if (write(1, s.data(), s.size()) < 0) _exit(0); }
}  // namespace

int shader_trial() {
    // It is started from the HUD's thread, and would keep that one's real-time turn and its one core: a driver at work
    // on a shader does not rest, and the HUD and what else runs there would stand still for as long. After them instead,
    // wherever there is room. (No nicer than others: its time has an end, and how long a shader takes is measured here.)
    const sched_param plain = {};
    sched_setscheduler(0, SCHED_OTHER, &plain);
    cpu_set_t every;
    CPU_ZERO(&every);
    for (int c = 0; c < CPU_SETSIZE; c++) CPU_SET(c, &every);
    sched_setaffinity(0, sizeof(every), &every);
    for (int fd = 3; fd < 1024; fd++) close(fd);           // (nothing of the goggles' program's)
    const int out = dup(1);
    dup2(2, 1);                                            // (what the driver prints is no answer)
    std::string all;
    char b[4096];
    for (ssize_t k; (k = read(0, b, sizeof(b))) > 0 && all.size() < (4u << 20);) all.append(b, (size_t)k);
    std::vector<std::shared_ptr<scene3d::Shader>> shaders;
    const bool read_all = armod::unpack_shaders(all, &shaders);
    GlContext& g = GlContext::instance();
    const bool drawn = read_all && g.init_surfaceless() && eglMakeCurrent(g.display(), EGL_NO_SURFACE, EGL_NO_SURFACE, g.context());
    std::fflush(stdout);
    dup2(out, 1);
    if (!drawn) { say("0 bad the graphics chip cannot be had to try it\n"); return 1; }

    const int W = 1920, H = 1080;
    GLuint fb = 0, tex = 0, depth = 0;
    glGenFramebuffers(1, &fb);
    glGenTextures(1, &tex);
    glGenRenderbuffers(1, &depth);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindRenderbuffer(GL_RENDERBUFFER, depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, W, H);
    glBindFramebuffer(GL_FRAMEBUFFER, fb);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) { say("0 bad there is no memory to try it in\n"); return 1; }
    glViewport(0, 0, W, H);

    auto scene = std::make_unique<Scene3dGles>();
    auto image = std::make_shared<scene3d::Model>();       // (for those that look something up in theirs)
    image->texture.w = image->texture.h = 256;
    for (int i = 0; i < 256 * 256; i++) for (int k = 0; k < 4; k++) image->texture.rgba.push_back(k == 3 ? 255 : (uint8_t)((i * (k + 3) + (i >> 8)) & 255));
    auto bones = std::make_shared<scene3d::Model>();
    bones->texture.w = 3;
    bones->texture.h = 1;
    bones->texture.real = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };
    const std::shared_ptr<scene3d::Model> flat = wall(false), hung = wall(true);
    const float mvp[16] = { 2.0f / W, 0, 0, 0, 0, -2.0f / H, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1 };
    const auto one = [&](const scene3d::ShaderRef& s, bool boned) {   // how long one picture of it takes, milliseconds
        scene3d::List l;
        l.any = true;
        const float cam[9] = { 0, 1, 0, 0, 0, 1, 1, 0, 0 };
        std::copy(cam, cam + 9, l.cam);
        l.w = W; l.h = H; l.f = 700; l.cx = W / 2; l.cy = H / 2; l.most = 2;
        l.near_from = 0.1f; l.near_by = 0.2f;
        scene3d::Each e;
        e.m[3] = 6;
        l.each.push_back(e);
        scene3d::Draw d;
        d.model = boned ? hung : flat;
        d.bones = boned ? bones : nullptr;
        d.count = (uint32_t)d.model->index.size();
        d.many = 1;
        d.both_sides = d.whole = true;
        d.image = image;
        d.shader = s;
        for (float& v : d.value) v = 0.5f;
        d.pass = s && s->clear ? scene3d::Draw::kFading : scene3d::Draw::kSolid;
        l.draw.push_back(d);
        const double t0 = ms();
        scene->draw(l, mvp);
        glFinish();
        return ms() - t0;
    };
    const auto least = [&](const scene3d::ShaderRef& s) { double t = 1e9; one(s, false); for (int i = 0; i < 4; i++) t = std::min(t, one(s, false)); return t; };
    const double empty = least(nullptr);
    int n = 0;
    for (const auto& s : shaders) {
        n++;
        Scene3dGles::said.clear();
        const int failed = scene->failed();
        const double t = least(s);
        one(s, true);
        glFinish();
        if (scene->failed() > failed || glGetError() != GL_NO_ERROR) {
            std::string w = Scene3dGles::said.empty() ? "the graphics chip does not take it" : Scene3dGles::said;
            for (char& c : w) if ((unsigned char)c < 32 || (unsigned char)c > 126) c = ' ';
            say(std::to_string(n) + " bad " + w.substr(0, 280) + "\n");
            return 1;
        }
        std::snprintf(b, sizeof(b), "%d ok %.3f\n", n, std::max(0.0, t - empty) * 1e6 / ((double)W * H));
        say(b);
    }
    say("end\n");
    return 0;
}

}  // namespace render
