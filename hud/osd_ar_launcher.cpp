// AR's strip and panel (ui/ar_launcher.hpp) on this receiver: what they say - for each game what
// the quad still lacks, before it is chosen, the best so far, what is set, how the quad knows where
// it is - and both painted. They are laid out in ui/ar_launcher.cpp; their keys are the model's.
#include "ar/calib.hpp"
#include "ar/ceiling.hpp"
#include "ar/session.hpp"
#include "ar/status.hpp"
#include "hud/ar_panel.hpp"
#include "hud/ar_covers.hpp"
#include "hud/ar_view.hpp"
#include "hud/osd_detail.hpp"
#include "hud/settings.hpp"
#include "sound/game_sound.hpp"
#include "region/zones.hpp"
#include "ui/canopy.hpp"
#include "ui/hud_theme.hpp"

using kestrel_ui::ArLauncher;

bool OSD::ar_main() const {
    return test_launcher_ || !gallery_.active();
}

// Under osd_mutex, five times a second while AR is on, and at each key.
void OSD::ar_launcher_fill(ArLauncher* out) {
    if (test_launcher_) { *out = *test_launcher_; return; }
    ArPanelFacts f;
    f.mods = ar_mods();
    f.chosen = ar_choice();
    f.by_picture = [this](int game) { return ar_by_picture(game); };
    f.now = get_time_us();
    f.power = ar_power_;
    f.armed = arm_seen_ == 1;
    f.analog = analog_on();
    f.linked = osd_vars.radio_link.state == gnd::kLinkUp;
    if (!f.linked) arl_link_us_ = 0;
    else if (!arl_link_us_) arl_link_us_ = f.now;
    f.link_us = arl_link_us_;
    f.open_us = arl_open_us_;
    f.session = ar_now(osd_vars.radio_link.peer_mac);
    f.area = ar_area_;
    // What is known of the quad, as draw_ar has it (hud/osd_ar.cpp).
    uint64_t us[MspOsd::kTelemGroups];
    f.msp = msp_osd.polled(us);
    f.msp_us = us;
    f.unit = &air_unit_;
    f.sei_us = ar_sei_us_;
    f.answers_hz = ar_answers_hz_;
    f.baro = settings_.get(hud::setting::ar_baro);
    f.no_gps = settings_.get(hud::setting::ar_no_gps);
    f.fov = settings_.get(hud::setting::ar_fov_deg);
    f.gps_fixed = ar_gps_fixed_;
    f.word = ar_word_.load();
    f.gyro = ar_gyro_;
    f.sounds = ar_sounds_.load();
    if (f.sounds > 0) {
        sound::GameSound::instance().warm();
        f.sound_note = sound::GameSound::instance().trouble();   // (with a screen that takes none, the games are silent)
    }
    f.area_ask_us = ar_area_ask_us_;
    f.said = arl_said_;
    f.said_us = arl_said_us_;
    f.strip = &ar_strip_;
    *out = ar_panel_fill(f);
    // (a mod taken off, the game stopped with its page open: the cursor where there is something)
    if (out == &ui_.backend.ar) kestrel_ui::ar_cursor_fit(*out, &ui_.launcher_at);
}

// Under osd_mutex, each frame.
void OSD::ar_strip_tick(uint64_t now) {
    ar_power_now_.store(ar_power_);
    if (test_launcher_) { ui_.backend.ar = *test_launcher_; return; }
    if (!ar_power_) { ui_.backend.ar.on = ui_.backend.ar.strip = false; return; }
    if (now - ar_strip_us_ < 200000) return;
    ar_strip_us_ = now;
    ar_launcher_fill(&ui_.backend.ar);
}

