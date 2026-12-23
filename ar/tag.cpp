// See tag.hpp (where it is from, and its licence).
#include "ar/tag.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ar {

namespace {
// AprilTag 36h11, 6 x 6 cells row by row from the top left, 1 white.
const uint64_t CODE[TagReader::kIds] = {
0x21a146babull, 0x92d18fe9bull, 0x7089014bbull, 0x193979e27ull, 0x44153d3d7ull, 0x35cd5b8cfull,
0xa10ba56a0ull, 0x2b874a608ull, 0xb57fb8d44ull, 0x4e20b5a64ull, 0x61d897f2cull, 0xab3469ffcull,
0x594ca45c2ull, 0xfa1c2d2e2ull, 0x97c24b972ull, 0x75928624aull, 0x1caafe99aull, 0x3236ddc16ull,
0x884e527d6ull, 0x5771a8c7eull, 0xf52925b81ull, 0x2e59cc1a1ull, 0x7fa58ab31ull, 0xeb43384f9ull,
0x3913d5345ull, 0xd79b1a3b5ull, 0x0dfbe768dull, 0x5cd7a031dull, 0xb9c8f7a4bull, 0x46987e06bull,
0x6e0c5d527ull, 0x5bc567bb4ull, 0x1e6302bc2ull, 0x8ac7d046aull, 0xa65fe2326ull, 0x5400eb616ull,
0xf7a066836ull, 0x2dd0afdf6ull, 0x3b9cb60b1ull, 0xad6a1caf9ull, 0x93b62efb5ull, 0xbb210d93dull,
0xdee55094bull, 0xa0cd1479bull, 0x2a23abb27ull, 0x4f67f4b5full, 0x58a815818ull, 0x743427d64ull,
0x1dec40874ull, 0x892ab3a02ull, 0x38d5742eeull, 0x0c43567a1ull, 0x5db311cb1ull, 0xc957ca1f9ull,
0xa22457823ull, 0x29ace98f3ull, 0xccc52c528ull, 0xda8b3578cull, 0xd5b4b9e36ull, 0xac9cdd3ceull,
0xcbdaa8391ull, 0x1986256b1ull, 0xbae6cc889ull, 0xdf91b10e5ull, 0xa1a9d5a75ull, 0x2b651aa9dull,
0x4d5c2e19dull, 0x5b163736bull, 0xf753d60a8ull, 0x5e84b37d2ull, 0xfce43a9f2ull, 0xbb926d1a6ull,
0xed8d236e5ull, 0x6af846f37ull, 0xea56a5138ull, 0x5d497146cull, 0x470360ecaull, 0x8c4bcd67aull,
0x295f3901eull, 0xf6b577e97ull, 0x520602f5aull, 0xb5119492eull, 0x48e299ab7ull, 0xb79f5737aull,
0xa814c683eull, 0x2da900583ull, 0xd4aba4797ull, 0x982a0e65cull, 0xf480ccc15ull, 0x0b20ea732ull,
0xa9506710aull, 0x0486e2ee1ull, 0xb0a972615ull, 0xe73f3a257ull, 0x17e205b98ull, 0xec9ab2b24ull,
0xd9339e076ull, 0xeb8874f99ull, 0x9420a55ccull, 0xe364ff992ull
};

inline float at(const TagReader::Pic& im, float x, float y) {   /* bilinear; caller keeps it inside */
    const int ix = (int)x, iy = (int)y, fx = (int)((x - (float)ix) * 32), fy = (int)((y - (float)iy) * 32);
    const uint8_t *p = im.px + iy * im.w + ix, *q = p + im.w;
    return (float)((p[0] * (32 - fx) + p[1] * fx) * (32 - fy) + (q[0] * (32 - fx) + q[1] * fx) * fy) * (1 / 1024.0f);
}
bool inside(const TagReader::Pic& im, float x, float y, float m) { return x >= m && y >= m && x < (float)im.w - 1 - m && y < (float)im.h - 1 - m; }

/* square (0..1, 0..1) -> picture */
void homog(const float *u, const float *v, float *H) {
    const float sx = u[0] - u[1] + u[2] - u[3], sy = v[0] - v[1] + v[2] - v[3];
    const float dx1 = u[1] - u[2], dx2 = u[3] - u[2], dy1 = v[1] - v[2], dy2 = v[3] - v[2], d = dx1 * dy2 - dx2 * dy1;
    const float g = (sx * dy2 - dx2 * sy) / d, h = (dx1 * sy - sx * dy1) / d;
    H[0] = u[1] - u[0] + g * u[1], H[1] = u[3] - u[0] + h * u[3], H[2] = u[0];
    H[3] = v[1] - v[0] + g * v[1], H[4] = v[3] - v[0] + h * v[3], H[5] = v[0], H[6] = g, H[7] = h;
}
void hmap(const float *H, float s, float t, float *x, float *y) {
    const float w = 1 / (H[6] * s + H[7] * t + 1);
    *x = (H[0] * s + H[1] * t + H[2]) * w, *y = (H[3] * s + H[4] * t + H[5]) * w;
}

/* slide each side onto the dark-to-light edge nearest the guess. false = not a marker's outline */
bool edges(const TagReader::Pic& im, float *u, float *v, float slack, float *resid) {
    float L[4][3], rs = 0;
    for (int s = 0; s < 4; s++) {
        const int e = (s + 1) & 3;
        const float dx = u[e] - u[s], dy = v[e] - v[s], len = sqrtf(dx * dx + dy * dy);
        if (len < 8) return false;
        const float tx = dx / len, ty = dy / len, nx = ty, ny = -tx;   /* outward for clockwise corners */
        const float reach = slack < len * .22f ? slack : len * .22f;
        const int n = len < 24 ? 8 : len < 60 ? 12 : 16, steps = (int)ceilf(reach * 2) + 2;
        float px[16], py[16], off[16];
        int k = 0;
        for (int i = 0; i < n; i++) {
            const float f = .1f + .8f * ((float)i + .5f) / (float)n, x = u[s] + dx * f, y = v[s] + dy * f, r0 = (float)steps * .5f + 1;
            if (!inside(im, x - nx * r0, y - ny * r0, 1) || !inside(im, x + nx * r0, y + ny * r0, 1)) continue;
            float g[40], prev2 = at(im, x - nx * r0, y - ny * r0), prev = at(im, x - nx * (r0 - 1), y - ny * (r0 - 1)), best = 0;
            const int m = steps < 38 ? steps : 38;
            int bi = -1;
            for (int j = 0; j <= m; j++) {   /* 1 px steps, central difference */
                const float o = (float)j - r0 + 2, c = at(im, x + nx * o, y + ny * o);
                g[j] = c - prev2, prev2 = prev, prev = c;
                if (g[j] > best) best = g[j], bi = j;
            }
            if (bi < 0 || best < 8) continue;
            float d = (float)bi - r0 + 1;
            if (bi > 0 && bi < m) {
                const float a = g[bi - 1], b = g[bi + 1], q = a - 2 * best + b;
                if (q < -1e-3f) d += .5f * (a - b) / q;
            }
            px[k] = x + nx * d, py[k] = y + ny * d, off[k] = d, k++;
        }
        if (k < n / 2) return false;
        /* line: median offset first, then least squares on what agrees */
        float so[16];
        memcpy(so, off, sizeof(float) * (size_t)k);
        for (int i = 1; i < k; i++) {
            const float t = so[i];
            int j = i;
            for (; j && so[j - 1] > t; j--) so[j] = so[j - 1];
            so[j] = t;
        }
        const float med = so[k / 2];
        float a = tx, b = ty, cx = 0, cy = 0, tol = 1.6f + len * .05f, res = 0;
        int cnt = 0;
        for (int pass = 0; pass < 3; pass++) {
            float mx = 0, my = 0, xx = 0, xy = 0, yy = 0;
            cnt = 0, res = 0;
            for (int i = 0; i < k; i++) {
                const float r = pass ? (px[i] - cx) * -b + (py[i] - cy) * a : off[i] - med;
                if (fabsf(r) > tol) continue;
                mx += px[i], my += py[i], cnt++, res += r * r;
            }
            if (cnt < n / 2) return false;
            mx /= (float)cnt, my /= (float)cnt;
            for (int i = 0; i < k; i++) {
                const float r = pass ? (px[i] - cx) * -b + (py[i] - cy) * a : off[i] - med;
                if (fabsf(r) > tol) continue;
                const float X = px[i] - mx, Y = py[i] - my;
                xx += X * X, xy += X * Y, yy += Y * Y;
            }
            const float th = .5f * atan2f(2 * xy, xx - yy);
            a = cosf(th), b = sinf(th), cx = mx, cy = my;
            tol = pass ? .7f : 1.1f;
        }
        if (fabsf(a * tx + b * ty) < .93f) return false;   /* turned too far from the guess */
        L[s][0] = -b, L[s][1] = a, L[s][2] = b * cx - a * cy, rs += res / (float)cnt;
    }
    for (int s = 0; s < 4; s++) {   /* corner s = side s-1 meets side s */
        const float *p = L[(s + 3) & 3], *q = L[s], d = p[0] * q[1] - p[1] * q[0];
        if (fabsf(d) < .15f) return false;
        const float x = (p[1] * q[2] - p[2] * q[1]) / d, y = (p[2] * q[0] - p[0] * q[2]) / d;
        if (hypotf(x - u[s], y - v[s]) > slack * 2 + 4) return false;
        u[s] = x, v[s] = y;
    }
    *resid = sqrtf(rs * .25f);
    return true;
}
/* read the 36 cells. returns contrast, negative if it can't be a marker */
float cells(const TagReader::Pic& im, const float *u, const float *v, uint64_t *code) {
    float H[8], x, y, wht = 0, blk = 0, c[36];
    homog(u, v, H);
    for (int i = 0; i < 8; i++) {   /* the black frame, and the white paper just outside it */
        const float t = ((float)i + .5f) / 8;
        const float bk[4][2] = {{t, .0625f}, {t, .9375f}, {.0625f, t}, {.9375f, t}}, wh[4][2] = {{t, -.07f}, {t, 1.07f}, {-.07f, t}, {1.07f, t}};
        for (int k = 0; k < 4; k++) {
            hmap(H, bk[k][0], bk[k][1], &x, &y);
            if (!inside(im, x, y, 0)) return -1;
            blk += at(im, x, y);
            hmap(H, wh[k][0], wh[k][1], &x, &y);
            if (!inside(im, x, y, 0)) return -1;
            wht += at(im, x, y);
        }
    }
    wht /= 32, blk /= 32;
    if (wht - blk < 14) return -1;
    for (int i = 0; i < 36; i++) {
        hmap(H, ((float)(i % 6) + 1.5f) / 8, ((float)(i / 6) + 1.5f) / 8, &x, &y);
        c[i] = at(im, x, y);
    }
    /* small markers blur: undo part of what each cell's neighbours leak into it */
    const float side = hypotf(u[1] - u[0], v[1] - v[0]), k = side < 56 ? .12f * (56 - side) / 32 + .04f : 0, mid = .5f * (wht + blk);
    uint64_t z = 0;
    for (int i = 0; i < 36; i++) {
        const int X = i % 6, Y = i / 6;
        const float l = X ? c[i - 1] : blk, r = X < 5 ? c[i + 1] : blk, t = Y ? c[i - 6] : blk, b = Y < 5 ? c[i + 6] : blk;
        const float q = c[i] + k * (4 * c[i] - l - r - t - b);
        z = z << 1 | (q > mid);
    }
    *code = z;
    return wht - blk;
}

uint64_t rot90(uint64_t c) {   /* the same marker, starting from the next corner clockwise */
    uint64_t o = 0;
    for (int y = 0; y < 6; y++)
        for (int x = 0; x < 6; x++) {
            const int sx = 5 - y, sy = x;   /* cell (x,y) of the turned view */
            o = o << 1 | (c >> (35 - (sy * 6 + sx)) & 1);
        }
    return o;
}
}  // namespace

