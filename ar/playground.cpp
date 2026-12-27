#include "ar/playground.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "ar/scene.hpp"

namespace ar {

namespace {
constexpr double kLoopDrawM = 5.0;    // the loop drawn over the gate: its radius
constexpr double kShowM = 3.0;        // the move shown in the box: no farther from its middle
constexpr int kShowHz = 30;
constexpr double kShowRestS = 0.9;    // between one showing and the next

Vec3 along(double heading) { return { std::cos(heading), std::sin(heading), 0 }; }
const Vec3 kUp{ 0, 0, -1 };
}  // namespace

void Playground::begin(double t) {
    DiveTower::begin(t);
    box_up_ = gate_up_ = in_box_ = over_ = false;
    in_box_t_ = box_t_ = gate_t_ = last_t_ = place_t_ = -1e9;
    asked_ = -1;
    asked_n_ = loop_dir_ = 0;
    score_ = tricks_ = loops_ = chain_ = last_points_ = 0;
    last_from_ = kNoStation;
}

void Playground::end(double t) {
    best_score_ = std::max(best_score_, score_);
    loop_dir_ = 0;
    in_box_ = false;
    DiveTower::end(t);
}

std::string Playground::best_text() const { return best_score_ ? std::to_string(best_score_) + " POINTS" : std::string(); }

int Playground::add(double t, Station from, int points) {
    if (t - last_t_ > kChainS) chain_ = 0;
    else if (from != last_from_) chain_ = std::min(chain_ + 1, kMostMult - 1);
    last_t_ = t;
    last_from_ = from;
    last_points_ = points * (1 + chain_);
    score_ += last_points_;
    return 1 + chain_;
}

// Somewhere with that much room to each side, clear of the take-off and of what is up already.
bool Playground::find(const Step& s, const Field& f, double room, Vec3* at) {
    Vec3 taken[3];
    int n = 0;
    if (up_) taken[n++] = ring_[0].c;
    if (box_up_) taken[n++] = box_;
    if (gate_up_) taken[n++] = gate_.c;
    double best = -1e9;
    auto take = [&](const Vec3& c, double q) {
        for (int i = 0; i < n; i++) if (std::hypot(c.x - taken[i].x, c.y - taken[i].y) < kApartM) return;
        if (q > best) { best = q; *at = c; }
    };
    if (f.bounded()) {
        Vec3 spot[60];
        const int m = f.play.spots(rng_, room + Area::kFenceM, f.home, kHomeM, spot, 60);
        for (int i = 0; i < m; i++) take(spot[i], worth(s, f, spot[i], 25, 70, Vec3{ 1e9, 1e9, 0 }));
        return best > -1e8;
    }
    // Round the first of them, so that it is all in one part of the sky; near home rather than far out.
    const Vec3 from = n ? taken[0] : s.b;
    for (int i = 0; i < 60; i++) {
        const Vec3 c = from + along(rng_.in(-kPi, kPi)) * rng_.in(kApartM + 2, 55);
        if (!f.inside(c, room) || f.out(c) < kHomeM) continue;
        double lo, hi;
        take(c, (f.flown.at(c, &lo, &hi) ? 2 : 0) - f.out(c) / 40 + rng_.unit());
    }
    return best > -1e8;
}

void Playground::place(const Step& s, const Field& f) {
    Vec3 at;
    // (room for its corners, which are farther from its middle than its sides)
    if (!box_up_ && find(s, f, kBoxM * 0.7072, &at)) {
        const double room = f.top() - f.rise(at) - f.low;
        if (room >= kBoxLeastM) {
            side_ = std::min(kBoxM, room);
            const double h = f.height(kBoxMidM, side_ / 2, at);
            box_ = { at.x, at.y, -h };
            foot_ = h - side_ / 2 - f.rise(at);
            // Seen from the take-off the move shown flies across, not at the pilot.
            box_yaw_ = std::atan2(at.y - f.home.y, at.x - f.home.x) + kPi / 2;
            box_up_ = true;
            asked_ = -1;
            ask();
        }
    }
    if (!gate_up_ && find(s, f, kGateRadiusM + 2, &at)) {
        const double lo = f.rise(at) + f.low + kGateRadiusM;
        const double h = std::min(f.height(kGateMidM, kGateRadiusM, at), f.top() - kLoopRoomM);
        if (h >= lo - 1e-9) {
            // It stands along the line from the take-off: neither way through it is at the pilot.
            const double out = std::atan2(at.y - f.home.y, at.x - f.home.x);
            normal_ = along(out + kPi / 2);
            gate_ = { { at.x, at.y, -h }, along(out), kUp, kGateRadiusM };
            gate_up_ = true;
            loop_dir_ = 0;
        }
    }
}

// Another move: an easy one at first, never the one before, none that cannot be flown here.
void Playground::ask() {
    const std::vector<motion::TrickMove>& all = motion::trick_moves();
    const int level = asked_n_ < 2 ? 0 : asked_n_ < 5 ? 1 : 2;
    int pick = -1, seen = 0;
    for (int pass = 0; pass < 2 && pick < 0; pass++)
        for (int i = 0; i < (int)all.size(); i++) {
            const motion::TrickKind k = all[i].kind;
            if (k == motion::TrickKind::kOrbit) continue;
            if (angle_ && k != motion::TrickKind::kYawSpin) continue;   // levelled, it does not turn over
            if (foot_ < kDeepM && (k == motion::TrickKind::kSplitS || k == motion::TrickKind::kPowerLoop || k == motion::TrickKind::kHalfMatty)) continue;
            if (pass == 0 && (i == asked_ || motion::trick_move_level(all[i]) > level)) continue;
            if (rng_.next() % ++seen == 0) pick = i;
        }
    asked_ = pick;
    asked_name_[0] = 0;
    show_.clear();
    if (pick < 0) return;
    motion::trick_move_name(all[pick], asked_name_, sizeof(asked_name_));
    show_ = motion::fly_move(all[pick], kShowHz);
    double far = 0.1;
    for (const motion::MovePose& p : show_) far = std::max(far, (double)std::max(std::fabs(p.p[0]), std::max(std::fabs(p.p[1]), std::fabs(p.p[2]))));
    show_scale_ = std::min(1.0, kShowM * side_ / kBoxM / far);
}

void Playground::trick(double t, const motion::Trick& tr) {
    if (!flying_ || !box_up_ || tr.kind == motion::TrickKind::kOrbit) return;
    if (t - in_box_t_ > std::max(0.0, tr.secs) + kBoxLateS) return;   // not in the box while it turned
    const bool right = asked_ >= 0 && motion::trick_move_index(tr.kind, tr.dir) == asked_;
    const int m = add(t, kBox, tr.points * (right ? 2 : 1));
    tricks_++;
    box_t_ = pass_t_ = t;
    char name[32];
    motion::trick_name(tr.kind, tr.turns, tr.dir, name, sizeof(name));
    if (m > 1) flash(t, right, "%s +%d  x%d", name, last_points_ / m, m);
    else flash(t, right, "%s +%d", name, last_points_);
    if (right) { asked_n_++; ask(); }
}

void Playground::fly_gate(const Step& s) {
    if (loop_dir_ && s.t - loop_t0_ > kLoopS) loop_dir_ = 0;
    const double da = dot(s.a - gate_.c, normal_), db = dot(s.b - gate_.c, normal_);
    if ((da < 0) == (db < 0) || da == db) return;
    const double u = da / (da - db), tc = s.t0 + (s.t - s.t0) * u;
    const Vec3 r = s.a + (s.b - s.a) * u - gate_.c;
    const int dir = db > da ? 1 : -1;
    const double reach = kGateRadiusM + kMarginM;
    if (norm(r) <= reach) {
        const double off = norm(r) / reach;
        if (loop_dir_ == dir && over_) {
            const double secs = tc - loop_t0_;
            // The quicker round, the more; all of it through the middle both times, half at the edge.
            const int points = (int)std::lround(std::max(60.0, 300 - 40 * secs) * (1 - 0.25 * (loop_off_ + off)));
            const int m = add(s.t, kGate, points);
            loops_++;
            gate_t_ = pass_t_ = tc;
            if (m > 1) flash(s.t, true, "LOOP +%d  x%d", points, m);
            else flash(s.t, true, "LOOP +%d", points);
        }
        loop_dir_ = dir;   // (and from here the next one)
        loop_t0_ = tc;
        loop_off_ = off;
        over_ = false;
    } else if (loop_dir_ == -dir && -r.z > kGateRadiusM - 0.5 && std::hypot(r.x, r.y) < kLoopSideM) {
        over_ = true;      // back over the top
    }
}

void Playground::fly(const Step& s, const Field& f) {
    const int before = dives();
    DiveTower::fly(s, f);
    if (dives() > before) {
        const int m = add(s.t, kTower, last());
        if (m > 1) flash(s.t, true, "DIVE %d  x%d", last(), m);
    }
    if (far_) return;
    if (f.angle_mode != angle_) {
        angle_ = f.angle_mode;
        if (box_up_) ask();
    }
    if ((!box_up_ || !gate_up_) && s.t >= place_t_) {
        place_t_ = s.t + kLookS;
        place(s, f);
    }
    if (box_up_) {
        const Vec3 d = s.b - box_;
        const double half = side_ / 2 + kBoxSlackM;
        in_box_ = std::fabs(d.x) <= half && std::fabs(d.y) <= half && std::fabs(d.z) <= half;
        if (in_box_) in_box_t_ = s.t;
    }
    if (gate_up_) fly_gate(s);
}

int Playground::targets(Vec3* out, int max) const {
    int n = 0;
    if (up_ && n < max) out[n++] = ring_[0].c;
    if (box_up_ && n < max) out[n++] = box_;
    if (gate_up_ && n < max) out[n++] = gate_.c;
    return n;
}

void Playground::draw(double t, const Pen& pen, const SceneState& st) const {
    if (gate_up_) {
        const bool on = loop_dir_ != 0;
        const float lit = (float)std::max(0.0, 1 - (t - gate_t_) / 0.6);
        const double d = norm(gate_.c - pen.eye());
        draw_hoop(pen, gate_, on ? st.pal.next : st.pal.after, on ? 1.0f : 0.7f, on ? 0.35f : d < 45 ? 0.15f : 0.0f, lit, on, t, st);
        // The loop: out of the gate, up and over and back down to it, the way the quad goes.
        if (d < 110) {
            const int way = on ? loop_dir_ : dot(pen.eye() - gate_.c, normal_) > 0 ? -1 : 1;
            constexpr int kN = 33;
            Vec3 p[kN];
            float k[kN];
            const Vec3 mid = gate_.c + kUp * kLoopDrawM, fwd = normal_ * (double)way;
            for (int i = 0; i < kN; i++) {
                const double a = 2 * kPi * (0.1 + 0.8 * i / (kN - 1));   // (not across the gate's own middle)
                p[i] = mid + (kUp * -std::cos(a) + fwd * std::sin(a)) * kLoopDrawM;
                double dash = std::fmod(i / 4.0 - t * 1.5, 1.0);
                if (dash < 0) dash += 1;
                k[i] = dash > 0.5 ? 1.0f : 0.3f;
            }
            const float a = (float)std::min(1.0, (110 - d) / 30) * (on ? 0.95f : 0.5f);
            if (st.day) pen.line(p, kN, false, 0.16, 2.6f, 12, st.pal.ground, 0.5f * a, Pen::kOver, k);
            pen.line(p, kN, false, 0.08, 1.6f, 7, on ? st.pal.next : st.pal.after, a, Pen::kAdd, k);
        }
    }
    if (box_up_) {
        const double h = side_ / 2;
        const float lit = (float)std::max(0.0, 1 - (t - box_t_) / 0.6);
        const Rgb c = in_box_ ? st.pal.next : st.pal.after;
        auto corner = [&](int i) { return box_ + Vec3{ i & 1 ? h : -h, i & 2 ? h : -h, i & 4 ? h : -h }; };
        // Its edges faint, its corners bright: three short strokes at each.
        for (int i = 0; i < 8; i++)
            for (int b = 1; b < 8; b <<= 1) {
                const Vec3 from = corner(i), to = corner(i ^ b);
                if (!(i & b)) {
                    Vec3 e[5];
                    for (int j = 0; j < 5; j++) e[j] = from + (to - from) * (j / 4.0);
                    pen.line(e, 5, false, 0.05, 1.2f, 5, c, 0.3f + 0.5f * lit, Pen::kAdd);
                }
                const Vec3 s[2] = { from, from + (to - from) * 0.16 };
                if (st.day) pen.line(s, 2, false, 0.2, 3.0f, 14, st.pal.ground, 0.55f, Pen::kOver);
                pen.line(s, 2, false, 0.1, 2.0f, 9, mix(c, st.pal.text, lit), 0.95f, Pen::kAdd);
            }
        // The move asked for, flown in its middle by a quad of light; not in the way once the real one is near.
        const double d = norm(box_ - pen.eye());
        const float a = (float)std::clamp((d - side_ * 0.6) / 6, 0.0, 1.0);
        if (!show_.empty() && a > 0) {
            const int n = (int)show_.size();
            const double period = (double)n / kShowHz + kShowRestS;
            double at = std::fmod(t, period);
            if (at < 0) at += period;
            const int now = std::min(n - 1, (int)(at * kShowHz));
            const Vec3 right = along(box_yaw_ + kPi / 2), ahead = along(box_yaw_);
            auto world = [&](const float* v, double scale) { return (right * (double)v[0] + kUp * (double)v[1] + ahead * (double)v[2]) * scale; };
            const motion::MovePose& m = show_[now];
            const Vec3 at_w = box_ + world(m.p, show_scale_);
            const float bx[3] = { m.R[0], m.R[3], m.R[6] }, bz[3] = { m.R[2], m.R[5], m.R[8] };
            const double arm = side_ * 0.1;
            const Vec3 x = world(bx, 1), z = world(bz, 1);
            const Rgb core = mix(st.pal.next, st.pal.text, 0.4f);
            for (int pass = st.day ? 0 : 1; pass < 2; pass++) {
                auto line = [&](const Vec3* p, int np, bool closed, double w) {
                    if (pass == 0) pen.line(p, np, closed, w * 2, 2.6f, 12, st.pal.ground, 0.55f * a, Pen::kOver);
                    else pen.line(p, np, closed, w, 1.6f, 7, core, a, Pen::kAdd);
                };
                for (int s = -1; s <= 1; s += 2) {
                    const Vec3 tip[2] = { at_w + (z + x * (double)s) * arm, at_w - (z + x * (double)s) * arm };
                    line(tip, 2, false, 0.07);
                    for (const Vec3& hub : tip) {
                        Vec3 rotor[8];
                        for (int i = 0; i < 8; i++) rotor[i] = hub + (z * std::cos(i * kPi / 4) + x * std::sin(i * kPi / 4)) * (arm * 0.55);
                        line(rotor, 8, true, 0.05);
                    }
                }
                const Vec3 nose[2] = { at_w, at_w + z * (arm * 1.1) };   // which end is the front
                line(nose, 2, false, 0.09);
            }
            // Where it has just been.
            constexpr int kTrail = 14;
            Vec3 trail[kTrail];
            float k[kTrail];
            int nt = 0;
            for (; nt < kTrail && now - nt >= 0; nt++) {
                trail[nt] = box_ + world(show_[now - nt].p, show_scale_);
                k[nt] = 0.7f * (1 - (float)nt / kTrail);
            }
            pen.line(trail, nt, false, 0.06, 1.4f, 6, st.pal.next, a, Pen::kAdd, k);
        }
    }
    DiveTower::draw(t, pen, st);   // (and the streaks of whatever was scored last)
}

void Playground::labels(double, const Pen& pen, const SceneState& st, Scene* out) const {
    auto put = [&](const Vec3& over, const char* text, const Rgb& c, double gone_m) {
        double u, v, d;
        if (out->labels >= Scene::kLabels || !text[0] || !pen.point(over, &u, &v, &d) || !pen.lens().inside(u, v) || d < gone_m) return;
        Label& l = out->label[out->labels++];
        l.x = (float)u;
        l.y = (float)(v - 22 * pen.scale());
        l.alpha = (float)std::clamp((d - gone_m) / 6, 0.0, 1.0) * (float)std::clamp((160 - d) / 40, 0.0, 1.0);
        l.colour = c;
        std::snprintf(l.text, sizeof(l.text), "%s", text);
    };
    if (box_up_) put(box_ + kUp * (side_ / 2 + 1.5), asked_name_, in_box_ ? st.pal.next : st.pal.text, side_);
    if (gate_up_) put(gate_.c + kUp * (kGateRadiusM + 0.8), "LOOP", loop_dir_ ? st.pal.next : st.pal.text, 14);
    if (up_) put(ring_[0].c + kUp * 2.0, "DIVE", st.pal.text, 14);
}

void Playground::say(double t, GameText* o) const {
    if (!flying_) {
        if (summing(t)) {
            std::snprintf(o->title, sizeof(o->title), "PLAYGROUND %d", score_);
            std::snprintf(o->sub, sizeof(o->sub), "%d %s  %d %s  %d %s   BEST %d", dives(), dives() == 1 ? "DIVE" : "DIVES", tricks_,
                          tricks_ == 1 ? "TRICK" : "TRICKS", loops_, loops_ == 1 ? "LOOP" : "LOOPS", std::max(best_score_, score_));
        } else {
            std::snprintf(o->title, sizeof(o->title), "FREESTYLE PLAYGROUND");
            std::snprintf(o->sub, sizeof(o->sub), "TAKE OFF: A DIVE TOWER, A TRICK BOX AND A LOOP GATE COME UP");
        }
        return;
    }
    // The dive has the most to say, and to warn of; and with nothing up, why.
    if (next_ || pulling_ || t - pull_t_ < 0.5 || far_ || (!up_ && !box_up_ && !gate_up_)) {
        DiveTower::say(t, o);
        return;
    }
    if (loop_dir_) {
        std::snprintf(o->title, sizeof(o->title), over_ ? "BACK THROUGH IT" : "OVER THE TOP");
        std::snprintf(o->sub, sizeof(o->sub), "LOOP THE GATE: THE QUICKER, THE MORE");
        o->bar = (float)std::clamp(1 - (t - loop_t0_) / kLoopS, 0.0, 1.0);
        return;
    }
    if (in_box_ && asked_ >= 0) {
        std::snprintf(o->title, sizeof(o->title), "%s", asked_name_);
        std::snprintf(o->sub, sizeof(o->sub), "IN THE BOX: TWICE THE POINTS FOR IT, ANY TRICK SCORES");
        return;
    }
    std::snprintf(o->title, sizeof(o->title), "PLAYGROUND %d", score_);
    int n = 0;
    if (t - last_t_ < kChainS && chain_ + 1 < kMostMult) n = std::snprintf(o->sub, sizeof(o->sub), "ANOTHER STATION NOW: x%d   ", chain_ + 2);
    else if (t - last_t_ < kChainS) n = std::snprintf(o->sub, sizeof(o->sub), "x%d   ", kMostMult);
    if (box_up_ && asked_ >= 0) n += std::snprintf(o->sub + n, sizeof(o->sub) - n, "BOX: %s", asked_name_);
    else n += std::snprintf(o->sub + n, sizeof(o->sub) - n, "ANY ORDER");
    if (best_score_ && n < (int)sizeof(o->sub)) std::snprintf(o->sub + n, sizeof(o->sub) - n, "   BEST %d", best_score_);
}

}  // namespace ar
