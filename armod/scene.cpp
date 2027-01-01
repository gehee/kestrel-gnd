#include "armod/scene.hpp"

#include <sys/mman.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "ar/scene.hpp"
#include "armod/program.hpp"

namespace armod {

using ar::Vec3;
using motion::Quat;

namespace {

bool fail(std::string* why, const std::string& s) { if (why) *why = s; return false; }

Vec3 turned(const Quat& q, const Vec3& v) {
    const double tx = 2 * (q.y * v.z - q.z * v.y), ty = 2 * (q.z * v.x - q.x * v.z), tz = 2 * (q.x * v.y - q.y * v.x);
    return { v.x + q.w * tx + q.y * tz - q.z * ty, v.y + q.w * ty + q.z * tx - q.x * tz, v.z + q.w * tz + q.x * ty - q.y * tx };
}
Vec3 crossed(const Vec3& a, const Vec3& b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
Vec3 vec(const float* p) { return { p[0], p[1], p[2] }; }

}  // namespace

ModScene::ModScene() {
    fd_ = Process::memory(sizeof(wire::Shared));
    if (fd_ < 0) return;
    void* m = mmap(nullptr, sizeof(wire::Shared), PROT_READ | PROT_WRITE, MAP_SHARED, fd_, 0);
    if (m == MAP_FAILED) { close(fd_); fd_ = -1; return; }
    shared_ = (wire::Shared*)m;
    shared_->magic = wire::kMagic;
}
ModScene::~ModScene() {
    if (shared_) munmap(shared_, sizeof(wire::Shared));
    if (fd_ >= 0) close(fd_);
}

bool ModScene::take_piece(const std::string& what, std::string* why) {
    unsigned id = 0, k = 0, a = 0, b = 0, flags = 0;
    int image = 0;
    char end = 0;
    if (!shared_) return fail(why, "there is no memory for its models");
    if (std::sscanf(what.c_str(), "image %u %u %u %u %c", &id, &k, &a, &b, &end) == 4) {
        const auto side = [](unsigned n) { return n >= 1 && n <= (unsigned)wire::kMostSide && (n & (n - 1)) == 0; };
        if (id < 1 || id > (unsigned)wire::kMostModels || !side(a) || !side(b)) return fail(why, "a picture of a size there is not");
        Model& m = model_[id];
        const size_t n = (size_t)a * b * 4;
        if (complete_ || m.mesh || m.done || k != m.image.size() || k >= (unsigned)wire::kMostImages) return fail(why, "a picture out of turn");
        if (bytes_ + n > kMostBytes) return fail(why, "its models and pictures are over " + std::to_string(kMostBytes >> 20) + " MB together: smaller pictures help most");
        Image im;
        im.w = (int)a;
        im.h = (int)b;
        im.rgba.assign(shared_->window, shared_->window + n);
        m.image.push_back(std::move(im));
        bytes_ += n;
        return true;
    }
    int n = 0;
    const bool mesh = std::sscanf(what.c_str(), "mesh %u %d %u %u %u %c", &id, &image, &flags, &a, &b, &end) == 5;
    if (mesh || std::sscanf(what.c_str(), "part %u %u %d %u %u %u %c", &id, &k, &image, &flags, &a, &b, &end) == 6) {
        if (id < 1 || id > (unsigned)wire::kMostModels || k >= (unsigned)wire::kLevels || a < 3 || a > wire::kMostCorners || b < 3 || b > wire::kMostIndex || b % 3 || (flags & ~(unsigned)wire::kPartFlags))
            return fail(why, "a part of a size there is not");
        const bool boned = flags & wire::kSkinned;
        const size_t vn = a * sizeof(wire::Vertex), in = b * sizeof(uint32_t), sn = boned ? a * sizeof(wire::Skin) : 0, size = vn + in + sn;
        const auto had = model_.find(id);
        scene3d::ModelRef from;
        if (mesh) {
            if (boned || b / 3 > wire::kMostMesh || a > 3 * wire::kMostMesh) return fail(why, "a shape made in flight of a size there is not");
            if (had != model_.end() && !had->second.mesh) return fail(why, "a shape in place of a model");
            if (image > 0) {                               // (another model's picture)
                const auto m = model_.find((unsigned)image);
                if (m == model_.end() || !m->second.done || m->second.chip.size() < 2) return fail(why, "a shape with a picture that is not there");
                from = m->second.chip[1];
            } else if (image != -1) return fail(why, "a shape with a picture that is not there");
            if (complete_) {                               // (so much in a picture, or it shows in the live video. Its process keeps to a quarter of it: one that was late may have several pictures' worth at once)
                const double now = Process::now_ms();
                if (now - mesh_since_ > 4) { mesh_since_ = now; mesh_bytes_ = 0; }
                if (mesh_bytes_ >= 4 * wire::kMeshBytes) return fail(why, "too many shapes in one picture");
                mesh_bytes_ += size;
            }
        } else if (complete_) return fail(why, "a model in the middle of a flight");
        const size_t was = mesh && had != model_.end() ? had->second.bytes : 0;
        if (bytes_ - was + size > kMostBytes) return fail(why, "its models and pictures are over " + std::to_string(kMostBytes >> 20) + " MB together");
        Part p;
        p.level = (int)k;
        p.image = mesh ? -1 : image;
        p.flags = flags;
        p.v.resize(a);
        p.index.resize(b);
        std::memcpy(p.v.data(), shared_->window, vn);
        std::memcpy(p.index.data(), shared_->window + vn, in);
        if (boned) { p.skin.resize(a); std::memcpy(p.skin.data(), shared_->window + vn + in, sn); }
        // (from here on the copy alone)
        for (uint32_t i : p.index) if (i >= a) return fail(why, "a triangle with a corner that is not there");
        for (const wire::Vertex& v : p.v) {
            for (float x : v.p) if (!(std::fabs(x) < 1e5f)) return fail(why, "a corner that is no place");
            for (float x : v.uv) if (!(std::fabs(x) <= 1e4f)) return fail(why, "a corner that is nowhere in its picture");
        }
        for (const wire::Skin& s : p.skin) if (s.w[0] + s.w[1] + s.w[2] + s.w[3] != 255) return fail(why, "a corner that hangs on nothing");
        if (mesh) {
            Model m;
            m.mesh = true;
            m.bytes = size;
            m.image_of = from;
            m.part.push_back(std::move(p));
            if (!finish(&m, why)) return false;
            bytes_ = bytes_ - was + size;
            model_[id] = std::move(m);
            return true;
        }
        Model& m = model_[id];
        if (m.done || m.mesh || image < -1 || image >= (int)m.image.size() || m.part.size() >= (size_t)(wire::kMostParts * wire::kLevels)) return fail(why, "a part out of turn");
        m.part.push_back(std::move(p));
        bytes_ += size;
        return true;
    }
    if (std::sscanf(what.c_str(), "anim %u %u %u %u %c", &id, &k, &a, &b, &end) == 4) {   // its joints, frames, clips
        const auto it = model_.find(id);
        if (it == model_.end() || it->second.done || it->second.joints || k < 1 || k > (unsigned)wire::kMostJoints || a < 1 || a > (unsigned)wire::kMostFrames || b > (unsigned)wire::kMostClips) return fail(why, "an animation of a size there is not");
        Model& m = it->second;
        const size_t many = (size_t)k * a * 12;
        if (bytes_ + many * sizeof(float) > kMostBytes) return fail(why, "its models and pictures are over " + std::to_string(kMostBytes >> 20) + " MB together");
        m.bones = std::make_shared<scene3d::Model>();
        m.bones->texture.w = (int)k * 3;
        m.bones->texture.h = (int)a;
        m.bones->texture.real.resize(many);
        m.clip.resize(b);
        std::memcpy(m.bones->texture.real.data(), shared_->window, many * sizeof(float));
        std::memcpy(m.clip.data(), shared_->window + many * sizeof(float), b * sizeof(wire::Clip));
        for (float x : m.bones->texture.real) if (!(std::fabs(x) < 1e5f)) return fail(why, "an animation that goes nowhere");
        for (const wire::Clip& c : m.clip) if (c.count < 1 || c.count > a || c.first > a - c.count) return fail(why, "an animation with frames that are not there");
        m.joints = (int)k;
        m.frames = (int)a;
        bytes_ += many * sizeof(float);
        return true;
    }
    float reach = 0;
    char values[300];
    if (std::sscanf(what.c_str(), "shader %u %d %f %u %u %u %299s %n", &id, &image, &reach, &flags, &a, &b, values, &n) == 7 && n == (int)what.size()) {
        if (complete_ || id != look_.size() + 1 || id > (unsigned)wire::kMostShaders || !(reach >= 0 && reach <= 20) || flags > 1 || a > wire::kShaderText || b > wire::kShaderText || (!a && !b)) return fail(why, "a shader out of turn");
        auto s = std::make_shared<scene3d::Shader>();
        s->pixel.assign((const char*)shared_->window, a);
        s->shape.assign((const char*)shared_->window + a, b);
        s->reach = b ? reach : 0;
        s->clear = flags & 1;
        std::string bad;
        if (!read_shader_values(values, &s->value, &bad)) return fail(why, "values: " + bad);
        int steps = 0, more = 0;
        if (a && !check_shader(s->pixel, true, &steps, &bad)) return fail(why, "pixel: " + bad);
        if (b && !check_shader(s->shape, false, &more, &bad)) return fail(why, "shape: " + bad);
        Look l;
        if (image > 0) {
            const auto m = model_.find((unsigned)image);
            if (m == model_.end() || !m->second.done || m->second.chip.size() < 2) return fail(why, "a shader with a picture that is not there");
            l.image = m->second.chip[1];
        }
        l.shader = s;
        l.ns = steps * kStepNs;
        look_[id] = std::move(l);
        return true;
    }
    if (what == "front") { wants_front_ = true; return true; }
    if (std::sscanf(what.c_str(), "done %u %c", &id, &end) == 1) {
        const auto it = model_.find(id);
        if (it == model_.end() || it->second.done || it->second.part.empty()) return fail(why, "a model with nothing in it");
        return finish(&it->second, why);
    }
    return fail(why, "a piece of a model that is not understood");
}

// Where a corner of it is in its own axes, as at has it (null: as it stands), and which way it faces.
Vec3 ModScene::stands(const Model& m, const Part& p, size_t i, const Placed* at, Vec3* n) const {
    const wire::Vertex& v = p.v[i];
    const Vec3 q = vec(v.p), f{ (double)v.n[0], (double)v.n[1], (double)v.n[2] };
    if (!m.joints) { if (n) *n = f; return q; }
    float o[12];
    skin::at(p.skin[i], m.frame(), m.joints, at ? at->frame[0] : 0, at ? at->frame[1] : 0, at ? at->mix : 0, o);
    if (n) *n = { o[0] * f.x + o[1] * f.y + o[2] * f.z, o[4] * f.x + o[5] * f.y + o[6] * f.z, o[8] * f.x + o[9] * f.y + o[10] * f.z };
    return { o[0] * q.x + o[1] * q.y + o[2] * q.z + o[3], o[4] * q.x + o[5] * q.y + o[6] * q.z + o[7], o[8] * q.x + o[9] * q.y + o[10] * q.z + o[11] };
}

bool ModScene::finish(Model* to, std::string* why) {
    Model& m = *to;
    Vec3 lo{ 1e9, 1e9, 1e9 }, hi{ -1e9, -1e9, -1e9 };
    double skin = 0;
    std::vector<skin::Box> box((size_t)m.joints);
    std::vector<std::vector<Vec3>> at(m.part.size());      // every corner as it stands
    for (size_t k = 0; k < m.part.size(); k++) {
        const Part& p = m.part[k];
        if (p.skin.empty() != (m.joints == 0)) return fail(why, "a model that moves, but for some of it");
        for (size_t i = 0; i < p.skin.size(); i++)
            for (int q = 0; q < 4; q++) {
                if (!p.skin[i].w[q]) continue;
                if (p.skin[i].j[q] >= m.joints) return fail(why, "a corner that hangs on nothing");
                box[p.skin[i].j[q]].add(p.v[i].p);
            }
        at[k].resize(p.v.size());
        for (size_t i = 0; i < p.v.size(); i++) at[k][i] = stands(m, p, i, nullptr);
    }
    const auto corners = [&](size_t k, size_t i, Vec3* c) { for (size_t q = 0; q < 3; q++) c[q] = at[k][m.part[k].index[i + q]]; };
    for (size_t k = 0; k < m.part.size(); k++) {
        const Part& p = m.part[k];
        m.triangles[p.level] += (int)(p.index.size() / 3);
        for (size_t i = 0; i < p.index.size(); i += 3) {
            Vec3 c[3];
            corners(k, i, c);
            for (int q = 0; q < 3; q++) {
                m.edge[p.level] = std::max(m.edge[p.level], (float)ar::norm(c[q] - c[(q + 1) % 3]));
                lo = { std::min(lo.x, c[q].x), std::min(lo.y, c[q].y), std::min(lo.z, c[q].z) };
                hi = { std::max(hi.x, c[q].x), std::max(hi.y, c[q].y), std::max(hi.z, c[q].z) };
            }
            if (p.level == 0) skin += 0.5 * ar::norm(crossed(c[1] - c[0], c[2] - c[0]));
        }
    }
    if (!m.triangles[0]) return fail(why, "a model with nothing in it");
    // (one it was not sent is left out)
    for (int q = 1; q < wire::kLevels; q++) if (m.triangles[q]) m.levels = q + 1;
    m.middle = (lo + hi) * 0.5;
    m.radius = 0.5 * ar::norm(hi - lo);
    if (m.joints) {                                        // whatever it plays
        const double c[3] = { m.middle.x, m.middle.y, m.middle.z };
        m.radius = std::max(m.radius, skin::reach(box, m.frame(), m.frames, c));
    }
    constexpr int kSpots = 160;
    double next = skin / kSpots / 2, sum = 0;
    for (size_t k = 0; k < m.part.size(); k++) {
        const Part& p = m.part[k];
        if (p.level) continue;
        m.both = m.both || (p.flags & wire::kBothSides);
        for (size_t i = 0; i < p.index.size(); i += 3) {
            Vec3 c[3];
            corners(k, i, c);
            const Vec3 n = crossed(c[1] - c[0], c[2] - c[0]);
            const double area = 0.5 * ar::norm(n);
            if (!(area > 0)) continue;
            // (a large triangle has several, spread over it; of a model that moves: with the joint its first corner hangs on most)
            int joint = -1;
            if (m.joints) {
                const wire::Skin& s = p.skin[p.index[i]];
                int q = 0;
                for (int z = 1; z < 4; z++) if (s.w[z] > s.w[q]) q = z;
                joint = s.j[q];
                for (int z = 0; z < 3; z++) c[z] = vec(p.v[p.index[i + (size_t)z]].p);
            }
            for (int s = 0; next < sum + area && m.spot.size() < kSpots; next += skin / kSpots, s++) {
                const double u = std::sqrt(std::fmod(0.5 + s * 0.754877666, 1.0)), w = std::fmod(0.5 + s * 0.569840291, 1.0);
                const Vec3 own = joint < 0 ? n : crossed(c[1] - c[0], c[2] - c[0]);
                m.spot.push_back({ c[0] * (1 - u) + c[1] * (u * (1 - w)) + c[2] * (u * w), own * (1 / std::max(1e-12, ar::norm(own))), (float)(skin / kSpots), joint });
            }
            sum += area;
        }
    }
    for (size_t i = 0; i <= m.image.size(); i++) m.chip.push_back(std::make_shared<scene3d::Model>());
    for (size_t i = 0; i < m.image.size(); i++) m.chip[i + 1]->texture = std::move(m.image[i]);
    m.image.clear();
    for (const Part& p : m.part) {
        scene3d::Model& c = *m.chip[(size_t)(p.image + 1)];
        const uint32_t from = (uint32_t)c.v.size(), first = (uint32_t)c.index.size();
        for (const wire::Vertex& v : p.v) {
            scene3d::Vertex o;
            std::memcpy(o.p, v.p, sizeof(o.p));
            std::memcpy(o.n, v.n, sizeof(o.n));
            std::memcpy(o.c, v.c, sizeof(o.c));
            o.n[3] = 0;
            if (!(p.flags & wire::kBlend)) o.c[3] = 255;
            o.k = 1;
            o.uv[0] = v.uv[0];
            o.uv[1] = v.uv[1];
            c.v.push_back(o);
        }
        for (const wire::Skin& s : p.skin) { scene3d::Skin o; std::memcpy(&o, &s, sizeof(o)); for (int q = 0; q < 4; q++) if (!o.w[q]) o.j[q] = 0; c.skin.push_back(o); }
        for (uint32_t i : p.index) c.index.push_back(from + i);
        m.range.push_back({ p.image + 1, first, (uint32_t)p.index.size(), from, from + (uint32_t)p.v.size() - 1 });
    }
    m.done = true;
    return true;
}

bool ModScene::sane(wire::Item* i) {
    float* const all[] = { i->pos, i->pos + 1, i->pos + 2, i->turn, i->turn + 1, i->turn + 2, i->turn + 3, i->vel, i->vel + 1, i->vel + 2,
                           i->spin, i->spin + 1, i->spin + 2, &i->size, &i->alpha, i->tint, i->tint + 1, i->tint + 2 };
    for (float* f : all) if (!std::isfinite(*f)) return false;
    for (float p : i->pos) if (std::fabs(p) > 6000) return false;
    float l = 0;
    for (float q : i->turn) l += q * q;
    if (!(l > 0.5f && l < 2)) return false;
    l = std::sqrt(l);
    for (float& q : i->turn) q /= l;
    if (!(i->size > 1e-6f && i->size < 1e6f)) return false;
    for (float& v : i->vel) v = std::clamp(v, -100.0f, 100.0f);
    for (float& v : i->spin) v = std::clamp(v, -40.0f, 40.0f);
    i->alpha = std::clamp(i->alpha, 0.0f, 1.0f);
    for (float& c : i->tint) c = std::clamp(c, 0.0f, 4.0f);
    i->flags &= wire::kItemFlags;
    i->label[wire::kLabel - 1] = 0;
    for (char* c = i->label; *c; c++) if (*c < 32 || *c > 126) *c = ' ';
    for (float& c : i->label_tint) c = std::isfinite(c) ? std::clamp(c, 0.0f, 1.0f) : 1;
    i->label_alpha = std::isfinite(i->label_alpha) ? std::clamp(i->label_alpha, 0.0f, 1.0f) : 1;
    i->label_px = std::isfinite(i->label_px) ? std::clamp(i->label_px, 12.0f, 90.0f) : 24;
    for (float& v : i->value) v = std::isfinite(v) ? std::clamp(v, -1e6f, 1e6f) : 0;
    if (!std::isfinite(i->clip_at) || !std::isfinite(i->clip_rate)) i->clip = 0;
    i->clip_at = i->clip ? std::clamp(i->clip_at, 0.0f, 1e5f) : 0;
    i->clip_rate = i->clip ? std::clamp(i->clip_rate, -20.0f, 20.0f) : 0;
    return true;
}

bool ModScene::sane(wire::Front* f) {
    for (float x : { f->o[0], f->o[1], f->o[2], f->foot, f->at }) if (!(std::fabs(x) <= 2e4f)) return false;
    float l = 0;
    for (float x : f->n) { if (!std::isfinite(x)) return false; l += x * x; }
    if (!(l > 0.5f && l < 2)) return false;
    for (float x : { f->speed, f->lean, f->soft, f->slow, f->by, f->free, f->rise, f->light[0], f->light[1], f->light[2] }) if (!std::isfinite(x)) return false;
    f->speed = std::clamp(f->speed, 0.0f, 500.0f);
    f->lean = std::clamp(f->lean, 0.0f, 10.0f);
    f->soft = std::clamp(f->soft, 0.5f, 200.0f);
    f->slow = std::clamp(f->slow, 0.0f, 1000.0f);
    f->by = std::clamp(f->by, 0.0f, 500.0f);
    f->free = std::clamp(f->free, f->by + 0.1f, 1000.0f);
    f->rise = std::clamp(f->rise, 0.0f, 100.0f);
    for (float& c : f->light) c = std::clamp(c, 0.0f, 1.0f);
    return true;
}

void ModScene::take(double t) {
    mesh_bytes_ = 0;                                       // (another picture)
    if (!shared_) return;
    // The copy: made again if the mod has come round to the same slot meanwhile.
    double list_t = 0;
    wire::Front front{};
    bool got = false;
    for (int turn = 0; turn < 3 && !got; turn++) {
        const uint32_t n = shared_->newest.load(std::memory_order_acquire);
        if (n == seen_ || n == 0) return;
        const wire::Slot& s = shared_->slot[(n - 1) % wire::kSlots];
        uint32_t many = 0;
        std::memcpy(&many, &s.n, sizeof(many));
        std::memcpy(&list_t, &s.t, sizeof(list_t));
        std::memcpy(&front, &s.front, sizeof(front));
        many = std::min<uint32_t>(many, wire::kMostItems);
        copy_.resize(many);
        std::memcpy(copy_.data(), s.item, many * sizeof(wire::Item));
        uint32_t copies = 0;
        std::memcpy(&copies, &s.copies, sizeof(copies));
        crowd_copy_.resize(std::min<uint32_t>(copies, wire::kMostCopies));
        std::memcpy((void*)crowd_copy_.data(), s.copy, crowd_copy_.size() * sizeof(wire::Copy));
        std::atomic_thread_fence(std::memory_order_acquire);
        const uint32_t after = shared_->newest.load(std::memory_order_relaxed);
        if (after - n >= (uint32_t)wire::kSlots - 1) continue;
        seen_ = n;
        got = true;
    }
    if (!got) return;                                      // (the one before stays)
    list_t_ = std::isfinite(list_t) && list_t <= t && list_t > t - 1 ? list_t : t;
    item_.clear();
    crowd_.clear();
    front.on = front.on == 1 && sane(&front);
    front_ = front;
    uint32_t named = 0;                                    // copies looked at: each is one crowd's, so there are no more than the slot has
    for (wire::Item i : copy_) {
        const auto m = model_.find(i.model);
        if (!sane(&i) || m == model_.end() || !m->second.done) { refused_++; continue; }
        if (i.shader && !look_.count(i.shader)) i.shader = 0;
        if (i.clip > m->second.clip.size()) i.clip = 0;
        if (i.many) {                                      // a crowd: those of it whose figures are right, and none to fly to
            const uint32_t from = i.first, to = i.many;
            i.flags &= ~(uint32_t)(wire::kTarget | wire::kInView);
            i.label[0] = 0;
            i.first = (uint32_t)crowd_.size();
            if (from > crowd_copy_.size() || to > crowd_copy_.size() - from || to > (uint32_t)wire::kMostCopies - named) { refused_++; continue; }
            named += to;
            for (uint32_t k = from; k < from + to; k++) {
                wire::Copy c = crowd_copy_[k];
                bool ok = std::isfinite(c.size) && c.size > 1e-6f && c.size < 1e6f && crowd_.size() < (size_t)wire::kMostCopies;
                for (float x : c.pos) ok = ok && std::isfinite(x) && std::fabs(x) <= 6000;
                for (float& x : c.vel) { ok = ok && std::isfinite(x); x = std::clamp(x, -100.0f, 100.0f); }
                double l = 0;
                for (int16_t q : c.turn) l += (double)q * q;
                ok = ok && l > 1e8;
                if (!std::isfinite(c.clip_at)) c.clip_at = 0;
                c.clip_at = std::clamp(c.clip_at, 0.0f, 1e5f);
                if (ok) crowd_.push_back(c); else refused_++;
            }
            i.many = (uint32_t)crowd_.size() - i.first;
            if (!i.many) continue;
        }
        item_.push_back(i);
    }
}

int ModScene::targets(Vec3* out, int max, bool arrows) const {
    int n = 0;
    for (const wire::Item& i : item_) if ((i.flags & wire::kTarget) && !(i.flags & wire::kInView) && !(arrows && (i.flags & wire::kDot)) && n < max) {
        const Quat q{ i.turn[0], i.turn[1], i.turn[2], i.turn[3] };
        out[n++] = vec(i.pos) + turned(q, model_.at(i.model).middle * i.size);
    }
    return n;
}

namespace {
// The way the camera looks, as a turn: x ahead, y to its right, z down.
Quat view_of(const ar::Pen& pen) {
    const Vec3 x = pen.from_camera({ 0, 0, 1 }) - pen.eye(), y = pen.from_camera({ 1, 0, 0 }) - pen.eye(), z = pen.from_camera({ 0, 1, 0 }) - pen.eye();
    const double m[3][3] = { { x.x, y.x, z.x }, { x.y, y.y, z.y }, { x.z, y.z, z.z } }, all = m[0][0] + m[1][1] + m[2][2];
    if (all > 0) { const double s = 2 * std::sqrt(all + 1); return { s / 4, (m[2][1] - m[1][2]) / s, (m[0][2] - m[2][0]) / s, (m[1][0] - m[0][1]) / s }; }
    const int a = m[0][0] > m[1][1] ? (m[0][0] > m[2][2] ? 0 : 2) : m[1][1] > m[2][2] ? 1 : 2, b = (a + 1) % 3, c = (a + 2) % 3;
    const double s = 2 * std::sqrt(std::max(1e-12, 1 + m[a][a] - m[b][b] - m[c][c]));
    double q[3];
    q[a] = s / 4;
    q[b] = (m[b][a] + m[a][b]) / s;
    q[c] = (m[c][a] + m[a][c]) / s;
    return { (m[c][b] - m[b][c]) / s, q[0], q[1], q[2] };
}
}  // namespace

void ModScene::labels(double t, const ar::Pen& pen, ar::Scene* out) const {
    if (hidden_) return;
    const double on = std::clamp(t - list_t_, 0.0, kCarryS);
    const Quat view = view_of(pen);
    std::vector<std::pair<double, ar::Label>> all;
    for (const wire::Item& i : item_) {
        if (!i.label[0] || i.label_alpha < 0.01f) continue;
        const Model& m = model_.at(i.model);
        const bool mine = i.flags & wire::kInView;
        const Quat own{ i.turn[0], i.turn[1], i.turn[2], i.turn[3] };
        Vec3 at = vec(i.pos) + vec(i.vel) * on;
        if (mine) at = pen.eye() + turned(view, at);
        else at = at + turned(own, m.middle * i.size) - Vec3{ 0, 0, m.radius * i.size };
        double u, v, d;
        if (!pen.point(at, &u, &v, &d) || !pen.lens().inside(u, v)) continue;
        ar::Label l;
        l.x = (float)u;
        l.y = (float)v - (mine ? 0 : 0.7f * i.label_px * (float)pen.lens().h / 1080);
        l.colour = { i.label_tint[0], i.label_tint[1], i.label_tint[2] };
        l.size = i.label_px;
        l.alpha = i.label_alpha;
        std::snprintf(l.text, sizeof(l.text), "%s", i.label);
        all.push_back({ mine ? 0 : d, l });
    }
    std::stable_sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& l : all) if (out->labels < ar::Scene::kLabels) out->label[out->labels++] = l.second;
}

float ModScene::light(const Vec3& n) {
    const Vec3 sun{ 0.36, 0.28, -0.89 };                   // (towards it)
    return (float)(0.62 - 0.12 * n.z + 0.38 * std::max(0.0, ar::dot(n, sun)));
}

ar::Front ModScene::front_at(double t, const Vec3& eye) const {
    ar::Front f;
    if (!front_.on) return f;
    f.o = vec(front_.o);
    f.n = vec(front_.n);
    f.at = front_.at + front_.speed * std::clamp(t - list_t_, 0.0, kCarryS);
    f.lean = front_.lean; f.foot = front_.foot; f.soft = front_.soft; f.slow = front_.slow;
    f.rise = front_.rise; f.by = front_.by; f.free = front_.free;
    f.quad = eye;
    f.light = { front_.light[0], front_.light[1], front_.light[2] };
    return f;
}

// The sides of its triangles, in its first fineness: a side that two of them have, once. False: there was nothing to do.
bool ModScene::make_edges(const Model& m) const {
    m.edges = std::make_shared<scene3d::Model>();
    if (m.joints) return false;
    struct Side { Vec3 a, b, n; };
    std::vector<Side> side;
    const auto before = [](const Vec3& a, const Vec3& b) { return a.x != b.x ? a.x < b.x : a.y != b.y ? a.y < b.y : a.z < b.z; };
    for (const Part& p : m.part) {
        if (p.level) continue;
        for (size_t i = 0; i < p.index.size(); i += 3) {
            const Vec3 c[3] = { vec(p.v[p.index[i]].p), vec(p.v[p.index[i + 1]].p), vec(p.v[p.index[i + 2]].p) };
            const Vec3 n = crossed(c[1] - c[0], c[2] - c[0]);
            const double l = ar::norm(n);
            if (!(l > 1e-9)) continue;
            for (int k = 0; k < 3; k++) {
                const Vec3 &a = c[k], &b = c[(k + 1) % 3];
                side.push_back(before(a, b) ? Side{ a, b, n * (1 / l) } : Side{ b, a, n * (1 / l) });
            }
        }
    }
    std::sort(side.begin(), side.end(), [&](const Side& x, const Side& y) { return before(x.a, y.a) || (!before(y.a, x.a) && before(x.b, y.b)); });
    const auto way = [](int8_t* o, const Vec3& n) { const double v[3] = { n.x, n.y, n.z }; for (int i = 0; i < 3; i++) o[i] = (int8_t)std::lround(std::clamp(v[i], -1.0, 1.0) * 127); };
    scene3d::Model& o = *m.edges;
    for (size_t i = 0; i < side.size();) {
        size_t to = i + 1;
        while (to < side.size() && !before(side[i].a, side[to].a) && !before(side[i].b, side[to].b)) to++;
        const Vec3 a = side[i].a, d = side[i].b - a;
        const double l = ar::norm(d);
        const Vec3 n1 = side[i].n, n2 = side[to - 1].n;
        i = to;
        if (!(l > 1e-6)) continue;
        const int n = std::clamp((int)std::ceil(l / 2.4), 1, 32);
        const uint32_t first = (uint32_t)o.line.size();
        for (int k = 0; k <= n; k++)
            for (int s = -1; s <= 1; s += 2) {
                scene3d::LineVertex v;
                ar::put3(v.p, a + d * ((double)k / n));
                way(v.along, d * (1 / l));
                v.along[3] = (int8_t)(127 * s);
                way(v.n1, n1);
                way(v.n2, n2);
                v.n1[3] = v.n2[3] = 0;
                o.line.push_back(v);
            }
        for (uint32_t k = 0; k < (uint32_t)n; k++) { const uint32_t p = first + 2 * k; o.index.insert(o.index.end(), { p, p + 1, p + 2, p + 2, p + 1, p + 3 }); }
    }
    return true;
}

const std::vector<ModScene::Placed>& ModScene::place(double t, const ar::Pen& pen, int most) const {
    placed_.clear();
    left_out_ = 0;
    if (hidden_) return placed_;
    const Quat view = view_of(pen);
    plain_ = 0;
    drawn_t_ = t;
    const double on = std::clamp(t - list_t_, 0.0, kCarryS);
    ahead_.clear();
    const ar::Front front = front_at(t, pen.eye());
    size_t make = 400;                                     // (the lines of so many triangles in a picture, but of one model at least: 1 to 2 ms for a large one)
    const auto soon = [&](const Model& m, bool edges) {    // it will be seen in a moment: a piece of it a picture
        if (ahead_.size() < 200) for (const auto& c : m.chip) if (!c->index.empty() && (ahead_.empty() || ahead_.back() != c)) ahead_.push_back(c);
        if (edges && !m.edges && make > 0) {
            size_t n = 0;
            for (const Part& p : m.part) if (!p.level) n += p.index.size() / 3;
            if (n <= make || make == 400) { make_edges(m); make -= std::min(make, n); }
        }
        if (edges && m.edges && ahead_.size() < 200) ahead_.push_back(m.edges);
    };
    const auto one = [&](const wire::Item& i, const Vec3& pos, const Quat& turn, double size, double alpha, double clip_at) -> Placed* {
        const Model& m = model_.at(i.model);
        Placed p;
        p.model = &m;
        p.id = i.id;
        p.model_id = i.model;
        p.size = size;
        p.target = i.flags & wire::kTarget;
        p.pos = pos;
        p.turn = turn;
        if (i.flags & wire::kInView) { p.pos = pen.eye() + turned(view, pos); p.turn = motion::qnorm(motion::qmul(view, turn)); }
        else if (i.flags & wire::kFacesYou) {
            const double a[3] = { 0, 0, std::atan2(pen.eye().y - p.pos.y, pen.eye().x - p.pos.x) };
            p.turn = motion::qexp(a);
        }
        if (i.shader) { p.look = &look_.at(i.shader); p.value = i.value; }
        const Vec3 middle = p.pos + turned(p.turn, m.middle * p.size);
        const double r = m.radius * p.size + (p.look ? p.look->shader->reach : 0);
        p.dist = ar::norm(middle - pen.eye());
        p.alpha = (float)alpha;
        if (i.flags & wire::kRises) {
            soon(m, i.flags & wire::kEdges);
            if (front_.on) {
                const double by = front.passed(middle), way = r * std::sqrt(1 + front.lean * front.lean), off = std::max(0.0, p.dist - r);
                if (by + way <= 0) return nullptr;         // (it is all before it: nothing of it yet)
                p.rising = by - way < front.whole(off);
                p.edges = p.rising && (i.flags & wire::kEdges) && by - way < 1.6 * front.soft;
            }
        }
        if (p.alpha < 0.004f || pen.misses(middle, r + (p.rising ? front.rise : 0)) || r * pen.lens().f < 0.4 * p.dist) return nullptr;   // (out of the picture, or under a pixel)
        if (i.clip) {                                      // which two of its frames it is between now
            const wire::Clip& c = m.clip[i.clip - 1];
            const double last = c.count - 1;
            double x = (i.clip_at + clip_at + i.clip_rate * on) * wire::kFramesS;
            if (i.flags & wire::kLoop) { x = last > 0 ? std::fmod(x, last) : 0; if (x < 0) x += last; }
            x = std::clamp(x, 0.0, last);
            const int a = (int)x;
            p.frame[0] = (int)c.first + a;
            p.frame[1] = (int)c.first + std::min(a + 1, (int)last);
            p.mix = (float)(x - a);
        }
        // The nearer, the shorter its edges have to be: no longer than a fifth of the way there.
        const double near = std::max(0.5, p.dist - r);
        p.level = 0;
        for (int q = 1; q < m.levels && m.edge[p.level] * p.size > (p.rising ? std::min(0.2 * near, 0.4 * front.soft) : 0.2 * near); q++) if (m.triangles[q]) p.level = q;
        std::copy(i.tint, i.tint + 3, p.tint);
        placed_.push_back(p);
        return &placed_.back();
    };
    for (const wire::Item& i : item_) {
        for (uint32_t k = i.first; k < i.first + i.many; k++) {
            const wire::Copy& c = crowd_[k];
            if (Placed* p = one(i, vec(c.pos) + vec(c.vel) * on, motion::qnorm({ c.turn[0] / 32767.0, c.turn[1] / 32767.0, c.turn[2] / 32767.0, c.turn[3] / 32767.0 }), (double)i.size * c.size, i.alpha * c.tint[3] / 255.0, c.clip_at))
                for (int q = 0; q < 3; q++) p->tint[q] *= c.tint[q] / 64.0f;
        }
        if (i.many) continue;
        const double s[3] = { i.spin[0] * on, i.spin[1] * on, i.spin[2] * on };
        one(i, vec(i.pos) + vec(i.vel) * on, motion::qnorm(motion::qmul(motion::qexp(s), { i.turn[0], i.turn[1], i.turn[2], i.turn[3] })), i.size, i.alpha, 0);
    }
    std::sort(placed_.begin(), placed_.end(), [](const Placed& a, const Placed& b) { return a.dist != b.dist ? a.dist < b.dist : a.id < b.id; });
    // Things of one model and one look are drawn in one go: they count as that many pieces once.
    int left = most, draws = kMostDraws;
    size_t kept = 0;
    struct Kind { const Model* m; int level; const Look* look; const float* value; bool rising; };
    std::vector<Kind> kinds;
    const auto known = [&](const Placed& p) {
        for (size_t k = kinds.size(); k-- > 0;) if (kinds[k].m == p.model && kinds[k].level == p.level && kinds[k].rising == p.rising && kinds[k].look == p.look && (!p.look || kinds[k].value == p.value || !std::memcmp(kinds[k].value, p.value, sizeof(wire::Item::value)))) return true;
        return false;
    };
    double shading = kShaderMs * 1e6;                      // nanoseconds
    const double all_px = (double)pen.lens().w * pen.lens().h;
    for (Placed& p : placed_) {
        while (p.level && (!p.model->triangles[p.level] || p.model->triangles[p.level] > left)) p.level--;
        const int n = p.model->triangles[p.level];
        if (!n || n > left) { left_out_++; continue; }
        if (p.look && !p.look->shader->pixel.empty()) {
            const double r = p.model->radius * p.size * pen.lens().f / std::max(0.5, p.dist), ns = p.look->ns * std::min(all_px, 2.0 * r * r);
            if (ns > shading) { p.look = nullptr; p.value = nullptr; plain_++; }
            else shading -= ns;
        }
        if (!known(p)) {
            int parts = 0;
            for (const Part& q : p.model->part) parts += q.level == p.level;
            if (parts > draws) { left_out_++; continue; }
            draws -= parts;
            kinds.push_back({ p.model, p.level, p.look, p.value, p.rising });
        }
        left -= n;
        placed_[kept++] = p;
    }
    placed_.resize(kept);
    return placed_;
}

// How much of the picture lies behind the things, from spots of their skin on a coarse grid. A hoop to fly through
// counts for its rim and not for its opening.
double ModScene::covered(const std::vector<Placed>& all, const ar::Pen& pen, double* middle) const {
    constexpr int W = 32, H = 18;
    float cell[H][W] = {};
    const ar::Lens& lens = pen.lens();
    const double cw = (double)lens.w / W, ch = (double)lens.h / H;
    int left = 6000;                                       // (spots looked at, at the most)
    const auto splat = [&](double u, double v, double px) {
        const double h = 0.5 * std::sqrt(px);
        const double x0 = std::max(0.0, (u - h) / cw), x1 = std::min((double)W, (u + h) / cw), y0 = std::max(0.0, (v - h) / ch), y1 = std::min((double)H, (v + h) / ch);
        for (int y = (int)y0; y < y1 && y < H; y++)
            for (int x = (int)x0; x < x1 && x < W; x++)
                cell[y][x] += (float)(std::max(0.0, std::min(x1, x + 1.0) - std::max(x0, (double)x)) * std::max(0.0, std::min(y1, y + 1.0) - std::max(y0, (double)y)));
    };
    for (const Placed& p : all) {
        double u, v, d;
        const double k = lens.f / std::max(0.5, p.dist), r = p.model->radius * p.size * k;
        if (r < 0.7 * cw || left <= 0) {
            if (pen.point(p.pos + turned(p.turn, p.model->middle * p.size), &u, &v)) splat(u, v, 1.6 * r * r * p.alpha);
            continue;
        }
        left -= (int)p.model->spot.size();
        for (const Model::Spot& s : p.model->spot) {
            Vec3 own = s.p, way = s.n;
            if (s.joint >= 0) {
                const float* o = p.model->frame() + 12 * ((size_t)p.frame[0] * (size_t)p.model->joints + (size_t)s.joint);
                own = { o[0] * s.p.x + o[1] * s.p.y + o[2] * s.p.z + o[3], o[4] * s.p.x + o[5] * s.p.y + o[6] * s.p.z + o[7], o[8] * s.p.x + o[9] * s.p.y + o[10] * s.p.z + o[11] };
                way = { o[0] * s.n.x + o[1] * s.n.y + o[2] * s.n.z, o[4] * s.n.x + o[5] * s.n.y + o[6] * s.n.z, o[8] * s.n.x + o[9] * s.n.y + o[10] * s.n.z };
                way = way * (1 / std::max(1e-9, ar::norm(way)));
            }
            const Vec3 w = p.pos + turned(p.turn, own * p.size), to = pen.eye() - w;
            double facing = ar::dot(turned(p.turn, way), to) / std::max(1e-6, ar::norm(to));
            if (facing <= 0) { if (!p.model->both) continue; facing = -facing; }
            if (!pen.point(w, &u, &v, &d)) continue;
            const double q = lens.f / std::max(0.5, d);
            splat(u, v, s.area * p.size * p.size * facing * q * q * p.alpha);
        }
    }
    double sum = 0, mid = 0;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            const double c = std::min(1.0f, cell[y][x]);
            sum += c;
            if (x >= W / 4 && x < W * 3 / 4 && y >= H / 4 && y < H * 3 / 4) mid += c;
        }
    *middle = mid / (W * H / 4);
    return sum / (W * H);
}

