// The idle screen and what stands in the HUD's place without a picture: the
// background (or the warp into the picture) and the wordmark.
#include "ui/idle_float.hpp"
#include "hud/osd_detail.hpp"

#include <algorithm>
#include <cmath>

void OSD::draw_backdrop(Frame& f) {
    auto& mvp_c = f.mvp_c;
    auto& frustum_h = f.frustum_h;
    auto& frustum_w = f.frustum_w;
    auto& vs = f.vs;
    auto& trans_t = f.trans_t;
    auto& seen_this_link = f.seen_this_link;
    // Draw background or transition
    canvas_->set_transform(mvp_c);
    // No lock screen: the idle screen stays from the link coming up until the
    // picture zooms out of it (ui/video_reveal.hpp), as on every receiver.
    // Video on this link (ten pictures since it came up) is the link
    // warning's evidence still.
    seen_this_link = hud_connected_ &&
        video_frames_.load(std::memory_order_relaxed) - connect_frames_.load(std::memory_order_relaxed) >= kFramesForVideo;
    // The time the wordmark floats by: from the idle screen coming up, and
    // held through the zoom out of it, which starts from where things are.
    if (vs == VideoState::Background) {
        // By when the frame is on the screen, not when it is drawn: the steps
        // are then as even as the refreshes.
        if (!idle_since_us_) idle_since_us_ = frame_shown_us_;
        idle_seconds_ = (frame_shown_us_ - std::min(frame_shown_us_, idle_since_us_)) * 1e-6;
        // A background video wakes the loop for each of its pictures;
        // without one the wordmark asks for its own.
        idle_floats_ = !(bg_video_enabled && bg_have_frame_);
    } else {
        idle_since_us_ = 0;
    }
    if (vs == VideoState::Background || vs == VideoState::Transition) {
        const bool warp = vs == VideoState::Transition, video = bg_video_enabled && bg_have_frame_;
        const float t = warp ? trans_t : 0.0f;
        const float dim = kestrel_ui::idle_float::kDim * kestrel_ui::idle_float::pose((float)idle_seconds_).in;
        // A video's own frames wake the loop (on_new_frame).
        if (video) {
            draw_bg_video(frustum_w, frustum_h, mvp_c, t);
            const float quad[] = { -frustum_w, -frustum_h, 0, 0, 0,   frustum_w, -frustum_h, 0, 1, 0,
                                   -frustum_w,  frustum_h, 0, 0, 1,   frustum_w,  frustum_h, 0, 1, 1 };
            canvas_->set_transform(mvp_c);
            canvas_->set_fade(1.0f);
            // (solid_quad covers by the square of its alpha: gles_2d.cpp)
            canvas_->solid_quad(quad, 0.0f, 0.0f, 0.0f, std::sqrt(dim * (warp ? kestrel_ui::VideoReveal::alpha(t) : 1.0f)));
        } else if (!warp && bg_opaque_ && dim == kestrel_ui::idle_float::kDim && (!dev || dev->picture_scale() == 100)) {
            const int w = f.screen_w, h = f.screen_h;
            if (!idle_bg_tex_ || idle_bg_w_ != w || idle_bg_h_ != h) {
                canvas_->unclip();
                const bool ok = canvas_->begin_layer(idle_bg_tex_, w, h);
                if (ok) draw_bg_png(frustum_w, frustum_h, mvp_c, 0, dim);
                canvas_->end_layer(w, h);
                clip_picture(w, h);
                idle_bg_w_ = ok ? w : 0; idle_bg_h_ = h;
            }
            const float quad[] = { -frustum_w, -frustum_h, 0, 0, 0,   frustum_w, -frustum_h, 0, 1, 0,
                                   -frustum_w,  frustum_h, 0, 0, 1,   frustum_w,  frustum_h, 0, 1, 1 };
            if (idle_bg_w_) canvas_->copy_quad(idle_bg_tex_, quad, mvp_c, 1.0f);
            else draw_bg_png(frustum_w, frustum_h, mvp_c, 0, dim);
            canvas_->set_transform(mvp_c);
        } else {
            draw_bg_png(frustum_w, frustum_h, mvp_c, t, dim);
        }
        if (warp) signal_render(prof::kWakeAnim); // keep redrawing to animate the warp
    }
    // VideoState::Live draws nothing here. The FPV frame is on its own DRM
    // plane, which the display controller composites with this one at scanout;
    // a screen recording rebuilds the same from both with RGA (screen_tap.hpp).
    //
    // This used to call draw_live_video() when dvr_screen was set, because
    // glReadPixels could not see the video plane and the capture needed a copy
    // of the video inside the GL layer. The side effect was that the video was
    // drawn TWICE - once by the hardware plane, once here on top - which made
    // the picture visibly brighter and the OSD grid show through as soon as the
    // Record Screen toggle was switched on.

    // --- IDLE TITLE: "fpvOS", floating over its octagon (ui/idle_float.hpp) ---
    // BACKGROUND: plain draw with shadow (main shader).
    // TRANSITION: stretched out from the sides on a quad of its own, fading
    //             with the same curve as the background's warp-zoom, so the
    //             letters visibly stretch away as the picture comes in.
}

