#include "ar/signal_map.hpp"

#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "ar/library.hpp"
#include "ar/pose.hpp"
#include "ar/scene.hpp"

namespace ar {

namespace {
constexpr float kNearestM = 8.0f;        // nearer to the pilot than this counts as this far
constexpr float kLevelFromM = 15.0f;     // cells nearer than this say nothing of the level elsewhere
constexpr float kAcrossM = 7.0f;         // a cell's reach across the line from the pilot,
constexpr float kOutM = 45.0f;           // outwards along it,
constexpr float kInM = 12.0f;            // and back towards the pilot
constexpr float kAlongMax = 3.0f;        // reaches past this many of those: nothing
constexpr float kMeasuredM = 7.0f;       // nearness to a place flown falls to 1/e at this
constexpr float kGreyNear = 0.20f;       // a dot less near than this (9 m off) is all grey,
constexpr float kColourNear = 0.50f;     // one nearer than this (6 m) all colour, between them a blend
constexpr float kWarnNear = kGreyNear;   // a warning is on every dot this near it: all that are not grey
constexpr int kVisitReads = 20;          // so many readings (2 s) since the last here: another time through
constexpr float kPrior = 0.6f;           // the common level's weight against the cells'
constexpr float kLevelShare = 0.7f;      // the common level: this share of the cells are under it (those
                                         // behind something, or where the SNR no longer rises, are too low)
constexpr int kReadyCells = 5;
constexpr float kFarM = 75.0f, kFadeM = 25.0f;   // dots fade out over the last of the lattice
constexpr float kFadeInM = 1.5f, kFullM = 4.0f;  // and close to the camera
constexpr float kUpM = 15.0f, kUpFadeM = 4.0f;    // and over the last of it up and down
constexpr float kRadiusM = 0.10f;
constexpr double kAboveGroundM = 0.8;

// A dot's place in its lattice cell: fixed, 0..1 each way.
uint32_t mix32(uint32_t h) {
    h ^= h >> 16; h *= 0x7feb352du;
    h ^= h >> 15; h *= 0x846ca68bu;
    return h ^ (h >> 16);
}
void jitter(int x, int y, int z, float j[3]) {
    uint32_t h = mix32((uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u ^ (uint32_t)z * 83492791u);
    for (int i = 0; i < 3; i++) {
        j[i] = (float)(h >> 8) / 16777216.0f;
        h = mix32(h + 0x9e3779b9u);
    }
}

int wrap(int a, int n) { const int m = a % n; return m < 0 ? m + n : m; }

constexpr float kColour[3][3] = { { 0.49f, 0.95f, 0.30f }, { 1.0f, 0.68f, 0.10f }, { 1.0f, 0.24f, 0.20f } };
// Not measured. The same in every theme, as the colours are; between a bright sky and dark grass,
// and covering enough to show over both.
constexpr float kGrey = 0.50f, kGreyAlpha = 0.70f, kColourAlpha = 0.95f;
}  // namespace

SignalMap::SignalMap() : dots_((size_t)kNXY * kNXY * kNZ) {}

void SignalMap::clear() {
    has_pilot_ = ready_ = false;
    pilot_ = Vec3();
    floor_z_ = 0;
    level_ = 0;
    since_refresh_ = 0;
    cells_.clear();
    at_.clear();
    for (Dot& p : dots_) p = Dot();
}

void SignalMap::set_pilot(const Vec3& p) {
    if (!cells_.empty() || !finite(p)) return;
    pilot_ = p;
    has_pilot_ = true;
    floor_z_ = p.z;
    for (Dot& d : dots_) d = Dot();
}

void SignalMap::from_pilot(float x, float y, float z, float* u, float* d) const {
    const float a = x - (float)pilot_.x, b = y - (float)pilot_.y, c = z - (float)pilot_.z;
    const float n = std::sqrt(a * a + b * b + c * c), k = n > 1e-3f ? 1 / n : 0;
    u[0] = a * k; u[1] = b * k; u[2] = c * k;
    *d = std::max(kNearestM, n);
}

// How much a cell says of a dot, 0..1.
float SignalMap::reach(const Dot& p, const Known& c) {
    const float along = p.d > c.d ? (p.d - c.d) / kOutM : (c.d - p.d) / kInM;
    if (along > kAlongMax) return 0;
    const float dt = p.u[0] * c.u[0] + p.u[1] * c.u[1] + p.u[2] * c.u[2];
    const float across2 = 2 * (1 - dt) * p.d * c.d / (kAcrossM * kAcrossM);
    if (across2 > 6) return 0;
    return std::exp(-across2 - along);
}

float SignalMap::nearness(const Dot& p, const Known& c) {
    const float x = p.x - c.px, y = p.y - c.py, z = p.z - c.pz;
    const float q = (x * x + y * y + z * z) / (kMeasuredM * kMeasuredM);
    return q > 6 ? 0 : std::exp(-q);
}

void SignalMap::place(Dot* p) const {
    from_pilot(p->x, p->y, p->z, p->u, &p->d);
    p->loss = 20 * std::log10(p->d);
    p->sum = p->sum_level = p->near = 0;
    p->warn = 0;
    for (const Known& c : cells_) {
        const float w = reach(*p, c) * c.weight;
        p->sum += w;
        p->sum_level += w * c.level;
        const float n = nearness(*p, c);
        p->near = std::max(p->near, n);
        if (n >= kWarnNear) p->warn = std::max(p->warn, (int)c.warn);
    }
}

void SignalMap::warn(Dot* p) const {
    p->warn = 0;
    for (const Known& c : cells_)
        if (c.warn > p->warn && nearness(*p, c) >= kWarnNear) p->warn = c.warn;
}

float SignalMap::level_at(const Dot& p) const {
    return (p.sum_level + kPrior * level_) / (p.sum + kPrior);
}

float SignalMap::estimate(const Vec3& q, float* measured) const {
    Dot p;
    p.x = (float)q.x; p.y = (float)q.y; p.z = (float)q.z;
    place(&p);
    if (measured) *measured = p.near;
    return level_at(p) - p.loss;
}

void SignalMap::put(const Known& c) {
    at_[key(c.x, c.y, c.z)] = (int)cells_.size();
    cells_.push_back(c);
}

void SignalMap::set(const Vec3& p, float left_db, bool lost, int warned) {
    if (!has_pilot_ || !finite(p) || !std::isfinite(left_db)) return;
    const Vec3 r = p - pilot_;
    if (norm(r) > 30000) return;
    const int x = (int)std::floor(r.x / kCellM), y = (int)std::floor(r.y / kCellM), z = (int)std::floor(r.z / kCellM);
    float u[3], d;
    from_pilot((float)p.x, (float)p.y, (float)p.z, u, &d);
    const float level = left_db + 20 * std::log10(d);
    auto it = at_.find(key(x, y, z));
    if (it == at_.end()) {
        if ((int)cells_.size() >= kMaxCells) drop_least();
        Known c;
        c.x = (int16_t)x; c.y = (int16_t)y; c.z = (int16_t)z;
        c.px = (float)(pilot_.x + (x + 0.5) * kCellM);
        c.py = (float)(pilot_.y + (y + 0.5) * kCellM);
        c.pz = (float)(pilot_.z + (z + 0.5) * kCellM);
        from_pilot(c.px, c.py, c.pz, c.u, &c.d);
        put(c);
        it = at_.find(key(x, y, z));
        for (Dot& q : dots_) if (q.ix != INT32_MIN) q.near = std::max(q.near, nearness(q, c));
    }
    Known& c = cells_[it->second];
    // Past kMaxWeight the old readings fade: the field changes, antennas do too.
    const float w0 = c.weight, l0 = c.level;
    c.weight = lost ? kLostWeight : std::min(kMaxWeight, w0 + 1);
    c.level = lost ? level : c.level + (level - c.level) / c.weight;
    const int say = warned < 0 ? warn_of(left_db) : std::min(2, warned), was = c.warn;
    c.warn = (int8_t)(++reads_ - c.last <= kVisitReads ? std::max(was, say) : say);
    c.last = reads_;
    if (c.warn != was)
        for (Dot& q : dots_) {
            if (q.ix == INT32_MIN || nearness(q, c) < kWarnNear) continue;
            if (c.warn > was) q.warn = std::max(q.warn, (int)c.warn);
            else warn(&q);
        }
    const float dw = c.weight - w0, dl = c.weight * c.level - w0 * l0;
    for (Dot& q : dots_) {
        if (q.ix == INT32_MIN) continue;
        const float k = reach(q, c);
        if (k <= 0) continue;
        q.sum += k * dw;
        q.sum_level += k * dl;
    }
    floor_z_ = std::max(floor_z_, p.z);
    if (!ready_ || ++since_refresh_ >= 10) refresh();
}

void SignalMap::refresh() {
    since_refresh_ = 0;
    std::vector<float> l;
    l.reserve(cells_.size());
    for (const Known& c : cells_) if (c.d >= kLevelFromM) l.push_back(c.level);
    if ((int)l.size() < kReadyCells) return;
    const size_t k = (size_t)((l.size() - 1) * kLevelShare);
    std::nth_element(l.begin(), l.begin() + (long)k, l.end());
    level_ = l[k];
    ready_ = true;
}

// Full: an eighth of the cells, the least flown and of those the oldest, make room.
void SignalMap::drop_least() {
    std::vector<int> order(cells_.size());
    for (size_t i = 0; i < order.size(); i++) order[i] = (int)i;
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return cells_[a].weight < cells_[b].weight; });
    std::vector<char> gone(cells_.size(), 0);
    for (size_t i = 0; i < order.size() / 8; i++) gone[order[i]] = 1;
    std::vector<Known> all;
    all.swap(cells_);
    at_.clear();
    for (size_t i = 0; i < all.size(); i++) if (!gone[i]) put(all[i]);
    for (Dot& p : dots_) p.ix = INT32_MIN;   // counted again as they are next met
}

