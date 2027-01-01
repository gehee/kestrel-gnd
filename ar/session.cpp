#include <algorithm>
#include "ar/session.hpp"
#include "ar/air_race.hpp"
#include "ar/canyon.hpp"

#include <cctype>
#include <cmath>
#include <utility>
#include <string>
#include <cstdlib>
#include <cstring>
#include <ctime>

namespace ar {

namespace {
constexpr double kAheadS = 1.0;    // an answer stamped this far past the newest picture: stamped wrong
constexpr double kFlashS = 3.0;
constexpr double kMarkerFarM = 12.0;   // a marker is placed from this near,
constexpr double kMarkerGoneS = 0.4;   // once not seen for this long
constexpr double kNoticeS = 2.0;   // a command's reply, in the picture
// How much less than usual a fix is worth. The receiver's own figure (PDOP) up to 3.5 made no
// difference worth weighing on six flights; past that, or on few satellites from a flight
// controller that does not pass it on, less.
double gps_noise(int sats, double pdop) {
    if (pdop > 0) return pdop / 3.5;   // (under 1: as 1, PoseFilter::set_gps_noise)
    return 1.0 + 0.25 * std::max(0, 8 - sats);
}
void record_area(FILE* f, double t, const Area& a) {
    std::fprintf(f, "KA %.4f", t);
    for (int i = 0; i < a.n; i++) std::fprintf(f, " %.2f %.2f %.1f", a.c[i].x, a.c[i].y, -a.c[i].z);
    std::fprintf(f, "\n");
}
}  // namespace

void Session::configure(const SessionConfig& c) {
    cfg_ = c;
    pf_.configure(c.pose);
    library_ = Library(c.library_dir);
    learned_mode_ = c.learn;
    known_ = Learned();
    known_.tilt_deg = c.pose.tilt_deg;
    known_.gps_period_s = c.pose.gps_period_s;
    if (c.learn) cal_.start(known_);
}

void Session::set_learned(double t, const Learned& l) {
    if (std::fabs(l.acc_1g - known_.acc_1g) > 0.05 * known_.acc_1g) forget_vio();   // (its samples were not in m/s2)
    known_ = l;
    learned_mode_ = true;
    quad_changed_ = true;
    if (l.mount) {
        cfg_.pose.tilt_deg = l.tilt_deg;
        cfg_.pose.yaw_deg = l.yaw_deg;
        cfg_.pose.roll_deg = l.roll_deg;
    }
    if (l.gps) cfg_.pose.gps_period_s = l.gps_period_s;
    pf_.configure(cfg_.pose);
    start_over();
    if (pic_w_) set_picture(pic_w_, pic_h_, pic_share_);
    if (rec_ && !playing_) std::fprintf(rec_, "L %.4f %s\n", t, l.text().c_str());
}

// What of the pose starts over: what was found of how far off it is, too.
void Session::start_over(bool turn, bool height, bool place) {
    if (place) epoch_.all++;
    else {
        epoch_.turn += turn;
        epoch_.height += height;
    }
    for (Correction* c : { &fix_, &shown_ }) {
        if (place) *c = Correction();
        if (turn) c->r = Vec3{};
        if (height) c->p.z = 0;
    }
    seeing_.clear();
}

void Session::correct(const Correction& c, const Epoch& e) {
    if (!(e == epoch_) || !finite(c.p) || !finite(c.r) || !std::isfinite(c.t)) return;
    fix_ = c;
    if (rec_ && !playing_)
        std::fprintf(rec_, "X %.4f %.3f %.3f %.3f %.4f %.4f %.4f %d\n", c.t, c.p.x, c.p.y, c.p.z, c.r.x / kDeg, c.r.y / kDeg, c.r.z / kDeg, c.ok ? 1 : 0);
}

// Small steps are taken as they come: they are what holds the gates still. A marker coming
// into view may say a metre: that is glided over, not jumped.
void Session::show_correction(double t) {
    const double dt = shown_t_ < 0 || t < shown_t_ || t - shown_t_ > 0.5 ? 0.5 : t - shown_t_;
    shown_t_ = t;
    const Correction want = fix_.ok ? fix_ : Correction();
    const Vec3 dp = want.p - shown_.p, dr = want.r - shown_.r;
    const bool far = norm(dp) > 0.3 || norm(dr) > 1.5 * kDeg;
    const double k = 1 - std::exp(-dt / (far ? 0.3 : 0.05));
    shown_.p = shown_.p + dp * k;
    shown_.r = shown_.r + dr * k;
    shown_.ok = true;
}

void Session::forget_vio() {
    imu_.clear();
    feed_ = VioFeed();
    feed_.fresh = true;
    vio_ = VioState();
    fix_t_ = -1e18;
    vio_flight_ = -1;
    glide_p_ = glide_r_ = Vec3();
    glide_t_ = -1e18;
    off_.clear();
    turning_until_ = -1e18;
    kept_t_ = -1e18;
}

// A heading taken off the ground wrong (a compass out of line) is put right once the quad moves,
// and all that is drawn turns with it: said, so that it is not flown by meanwhile. Its turn alone
// says so, whatever Betaflight's heading does: that one is often the wrong one, for longer.
void Session::see_turning(double t) {
    if (!together() || armed_ != 1 || !vio_.ok || !vio_.placed || !vio_.north) { off_.clear(); return; }
    if (!off_.empty() && t == off_.back().t) return;   // (the same answer again)
    Quat d;
    if (!off_.empty() && (t < off_.back().t || !pf_.turned(off_.back().t, t, &d))) off_.clear();
    off_g_ = off_.empty() ? Quat{ 1, 0, 0, 0 } : motion::qnorm(motion::qmul(off_g_, d));
    const Quat q = motion::qnorm(motion::qmul(motion::qmul(vio_.q, vio_.cam), motion::qconj(off_g_)));
    off_.push_back({ t, q });
    size_t old = 0;
    while (old + 1 < off_.size() && off_[old].t < t - kTurnS) old++;
    off_.erase(off_.begin(), off_.begin() + old);
    const Quat e = motion::qmul(q, motion::qconj(off_.front().q));
    if (std::fabs(angle_diff(2 * std::atan2(e.z, e.w) / kDeg, 0)) > kTurnDeg) turning_until_ = t + kTurnHoldS;
}

void Session::set_by_picture(double t, bool on) {
    if (on == by_picture_) return;
    by_picture_ = on;
    forget_vio();
    start_over();
    // Another place to count from: nothing put up, or taken from its file, is where it was.
    home_.clear();
    mini_.clear();
    lines_.end();   // (those are in the GPS's metres: drawn again when it is back)
    maker_.cancel();
    area_ = Area();
    area_kept_ = AreaFiles::Kept();
    area_asked_ = area_here_ = area_changed_ = false;
    area_until_ = -1;
    signal_t_ = -1;
    race_.restart();
    if (field_) {
        *field_ = Field();
        games_.game()->moved(t, *field_);
        games_.game()->other_clock();
    }
    set_extras(x_);
    was_learning_ = learning();
    if (rec_ && !playing_) std::fprintf(rec_, "O %.4f %d\n", t, on ? 1 : together_ ? 2 : 0);
}

void Session::set_together(double t, bool on) {
    if (on == together_) return;
    together_ = on;
    pf_.keep_told(on);
    if (by_picture_) return;   // (it goes on as it is)
    forget_vio();
    if (rec_ && !playing_) std::fprintf(rec_, "O %.4f %d\n", t, on ? 2 : 0);
}

void Session::take_feed(double t, VioFeed* f) {
    if (together()) {
        for (const PoseFilter::Told& x : pf_.take_told()) feed_.told.push_back({ x.t, x.height, x.p, x.v, x.noise });
        const Pose p = pf_.at(t);
        feed_.have_pose = p.pos && p.att;
        feed_.north = p.north;
        feed_.q = p.q;
        Quat g;
        if (p.att && t >= kept_t_ && t - kept_t_ < (stand_in_ ? kKeptFcS : kKeptS) && pf_.gyro_world(t, &g)) {
            const Quat down = motion::qconj(known_.body_from_cam());
            const double z[3] = { 0, 0, angle_diff(heading_of(motion::qmul(motion::qmul(kept_, g), down)), heading_of(motion::qmul(p.q, down))) * kDeg };
            feed_.q = motion::qnorm(motion::qmul(motion::qexp(z), p.q));
            feed_.north = feed_.sure = true;
        }
        feed_.p = p.p;
        feed_.v = p.v;
    }
    feed_.armed = armed_ == 1;
    feed_.indoors = field_ && field_->room.on;
    feed_.mount = known_.body_from_cam();
    feed_.mount_known = known_.mount;
    std::swap(*f, feed_);
    feed_ = VioFeed();
}

Pose Session::vio_pose(double t) const {
    Pose p;
    const VioState s = vio_carry(vio_, imu_, t + vio_.late);
    if (!s.ok || s.t < t + vio_.late - 1e-6) return p;
    p.q = motion::qnorm(motion::qmul(s.q, s.cam));
    // Its turn since the flight controller's newest sample, by the camera's own gyro where that is
    // the one given: a thousand samples a second on the pictures' clock, reaching past the picture
    // shown (ahead()). The flight controller's 50 a second end before that picture, and the newest
    // was held from there to the time drawn for. (Up to that sample it is theirs that turn it, as
    // in the tracker: the two gyros do not sit quite alike, and over all the time since the
    // tracker's picture the camera's had it 8 px off in a turn of 90 deg/s.)
    Quat d;
    Quat on;
    double from = t;
    const bool more = ahead_turn(t, &on, &from);
    double had = imu_.empty() ? -1e18 : imu_.back().t - vio_.late;   // on the pictures' clock
    // Often it is past the picture shown (they come sooner than it is put up: at 60 Hz, more often
    // than not): then from that picture on. Back from the sample to the picture the camera's turn is
    // not known here, only the rate between two pictures held.
    if (more) had = std::min(had, from);
    if (cfg_.cam_turn && !stand_in_ && had < t && had > vio_.t - vio_.late && pf_.turned(had, from, &d)) {
        const VioState c = vio_carry(vio_, imu_, had + vio_.late);
        if (more) d = motion::qmul(d, on);
        if (c.ok) p.q = motion::qnorm(motion::qmul(motion::qmul(c.q, c.cam), d));
    }
    p.p = s.p;
    p.v = s.v;
    p.att = p.north = true;
    p.pos = s.sd_v < kUnsureMs;
    const double k = std::exp(-std::max(0.0, t - glide_t_) / 0.15);
    const double r[3] = { glide_r_.x * k, glide_r_.y * k, glide_r_.z * k };
    p.p = p.p + glide_p_ * k;
    p.q = motion::qnorm(motion::qmul(motion::qexp(r), p.q));
    return p;
}

void Session::vio(const VioState& s, int flight) {
    if ((!by_picture_ && !together_) || !std::isfinite(s.t + s.late + s.sd_v + s.sd_p) || !sane(s.q) || !sane(s.cam) || !finite(s.p) || !finite(s.v) || !finite(s.bg) || !finite(s.ba)) return;
    if (rec_ && !playing_)
    {
        std::fprintf(rec_, "OS %.4f %d %d %.6f %.6f %.6f %.6f %.3f %.3f %.3f %.3f %.3f %.3f %.5f %.5f %.5f %.4f %.4f %.4f %.6f %.6f %.6f %.6f %.4f %.3f %.3f %d",
                     s.t, flight, !s.ok ? 0 : !s.placed ? 1 : s.north ? 2 : 3, s.q.w, s.q.x, s.q.y, s.q.z, s.p.x, s.p.y, s.p.z, s.v.x, s.v.y, s.v.z, s.bg.x, s.bg.y, s.bg.z,
                     s.ba.x, s.ba.y, s.ba.z, s.cam.w, s.cam.x, s.cam.y, s.cam.z, s.late, s.sd_v, s.sd_p, s.points);
        if (s.ground.ok) std::fprintf(rec_, " %.3f %.5f %.5f %.2f %.2f", s.ground.z, s.ground.a, s.ground.b, s.ground.x, s.ground.y);
        std::fprintf(rec_, "\n");
    }
    // What is drawn goes on from where it was, and over to the new answer.
    const double now = last_t_;
    const Pose was = pose(now);
    const bool same = flight == vio_flight_ || together();
    vio_ = s;
    if (!std::isfinite(s.ground.z + s.ground.a + s.ground.b + s.ground.x + s.ground.y)) vio_.ground = GroundPlane();
    vio_flight_ = flight;
    see_turning(s.t - s.late);
    Quat g;
    if (together() && armed_ == 1 && s.ok && s.placed && s.north && s.sure && pf_.gyro_world(s.t - s.late, &g)) {
        kept_ = motion::qnorm(motion::qmul(motion::qmul(s.q, s.cam), motion::qconj(g)));
        kept_t_ = s.t - s.late;
    }
    glide_p_ = glide_r_ = Vec3();
    glide_t_ = now;
    const Pose is = pose(now);
    if (together() && !by_vio(now)) return;
    if (!same || !was.pos || !is.pos || !was.north) return;   // (north just found: nothing was drawn to go on from)
    double r[3];
    motion::qlog(motion::qmul(was.q, motion::qconj(is.q)), r);
    glide_p_ = was.p - is.p;
    glide_r_ = { r[0], r[1], r[2] };
}

Pose Session::pose(double t) const {
    if (by_picture_) return vio_pose(t);
    if (by_vio(t)) {
        const Pose p = vio_pose(t);
        if (p.pos) return p;
    }
    Pose p = pf_.at(t);
    if (no_north(t)) p.north = false;   // (what the flight controller has it at is the same guess)
    // The tracker out for a moment: not on by a heading that is not the one it had.
    if (together() && p.att && p.north && t >= kept_t_ && t - kept_t_ < kUnkeptS) {
        Quat g;
        const Quat down = motion::qconj(known_.body_from_cam());
        if (pf_.gyro_world(t, &g) && std::fabs(angle_diff(heading_of(motion::qmul(motion::qmul(kept_, g), down)), heading_of(motion::qmul(p.q, down)))) > kTurnDeg) p.north = false;
    }
    // (the turn since the picture shown by the camera's samples, not at the rate between two pictures)
    Quat on;
    double from = t;
    if (p.att && ahead_turn(t, &on, &from)) {
        const Pose was = pf_.at(from);
        if (was.att) p.q = motion::qnorm(motion::qmul(was.q, on));
    }
    if (!shown_.ok || !p.pos || !p.att || !p.north) return p;   // (not lined up: nothing to correct)
    p.p = shown_.place(p.p);
    p.q = shown_.turn(p.q);
    return p;
}

void Session::add_marker(const Marker& m) {
    markers_.push_back(m);
    if (rec_ && !playing_)
        std::fprintf(rec_, "KM %d %.4f %.3f %.3f %.3f %.6f %.6f %.6f %.6f\n", m.id, m.size, m.c.x, m.c.y, -m.c.z, m.q.w, m.q.x, m.q.y, m.q.z);
}

void Session::sighted(const Sighting& s) {
    for (const Vec3& r : s.ray) if (!finite(r) || std::fabs(norm(r) - 1) > 0.01) return;
    if (!std::isfinite(s.t)) return;
    if (rec_ && !playing_) {
        std::fprintf(rec_, "N %.4f %d", s.t, s.id);
        for (const Vec3& r : s.ray) std::fprintf(rec_, " %.5f %.5f %.5f", r.x, r.y, r.z);
        std::fprintf(rec_, "\n");
    }
    // (played back, the recording's own KM lines say where they are)
    if (playing_ || (!recording_ && gates_.empty()) || learning() || by_picture_) return;
    for (const Marker& m : markers_) if (m.id == s.id) return;
    // Near enough that a pixel is a few centimetres.
    if (marker_angle(s) < cfg_.marker_m / kMarkerFarM) return;
    const Pose p = pose(s.t);
    if (!p.pos || !p.att || !p.north) return;
    if (!seeing_.empty() && (seeing_.front().s.id != s.id || s.t < seeing_.back().s.t)) {
        if (seeing_.front().s.id != s.id && s.t - seeing_.back().s.t < kMarkerGoneS) return;   // one at a time
        seeing_.clear();
    }
    seeing_.push_back({ p.q, p.p, s });
}

// A marker that has been seen for a while, or has just gone out of the picture: placed.
void Session::place_seen(double t) {
    if (seeing_.empty()) return;
    const bool gone = t - seeing_.back().s.t > kMarkerGoneS;
    if (!gone && seeing_.size() < 45) return;
    Marker m;
    if (seeing_.size() >= 6 && markers_.size() < 16 && place_marker(seeing_, cfg_.marker_m, &m)) {
        add_marker(m);
        notice_ = "MARKER " + std::to_string(m.id) + " SET";
        notice_until_ = t + kNoticeS;
    }
    seeing_.clear();
}

void Session::apply(double t) {
    if (!learns() || !cal_.take_change()) return;
    const Learned l = cal_.in_use();
    // More learned of what is given: for the quad's file, and nothing starts over.
    if (cal_.given().any() && l.text() == known_.text()) quad_changed_ = true;
    else set_learned(t, l);
}

void Session::give(double t, const Given& g) {
    if (g.tilt_deg == Given::kNone && cal_.given().tilt_deg != Given::kNone) cfg_.pose.tilt_deg = Learned().tilt_deg;   // (as before any was known)
    cal_.give(g);
    apply(t);
}

void Session::set_quad(double t, const Learned& known) {
    home_dist_t_ = -1e9;
    home_.clear();   // (another quad's; its own answers say where its is)
    forget_vio();
    if (!learns()) return;
    if (!known.mount) cfg_.pose.yaw_deg = cfg_.pose.roll_deg = 0;   // (not the quad's before)
    if (!known.gps) cfg_.pose.gps_period_s = Learned().gps_period_s;
    cal_.start(known);
    const Learned use = cal_.given().over(known);
    was_learning_ = !(by_picture_ ? use.ready_by_picture() : use.ready());
    cal_.take_change();
    set_learned(t, cal_.in_use());
    quad_changed_ = false;   // as it is kept already
}

bool Session::take_quad(Learned* l) {
    if (!quad_changed_ || !enough()) return false;
    quad_changed_ = false;
    *l = learns() ? cal_.now() : known_;   // (what was learned, whatever is given instead)
    return true;
}

void Session::fix_lens(double t, double hfov_deg) {
    cal_.fix_lens(hfov_deg);
    apply(t);
}

void Session::set_gps_delay(double t, double exact_s) {
    const PoseConfig as_ever;
    const double s = exact_s > 0 ? std::min(exact_s, 0.4) : as_ever.gps_delay_exact_s;
    if (s == cfg_.pose.gps_delay_exact_s) return;
    cfg_.pose.gps_delay_exact_s = s;
    cfg_.pose.gps_delay_s = as_ever.gps_delay_s + (s - as_ever.gps_delay_exact_s);
    pf_.configure(cfg_.pose);
    if (rec_ && !playing_) std::fprintf(rec_, "LG %.4f %.3f\n", t, s);
}

void Session::set_fc_delay(double t, double exact_s) {
    const PoseConfig as_ever;
    const double s = exact_s >= 0 ? std::min(exact_s, 0.2) : as_ever.fc_delay_exact_s;
    if (s == cfg_.pose.fc_delay_exact_s) return;
    cfg_.pose.fc_delay_exact_s = s;
    cfg_.pose.fc_delay_s = as_ever.fc_delay_s + (s - as_ever.fc_delay_exact_s);
    pf_.configure(cfg_.pose);
    if (rec_ && !playing_) std::fprintf(rec_, "LF %.4f %.3f\n", t, s);
}

void Session::set_picture(int w, int h, double share) {
    pic_w_ = w;
    pic_h_ = h;
    pic_share_ = share > 0.2 && share <= 1 ? share : 1;
    cfg_.lens = Lens::fisheye_hfov(w, h, hfov());
    if (rec_ && !playing_) std::fprintf(rec_, "# picture %d %d %.4f\n", w, h, pic_share_);
}

void Session::set_exact_times(double t, bool on) {
    if (on == exact_) return;
    exact_ = on;
    pf_.set_exact_times(on);
    if (rec_ && !playing_) std::fprintf(rec_, "E %.4f %d\n", t, on ? 1 : 0);
}

void Session::set_stand_in(double t, bool on) {
    if (on == stand_in_) return;
    stand_in_ = on;
    pf_.set_stand_in(on);
    start_over(true, false, false);
    cal_.camera_lost();
    if (rec_ && !playing_) std::fprintf(rec_, "T %.4f %d\n", t, on ? 1 : 0);
}

void Session::set_need(double t, Need n, int sats) {
    sats_ = sats;
    if (n == need_) return;
    need_ = n;
    if (rec_ && !playing_) std::fprintf(rec_, "W %.4f %d\n", t, (int)n);
}

void Session::seen(double t1, double t2, const Quat& turn, int used, double hfov, const float* sw) {
    if (!sane(turn) || !clock(t2)) return;
    if (learns()) cal_.seen(t1, t2, turn, used, hfov / pic_share_, sw);
    if (!rec_ || playing_) return;
    std::fprintf(rec_, "V %.4f %.4f %.6f %.6f %.6f %.6f %d %.2f %d", t1, t2, turn.w, turn.x, turn.y, turn.z, used, hfov / pic_share_, sw ? kSwimN : 0);
    for (int k = 0; sw && k < kSwimN; k++) std::fprintf(rec_, " %.4f", sw[k]);
    std::fprintf(rec_, "\n");
}

bool Session::take_best(std::string* id, double* best_s) {
    if (best_id_.empty()) return false;
    *id = best_id_;
    *best_s = best_wait_;
    best_id_.clear();
    return true;
}

void Session::record(FILE* f) {
    rec_ = f;
    clock_said_ = false;
    if (!rec_) return;
    std::fprintf(rec_, "# kar 1\n");
    if (pic_w_ > 0) std::fprintf(rec_, "# picture %d %d %.4f\n", pic_w_, pic_h_, pic_share_);
    if (learned_mode_) std::fprintf(rec_, "L 0 %s\n", known_.text().c_str());
    if (cfg_.pose.gps_delay_exact_s != PoseConfig().gps_delay_exact_s) std::fprintf(rec_, "LG 0 %.3f\n", cfg_.pose.gps_delay_exact_s);
    if (!baro_) std::fprintf(rec_, "LB 0 0\n");
    if (cfg_.pose.fc_delay_exact_s != PoseConfig().fc_delay_exact_s) std::fprintf(rec_, "LF 0 %.3f\n", cfg_.pose.fc_delay_exact_s);
    if (exact_) std::fprintf(rec_, "E 0 1\n");
    if (stand_in_) std::fprintf(rec_, "T 0 1\n");
    if (by_picture_ || together_) std::fprintf(rec_, "O 0 %d\n", by_picture_ ? 1 : 2);
    if (need_ != Need::kNone) std::fprintf(rec_, "W 0 %d\n", (int)need_);
    if (!gates_.empty()) set_gates(gates_, 0);
    if (area_.ok()) record_area(rec_, 0, area_);
    const std::vector<Marker> had = markers_;
    markers_.clear();
    for (const Marker& m : had) add_marker(m);
}

void Session::clock(double t, double goggles_s) {
    if (!rec_ || playing_) return;
    // Every 10 s, for the drift between the two; at once when they jump (another air unit, its restart).
    const double diff = goggles_s - t;
    if (clock_said_ && std::fabs(diff - clock_diff_) < 0.02 && std::fabs(t - clock_t_) < 10) return;
    clock_t_ = t;
    clock_diff_ = diff;
    clock_said_ = true;
    std::fprintf(rec_, "# clock %.4f %.4f\n", t, goggles_s);
}

void Session::set_look(const Palette& pal, bool day, bool line, bool ghost) {
    scene_.pal = pal;
    scene_.day = day;
    scene_.line = line;
    ghost_on_ = ghost;
}

void Session::set_tilt(double deg) {
    if (known_.mount || !std::isfinite(deg) || std::fabs(deg - cfg_.pose.tilt_deg) < 0.5) return;
    cfg_.pose.tilt_deg = deg;
    pf_.configure(cfg_.pose);
}

void Session::set_gates(const std::vector<GateNed>& g, double t) {
    gates_ = g;
    for (GateNed& x : gates_) if (!std::isfinite(x.stand)) x.stand = x.c.z;
    race_.set_gates(gates_);
    scene_.pass_t.assign(gates_.size(), -1e9);
    scene_.pass_p.assign(gates_.size(), Vec3{});
    if (rec_ && !playing_) {
        std::fprintf(rec_, "KC %.4f\n", t);
        for (const GateNed& x : gates_) {
            std::fprintf(rec_, "K %.2f %.2f %.2f %.1f %.1f", x.c.x, x.c.y, -x.stand, x.heading, x.size);
            if (x.over > 0) std::fprintf(rec_, " %.2f", x.over);
            std::fprintf(rec_, "\n");
        }
    }
}

void Session::put_away(double t) {
    pending_.clear();
    pending_markers_.clear();
    markers_.clear();
    markers_new_ = true;
    start_over();   // (what its markers said is of its places, not of the next one's)
    course_best_ = 0;
    course_id_.clear();
    course_name_.clear();
    set_gates({}, t);
}

bool Session::select(const std::string& id, double t, std::string* reply) {
    std::vector<Gate> g;
    std::vector<MarkerGeo> mk;
    CourseInfo info;
    if (!library_.load(id, &g, &mk) || !library_.find(id, &info)) { *reply = "no course " + id; return false; }
    put_away(t);
    course_id_ = id;
    course_name_ = info.name;
    course_best_ = info.best_s;
    // Placed now if the first fix is in, else when it comes (gps()).
    if (geo_.has_origin()) {
        std::vector<GateNed> n;
        for (const Gate& x : g) n.push_back(to_ned(geo_, x));
        set_gates(n, t);
        markers_new_ = mk.empty();
        for (const MarkerGeo& m : mk) add_marker({ m.id, m.size, geo_.to_ned(m.lat, m.lon, m.height), m.q });
    } else {
        pending_ = g;
        pending_markers_ = mk;
    }
    *reply = info.name + ": " + std::to_string(info.gates) + (info.gates == 1 ? " gate" : " gates");
    return true;
}

bool Session::clock(double t) {
    if (!std::isfinite(t)) return false;
    // Streams arrive out of order by their delays (GPS 0.15 s): a whole second back is not that.
    if (last_t_ >= 0 && t < last_t_ - 1.0) {
        // Nor is one old answer come late: it has started over when that goes on, and nothing newer between.
        if (back_t_ < 0 || t < back_t_ - 1.0) back_t_ = t;
        if (t - back_t_ < kBackS) return false;
        back_t_ = -1;
        pf_.reset();
        start_over();
        forget_vio();
        lines_.end();   // (a new battery: the place counted from stays)
        race_.restart();
        scene_.pass_t.assign(gates_.size(), -1e9);
        scene_.pass_p.assign(gates_.size(), Vec3{});
        flash_until_ = notice_until_ = area_until_ = -1;
        landed_t_ = -1;
        if (games_.game()) games_.game()->other_clock();
        last_t_ = t;
        return true;
    }
    back_t_ = -1;
    last_t_ = std::max(last_t_, t);
    return true;
}

void Session::gyro(double t, const Quat& q) {
    if (!sane(q) || !clock(t)) return;
    pf_.gyro(t, q);
    if (learns() && !stand_in_) cal_.camera(t, q);
    if (rec_ && !playing_) std::fprintf(rec_, "G %.4f %.6f %.6f %.6f %.6f\n", t, q.w, q.x, q.y, q.z);
}

bool Session::ahead_turn(double t, Quat* q, double* from) const {
    if (!cfg_.cam_turn || stand_in_ || ahead_t_ != pf_.gyro_newest() || !(t > ahead_t_) || t > ahead_to_ + 0.005) return false;
    double r[3];
    motion::qlog(ahead_q_, r);
    const double k = (t - ahead_t_) / (ahead_to_ - ahead_t_);
    for (double& x : r) x *= k;
    *q = motion::qexp(r);
    *from = ahead_t_;
    return true;
}

void Session::ahead(double t, double to, const Quat& turn) {
    if (!sane(turn) || !std::isfinite(t + to) || !(to > t) || to - t > 0.06 || t != pf_.gyro_newest()) return;
    ahead_t_ = t;
    ahead_to_ = to;
    ahead_q_ = turn;
    if (rec_ && !playing_) std::fprintf(rec_, "GA %.4f %.4f %.6f %.6f %.6f %.6f\n", t, to, turn.w, turn.x, turn.y, turn.z);
}

void Session::accel(double t, const Vec3& u, double samples, double sum_g2) {
    if (!finite(u) || !clock(t)) return;
    pf_.accel(t, u);
    if (rec_ && !playing_) std::fprintf(rec_, "U %.4f %.4f %.4f %.4f %.0f %.4f\n", t, u.x, u.y, u.z, samples, sum_g2);
}

void Session::travel(double t1, double t2, const Vec3& dir, int used, double parallax90_deg) {
    if (!finite(dir) || !std::isfinite(t1 + parallax90_deg) || !clock(t2)) return;
    pf_.travel(t1, t2, dir, used, parallax90_deg);
    if (rec_ && !playing_)
        std::fprintf(rec_, "D %.4f %.4f %.5f %.5f %.5f %d %.3f\n", t1, t2, dir.x, dir.y, dir.z, used, parallax90_deg);
}

void Session::gyro_reset(double t) {
    clock(t);
    kept_t_ = -1e18;
    pf_.gyro_reset();
    start_over(true, false, false);
    cal_.camera_lost();
    if (rec_ && !playing_) std::fprintf(rec_, "Z %.4f\n", t);
}

void Session::gyro_gap(double t) {
    clock(t);
    kept_t_ = -1e18;
    pf_.gyro_gap(t);
    start_over(true, false, false);
    cal_.camera_lost();
    if (rec_ && !playing_) std::fprintf(rec_, "J %.4f\n", t);
}

void Session::fc_attitude(double t, double roll, double pitch, double heading) {
    if (!(std::fabs(roll) <= 360 && std::fabs(pitch) <= 360 && std::fabs(heading) <= 720) || !clock(t)) return;
    pf_.fc_attitude(t, roll, pitch, heading);
    if ((by_picture_ || together_) && feed_.level.size() < 400) feed_.level.push_back({ t, roll, pitch, heading });
    if (rec_ && !playing_) std::fprintf(rec_, "A %.4f %.1f %.1f %.1f\n", t, roll, pitch, heading);
}

void Session::gps(double t, double lat, double lon, int fix, int sats, double speed, double course, double pdop) {
    if (!(std::fabs(lat) <= 90 && std::fabs(lon) <= 180) || !clock(t)) return;
    if (lat == 0 && lon == 0) fix = 0;   // no place yet, whatever its flag says
    if (!geo_.has_origin()) {
        if (fix < 2 || sats < kMinSats) return;
        geo_.set_origin(lat, lon);
        if (!pending_.empty()) {
            std::vector<GateNed> g;
            for (const Gate& x : pending_) g.push_back(to_ned(geo_, x));
            pending_.clear();
            set_gates(g, t);
            markers_new_ = pending_markers_.empty();
            for (const MarkerGeo& m : pending_markers_) add_marker({ m.id, m.size, geo_.to_ned(m.lat, m.lon, m.height), m.q });
            pending_markers_.clear();
        }
    }
    gps_ned(t, geo_.to_ned(lat, lon, 0), fix, sats, speed, course, pdop);
}

void Session::gps_alt(double t, double alt_m) {
    clock(t);
    if (!geo_.has_origin()) return;
    if (!alt0_ok_) { alt0_ = alt_m; alt0_ok_ = true; }
    if (rec_ && !playing_) std::fprintf(rec_, "Q %.4f %.1f\n", t, alt_m - alt0_);
    gps_height(t, alt_m - alt0_);
}

void Session::gps_height(double t, double up_m) {
    if (!std::isfinite(up_m)) return;
    // Betaflight's height starts over at the arming; this one does by what it said on the ground.
    if (armed_ != 1 || !gps_ground_ok_) {
        gps_ground_ = gps_ground_ok_ ? gps_ground_ + (up_m - gps_ground_) * 0.1 : up_m;
        gps_ground_ok_ = true;
    }
    if (!baro_) pf_.height(t - pf_.gps_later(), up_m - gps_ground_, 0);
}

void Session::set_baro(double t, bool on) {
    if (on == baro_) return;
    baro_ = on;
    if (rec_ && !playing_) std::fprintf(rec_, "LB %.4f %d\n", t, on ? 1 : 0);
}

void Session::fc_imu(double t, const int16_t acc[3], const int16_t gyro[3]) {
    if (rec_ && !playing_)
        std::fprintf(rec_, "B %.4f %d %d %d %d %d %d\n", t, acc[0], acc[1], acc[2], gyro[0], gyro[1], gyro[2]);
}

void Session::imu_raw(double t, const float w[3], const float a[3]) {
    if (rec_ && !playing_)
        std::fprintf(rec_, "I %.4f %.4f %.4f %.4f %.4f %.4f %.4f\n", t, w[0], w[1], w[2], a[0], a[1], a[2]);
}

void Session::fc_answer(double t, int cmd, const uint8_t* p, int n) {
    // (The clock is not moved by these: the pictures' own do that. One stamped seconds past the
    // newest picture was stamped wrong.)
    if (!std::isfinite(t) || n < 0 || (last_t_ >= 0 && t > last_t_ + kAheadS)) return;
    auto i16 = [&](int i) { return (int16_t)(p[i] | p[i + 1] << 8); };
    auto i32 = [&](int i) { return (int32_t)((uint32_t)p[i] | (uint32_t)p[i + 1] << 8 | (uint32_t)p[i + 2] << 16 | (uint32_t)p[i + 3] << 24); };
    if (rec_ && !playing_) {
        char hex[2 * 64 + 1];
        int k = 0;
        for (int i = 0; i < n && i < 64; i++)   // (no recording says where it was flown)
            k += std::snprintf(hex + k, sizeof(hex) - k, "%02x", cmd == 106 && i >= 2 && i < 10 ? 0 : p[i]);
        hex[k] = 0;
        std::fprintf(rec_, "S %.4f %d %s\n", t, cmd, n ? hex : "-");
    }
    if (cmd == 102 && n >= 6) {   // MSP_RAW_IMU: the accelerometer, then the gyro
        const int16_t a[3] = { i16(0), i16(2), i16(4) };
        if (learns() && n >= 12) {
            const int16_t g[3] = { i16(6), i16(8), i16(10) };
            cal_.fc_imu(t, a, g);
            apply(t);
        }
        const double one = known_.acc_1g > 0 ? known_.acc_1g : learned_mode_ ? 0 : 2048;   // (not known yet: not used)
        if (one > 0) pf_.fc_accel(t, Vec3{ a[0] / one, a[1] / one, a[2] / one });
        if ((by_picture_ || together_) && one > 0 && n >= 12) {
            const ImuSample s = imu_sample(t, a, one, i16(6), i16(8), i16(10));
            if (!imu_.empty() && s.t <= imu_.back().t) return;
            imu_.push_back(s);
            if (feed_.imu.size() < 400) feed_.imu.push_back(s);
            if (imu_.size() > 200) imu_.erase(imu_.begin(), imu_.begin() + 100);   // (a second at least stays)
        }
        return;
    }
    if (cmd == 107 && n >= 4) {   // MSP_COMP_GPS
        home_dist_m_ = (uint16_t)i16(0);
        home_dist_t_ = t;
        if (armed_ != 1 || by_picture_) return;   // (its place is by the GPS)
        const Pose p = pose(t);
        if (p.pos) home_.told(p.p, (uint16_t)i16(0), i16(2));
        return;
    }
    // Played back, the A, P and H lines these made follow them.
    if (!exact_ || playing_) return;
    if (cmd == 108 && n >= 6) {            // MSP_ATTITUDE (msp/msp_telem.cpp: its pitch is nose down)
        fc_attitude(t, i16(0) / 10.0, -i16(2) / 10.0, ((i16(4) % 360) + 360) % 360);
    } else if (cmd == 109 && n >= 6) {     // MSP_ALTITUDE
        height(t, i32(0) / 100.0, i16(4) / 100.0);
    } else if (cmd == 106 && n >= 16) {    // MSP_RAW_GPS
        const bool fix = p[0] != 0;        // a flag: anything but 0 is a fix
        gps(t, i32(2) / 1e7, i32(6) / 1e7, fix ? 2 : 0, p[1], (uint16_t)i16(12) / 100.0, ((uint16_t)i16(14) % 3600) / 10.0,
            n >= 18 ? (uint16_t)i16(16) / 100.0 : 0);
        if (fix && p[1] >= kMinSats) gps_alt(t, (uint16_t)i16(10));
    }
}

void Session::set_armed(double t, bool armed) {
    if (!clock(t)) return;
    if ((armed ? 1 : 0) == armed_) return;
    const bool was = armed_ == 1;
    armed_ = armed ? 1 : 0;
    maps_home_ = false;
    off_.clear();
    turning_until_ = -1e18;
    pf_.set_armed(armed);
    start_over(false, true, false);   // (the barometer's zero)
    if (learns()) {
        cal_.armed(armed);
        apply(t);
    }
    signal_t_ = -1;
    if (armed && field_) field_->room.moved = Vec3();
    if (armed && by_picture_ && field_) field_->flown.clear();   // (each flight counts from its own start)
    if (armed) unseat();
    lines_.end();
    if (armed) mini_.clear();
    else if (games_.game()) games_.game()->landed(t);
    if (armed) {
        const Pose at = pose(t);
        if (at.pos) home_.armed(at.p);   // (no place yet: Betaflight's answers will say)
        else home_.clear();
        // The pilot stands where the quad takes off, the first time: later ones may be a crash's.
        if (!map_.cells() && !map_.has_pilot() && !by_picture_) {
            const Pose p = pose(t);
            if (p.pos) map_.set_pilot(p.p);
        }
    } else if (was) map_due_ = true;
    if (armed) {
        // A flight begins: its laps from here, against the best so far.
        flight_laps_.clear();
        flight_best_before_ = race_.has_best() ? race_.best() : 0;
        if (course_best_ > 0 && (flight_best_before_ <= 0 || course_best_ < flight_best_before_)) flight_best_before_ = course_best_;
        landed_t_ = -1;
    } else if (was) {
        // Landed: the lap in the air is not finished (the next flight starts at gate 1),
        // and the flight's race is summed up.
        race_.restart();
        if (!flight_laps_.empty()) {
            RaceText::Summary& m = summary_;
            m = RaceText::Summary();
            m.course = course_name_;
            m.laps = flight_laps_;
            m.best = *std::min_element(flight_laps_.begin(), flight_laps_.end());
            for (double l : flight_laps_) m.total += l;
            m.avg = m.total / flight_laps_.size();
            m.last = flight_laps_.back();
            m.before = flight_best_before_;
            m.new_best = flight_best_before_ <= 0 || m.best < flight_best_before_;
            landed_t_ = t;
        }
    }
    if (rec_ && !playing_) std::fprintf(rec_, "R %.4f %d\n", t, armed_);
}

void Session::set_compass(double t, bool compass) {
    clock(t);
    if ((compass ? 1 : 0) == compass_flag_) return;
    compass_flag_ = compass ? 1 : 0;
    pf_.set_compass(compass);
    if (rec_ && !playing_) std::fprintf(rec_, "M %.4f %d\n", t, compass_flag_);
}

void Session::gps_ned(double t, const Vec3& ne, int fix, int sats, double speed, double course, double pdop) {
    // (150 m/s, 50 km: nothing a quad does, or a receiver at the start of its day)
    if (!finite(ne) || norm(ne) > 50000 || !(speed >= 0 && speed < 150) || !std::isfinite(course + pdop) || !clock(t)) return;
    if (learns() && fix >= 2) {
        cal_.fix(t, ne, speed, course);
        apply(t);
    }
    if (rec_ && !playing_)
        std::fprintf(rec_, "P %.4f %.2f %.2f %d %d %.2f %.1f %.2f\n", t, ne.x, ne.y, fix, sats, speed, course, pdop);
    if (fix < 2) return;
    fix_t_ = t;
    pf_.set_gps_noise(gps_noise(sats, pdop));
    pf_.fix(t, ne, speed, course);
}

void Session::height(double t, double alt_m, double vario) {
    if (!(std::fabs(alt_m) < 9000 && std::fabs(vario) < 400) || !clock(t)) return;
    if (baro_) pf_.height(t, alt_m, vario);
    if (rec_ && !playing_) std::fprintf(rec_, "H %.4f %.2f %.2f\n", t, alt_m, vario);
}

void Session::signal(double t, double left_db, int warn) {
    if (!(std::fabs(left_db) < 200) || !clock(t)) return;
    if (armed_ != 1) { signal_warn_ = -1; return; }
    signal_warn_ = std::max(signal_warn_, std::min(2, warn));
    if (signal_t_ >= 0 && t >= signal_t_ && t - signal_t_ < 0.1) return;
    const Pose p = pose(t);
    if (armed_ != 1 || by_picture_ || !p.pos || (need_ != Need::kNone && need_ != Need::kSats)) return;
    // (armed before the map was on, or before a fix: the first fix is where the quad was powered)
    if (!map_.has_pilot()) map_.set_pilot(Vec3());
    warn = std::exchange(signal_warn_, -1);
    if (rec_ && !playing_) {
        if (warn < 0) std::fprintf(rec_, "Y %.4f %.1f\n", t, left_db);
        else std::fprintf(rec_, "Y %.4f %.1f %d\n", t, left_db, warn);
    }
    signal_t_ = t;
    signal_p_ = p.p;
    if (p.still) return;             // on the ground, armed: one place, over and over
    map_.add(p.p, (float)left_db, warn);
    map_changed_ = true;
}

void Session::signal_lost(double t) {
    if (!clock(t) || signal_t_ < 0) return;
    if (rec_ && !playing_) std::fprintf(rec_, "Y %.4f lost\n", t);
    signal_t_ = -1;
    map_.lost(signal_p_);
    map_changed_ = map_due_ = true;
}

bool Session::want_signal(double* lat, double* lon) {
    if (by_picture_ || map_asked_ || map_.cells() || armed_ == 1 || !geo_.has_origin() || last_t_ < 0) return false;
    const Pose p = pose(last_t_);
    if (!p.pos) return false;
    map_asked_ = true;
    geo_.to_latlon(p.p, lat, lon);
    return true;
}

void Session::give_signal(const SignalMap::Kept& k) {
    if (map_.cells() || !geo_.has_origin()) return;
    Vec3 p = geo_.to_ned(k.lat, k.lon, 0);
    map_.restore(p, k.cells);
}

bool Session::take_signal(SignalMap::Kept* k) {
    if (!map_due_) return false;
    map_due_ = false;
    if (!map_changed_ || !map_.cells() || !geo_.has_origin()) return false;
    map_changed_ = false;
    geo_.to_latlon(map_.pilot(), &k->lat, &k->lon);
    k->cells = map_.kept_cells();
    return true;
}

void Session::set_extras(const Extras& x) {
    if (x.map != x_.map) mini_.clear();
    if (games_.set(x.game, (uint32_t)(std::fabs(last_t_) * 1000) + 1, x.mod)) {
        field_.reset(games_.game() ? new Field : nullptr);
        coins_asked_ = coins_here_ = trigger_ = place_asked_ = false;
        maps_given_.clear();
        maps_home_ = false;
        if (field_) {
            games_.game()->set_button(last_t_, button_);
            field_->play.set(area_);
            games_.game()->moved(last_t_, *field_);
        }
    }
    if (AirRace* race = games_.built_in<AirRace>(GameId::kAirRace)) {
        race->set_spread(x.race_gap);
        race->set_level(last_t_, (AirRace::Level)std::min(std::max(x.race_level, 0), AirRace::kLevels - 1));
    }
    if (Canyon* canyon = games_.built_in<Canyon>(GameId::kCanyon)) canyon->ask(x.canyon);
    if (games_.game() && games_.source()) {   // a mod's script in a game's place: the panel's choices, by name
        for (const auto& o : x.options) games_.game()->set_option(last_t_, o.first.c_str(), o.second);
    }
    if (games_.game() && !games_.source() && games_.id() == GameId::kLockdown) {
        games_.game()->set_option(last_t_, "fire", x.lockdown_fire);
        games_.game()->set_option(last_t_, "aim", x.lockdown_aim);
    }
    const bool other_maps = x.maps != maps_given_;
    if (field_) {
        field_->radius = std::min(400.0, std::max(60.0, x.area_m));
        field_->limit = x.ceiling.metres;
        field_->angle_mode = x.angle_mode;
        field_->low = Field::kClearM;
        if (by_picture_) {               // (metres off by the end of a flight: nearer, and higher off the ground)
            field_->radius = std::min(field_->radius, 80.0);
            field_->low = Field::kClearM + 2;
        }
        const bool indoor = x.indoor && by_picture_ && plays_by_picture(x) && (x.game != GameId::kMod || x.mod->indoor);
        const double size = x.room_m > 0 ? std::max(3.0, x.room_m) : 0;
        if (indoor != field_->room.on || size != field_->room.size) {
            field_->room = Room();
            field_->room.on = indoor;
            field_->room.size = size;
            games_.game()->moved(last_t_, *field_);
        }
    }
    x_ = x;
    if (other_maps && armed_ != 1) give_maps(false);
}

void Session::give_maps(bool taking_off) {
    Game* g = games_.game();
    if (!g) return;
    // From where: this take-off; before there is one, where the quad stands.
    Vec3 from;
    bool known = taking_off;
    if (taking_off) from = home_.at();
    else if (last_t_ >= 0 && !by_picture_) {
        const Pose p = pose(last_t_);
        known = p.pos;
        from = p.p;
    }
    g->set_home(from);
    for (const GameMap& was : maps_given_)
        if (std::none_of(x_.maps.begin(), x_.maps.end(), [&](const GameMap& m) { return m.id == was.id; })) g->set_map(last_t_, { was.id, nullptr }, MapPlace::kHere, {}, taking_off);
    for (const GameMap& m : x_.maps) {
        if (!taking_off && std::find(maps_given_.begin(), maps_given_.end(), m) != maps_given_.end()) continue;
        MapPlace place = MapPlace::kHere;
        Vec3 off;
        if (m.placed) {
            if (by_picture_) place = MapPlace::kNoGps;
            else if (!known || !geo_.has_origin()) place = MapPlace::kNotYet;
            else {
                off = geo_.to_ned(m.lat, m.lon, 0) - Vec3{ from.x, from.y, 0 };
                off.z = 0;
                if (std::hypot(off.x, off.y) > GameMap::kFarM) { place = MapPlace::kElsewhere; off = Vec3(); }
            }
        }
        g->set_map(last_t_, m, place, off, taking_off);
    }
    maps_given_ = x_.maps;
}

bool Session::want_place(double* lat, double* lon) {
    if (by_picture_ || place_asked_ || armed_ != 1 || !geo_.has_origin() || last_t_ < 0 || !home_.known() || !games_.game() || !games_.game()->wants_place()) return false;
    place_asked_ = true;
    geo_.to_latlon(home_.at(), lat, lon);
    return true;
}

void Session::give_place(int id, double lat, double lon) {
    if (id <= 0 || !games_.game() || !geo_.has_origin()) return;
    Vec3 at = geo_.to_ned(lat, lon, 0);
    at.z = 0;
    games_.game()->set_place(last_t_, id, at);
}

bool Session::want_coins(double* lat, double* lon) {
    if (by_picture_ || !games_.keeps() || coins_asked_ || !geo_.has_origin() || last_t_ < 0) return false;
    // The take-off's place: before it, where the quad stands.
    if (armed_ == 1) {
        if (!home_.known()) return false;
        coins_at_ = home_.at();
    } else {
        const Pose p = pose(last_t_);
        if (!p.pos) return false;
        coins_at_ = { p.p.x, p.p.y, 0 };
    }
    coins_asked_ = true;
    geo_.to_latlon(coins_at_, lat, lon);
    return true;
}

void Session::give_coins(const CoinRun::Kept* k) {
    Keeps* c = games_.keeps();
    if (!c || coins_here_) return;
    coins_here_ = true;
    const int n = c->kept_count();
    if (!k || (int)k->coins.size() != n || !geo_.has_origin()) return;
    const Vec3 from = geo_.to_ned(k->lat, k->lon, 0);
    std::vector<Vec3> at((size_t)n);
    for (int i = 0; i < n; i++) at[(size_t)i] = from + k->coins[(size_t)i];
    c->give(at.data(), n, k->best_s);
    games_.game()->moved(last_t_, *field_);   // (set before there was this area: not all of them may be in it)
}

bool Session::take_coins(CoinRun::Kept* k) {
    Keeps* c = games_.keeps();
    if (!c || !geo_.has_origin() || !c->take_change()) return false;
    geo_.to_latlon(coins_at_, &k->lat, &k->lon);
    k->coins.clear();
    for (int i = 0; i < c->kept_count(); i++) k->coins.push_back(c->kept_at(i) - coins_at_);
    k->best_s = c->kept_best();
    return true;
}

bool Session::want_area(double* lat, double* lon) {
    if (by_picture_ || !geo_.has_origin() || last_t_ < 0 || maker_.on() || area_changed_) return false;
    Vec3 at;
    if (armed_ == 1) {
        if (!home_.known()) return false;
        at = home_.at();
    } else {
        const Pose p = pose(last_t_);
        if (!p.pos) return false;
        at = { p.p.x, p.p.y, 0 };
    }
    if (area_asked_ && norm(at - area_at_) < 50) return false;
    area_asked_ = true;
    area_here_ = false;
    area_at_ = at;
    geo_.to_latlon(at, lat, lon);
    return true;
}

void Session::give_area(const AreaFiles::Kept* k) {
    if (by_picture_) return;
    area_here_ = true;
    if (!geo_.has_origin() || maker_.on() || area_changed_) return;   // (a new one by now)
    if (!k || !k->a.ok()) {
        // (one that could not be written is still the one of here)
        if (!area_.ok() || area_.room(area_at_) >= -AreaFiles::kNearM) return;
        area_kept_ = AreaFiles::Kept();
        set_area(Area(), last_t_);
        return;
    }
    if (area_kept_.a.n == k->a.n && area_kept_.lat == k->lat && area_kept_.lon == k->lon) return;   // it is out already
    area_kept_ = *k;
    const Vec3 from = geo_.to_ned(k->lat, k->lon, 0);
    Area a = k->a;
    for (int i = 0; i < a.n; i++) a.c[i] = from + a.c[i];
    set_area(a, last_t_);
}

bool Session::take_area(AreaFiles::Kept* now, AreaFiles::Kept* was) {
    if (!area_changed_ || !geo_.has_origin()) return false;
    area_changed_ = false;
    area_here_ = true;
    *was = area_kept_;
    *now = AreaFiles::Kept();
    if (area_.ok()) {
        const Vec3 from{ area_.c[0].x, area_.c[0].y, 0 };
        geo_.to_latlon(from, &now->lat, &now->lon);
        now->a = area_;
        for (int i = 0; i < area_.n; i++) now->a.c[i] = area_.c[i] - from;
    }
    area_kept_ = *now;
    return true;
}

// The area from now on: whatever game is out starts over in it.
void Session::set_area(const Area& a, double t) {
    area_ = a;
    if (field_) {
        field_->play.set(a);
        games_.game()->moved(t, *field_);
    }
    if (rec_ && !playing_) record_area(rec_, t, a);
}

// Where the quad is, for a corner: only with a place to be trusted, and in the air.
bool Session::quad_at(double t, Vec3* p, std::string* why) const {
    const Pose q = pose(t);
    if (armed_ != 1) *why = "take off first";
    else if (need_ != Need::kNone || !q.pos) *why = "no GPS fix";
    else if (learning()) *why = "learning this quad";
    else { *p = q.p; return true; }
    return false;
}

bool Session::run_area(double t, const std::string& what, std::string* reply) {
    if (what == "new") {
        if (recording_) { *reply = "finish or cancel the course first"; return false; }
        maker_.start();
        race_.restart();
        if (Game* g = games_.game()) g->landed(t);   // (its run is over; it goes on in the new area)
        *reply = "play area: fly to its first corner";
        return true;
    }
    if (what == "delete") {
        maker_.cancel();
        if (!area_.ok()) { *reply = "no play area here"; return false; }
        set_area(Area(), t);
        area_changed_ = true;
        area_until_ = -1;
        *reply = "play area deleted";
        return true;
    }
    if (!maker_.on()) { *reply = "no play area being made"; return false; }
    if (what == "down") {
        down_t_ = t;
        down_why_.clear();
        down_ok_ = quad_at(t, &down_p_, &down_why_);
        return true;
    }
    if (what == "corner") {
        Vec3 p = down_p_;
        std::string why = down_why_;
        // (without a press before it - a key's - where the quad is now)
        const bool ok = t >= down_t_ && t - down_t_ < 3 ? down_ok_ : quad_at(t, &p, &why);
        down_t_ = -1e9;
        if (!ok) { *reply = "not placed: " + why; return false; }
        const Vec3 h = home_.at();
        return maker_.put(p, home_.known() ? &h : nullptr, reply);
    }
    if (what == "undo") return maker_.undo(reply);
    if (what == "cancel") {
        maker_.cancel();
        *reply = area_.ok() ? "cancelled: the play area before stays" : "play area cancelled";
        return true;
    }
    if (what == "done") {
        Area a;
        if (!maker_.finish(&a, reply)) return false;
        set_area(a, t);
        area_changed_ = true;
        area_until_ = t + kAreaShownS;
        return true;
    }
    *reply = "unknown: area " + what;
    return false;
}

void Session::set_button(bool there) {
    if (there == button_) return;
    button_ = there;
    if (games_.game()) games_.game()->set_button(last_t_, there);
}

std::string Session::user1(const std::string& what) const {
    if (what == "up") return trigger_ ? "trigger off" : "";
    if (trigger_ && what != "down") return "";   // (it was a pull of the trigger, and is nothing else besides)
    if (maker_.on()) return what == "down" ? "area down" : what == "press" ? "area corner" : "area done";
    const char* const gate = what == "press" ? "drop" : what == "hold" ? "finish" : "";
    if (recording_ && gates_on_) return gate;
    if (games_.game() && games_.game()->takes_trigger()) return what == "down" ? "trigger on" : "";
    if (gates_on_ && games_.game() && games_.game()->on_course() && games_.game()->own_course()) return what == "hold" && games_.game()->has_things() ? "things" : "";
    if (ruling()) return what == "press" ? "again" : what == "hold" && games_.game() && games_.game()->has_things() ? "things" : "";
    if (gates_on_) return gate;
    return "";
}

void Session::area_text(GameText* o) const {
    *o = GameText();
    o->show = true;
    const int n = maker_.area().n;
    const char* hold = button_ ? "HELD 2 S: DONE" : "MENU: FINISH";
    const char* press = button_ ? "USER 1: A CORNER HERE" : "KEY UP: A CORNER HERE";
    if (n) std::snprintf(o->title, sizeof(o->title), "PLAY AREA: %d %s", n, n == 1 ? "CORNER" : "CORNERS");
    else std::snprintf(o->title, sizeof(o->title), "NEW PLAY AREA");
    if (maker_.crossed()) {
        std::snprintf(o->sub, sizeof(o->sub), "%s   CLOSED NOW, ITS EDGES WOULD CROSS", press);
        o->warn = true;
    } else if (armed_ != 1 && n < 3) {
        std::snprintf(o->sub, sizeof(o->sub), "TAKE OFF AND FLY ROUND THE FIELD   %s", press);
    } else if (n < 3) {
        std::snprintf(o->sub, sizeof(o->sub), "%s   %d MORE AT LEAST", press, 3 - n);
    } else {
        std::snprintf(o->sub, sizeof(o->sub), "%s   %s", press, hold);
    }
}

// The game, a step on: with all of the pose, in the air, and the take-off known.
void Session::trick(double t, const motion::Trick& tr) {
    if (!clock(t) || !games_.game() || armed_ != 1) return;
    if (rec_ && !playing_) std::fprintf(rec_, "C %.4f trick %d,%d,%d,%.2f\n", t, (int)tr.kind, tr.turns, tr.dir, tr.secs);
    games_.game()->trick(t, tr);
}

void Session::play_game(double t, const Pose& p) {
    Game* g = games_.game();
    if (!g) return;
    Field& f = *field_;
    if (armed_ != 1 && !maker_.on() && p.pos && p.att && p.north && g->wants_ground()) {
        f.known = home_.known();
        f.home = home_.at();
        f.body_from_cam = camera_mount(cfg_.pose.tilt_deg, cfg_.pose.yaw_deg, cfg_.pose.roll_deg);
        f.lens = cfg_.lens;
        f.ground = ground(t);
        g->rest(t, p, f);
    }
    if (armed_ != 1 || maker_.on() || !p.pos || !p.att || !p.north) { g->forget_pull(); return; }
    if (by_picture_ && !home_.known()) home_.armed(Vec3());   // (it counts from there)
    f.known = home_.known();
    if (!f.known || (x_.area_files && !area_here_ && !by_picture_) || (games_.keeps() && x_.coin_files && !coins_here_)) { g->forget_pull(); return; }
    f.home = home_.at();
    f.body_from_cam = camera_mount(cfg_.pose.tilt_deg, cfg_.pose.yaw_deg, cfg_.pose.roll_deg);
    f.lens = cfg_.lens;
    f.ground = ground(t);
    f.flown.add(p.p);
    if (f.room.on) f.room.hold(f.home, p.p);
    if (!maps_home_) { maps_home_ = true; give_maps(true); }
    g->step(t, p, f);
}

// Whether something r about c is in the picture, or nearly, or so near that it may be at any moment.
bool Session::in_sight(const Pose& p, const Vec3& c, double r) const {
    if (!p.pos || !p.att || !p.north) return false;   // (nothing is drawn)
    if (norm(c - p.p) < std::max(kSeatNearM, 3 * r)) return true;
    const Quat q = motion::qconj(p.q);
    const Lens& l = cfg_.lens;
    for (int i = 0; i < 27; i++) {   // the middle, and a box about it
        const Vec3 at = c + Vec3{ (double)(i % 3 - 1), (double)(i / 3 % 3 - 1), (double)(i / 9 - 1) } * (1.3 * r);
        double u, v;
        if (l.project(rotate(q, at - p.p), &u, &v) && l.inside(u, v, -0.05 * l.w)) return true;
    }
    return false;
}

// Where a gate's middle goes: as high over the ground as it was dropped. One from before that was kept
// stays where the take-off's height has it, but out of the ground.
double Session::seat_gate(const GateNed& g, const GroundPlane& gr) const {
    const double z = gr.at(g.c), least = z - min_gate_centre(g.size);
    const double at = g.over > 0 ? z - g.over : g.stand;
    const double to = std::max(std::min(at, least), -kMaxGateTopM + g.size / 2);
    return std::fabs(to - g.stand) < kSeatMostM ? to : g.stand;
}

void Session::seat_all(double t, const Pose& p) {
    const double dt = seat_t_ < 0 || t < seat_t_ ? 0 : std::min(0.1, t - seat_t_);
    seat_t_ = t;
    const bool one = cfg_.seat && by_vio(t);
    const GroundPlane gr = ground(t);
    // Not known: left as it is, and with the tracker gone, back by the take-off's.
    auto put = [&](double now, const Vec3& c, double r, double by_ground, double by_take_off) {
        if (one && !gr.has(c)) return now;
        const double to = one ? by_ground : by_take_off, d = to - now;
        if (std::fabs(d) < kSeatLeastM || in_sight(p, c, r)) return now;
        return now + std::max(-kSeatMs * dt, std::min(kSeatMs * dt, d));
    };
    for (size_t i = 0; i < gates_.size(); i++) {
        GateNed& g = gates_[i];
        const double z = put(g.c.z, g.c, g.size / 2 + 1, seat_gate(g, gr), g.stand);
        if (z == g.c.z) continue;
        g.c.z = z;
        race_.seat((int)i, z);
    }
    if (home_.known()) {
        const Vec3 h = home_.at();
        home_z_ = put(home_z_, h + Vec3{ 0, 0, home_z_ - 6 }, 6, gr.at(h), 0);
    }
    const Area& a = shown_area();
    for (int i = 0; i < a.n; i++) {
        const Vec3 c{ a.c[i].x, a.c[i].y, 0 };
        if (i >= feet_ || norm(c - foot_of_[i]) > 0.01) {   // (new: it goes up where the ground is)
            foot_of_[i] = c;
            foot_[i] = gr.has(c) ? gr.at(c) : 0;
        } else {
            foot_[i] = put(foot_[i], c + Vec3{ 0, 0, foot_[i] - 1.5 }, 2, gr.at(c), 0);
        }
    }
    feet_ = a.n;
}

// By the take-off's height, all of it: a flight begins.
void Session::unseat() {
    for (size_t i = 0; i < gates_.size(); i++) race_.seat((int)i, gates_[i].c.z = gates_[i].stand);
    home_z_ = 0;
    std::fill(foot_, foot_ + Area::kMax, 0.0);
}

void Session::draw_map(Scene* out, bool lost) {
    Vec3 at[32];
    int n = 0, next = -1;
    if (maker_.on()) {
        // (the area alone)
    } else if (const Game* g = own_course() ? games_.game() : ruling()) {
        n = g->targets(at, 32);
        next = n ? 0 : -1;
    } else if (gates_on_ && !gates_.empty()) {
        // (more gates than there is room for: from the next one on)
        const int all = (int)gates_.size(), first = all > 32 ? race_.next_gate() : 0;
        for (; n < std::min(all, 32); n++) at[n] = gates_[(first + n) % all].c;
        next = all > 32 ? 0 : race_.next_gate();
    }
    const Pen pen(cfg_.lens, Pose(), scene_.add_alpha, &out->mesh);   // (flat: nothing of it is in the world)
    const Vec3 home = home_.at();
    mini_.draw(pen, map_x_, map_y_, map_size_, home_.known() ? &home : nullptr, at, n, next, lost, scene_, &out->map,
               maker_.on() ? &maker_.area() : area_.ok() ? &area_ : nullptr, maker_.on());
}

bool Session::lost_scene(Scene* out) {
    if (!x_.map || !mini_.seen()) return false;
    const Vec3 h = home_.known() ? home_.at() : Vec3();
    if (armed_ != 1 && std::hypot(mini_.last().x - h.x, mini_.last().y - h.y) < 15) return false;
    out->clear();
    draw_map(out, true);
    return true;
}

bool Session::command(double t, const std::string& asked, std::string* reply) {
    clock(t);
    const std::string cmd = asked.compare(0, 6, "user1 ") == 0 ? user1(asked.substr(6)) : asked;
    if (cmd.empty()) return false;   // the button, with nothing on that it is for
    if (rec_ && !playing_) std::fprintf(rec_, "C %.4f %s\n", t, cmd.c_str());
    const bool ok = run(t, cmd, reply);
    if (cmd == "area down" || cmd.compare(0, 6, "trick ") == 0 || cmd.compare(0, 8, "trigger ") == 0) return ok;   // (what the press is, is not known yet; the game says it)
    // Said in the picture for a moment, as it is said to the menu.
    notice_ = *reply;
    notice_until_ = t + kNoticeS;
    if ((cmd == "race" || cmd == "again") && ruling()) notice_.clear();   // (the game says it)
    return ok;
}

bool Session::run(double t, const std::string& cmd, std::string* reply) {
    char word[16] = { 0 }, rest[64] = { 0 };
    const int n = std::sscanf(cmd.c_str(), "%15s %63s", word, rest);
    if (n < 1) { *reply = "?"; return false; }
    const std::string w = word, arg = n >= 2 ? rest : "";
    const bool on = cmd.find("off") == std::string::npos;
    // Played back, the gates come from the recorded course lines instead of these, and
    // the library is not touched.
    if (w == "select") {
        if (playing_) { recording_ = false; course_id_ = arg; *reply = "played"; return true; }
        if (recording_) { *reply = "recording: finish or cancel first"; return false; }
        return select(arg, t, reply);
    }
    if (w == "none") {
        recording_ = false;
        if (!playing_) put_away(t);
        *reply = "no course";
        return true;
    }
    if (w == "delete") {
        if (playing_) { *reply = "played"; return true; }
        CourseInfo info;
        if (!library_.find(arg, &info) || !library_.remove(arg)) { *reply = "no course " + arg; return false; }
        if (course_id_ == arg) put_away(t);
        *reply = info.name + " deleted";
        return true;
    }
    if (by_picture_ && !playing_ && ((w == "area" && arg == "new") || w == "record" || w == "drop")) {
        *reply = "it needs a GPS and a barometer";
        return false;
    }
    if (w == "area") return run_area(t, arg, reply);
    if (w == "trick") {   // (played back)
        int kind = 0, turns = 1, dir = 1;
        double secs = 0;
        if (std::sscanf(arg.c_str(), "%d,%d,%d,%lf", &kind, &turns, &dir, &secs) < 3 || kind < 0 || kind > (int)motion::TrickKind::kSideFlip) { *reply = "?"; return false; }
        motion::Trick tr;
        tr.kind = (motion::TrickKind)kind;
        tr.turns = std::max(1, std::min(turns, 20));
        tr.dir = dir < 0 ? -1 : 1;
        tr.secs = secs;
        tr.points = motion::trick_points(tr.kind, tr.turns);
        if (games_.game() && armed_ == 1) games_.game()->trick(t, tr);
        reply->clear();
        return true;
    }
    if (w == "trigger") {
        reply->clear();
        trigger_ = on;
        if (games_.game()) games_.game()->trigger(on);
        return true;
    }
    if (w == "things") {
        Game* g = games_.game();
        if (!g || !g->has_things()) { *reply = "no mod's things"; return false; }
        g->hide_things(t);
        reply->clear();              // (the game says it)
        return true;
    }
    if (w == "again") {
        Game* g = games_.game();
        if (!g) { *reply = "no game"; return false; }
        g->again(t);
        *reply = std::string(games_.name()) + ": placed again";
        return true;
    }
    if (w == "record") {
        if (maker_.on()) { *reply = "finish or cancel the play area first"; return false; }
        if (recording_) { *reply = "recording"; return true; }
        before_id_ = course_id_;
        recording_ = true;
        if (!playing_) put_away(t);
        *reply = "recording: drop the gates";
        return true;
    }
    if (w == "drop") {
        // Not recording: this drop starts a new course, if it can be dropped at all - a
        // refused drop leaves things as they were. Not with a course out: a button brushed
        // in a race would put the race away (AR Courses > RECORD NEW COURSE does that).
        const bool start = !recording_;
        if (start && !playing_ && !gates_.empty()) { *reply = "racing: record a new course first"; return false; }
        if (playing_) {   // the recording's own course lines say what was dropped
            if (start) run(t, "record", reply);
            *reply = "played";
            return true;
        }
        GateNed g;
        const char* why = "";
        if (!drop_gate(pose(t), arg.empty() ? 0 : std::atof(arg.c_str()), cfg_.gate_size_m, start ? 0 : (int)gates_.size(), &g, &why, ground(t))) {
            *reply = std::string("not dropped: ") + why;
            return false;
        }
        if (start) run(t, "record", reply);
        std::vector<GateNed> all = gates_;
        all.push_back(g);
        set_gates(all, t);
        *reply = "gate " + std::to_string(all.size());
        return true;
    }
    if (w == "undo") {
        if (!recording_) { *reply = "not recording"; return false; }
        if (gates_.empty()) { *reply = "no gate to remove"; return false; }
        if (playing_) { *reply = "played"; return true; }
        std::vector<GateNed> all = gates_;
        all.pop_back();
        set_gates(all, t);
        *reply = "gate " + std::to_string(all.size() + 1) + " removed";
        return true;
    }
    if (w == "finish") {
        if (!recording_) { *reply = "not recording"; return false; }
        recording_ = false;
        if (playing_) { *reply = "played"; return true; }
        if (gates_.empty()) {
            *reply = "nothing recorded";
            if (!before_id_.empty()) { std::string r; select(before_id_, t, &r); }
            return false;
        }
        std::vector<GateNed> all = gates_;
        smooth_headings(&all);
        set_gates(all, t);
        std::vector<Gate> g;
        for (const GateNed& x : gates_) g.push_back(to_gate(geo_, x));
        if (!seeing_.empty()) place_seen(seeing_.back().s.t + 1);
        std::vector<MarkerGeo> mk;
        for (const Marker& m : markers_) {
            MarkerGeo k{ m.id, m.size, 0, 0, -m.c.z, m.q };
            geo_.to_latlon(m.c, &k.lat, &k.lon);
            mk.push_back(k);
        }
        const std::string id = library_.add(g, (int64_t)std::time(nullptr), mk);
        CourseInfo info;
        course_id_ = id;
        course_name_ = !id.empty() && library_.find(id, &info) ? info.name : "NEW COURSE";
        *reply = course_name_ + ": " + std::to_string(gates_.size()) + (gates_.size() == 1 ? " gate" : " gates") +
                 (id.empty() && !library_.dir().empty() ? " (not saved)" : "");
        return true;
    }
    if (w == "cancel") {
        if (!recording_) { *reply = "not recording"; return false; }
        recording_ = false;
        if (playing_) { *reply = "played"; return true; }
        put_away(t);
        std::string r;
        if (!before_id_.empty()) select(before_id_, t, &r);
        *reply = "recording cancelled";
        return true;
    }
    if (w == "race") {
        if (Game* g = course_game(); g && g->in_flight()) g->restart(t);   // (its script is told; the race is started over below)
        if (Game* g = ruling()) {
            g->restart(t);
            *reply = std::string(games_.name()) + ": from the start";
            return true;
        }
        race_.restart();
        *reply = "to gate 1";
        return true;
    }
    if (w == "ghost") {
        ghost_on_ = on;
        *reply = ghost_on_ ? "ghost on" : "ghost off";
        return true;
    }
    *reply = "unknown: " + w;
    return false;
}

bool Session::take_course_change(std::string* id) {
    if (recording_ || course_id_ == kept_id_) return false;
    kept_id_ = *id = course_id_;
    return true;
}

void smooth_headings(std::vector<GateNed>* gates) {
    std::vector<GateNed>& g = *gates;
    const int n = (int)g.size();
    if (n < 2) return;
    std::vector<double> hd(n);
    for (int i = 0; i < n; i++) {
        // The loop's direction at the gate: from the one before to the one after (the
        // tangent of the Catmull-Rom line through them); two gates: first to second.
        const Vec3 d = n == 2 ? g[1].c - g[0].c : g[(i + 1) % n].c - g[(i - 1 + n) % n].c;
        if (std::hypot(d.x, d.y) < 0.5) { hd[i] = g[i].heading; continue; }
        double h = std::atan2(d.y, d.x) / kDeg;
        hd[i] = h < 0 ? h + 360 : h;
    }
    for (int i = 0; i < n; i++) g[i].heading = hd[i];
}

void HudLead::drawn(uint64_t gen, double t) {
    gen_[gen % 16] = gen;
    t_[gen % 16] = t;
    at_vb_[gen % 16] = flips_ ? flip_[(flips_ - 1) % kFlips].v : -1;
}

void HudLead::lit(uint64_t gen, double t) {
    if (gen == last_gen_ && t == last_t_) return;   // the same flip, seen again
    last_gen_ = gen;
    last_t_ = t;
    if (!gen || gen_[gen % 16] != gen) return;
    const double d = t - t_[gen % 16];
    if (d < 0 || d > kMaxS) return;
    got_[at_] = d;
    at_ = (at_ + 1) % kKeep;
    if (n_ < kKeep) n_++;
    if (n_ < 8) return;
    double s[kKeep];
    std::copy(got_, got_ + n_, s);
    std::nth_element(s, s + n_ / 2, s + n_);
    lead_ = s[n_ / 2];
}

void HudLead::lit(uint64_t gen, double t, double vblank) {
    if (!flips_ || vblank > flip_[(flips_ - 1) % kFlips].v + 1e-4) {
        flip_[flips_++ % kFlips] = { vblank, t };
        if (gen && gen != lit_new_ && gen_[gen % 16] == gen && at_vb_[gen % 16] >= 0) {
            lit_new_ = gen;
            after_[after_n_++ % 16] = vblank - at_vb_[gen % 16];
        }
    }
    lit(gen, t);
}

double HudLead::lead(double t) const {
    if (flips_ < 24 || after_n_ < 8) return lead_;
    const int n = (int)std::min<uint64_t>(flips_, kFlips);
    auto at = [&](int back) -> const Flip& { return flip_[(flips_ - 1 - back) % kFlips]; };
    // The screen's period (the median gap) and the pictures' (the least step between two).
    double gap[kFlips], pic = 1e9, young = 1e9;
    int m = 0;
    for (int i = 0; i + 1 < n; i++) {
        gap[m++] = at(i).v - at(i + 1).v;
        const double d = at(i).t - at(i + 1).t;
        if (d > 2e-3) pic = std::min(pic, d);
    }
    std::nth_element(gap, gap + m / 2, gap + m);
    const double flip = gap[m / 2];
    if (pic > 0.05 || flip > 0.05 || flip < 2e-3) return lead_;
    // How old the freshest picture was going up: none goes up younger, and one a whole period
    // older would have been replaced by the next.
    for (int i = 0; i < n; i++) young = std::min(young, at(i).v - at(i).t);
    double a[16];
    const int an = std::min(after_n_, 16);
    std::copy(after_, after_ + an, a);
    std::nth_element(a, a + an / 2, a + an);
    const double when = at(0).v + std::max(1.0, std::round(a[an / 2] / flip)) * flip;
    const double steps = std::floor((when - young - at(0).t) / pic + 0.05);   // (a hair of slack for jitter)
    const double d = at(0).t + std::max(0.0, steps) * pic - t;
    return d < 0 || d > kMaxS ? lead_ : d;
}

bool PictureClock::take(double t, double wall, double* use) {
    if (have_ && (t < newest_ - kStaleS || t > newest_ + (wall - newest_wall_) + kStaleS)) {
        if (stale_since_ < 0) stale_since_ = wall;
        if (wall - stale_since_ < kRestartS) { *use = newest_; return false; }
        newest_ = t;   // wrong all along: the clock started over
        newest_wall_ = wall;
    } else if (!have_ || t > newest_) {
        newest_ = t;
        newest_wall_ = wall;
        have_ = true;
    }
    stale_since_ = -1;
    *use = t;
    return true;
}

CourseNow Session::course_now(double t, const Pose& p) const {
    CourseNow n;
    n.at = &gates_;
    n.name = course_name_;
    n.recording = recording_;
    n.gates = (int)gates_.size();
    n.next = gates_.empty() ? 0 : race_.next_gate() % n.gates + 1;
    if (p.pos && !gates_.empty()) n.dist = norm(gates_[(size_t)(n.next - 1)].c - p.p);
    n.in_lap = race_.in_lap();
    n.lap = race_.lap_number();
    n.laps = (int)flight_laps_.size();
    n.lap_s = race_.lap_time(t);
    n.last_s = race_.last();
    n.best_s = course_best();
    n.have_delta = race_.delta(&n.delta_s);
    return n;
}

void Session::frame(double t, Scene* out) {
    // (the video out for a moment: the last picture's time is held while the rest goes on. That is no other clock)
    if (last_t_ < 0 || t >= last_t_ - 1.0) clock(t);
    if (rec_ && !playing_) std::fprintf(rec_, "F %.4f\n", t);
    events_.clear();
    place_seen(t);
    show_correction(t);
    Pose p = pose(t);
    // (without satellites it goes stale by itself; while the quad is learned the gates would be drawn beside where they are)
    if ((need_ != Need::kNone && need_ != Need::kSats) || learning()) p = Pose();
    // Learned while flying: the race starts from here, not from a lap half counted.
    if (was_learning_ && !learning()) {
        race_.restart();
        notice_ = gates_.empty() || !gates_on_ ? "QUAD LEARNED" : "QUAD LEARNED: RACE ON";
        notice_until_ = t + kFlashS;
    }
    was_learning_ = learning();
    seat_all(t, p);
    // (by the picture: the games that can do with it, and nothing else)
    const bool own = own_course();
    const bool making = maker_.on(), placed = !by_picture_, gates = gates_on_ && placed && !making && !own;   // (an area being made is all there is to do)
    const CourseMates with = mates();
    race_.follow(with.ghost || with.rabbit > 0);
    if (own && race_.in_lap()) race_.restart();
    const bool race_on = placed && !making && !own && (gates_on_ || with.ghost || with.rabbit > 0);   // (the ghost needs its laps)
    // Only where all of it is known: a place alone could be anywhere the last one drifted to.
    const double best_was = race_.has_best() ? race_.best() : 0;
    if (p.pos && p.att && p.north && !recording_ && !learning() && race_on) race_.step(t, p.p, &events_);
    const bool map = placed && (x_.map || area_showing());
    if (map && p.pos) mini_.add(p);
    if (placed && armed_ == 1) lines_.add(p);
    Game* const over = gates_on_ ? course_game() : nullptr;   // (whose words and sounds they are)
    std::vector<CourseEvent> told;
    bool lap = false;
    for (const RaceEvent& e : events_) lap = lap || e.kind == RaceEvent::kLap;
    for (const RaceEvent& e : events_) {
        // (over the line: a lap done, and the next begun with it - heard as the one thing it is)
        if (over) {
            CourseEvent c;
            c.kind = e.kind == RaceEvent::kPass ? CourseEvent::kGate : e.kind == RaceEvent::kLap ? CourseEvent::kLap : CourseEvent::kLapStart;
            c.gate = e.gate + 1;
            c.t = e.t;
            c.lap_s = e.lap_s;
            c.before_s = course_best_ > 0 ? course_best_ : best_was;
            c.best = e.kind == RaceEvent::kLapStart ? !lap : e.best && (course_best_ <= 0 || e.lap_s < course_best_);
            told.push_back(c);
        } else if (e.kind == RaceEvent::kPass) hear(Cue::kPass);
        else if (e.kind == RaceEvent::kLapStart && !lap) hear(Cue::kGo);
        if (e.gate >= 0 && e.gate < (int)scene_.pass_t.size()) {
            scene_.pass_t[e.gate] = e.t;
            scene_.pass_p[e.gate] = p.p;
        }
        if (e.kind != RaceEvent::kLap) continue;
        flight_laps_.push_back(e.lap_s);
        if (!over) {   // (with no game's script to say it: the tests and the tools)
            flash_until_ = t + kFlashS;
            flash_lap_ = e.lap_s;
            // BEST LAP: the course's best, as kept, not only this session's.
            flash_best_ = e.best && (course_best_ <= 0 || e.lap_s < course_best_);
            // (the first lap there ever was is the best too, and not to be made much of)
            hear(flash_best_ && (course_best_ > 0 || race_.laps() > 1) ? Cue::kBest : Cue::kLap);
        }
        if (!course_id_.empty() && (course_best_ <= 0 || e.lap_s < course_best_)) {
            course_best_ = e.lap_s;
            if (cfg_.defer_best) { best_id_ = course_id_; best_wait_ = course_best_; }
            else if (!playing_) library_.set_best(course_id_, course_best_);
        }
    }
    if (games_.game()) games_.game()->set_palette(scene_.pal);
    if (over && !making) over->course(t, course_now(t, p), told);
    play_game(t, p);
    if (games_.game()) {
        cues_ |= games_.game()->take_cues();
        sounds_.take(&games_.game()->sounds());
    }
    if (!out) return;
    out->clear();
    if (signal_on_ && placed) map_.draw(cfg_.lens, p, &out->mesh);   // under the gates
    const bool whole = p.pos && p.att && p.north;
    Pen pen(cfg_.lens, p, scene_.add_alpha, &out->mesh);
    pen.set_stage(out->stage.on && cfg_.lens.kind == Lens::kFisheye ? &out->stage : nullptr);
    if (x_.ceiling_on && !placed) {
        out->ceiling.level = 1;
        std::snprintf(out->ceiling.text, sizeof(out->ceiling.text), "NO CEILING: IT NEEDS A GPS AND A BAROMETER");
    } else if (x_.ceiling_on) {
        if (whole) draw_ceiling(pen, x_.ceiling, scene_);
        if (p.pos || armed_ != 1) ceiling_text(x_.ceiling, armed_ == 1 && -p.p.z > Field::kFlyingM, -p.p.z, &out->ceiling);
    }
    if (home_on_ && placed && home_.known()) {
        build_home(cfg_.lens, p, home_.at() + Vec3{ 0, 0, home_z_ }, scene_, out, home_.none_in_fc());
        // Betaflight's distance, by the GPS. (0 is also what it says with no home - too few
        // satellites when it was armed - and then it is the pose's.)
        if (home_dist_m_ > 0 && std::fabs(t - home_dist_t_) < 2) out->home.dist_m = home_dist_m_;
    }
    if (gates) {
        SceneState st = scene_;
        st.ghost = ghost_on_ && !recording_ && !with.ghost;
        st.line = scene_.line && !recording_;
        st.course = !(over && over->draws_course());
        build_scene(cfg_.lens, p, gates_, race_, t, st, out);
    }
    if (whole && making) draw_area(pen, maker_.area(), true, maker_.crossed(), scene_, foot_);
    else if (whole && t < area_until_) draw_area(pen, area_, false, false, scene_, foot_);
    if (whole && placed && !making && with.lines) lines_.draw(pen, t, with.lines, scene_);
    if (whole && placed && !recording_ && !making) {
        if (with.rabbit > 0) build_mate(pen, race_, t, with.rabbit, scene_.pal.after, scene_, out);
        if (with.ghost) build_mate(pen, race_, t, 0, scene_.pal.text, scene_, out);
    }
    std::string course_flash;
    bool course_good = false;
    if (making) area_text(&out->game);
    else if (const Game* g = games_.game()) {
        if (whole) {
            g->draw(t, pen, scene_);
            g->labels(t, pen, scene_, out);
        }
        g->text(t, home_.known() || armed_ != 1 || by_picture_, &out->game);
        // (over the course: the race's own panel, unless the game has a title of its own; its flash is where a lap's is)
        if (g->on_course()) {
            if (out->game.flash[0]) {
                course_flash = out->game.flash;
                course_good = out->game.good;
                out->game.flash[0] = 0;
            }
            if (recording_ || (!own && !g->speaks(t))) out->game = GameText();
        }
    }
    out->world = out->in_world();   // (the HUD is then drawn for every picture, not 60 times a second)
    if (map && p.pos) draw_map(out, false);

    out->race.no_heading = p.att && !p.north;
    out->race.waiting = out->race.no_heading && armed_ == 1 && ((home_on_ && placed && home_.known()) || (x_.ceiling_on && placed) || (with.lines && placed && lines_.flights()) || map);
    out->race.turning = whole && t < turning_until_ && t > turning_until_ - 2 * kTurnHoldS;   // (or the clock started again)
    out->race.need = need_text(need_, sats_);
    out->race.learning = learning() ? learning_percent() : -1;
    if (t < flash_until_ && !ruling() && !making) {   // (a game has its own to say)
        out->race.flash = (flash_best_ ? "BEST LAP " : "LAP ") + format_time(flash_lap_);
        out->race.flash_best = flash_best_;
    } else if (!course_flash.empty()) {
        out->race.flash = course_flash;
        out->race.flash_best = course_good;
    } else if (t < notice_until_) {
        out->race.flash = notice_;
    }
    if (!gates) return;
    out->race.course = course_name_;
    out->race.laps = flight_laps_;
    if (course_best_ > 0 && (out->race.best_s <= 0 || course_best_ < out->race.best_s)) out->race.best_s = course_best_;
    if (landed_t_ >= 0 && t >= landed_t_ && t < landed_t_ + kSummaryS && armed_ != 1) {
        out->race.summary = summary_;
        out->race.summary.show = true;
        out->race.summary.since = t - landed_t_;
    }
    if (recording_) {
        out->race.show = true;
        out->race.recording = true;
        out->race.gates = (int)gates_.size();
    }
}

bool Session::play(const char* line, double* frame_t) {
    playing_ = true;
    double t = 0, a = 0, b = 0, c = 0, d = 0, e = 0;
    int i = 0, j = 0;
    bool ok = true;
    if (line[0] == 'G' && line[1] == 'A') {
        ok = std::sscanf(line + 2, "%lf %lf %lf %lf %lf %lf", &t, &a, &b, &c, &d, &e) == 6;
        if (ok) ahead(t, a, Quat{ b, c, d, e });
    } else if (line[0] == 'G' && std::sscanf(line + 1, "%lf %lf %lf %lf %lf", &t, &a, &b, &c, &d) == 5) {
        gyro(t, Quat{ a, b, c, d });
    } else if (line[0] == 'U' && std::sscanf(line + 1, "%lf %lf %lf %lf %lf %lf", &t, &a, &b, &c, &d, &e) == 6) {
        accel(t, Vec3{ a, b, c }, d, e);
    } else if (line[0] == 'D' && std::sscanf(line + 1, "%lf %lf %lf %lf %lf %d %lf", &t, &a, &b, &c, &d, &i, &e) == 7) {
        travel(t, a, Vec3{ b, c, d }, i, e);
    } else if (line[0] == 'X') {
        Correction x;
        ok = std::sscanf(line + 1, "%lf %lf %lf %lf %lf %lf %lf %d", &x.t, &x.p.x, &x.p.y, &x.p.z, &x.r.x, &x.r.y, &x.r.z, &i) == 8;
        x.r = x.r * kDeg;
        x.ok = i != 0;
        if (ok) correct(x, epoch_);
    } else if (line[0] == 'N') {
        Sighting s;
        Vec3* r = s.ray;
        ok = std::sscanf(line + 1, "%lf %d %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf", &s.t, &s.id, &r[0].x, &r[0].y, &r[0].z,
                         &r[1].x, &r[1].y, &r[1].z, &r[2].x, &r[2].y, &r[2].z, &r[3].x, &r[3].y, &r[3].z) == 14;
        if (ok) sighted(s);
    } else if (line[0] == 'K' && line[1] == 'M') {
        Marker m;
        ok = std::sscanf(line + 2, "%d %lf %lf %lf %lf %lf %lf %lf %lf", &m.id, &m.size, &m.c.x, &m.c.y, &m.c.z, &m.q.w, &m.q.x, &m.q.y, &m.q.z) == 9 && sane(m.q);
        m.c.z = -m.c.z;
        if (ok) markers_.push_back(m);
    } else if (line[0] == 'Z' && std::sscanf(line + 1, "%lf", &t) == 1) {
        gyro_reset(t);
    } else if (line[0] == 'J' && std::sscanf(line + 1, "%lf", &t) == 1) {
        gyro_gap(t);
    } else if (line[0] == 'A' && std::sscanf(line + 1, "%lf %lf %lf %lf", &t, &a, &b, &c) == 4) {
        fc_attitude(t, a, b, c);
    } else if (line[0] == 'P' && std::sscanf(line + 1, "%lf %lf %lf %d %d %lf %lf %lf", &t, &a, &b, &i, &j, &c, &d, &e) >= 7) {
        gps_ned(t, Vec3{ a, b, 0 }, i, j, c, d, e);
    } else if (line[0] == 'E' && std::sscanf(line + 1, "%lf %d", &t, &i) == 2) {
        set_exact_times(t, i != 0);
    } else if (line[0] == 'T' && std::sscanf(line + 1, "%lf %d", &t, &i) == 2) {
        set_stand_in(t, i != 0);
    } else if (line[0] == 'W' && std::sscanf(line + 1, "%lf %d", &t, &i) == 2) {
        set_need(t, (Need)i, 0);
    } else if (line[0] == 'Q' && std::sscanf(line + 1, "%lf %lf", &t, &a) == 2) {
        gps_height(t, a);
    } else if (line[0] == 'L' && line[1] == 'B') {
        ok = std::sscanf(line + 2, "%lf %d", &t, &i) == 2;
        if (ok) set_baro(t, i != 0);
    } else if (line[0] == 'L' && line[1] == 'G') {
        ok = std::sscanf(line + 2, "%lf %lf", &t, &a) == 2 && a > 0;
        if (ok) set_gps_delay(t, a);
    } else if (line[0] == 'L' && line[1] == 'F') {
        ok = std::sscanf(line + 2, "%lf %lf", &t, &a) == 2 && a >= 0;
        if (ok) set_fc_delay(t, a);
    } else if (line[0] == 'L' && std::sscanf(line + 1, "%lf %n", &t, &i) >= 1) {
        Learned l;
        ok = l.parse(line + 1 + i);
        if (ok && !learns()) set_learned(t, l);   // (learning again from what was recorded: not what was found then)
    } else if (line[0] == 'V') {
        Quat q;
        double hf = 0;
        float sw[kSwimN];
        int at = 0, n = 0;
        ok = std::sscanf(line + 1, "%lf %lf %lf %lf %lf %lf %d %lf %d%n", &t, &a, &q.w, &q.x, &q.y, &q.z, &i, &hf, &n, &at) >= 9;
        const char* h = line + 1 + at;
        for (int k = 0; ok && k < n; k++) {
            float x = 0;
            int len = 0;
            ok = std::sscanf(h, "%f%n", &x, &len) >= 1 && n == kSwimN;
            if (ok) sw[k] = x;
            h += len;
        }
        if (ok) seen(t, a, q, i, hf * pic_share_, n ? sw : nullptr);
    } else if (line[0] == 'Y') {
        i = -1;
        if (std::sscanf(line + 1, "%lf %lf %d", &t, &a, &i) >= 2) signal(t, a, i);
        else if (std::strstr(line, "lost") && std::sscanf(line + 1, "%lf", &t) == 1) signal_lost(t);
        else ok = false;
    } else if (line[0] == 'H' && std::sscanf(line + 1, "%lf %lf %lf", &t, &a, &b) == 3) {
        height(t, a, b);
    } else if (line[0] == 'R' && std::sscanf(line + 1, "%lf %d", &t, &i) == 2) {
        set_armed(t, i != 0);
    } else if (line[0] == 'M' && std::sscanf(line + 1, "%lf %d", &t, &i) == 2) {
        set_compass(t, i != 0);
    } else if (line[0] == 'K' && line[1] == 'C' && std::sscanf(line + 2, "%lf", &t) == 1) {
        set_gates({}, t);
    } else if (line[0] == 'K' && line[1] == 'A') {
        Area g;
        const char* h = line + 2;
        int len = 0;
        ok = std::sscanf(h, "%lf%n", &t, &len) >= 1;
        for (h += len; ok && g.n < Area::kMax && std::sscanf(h, "%lf %lf %lf%n", &a, &b, &c, &len) >= 3; h += len) g.c[g.n++] = { a, b, -c };
        if (ok) set_area(g, t);
    } else if (line[0] == 'K' && std::sscanf(line + 1, "%lf %lf %lf %lf %lf %lf", &a, &b, &c, &d, &e, &t) >= 5) {
        GateNed g;
        g.over = t > 0 ? t : 0;
        g.c = { a, b, -c };
        g.heading = d;
        g.size = e;
        std::vector<GateNed> all = gates_;
        all.push_back(g);
        set_gates(all, t);
    } else if (line[0] == 'C' && std::sscanf(line + 1, "%lf %n", &t, &i) >= 1) {
        std::string cmd = line + 1 + i, reply;
        while (!cmd.empty() && (cmd.back() == '\n' || cmd.back() == '\r')) cmd.pop_back();
        command(t, cmd, &reply);
    } else if (line[0] == 'S' && std::sscanf(line + 1, "%lf %d %n", &t, &i, &j) >= 2) {
        uint8_t b[64];
        int n = 0;
        for (const char* h = line + 1 + j; n < 64 && std::isxdigit((unsigned char)h[0]) && std::isxdigit((unsigned char)h[1]); h += 2)
            b[n++] = (uint8_t)std::strtol(std::string(h, 2).c_str(), nullptr, 16);
        fc_answer(t, i, b, n);
    } else if (line[0] == 'O' && line[1] == 'S') {
        VioState s;
        int on = 0, end = 0;
        ok = std::sscanf(line + 2, "%lf %d %d %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %d%n",
                         &s.t, &i, &on, &s.q.w, &s.q.x, &s.q.y, &s.q.z, &s.p.x, &s.p.y, &s.p.z, &s.v.x, &s.v.y, &s.v.z, &s.bg.x, &s.bg.y, &s.bg.z,
                         &s.ba.x, &s.ba.y, &s.ba.z, &s.cam.w, &s.cam.x, &s.cam.y, &s.cam.z, &s.late, &s.sd_v, &s.sd_p, &s.points, &end) == 27;
        GroundPlane& g = s.ground;
        g.ok = ok && std::sscanf(line + 2 + end, "%lf %lf %lf %lf %lf", &g.z, &g.a, &g.b, &g.x, &g.y) == 5;
        s.ok = on != 0;
        s.placed = on >= 2;
        s.north = on != 3;
        if (ok) vio(s, i);
    } else if (line[0] == 'O' && std::sscanf(line + 1, "%lf %d", &t, &i) == 2) {
        set_together(t, i == 2);
        set_by_picture(t, i == 1);
    } else if (line[0] == 'F' && std::sscanf(line + 1, "%lf", &t) == 1) {
        if (frame_t) *frame_t = t;
    } else {
        ok = false;
    }
    playing_ = false;
    return ok;
}

}  // namespace ar
