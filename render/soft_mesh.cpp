#include "render/soft_mesh.hpp"

#include <arm_neon.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <type_traits>

namespace render {
namespace {

// The first pixel whose middle is at or past x: two triangles that share a side leave no gap and draw nothing twice.
inline int first(float x) { return (int)std::ceil(x - 0.5f); }

inline unsigned __int128 span_of(int a, int b) {   // bits a to b, both in it
    const unsigned __int128 one = 1;
    return ((one << b << 1) - 1) & ~((one << a) - 1);
}
inline int lowest(unsigned __int128 m) {
    const uint64_t lo = (uint64_t)m;
    return lo ? __builtin_ctzll(lo) : 64 + __builtin_ctzll((uint64_t)(m >> 64));
}

// a * b / 255, each byte
inline uint8x16_t times(uint8x16_t a, uint8x16_t b) {
    uint16x8_t lo = vmull_u8(vget_low_u8(a), vget_low_u8(b)), hi = vmull_high_u8(a, b);
    lo = vrsraq_n_u16(lo, lo, 8), hi = vrsraq_n_u16(hi, hi, 8);
    return vrshrn_high_n_u16(vrshrn_n_u16(lo, 8), hi, 8);
}
const uint8_t kAlphas[16] = { 3, 3, 3, 3, 7, 7, 7, 7, 11, 11, 11, 11, 15, 15, 15, 15 };
const uint8_t kThirds[16] = { 2, 2, 2, 2, 6, 6, 6, 6, 10, 10, 10, 10, 14, 14, 14, 14 };

// s over d, four pixels, both premultiplied.
inline uint8x16_t over(uint8x16_t s, uint8x16_t d, uint8x16_t alphas) {
    return vqaddq_u8(s, times(d, vmvnq_u8(vqtbl1q_u8(s, alphas))));
}

// What a picture has at u, v, of 65536 a pixel of it: between the four around it.
template <bool kAgain> inline uint32_t pixel_at(const uint32_t* px, int w, int h, int32_t u, int32_t v) {
    int x0 = u >> 16, y0 = v >> 16, x1 = x0 + 1, y1 = y0 + 1;
    if (kAgain) x0 &= w - 1, x1 &= w - 1, y0 &= h - 1, y1 &= h - 1;
    else {
        x0 = std::min(std::max(x0, 0), w - 1), x1 = std::min(std::max(x1, 0), w - 1);
        y0 = std::min(std::max(y0, 0), h - 1), y1 = std::min(std::max(y1, 0), h - 1);
    }
    const uint32_t *a = px + (size_t)y0 * w, *b = px + (size_t)y1 * w;
    const uint64_t upper = a[x0] | (uint64_t)a[x1] << 32, lower = b[x0] | (uint64_t)b[x1] << 32;
    if (upper == lower && a[x0] == a[x1]) return a[x0];
    const uint8x8_t p = vcreate_u8(upper), q = vcreate_u8(lower), fv = vdup_n_u8((uint8_t)(v >> 8)), fu = vdup_n_u8((uint8_t)(u >> 8));
    const uint8x8_t both = vrshrn_n_u16(vmlsl_u8(vmlal_u8(vshll_n_u8(p, 8), q, fv), p, fv), 8), right = vext_u8(both, both, 4);
    return vget_lane_u32(vreinterpret_u32_u8(vrshrn_n_u16(vmlsl_u8(vmlal_u8(vshll_n_u8(both, 8), right, fu), both, fu), 8)), 0);
}

const uint32_t kFew[4][4] = { { ~0u, ~0u, ~0u, ~0u }, { ~0u, 0, 0, 0 }, { ~0u, ~0u, 0, 0 }, { ~0u, ~0u, ~0u, 0 } };   // the last n & 3

// Premultiplied to straight alpha, four pixels.
inline uint32x4_t straight(uint32x4_t p) {
    const uint32x4_t a = vshrq_n_u32(p, 24), m = vdupq_n_u32(255);
    const float32x4_t af = vcvtq_f32_u32(vmaxq_u32(a, vdupq_n_u32(1)));
    float32x4_t k = vrecpeq_f32(af);
    k = vmulq_f32(k, vrecpsq_f32(af, k));
    k = vmulq_n_f32(vmulq_f32(k, vrecpsq_f32(af, k)), 255.0f);
    const uint32x4_t b = vminq_u32(vcvtnq_u32_f32(vmulq_f32(vcvtq_f32_u32(vandq_u32(p, m)), k)), m);
    const uint32x4_t g = vminq_u32(vcvtnq_u32_f32(vmulq_f32(vcvtq_f32_u32(vandq_u32(vshrq_n_u32(p, 8), m)), k)), m);
    const uint32x4_t r = vminq_u32(vcvtnq_u32_f32(vmulq_f32(vcvtq_f32_u32(vandq_u32(vshrq_n_u32(p, 16), m)), k)), m);
    return vsliq_n_u32(vsliq_n_u32(vsliq_n_u32(b, g, 8), r, 16), a, 24);
}

// Three parts a and one b, each byte.
inline uint8x16_t mostly(uint8x16_t a, uint8x16_t b) { return vrhaddq_u8(a, vhaddq_u8(a, b)); }

// The HUD over p, both straight.
inline uint32x4_t under(uint32x4_t p, uint32x4_t hud) {
    if (!vmaxvq_u32(hud)) return p;
    const uint8x16_t al = vld1q_u8(kAlphas), keep = vreinterpretq_u8_u32(vdupq_n_u32(0xff000000u));
    auto premultiplied = [&](uint32x4_t v) { const uint8x16_t b = vreinterpretq_u8_u32(v); return vbslq_u8(keep, b, times(b, vqtbl1q_u8(b, al))); };
    const uint32x4_t both = straight(vreinterpretq_u32_u8(over(premultiplied(hud), premultiplied(p), al)));
    return vbslq_u32(vcltq_u32(p, vdupq_n_u32(1u << 24)), hud, both);   // (as it was where only the HUD is)
}

}  // namespace

// A band as it is drawn, one row of each neighbour with it (to enlarge its own first and last). It is clear between two.
struct SoftMesh::Work {
    static constexpr int kStride = kMostW / 2 + 2 * kPad;
    alignas(64) uint32_t px[(kRows + 2) * kStride];
    Tiles lit[2];
    uint32_t* row(int y) { return px + (y + 1) * kStride + kPad; }   // y: -1 to kRows, in the band
    const uint32_t* row(int y) const { return px + (y + 1) * kStride + kPad; }
};

SoftMesh::SoftMesh(int w, int h, int threads) : w_(std::min(w, kMostW) & ~1), h_(std::min(h, kMostH) & ~1), tiles_((w_ / 2 + kTile - 1) / kTile) {
    for (int b = 0; b < kBuffers; b++) forget(b);
    tri_.reserve(8192);
    for (int i = 1; i < threads; i++) thread_.emplace_back([this] { worker(); });
}

SoftMesh::~SoftMesh() {
    {
        std::lock_guard<std::mutex> l(mu_);
        quit_ = true;
    }
    go_.notify_all();
    for (std::thread& t : thread_) t.join();
}

void SoftMesh::forget(int buffer) {
    for (Tiles& t : due_[buffer]) t = span_of(0, tiles_ - 1);
}

void SoftMesh::set_hud(const uint32_t* px) {
    hud_ = px;
    hud_changed(0, 0, w_, h_);
}

void SoftMesh::hud_changed(int x, int y, int w, int h) {
    constexpr int kT = 2 * kTile;
    const int x0 = std::max(x, 0) / kT, x1 = (std::min(x + w, w_) + kT - 1) / kT, y0 = std::max(y, 0) / kT, y1 = (std::min(y + h, h_) + kT - 1) / kT;
    if (x0 >= x1) return;
    for (int r = y0; r < y1; r++) {
        const Tiles all = span_of(x0, x1 - 1);
        for (auto& d : due_) d[r] |= all;
        hud_has_[r] &= ~all;
        if (!hud_) continue;
        for (int t = x0; t < x1; t++) {
            uint32_t any = 0;
            for (int yy = r * kT; yy < std::min((r + 1) * kT, h_); yy++)
                for (int xx = t * kT; xx < std::min((t + 1) * kT, w_); xx++) any |= hud_[(size_t)yy * w_ + xx];
            if (any) hud_has_[r] |= span_of(t, t);
        }
    }
}

void SoftMesh::worker() {
    unsigned seen = 0;
    for (;;) {
        {
            std::unique_lock<std::mutex> l(mu_);
            go_.wait(l, [&] { return quit_ || turn_ != seen; });
            if (quit_) return;
            seen = turn_;
        }
        bands();
        std::lock_guard<std::mutex> l(mu_);
        if (--busy_ == 0) done_.notify_one();
    }
}

void SoftMesh::bands() {
    static thread_local std::unique_ptr<Work> work(new Work());   // (clear to begin with)
    const int n = (h_ / 2 + kRows - 1) / kRows;
    for (int b; (b = next_.fetch_add(1, std::memory_order_relaxed)) < n;) band(b, work.get());
}

// Its rows, and twice its size. False: nothing of it is to be drawn.
inline bool SoftMesh::place(const float (&x)[3], const float (&y)[3], int w, int h, Tri* t, float* area) {
    const float W = (float)w, H = (float)h;
    const float ya = std::min({ y[0], y[1], y[2] }), yb = std::max({ y[0], y[1], y[2] });
    const float xa = std::min({ x[0], x[1], x[2] }), xb = std::max({ x[0], x[1], x[2] });
    if (!(ya < H && yb > 0 && xa < W && xb > 0)) return false;
    t->y0 = (int16_t)first(std::max(ya, 0.0f)), t->y1 = (int16_t)first(std::min(yb, H));
    if (t->y0 >= t->y1 || first(xa) >= first(xb)) return false;   // (between two rows, or two columns)
    *area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
    return std::fabs(*area) > 1e-5f && std::isfinite(*area);
}

inline void SoftMesh::sides(const float (&x)[3], const float (&y)[3], Tri* t) {
    int o[3] = { 0, 1, 2 };                        // from the top down
    if (y[o[1]] < y[o[0]]) std::swap(o[0], o[1]);
    if (y[o[2]] < y[o[1]]) std::swap(o[1], o[2]);
    if (y[o[1]] < y[o[0]]) std::swap(o[0], o[1]);
    for (int i = 0; i < 3; i++) t->x[i] = x[o[i]], t->y[i] = y[o[i]];
    auto per_row = [&](int a, int b) { const float d = t->y[b] - t->y[a]; return d > 1e-6f ? (t->x[b] - t->x[a]) / d : 0.0f; };
    t->whole = per_row(0, 2), t->side[0] = per_row(0, 1), t->side[1] = per_row(1, 2);
}

// What is to be known of a triangle. False: nothing of it is to be drawn.
bool SoftMesh::set(const float* v, Tri* t) const {
    const float* const p[3] = { v, v + 6, v + 12 };
    const float x[3] = { p[0][0], p[1][0], p[2][0] }, y[3] = { p[0][1], p[1][1], p[2][1] };
    float area;
    if (!place(x, y, w_ / 2, h_ / 2, t, &area)) return false;
    const float x1 = x[1] - x[0], y1 = y[1] - y[0], x2 = x[2] - x[0], y2 = y[2] - y[0];

    // One colour, more or less of it? Its brightest corner is the colour then.
    const float32x4_t c[3] = { vld1q_f32(p[0] + 2), vld1q_f32(p[1] + 2), vld1q_f32(p[2] + 2) };
    const float sum[3] = { vaddvq_f32(c[0]), vaddvq_f32(c[1]), vaddvq_f32(c[2]) };
    const int top = sum[0] >= sum[1] ? (sum[0] >= sum[2] ? 0 : 2) : (sum[1] >= sum[2] ? 1 : 2);
    if (!(sum[top] > 1e-3f)) return false;
    const float most = 1 / sum[top], f = 255 / area;
    const float k[3] = { sum[0] * most, sum[1] * most, sum[2] * most };
    const float32x4_t off = vmaxq_f32(vmaxq_f32(vabsq_f32(vmlsq_n_f32(c[0], c[top], k[0])), vabsq_f32(vmlsq_n_f32(c[1], c[top], k[1]))),
                                      vabsq_f32(vmlsq_n_f32(c[2], c[top], k[2])));
    const float ox = p[0][0] - 0.5f, oy = p[0][1] - 0.5f;
    if (vmaxvq_f32(off) < 0.004f) {
        const uint16x4_t q = vqmovn_u32(vcvtnq_u32_f32(vmulq_n_f32(c[top], 255)));   // (below nothing: nothing)
        const uint32_t rgba = vget_lane_u32(vreinterpret_u32_u8(vqmovn_u16(vcombine_u16(q, q))), 0);
        t->colour = (rgba & 0xff00ff00u) | (rgba & 255) << 16 | (rgba >> 16 & 255);
        if (!t->colour) return false;
        t->kind = Tri::kFlat;
        if (std::min({ k[0], k[1], k[2] }) <= 0.998f) {
            t->kind = Tri::kLight;
            const float c1 = k[1] - k[0], c2 = k[2] - k[0];
            t->kx = (c1 * y2 - c2 * y1) * f, t->ky = (c2 * x1 - c1 * x2) * f;
            t->k = 255 * k[0] - t->kx * ox - t->ky * oy;
        }
    } else {
        t->kind = Tri::kFull;
        static const uint8_t bgra[16] = { 8, 9, 10, 11, 4, 5, 6, 7, 0, 1, 2, 3, 12, 13, 14, 15 };
        auto turned = [&](float32x4_t v_) { return vreinterpretq_f32_u8(vqtbl1q_u8(vreinterpretq_u8_f32(v_), vld1q_u8(bgra))); };
        const float32x4_t c0 = turned(c[0]), c1 = vsubq_f32(turned(c[1]), c0), c2 = vsubq_f32(turned(c[2]), c0);
        const float32x4_t dx = vmulq_n_f32(vmlsq_n_f32(vmulq_n_f32(c1, y2), c2, y1), f), dy = vmulq_n_f32(vmlsq_n_f32(vmulq_n_f32(c2, x1), c1, x2), f);
        vst1q_f32(t->cx, dx), vst1q_f32(t->cy, dy);
        vst1q_f32(t->c, vmlsq_n_f32(vmlsq_n_f32(vmulq_n_f32(c0, 255), dx, ox), dy, oy));
    }

    sides(x, y, t);
    return true;
}

// One of a model's.
bool SoftMesh::set(const scene3d::SoftTri& s, Tri* t) {
    float area;
    if (!s.colour || !place(s.x, s.y, w_ / 2, h_ / 2, t, &area)) return false;
    t->colour = s.colour;
    t->kind = Tri::kFlat;
    if (s.image && s.image->texture.w > 0 && s.image->texture.h > 0) {
        const Picture& p = picture(*s.image, s.whole);
        t->kind = Tri::kPicture;
        t->again = p.again;
        const float x1 = s.x[1] - s.x[0], y1 = s.y[1] - s.y[0], x2 = s.x[2] - s.x[0], y2 = s.y[2] - s.y[0];
        const float u1 = s.u[1] - s.u[0], v1 = s.v[1] - s.v[0], u2 = s.u[2] - s.u[0], v2 = s.v[2] - s.v[0];
        // The copy of it whose pixels are about as large as those drawn.
        const float tw = (float)p.level[0].w / area, th = (float)p.level[0].h / area;
        const float ux = (u1 * y2 - u2 * y1) * tw, uy = (u2 * x1 - u1 * x2) * tw, vx = (v1 * y2 - v2 * y1) * th, vy = (v2 * x1 - v1 * x2) * th;
        const float more = std::max(ux * ux + vx * vx, uy * uy + vy * vy);
        size_t l = 0;
        for (float k = 2; l + 1 < p.level.size() && more > k; k *= 4) l++;   // (the way it is crowded most, as a chip does it: or thin lines fall to pieces)
        const Picture::Level& from = p.level[l];
        t->from = &from;
        const float fu = (float)from.w / area, fv = (float)from.h / area, ox = s.x[0] - 0.5f, oy = s.y[0] - 0.5f;
        t->cx[0] = (u1 * y2 - u2 * y1) * fu, t->cy[0] = (u2 * x1 - u1 * x2) * fu;
        t->cx[1] = (v1 * y2 - v2 * y1) * fv, t->cy[1] = (v2 * x1 - v1 * x2) * fv;
        t->c[0] = s.u[0] * (float)from.w - 0.5f - t->cx[0] * ox - t->cy[0] * oy;
        t->c[1] = s.v[0] * (float)from.h - 0.5f - t->cx[1] * ox - t->cy[1] * oy;
    }
    sides(s.x, s.y, t);
    return true;
}

const SoftMesh::Picture& SoftMesh::picture(const scene3d::Model& m, bool whole) {
    const std::pair<uint32_t, bool> id(m.id, whole);
    if (last_picture_ && last_id_ == id) return *last_picture_;
    std::unique_ptr<Picture>& p = picture_[id];
    if (!p) {
        p = std::make_unique<Picture>();
        const scene3d::Texture& t = m.texture;
        auto two = [](int n) { return (n & (n - 1)) == 0; };
        p->again = two(t.w) && two(t.h);           // (as the chip has it: render/scene3d_gles)
        Picture::Level l{ t.w, t.h, std::vector<uint32_t>((size_t)t.w * t.h) };
        for (size_t i = 0; i < l.px.size(); i++) {
            const uint8_t* c = &t.rgba[i * 4];
            const uint32_t a = whole ? 255 : c[3];
            auto by = [&](uint32_t x) { return (x * a + 127) / 255; };
            l.px[i] = a << 24 | by(c[0]) << 16 | by(c[1]) << 8 | by(c[2]);
        }
        p->level.push_back(std::move(l));
        while (p->level.back().w > 1 || p->level.back().h > 1) {
            const Picture::Level& o = p->level.back();
            Picture::Level s{ std::max(1, o.w / 2), std::max(1, o.h / 2), {} };
            s.px.resize((size_t)s.w * s.h);
            for (int y = 0; y < s.h; y++)
                for (int x = 0; x < s.w; x++) {
                    uint32_t sum[4] = { 2, 2, 2, 2 };
                    for (int k = 0; k < 4; k++) {
                        const uint32_t q = o.px[(size_t)std::min(2 * y + (k >> 1), o.h - 1) * o.w + std::min(2 * x + (k & 1), o.w - 1)];
                        for (int j = 0; j < 4; j++) sum[j] += q >> (8 * j) & 255;
                    }
                    s.px[(size_t)y * s.w + x] = sum[3] / 4 << 24 | sum[2] / 4 << 16 | sum[1] / 4 << 8 | sum[0] / 4;
                }
            p->level.push_back(std::move(s));
        }
    }
    p->seen = count_;
    last_picture_ = p.get(), last_id_ = id;
    return *p;
}

inline void SoftMesh::bin(const Tri& t) {
    // (a row above its own band, and one below: that one needs it too)
    for (int b = std::max(0, (t.y0 - 1) / kRows), e = std::min((h_ / 2 - 1) / kRows, t.y1 / kRows); b <= e; b++) bin_[b].push_back((uint32_t)tri_.size());
    tri_.push_back(t);
}

int SoftMesh::draw(const scene3d::SoftTri* models, int n_models, const float* v, int n, uint32_t* out, int buffer) {
    tri_.clear();
    for (auto& b : bin_) b.clear();
    count_++;
    last_picture_ = nullptr;
    if (count_ % 256 == 0)
        for (auto p = picture_.begin(); p != picture_.end();) count_ - p->second->seen > 600 ? p = picture_.erase(p) : ++p;
    for (int i = 0; i < n_models; i++) { Tri t; if (set(models[i], &t)) bin(t); }
    for (int i = 0; i + 2 < n; i += 3, v += 18) { Tri t; if (set(v, &t)) bin(t); }
    out_ = out, buffer_ = buffer;
    next_ = 0, written_ = 0;
    if (!thread_.empty()) {
        {
            std::lock_guard<std::mutex> l(mu_);
            busy_ = (int)thread_.size();
            turn_++;
        }
        go_.notify_all();
    }
    bands();
    if (!thread_.empty()) {
        std::unique_lock<std::mutex> l(mu_);
        done_.wait(l, [&] { return busy_ == 0; });
    }
    return written_;
}

// Each row of a triangle within the band: span(its pixels from, how many, x, y).
template <class Span> inline void SoftMesh::rows(const Tri& t, int top, int foot, Work* w, Span span) const {
    const int W = w_ / 2;
    int y = std::max<int>(t.y0, top - 1);
    const int end = std::min<int>(t.y1, foot + 1);
    while (y < end) {
        // The rows that light the same tiles, together: those at the edge of a tile light the next one too, as what is
        // drawn reaches one pixel further on every side once it is enlarged.
        const int in0 = y - top, stop = std::min(end, top + (in0 < kTile - 1 ? kTile - 1 : in0 <= kTile ? kTile + 1 : kRows + 1));
        int left = W, right = -1;
        for (; y < stop; y++) {
            const float yc = (float)y + 0.5f;
            const int half = yc >= t.y[1];
            const float a = t.x[0] + (yc - t.y[0]) * t.whole, b = t.x[half] + (yc - t.y[half]) * t.side[half];
            const int x0 = std::max(0, first(std::min(a, b))), x1 = std::min(W, first(std::max(a, b)));
            if (x0 >= x1) continue;
            left = std::min(left, x0), right = std::max(right, x1);
            span(w->row(y - top) + x0, x1 - x0, x0, y);
        }
        if (right < 0) continue;
        const Tiles reach = span_of(std::max(0, left - 1) / kTile, std::min(W - 1, right) / kTile);
        if (in0 <= kTile) w->lit[0] |= reach;
        if (in0 >= kTile - 1) w->lit[1] |= reach;
    }
}

void SoftMesh::band(int b, Work* w) {
    const int top = b * kRows, foot = std::min(top + kRows, h_ / 2);
    w->lit[0] = w->lit[1] = 0;
    const uint8x16_t alphas = vld1q_u8(kAlphas), thirds = vld1q_u8(kThirds);
    for (const uint32_t id : bin_[b]) {
        const Tri& t = tri_[id];
        if (t.kind == Tri::kFlat) {
            const uint8x16_t s = vreinterpretq_u8_u32(vdupq_n_u32(t.colour)), left = vdupq_n_u8((uint8_t)~(t.colour >> 24));
            const bool solid = t.colour >> 24 == 255, light = t.colour >> 24 == 0;
            const uint8x16_t keep = vdupq_n_u8((uint8_t)std::min(255u, ((255 - (t.colour >> 24)) * 256 + 127) / 255));   // (of 256)
            rows(t, top, foot, w, [&](uint32_t* d, int n, int, int) {
                if (solid) { std::fill(d, d + n, t.colour); return; }
                for (; n >= 8 && !light; n -= 8, d += 8) {
                    const uint8x16x2_t was = vld1q_u8_x2((const uint8_t*)d);
                    uint8x16x2_t is;
                    for (int i = 0; i < 2; i++)
                        is.val[i] = vqaddq_u8(s, vrshrn_high_n_u16(vrshrn_n_u16(vmull_u8(vget_low_u8(was.val[i]), vget_low_u8(keep)), 8), vmull_high_u8(was.val[i], keep), 8));
                    vst1q_u8_x2((uint8_t*)d, is);
                }
                for (; n > 0; n -= 4, d += 4) {
                    const uint8x16_t was = vld1q_u8((const uint8_t*)d), is = vqaddq_u8(s, times(was, left));
                    vst1q_u8((uint8_t*)d, n >= 4 ? is : vbslq_u8(vreinterpretq_u8_u32(vld1q_u32(kFew[n])), is, was));
                }
            });
        } else if (t.kind == Tri::kLight) {
            const uint8x16_t c = vreinterpretq_u8_u32(vdupq_n_u32(t.colour));
            const int32_t step = (int32_t)(t.kx * 65536);
            const int32_t by[4] = { 0, step, 2 * step, 3 * step };
            const int32x4_t ramp = vld1q_s32(by), on = vdupq_n_s32(4 * step), none = vdupq_n_s32(0), full = vdupq_n_s32(255 << 16);
            rows(t, top, foot, w, [&](uint32_t* d, int n, int x, int y) {
                int32x4_t k = vaddq_s32(vdupq_n_s32((int32_t)((t.k + t.kx * (float)x + t.ky * (float)y) * 65536) + 32768), ramp);
                for (; n > 0; n -= 4, d += 4, k = vaddq_s32(k, on)) {
                    int32x4_t k1 = vminq_s32(vmaxq_s32(k, none), full);
                    if (n < 4) k1 = vandq_s32(k1, vreinterpretq_s32_u32(vld1q_u32(kFew[n])));
                    const uint8x16_t s = times(c, vqtbl1q_u8(vreinterpretq_u8_s32(k1), thirds));
                    vst1q_u8((uint8_t*)d, over(s, vld1q_u8((const uint8_t*)d), alphas));
                }
            });
        } else if (t.kind == Tri::kPicture) {
            const uint8x16_t c = vreinterpretq_u8_u32(vdupq_n_u32(t.colour));
            const int32_t du = (int32_t)(t.cx[0] * 65536), dv = (int32_t)(t.cx[1] * 65536);
            const Picture::Level& from = *t.from;
            const auto row = [&](auto again, uint32_t* d, int n, int x, int y) {
                // (past what 32 bits hold it begins anew: the same place, where it goes on past its edges)
                uint32_t u = (uint32_t)(int64_t)((t.c[0] + t.cx[0] * (float)x + t.cy[0] * (float)y) * 65536), v = (uint32_t)(int64_t)((t.c[1] + t.cx[1] * (float)x + t.cy[1] * (float)y) * 65536);
                for (; n > 0; n -= 4, d += 4) {
                    uint32_t four[4] = { 0, 0, 0, 0 };
                    for (int i = 0, e = std::min(n, 4); i < e; i++, u += (uint32_t)du, v += (uint32_t)dv)
                        four[i] = pixel_at<decltype(again)::value>(from.px.data(), from.w, from.h, (int32_t)u, (int32_t)v);
                    if (!(four[0] | four[1] | four[2] | four[3])) continue;
                    vst1q_u8((uint8_t*)d, over(times(c, vreinterpretq_u8_u32(vld1q_u32(four))), vld1q_u8((const uint8_t*)d), alphas));
                }
            };
            if (t.again) rows(t, top, foot, w, [&](uint32_t* d, int n, int x, int y) { row(std::true_type(), d, n, x, y); });
            else rows(t, top, foot, w, [&](uint32_t* d, int n, int x, int y) { row(std::false_type(), d, n, x, y); });
        } else {
            rows(t, top, foot, w, [&](uint32_t* d, int n, int x, int y) {
                float32x4_t c = vld1q_f32(t.c), dx = vld1q_f32(t.cx);
                c = vmlaq_n_f32(vmlaq_n_f32(c, dx, (float)x), vld1q_f32(t.cy), (float)y);
                for (; n > 0; n--, d++, c = vaddq_f32(c, dx)) {
                    const uint16x4_t s = vmin_u16(vqmovn_u32(vcvtnq_u32_f32(c)), vdup_n_u16(255));
                    const uint16x4_t was = vget_low_u16(vmovl_u8(vcreate_u8(*d)));
                    uint16x4_t m = vmul_n_u16(was, (uint16_t)(255 - vget_lane_u16(s, 3)));
                    m = vrshr_n_u16(vrsra_n_u16(m, m, 8), 8);
                    *d = vget_lane_u32(vreinterpret_u32_u8(vqmovn_u16(vcombine_u16(vadd_u16(s, m), vdup_n_u16(0)))), 0);
                }
            });
        }
    }

    // To straight alpha while it is small: a quarter of the pixels the screen has.
    uint32x4_t last = vdupq_n_u32(0), made = last;     // (much of it is one colour)
    for (int i = 0; i < 2; i++)
        for (Tiles go = w->lit[i]; go;) {
            const int from = lowest(go);
            int to = from + 1;
            while (to < tiles_ && (go >> to & 1)) to++;
            go &= ~span_of(from, to - 1);
            for (int y = i ? kTile : -1, e = i ? kRows + 1 : kTile; y < e; y++) {
                uint32_t* d = w->row(y);
                for (int x = from * kTile; x < to * kTile; x += 4) {
                    const uint32x4_t v = vld1q_u32(d + x);
                    if (vminvq_u32(vceqq_u32(v, last)) == 0) last = v, made = straight(v);
                    vst1q_u32(d + x, made);
                }
            }
        }
    // What is clear has no colour of its own. It takes that of what is beside it, or edges would go dark as they are enlarged.
    for (int i = 0; i < 2; i++)
        for (Tiles go = w->lit[i]; go;) {
            const int from = lowest(go);
            int to = from + 1;
            while (to < tiles_ && (go >> to & 1)) to++;
            go &= ~span_of(from, to - 1);
            for (int y = i ? kTile : -1, e = i ? kRows + 1 : kTile; y < e; y++) {
                uint32_t *d = w->row(y), *up = w->row(std::max(y - 1, -1)), *down = w->row(std::min(y + 1, kRows));
                for (int x = from * kTile; x < to * kTile; x += 4) {
                    const uint32x4_t v = vld1q_u32(d + x), clear = vcltq_u32(v, vdupq_n_u32(1u << 24));
                    if (!vmaxvq_u32(clear)) continue;
                    const uint8x16_t near = vmaxq_u8(vmaxq_u8(vld1q_u8((const uint8_t*)(d + x - 1)), vld1q_u8((const uint8_t*)(d + x + 1))),
                                                     vmaxq_u8(vld1q_u8((const uint8_t*)(up + x)), vld1q_u8((const uint8_t*)(down + x))));
                    vst1q_u32(d + x, vbslq_u32(clear, vandq_u32(vreinterpretq_u32_u8(near), vdupq_n_u32(0xffffffu)), v));
                }
            }
        }

    // Out with it: what is lit, and what is not as it should be in this buffer.
    int written = 0;
    for (int i = 0; i < 2; i++) {
        const int r = b * 2 + i;
        const Tiles lit = w->lit[i];
        Tiles go = lit | lit_[buffer_][r] | due_[buffer_][r];
        lit_[buffer_][r] = lit, due_[buffer_][r] = 0;
        while (go) {   // runs of the same kind
            const int from = lowest(go);
            const bool on = lit >> from & 1;
            int to = from + 1;
            while (to < tiles_ && (go >> to & 1) && (lit >> to & 1) == on) to++;
            go &= ~span_of(from, to - 1);
            written += to - from;
            tiles_out(r, from, to, *w, on);
        }
    }
    if (written) written_.fetch_add(written, std::memory_order_relaxed);
    for (int i = 0; i < 2; i++)
        for (Tiles go = w->lit[i]; go;) {
            const int from = lowest(go);
            int to = from + 1;
            while (to < tiles_ && (go >> to & 1)) to++;
            go &= ~span_of(from, to - 1);
            // (past the picture's edge too: nothing is kept there, but it may have been written)
            const int y0 = i ? kTile : -1, y1 = i ? kRows + 1 : kTile;
            for (int y = y0; y < y1; y++) memset(w->row(y) + from * kTile, 0, (size_t)(to - from) * kTile * 4);
        }
}

// Tiles [from, to) of a row of them, onto the screen: enlarged, under the HUD.
void SoftMesh::tiles_out(int tile_row, int from, int to, const Work& w, bool lit) const {
    const int x0 = from * kTile, x1 = std::min(to * kTile, w_ / 2), y0 = tile_row * kTile, y1 = std::min(y0 + kTile, h_ / 2);
    const Tiles hud = hud_has_[tile_row] & span_of(from, to - 1);
    for (int y = y0; y < y1; y++) {
        const int in = (tile_row & 1) * kTile + (y - y0);
        for (int low = 0; low < 2; low++) {
            uint32_t* o = out_ + (size_t)(2 * y + low) * w_ + 2 * x0;
            const uint32_t* h = hud ? hud_ + (size_t)(2 * y + low) * w_ + 2 * x0 : nullptr;
            if (!lit) {
                if (h) memcpy(o, h, (size_t)(x1 - x0) * 8);
                else memset(o, 0, (size_t)(x1 - x0) * 8);
                continue;
            }
            const uint32_t *near = w.row(in), *far = w.row(low ? in + 1 : in - 1);
            auto at = [&](int x) { return mostly(vld1q_u8((const uint8_t*)(near + x)), vld1q_u8((const uint8_t*)(far + x))); };
            uint8x16_t left = at(x0 - 4), mid = at(x0);
            for (int x = x0; x < x1; x += 4, o += 8) {
                const uint8x16_t right = at(x + 4);
                const uint32x4_t a = vreinterpretq_u32_u8(mostly(mid, vextq_u8(left, mid, 12))), c = vreinterpretq_u32_u8(mostly(mid, vextq_u8(mid, right, 4)));
                left = mid, mid = right;
                uint32x4_t p[2] = { vzip1q_u32(a, c), vzip2q_u32(a, c) };
                uint32_t part[8];                  // (a width that is no whole tile)
                const bool whole = x + 4 <= x1;
                if (h) {
                    if (!whole) memset(part, 0, sizeof part), memcpy(part, h, (size_t)(x1 - x) * 8);
                    for (int i = 0; i < 2; i++) p[i] = under(p[i], vld1q_u32((whole ? h : part) + 4 * i));
                    h += 8;
                }
                vst1q_u32(whole ? o : part, p[0]), vst1q_u32((whole ? o : part) + 4, p[1]);
                if (!whole) memcpy(o, part, (size_t)(x1 - x) * 8);
            }
        }
    }
}

}  // namespace render
