// The lost quad finder on the VRX Pro (ui/quad_finder.hpp follows the position):
// the card on the idle screen once the quad went quiet, and the QR codes, the
// menu's too (hud/hud_menu.cpp).
#include "hud/osd_detail.hpp"
#include "third_party/qrcodegen.h"

const OSD::QrCode& OSD::qr_code(QrCode& q, const std::string& text) {
    if (q.made && q.text == text) return q;
    q.text = text; q.made = true; q.n = 0; q.m.clear();
    uint8_t tmp[qrcodegen_BUFFER_LEN_FOR_VERSION(10)], code[qrcodegen_BUFFER_LEN_FOR_VERSION(10)];
    // Medium error correction, raised where the version has room for more:
    // read off a screen, at an angle, through a phone's camera.
    if (text.empty() || !qrcodegen_encodeText(text.c_str(), tmp, code, qrcodegen_Ecc_MEDIUM, 1, 10,
                                              qrcodegen_Mask_AUTO, true))
        return q;
    q.n = qrcodegen_getSize(code);
    q.m.resize((size_t)q.n * q.n);
    for (int y = 0; y < q.n; y++)
        for (int x = 0; x < q.n; x++) q.m[(size_t)y * q.n + x] = qrcodegen_getModule(code, x, y) ? 1 : 0;
    return q;
}

float OSD::px_qr(const QrCode& q, float cx, float bottom, float size) {
    // Dark on light with a quiet zone of 3 modules, whole pixels per module so
    // no edge is smeared.
    const int quiet = 3, total = q.n + 2 * quiet;
    const float m = std::floor(size / (float)total);
    if (!q.n || m < 2) return 0;   // a camera cannot read 1 pixel a module
    const float white[3] = { 1, 1, 1 }, black[3] = { 0, 0, 0 };
    const float s = m * (float)total;
    const float qx = std::round(cx - s * 0.5f), qy = std::round(bottom - s);
    px_fill(qx, qy, s, s, white, 1.0f);
    for (int r = 0; r < q.n; r++) {
        for (int c = 0; c < q.n;) {
            if (!q.m[(size_t)r * q.n + c]) { c++; continue; }
            int e = c;
            while (e < q.n && q.m[(size_t)r * q.n + e]) e++;
            px_fill(qx + (float)(quiet + c) * m, qy + (float)(quiet + r) * m, (float)(e - c) * m, m, black, 1.0f);
            c = e;
        }
    }
    return s;
}

long long OSD::finder_clock() {
    // Before the clock is set it starts in 1970 (or at the image's own date).
    const long long t = (long long)time(nullptr);
    return t > 1750000000 ? t : 0;
}

void OSD::finder_update(const BfTelem& t) {
    const bool linked = osd_vars.radio_link.state == 2;
    if (!finder_.update(get_time_us(), t, linked, finder_clock())) return;
    // Not where: pilots send their logs.
    printf("finder: %s\n", finder_.lost() ? "the quad went quiet - its last position is on the idle screen" : "the quad is back");
    render_requested = true;
}

bool OSD::finder_card_up(const Frame& f) const {
    return f.vs == VideoState::Background && finder_.lost() && !analog_on();
}

// Where "HD Ready" stands otherwise, under the wordmark. Only with no picture,
// so it never covers one, and away while a blade or the channel page is open.
void OSD::draw_finder(Frame& f) {
    if (!finder_card_up(f)) return;
    const float a = 1.0f - std::min(1.0f, 3.0f * std::max({ui_open_[0], ui_open_[1], ui_band_}));
    if (a < 0.003f) return;
    using kestrel_ui::QuadFinder;
    const HudTheme& T = hud_theme_current();
    const QuadFinder::Fix& fix = finder_.fix();
    int px = 0, py = 0, pw = f.screen_w, ph = f.screen_h;
    if (dev) dev->picture_rect(f.screen_w, f.screen_h, px, py, pw, ph);
    // Its size follows UI Scaling only as far as the room under the wordmark.
    const float u = ph / 1080.0f * std::clamp(osd_vars.ui_scale, 0.7f, 1.15f);
    const float w = 940 * u, h = 330 * u, pad = 26 * u;
    const float x = px + (pw - w) * 0.5f, y = py + ph - h - 40 * ph / 1080.0f;
    px_begin(f.screen_w, f.screen_h, x + w * 0.5f, y + h * 0.5f, 1.0f, a);
    px_fill(x, y, w, h, T.ground, 0.92f);
    px_fill(x, y, 5 * u, h, T.accent, 1.0f);
    const float side = px_qr(qr_code(finder_qr_, QuadFinder::map_url(fix)),
                             x + w - pad - (h - 2 * pad) * 0.5f, y + h - pad, h - 2 * pad);
    (void)side;
    const float tx = x + pad + 8 * u;
    px_text("LAST POSITION OF THE QUAD", tx, y + 50 * u, 24 * u, 0, T.accent, 1.0f);
    const std::string home = QuadFinder::from_home(fix);
    px_text(home.empty() ? "Home not known" : home.c_str(), tx, y + 112 * u, 44 * u, 0, T.text, 1.0f);
    px_text(QuadFinder::coordinates(fix).c_str(), tx, y + 168 * u, 32 * u, 0, T.text, 1.0f);
    std::string seen = QuadFinder::age(fix, get_time_us(), finder_clock());
    if (!seen.empty()) seen += ", ";
    seen += std::to_string(fix.sats) + " satellites";
    px_text(seen.c_str(), tx, y + 218 * u, 25 * u, 0, T.quiet, 1.0f);
    px_text("Scan for the map.", tx, y + 270 * u, 22 * u, 0, T.quiet, 1.0f);
    px_text("Kept in SYSTEM > Lost Quad Finder.", tx, y + 300 * u, 22 * u, 0, T.quiet, 1.0f);
    px_flush();
    canvas_->set_fade(1.0f);
}
