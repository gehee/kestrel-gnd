// The idle screen and what stands in the HUD's place without a picture: the
// background (or the warp into the picture), the black and the lock while
// acquiring, and the wordmark.
#include "hud/osd_detail.hpp"

void OSD::draw_backdrop(Frame& f) {
    auto& mvp_c = f.mvp_c;
    auto& frustum_h = f.frustum_h;
    auto& frustum_w = f.frustum_w;
    auto& is_menu_open = f.is_menu_open;
    auto& vs = f.vs;
    auto& trans_t = f.trans_t;
    auto& seen_this_link = f.seen_this_link;
    auto& acquiring = f.acquiring;
    auto& holding = f.holding;
    auto& lock_screen = f.lock_screen;
    auto& lock_fade = f.lock_fade;
    // Draw background or transition
    canvas_->set_transform(mvp_c);
    // The lock screen, as every receiver decides it (ui/idle_screen.hpp,
    // LockScreen): an aircraft here and no video worth the name from THIS
    // connection yet (ten frames: one straggler ahead of the real stream is
    // not a picture), the menu shut; then held to 1.2 s after the connection,
    // fading. Not while the warp into the picture plays: that is the picture
    // arriving, and a lock over it would be acquiring something we have.
    seen_this_link = frames_since_connect_ >= kFramesForVideo;
    {
        const kestrel_ui::LockScreen::View lv =
            lock_.update(get_time_us(), hud_connected_, seen_this_link, is_menu_open, vs != VideoState::TRANSITION);
        acquiring = lv.acquiring;
        holding = lv.holding;
        lock_screen = lv.on();
        lock_fade = lv.fade;
    }
    if (acquiring) {
        // Opaque black, drawn rather than left clear: the OSD plane is blended
        // over the video plane at scanout, and leaving it transparent shows
        // whatever that plane last held. Only while acquiring - once there is a
        // picture the fading lock rides over it, because holding black to buy
        // the animation time would hide video we already have.
        canvas_->panel(-frustum_w, -frustum_h, frustum_w * 2.0f, frustum_h * 2.0f,
                   1.0f, 0.0f, 0.0f, 0.0f);
    } else if (!lock_screen && vs == VideoState::BACKGROUND) {
        if (bg_video_enabled && bg_have_frame_) {
            draw_bg_video(frustum_w, frustum_h, mvp_c, 0.0f);
            // No signal_render() here — on_new_frame callback drives wakeups
        } else {
            draw_bg_png(frustum_w, frustum_h, mvp_c);
        }
    } else if (vs == VideoState::TRANSITION) {
        if (bg_video_enabled && bg_have_frame_) {
            draw_bg_video(frustum_w, frustum_h, mvp_c, trans_t);
        } else {
            draw_bg_png(frustum_w, frustum_h, mvp_c, trans_t);
        }
        signal_render(prof::kWakeAnim); // keep redrawing to animate the warp
    }
    // VideoState::LIVE draws nothing here. The FPV frame is on its own DRM
    // plane, which the display controller composites with this one at scanout;
    // a screen recording rebuilds the same from both with RGA (screen_tap.hpp).
    //
    // This used to call draw_live_video() when dvr_screen was set, because
    // glReadPixels could not see the video plane and the capture needed a copy
    // of the video inside the GL layer. The side effect was that the video was
    // drawn TWICE - once by the hardware plane, once here on top - which made
    // the picture visibly brighter and the OSD grid show through as soon as the
    // Record Screen toggle was switched on.

    // --- IDLE TITLE: "KESTREL" ---
    // BACKGROUND: plain draw with shadow (main shader).
    // TRANSITION: stretched out from the sides on a quad of its own, fading
    //             with the same curve as the background's warp-zoom, so the
    //             letters visibly stretch away as the picture comes in.
    // The idle title and the lock screen are the same slot in two different
    // states. KESTREL means "nothing to fly"; once there is an aircraft it says
    // the opposite of what is happening, and the lock takes the slot instead.
    // Only BACKGROUND - the transition is already the picture arriving, and
    // drawing a lock over it would be acquiring something we have.
    if (lock_screen) {
        // The lock plays when video actually arrives, not on a timer. That is
        // precisely the acquiring -> holding edge: `holding` only becomes true
        // once a frame from THIS connection has been decoded.
        if (holding && !lock_locked_us_)  lock_locked_us_ = get_time_us();
        if (acquiring)                    lock_locked_us_ = 0;
        draw_signal_lock(frustum_w, frustum_h, mvp_c, lock_fade,
                         1.0f, 0.09f, 1.0f, nullptr, nullptr, nullptr,
                         lock_locked_us_);
    } else {
        lock_locked_us_ = 0;
        // Restart the sequence next time rather than resuming mid-lock: a
        // second aircraft should get a whole lock, not the tail of the last one.
        lock_since_us_ = 0;
    }
}