// Only the middle of the wordmark's images, where the letters are
// (render_idle_title: half the width, 0.52 of the height), from their top left.
static constexpr float kWordU0 = 0.24f, kWordU1 = 0.76f, kWordV0 = 0.23f, kWordV1 = 0.77f;
static constexpr float kWordShadow = 0.007f;   // of the image's height

// Where the logo is: the wordmark (its image's size and centre), the octagon,
// and how a blade of the menu unfolding moves and shrinks both.
OSD::IdlePlace OSD::idle_place(float frustum_w, float frustum_h) const {
    auto ease = [](float t) { return t * t * (3.0f - 2.0f * t); };
    const float open_l = ease(ui_open_[0]), open_r = ease(ui_open_[1]);
    const float kPanel = 0.34f;
    IdlePlace p;
    p.pose = kestrel_ui::idle_float::pose((float)idle_seconds_);
    p.dx = (open_l - open_r) * kPanel * frustum_w;
    p.base_h = frustum_h * p.pose.word_h;
    p.base_w = p.base_h * (float)idle_title_w_ / (float)std::max(1, idle_title_h_);
    // The ink is under half the texture's width (render_idle_title);
    // fit that to 80% of what the panel leaves.
    const float fit = std::min(1.0f, 0.8f * (1.0f - kPanel) * 2.0f * frustum_w / std::max(1e-3f, p.base_w * 0.5f));
    p.k = 1.0f + (fit - 1.0f) * std::max(open_l, open_r);
    p.base_h *= p.k;
    p.base_w *= p.k;
    p.mid_x = p.dx + p.pose.word_x * frustum_h;
    p.mid_y = p.pose.word_y * frustum_h;
    p.ring_x = p.dx + p.pose.ring_x * frustum_h;
    p.ring_y = p.pose.ring_y * frustum_h;
    return p;
}

// Every pixel of a w x h frame the logo touches.
hud::Box OSD::idle_box(int w, int h) const {
    namespace fl = kestrel_ui::idle_float;
    if (!idle_title_tex_ || h <= 0) return {};
    const float aspect = (float)w / h;
    const IdlePlace p = idle_place(aspect, 1.0f);      // in half screen heights
    float x0 = p.mid_x + (kWordU0 - 0.5f) * p.base_w, x1 = p.mid_x + (kWordU1 - 0.5f) * p.base_w;
    float y0 = p.mid_y + (0.5f - kWordV1) * p.base_h, y1 = p.mid_y + (0.5f - kWordV0) * p.base_h;
    for (const fl::Point& c : fl::ring(p.pose, fl::kOuter + 1.5f / 540.0f)) {
        const float k = p.k * p.pose.ring_scale;
        x0 = std::min(x0, p.ring_x + c.x * k); x1 = std::max(x1, p.ring_x + c.x * k);
        y0 = std::min(y0, p.ring_y + c.y * k); y1 = std::max(y1, p.ring_y + c.y * k);
    }
    const float half = 0.5f * h * (dev ? dev->picture_scale() / 100.0f : 1.0f);   // (frame_begin's scale)
    return { (int)std::floor(0.5f * w + x0 * half) - 1, (int)std::floor(0.5f * h + y0 * half) - 1,
             (int)std::ceil(0.5f * w + x1 * half) + 1, (int)std::ceil(0.5f * h + y1 * half) + 1 };
}

