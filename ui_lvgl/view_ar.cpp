// AR's strip and panel (ui/ar_launcher.hpp) in LVGL: laid out as the VRX Pro's (hud/osd_ar_launcher.cpp) and moving as
// they do there; what is the same as in the frame before is not painted again.
#ifdef KESTREL_AR
#include "view.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "ui/canopy.hpp"
#include "ui/hud_theme.hpp"

namespace kestrel_ui {
namespace {
lv_color_t colour(const float* c) { return lv_color_make(uint8_t(std::clamp(c[0], 0.f, 1.f) * 255 + 0.5f), uint8_t(std::clamp(c[1], 0.f, 1.f) * 255 + 0.5f), uint8_t(std::clamp(c[2], 0.f, 1.f) * 255 + 0.5f)); }
lv_opa_t opa(float a) { return lv_opa_t(std::clamp(a * 255.0f + 0.5f, 0.0f, 255.0f)); }
bool same(const PageOp& a, const PageOp& b) {
    return a.kind == b.kind && a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h && a.size == b.size && a.align == b.align && a.alpha == b.alpha &&
           a.clip0 == b.clip0 && a.clip1 == b.clip1 && a.small == b.small && a.rgb[0] == b.rgb[0] && a.rgb[1] == b.rgb[1] && a.rgb[2] == b.rgb[2] && a.text == b.text;
}
lv_area_t whole(float x0, float y0, float x1, float y1) { return { int32_t(std::floor(x0)), int32_t(std::floor(y0)), int32_t(std::ceil(x1)), int32_t(std::ceil(y1)) }; }
}  // namespace

lv_area_t View::page_area(const PageOp& o) {
    switch (o.kind) {
    case PageOp::Text:  return text_.canvas_area(o.text, o.align == 1 ? o.x - text_.canvas_advance(o.text, o.size) / 2 : o.x, o.y, o.size, o.align == 2);
    case PageOp::Line:  return whole(std::min(o.x, o.w) - o.size, std::min(o.y, o.h) - o.size, std::max(o.x, o.w) + o.size, std::max(o.y, o.h) + o.size);
    case PageOp::Slab:  return whole(o.x - o.size, o.y, o.x + o.w + o.size, o.y + o.h);
    case PageOp::Image: return whole(std::max(o.x, o.clip0), o.y, std::min(o.x + o.w, o.clip1), o.y + o.h);
    case PageOp::Frame: return whole(o.x - o.size, o.y - o.size, o.x + o.w + o.size, o.y + o.h + o.size);
    default:            return whole(o.x, o.y, o.x + o.w, o.y + o.h);
    }
}

// The shades right over a cover, or over two in one place, one on its way to the other, out of the list: one for each of
// what is left in it. Only where the picture comes out the same: shades from side to side of it, in the colour that is
// under it; or one cover on a box of its own, which is then in it too.
std::vector<View::Over> View::take_overs(std::vector<PageOp>* ops) {
    std::vector<PageOp> out;
    std::vector<Over> overs;
    const auto rgb = [](const float* c) { const auto v = colour(c); return uint32_t(v.red) << 16 | uint32_t(v.green) << 8 | v.blue; };
    const auto box = [](const PageOp& a, const PageOp& b) { return std::fabs(a.x - b.x) < 1 && std::fabs(a.y - b.y) < 1 && std::fabs(a.w - b.w) < 1 && std::fabs(a.h - b.h) < 1; };
    for (size_t i = 0; i < ops->size(); i++) {
        const PageOp& o = (*ops)[i];
        size_t images = i, end = i;
        while (images < ops->size() && (*ops)[images].kind == PageOp::Image && box((*ops)[images], o)) images++;
        for (end = images; end < ops->size() && (*ops)[end].kind == PageOp::Shade; ) end++;
        const int w = int(std::lround(o.w)), h = int(std::lround(o.h));
        bool can = images > i && end > images && w > 1 && h > 1;
        Over v;
        const PageOp* under = nullptr;
        if (can) {
            const float x0 = std::max(o.x, o.clip0), x1 = std::min(o.x + o.w, o.clip1);
            for (size_t k = out.size(); k > 0 && !under; k--) {
                const PageOp& f = out[k - 1];
                if (f.kind == PageOp::Fill && f.x <= x0 + 1 && f.x + f.w >= x1 - 1 && f.y <= o.y + 1 && f.y + f.h >= o.y + o.h - 1) under = &f;
            }
            const uint32_t ground = rgb((*ops)[images].rgb);
            const bool own = under && under == &out.back() && std::fabs(under->h - o.h) < 2 && images == i + 1;
            can = under && under->alpha > 0.999f && (own || rgb(under->rgb) == ground);
            v.across.assign(size_t(w), 256), v.down.assign(size_t(h), 256);
            v.ground = ground, v.under = own ? rgb(under->rgb) : ground;
            if (own) v.alpha = int(std::lround(o.alpha * 256));
            for (size_t k = images; can && k < end; k++) {
                const PageOp& s = (*ops)[k];
                can = rgb(s.rgb) == ground && (s.align ? s.x <= x0 + 1 && s.x + s.w >= x1 - 1 : s.y <= o.y + 1 && s.y + s.h >= o.y + o.h - 1);
                auto& line = s.align ? v.down : v.across;
                const int from = int(std::lround(s.align ? s.y - o.y : s.x - o.x)), n = int(std::lround(s.align ? s.h : s.w));
                for (int j = 0; j < n; j++) {
                    if (from + j < 0 || from + j >= int(line.size())) continue;
                    const float a = s.alpha + (s.size - s.alpha) * (float(j) + 0.5f) / float(n);
                    line[size_t(from + j)] = uint16_t(std::lround(float(line[size_t(from + j)]) * (1 - std::clamp(a, 0.0f, 1.0f))));
                }
            }
            if (can) {
                const bool mine = own;
                for (size_t k = i; k < images; k++) { out.push_back((*ops)[k]); overs.push_back(v); if (mine) out.back().alpha = 1; }
                i = end - 1;
                continue;
            }
        }
        out.push_back(o);
        overs.emplace_back();
    }
    *ops = std::move(out);
    return overs;
}

// The covers this frame draws (or soon will: those that cannot be seen), each at its size, the part of it that fills its
// box; what it does not want goes. Whether one that is drawn has come, or is still to.
bool View::update_covers(const std::vector<PageOp>& ops, const std::vector<Over>& overs, std::vector<bool>* made) {
    for (auto& [key, c] : covers_) c.wanted = false;
    for (auto& [key, c] : cuts_) c.wanted = false;
    if (cover_coming_.valid() && cover_coming_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        auto image = cover_coming_.get();
        const auto c = covers_.find(cover_named_);
        if (c != covers_.end()) c->second.image = std::move(image);
    }
    decltype(covers_)::value_type* next = nullptr;
    bool seen = false;
    for (size_t i = 0; i < ops.size(); i++) {
        const auto& o = ops[i];
        const int w = int(std::lround(o.w)), h = int(std::lround(o.h));
        if (o.kind != PageOp::Image || w < 2 || h < 2) continue;
        auto& at = *covers_.try_emplace({ o.text, w <= 320 }).first;
        at.second.wanted = true;
        const bool drawn = o.alpha > 0.003f;
        if (!at.second.asked && (!next || (drawn && !seen))) next = &at, seen = drawn;
        if (!drawn || !at.second.image) continue;
        const auto& in = *at.second.image;
        auto& cut = cuts_[{ o.text, w, h }];
        cut.wanted = true;
        if (cut.from == at.second.image && cut.over == overs[i]) continue;
        cut.from = at.second.image, cut.over = overs[i], (*made)[i] = true;
        const float k = std::max(float(w) / float(in.width), float(h) / float(in.height)), cw = float(w) / k, ch = float(h) / k;
        auto out = scale_picture(in, w, h, (float(in.width) - cw) / 2, (float(in.height) - ch) / 2, cw, ch);
        const Over& v = cut.over;
        if (!v.across.empty()) {
            auto& px = const_cast<media::Thumbnail&>(*out).argb;   // (just made, and nobody else's)
            for (int y = 0; y < h; y++) {
                uint32_t* p = &px[size_t(y) * size_t(w)];
                const uint32_t left = v.down[size_t(y)];
                for (int x = 0; x < w; x++) {
                    const uint32_t t = left * v.across[size_t(x)] >> 8, a = t * uint32_t(v.alpha) >> 8, u = t - a, g = 256 - t;
                    const uint32_t rb = ((p[x] & 0xff00ff) * a + (v.under & 0xff00ff) * u + (v.ground & 0xff00ff) * g) >> 8 & 0xff00ff;
                    const uint32_t gr = ((p[x] >> 8 & 0xff) * a + (v.under >> 8 & 0xff) * u + (v.ground >> 8 & 0xff) * g) & 0xff00;
                    p[x] = 0xff000000u | rb | gr;
                }
            }
        }
        set_picture(cut.pic, std::move(out));   // (said to have an alpha, all of it 255: argb_blend.c, which is fast, takes only those)
    }
    for (auto c = cuts_.begin(); c != cuts_.end();) {
        if (!c->second.wanted) { set_picture(c->second.pic, nullptr); c = cuts_.erase(c); } else ++c;
    }
    for (auto c = covers_.begin(); c != covers_.end();) {   // (the small ones are a twelfth of a whole one: kept)
        if (!c->second.wanted && !c->first.second) c = covers_.erase(c); else ++c;
    }
    if (next && !cover_coming_.valid()) {
        next->second.asked = true;
        cover_named_ = next->first;
        if (auto unpack = ar_cover ? ar_cover(next->first.first, next->first.second) : nullptr)
            cover_coming_ = std::async(std::launch::async, [unpack]() -> std::shared_ptr<const media::Thumbnail> {
                auto t = std::make_shared<media::Thumbnail>();
                t->argb = unpack(&t->width, &t->height);
                if (t->argb.empty()) return nullptr;
                return t;
            });
    }
    return next || cover_coming_.valid();
}

void View::drop_covers() {
    if (cover_coming_.valid()) cover_coming_.get();
    for (auto& [key, c] : cuts_) set_picture(c.pic, nullptr);
    cuts_.clear();
    covers_.clear();
}

void View::draw_page(lv_layer_t* layer) {
    const lv_area_t clip = layer->_clip_area;
    for (size_t i = 0; i < page_.size(); i++) {
        const PageOp& o = page_[i];
        const lv_area_t& at = page_at_[i];
        if (o.alpha <= 0.003f && o.kind != PageOp::Shade) continue;
        if (at.x2 < clip.x1 || at.x1 > clip.x2 || at.y2 < clip.y1 || at.y1 > clip.y2) continue;
        const auto box = [&](float x, float y, float w, float h, float a) {
            lv_draw_rect_dsc_t d;
            lv_draw_rect_dsc_init(&d);
            d.bg_color = colour(o.rgb), d.bg_opa = opa(a), d.border_opa = LV_OPA_TRANSP;
            const lv_area_t r{ int32_t(std::lround(x)), int32_t(std::lround(y)), int32_t(std::lround(x + w)) - 1, int32_t(std::lround(y + h)) - 1 };
            if (r.x2 >= r.x1 && r.y2 >= r.y1) lv_draw_rect(layer, &d, &r);
        };
        const auto triangle = [&](float x0, float y0, float x1, float y1, float x2, float y2) {
            lv_draw_triangle_dsc_t t;
            lv_draw_triangle_dsc_init(&t);
            t.p[0] = { lv_value_precise_t(x0), lv_value_precise_t(y0) }, t.p[1] = { lv_value_precise_t(x1), lv_value_precise_t(y1) }, t.p[2] = { lv_value_precise_t(x2), lv_value_precise_t(y2) };
            t.bg_color = colour(o.rgb), t.bg_opa = opa(o.alpha);
            lv_draw_triangle(layer, &t);
        };
        switch (o.kind) {
        case PageOp::Fill: box(o.x, o.y, o.w, o.h, o.alpha); break;
        case PageOp::Frame: {
            const float t = std::max(1.0f, std::round(o.size));
            box(o.x, o.y, o.w, t, o.alpha), box(o.x, o.y + o.h - t, o.w, t, o.alpha), box(o.x, o.y + t, t, o.h - 2 * t, o.alpha), box(o.x + o.w - t, o.y + t, t, o.h - 2 * t, o.alpha);
            break;
        }
        case PageOp::Slab:   // its middle, and the slants beside it
            box(o.x, o.y, o.w, o.h, o.alpha);
            if (o.size > 0.5f) triangle(o.x, o.y, o.x - o.size, o.y + o.h, o.x, o.y + o.h), triangle(o.x + o.w, o.y, o.x + o.w, o.y + o.h, o.x + o.w + o.size, o.y + o.h);
            break;
        case PageOp::Line: {
            lv_draw_line_dsc_t d;
            lv_draw_line_dsc_init(&d);
            d.color = colour(o.rgb), d.opa = opa(o.alpha), d.width = std::max(1, int(std::lround(o.size)));
            d.p1 = { lv_value_precise_t(o.x), lv_value_precise_t(o.y) }, d.p2 = { lv_value_precise_t(o.w), lv_value_precise_t(o.h) };
            lv_draw_line(layer, &d);
            break;
        }
        case PageOp::Shade: {
            lv_draw_rect_dsc_t d;
            lv_draw_rect_dsc_init(&d);
            d.border_opa = LV_OPA_TRANSP, d.bg_opa = LV_OPA_COVER;
            d.bg_grad.dir = o.align ? LV_GRAD_DIR_VER : LV_GRAD_DIR_HOR;
            d.bg_grad.stops_count = 2;
            d.bg_grad.stops[0] = { colour(o.rgb), opa(o.alpha), 0 }, d.bg_grad.stops[1] = { colour(o.rgb), opa(o.size), 255 };
            const lv_area_t r{ int32_t(std::lround(o.x)), int32_t(std::lround(o.y)), int32_t(std::lround(o.x + o.w)) - 1, int32_t(std::lround(o.y + o.h)) - 1 };
            if (r.x2 >= r.x1 && r.y2 >= r.y1) lv_draw_rect(layer, &d, &r);
            break;
        }
        case PageOp::Image: {
            const auto c = cuts_.find({ o.text, int(std::lround(o.w)), int(std::lround(o.h)) });
            if (c == cuts_.end() || !c->second.pic.image) break;
            const Picture* p = &c->second.pic;
            const lv_area_t from = layer->_clip_area, part{ int32_t(std::lround(std::max(o.x, o.clip0))), from.y1, int32_t(std::lround(std::min(o.x + o.w, o.clip1))) - 1, from.y2 };
            const lv_area_t cut{ std::max(from.x1, part.x1), from.y1, std::min(from.x2, part.x2), from.y2 };
            if (cut.x1 > cut.x2) break;
            layer->_clip_area = cut;
            lv_draw_image_dsc_t d;
            lv_draw_image_dsc_init(&d);
            d.src = &p->dsc, d.opa = opa(o.alpha);
            const int x = int(std::lround(o.x)), y = int(std::lround(o.y));
            const lv_area_t r{ x, y, x + p->image->width - 1, y + p->image->height - 1 };
            lv_draw_image(layer, &d, &r);
            layer->_clip_area = from;
            break;
        }
        case PageOp::Text:
            text_.canvas(layer, o.text, o.align == 1 ? o.x - text_.canvas_advance(o.text, o.size) / 2 : o.x, o.y, o.size, o.align == 2, o.rgb, o.alpha);
            break;
        case PageOp::Whole: break;   // (the VRX Pro's)
        }
    }
}

// Each frame, dt seconds after the one before.
void View::update_page(float dt) {
    const ArLauncher& a = model_.backend.ar;
    const bool open = model_.menu_open && model_.launcher_open;
    const bool other = model_.menu_open && !model_.launcher_open;
    const float before[] = { page_strip_, page_up_, page_hints_, page_arm_ };
    const auto go = [&](float& v, bool up, float seconds) {
        const float to = up ? 1.0f : 0.0f;
        if (v == to) return;
        const float step = (v == 1.0f - to ? std::min(dt, 1.0f / 60.0f) : dt) / seconds;
        v = std::clamp(v + (up ? step : -step), 0.0f, 1.0f);
    };
    go(page_up_, open, 0.34f);
    bool moving = false;
    if (page_up_ <= 0.003f) page_ease_.closed(); else moving = page_ease_.step(a, model_.launcher_at, dt);
    const bool up = open || (!other && model_.menu.hud.ar_gates && a.on && a.strip && model_.ar_main && !model_.image.showing() && model_.prompt.empty());
    go(page_strip_, up, 0.24f);
    go(page_hints_, a.hints, 0.24f);
    go(page_arm_, a.armed, float(canopy::kArmWipeUs) / 1e6f);
    const bool seen = page_strip_ > 0.003f || page_up_ > 0.003f;
    for (const float* v : { &page_strip_, &page_up_, &page_hints_, &page_arm_ }) moving = moving || *v != before[v == &page_strip_ ? 0 : v == &page_up_ ? 1 : v == &page_hints_ ? 2 : 3];
    animating_ = animating_ || (seen && moving);
    hidden_page_ = !seen;
    if (seen == lv_obj_has_flag(page_object_, LV_OBJ_FLAG_HIDDEN)) { if (seen) lv_obj_remove_flag(page_object_, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(page_object_, LV_OBJ_FLAG_HIDDEN); }
    if (!seen) { page_.clear(), page_at_.clear(); if (!covers_.empty()) drop_covers(); return; }
    const auto ease = [](float t) { return t * t * (3.0f - 2.0f * t); };
    ArRise rise;
    rise.strip = ease(page_strip_), rise.hints = ease(page_hints_), rise.panel = ease(page_up_), rise.armed = page_arm_;
    page_ease_.to(&rise);
    std::vector<PageOp> now = ar_panel_page(a, model_.launcher_at, rise, 0, 0, float(width_), float(height_), ui_scale_, ar_strip_end(float(width_), float(height_), ui_scale_, place_),
                                            hud_theme_at(model_.theme), [this](const std::string& s, float px) { return text_.canvas_advance(s, px); });
    const auto overs = take_overs(&now);
    std::vector<bool> made(now.size());   // (a cover that comes in this frame is painted in it)
    animating_ = update_covers(now, overs, &made) || animating_;
    std::vector<lv_area_t> at;
    at.reserve(now.size());
    for (const auto& o : now) at.push_back(page_area(o));
    const size_t n = std::max(now.size(), page_.size());
    int changed = 0;
    lv_area_t all{ 1, 1, 0, 0 };
    const auto repaint = [&](const lv_area_t& r) {
        if (r.x2 < r.x1 || r.y2 < r.y1) return;
        if (changed++ < 24) lv_obj_invalidate_area(page_object_, &r);
        if (all.x2 < all.x1) all = r; else all = { std::min(all.x1, r.x1), std::min(all.y1, r.y1), std::max(all.x2, r.x2), std::max(all.y2, r.y2) };
    };
    for (size_t i = 0; i < n; i++) {
        if (i < now.size() && i < page_.size() && same(now[i], page_[i]) && !made[i]) continue;
        if (i < page_.size()) repaint(page_at_[i]);
        if (i < now.size()) repaint(at[i]);
    }
    if (changed > 24) lv_obj_invalidate_area(page_object_, &all);
    page_ = std::move(now), page_at_ = std::move(at);
}
}  // namespace kestrel_ui
#endif