void OSD::draw_idle_title(Frame& f) {
    auto& mvp_c = f.mvp_c;
    auto& mvp_hud_c = f.mvp_hud_c;
    auto& frustum_h = f.frustum_h;
    auto& frustum_w = f.frustum_w;
    auto& vs = f.vs;
    auto& trans_t = f.trans_t;
    auto& lock_screen = f.lock_screen;
    // It stays with the canopy awake: a blade unfolding up its side moves the
    // wordmark into the part of the picture it leaves free, and back as it
    // folds (draw_canopy_ui: an unfolded blade is 0.34 of the width).
    // "Ready" sits where the channel band unfolds, so it goes while that is up.
    if (idle_title_tex_ && !lock_screen) {
        const HudTheme& TT = hud_theme_current();
        auto ease = [](float t) { return t * t * (3.0f - 2.0f * t); };
        const float open_l = ease(ui_open_[0]), open_r = ease(ui_open_[1]);
        const float ready_a = 1.0f - ease(ui_band_);
        const float kPanel = 0.34f;
        const float title_dx = (open_l - open_r) * kPanel * frustum_w;
        float base_h = frustum_h * 0.663f;
        float base_w = base_h * (float)idle_title_w_ / (float)idle_title_h_;
        {
            // The ink is half the texture's width (render_idle_title); fit it
            // to 80% of what the panel leaves.
            const float fit = std::min(1.0f, 0.8f * (1.0f - kPanel) * 2.0f * frustum_w / (base_w * 0.5f));
            const float s = 1.0f + (fit - 1.0f) * std::max(open_l, open_r);
            base_h *= s;
            base_w *= s;
        }
        float cx = title_dx - base_w * 0.5f;
        float cy = -base_h * 0.5f + frustum_h * 0.08f; // slightly above centre

        if (vs == VideoState::BACKGROUND) {
            canvas_->set_transform(mvp_c);

            // Softer than the old title's: the wordmark is set larger, so the
            // same fraction of its height threw a slab rather than a shadow.
            float sh = base_h * 0.018f;
            struct { float dx, dy, r, g, b; } shadow_passes[] = {
                { sh * 2.0f, -sh * 2.0f, 0.00f, 0.00f, 0.05f },
                { sh,        -sh,        0.00f, 0.00f, 0.03f },
            };
            // The shadow is cast by the word, not by either half of it, so
            // both layers drop it before either is inked.
            for (auto& p : shadow_passes) {
                canvas_->set_fade(1.0f);
                canvas_->icon(idle_title_tex_,    cx + p.dx, cy + p.dy, base_w, base_h, p.r, p.g, p.b);
                canvas_->icon(idle_title_os_tex_, cx + p.dx, cy + p.dy, base_w, base_h, p.r, p.g, p.b);
            }
            canvas_->set_fade(1.0f);
            canvas_->icon(idle_title_tex_,    cx, cy, base_w, base_h,
                      TT.text[0],   TT.text[1],   TT.text[2]);
            canvas_->icon(idle_title_os_tex_, cx, cy, base_w, base_h,
                      TT.accent[0], TT.accent[1], TT.accent[2]);

            // "HD Ready": the receiver in the HUD's white, "Ready" in the
            // theme's live-state colour (its accent, the canopy's lime) - or
            // the receiver's state in the quiet grey while it is not ready
            // (switching), so the accent only ever means ready. One phrase,
            // centred, where the boot splash's progress bar sits (splash.c:
            // 85% down the frame), so the splash's loading bar and this label
            // read as the same spot finishing its job.
            if (ready_a > 0.003f) {
                const char *word = "HD", *state = "Ready";
                bool ready = true;
                idle_label(&word, &state, &ready);
                const float* sc = ready ? TT.accent : TT.quiet;
                float ready_scale    = 0.18f * osd_vars.ui_scale;   // 3x - the first size read too small
                float ready_y_centre = -frustum_h * 0.7f;
                const float gap      = canvas_->text_width(" ", ready_scale);
                const float word_w   = canvas_->text_width(word, ready_scale);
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
                    canvas_->text(word, word_x + p.dx, ready_y + p.dy, ready_scale, false, p.r, p.g, p.b);
                    canvas_->text(state, state_x + p.dx, ready_y + p.dy, ready_scale, false, p.r, p.g, p.b);
                }
                canvas_->set_fade(ready_a);
                canvas_->text(word, word_x, ready_y, ready_scale, false, TT.text[0], TT.text[1], TT.text[2]);
                canvas_->text(state, state_x, ready_y, ready_scale, false, sc[0], sc[1], sc[2]);
                canvas_->set_fade(1.0f);
            }

        } else if (vs == VideoState::TRANSITION) {
            // "Stretched from sides" effect:
            //   - Quad is pinned to full screen width (no geometry expansion).
            //   - UV range in X shrinks toward the centre over time, so the same
            //     texture content is spread across a wider screen area → letters
            //     appear to be pulled outward from both sides.
            //   - At t=0 the UV exactly matches what BACKGROUND draws, so there
            //     is no visual pop at the moment the transition starts.
            //   - Height grows slowly so letters become taller too.
            //
            // u_half: at t=0 = frustum_w / base_w (0.335 at 16:9 with no blade
            //         unfolded: the same UV slice BACKGROUND shows via its large
            //         overflowing quad), centred where BACKGROUND has the word
            //         (title_dx). Shrinks as 1/(1+8t²) so letters are ≈2× wider
            //         at t=0.4, ≈5× at t=0.7.
            float t2 = trans_t * trans_t;
            float title_alpha = std::max(0.0f, 1.0f - t2 * 1.35f);

            float u_half = (frustum_w / base_w) / (1.0f + t2 * 8.0f);
            float u_mid  = 0.5f - title_dx / base_w;
            float u0 = u_mid - u_half;
            float u1 = u_mid + u_half;

            // Full-screen-width quad; height grows
            float tw = frustum_w * 2.0f;
            float th = base_h * (1.0f + t2 * 2.0f);
            float qx = -frustum_w;
            float qy = -th * 0.5f + frustum_h * 0.08f;

            float verts[] = {
                qx,      qy,      0.0f,  u0, 1.0f,
                qx + tw, qy,      0.0f,  u1, 1.0f,
                qx,      qy + th, 0.0f,  u0, 0.0f,
                qx + tw, qy + th, 0.0f,  u1, 0.0f,
            };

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
// (ui/idle_screen.hpp): always ready here (what it waits for is the link,
// which the HUD shows elsewhere).
void OSD::idle_label(const char** word, const char** state, bool* ready) const {
    const kestrel_ui::IdleReady r = kestrel_ui::idle_ready();
    *word = r.lead; *state = r.word; *ready = true;
}