// The wordmark as it is on the idle screen, in one image at its images' own
// size: the shadow, then the two halves in the theme's colours. Drawn once and
// again when the colours change, not six quads in every frame.
void OSD::make_idle_word(const Frame& f, const float* text, const float* accent) {
    const float ink[6] = { text[0], text[1], text[2], accent[0], accent[1], accent[2] };
    if (idle_word_tex_ && std::equal(ink, ink + 6, idle_word_ink_)) return;
    const int w = (int)std::lround((kWordU1 - kWordU0) * idle_title_w_), h = (int)std::lround((kWordV1 - kWordV0) * idle_title_h_);
    canvas_->unclip();
    if (canvas_->begin_layer(idle_word_tex_, w, h)) {
        const math::Mat4 whole = { 1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 1, 0,  0, 0, 0, 1 };
        canvas_->set_transform(whole);
        canvas_->blend_over();
        // dx, dy: to the right and down, in the images' pixels.
        auto word = [&](render::ImageId tex, float dx, float dy, const float* c) {
            const float x = 2 * dx / w, y = -2 * dy / h;
            const float q[] = { x - 1, y - 1, 0, kWordU0, kWordV1,   x + 1, y - 1, 0, kWordU1, kWordV1,
                                x - 1, y + 1, 0, kWordU0, kWordV0,   x + 1, y + 1, 0, kWordU1, kWordV0 };
            if (tex) canvas_->image_quad(tex, q, c[0], c[1], c[2], 1.0f);
        };
        // Short and part transparent: the wordmark is set large, and a
        // deeper one read as a slab under it rather than a shadow.
        const float sh = idle_title_h_ * kWordShadow;
        const struct { float d, c[3], a; } shadow_passes[] = {
            { sh * 2.0f, { 0.00f, 0.00f, 0.05f }, 0.35f },
            { sh,        { 0.00f, 0.00f, 0.03f }, 0.60f },
        };
        // The shadow is cast by the word, not by either half of it, so
        // both layers drop it before either is inked.
        for (auto& p : shadow_passes) {
            canvas_->set_fade(p.a);
            word(idle_title_tex_,    p.d, p.d, p.c);
            word(idle_title_os_tex_, p.d, p.d, p.c);
        }
        canvas_->set_fade(1.0f);
        word(idle_title_tex_,    0, 0, text);
        word(idle_title_os_tex_, 0, 0, accent);
        std::copy(ink, ink + 6, idle_word_ink_);
    }
    canvas_->end_layer(f.screen_w, f.screen_h);
    clip_picture(f.screen_w, f.screen_h);
}

// The octagon behind the wordmark, in the theme's accent, about cx, cy: k its
// size (1: half a screen height is frustum_h).
void OSD::draw_idle_ring(const float* mvp, float cx, float cy, float k, float alpha) {
    namespace fl = kestrel_ui::idle_float;
    if (alpha <= 0.003f) return;
    const HudTheme& TT = hud_theme_current();
    const fl::Pose p = fl::pose((float)idle_seconds_);
    // Its edges fade over a pixel and a half: it moves less than a pixel a
    // frame, and a hard slanted edge would be seen to crawl.
    const float soft = 1.5f / 540.0f, a = alpha * fl::kRingAlpha;
    const std::array<fl::Point, fl::kSides> loops[4] = {
        fl::ring(p, fl::kOuter + soft), fl::ring(p, fl::kOuter), fl::ring(p, fl::kInner), fl::ring(p, fl::kInner - soft) };
    const float alphas[4] = { 0, a, a, 0 };
    k *= p.ring_scale;
    std::array<float, 3 * fl::kSides * 6 * 6> v;
    size_t n = 0;
    auto vertex = [&](int loop, int corner) {
        const fl::Point& at = loops[loop][size_t(corner % fl::kSides)];
        const float al = alphas[loop];
        for (float x : { cx + at.x * k, cy + at.y * k, TT.accent[0] * al, TT.accent[1] * al, TT.accent[2] * al, al }) v[n++] = x;
    };
    for (int l = 0; l < 3; ++l)
        for (int i = 0; i < fl::kSides; ++i) {
            vertex(l, i); vertex(l, i + 1); vertex(l + 1, i);
            vertex(l, i + 1); vertex(l + 1, i + 1); vertex(l + 1, i);
        }
    canvas_->triangles(v.data(), int(n / 6), mvp);
}