void ModScene::draw(double t, const ar::Pen& pen, bool flying) const {
    ar::Stage* const s = pen.stage();
    if (!s) {
        if (flying && pen.soft()) draw_soft(place(t, pen, flat_triangles), pen, pen.soft());
        else if (flying) draw_flat(place(t, pen, flat_triangles), pen);
        return;
    }
    if (!complete_ || !failed_.empty()) return;
    if (!sent_.ready()) {                                  // (a few pictures long, most often still on the ground)
        // Its shaders first, in a process of their own: one that breaks the driver or takes for ever does it there.
        if (!look_.empty() && !shader_trial_program.empty()) {
            const auto now = trial_.poll();
            if (now == ShaderTrial::kNone) {
                std::vector<scene3d::ShaderRef> all;
                for (const auto& l : look_) all.push_back(l.second.shader);
                trial_.start(all);
            }
            if (now == ShaderTrial::kFailed) failed_ = "assets.shader" + (trial_.which() ? " number " + std::to_string(trial_.which()) : std::string()) + ": " + trial_.why();
            if (now != ShaderTrial::kPassed) return;
            size_t k = 0;
            for (auto& l : const_cast<std::map<uint32_t, Look>&>(look_)) if (k < trial_.ns().size()) l.second.ns = trial_.ns()[k++];
        }
        std::vector<scene3d::ModelRef> all;
        ready(&all, &s->list.soon_as);
        for (const auto& m : all) s->list.soon.push_back(m);
        s->list.mods = true;
        sent_.sending(all, (int)s->list.soon_as.size());
        return;
    }
    if (flying) draw_chip(place(t, pen), pen);
}

