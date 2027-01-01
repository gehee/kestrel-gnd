#include "ar/lockdown.hpp"

#include <cstdio>

#include "ar/scene.hpp"

namespace ar {

namespace {
double wrap(double a) { return std::remainder(a, 2 * kPi); }
double flat(const Vec3& a, const Vec3& b) { return std::hypot(b.x - a.x, b.y - a.y); }
double way(const Vec3& a, const Vec3& b) { return std::atan2(b.y - a.y, b.x - a.x); }
}  // namespace

void Lockdown::begin(double t) { run(t); }

void Lockdown::run(double t) {
    state_ = kPause;
    n_ = wrecks_ = coming_ = left_ = wave_ = 0;
    score_ = downed_ = chain_ = hurt_ = 0;
    health_ = kHealth;
    shots_ = kShots;
    before_ = best_;
    told_ = false;
    next_t_ = t + kPauseS;
    aim_t_ = t;
    level_ok_ = false;
    aimed_ = -1;
    on_t_ = reload_t_ = -1;
    shot_t_ = hurt_t_ = over_t_ = pass_t_ = -1e9;
    off_t_ = t;
}

void Lockdown::end(double) { n_ = wrecks_ = coming_ = 0; aimed_ = -1; }

// Somewhere for a machine: so far from the quad, where it looks or else to any side, clear of the
// others; as high as brings it towards the middle of the picture, of a quad that stands level.
bool Lockdown::place(const Step& s, const Field& f, bool heavy, const Vec3* but, Vec3* at) {
    const double k = scale(), near_m = heavy ? kHeavyM : kNearM, ahead = std::atan2(s.pose.forward().y, s.pose.forward().x);
    auto free = [&](const Vec3& c) {
        const double d = flat(s.b, c);
        if (d < near_m * k * 0.75) return false;
        if (but && std::fabs(wrap(way(s.b, c) - way(s.b, *but))) < kApartDeg * kDeg) return false;
        for (int i = 0; i < n_; i++) {
            if (but == &m_[i].c) continue;
            if (flat(m_[i].c, c) < kApartM * k || std::fabs(wrap(way(s.b, c) - way(s.b, m_[i].c))) < kApartDeg * kDeg) return false;
        }
        return true;
    };
    auto lift = [&](Vec3* c) {
        const double over = std::tan(level_) * flat(s.b, *c) + rng_.in(-0.15, 0.25) * k;
        c->z = indoor_ ? level_z_ - over : -f.height(s.height + over, 0.5 * k, *c);
    };
    if (!indoor_ && f.bounded()) {
        Vec3 spot[60];
        const int n = f.play.spots(rng_, 0.5 * k + Area::kFenceM, f.home, kHomeM, spot, 60);
        double best = -1e9;
        for (int i = 0; i < n; i++) {
            if (!free(spot[i])) continue;
            const double d = flat(s.b, spot[i]), q = rng_.unit() - std::fabs(wrap(way(s.b, spot[i]) - ahead)) - std::max(0.0, d - kFarM * k) / 10;
            if (d > kLostM * k || q < best) continue;
            best = q;
            *at = spot[i];
        }
        no_room_ = n < 2;
        if (best < -1e8) return false;
        lift(at);
        return true;
    }
    // Ahead of where it looks at first; from the third wave on to the sides too, and where there is no room there, all round.
    for (int round = wave_ > 2 && rng_.unit() < 0.3 ? 1 : 0; round < 3; round++)
        for (int i = 0; i < 40; i++) {
            const double off = rng_.in(-1, 1) * (round == 0 ? 65 * kDeg : round == 1 ? 110 * kDeg : kPi), d = rng_.in(round == 2 ? near_m * 0.75 : near_m, kFarM) * k;
            Vec3 c = s.b + Vec3{ std::cos(ahead + off) * d, std::sin(ahead + off) * d, 0 };
            if (!free(c) || (indoor_ ? !f.room.inside(f.home, c, std::min(kWallM, f.room.size / 4)) : !f.inside(c, 0.5 * k) || f.out(c) < kHomeM)) continue;
            lift(&c);
            *at = c;
            return true;
        }
    return false;
}

bool Lockdown::raise(const Step& s, const Field& f) {
    // The heavy ones among a wave's last; every fifth wave has an overseer, by itself at the end.
    const int heavy = wave_ / 2;
    const Kind kind = left_ == 1 && wave_ % 5 == 0 ? kOverseer : left_ <= heavy + (wave_ % 5 == 0) ? kWarden : kScout;
    Vec3 at;
    if (!place(s, f, kind != kScout, nullptr, &at)) return false;
    Machine& m = m_[n_];
    m = Machine();
    m.kind = kind;
    m.c = at;
    m.up = level_z_ - at.z;
    m.hp = most_hp(m.kind);
    m.born = s.t;
    m.next = rest(s.t + kComeS);
    m.side = rng_.unit() < 0.5 ? -1.f : 1.f;
    n_++;
    left_--;
    return true;
}

void Lockdown::take(double t) {
    for (int i = 0; i < coming_; i++) {
        if (t < shot_[i].t + kFlyS) continue;
        health_ = std::max(0, health_ - shot_[i].harm);
        shot_[i--] = shot_[--coming_];
        hurt_t_ = t;
        hurt_++;
        chain_ = 0;
        cue(health_ ? Cue::kHurt : Cue::kOver);
        if (health_) continue;
        state_ = kOver;
        over_t_ = t;
        aimed_ = -1;
        coming_ = 0;
        for (int j = 0; j < n_; j++) m_[j].aims = -1;
        flash(t, false, "OVERRUN");
        return;
    }
}

bool Lockdown::can_be_hit(const Machine& m, const Step& s) {
    if (s.t < m.born + kComeS || m.away >= 0 || flat(s.b, m.c) < 0.1) return false;
    const Vec3 to = m.c - s.b;
    return dot(to, s.pose.forward()) >= std::cos(kSteepDeg * kDeg) * norm(to);
}

double Lockdown::Swing::heading(const Machine* m, int n, const Step& s, bool by_itself) {
    const double at = nose + turn, most = kSwingDeg * kDeg * std::clamp(s.t - s.t0, 0.0, 0.1);
    const Vec3 fw = s.pose.forward();
    if (std::hypot(fw.x, fw.y) > 0.2) nose = std::atan2(fw.y, fw.x);
    // The one that takes aim, or else the nearest to where the gun points already: so it stays on one until that is down.
    double best = 1e9, to = 0;
    for (int i = 0; by_itself && i < n; i++) {
        if (!can_be_hit(m[i], s)) continue;
        const double a = wrap(way(s.b, m[i].c) - at), cost = std::fabs(a) + (m[i].aims >= 0 ? 0 : 10);
        if (cost < best) { best = cost; to = a; }
    }
    // Turned over the ground, not against the quad: one that turns away does not take the gun off its machine.
    if (best < 1e9) turn = wrap(at + std::clamp(to, -most, most) - nose);
    else if (std::fabs(turn) <= most) turn = 0;
    else turn -= std::copysign(most, turn);
    return turn == 0 ? nose : wrap(nose + turn);
}

// What is in the sight, and at it.
void Lockdown::shoot(const Step& s) {
    if (reload_t_ > 0 && s.t >= reload_t_) { reload_t_ = -1; shots_ = kShots; }
    heading_ = swing_.heading(m_, n_, s, auto_aim_);
    int on = -1;
    double off = 1e9;
    for (int i = 0; i < n_; i++) {
        const Machine& m = m_[i];
        const double d = flat(s.b, m.c), a = std::fabs(wrap(way(s.b, m.c) - heading_));
        if (!can_be_hit(m, s) || a > std::atan(radius(m.kind) * scale() / d) + kOnDeg * kDeg || a >= off) continue;
        off = a;
        on = i;
    }
    if (on >= 0) {
        if (aimed_ != on) on_t_ = s.t;
        off_t_ = s.t;
    } else if (reload_t_ < 0 && shots_ < kShots && s.t - off_t_ > kIdleS) reload_t_ = s.t + kReloadS;
    aimed_ = on;
    // The sight up or down to it, or back to where the picture's middle is when the quad stands level.
    const double want = on >= 0 ? std::atan2(-(m_[on].c.z - s.b.z), flat(s.b, m_[on].c)) : level_;
    rise_ += (want - rise_) * (1 - std::exp(-(s.t - s.t0) / 0.06));
    if (reload_t_ > 0 || s.t - shot_t_ < kEveryS || (by_button_ ? !firing() : on < 0 || s.t - on_t_ < kLockS)) return;
    cue(Cue::kShot);
    missed_ = on < 0;
    if (missed_) {   // (at nothing: it goes off to where the sight is)
        shot_t_ = off_t_ = s.t;
        core_ = false;
        hit_at_ = s.b + Vec3{ std::cos(heading_) * std::cos(rise_), std::sin(heading_) * std::cos(rise_), -std::sin(rise_) } * (kLostM * scale());
        if (--shots_ == 0) reload_t_ = s.t + kReloadS;
        return;
    }
    cue(Cue::kHit);
    Machine& m = m_[on];
    core_ = !auto_aim_ && off < kCoreDeg * kDeg;
    m.hp -= core_ ? 2 : 1;
    m.hit = shot_t_ = s.t;
    hit_at_ = m.c;
    if (m.aims >= 0) { m.aims = -1; m.next = rest(s.t); }   // (put off its aim)
    if (--shots_ == 0) reload_t_ = s.t + kReloadS;
    if (m.hp > 0) return;
    pass_t_ = s.t;
    const int got = points(m.kind) * times();
    score_ += got;
    best_ = std::max(best_, score_);
    downed_++;
    chain_++;
    const bool best = before_ > 0 && score_ > before_ && !told_;
    told_ = told_ || best;
    cue(best ? Cue::kBest : Cue::kDown);
    if (m.kind != kScout || times() > 1) flash(s.t, true, "+%d", got);
    if (wrecks_ == kMostUp) { for (int i = 1; i < wrecks_; i++) wreck_[i - 1] = wreck_[i]; wrecks_--; }
    wreck_[wrecks_++] = { m, s.t };
    m_[on] = m_[--n_];
    aimed_ = -1;
}

// Without a barometer the height is off by half a metre in ten seconds and more, and machines held to it would sink
// through the floor or leave the picture. So they keep to the quad's own; slowly: a small quad goes up and down by half a
// metre every few seconds, and they must not.
void Lockdown::keep_level(const Step& s) {
    if (!indoor_) return;
    if (!level_ok_) level_z_ = s.b.z;
    level_ok_ = true;
    level_z_ += (s.b.z - level_z_) * (1 - std::exp(-std::max(0.0, s.t - s.t0) / (n_ ? kLevelS : kFindS)));
    for (int i = 0; i < n_; i++) m_[i].c.z = level_z_ - m_[i].up;
}

void Lockdown::fly(const Step& s, const Field& f) {
    far_ = f.far(s.b);
    // Most of the way up from level to where the camera looks: a quad that stands in the air sees it there.
    const Vec3 body = rotate(motion::qconj(f.body_from_cam), { 1, 0, 0 });
    level_ = 0.6 * std::clamp(std::atan2(body.y, body.z), 0.0, 30 * kDeg);
    while (wrecks_ && s.t - wreck_[0].t > kGoneS) { for (int i = 1; i < wrecks_; i++) wreck_[i - 1] = wreck_[i]; wrecks_--; }

    keep_level(s);
    if (state_ == kOver) {
        heading_ = swing_.heading(m_, 0, s, auto_aim_);
        if (s.t - over_t_ > kAgainS) run(s.t);
        return;
    }
    take(s.t);
    if (state_ == kOver) { heading_ = swing_.heading(m_, 0, s, auto_aim_); return; }
    if (state_ == kPause && s.t >= next_t_ && !far_) {
        state_ = kWave;
        left_ = count_of(++wave_);
        cue(Cue::kWave);
        flash(s.t, true, wave_ % 5 ? "WAVE %d" : "WAVE %d: OVERSEER", wave_);
    }
    if (state_ == kWave && left_ && n_ < at_once(wave_) && s.t >= next_t_ && !far_) next_t_ = s.t + (raise(s, f) ? 0.8 : no_room_ ? kLookS : 0.5);

    int aiming = 0;
    for (int i = 0; i < n_; i++) aiming += m_[i].aims >= 0;
    for (int i = 0; i < n_; i++) {
        Machine& m = m_[i];
        const double d = flat(s.b, m.c), k = scale();
        if (d >= kTooNearM * k && d <= kLostM * k) m.away = -1;
        else if (m.away < 0) { m.away = s.t; if (m.aims >= 0) aiming--; m.aims = -1; }
        else if (s.t - m.away > 0.5) {     // gone, and up elsewhere as it was
            Vec3 at;
            const Vec3 was = m.c;
            if (far_ || !place(s, f, m.kind != kScout, &m.c, &at) || norm(at - was) < 1e-6) continue;
            m.c = at;
            m.up = level_z_ - at.z;
            m.born = s.t;
            m.away = -1;
            m.next = rest(s.t + kComeS);
        }
        if (m.away >= 0) continue;
        if (m.aims >= 0 && s.t - m.aims >= aim_s()) {
            if (coming_ < kMostUp) shot_[coming_++] = { m.c, s.t, harm(m.kind) };
            m.aims = -1;
            m.next = rest(s.t);
            aiming--;
        } else if (m.aims < 0 && s.t >= m.next && s.t >= aim_t_ && aiming < (wave_ < 6 ? 1 : 2)) {
            m.aims = s.t;
            cue(Cue::kAimed);
            aim_t_ = s.t + std::max(1.2, 2.6 - 0.15 * wave_);
            aiming++;
        }
    }
    shoot(s);
    if (state_ == kWave && !left_ && !n_) {
        state_ = kPause;
        health_ = std::min(kHealth, health_ + kMend);
        next_t_ = s.t + kPauseS;
    }
}

int Lockdown::targets(Vec3* out, int max) const {
    int m = 0;
    for (int i = 0; i < n_ && m < max; i++) {   // the one that takes aim first
        out[m++] = m_[i].c;
        if (m_[i].aims >= 0) std::swap(out[0], out[m - 1]);
    }
    return m;
}

std::string Lockdown::best_text() const { return best_ ? std::to_string(best_) + " POINTS" : std::string(); }

void Lockdown::say(double t, GameText* o) const {
    if (!flying_) {
        std::snprintf(o->title, sizeof(o->title), summing(t) ? "SCORE %d" : "LOCKDOWN", score_);
        if (summing(t)) std::snprintf(o->sub, sizeof(o->sub), "WAVE %d   %d DOWNED   BEST %d", wave_, downed_, best_);
        else if (by_button_ && no_button_) {
            std::snprintf(o->sub, sizeof(o->sub), "NO USER1 IN BETAFLIGHT'S MODES: SET FIRE TO AUTO");
            o->warn = true;
        } else std::snprintf(o->sub, sizeof(o->sub), auto_aim_ ? by_button_ ? "TAKE OFF, KEEP THEM IN THE PICTURE, AND HOLD USER1 TO FIRE" : "TAKE OFF AND KEEP THEM IN THE PICTURE: IT AIMS AND FIRES BY ITSELF"
                                                                  : by_button_ ? "TAKE OFF, TURN TO FACE THEM, AND HOLD USER1 TO FIRE" : "TAKE OFF, THEN TURN TO FACE THEM: IT FIRES BY ITSELF");
        return;
    }
    std::snprintf(o->title, sizeof(o->title), "%d", score_);
    if (state_ == kOver) std::snprintf(o->sub, sizeof(o->sub), "OVERRUN IN WAVE %d   BEST %d   STARTS AGAIN BY ITSELF", wave_, best_);
    else if (!n_ && say_place(far_, o)) return;
    else if (state_ == kPause) std::snprintf(o->sub, sizeof(o->sub), wave_ ? "WAVE %d CLEARED" : auto_aim_ ? by_button_ ? "KEEP THEM IN THE PICTURE, AND HOLD USER1 TO FIRE" : "KEEP THEM IN THE PICTURE"
                                                                              : by_button_ ? "TURN TO FACE THEM, AND HOLD USER1 TO FIRE" : "STAND IN THE AIR AND TURN TO FACE THEM", wave_);
    else if (times() > 1) std::snprintf(o->sub, sizeof(o->sub), "WAVE %d   %d LEFT   X%d", wave_, left(), times());
    else std::snprintf(o->sub, sizeof(o->sub), "WAVE %d   %d LEFT", wave_, left());
}

}  // namespace ar