std::vector<SignalMap::Cell> SignalMap::kept_cells() const { return { cells_.begin(), cells_.end() }; }

void SignalMap::restore(const Vec3& pilot, const std::vector<Cell>& cells) {
    clear();
    set_pilot(pilot);
    if (!has_pilot_) return;
    for (const Cell& k : cells) {
        if ((int)cells_.size() >= kMaxCells) break;
        if (!std::isfinite(k.level) || !(k.weight > 0) || at_.count(key(k.x, k.y, k.z))) continue;
        Known c;
        static_cast<Cell&>(c) = k;
        // Another day: today's readings soon count for more.
        c.weight = k.weight > kMaxWeight ? kLostWeight * 0.5f : std::min(kMaxWeight * 0.5f, k.weight);
        c.px = (float)(pilot_.x + (k.x + 0.5) * kCellM);
        c.py = (float)(pilot_.y + (k.y + 0.5) * kCellM);
        c.pz = (float)(pilot_.z + (k.z + 0.5) * kCellM);
        from_pilot(c.px, c.py, c.pz, c.u, &c.d);
        if (c.warn < 0 || c.warn > 2) c.warn = (int8_t)warn_of(c.level - 20 * std::log10(c.d));
        put(c);
        floor_z_ = std::max(floor_z_, (double)c.pz);
    }
    refresh();
}

