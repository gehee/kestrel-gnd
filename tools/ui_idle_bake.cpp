// Build-host-only renderer. The receiver loads one finished image per theme.
#include "ui/hud_theme.hpp"
#include <cairo.h>
#include <cairo-ft.h>
#include <fontconfig/fontconfig.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using Surface = std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)>;
using Context = std::unique_ptr<cairo_t, decltype(&cairo_destroy)>;
Surface surface(cairo_surface_t* p) {
    Surface result(p, cairo_surface_destroy);
    if (cairo_surface_status(p) != CAIRO_STATUS_SUCCESS)
        throw std::runtime_error(cairo_status_to_string(cairo_surface_status(p)));
    return result;
}
Context context(cairo_surface_t* s) { return Context(cairo_create(s), cairo_destroy); }
void word(std::ostream& out, uint32_t v) {
    const char bytes[] = {char(v), char(v >> 8), char(v >> 16), char(v >> 24)};
    out.write(bytes, 4);
}
void color(cairo_t* cr, const float* rgb, double alpha = 1) {
    // Match the receiver's 8-bit theme conversion.
    cairo_set_source_rgba(cr, int(rgb[0] * 255) / 255., int(rgb[1] * 255) / 255., int(rgb[2] * 255) / 255., alpha);
}
Surface logo(bool tail, cairo_font_face_t* face) {
    // Same source layout as ui_scene_bake.py / the VRX Pro wordmark.
    auto s = surface(cairo_image_surface_create(CAIRO_FORMAT_A8, 2048, 256));
    auto cr = context(s.get());
    cairo_set_font_face(cr.get(), face);
    double size = 168;
    cairo_set_font_size(cr.get(), size);
    cairo_text_extents_t all{};
    cairo_text_extents(cr.get(), "fpvOS", &all);
    if (all.width > 1) {
        size *= 1024 / all.width; cairo_set_font_size(cr.get(), size);
        cairo_text_extents(cr.get(), "fpvOS", &all);
    }
    if (all.height > 256 * .52) {
        size *= 256 * .52 / all.height; cairo_set_font_size(cr.get(), size);
        cairo_text_extents(cr.get(), "fpvOS", &all);
    }
    double x = (2048 - all.width) / 2 - all.x_bearing;
    if (tail) {
        cairo_text_extents_t head{}; cairo_text_extents(cr.get(), "fpv", &head);
        x += head.x_advance;
    }
    cairo_set_source_rgba(cr.get(), 1, 1, 1, 1);
    cairo_move_to(cr.get(), x, (256 - all.height) / 2 - all.y_bearing);
    cairo_show_text(cr.get(), tail ? "OS" : "fpv");
    return s;
}
void mask(cairo_t* cr, cairo_surface_t* image, double x, double y, double scale, const float* rgb) {
    cairo_save(cr); cairo_translate(cr, x, y); cairo_scale(cr, scale, scale);
    color(cr, rgb); cairo_mask_surface(cr, image, 0, 0); cairo_restore(cr);
}
const float kShadow1[] = {0, 0, .05f}, kShadow2[] = {0, 0, .03f}, kWhite[] = {1, 1, 1};
// The wordmark in four layers, in drawing order: two shadow passes (both
// halves of the word), then "fpv" in the theme's text and "OS" in its accent.
void wordmark_layer(cairo_t* cr, int layer, int width, int height, cairo_surface_t* head, cairo_surface_t* tail,
                    const float* rgb) {
    const double h = height * .3315, x = width * .5 - h * 4, y = height * .46 - h * .5, sh = h * .018;
    if (layer < 2) {
        const double d = layer == 0 ? sh * 2 : sh;
        for (auto* part : {head, tail}) mask(cr, part, x + d, y + d, h / 256, rgb);
    } else mask(cr, layer == 2 ? head : tail, x, y, h / 256, rgb);
}
// The wordmark apart from the picture, for the receiver to slide it aside
// while a blade unfolds over its side (the VRX Pro's draw_idle_title: 0.34
// of the half-width). KUIT: the word's rectangle, the plain background under
// the whole of its path (shift either way), and its four layers as A8
// masks, which the receiver colours for the theme as the artwork does.
void title(const char* path, int width, int height, cairo_surface_t* background, cairo_surface_t* head,
           cairo_surface_t* tail) {
    auto plain = surface(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height));
    {
        auto cr = context(plain.get());
        cairo_set_source_rgb(cr.get(), 0, 0, 0); cairo_paint(cr.get());
        cairo_scale(cr.get(), double(width) / cairo_image_surface_get_width(background),
                    double(height) / cairo_image_surface_get_height(background));
        cairo_set_source_surface(cr.get(), background, 0, 0); cairo_paint(cr.get());
    }
    std::vector<Surface> layers;
    int x1 = width, y1 = height, x2 = -1, y2 = -1;
    for (int layer = 0; layer < 4; ++layer) {
        layers.push_back(surface(cairo_image_surface_create(CAIRO_FORMAT_A8, width, height)));
        auto cr = context(layers.back().get());
        wordmark_layer(cr.get(), layer, width, height, head, tail, kWhite);
        cairo_surface_flush(layers.back().get());
        const auto* a = cairo_image_surface_get_data(layers.back().get());
        const int stride = cairo_image_surface_get_stride(layers.back().get());
        for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x)
            if (a[y * stride + x]) { x1 = std::min(x1, x); x2 = std::max(x2, x); y1 = std::min(y1, y); y2 = std::max(y2, y); }
    }
    if (x2 < x1) throw std::runtime_error("empty wordmark");
    const int w = x2 - x1 + 1, h = y2 - y1 + 1, shift = int(std::lround(width * .17));
    const int sx = std::max(0, x1 - shift), sw = std::min(width, x2 + 1 + shift) - sx;
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write("KUIT", 4);
    for (int v : {1, width, height, x1, y1, w, h, sx, sw, shift}) word(out, uint32_t(v));
    cairo_surface_flush(plain.get());
    const auto* bg = cairo_image_surface_get_data(plain.get());
    const int bg_stride = cairo_image_surface_get_stride(plain.get());
    for (int y = y1; y <= y2; ++y) for (int x = sx; x < sx + sw; ++x) {
        uint32_t pixel; std::memcpy(&pixel, bg + y * bg_stride + x * 4, 4); word(out, pixel);
    }
    for (auto& layer : layers) {
        const auto* a = cairo_image_surface_get_data(layer.get());
        const int stride = cairo_image_surface_get_stride(layer.get());
        for (int y = y1; y <= y2; ++y) out.write(reinterpret_cast<const char*>(a + y * stride + x1), w);
    }
    if (!out) throw std::runtime_error("idle title write failed");
}
}
int main(int argc, char** argv) {
    try {
        if (argc != 6 && argc != 7)
            throw std::runtime_error("usage: ui-idle-bake FONT BACKGROUND_PNG WIDTH HEIGHT OUTPUT [TITLE_OUTPUT]");
        const int width = std::stoi(argv[3]), height = std::stoi(argv[4]);
        if (width < 640 || width > 4096 || height < 360 || height > 2160)
            throw std::runtime_error("unsupported idle image dimensions");
        if (!FcConfigAppFontAddFile(nullptr, reinterpret_cast<const FcChar8*>(argv[1])))
            throw std::runtime_error("cannot register idle font");
        // Use the supplied font file, including its weight, rather than a system substitute.
        int count = 0;
        FcPattern* pattern = FcFreeTypeQuery(reinterpret_cast<const FcChar8*>(argv[1]), 0, nullptr, &count);
        if (!pattern) throw std::runtime_error("cannot read idle font");
        auto face = std::unique_ptr<cairo_font_face_t, decltype(&cairo_font_face_destroy)>(
            cairo_ft_font_face_create_for_pattern(pattern), cairo_font_face_destroy);
        FcPatternDestroy(pattern);
        auto background = surface(cairo_image_surface_create_from_png(argv[2]));
        auto head = logo(false, face.get()), tail = logo(true, face.get());
        if (argc == 7) title(argv[6], width, height, background.get(), head.get(), tail.get());
        std::ofstream out(argv[5], std::ios::binary | std::ios::trunc);
        out.write("KUIB", 4);
        for (uint32_t v : {1u, uint32_t(width), uint32_t(height), uint32_t(hud_theme_count())}) word(out, v);
        for (int i = 0; i < hud_theme_count(); ++i) {
            const auto& theme = hud_theme_at(i);
            char name[32]{};
            if (std::strlen(theme.name) >= sizeof(name)) throw std::runtime_error("idle theme name too long");
            std::strcpy(name, theme.name); out.write(name, sizeof(name));
            auto image = surface(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height));
            auto cr = context(image.get());
            // A static, opaque image: no per-menu transforms or shadow passes.
            cairo_set_source_rgb(cr.get(), 0, 0, 0); cairo_paint(cr.get());
            cairo_save(cr.get());
            cairo_scale(cr.get(), double(width) / cairo_image_surface_get_width(background.get()),
                        double(height) / cairo_image_surface_get_height(background.get()));
            cairo_set_source_surface(cr.get(), background.get(), 0, 0); cairo_paint(cr.get()); cairo_restore(cr.get());
            const float* colors[] = {kShadow1, kShadow2, theme.text, theme.accent};
            for (int layer = 0; layer < 4; ++layer) wordmark_layer(cr.get(), layer, width, height, head.get(), tail.get(), colors[layer]);
            // The status word ("Ready", or the live binding state) is drawn at
            // run time (View::draw_status) at height*0.867, so it is not baked
            // into the artwork any more.
            if (cairo_status(cr.get()) != CAIRO_STATUS_SUCCESS) throw std::runtime_error("idle rasterization failed");
            cairo_surface_flush(image.get());
            // KUIB pixels are little-endian ARGB8888, independent of host endian.
            const auto* data = cairo_image_surface_get_data(image.get());
            const int stride = cairo_image_surface_get_stride(image.get());
            for (int row = 0; row < height; ++row)
                for (int col = 0; col < width; ++col) {
                    uint32_t pixel; std::memcpy(&pixel, data + row * stride + col * 4, 4); word(out, pixel);
                }
        }
        if (!out) throw std::runtime_error("idle asset write failed");
        std::printf("Baked %d static idle themes at %dx%d\n", hud_theme_count(), width, height);
        return 0;
    } catch (const std::exception& e) { std::fprintf(stderr, "idle bake: %s\n", e.what()); return 1; }
}
