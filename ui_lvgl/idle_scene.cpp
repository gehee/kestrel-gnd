#include "idle_scene.hpp"
#include "asset_file.hpp"
#include "src/draw/lv_draw_private.h"
#include "ui/hud_theme.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif
#include <fstream>
#include <cstring>
#include <cstdio>
#include <stdexcept>

namespace kestrel_ui {
// An ARGB8888 picture box-filtered down to w x h (each output pixel the
// premultiplied average of the source pixels it covers, in 1/256ths).
std::vector<uint8_t> IdleScene::shrink(const std::vector<uint8_t>& in, int iw, int ih, int w, int h) {
    std::vector<uint8_t> out(size_t(w) * h * 4);
    std::vector<uint32_t> acc(size_t(w) * 4);
    std::vector<uint32_t> weight(static_cast<size_t>(w));
    // Horizontal spans: output column x takes source columns [x0, x1).
    std::vector<int> x0(w + 1);
    for (int x = 0; x <= w; ++x) x0[x] = int(int64_t(x) * iw / w);
    for (int y = 0; y < h; ++y) {
        std::fill(acc.begin(), acc.end(), 0u);
        std::fill(weight.begin(), weight.end(), 0u);
        const int y0 = int(int64_t(y) * ih / h), y1 = std::max(y0 + 1, int(int64_t(y + 1) * ih / h));
        for (int sy = y0; sy < y1; ++sy) {
            const uint8_t* row = in.data() + size_t(sy) * iw * 4;
            for (int x = 0; x < w; ++x) {
                const int a = x0[x], b = std::max(a + 1, x0[x + 1]);
                for (int sx = a; sx < b; ++sx) {
                    const uint8_t* p = row + size_t(sx) * 4;   // B G R A
                    const uint32_t al = p[3];
                    acc[x * 4] += p[0] * al; acc[x * 4 + 1] += p[1] * al; acc[x * 4 + 2] += p[2] * al;
                    acc[x * 4 + 3] += al;
                    ++weight[x];
                }
            }
        }
        uint8_t* o = out.data() + size_t(y) * w * 4;
        for (int x = 0; x < w; ++x) {
            const uint32_t al = acc[x * 4 + 3];
            for (int c = 0; c < 3; ++c) o[x * 4 + c] = al ? uint8_t(acc[x * 4 + c] / al) : 0;
            o[x * 4 + 3] = uint8_t(al / std::max(1u, weight[x]));
        }
    }
    return out;
}
IdleScene::IdleScene(const std::string& assets, int w, int h)
    : path_(assets + "/idle-scenes.kui"), width_(w), height_(h),
      text_(assets + "/canopy-font.kuf", w, h, 512 * 1024) { load_title(assets + "/idle-title.kui"); }
void IdleScene::load_title(const std::string& path) {
    const auto opened = open_asset(path);
    if (!opened) return;   // Older or minimal assets: the wordmark stays put.
    std::istream& file = *opened;
    uint8_t header[44]{};
    auto word = [&](int offset) { return int(uint32_t(header[offset]) | uint32_t(header[offset + 1]) << 8 |
        uint32_t(header[offset + 2]) << 16 | uint32_t(header[offset + 3]) << 24); };
    Title t;
    if (!file.read(reinterpret_cast<char*>(header), sizeof(header)) || std::memcmp(header, "KUIT", 4) || word(4) != 1)
        throw std::runtime_error("Invalid idle title: " + path);
    // Baked for the full screen; under a Picture Size below 100% the UI (and
    // the scenes, shrunk to it) is smaller: the wordmark stays put in the
    // scene, as with assets that have no title, rather than the session
    // failing at every start (a crash loop until picture_scale is reset).
    if (word(8) != width_ || word(12) != height_) {
        printf("idle: title baked for %dx%d, UI is %dx%d - the wordmark stays put\n", word(8), word(12), width_, height_);
        return;
    }
    t.x = word(16); t.y = word(20); t.w = word(24); t.h = word(28); t.sx = word(32); t.sw = word(36); t.shift = word(40);
    if (t.w < 1 || t.h < 1 || t.x < 0 || t.y < 0 || t.x + t.w > width_ || t.y + t.h > height_ || t.sx < 0 ||
        t.sx > t.x || t.sx + t.sw > width_ || t.sx + t.sw < t.x + t.w || t.shift < 0 || t.shift > width_)
        throw std::runtime_error("Invalid idle title geometry: " + path);
    t.plain.resize(size_t(t.sw) * t.h);
    std::vector<uint8_t> bytes(t.plain.size() * 4);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(bytes.size())))
        throw std::runtime_error("Truncated idle title: " + path);
    for (size_t i = 0; i < t.plain.size(); ++i)
        t.plain[i] = uint32_t(bytes[i * 4]) | uint32_t(bytes[i * 4 + 1]) << 8 | uint32_t(bytes[i * 4 + 2]) << 16 | uint32_t(bytes[i * 4 + 3]) << 24;
    for (auto& layer : t.layers) {
        layer.resize(size_t(t.w) * t.h);
        if (!file.read(reinterpret_cast<char*>(layer.data()), std::streamsize(layer.size())))
            throw std::runtime_error("Truncated idle title: " + path);
    }
    title_ = std::move(t);
}
void IdleScene::colour_title(const HudTheme& theme) {
    // As the bake draws them (ui_idle_bake: wordmark_layer), each layer over
    // the last in its own colour, kept premultiplied to go over the background.
    static const float shadow1[] = {0, 0, .05f}, shadow2[] = {0, 0, .03f};
    const float* colours[] = {shadow1, shadow2, theme.text, theme.accent};
    title_.sprite.assign(size_t(title_.w) * title_.h, 0);
    for (int l = 0; l < 4; ++l) {
        const uint32_t rgb[3] = {uint32_t(colours[l][0] * 255), uint32_t(colours[l][1] * 255), uint32_t(colours[l][2] * 255)};
        const auto& mask = title_.layers[size_t(l)];
        for (size_t i = 0; i < title_.sprite.size(); ++i) {
            const uint32_t a = mask[i]; if (!a) continue;
            const uint32_t d = title_.sprite[i], keep = 255 - a;
            auto mix = [&](uint32_t src, int shift) { return (src * a + ((d >> shift) & 255) * keep + 127) / 255; };
            title_.sprite[i] = mix(255, 24) << 24 | mix(rgb[0], 16) << 16 | mix(rgb[1], 8) << 8 | mix(rgb[2], 0);
        }
    }
}
bool IdleScene::set_title_dx(int dx, lv_area_t* dirty) {
    dx = std::clamp(dx, -title_.shift, title_.shift);
    if (dx == title_dx_ || pixels_.empty() || title_.sprite.empty()) return false;
    auto* pixels = reinterpret_cast<uint32_t*>(pixels_.data());
    const int x0 = title_.x + dx;
    const int from = std::max(x0, title_.sx), to = std::min(x0 + title_.w, title_.sx + title_.sw);
    for (int row = 0; row < title_.h; ++row) {
        uint32_t* out = pixels + size_t(title_.y + row) * width_ + title_.sx;
        const uint32_t* plain = title_.plain.data() + size_t(row) * title_.sw;
        std::memcpy(out, plain, size_t(title_.sw) * 4);
        const uint32_t* sprite = title_.sprite.data() + size_t(row) * title_.w;
        for (int x = from; x < to; ++x) {
            const uint32_t s = sprite[x - x0]; if (!s) continue;
            const uint32_t keep = 255 - (s >> 24), b = out[x - title_.sx];
            auto ch = [&](int shift) { return ((s >> shift) & 255) + ((((b >> shift) & 255) * keep + 127) / 255); };
            out[x - title_.sx] = 0xFF000000u | std::min(255u, ch(16)) << 16 | std::min(255u, ch(8)) << 8 | std::min(255u, ch(0));
        }
    }
    const int old_x = title_.x + title_dx_;
    *dirty = {std::min(old_x, x0), title_.y, std::max(old_x, x0) + title_.w - 1, title_.y + title_.h - 1};
    title_dx_ = dx;
    lv_image_cache_drop(&image_);
    return true;
}
IdleScene::~IdleScene() { drop_image(); }
void IdleScene::drop_image() {
    lv_image_cache_drop(&image_); lv_image_header_cache_drop(&image_);
    pixels_.clear(); image_ = {};
}
// The artwork is in pixels_, as baked: shown from now on.
void IdleScene::use_pixels(const std::string& theme, int baked_w, int baked_h, const Model& model) {
    if (baked_w != width_ || baked_h != height_) pixels_ = shrink(pixels_, baked_w, baked_h, width_, height_);
    image_.header.magic = LV_IMAGE_HEADER_MAGIC;
    image_.header.cf = LV_COLOR_FORMAT_ARGB8888;
    image_.header.w = width_; image_.header.h = height_; image_.header.stride = width_ * 4;
    image_.data_size = pixels_.size(); image_.data = pixels_.data();
    loaded_theme_ = theme;
    // The artwork has the word centred again; set_title_dx moves it.
    title_dx_ = 0;
    if (!title_.layers[0].empty()) colour_title(hud_theme_at(model.theme));
}
// Version 3 (tools/goggles_assets.py): each theme as its name, the length of
// its zlib stream (u32) and that. It inflates to the picture's blue, green and
// red planes, each pixel less the mean of the one to its left and the one
// above (0 outside the picture): a fifth of version 1's size, at one read and
// one pass over the picture a theme. Every pixel is opaque.
bool IdleScene::load_packed(std::istream& file, const std::string& theme, uint32_t themes, int w, int h, const Model& model) {
    for (uint32_t i = 0; i < themes; ++i) {
        char name[32]{};
        uint8_t n[4]{};
        if (!file.read(name, sizeof(name)) || !std::memchr(name, 0, sizeof(name)) ||
            !file.read(reinterpret_cast<char*>(n), sizeof(n)))
            throw std::runtime_error("Invalid static idle theme: " + path_);
        const uint32_t length = uint32_t(n[0]) | uint32_t(n[1]) << 8 | uint32_t(n[2]) << 16 | uint32_t(n[3]) << 24;
        if (!length || length > kAssetMost) throw std::runtime_error("Invalid static idle artwork length: " + path_);
        if (theme != name) { file.seekg(length, std::ios::cur); continue; }
        std::vector<uint8_t> packed(length), planes(size_t(w) * h * 3);
        if (!file.read(reinterpret_cast<char*>(packed.data()), std::streamsize(length)) ||
            !inflate_exactly(packed.data(), packed.size(), planes.data(), planes.size()))
            throw std::runtime_error("Cannot read static idle artwork: " + path_);
        pixels_.assign(size_t(w) * h * 4, 255);
        for (int c = 0; c < 3; ++c) {
            const uint8_t* in = planes.data() + size_t(w) * h * c;
            for (int y = 0; y < h; ++y) {
                uint8_t* row = pixels_.data() + size_t(w) * y * 4 + c;
                const uint8_t* above = y ? row - size_t(w) * 4 : nullptr;
                int left = 0;
                for (int x = 0; x < w; ++x) {
                    left = uint8_t(*in++ + ((left + (above ? above[x * 4] : 0)) >> 1));
                    row[x * 4] = uint8_t(left);
                }
            }
        }
        use_pixels(theme, w, h, model);
        return true;
    }
    throw std::runtime_error("Static idle theme missing; rebuild assets: " + theme);
}
bool IdleScene::prepare(const Model& model, uint64_t now) {
    text_.begin_frame();
    if (!paints(model, now)) return false;
    const std::string theme = hud_theme_at(model.theme).name;
    if (loaded_theme_ == theme) return false;
    if (!loaded_theme_.empty() && model.pending("theme")) return false;
    // Replace only between synchronous LVGL refreshes, never in a draw callback.
    drop_image();
    std::ifstream file(path_, std::ios::binary);
    if (!file) { loaded_theme_ = theme; return true; } // Minimal installs show a text wordmark.
    uint8_t header[20]{};
    auto word = [&](int offset) { return uint32_t(header[offset]) | uint32_t(header[offset + 1]) << 8 |
        uint32_t(header[offset + 2]) << 16 | uint32_t(header[offset + 3]) << 24; };
    if (!file.read(reinterpret_cast<char*>(header), sizeof(header)) || std::memcmp(header, "KUIB", 4) ||
        (word(4) != 1 && word(4) != 2 && word(4) != 3) || word(8) < unsigned(width_) || word(12) < unsigned(height_) ||
        word(8) > 4096 || word(12) > 2160 || width_ < 1 || height_ < 1 || !word(16) || word(16) > 64)
        throw std::runtime_error("Invalid static idle artwork: " + path_);
    // Baked at the screen's size; a smaller view (Picture Size) takes it
    // shrunk, once per theme.
    const int baked_w = int(word(8)), baked_h = int(word(12));
    const uint64_t bytes = uint64_t(baked_w) * baked_h * 4;
    if (word(4) == 3) return load_packed(file, theme, word(16), baked_w, baked_h, model);
    const uint64_t length = 20 + word(16) * (32 + bytes);
    file.seekg(0, std::ios::end);
    if (file.tellg() != std::streamoff(length)) throw std::runtime_error("Invalid static idle artwork length: " + path_);
    file.seekg(20);
    for (uint32_t i = 0; i < word(16); ++i) {
        char name[32]{};
        if (!file.read(name, sizeof(name)) || !std::memchr(name, 0, sizeof(name)))
            throw std::runtime_error("Invalid static idle theme: " + path_);
        if (theme == name) {
            pixels_.resize(bytes);
            if (!file.read(reinterpret_cast<char*>(pixels_.data()), pixels_.size()))
                throw std::runtime_error("Cannot read static idle artwork: " + path_);
            if (word(4) == 2 && i != 0) {
                std::array<uint8_t, 65536> chunk{};
                file.seekg(52); // Header, then the first theme's name.
                for (size_t off = 0; off < pixels_.size(); ) {
                    const size_t n = std::min(chunk.size(), pixels_.size() - off);
                    if (!file.read(reinterpret_cast<char*>(chunk.data()), std::streamsize(n)))
                        throw std::runtime_error("Truncated base idle artwork: " + path_);
                    for (size_t j = 0; j < n; ++j) pixels_[off + j] ^= chunk[j];
                    off += n;
                }
            }
            use_pixels(theme, baked_w, baked_h, model);
            return true;
        }
        file.seekg(bytes, std::ios::cur);
    }
    throw std::runtime_error("Static idle theme missing; rebuild assets: " + theme);
}
bool IdleScene::paints(const Model& model, uint64_t now) const {
    (void)now;
    // The artwork until the zoom into the picture has run (Model::reveal):
    // through the link coming up (no lock screen here: the artwork holds until
    // the picture zooms out of it) and over the first pictures until they are
    // worth showing. Once live, a stall dims the HUD instead, and the picture
    // gone a while brings the idle screen back. Never over a recording playing.
    if (!model.hud_visible() || model.scene == SceneMode::GalleryPlayback) return false;
    return model.reveal.state() != VideoReveal::State::Live;
}
bool IdleScene::zooming(const Model& model, uint64_t now) const {
    return paints(model, now) && model.reveal.state() == VideoReveal::State::Transition;
}
const uint32_t* IdleScene::artwork(const Model& model, uint64_t now) const {
    if (!paints(model, now) || model.reveal.state() != VideoReveal::State::Background ||
        pixels_.empty()) return nullptr;
    return reinterpret_cast<const uint32_t*>(pixels_.data());
}
// A row's alpha scaled by k/256 (straight alpha: colour untouched).
static void fade_row(uint32_t* out, const uint32_t* in, int n, uint32_t k) {
    int i = 0;
    if (k >= 256) { std::memcpy(out, in, size_t(n) * 4); return; }
#if defined(__ARM_NEON)
    const uint32x4_t rgb = vdupq_n_u32(0xffffffu);
    for (; i + 4 <= n; i += 4) {
        const uint32x4_t v = vld1q_u32(in + i);
        const uint32x4_t a = vshrq_n_u32(vmulq_n_u32(vshrq_n_u32(v, 24), k), 8);
        vst1q_u32(out + i, vorrq_u32(vandq_u32(v, rgb), vshlq_n_u32(a, 24)));
    }
#endif
    for (; i < n; ++i) out[i] = (((in[i] >> 24) * k >> 8) << 24) | (in[i] & 0xffffffu);
}
bool IdleScene::draw_zoom(lv_layer_t* layer, float t) {
    // The artwork zoomed into the centre and faded (VideoReveal's curves),
    // nearest pixel, stored over the cleared screen: nothing is below it.
    auto* buf = layer->draw_buf;
    if (pixels_.empty() || LV_USE_OS != LV_OS_NONE || !buf || buf->header.cf != LV_COLOR_FORMAT_ARGB8888) return false;
    for (auto* task = layer->draw_task_head; task; task = task->next)
        if (task->state != LV_DRAW_TASK_STATE_READY) return false;
    const lv_area_t& c = layer->_clip_area;
    const lv_area_t& b = layer->buf_area;
    const lv_area_t a{std::max(c.x1, b.x1), std::max(c.y1, b.y1), std::min(c.x2, b.x2), std::min(c.y2, b.y2)};
    if (a.x1 > a.x2 || a.y1 > a.y2) return true;
    const float zoom = VideoReveal::zoom(t);
    const uint32_t k = uint32_t(std::lround(VideoReveal::alpha(t) * 256));
    if (k == 0) return true;   // faded out: the cleared screen is the picture
    if (columns_.size() != size_t(width_)) columns_.resize(width_);
    if (faded_.size() != size_t(width_)) faded_.resize(width_);
    const float cx = (width_ - 1) * 0.5f, cy = (height_ - 1) * 0.5f;
    for (int x = a.x1; x <= a.x2; ++x)
        columns_[x] = std::clamp(int(std::lround(cx + (x - cx) / zoom)), 0, width_ - 1);
    // The source columns this area needs: one span, a narrower one the
    // further in the zoom is. It is faded once into a cached row, then picked
    // from; memory, not arithmetic, is what this costs on the AR9311.
    const int s0 = columns_[a.x1], span = columns_[a.x2] - s0 + 1, w = a.x2 - a.x1 + 1;
    const bool identity = span == w;   // one source pixel per screen pixel
    for (int x = a.x1; x <= a.x2; ++x) columns_[x] -= s0;
    const auto* src = reinterpret_cast<const uint32_t*>(pixels_.data());
    // Zoomed in, screen rows repeat the one above (the same source row): each
    // source row is made once, then copied down.
    const uint32_t* made = nullptr;
    int made_sy = -1;
    const size_t bytes = size_t(w) * 4;
    for (int y = a.y1; y <= a.y2; ++y) {
        const int sy = std::clamp(int(std::lround(cy + (y - cy) / zoom)), 0, height_ - 1);
        uint32_t* out = reinterpret_cast<uint32_t*>(buf->data + size_t(y - layer->buf_area.y1) * buf->header.stride) +
                        (a.x1 - layer->buf_area.x1);
        if (sy == made_sy) { std::memcpy(out, made, bytes); continue; }
        const uint32_t* row = src + size_t(sy) * width_ + s0;
        made = out; made_sy = sy;
        if (identity && k >= 256) { std::memcpy(out, row, bytes); continue; }
        uint32_t* f = identity ? out : faded_.data();
        fade_row(f, row, span, k);
        if (identity) continue;
        const int* col = columns_.data() + a.x1;
        int x = 0;
        for (; x + 4 <= w; x += 4) {
            out[x] = f[col[x]]; out[x + 1] = f[col[x + 1]];
            out[x + 2] = f[col[x + 2]]; out[x + 3] = f[col[x + 3]];
        }
        for (; x < w; ++x) out[x] = f[col[x]];
    }
    return true;
}
void IdleScene::draw(lv_layer_t* layer, const Model& model, uint64_t now) {
    if (!paints(model, now)) return;
    const auto& theme = hud_theme_at(model.theme);
    if (zooming(model, now)) {
        const float t = model.reveal.progress(now);
        if (pixels_.empty() || draw_zoom(layer, t)) return;
        // Elsewhere than the AR9311's own buffer: LVGL scales it (slowly).
        lv_draw_image_dsc_t d; lv_draw_image_dsc_init(&d); d.src = &image_;
        d.scale_x = d.scale_y = uint32_t(LV_SCALE_NONE * VideoReveal::zoom(t));
        d.pivot = {width_ / 2, height_ / 2};
        d.opa = lv_opa_t(std::lround(VideoReveal::alpha(t) * 255));
        lv_area_t area{0, 0, width_ - 1, height_ - 1};
        lv_draw_image(layer, &d, &area);
        return;
    }
    if (!pixels_.empty()) {
        lv_draw_image_dsc_t d; lv_draw_image_dsc_init(&d); d.src = &image_;
        lv_area_t area{0, 0, width_ - 1, height_ - 1};
        lv_draw_image(layer, &d, &area);
    } else {
        const float size = height_ * 0.17f, advance = text_.advance("fpvOS") * size / canopy::kFontPixels;
        const float x = (width_ - advance) / 2;
        text_.canvas(layer, "fpv", x, height_ * 0.51f, size, false, theme.text, 1);
        text_.canvas(layer, "OS", x + text_.advance("fpv") * size / canopy::kFontPixels, height_ * 0.51f, size, false, theme.accent, 1);
    }
}
}