uint64_t tag_code(int id) { return id >= 0 && id < TagReader::kIds ? CODE[id] : 0; }

int TagReader::find(int i) {
    while (par_[i] != i) { par_[i] = par_[par_[i]]; i = par_[i]; }
    return i;
}

void TagReader::read(const Pic& im, const Pic* full, std::vector<Tag>* out) {
    out->clear();
    const int tw = im.w / 6, th = im.h / 6, W = tw * 6;
    if (tw < 4 || th < 4 || im.w > 4096) return;
    lo_.assign((size_t)tw * th, 0);
    hi_.assign((size_t)tw * th, 0);
    mn_.resize(W); mx_.resize(W);
    // the darkest and brightest of every 6 x 6 tile
    for (int ty = 0; ty < th; ty++) {
        std::fill(mn_.begin(), mn_.end(), 255);
        std::fill(mx_.begin(), mx_.end(), 0);
        for (int y = 0; y < 6; y++) {
            const uint8_t* p = im.px + (size_t)(ty * 6 + y) * im.w;
            uint8_t* a = mn_.data();
            uint8_t* b = mx_.data();
            for (int x = 0; x < W; x++) a[x] = p[x] < a[x] ? p[x] : a[x];
            for (int x = 0; x < W; x++) b[x] = p[x] > b[x] ? p[x] : b[x];
        }
        for (int tx = 0; tx < tw; tx++) {
            lo_[(size_t)ty * tw + tx] = *std::min_element(&mn_[tx * 6], &mn_[tx * 6] + 6);
            hi_[(size_t)ty * tw + tx] = *std::max_element(&mx_[tx * 6], &mx_[tx * 6] + 6);
        }
    }
    // dark runs, joined to the row above
    constexpr int kMaxRuns = 24000;
    run_.clear();
    par_.clear();
    thr_.assign(W, 0);
    dark_.assign((size_t)W + 8, 0);
    int prev = 0, prevn = 0;
    for (int y = 0; y < th * 6; y++) {
        const uint8_t* p = im.px + (size_t)y * im.w;
        const int ty = y / 6, start = (int)run_.size();
        if (y % 6 == 0)
            for (int tx = 0; tx < tw; tx++) {
                int a = 255, b = 0;
                for (int j = std::max(0, ty - 1); j <= std::min(th - 1, ty + 1); j++)
                    for (int i = std::max(0, tx - 1); i <= std::min(tw - 1, tx + 1); i++) {
                        a = std::min(a, (int)lo_[(size_t)j * tw + i]);
                        b = std::max(b, (int)hi_[(size_t)j * tw + i]);
                    }
                std::memset(&thr_[tx * 6], b - a < 22 ? 0 : a + (b - a) * 45 / 100 + 1, 6);   // 0: nothing here worth a look
            }
        for (int x = 0; x < W; x++) dark_[x] = p[x] < thr_[x] ? 255 : 0;
        // only where dark starts or stops matters: eight pixels at a time until one turns up
        for (int x = 0; x < W;) {
            uint64_t z;
            std::memcpy(&z, &dark_[x], 8);
            if (!z) { x += 8; continue; }
            x += __builtin_ctzll(z) >> 3;
            if (x >= W) break;
            const int open = x;
            for (; x < W; x += 8) {
                std::memcpy(&z, &dark_[x], 8);
                if (~z) { x += __builtin_ctzll(~z) >> 3; break; }
            }
            x = std::min(x, W);
            if ((int)run_.size() < kMaxRuns) {
                par_.push_back((int)run_.size());
                run_.push_back({ (int16_t)y, (int16_t)open, (int16_t)(x - 1), 0 });
            }
        }
        const int nr = (int)run_.size();
        for (int i = start, j = prev; i < nr && j < prev + prevn;) {
            if (run_[i].a <= run_[j].b && run_[j].a <= run_[i].b) {
                const int a = find(i), b = find(j);
                if (a != b) par_[std::max(a, b)] = std::min(a, b);
            }
            if (run_[i].b < run_[j].b) i++;
            else j++;
        }
        prev = start;
        prevn = nr - start;
    }
    const int nr = (int)run_.size();
    blob_.assign(nr, Blob{ 32767, 32767, -1, -1, 0 });
    for (int i = 0; i < nr; i++) {
        const int c = find(i);
        Blob& b = blob_[c];
        run_[i].c = c;
        b.x0 = std::min(b.x0, run_[i].a);
        b.x1 = std::max(b.x1, run_[i].b);
        b.y0 = std::min(b.y0, run_[i].y);
        b.y1 = std::max(b.y1, run_[i].y);
        b.n += run_[i].b - run_[i].a + 1;
    }
    for (int c = 0; c < nr; c++) {
        const Blob& b = blob_[c];
        const int bw = b.x1 - b.x0 + 1, bh = b.y1 - b.y0 + 1;
        if (b.n < 24 || bw < 7 || bh < 7 || bw > 5 * bh || bh > 5 * bw || b.x0 < 2 || b.y0 < 2 || b.x1 > im.w - 3 || b.y1 > im.h - 3 ||
            b.n < bw * bh / 6) continue;
        // its four corners: the farthest from the middle, the farthest from that, then the
        // farthest on either side of that diagonal
        const float mx = (b.x0 + b.x1) * .5f, my = (b.y0 + b.y1) * .5f;
        float P[4][2] = {}, d0 = -1, d1 = -1, d2 = 0, d3 = 0;
        int last = c;   // its runs lie within its rows: from its first one on
        while (last + 1 < nr && run_[last + 1].y <= b.y1) last++;
        for (int pass = 0; pass < 3; pass++)
            for (int i = c; i <= last; i++) {
                if (run_[i].c != c) continue;
                for (int e = 0; e < 2; e++) {
                    const float x = e ? run_[i].b : run_[i].a, y = run_[i].y;
                    if (pass == 0) {
                        const float d = (x - mx) * (x - mx) + (y - my) * (y - my);
                        if (d > d0) d0 = d, P[0][0] = x, P[0][1] = y;
                    } else if (pass == 1) {
                        const float d = (x - P[0][0]) * (x - P[0][0]) + (y - P[0][1]) * (y - P[0][1]);
                        if (d > d1) d1 = d, P[2][0] = x, P[2][1] = y;
                    } else {
                        const float d = (P[2][0] - P[0][0]) * (y - P[0][1]) - (P[2][1] - P[0][1]) * (x - P[0][0]);
                        if (d < d2) d2 = d, P[1][0] = x, P[1][1] = y;
                        if (d > d3) d3 = d, P[3][0] = x, P[3][1] = y;
                    }
                }
            }
        if (d1 < 49 || d2 > -.125f * d1 || d3 < .125f * d1) continue;   // too thin for a square
        Tag t;
        for (int i = 0; i < 4; i++) {
            t.u[i] = full ? P[i][0] * 2 + .5f : P[i][0];
            t.v[i] = full ? P[i][1] * 2 + .5f : P[i][1];
        }
        const Pic& use = full ? *full : im;
        if (!edges(use, t.u, t.v, full ? 5 : 2.5f, &t.rough) || !edges(use, t.u, t.v, 2, &t.rough)) continue;
        uint64_t code;
        if (cells(use, t.u, t.v, &code) < 0) continue;
        int id = -1, turned = 0, off = 3;
        for (int r = 0; r < 4; r++, code = rot90(code))
            for (int i = 0; i < kIds; i++) {
                const int d = __builtin_popcountll(code ^ CODE[i]);
                if (d < off) off = d, id = i, turned = r;
            }
        if (id < 0) continue;
        bool twice = false;
        for (const Tag& o : *out) twice |= o.id == id;
        if (twice) continue;
        Tag o = t;
        o.id = id;
        for (int i = 0; i < 4; i++) { o.u[i] = t.u[(i + turned) & 3]; o.v[i] = t.v[(i + turned) & 3]; }
        out->push_back(o);
    }
}

}  // namespace ar
