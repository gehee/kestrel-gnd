#include "sound/voices.hpp"

#include <algorithm>
#include <cmath>

namespace sound {

void Voices::place(Voice* v, const base::SoundCmd& c) {
    const float vol = std::clamp(c.volume, 0.0f, 1.0f), pan = std::clamp(c.pan, -1.0f, 1.0f);
    // To a side: the other ear has less of it, this one no more.
    v->l_to = vol * (pan > 0 ? std::cos(pan * 1.5708f) : 1);
    v->r_to = vol * (pan < 0 ? std::cos(-pan * 1.5708f) : 1);
    v->step_to = std::exp2(double(std::clamp(c.pitch, -24.0f, 24.0f)) / 12);
}

void Voices::end(Voice* v, float seconds) {
    const float step = 1 / std::max(1.0f, std::max(0.005f, seconds) * Pcm::kRate);
    v->out_step = std::max(v->out_step, step);
}

void Voices::begin(const Pcm* p, const base::SoundCmd& c) {
    // Room for it: of too many of one sound the oldest goes, and of too many at all the oldest that is played once,
    // and only then one that goes round.
    if (!c.loop && !p->loop)
        for (Voice& v : v_)
            if (v.pcm == p && v.out_step == 0 && v.at < kSameFrames) {
                Voice w;
                place(&w, c);
                v.l_to = std::max(v.l_to, w.l_to);
                v.r_to = std::max(v.r_to, w.r_to);
                if (c.id) v.id = c.id;
                return;
            }
    int same = 0, live = 0;
    Voice *oldest_same = nullptr, *oldest = nullptr, *free = nullptr, *least = nullptr;
    for (Voice& v : v_) {
        if (!v.pcm) { free = &v; continue; }
        if (v.out_step > 0) { if (!least || v.out < least->out) least = &v; continue; }
        live++;
        if (v.pcm == p) { same++; if (!oldest_same || v.born < oldest_same->born) oldest_same = &v; }
        if (!oldest || (oldest->loop && !v.loop) || (oldest->loop == v.loop && v.born < oldest->born)) oldest = &v;
    }
    if (same >= kMostSame && oldest_same) end(oldest_same, 0.005f);
    else if (live >= kMost && oldest) end(oldest, 0.005f);
    Voice* to = free ? free : least;      // (none free: the one nearest its end is cut there)
    if (!to) return;
    *to = Voice();
    to->pcm = p;
    to->id = c.id;
    to->born = ++births_;
    to->loop = c.loop || p->loop;
    place(to, c);
    to->l = to->l_to;
    to->r = to->r_to;
    to->step = to->step_to;
    to->fresh = true;
}

void Voices::run(const base::SoundCmd& c) {
    if (c.op == base::SoundCmd::kNew) {
        n_wait_ = 0;
        return change(nullptr, next_wait_ ? next_backup_ : backup_, false);
    }
    if (c.op == base::SoundCmd::kPlay) {
        const Pcm* p = !next_wait_ && bank_ ? bank_->find(c.name) : nullptr;
        if (!p && !next_wait_ && backup_) p = backup_->find(c.name);
        if (p) return begin(p, c);
        if (c.loop && c.id && (next_wait_ || !ready_) && n_wait_ < int(wait_.size())) wait_[size_t(n_wait_++)] = c;
        return;
    }
    if (!c.id) {
        if (c.op != base::SoundCmd::kStop) return;
        n_wait_ = 0;
        for (Voice& v : v_) if (v.pcm && v.loop) end(&v, c.seconds);
        return;
    }
    for (int i = 0; i < n_wait_; i++) {
        base::SoundCmd& w = wait_[size_t(i)];
        if (w.id != c.id) continue;
        if (c.op == base::SoundCmd::kStop) w = wait_[size_t(--n_wait_)];
        else { w.volume = c.volume; w.pan = c.pan; w.pitch = c.pitch; }
        return;
    }
    for (Voice& v : v_) {
        if (!v.pcm || v.id != c.id) continue;
        if (c.op == base::SoundCmd::kStop) end(&v, c.seconds);
        else place(&v, c);
    }
}

void Voices::stop_all(float seconds) {
    n_wait_ = 0;
    for (Voice& v : v_) if (v.pcm) end(&v, seconds);
}

void Voices::bank(std::shared_ptr<const SoundBank> b, std::shared_ptr<const SoundBank> backup) { change(std::move(b), std::move(backup), true); }

void Voices::change(std::shared_ptr<const SoundBank> b, std::shared_ptr<const SoundBank> backup, bool ready) {
    next_ = std::move(b);
    next_backup_ = std::move(backup);
    next_wait_ = true;
    next_ready_ = ready;
    for (Voice& v : v_) if (v.pcm) end(&v, 0.02f);
}

bool Voices::one(Voice* v, float* lr, size_t frames) {
    const int16_t* s = v->pcm->lr.data();
    const size_t n = v->pcm->frames();
    const float ease = std::min(1.0f, float(frames) / kEaseFrames);
    const float l1 = v->l + (v->l_to - v->l) * ease, r1 = v->r + (v->r_to - v->r) * ease;
    const float dl = (l1 - v->l) / float(frames), dr = (r1 - v->r) / float(frames);
    const double st1 = v->step + (v->step_to - v->step) * ease, ds = (st1 - v->step) / double(frames);
    float l = v->l, r = v->r;
    double step = v->step, at = v->at;
    size_t up = v->fresh ? 0 : 24;
    v->fresh = false;
    const auto put = [&](size_t i, float a, float b) {
        float g = v->out * (1.0f / 32768);
        if (up < 24) { const float u = float(++up) / 24; g *= u * u * (3 - 2 * u); }
        lr[2 * i] += a * l * g;
        lr[2 * i + 1] += b * r * g;
    };
    for (size_t i = 0; i < frames; i++) {
        if (at >= double(n)) {
            if (!v->loop) return false;
            at -= double(n) * std::floor(at / double(n));
        }
        const size_t k = size_t(at);
        const float f = float(at - double(k));
        if (f == 0) put(i, s[2 * k], s[2 * k + 1]);
        else {                                        // (between two samples: a curve through four)
            const auto near = [&](long o) -> size_t {
                const long q = long(k) + o, m = long(n);
                return size_t(v->loop ? (q + m) % m : std::clamp(q, 0L, m - 1));
            };
            const size_t a = near(-1), c = near(1), d = near(2);
            float y[2];
            for (size_t ch = 0; ch < 2; ch++) {
                const float p0 = s[2 * a + ch], p1 = s[2 * k + ch], p2 = s[2 * c + ch], p3 = s[2 * d + ch];
                y[ch] = p1 + 0.5f * f * (p2 - p0 + f * (2 * p0 - 5 * p1 + 4 * p2 - p3 + f * (3 * (p1 - p2) + p3 - p0)));
            }
            put(i, y[0], y[1]);
        }
        at += step;
        step += ds;
        l += dl;
        r += dr;
        if (v->out_step > 0 && (v->out -= v->out_step) <= 0) return false;
    }
    v->at = at;
    v->step = std::fabs(st1 - v->step_to) < 1e-6 ? v->step_to : st1;
    v->l = l1;
    v->r = r1;
    return true;
}

bool Voices::mix(float* lr, size_t frames) {
    bool any = false;
    for (Voice& v : v_) {
        if (!v.pcm) continue;
        any = true;
        if (!one(&v, lr, frames)) v.pcm = nullptr;
    }
    if (next_wait_ && !playing() && !has_old()) {   // (nothing holds the one before)
        bool held = false;
        for (const Voice& v : v_) held = held || v.pcm;
        if (!held) {
            old_ = std::move(bank_);
            old_backup_ = std::move(backup_);
            bank_ = std::move(next_);
            backup_ = std::move(next_backup_);
            next_wait_ = false;
            ready_ = next_ready_;
            const int n = n_wait_;
            n_wait_ = 0;
            for (int i = 0; i < n; i++) run(base::SoundCmd(wait_[size_t(i)]));
        }
    }
    return any;
}

int Voices::playing() const {
    int n = 0;
    for (const Voice& v : v_) n += v.pcm && v.out_step == 0;
    return n;
}

}  // namespace sound
