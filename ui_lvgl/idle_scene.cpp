#include "idle_scene.hpp"
#include "ui/hud_theme.hpp"
#include <algorithm>
#include <array>
#include <fstream>
#include <cstring>
#include <stdexcept>

namespace kestrel_ui {
IdleScene::IdleScene(const std::string& assets, int w, int h)
    : path_(assets + "/idle-scenes.kui"), width_(w), height_(h),
      text_(assets + "/canopy-font.kuf", w, h, 512 * 1024) {}
IdleScene::~IdleScene() { drop_image(); }
void IdleScene::drop_image() {
    lv_image_cache_drop(&image_); lv_image_header_cache_drop(&image_);
    pixels_.clear(); image_ = {};
}
bool IdleScene::prepare(const Model& model, uint64_t now) {
    text_.begin_frame();
    if (!model.hud_visible() || !model.show_status(now) || model.backend.vrx.link_valid(now)) return false;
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
        (word(4) != 1 && word(4) != 2) || word(8) != unsigned(width_) || word(12) != unsigned(height_) ||
        width_ < 1 || width_ > 4096 || height_ < 1 || height_ > 2160 || !word(16) || word(16) > 64)
        throw std::runtime_error("Invalid static idle artwork: " + path_);
    const uint64_t bytes = uint64_t(width_) * height_ * 4;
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
            image_.header.magic = LV_IMAGE_HEADER_MAGIC;
            image_.header.cf = LV_COLOR_FORMAT_ARGB8888;
            image_.header.w = width_; image_.header.h = height_; image_.header.stride = width_ * 4;
            image_.data_size = pixels_.size(); image_.data = pixels_.data();
            loaded_theme_ = theme;
            return true;
        }
        file.seekg(bytes, std::ios::cur);
    }
    throw std::runtime_error("Static idle theme missing; rebuild assets: " + theme);
}
bool IdleScene::paints(const Model& model, uint64_t now) const {
    // With a link, only while the lock screen is up (Model::lock_view): once
    // this connection has had a picture, a stall dims the HUD instead.
    return model.hud_visible() && model.show_status(now) && (!model.backend.vrx.link_valid(now) || model.lock_view.acquiring);
}
const uint32_t* IdleScene::artwork(const Model& model, uint64_t now) const {
    if (!paints(model, now) || model.backend.vrx.link_valid(now) || pixels_.empty()) return nullptr;
    return reinterpret_cast<const uint32_t*>(pixels_.data());
}
void IdleScene::draw(lv_layer_t* layer, const Model& model, uint64_t now) {
    if (!paints(model, now)) return;
    const auto& theme = hud_theme_at(model.theme);
    if (model.backend.vrx.link_valid(now)) {
        // A radio link is not a decoded picture: the lock screen's words, as
        // every receiver says them (ui/idle_screen.hpp) - which stage it is in.
        const auto& f = model.backend.flight;
        const bool telemetry = f.stamp_us && now >= f.stamp_us && now - f.stamp_us < 3000000;
        const std::string title = lock_heading(),
            status = lock_stage(model.backend.vrx.connected, model.backend.vrx.frequency_mhz, true, telemetry);
        const float size = 34 * height_ / 1080.0f * std::clamp(model.ui_scale, 5, 20) / 10.0f;
        text_.canvas(layer, title, (width_ - text_.canvas_advance(title,size)) / 2,
                     height_ * 0.48f, size, false, theme.text, 1);
        text_.canvas(layer, status, (width_ - text_.canvas_advance(status,size*.5f)) / 2,
                     height_ * 0.53f, size * 0.5f, false, theme.accent, 1);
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