// What the chip has to have before the first of it is drawn: its models, and one of every kind of drawing there can be.
bool ModScene::ready(std::vector<scene3d::ModelRef>* models, std::vector<scene3d::Draw>* as) const {
    const Model* some[2][2] = { { nullptr, nullptr }, { nullptr, nullptr } };   // with a skin, cut out
    bool picture = false;
    scene3d::ModelRef image, plain;
    for (const auto& e : model_) {
        const Model& m = e.second;
        if (!m.done) continue;
        for (size_t c = 0; c < m.chip.size(); c++) {
            if (!m.chip[c]->index.empty()) { models->push_back(m.chip[c]); if (!m.joints) plain = m.chip[c]; }
            if (c) { picture = true; image = m.chip[c]; }
        }
        if (m.bones) models->push_back(m.bones);
        for (const Part& p : m.part) some[m.joints > 0][(p.flags & wire::kMask) && p.image >= 0] = &m;
    }
    if (!plain) {                                          // (there may be shapes later on)
        static const std::shared_ptr<scene3d::Model> none = std::make_shared<scene3d::Model>();
        plain = none;
    }
    scene3d::Draw d;
    d.many = 1;
    bool waved = false;
    const auto want = [&](bool boned, bool cut, bool textured, bool sun, const Look* l) {
        d.front_only = waved;
        d.model = boned ? some[1][cut]->chip[0] : plain;
        if (boned) for (const auto& c : some[1][cut]->chip) if (!c->skin.empty()) d.model = c;
        d.bones = boned ? some[1][cut]->bones : nullptr;
        static const std::shared_ptr<scene3d::Model> no_image = std::make_shared<scene3d::Model>();
        d.image = textured ? image : scene3d::ModelRef(no_image);
        d.cut = cut;
        d.sun = sun;
        d.shader = l ? l->shader : nullptr;
        as->push_back(d);
    };
    for (int f = 0; f <= (wants_front_ ? 1 : 0); f++, waved = true)   // (and once more, as they come up)
    for (int boned = 0; boned < 2; boned++)
        for (int cut = 0; cut < 2; cut++) {
            if (!some[boned][cut] && (boned || cut)) continue;   // (plain ones: always)
            for (int sun = 0; sun < 2; sun++) { if (!cut) want(boned, cut, false, sun, nullptr); if (picture) want(boned, cut, true, sun, nullptr); }
            for (const auto& l : look_) want(boned, cut, cut, false, &l.second);
        }
    if (wants_front_) {                                    // (its edges)
        static const std::shared_ptr<scene3d::Model> line = [] { auto m = std::make_shared<scene3d::Model>(); m->line.resize(4); return m; }();
        scene3d::Draw e;
        e.model = line;
        e.front_only = true;
        as->push_back(e);
    }
    return true;
}