void OSD::draw_idle_title(Frame& f) {
    auto& mvp_c = f.mvp_c;
    auto& mvp_hud_c = f.mvp_hud_c;
    auto& frustum_h = f.frustum_h;
    auto& frustum_w = f.frustum_w;
    auto& vs = f.vs;
    auto& trans_t = f.trans_t;
    // It stays with the canopy awake: a blade unfolding up its side moves the
    // wordmark into the part of the picture it leaves free, and back as it
    // folds (draw_canopy_ui: an unfolded blade is 0.34 of the width).
    // "Ready" sits where the channel band unfolds, so it goes while that is up;
    // and while linked, as on the AR9311s (ui_lvgl/view.cpp show_status): it
    // waits for the link, and a link with no picture (the air unit's camera
    // off for heat, or failed) is not the receiver ready for it.
    if (idle_title_tex_) {
        const HudTheme& TT = hud_theme_current();
        auto ease = [](float t) { return t * t * (3.0f - 2.0f * t); };
        // The radio's own link state (as the AR9311s' link_valid), not the HUD's
        // debounced hud_connected_, which holds through a loss already idle.
        const float ready_a = osd_vars.radio_link.state == 2 ? 0.0f : 1.0f - ease(ui_band_);
        const IdlePlace at = idle_place(frustum_w, frustum_h);
        const kestrel_ui::idle_float::Pose& pose = at.pose;
        const float title_dx = at.dx, s = at.k, base_w = at.base_w, base_h = at.base_h;
        const float mid_x = at.mid_x, mid_y = at.mid_y, ring_x = at.ring_x, ring_y = at.ring_y;
        float cx = mid_x - base_w * 0.5f;
        float cy = mid_y - base_h * 0.5f;

        if (vs == VideoState::Background) {
            draw_idle_ring(mvp_c, ring_x, ring_y, frustum_h * s, pose.in);
            canvas_->set_transform(mvp_c);

            float_area_.at(idle_box(f.screen_w, f.screen_h));   // as drawn: the menu's blades may have moved it
            make_idle_word(f, TT.text, TT.accent);
            const float wx = cx + kWordU0 * base_w, wy = cy + (1 - kWordV1) * base_h;
            const float ww = (kWordU1 - kWordU0) * base_w, wh = (kWordV1 - kWordV0) * base_h;
            const float q[] = { wx, wy, 0, 0, 0,   wx + ww, wy, 0, 1, 0,   wx, wy + wh, 0, 0, 1,   wx + ww, wy + wh, 0, 1, 1 };
            canvas_->copy_quad(idle_word_tex_, q, mvp_c, 1.0f);
            canvas_->set_transform(mvp_c);

            // "HD Ready": the receiver in the HUD's white, "Ready" in the
            // theme's live-state colour (its accent, the canopy's lime) - or
            // the receiver's state in the quiet grey while it is not ready
            // (switching), so the accent only ever means ready. One phrase,
            // centred, where the boot splash's progress bar sits (splash.c:
            // 85% down the frame), so the splash's loading bar and this label
            // read as the same spot finishing its job.
            if (ready_a > 0.003f) {
                const char *lead = "HD", *state = "Ready";
                bool ready = true;
                idle_label(&lead, &state, &ready);
                const float* sc = ready ? TT.accent : TT.quiet;
                float ready_scale    = 0.18f * osd_vars.ui_scale;   // 3x - the first size read too small
                float ready_y_centre = -frustum_h * 0.7f;
                const float gap      = canvas_->text_width(" ", ready_scale);
                const float word_w   = canvas_->text_width(lead, ready_scale);
                const float total    = word_w + gap + canvas_->text_width(state, ready_scale);
                float word_x         = title_dx - total * 0.5f;
                float state_x        = word_x + word_w + gap;
                float ready_y        = ready_y_centre - ready_scale * 0.5f;

                // Same soft two-pass shadow as the wordmark above, scaled to
                // this label's own (much smaller) size - without it the words
                // washed out over the brighter parts of the photo. Lighter
                // than the wordmark's: at a 6% offset and full opacity it
                // read as a second, dark label rather than a shadow, so the
                // offset is shorter and both passes are part-transparent.
                float rsh = ready_scale * 0.035f;
                struct { float dx, dy, r, g, b, a; } ready_shadow[] = {
                    { rsh * 2.0f, -rsh * 2.0f, 0.00f, 0.00f, 0.05f, 0.35f },
                    { rsh,        -rsh,        0.00f, 0.00f, 0.03f, 0.60f },
                };
                for (auto& p : ready_shadow) {
                    canvas_->set_fade(p.a * ready_a);
                    canvas_->text(lead, word_x + p.dx, ready_y + p.dy, ready_scale, false, p.r, p.g, p.b);
                    canvas_->text(state, state_x + p.dx, ready_y + p.dy, ready_scale, false, p.r, p.g, p.b);
                }
                canvas_->set_fade(ready_a);
                canvas_->text(lead, word_x, ready_y, ready_scale, false, TT.text[0], TT.text[1], TT.text[2]);
                canvas_->text(state, state_x, ready_y, ready_scale, false, sc[0], sc[1], sc[2]);
                canvas_->set_fade(1.0f);
            }

        } else if (vs == VideoState::Transition) {
            // "Stretched from sides" effect:
            //   - Quad is pinned to full screen width (no geometry expansion).
            //   - UV range in X shrinks toward the centre over time, so the same
            //     texture content is spread across a wider screen area → letters
            //     appear to be pulled outward from both sides.
            //   - At t=0 the UV exactly matches what BACKGROUND draws, so there
            //     is no visual pop at the moment the transition starts.
            //   - Height grows slowly so letters become taller too.
            //
            // u_half: at t=0 = frustum_w / base_w (the size BACKGROUND shows; what
            //         is outside the image is its clear edge), centred where
            //         BACKGROUND has the word (mid_x). Shrinks as 1/(1+8t²) so letters are ≈2× wider
            //         at t=0.4, ≈5× at t=0.7.
            float title_alpha = kestrel_ui::VideoReveal::alpha(trans_t);

            float u_half = (frustum_w / base_w) / kestrel_ui::VideoReveal::zoom(trans_t);
            float u_mid  = 0.5f - mid_x / base_w;
            float u0 = u_mid - u_half;
            float u1 = u_mid + u_half;

            // Full-screen-width quad; height grows
            float tw = frustum_w * 2.0f;
            float th = base_h * (1.0f + trans_t * trans_t * 2.0f);
            float qx = -frustum_w;
            float qy = mid_y - th * 0.5f;

            float verts[] = {
                qx,      qy,      0.0f,  u0, 1.0f,
                qx + tw, qy,      0.0f,  u1, 1.0f,
                qx,      qy + th, 0.0f,  u0, 0.0f,
                qx + tw, qy + th, 0.0f,  u1, 0.0f,
            };

            // The octagon opens out with the background, as a gate flown through.
            draw_idle_ring(mvp_hud_c, ring_x, ring_y, frustum_h * s * kestrel_ui::VideoReveal::zoom(trans_t), title_alpha * pose.in);
            canvas_->set_transform(mvp_hud_c);
            canvas_->set_fade(title_alpha);
            // Both halves ride the same quad and the same stretch, so the word
            // comes apart as one thing - only their colours differ.
            const render::ImageId parts[2] = { idle_title_tex_, idle_title_os_tex_ };
            const float* cols[2]  = { TT.text, TT.accent };
            for (int k = 0; k < 2; k++)
                if (parts[k]) canvas_->image_quad(parts[k], verts, cols[k][0], cols[k][1], cols[k][2], 1.0f);
            canvas_->set_fade(1.0f);
        }
    }
}

// The receiver and whether it is ready, in every receiver's words
// (ui/idle_screen.hpp): HD always ready here (what it waits for is the link,
// which the HUD shows elsewhere); ANALOG, ready once the receiver runs -
// "Analog Starting" while it switches to it, "HD Starting" while it switches
// back.
void OSD::idle_label(const char** word, const char** state, bool* ready) const {
    const kestrel_ui::IdleReady r = kestrel_ui::idle_ready();
    *word = r.lead; *state = r.word; *ready = true;
    if (!analog_on()) return;
    if (analog_.mode == gnd::ANALOG_LEAVING) { *state = "Starting"; *ready = false; return; }
    *word = "Analog";
    if (analog_.mode == gnd::ANALOG_ENTERING) { *state = "Starting"; *ready = false; }
}

