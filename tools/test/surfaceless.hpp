#pragma once
// A picture drawn with the HUD's GLES on this machine, with no display (GlContext::init_surfaceless), and read back.
#include <GLES2/gl2.h>

#include <cstdint>
#include <cstdio>
#include <vector>

#include "render/canvas_gles.hpp"
#include "render/gl_context.hpp"

struct Surfaceless {
    int w, h;
    render::CanvasGles canvas;
    float mvp[16] = {};   // from the picture's pixels, y down
    Surfaceless(int w_, int h_) : w(w_), h(h_) {}
    bool init() {
        GlContext& g = GlContext::instance();
        if (!g.init_surfaceless()) return false;
        const EGLint a[] = { EGL_WIDTH, w, EGL_HEIGHT, h, EGL_NONE };
        const EGLSurface s = eglCreatePbufferSurface(g.display(), g.config(), a);
        canvas.bind_thread();
        if (s == EGL_NO_SURFACE || !eglMakeCurrent(g.display(), s, s, g.context())) return false;
        std::printf("drawn by %s, %s\n", (const char*)glGetString(GL_RENDERER), (const char*)glGetString(GL_VERSION));
        canvas.init();
        mvp[0] = 2.0f / (float)w; mvp[5] = -2.0f / (float)h; mvp[10] = 1; mvp[12] = -1; mvp[13] = 1; mvp[15] = 1;
        return canvas.has_models();
    }
    void begin() { canvas.begin_frame(w, h); canvas.blend_over(); }
    // Rows from the top.
    std::vector<uint8_t> pixels() {
        std::vector<uint8_t> up((size_t)w * h * 4), o(up.size());
        glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, up.data());
        for (int y = 0; y < h; y++) std::copy(up.begin() + (size_t)(h - 1 - y) * w * 4, up.begin() + (size_t)(h - y) * w * 4, o.begin() + (size_t)y * w * 4);
        return o;
    }
};