void ModScene::draw_chip(const std::vector<Placed>& all, const ar::Pen& pen) const {
    ar::Stage& s = *pen.stage();
    if (!ahead_.empty()) {
        s.list.mods = true;
        s.list.soon.insert(s.list.soon.end(), ahead_.begin(), ahead_.end());
    }
    if (all.empty()) return;
    if (!s.list.any) {
        s.look(pen, drawn_t_);
        s.list.near_a = 1;                                 // (what is near is as solid as the rest)
    }
    if (front_.on) {
        const ar::Front f = front_at(drawn_t_, pen.eye());
        scene3d::List::Front& o = s.list.front;
        o.on = true;
        ar::put3(o.o, f.o - pen.eye());
        ar::put3(o.n, f.n);
        ar::put3(o.light, f.light);
        o.at = (float)f.at; o.lean = (float)f.lean; o.foot = (float)(f.foot - pen.eye().z); o.soft = (float)f.soft;
        o.slow = (float)f.slow; o.rise = (float)f.rise; o.by = (float)f.by; o.free = (float)f.free;
    }
    const auto each = [&](const Placed& p) {
        const Quat& q = p.turn;
        const Vec3 x = turned(q, { p.size, 0, 0 }), y = turned(q, { 0, p.size, 0 }), z = turned(q, { 0, 0, p.size }), at = p.pos - pen.eye();
        const double m[12] = { x.x, y.x, z.x, at.x, x.y, y.y, z.y, at.y, x.z, y.z, z.z, at.z };
        scene3d::Each e;
        for (int k = 0; k < 12; k++) e.m[k] = (float)m[k];
        std::copy(p.tint, p.tint + 3, e.c);
        e.c[3] = p.alpha;
        e.frame[0] = (float)p.frame[0]; e.frame[1] = (float)p.frame[1]; e.frame[2] = p.mix;
        s.list.each.push_back(e);
    };
    // A part of its model that is seen through, as this one is drawn; or a solid one.
    const auto through = [](const Placed& p, const Part& o) { return (o.flags & wire::kBlend) || p.alpha < 0.996f || (p.look && p.look->shader->clear); };
    const auto parts = [&](const Placed& p, bool want) { int n = 0; for (const Part& o : p.model->part) n += o.level == p.level && through(p, o) == want; return n; };
    const auto add = [&](const Placed& p, uint32_t from, uint32_t many, bool want) {
        for (size_t i = 0; i < p.model->part.size(); i++) {
            const Part& o = p.model->part[i];
            if (o.level != p.level || through(p, o) != want) continue;
            const Model::Range& r = p.model->range[i];
            scene3d::Draw d;
            d.model = p.model->chip[(size_t)r.chip];
            d.first = r.first; d.count = r.count; d.lowest = r.lowest; d.highest = r.highest;
            d.each = from;
            d.many = many;
            d.still = !p.rising;
            d.image = p.look && p.look->image ? p.look->image : p.model->image_of;
            d.bones = p.model->bones;
            if (p.look) { d.shader = p.look->shader; std::copy(p.value, p.value + wire::kValues, d.value); }
            d.pass = want ? scene3d::Draw::kFading : scene3d::Draw::kSolid;
            d.both_sides = o.flags & wire::kBothSides;
            d.fog = false;
            d.sun = !(o.flags & wire::kUnlit);
            d.cut = o.flags & wire::kMask;
            d.whole = !(o.flags & wire::kBlend);
            s.list.draw.push_back(std::move(d));
        }
    };
    const auto same = [](const Placed& a, const Placed& b) {
        return a.model == b.model && a.level == b.level && a.rising == b.rising && a.look == b.look && (!a.look || a.value == b.value || !std::memcmp(a.value, b.value, sizeof(wire::Item::value)));
    };
    // The solid ones: all of a kind in one go, the nearest first (what they cover is not worked out).
    std::vector<std::vector<uint32_t>> kind;
    for (size_t i = 0; i < all.size(); i++) {
        if (!parts(all[i], false)) continue;
        size_t k = kind.size();
        while (k > 0 && !same(all[kind[k - 1][0]], all[i])) k--;
        if (!k) { kind.emplace_back(); k = kind.size(); }
        kind[k - 1].push_back((uint32_t)i);
    }
    for (const auto& k : kind) {
        const uint32_t from = (uint32_t)s.list.each.size();
        for (uint32_t i : k) each(all[i]);
        add(all[k[0]], from, (uint32_t)k.size(), false);
    }
    // Those seen through: the farthest first, and only what follows one another of a kind in one go.
    for (size_t i = all.size(); i-- > 0;) {
        const int n = parts(all[i], true);
        if (!n) continue;
        const uint32_t from = (uint32_t)s.list.each.size();
        const size_t first = i;
        each(all[i]);
        while (n == 1 && i > 0 && same(all[first], all[i - 1]) && parts(all[i - 1], true) == 1) each(all[--i]);
        add(all[first], from, (uint32_t)(first - i + 1), true);
    }
    // The edges of what the front is going over, alight.
    int lines = 40;
    for (const Placed& p : all) {
        if (!p.edges || !p.model->edges || lines-- <= 0) continue;
        scene3d::Draw d;
        d.model = p.model->edges;
        d.count = (uint32_t)d.model->index.size();
        d.pass = scene3d::Draw::kLines;
        ar::put3(d.at, p.pos - pen.eye());
        const Vec3 x = turned(p.turn, { p.size, 0, 0 }), y = turned(p.turn, { 0, p.size, 0 }), z = turned(p.turn, { 0, 0, p.size });
        const double m[9] = { x.x, y.x, z.x, x.y, y.y, z.y, x.z, y.z, z.z };
        for (int k = 0; k < 9; k++) d.turn[k] = (float)m[k];
        d.alpha = p.alpha;
        d.bias = 0.005f;
        std::copy(front_.light, front_.light + 3, d.rim.c);
        d.rim.a = 0.9f;
        d.rim.width_m = 0;
        d.rim.min_px = d.rim.max_px = 0.9f * pen.scale();
        d.inner = d.rim;
        d.front_only = d.hard = true;
        s.list.draw.push_back(std::move(d));
    }
}