void OSD::paint_page(const std::vector<kestrel_ui::PageOp>& page) {
    if (!ar_covers_) ar_covers_ = std::make_unique<ArCovers>(*canvas_);
    ar_covers_->begin(ar_mods(), test_launcher_.has_value(), ui_arl_ > 0.003f && ui_arl_ < 0.97f);
    for (const auto& o : page) switch (o.kind) {
        case kestrel_ui::PageOp::Fill:  px_fill(o.x, o.y, o.w, o.h, o.rgb, o.alpha); break;
        case kestrel_ui::PageOp::Frame: px_frame(o.x, o.y, o.w, o.h, o.size, o.rgb, o.alpha); break;
        case kestrel_ui::PageOp::Slab: {
            const float q[8] = {o.x, o.y, o.x + o.w, o.y, o.x + o.w + o.size, o.y + o.h, o.x - o.size, o.y + o.h};
            px_quad(q, o.rgb, o.alpha);
            break;
        }
        case kestrel_ui::PageOp::Line:  px_line(o.x, o.y, o.w, o.h, o.size, o.rgb, o.alpha); break;
        case kestrel_ui::PageOp::Shade: {   // o.alpha at the left (top), o.size at the other side
            const float x1 = o.x + o.w, y1 = o.y + o.h, b = o.align ? o.alpha : o.size, c = o.align ? o.size : o.alpha;   // top right, foot left
            px_vertex(o.x, o.y, o.rgb, o.alpha); px_vertex(x1, o.y, o.rgb, b);  px_vertex(x1, y1, o.rgb, o.size);
            px_vertex(o.x, o.y, o.rgb, o.alpha); px_vertex(x1, y1, o.rgb, o.size); px_vertex(o.x, y1, o.rgb, c);
            break;
        }
        case kestrel_ui::PageOp::Image: {
            float iw = 0, ih = 0, there = 0;
            const render::ImageId im = ar_covers_->get(o.text, o.small, &iw, &ih, &there);
            if (there < 1) { signal_render(prof::kWakeAnim); if (o.alpha > 0.003f) arl_coming_ = true; }
            const float x0 = std::max(o.x, o.clip0), x1 = std::min(o.x + o.w, o.clip1), a = o.alpha * there;
            if (!im || a <= 0.003f || x1 <= x0 || o.h <= 0) break;
            px_flush();
            // As much of the picture as fills the box, the rest of it off both sides alike.
            const float k = std::max(o.w / iw, o.h / ih), uw = o.w / (iw * k), vh = o.h / (ih * k), u = (1 - uw) / 2, v = (1 - vh) / 2;
            const float u0 = u + uw * (x0 - o.x) / o.w, u1 = u + uw * (x1 - o.x) / o.w, H = (float)px_H_;
            const float q[20] = { x0, H - o.y - o.h, 0, u0, v + vh,  x1, H - o.y - o.h, 0, u1, v + vh,  x0, H - o.y, 0, u0, v,  x1, H - o.y, 0, u1, v };
            canvas_->image_quad(im, q, 1, 1, 1, a);
            break;
        }
        case kestrel_ui::PageOp::Whole: {   // (its rows of the screen, from its top edge there, moved down to y)
            px_flush();
            const float W = (float)px_W_, H = (float)px_H_, u0 = o.x / W, u1 = (o.x + o.w) / W, v1 = 1 - arl_kept_top_ / H, v0 = v1 - o.h / H;
            const float q[20] = { o.x, H - o.y - o.h, 0, u0, v0,  o.x + o.w, H - o.y - o.h, 0, u1, v0,  o.x, H - o.y, 0, u0, v1,  o.x + o.w, H - o.y, 0, u1, v1 };
            canvas_->copy_quad(arl_kept_tex_, q, px_mvp_, o.alpha);
            canvas_->set_transform(px_mvp_);
            break;
        }
        case kestrel_ui::PageOp::Text:  px_text(o.text.c_str(), o.x, o.y, o.size, o.align, o.rgb, o.alpha, o.size > 46); break;   // (a title: sharp)
    }
}

// The strip is up and the panel is not: what the panel will say first, as it opens on the game that is on
// (ui/controller.cpp), made ready. Its words and the pictures were all made in the first
// frames of its way up otherwise.
void OSD::ar_panel_warm(Frame& f, uint64_t now) {
    if (test_launcher_ || ui_strip_ < 1.0f || arl_arm_ == 1) return;   // (not while the strip moves)
    if (now - arl_warm_us_ > 250000) {
        arl_warm_us_ = now;
        arl_warm_at_ = 0;
        pthread_mutex_lock(&osd_mutex);
        const ArLauncher a = ui_.backend.ar;
        pthread_mutex_unlock(&osd_mutex);
        kestrel_ui::ArRise up;
        up.strip = up.panel = 1;
        int x, y, w, h;
        dev->picture_rect(f.screen_w, f.screen_h, x, y, w, h);
        arl_warm_ = kestrel_ui::ar_panel_page(a, kestrel_ui::ar_cursor_at(a, a.chosen == ArLauncher::kNone ? 0 : a.chosen), up, (float)x, (float)y, (float)w, (float)h, osd_vars.ui_scale,
                                              kestrel_ui::ar_strip_end((float)w, (float)h, osd_vars.ui_scale, f.edges), hud_theme_current(),
                                              [this](const std::string& s, float px) { return px_text_w(s.c_str(), px); });
    }
    if (!ar_covers_) ar_covers_ = std::make_unique<ArCovers>(*canvas_);
    ar_covers_->begin(ar_mods(), false);
    float iw, ih, there;
    for (const auto& o : arl_warm_) if (o.kind == kestrel_ui::PageOp::Image) ar_covers_->get(o.text, o.small, &iw, &ih, &there);
    for (int made = 0; arl_warm_at_ < arl_warm_.size() && made < 2; arl_warm_at_++) {
        const auto& o = arl_warm_[arl_warm_at_];
        if (o.kind == kestrel_ui::PageOp::Text && !o.text.empty()) made += canvas_->cache_text(o.text.c_str(), o.size > 46);
    }
}