void SignalMap::draw(const Lens& lens, const Pose& pose, Mesh2D* out) {
    if (!ready_ || !pose.att || !pose.pos || !pose.north || !finite(pose.p)) return;
    if (norm(pose.p) > 1e6) return;
    const int cx = (int)std::floor(pose.p.x / kStepXY) - kNXY / 2;
    const int cy = (int)std::floor(pose.p.y / kStepXY) - kNXY / 2;
    const int cz = (int)std::floor(pose.p.z / kStepZ) - kNZ / 2;
    double m[9];
    motion::qmat(motion::qconj(pose.q), m);
    const float scale = (float)lens.h / 1080.0f;
    const float min_px = 2.0f * scale, max_px = 7.0f * scale;
    // Dots new to the lattice need every cell's say: so many of those sums a frame, the rest
    // next frame (they come in at the faded edge).
    long budget = 150000;
    const float lowest = (float)(floor_z_ - kAboveGroundM);

    // Farther off the axis than the picture's corners: not worth the lens's sums.
    const double corner = std::hypot(lens.w, lens.h) / 2 / lens.f + 0.15;
    const float ahead = lens.kind == Lens::kFisheye && corner < kPi ? (float)std::cos(corner) : -1.0f;

    out->v.reserve(out->v.size() + 200000);
    for (int k = 0; k < kNZ; k++)
        for (int j = 0; j < kNXY; j++)
            for (int i = 0; i < kNXY; i++) {
                Dot& p = dots_[((size_t)k * kNXY + j) * kNXY + i];
                const int ix = cx + wrap(i - cx, kNXY), iy = cy + wrap(j - cy, kNXY), iz = cz + wrap(k - cz, kNZ);
                if (p.ix != ix || p.iy != iy || p.iz != iz) {
                    if (budget <= 0) continue;
                    budget -= (long)cells_.size() + 20;
                    float o[3];
                    jitter(ix, iy, iz, o);
                    p.ix = ix; p.iy = iy; p.iz = iz;
                    p.x = (float)((ix + o[0]) * kStepXY);
                    p.y = (float)((iy + o[1]) * kStepXY);
                    p.z = (float)((iz + o[2]) * kStepZ);
                    place(&p);
                }
                if (p.z > lowest) continue;   // in the ground
                const float x = p.x - (float)pose.p.x, y = p.y - (float)pose.p.y, z = p.z - (float)pose.p.z;
                const float d2 = x * x + y * y + z * z;
                if (d2 > kFarM * kFarM || d2 < kFadeInM * kFadeInM) continue;
                const Vec3 c{ m[0] * x + m[1] * y + m[2] * z, m[3] * x + m[4] * y + m[5] * z, m[6] * x + m[7] * y + m[8] * z };
                const float d = std::sqrt(d2);
                if (c.z < d * ahead) continue;
                double du, dv;
                if (!lens.project(c, &du, &dv) || !lens.inside(du, dv, -max_px)) continue;
                const float fade = std::min({ 1.0f, (kFarM - d) / kFadeM, (d - kFadeInM) / (kFullM - kFadeInM), (kUpM - std::fabs(z)) / kUpFadeM });
                if (fade <= 0.02f) continue;
                // Colour says measured here; what is only estimated is grey.
                const float t = std::min(1.0f, std::max(0.0f, (p.near - kGreyNear) / (kColourNear - kGreyNear)));
                float col[3] = { kGrey, kGrey, kGrey };
                if (t > 0) {
                    const float* full = kColour[p.warn];
                    for (int q = 0; q < 3; q++) col[q] += (full[q] - kGrey) * t;
                }
                const float a = fade * (kGreyAlpha + (kColourAlpha - kGreyAlpha) * t);
                const float r = std::min(max_px, std::max(min_px, (float)lens.f * kRadiusM / d));
                const float u = (float)du, v = (float)dv;
                // Small: a square. Larger: six sides.
                static const float kHex[6][2] = { { 1, 0 }, { 0.5f, 0.866f }, { -0.5f, 0.866f }, { -1, 0 }, { -0.5f, -0.866f }, { 0.5f, -0.866f } };
                static const float kSquare[4][2] = { { 0.88f, 0.88f }, { -0.88f, 0.88f }, { -0.88f, -0.88f }, { 0.88f, -0.88f } };
                const bool small = r < 2.6f * scale;
                const float (*s)[2] = small ? kSquare : kHex;
                const int n = small ? 4 : 6;
                const size_t at = out->v.size();
                out->v.resize(at + (size_t)(n - 2) * 3 * 6);
                float* w = &out->v[at];
                for (int q = 1; q + 1 < n; q++)
                    for (int e : { 0, q, q + 1 }) {
                        *w++ = u + s[e][0] * r;
                        *w++ = v + s[e][1] * r;
                        *w++ = col[0] * a;
                        *w++ = col[1] * a;
                        *w++ = col[2] * a;
                        *w++ = a;
                    }
            }
}