void ModScene::draw_soft(const std::vector<Placed>& all, const ar::Pen& pen, std::vector<scene3d::SoftTri>* out) const {
    static thread_local std::vector<float> u, v, d, seen, glow;
    static thread_local std::vector<uint64_t> order;       // how far, as bits that sort, and which
    static thread_local std::vector<scene3d::SoftTri> tri;
    tri.clear();
    order.clear();
    const ar::Front rise = front_at(drawn_t_, pen.eye());
    const float W = (float)pen.lens().w, H = (float)pen.lens().h;
    const float* cam = pen.turn();
    for (size_t at_ = all.size(); at_-- > 0;) {          // (the farthest first, and as draw_chip has them where two are as far)
        const Placed& p = all[at_];
        const Model& m = *p.model;
        // Its own axes to the camera's.
        const Vec3 a[3] = { turned(p.turn, { p.size, 0, 0 }), turned(p.turn, { 0, p.size, 0 }), turned(p.turn, { 0, 0, p.size }) }, at = p.pos - pen.eye();
        float c[12];
        for (int r = 0; r < 3; r++) {
            const auto row = [&](const Vec3& q) { return (float)(cam[3 * r] * q.x + cam[3 * r + 1] * q.y + cam[3 * r + 2] * q.z); };
            c[4 * r] = row(a[0]); c[4 * r + 1] = row(a[1]); c[4 * r + 2] = row(a[2]); c[4 * r + 3] = row(at);
        }
        for (const Part& q : m.part) {
            if (q.level != p.level || q.index.empty()) continue;
            const size_t n = q.v.size();
            u.resize(n + 4); v.resize(n + 4); d.resize(n + 4);   // (d: how far; below nothing: not to be drawn)
            if (p.rising) { seen.resize(n); glow.resize(n); }
            if (p.rising || m.joints || pen.lens().kind != ar::Lens::kFisheye) {
                for (size_t i = 0; i < n; i++) {
                    Vec3 w = p.pos + turned(p.turn, stands(m, q, i, &p) * p.size);
                    if (p.rising) { seen[i] = (float)rise.seen(w); glow[i] = (float)(0.75 * rise.glow(w)); w = rise.place(w); }
                    double far = 0;
                    d[i] = pen.corner(w, &u[i], &v[i], &far) ? (float)far : -1;
                }
            } else {
                for (size_t i = 0; i < n; i += 4) {
                    const float* k[4];
                    for (size_t j = 0; j < 4; j++) k[j] = q.v[std::min(i + j, n - 1)].p;
                    const ar::F4 x{ k[0][0], k[1][0], k[2][0], k[3][0] }, y{ k[0][1], k[1][1], k[2][1], k[3][1] }, z{ k[0][2], k[1][2], k[2][2], k[3][2] };
                    ar::F4 uu, vv, dd;
                    const ar::I4 ok = pen.in_camera(c[0] * x + c[1] * y + c[2] * z + c[3], c[4] * x + c[5] * y + c[6] * z + c[7], c[8] * x + c[9] * y + c[10] * z + c[11], &uu, &vv, &dd);
                    dd = ar::pick4(ok, dd, ar::all4(-1));
                    std::memcpy(&u[i], &uu, 16); std::memcpy(&v[i], &vv, 16); std::memcpy(&d[i], &dd, 16);
                }
            }
            const scene3d::Model* image = q.image >= 0 ? m.chip[(size_t)q.image + 1].get() : m.image_of.get();
            const bool blend = q.flags & wire::kBlend, mask = q.flags & wire::kMask;
            for (size_t i = 0; i < q.index.size(); i += 3) {
                const uint32_t* k = &q.index[i];
                const float d0 = d[k[0]], d1 = d[k[1]], d2 = d[k[2]];
                if (d0 < 0 || d1 < 0 || d2 < 0) continue;
                const float x0 = u[k[0]], x1 = u[k[1]], x2 = u[k[2]], y0 = v[k[0]], y1 = v[k[1]], y2 = v[k[2]];
                if ((x0 < 0 && x1 < 0 && x2 < 0) || (x0 > W && x1 > W && x2 > W) || (y0 < 0 && y1 < 0 && y2 < 0) || (y0 > H && y1 > H && y2 > H)) continue;
                const bool front = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0) < 0;   // counter-clockwise as it is seen, the picture's y going down
                if (!front && !(q.flags & wire::kBothSides)) continue;
                const wire::Vertex* w[3] = { &q.v[k[0]], &q.v[k[1]], &q.v[k[2]] };
                float col[4];
                for (int s = 0; s < 4; s++) col[s] = (float)(w[0]->c[s] + w[1]->c[s] + w[2]->c[s]) * (1 / 765.0f);
                if (!blend && !(mask && image)) col[3] = mask && col[3] < 0.5f ? 0.0f : 1.0f;
                float lit = 1;
                if (!(q.flags & wire::kUnlit)) {
                    Vec3 nrm;
                    for (int j = 0; j < 3; j++) { Vec3 way; stands(m, q, k[j], &p, &way); nrm = nrm + way; }
                    nrm = turned(p.turn, nrm);
                    const double l = ar::norm(nrm) * (front ? 1 : -1);
                    if (std::fabs(l) > 1e-9) lit = light(nrm * (1 / l));
                }
                for (int s = 0; s < 3; s++) col[s] = std::min(1.0f, col[s] * lit * p.tint[s]);
                col[3] *= p.alpha;
                if (p.rising) {
                    const float g = (glow[k[0]] + glow[k[1]] + glow[k[2]]) / 3, to[3] = { rise.light.r, rise.light.g, rise.light.b };
                    for (int s = 0; s < 3; s++) col[s] += (to[s] - col[s]) * g;
                    col[3] *= (seen[k[0]] + seen[k[1]] + seen[k[2]]) / 3;
                }
                if (col[3] <= 0.004f) continue;
                scene3d::SoftTri t;
                t.x[0] = x0; t.x[1] = x1; t.x[2] = x2; t.y[0] = y0; t.y[1] = y1; t.y[2] = y2;
                if (image) for (int j = 0; j < 3; j++) { t.u[j] = w[j]->uv[0]; t.v[j] = w[j]->uv[1]; }
                if (blend) {
                    // A strip of light that is narrower than a pixel would fall between them: it gets as wide as one, and weaker for
                    // it. (Its two triangles share the long side; each one's corner goes outwards.)
                    constexpr float kLeast = 1.2f;
                    float side = 0;
                    int far = 0;                           // the corner across from the longest side
                    for (int j = 0; j < 3; j++) {
                        const int j1 = (j + 1) % 3, j2 = (j + 2) % 3;
                        const float dx = t.x[j2] - t.x[j1], dy = t.y[j2] - t.y[j1], l = dx * dx + dy * dy;
                        if (l > side) { side = l; far = j; }
                    }
                    const float twice = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0), high = std::fabs(twice) / std::sqrt(side);
                    if (high < kLeast && side > 9 * kLeast * kLeast && side < 1e6f) {
                        const int j1 = (far + 1) % 3, j2 = (far + 2) % 3;
                        const float by = (kLeast - high) * (twice < 0 ? -1.0f : 1.0f) / std::sqrt(side);
                        t.x[far] -= (t.y[j2] - t.y[j1]) * by;
                        t.y[far] += (t.x[j2] - t.x[j1]) * by;
                        col[3] *= std::max(0.3f, high / kLeast);
                    }
                }
                const float by = 255 * std::min(1.0f, col[3]);
                const auto byte = [](float f) { return (uint32_t)(f + 0.5f); };
                t.colour = byte(by) << 24 | byte(col[0] * by) << 16 | byte(col[1] * by) << 8 | byte(col[2] * by);
                t.image = image;
                t.whole = !blend && !mask;
                // (light goes over what is there as a whole, as draw_chip has it: by triangles, a ring's glow would be over some of its
                // bright line and under the rest)
                const float far = blend && m.radius * p.size < 20 ? 3 * (float)p.dist : d0 + d1 + d2;
                uint32_t bits;
                std::memcpy(&bits, &far, 4);               // (of two that are not below nothing, the larger has the larger bits)
                order.push_back((uint64_t)~bits << 32 | (uint32_t)tri.size());
                tri.push_back(t);
            }
        }
    }
    std::sort(order.begin(), order.end());                 // the farthest first; as far as each other: as they came
    out->reserve(out->size() + order.size());
    for (const uint64_t o : order) out->push_back(tri[(uint32_t)o]);
}