// Over the HUD and the menu: the strip, the panel, and AR Courses' page over that.
void OSD::draw_ar_panel(Frame& f) {
    // The strip's outline is the blades' rails' colour, and turns with them (hud/hud_canopy.cpp): the
    // same arm state, seen the same frame, over the same time. Going unknown and back is no change.
    const uint64_t now = get_time_us();
    const int arm = msp_osd.get_telem().arm;
    if (arm != arl_arm_) {
        if (arl_arm_ == -2) arl_arm_us_ = 0;
        else if ((arm == 1) != (arl_arm_ == 1)) arl_arm_us_ = now;
        arl_arm_ = arm;
    }
    if (ui_arl_ <= 0) {
        arl_kept_ = Kept::No;
        if (arl_kept_tex_) { canvas_->free_image(arl_kept_tex_); arl_kept_tex_ = 0; }
    }
    if (ui_strip_ <= 0.003f && !ar_panel_up()) return;
    if (!ar_panel_up()) ar_panel_warm(f, now);
    pthread_mutex_lock(&osd_mutex);
    const ArLauncher a = ui_.backend.ar;
    const kestrel_ui::ArCursor at = ui_.launcher_at;
    pthread_mutex_unlock(&osd_mutex);
    int x, y, w, h;
    dev->picture_rect(f.screen_w, f.screen_h, x, y, w, h);
    px_begin_xf(f.screen_w, f.screen_h, PxXf(), 1.0f);
    auto ease = [](float t) { return t * t * (3.0f - 2.0f * t); };
    const float turned = arl_arm_us_ ? std::min(1.0f, float(now - arl_arm_us_) / canopy::kArmWipeUs) : 1.0f;
    if (turned < 1.0f && ui_strip_ > 0.003f) signal_render(prof::kWakeAnim);
    kestrel_ui::ArRise rise;
    rise.strip = ease(ui_strip_);
    rise.hints = ease(ui_hints_);
    rise.panel = ease(ui_arl_);
    ui_are_.to(&rise);
    if (test_arg_ >= 0) (at.where == kestrel_ui::ArCursor::Settings ? rise.settings : at.where == kestrel_ui::ArCursor::Pick ? rise.pick : at.where == kestrel_ui::ArCursor::Check ? rise.check : rise.page) = test_arg_;
    if (test_place_ >= 0) rise.place = test_place_;
    rise.armed = arm == 1 ? turned : 1.0f - turned;
    const auto page = [&](const kestrel_ui::ArRise& r) {
        return kestrel_ui::ar_panel_page(a, at, r, (float)x, (float)y, (float)w, (float)h, osd_vars.ui_scale,
                                         kestrel_ui::ar_strip_end((float)w, (float)h, osd_vars.ui_scale, f.edges), hud_theme_current(),
                                         [this](const std::string& s, float px) { return px_text_w(s.c_str(), px); });
    };
    // On its way, what is on it is drawn once, in its first picture - which has hardly moved, should it
    // be late - and that image moved after. Drawn anew each time a picture took 13 ms, and some were late.
    // Not with a cover still to come: it would be missing.
    const bool moving = ui_arl_ > 0 && ui_arl_ < 1 && !test_launcher_;
    if (!moving) arl_kept_ = Kept::No;
    else if (arl_kept_ == Kept::No) {
        kestrel_ui::ArRise up = rise;
        up.panel = 1;
        arl_kept_top_ = kestrel_ui::ar_panel_covers(up, (float)y, (float)h, osd_vars.ui_scale);
        arl_coming_ = false;
        canvas_->unclip();
        const bool ok = canvas_->begin_layer(arl_kept_tex_, f.screen_w, f.screen_h);
        if (ok) {
            clip_picture(f.screen_w, f.screen_h);
            canvas_->blend_over();
            paint_page(page(up));
            px_flush();
        }
        canvas_->end_layer(f.screen_w, f.screen_h);
        clip_picture(f.screen_w, f.screen_h);
        px_begin_xf(f.screen_w, f.screen_h, PxXf(), 1.0f);
        arl_kept_ = ok && !arl_coming_ ? Kept::Yes : Kept::Cannot;
    }
    rise.kept = arl_kept_ == Kept::Yes;
    paint_page(page(rise));
    px_flush();
    if (ui_arp_ > 0.003f) draw_ar_page(f.screen_w, f.screen_h, (float)x, (float)y, (float)w, (float)h, ui_arp_);
    // SYSTEM > Debug's figures stay in sight, over the panel's own words: no larger than there is room for.
    if (ar_panel_up()) draw_resources(f, std::min(1.0f, f.s));
}