// ---- the files ----

namespace {
bool read_map(const std::string& path, SignalMap::Kept* k, bool cells) {
    FILE* f = std::fopen(path.c_str(), "r");
    if (!f) return false;
    char line[160];
    bool ok = false;
    while (std::fgets(line, sizeof(line), f)) {
        int x, y, z, warn = -1;
        float level, w;
        if (std::sscanf(line, "pilot %lf %lf", &k->lat, &k->lon) == 2) {
            ok = std::fabs(k->lat) <= 90 && std::fabs(k->lon) <= 180;
            if (!ok || !cells) break;
        } else if (ok && std::sscanf(line, "%d %d %d %f %f %d", &x, &y, &z, &level, &w, &warn) >= 5) {
            if (std::max({ std::abs(x), std::abs(y), std::abs(z) }) > 10000 || !(std::fabs(level) < 300)) continue;
            SignalMap::Cell c;
            c.x = (int16_t)x; c.y = (int16_t)y; c.z = (int16_t)z;
            c.level = level;
            c.weight = w;
            c.warn = (int8_t)(warn >= 0 && warn <= 2 ? warn : -1);   // (none in an older file)
            k->cells.push_back(c);
            if ((int)k->cells.size() >= SignalMap::kMaxCells) break;
        }
    }
    std::fclose(f);
    return ok;
}

std::vector<std::string> names(const std::string& dir) {
    std::vector<std::string> all;
    if (DIR* d = opendir(dir.c_str())) {
        while (dirent* e = readdir(d)) {
            const std::string n = e->d_name;
            if (n.size() > 4 && n.compare(n.size() - 4, 4, ".txt") == 0) all.push_back(n);
        }
        closedir(d);
    }
    return all;
}
}  // namespace