void ModScene::draw_flat(const std::vector<Placed>& all, const ar::Pen& pen) const {
    struct Tri { float d, x[3], y[3], c[4]; };
    std::vector<Tri> tri;
    std::vector<float> u, v;
    std::vector<double> d;
    std::vector<char> ok;
    std::vector<float> seen, glow;
    const ar::Front rise = front_at(drawn_t_, pen.eye());
    for (const Placed& p : all) {
        const Model& m = *p.model;
        bool pictures = false;
        for (const Part& q : m.part) pictures = pictures || q.image >= 0 || m.image_of;
        const int level = pictures ? m.levels - 1 : p.level;   // (a triangle has one colour here: smaller ones for a picture)
        for (const Part& q : m.part) {
            if (q.level != level) continue;
            const size_t n = q.v.size();
            u.resize(n); v.resize(n); d.resize(n); ok.resize(n); seen.resize(n); glow.resize(n);
            for (size_t i = 0; i < n; i++) {
                Vec3 w = p.pos + turned(p.turn, stands(m, q, i, &p) * p.size);
                if (p.rising) { seen[i] = (float)rise.seen(w); glow[i] = (float)(0.75 * rise.glow(w)); w = rise.place(w); }
                ok[i] = pen.corner(w, &u[i], &v[i], &d[i]);
            }
            for (size_t i = 0; i < q.index.size(); i += 3) {
                const uint32_t* k = &q.index[i];
                if (!ok[k[0]] || !ok[k[1]] || !ok[k[2]]) continue;
                const float turn = (u[k[1]] - u[k[0]]) * (v[k[2]] - v[k[0]]) - (u[k[2]] - u[k[0]]) * (v[k[1]] - v[k[0]]);
                const bool front = turn < 0;               // counter-clockwise as it is seen, the picture's y going down
                if (!front && !(q.flags & wire::kBothSides)) continue;
                Tri t;
                t.d = (float)((d[k[0]] + d[k[1]] + d[k[2]]) / 3);
                float c[4] = { 0, 0, 0, 0 }, uv[2] = { 0, 0 };
                Vec3 nrm;
                for (int j = 0; j < 3; j++) {
                    const wire::Vertex& w = q.v[k[j]];
                    t.x[j] = u[k[j]];
                    t.y[j] = v[k[j]];
                    for (int s = 0; s < 4; s++) c[s] += w.c[s] / 765.0f;
                    uv[0] += w.uv[0] / 3; uv[1] += w.uv[1] / 3;
                    Vec3 way;
                    stands(m, q, k[j], &p, &way);
                    nrm = nrm + way;
                }
                if (q.image >= 0 || m.image_of) {
                    const Image& im = *m.picture(q.image);
                    const auto at = [](float x, int n_) { const int i_ = (int)std::floor(x * (float)n_); return ((i_ % n_) + n_) % n_; };
                    const uint8_t* px = &im.rgba[4 * ((size_t)at(uv[1], im.h) * (size_t)im.w + (size_t)at(uv[0], im.w))];
                    for (int s = 0; s < 4; s++) c[s] *= px[s] / 255.0f;
                }
                if (q.flags & wire::kMask) c[3] = c[3] < 0.5f ? 0 : 1;
                else if (!(q.flags & wire::kBlend)) c[3] = 1;
                nrm = turned(p.turn, nrm);
                const double l = ar::norm(nrm) * (front ? 1 : -1);
                const float lit = (q.flags & wire::kUnlit) || std::fabs(l) < 1e-9 ? 1 : light(nrm * (1 / l));
                for (int s = 0; s < 3; s++) t.c[s] = std::min(1.0f, c[s] * lit * p.tint[s]);
                t.c[3] = c[3] * p.alpha;
                if (p.rising) {
                    const float g = (glow[k[0]] + glow[k[1]] + glow[k[2]]) / 3, light_[3] = { rise.light.r, rise.light.g, rise.light.b };
                    for (int s = 0; s < 3; s++) t.c[s] += (light_[s] - t.c[s]) * g;
                    t.c[3] *= (seen[k[0]] + seen[k[1]] + seen[k[2]]) / 3;
                }
                if (t.c[3] > 0.004f) tri.push_back(t);
            }
        }
    }
    std::sort(tri.begin(), tri.end(), [](const Tri& a, const Tri& b) { return a.d > b.d; });
    for (const Tri& t : tri)
        for (int j = 0; j < 3; j++) pen.vtx(t.x[j], t.y[j], { t.c[0], t.c[1], t.c[2] }, t.c[3], ar::Pen::kOver);
}

}  // namespace armod