std::string SignalFiles::find(const std::string& quad, double lat, double lon) const {
    std::string best;
    double best_m = kSamePlaceM;
    for (const std::string& n : names(dir_)) {
        if (n.compare(0, quad.size() + 1, quad + "-") != 0) continue;
        SignalMap::Kept k;
        if (!read_map(dir_ + "/" + n, &k, false)) continue;
        const double m = distance_m(lat, lon, k.lat, k.lon);
        if (m <= best_m) { best_m = m; best = dir_ + "/" + n; }
    }
    return best;
}

bool SignalFiles::load(const std::string& quad, double lat, double lon, SignalMap::Kept* k) const {
    const std::string p = find(quad, lat, lon);
    *k = SignalMap::Kept();
    return !p.empty() && read_map(p, k, true);
}

bool SignalFiles::save(const std::string& quad, const SignalMap::Kept& k, int64_t now_s) const {
    mkdir(dir_.c_str(), 0755);
    std::string p = find(quad, k.lat, k.lon);
    if (p.empty()) p = dir_ + "/" + quad + "-" + std::to_string((long long)now_s) + ".txt";
    const std::string tmp = p + ".new";
    FILE* f = std::fopen(tmp.c_str(), "w");
    if (!f) return false;
    std::fprintf(f, "# the video link over the field (ar/signal_map): cells of 4 m from the pilot, level, weight, warning\n");
    std::fprintf(f, "pilot %.7f %.7f\n", k.lat, k.lon);
    for (const SignalMap::Cell& c : k.cells) std::fprintf(f, "%d %d %d %.1f %.1f %d\n", c.x, c.y, c.z, c.level, c.weight, c.warn);
    bool ok = !std::ferror(f) && std::fflush(f) == 0 && fsync(fileno(f)) == 0;
    ok = std::fclose(f) == 0 && ok;
    if (!ok || std::rename(tmp.c_str(), p.c_str()) != 0) {
        std::remove(tmp.c_str());
        return false;
    }
    // The oldest go.
    std::vector<std::pair<time_t, std::string>> all;
    for (const std::string& n : names(dir_)) {
        struct stat st {};
        if (stat((dir_ + "/" + n).c_str(), &st) == 0 && dir_ + "/" + n != p) all.push_back({ st.st_mtime, n });
    }
    std::sort(all.begin(), all.end());
    for (size_t i = 0; i + kKeep <= all.size(); i++) std::remove((dir_ + "/" + all[i].second).c_str());
    return true;
}

}  // namespace ar
