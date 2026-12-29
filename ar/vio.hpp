#pragma once
// Where the camera is: from the flight controller's gyro and accelerometer and the picture, and the
// GPS and barometer if the quad has them. First without:
//
// The two are summed up into a turn, a speed and a place, which on their own are metres off
// within seconds. The picture says how the camera moved past what it sees, but not how far: a
// small step past something near looks the same as a big one past something far. Together they
// say all of it - the accelerometer gives the metres - but for one thing: nothing says where
// it was to begin with, so the place wanders slowly, and the heading, and no error made is
// ever undone. Everything is measured from where the quad stood when it was armed: north is the
// way its nose pointed, and zero is the ground there.
//
// The filter is the well-known one of Mourikis and Roumeliotis (a "multi-state constraint
// Kalman filter", 2007): beside the state now it keeps the camera's place and turn at the last
// few pictures. A corner followed through them is one point of the still world: whatever place
// that point had, the pictures' places must fit together, and that is taken as a measurement.
// The points themselves are not kept. The errors are written the invariant way (Barrau and
// Bonnabel): so the filter does not believe it has learned its heading or its place.
// Besides that:
//   - standing still before take-off sets the level, the gyro's offset and, in part, the
//     accelerometer's;
//   - the air slows a quad by about as much as it goes through it (drag): a weak word on its
//     speed, with the wind and the drag themselves found while flying. It holds the metres.
// Taking the ground for flat where the quad stood was tried too: over fields with trees and slopes it
// made every distance a third too short, so it is not. With a GPS the ground is one loose plane, found
// while flying (VioConfig::plane): that betters the height and the level.
//
// With corners given to it exactly it is right to 5 cm over half a minute (a made-up flight): what
// is left is how well corners are followed in a small, compressed picture, and 50 to 75 samples a
// second. Holding each corner to how it first looked instead of to the picture before did not
// better the recorded flights, so it is not done.
//
// Against the GPS and the picture-only path of three recorded flights of a 5" quad, up to 14 m/s
// (docs/ar-gates.md): about 2 m off over 5 s, 2 to 4 m over 10 s, 7 to 9 m over 40 s, and
// distances right to 3 %. Good for what is put up ahead and flown through soon; not for what must stay
// where it is all flight.
//
// With a GPS and a barometer (told()) it is the same filter: a fix, or a height, is one more word on
// the place between the two pictures about its time, and the GPS's speed one on the way between them.
// They hold what wanders - the place, the heading - and the picture and the samples smooth what jumps
// about. It is turned to north and moved to where the GPS has it once that is known (place()), or
// begun from there in the air (begin()); without fixes for a while it goes on as if there had
// never been any. A printed marker (known()) sets it right, and says how far off the GPS is that day.
//
// No thread, no clock, and one picture kept.
#include <cmath>
#include <cstdint>
#include <vector>

#include "ar/geom.hpp"
#include "ar/ground.hpp"
#include "ar/lens.hpp"
#include "ar/patch.hpp"
#include "ar/marker.hpp"

namespace ar {

struct VioConfig {
    double px = 0.7;                // how well a corner is followed, pixels of the tracked picture
    // The flight controller's gyro and accelerometer, as noise (per root second) and as how fast
    // their offsets change. Far more than the chips' own: 50 to 75 samples a second of something
    // that shakes, a few milliseconds off.
    double gyro_dps = 0.25;
    double acc = 0.2;               // m/s2
    double gyro_walk_dps = 0.01;
    double acc_walk = 0.02;
    double acc_scale = 0.02;        // and this share of what it reads
    // A quad's propellers push along its own up axis; what pushes it sideways is the air. So the
    // accelerometer's sideways reading is its speed through the air times drag (1/s; 0: not used).
    // The wind, and how far off the drag is, are found while flying.
    double drag = 0.3;              // what three flights of a 5" quad gave, whatever it began from
    double drag_sd = 0.4;           // a share of it
    double drag_read = 1.2;         // how well it holds from one moment to the next, m/s2
    double wind_sd = 2.0;           // m/s
    double wind_walk = 0.15;        // and how fast it changes, per root second
    // How far off what is known of the quad may be: found while flying.
    double mount_sd_deg = 1.5;      // the camera on the airframe: to the side and round its own axis,
    double tilt_sd_deg = 1.5;       // and up
    double late_sd_s = 0.008;
    // The sensor is read row by row, the last this much after the first: in a turn each row looks
    // another way. Set right with the gyro.
    double readout_s = 0.008;
    double lens_sd = 0.0005;        // a share of its width. Known well, or it is found too narrow by a hundredth or two
                                    // (the following of corners leans that way), and the heading turns with every lap
    // What a GPS and a barometer say, when there are any (told()). A receiver is off for
    // seconds on end, not anew with each fix, and a barometer likewise: ten a second that all lean
    // the same way are not ten words, and each counts for less than it is good for. (Two flights
    // against a reference made from their video: half or twice as much changed little.)
    double gps_m = 1.0;             // its place,
    double gps_ms = 0.6;            // its speed,
    double baro_m = 4.0;            // and the height
    double swing_m = 1.0;           // how far a day's fixes swing about where that day has things, for swing_s
    double swing_s = 2.0;
    double keep_px = 1.5;           // a picture is kept beside the newest if the view moved more than this since the one before
    int max_points = 30;            // taken from each picture, the longest followed
    double gate = 1.0;              // of the 95 % bound
    // The ground as one plane for the whole field, its height under the quad and its two slopes found while
    // flying; the corners that lie on it are held to it, loosely. Only outdoors and with a GPS: without, and
    // in a room, it made the place worse. 0: off, 1: on, 2: found, but nothing learned from it (tools/ground-study).
    // (Of the figures tried on six flights the best on these, and as good on two others. A plane that
    // follows the ground as it goes up and down gained nothing.)
    int plane = 0;
    bool find_north = true;         // the heading it is placed with is a guess till the way flown says (doubt_north)
    double plane_m = 1.0;           // how far the ground is from flat about it,
    double plane_far = 0.05;        // and this share of how far off it is seen
    double plane_walk = 0.005;      // how its height changes along the way, m per root metre,
    double plane_lean = 0.0005;     // and its slopes
    double plane_sure = 1.0;        // only corners whose height the pictures alone know this well, m,
    double plane_reach = 40;        // this near, m,
    double plane_down = 0.12;       // and seen so far below level (sine)
    double plane_baro_m = 6.0;      // baro_m, with it
    // For a small quad in a room (0: not used). Set by indoors():
    double tag_px = 1.0;            // how well a printed marker's corner is read, pixels of the tracked picture
    double bump_g = 0;              // it reads this much, or
    double bump_dps = 0;            // turns this fast: it hit something. What the samples add up to says nothing then; the attitude
                                    // is the flight controller's, and the speed is found anew
    double room_ms = 0;             // about how fast one flies in there, m/s: not much of a word, but what holds it when little is seen
    double room_m = 0;              // the ceiling, metres above where it stood, at the most: it is between the two. (It may have
                                    // stood on a table: the floor taken 0.7 m too high, the recorded flights kept their way, 0.7 m up)
    double px_least = 0;            // px is what the corners are found to be off by, times px_times: between this and px
    double px_times = 4;
    double room_far = 0;            // how far most of what it sees is, m,
    double room_far_sd = 0.6;       // give or take this share: how fast it goes by the corners alone, and that it does not
    double room_far_s = 0.3;        // and stays that far off for so long, s
    bool remember = false;          // corners are remembered, and known again when they are back in the picture: it then goes back
                                    // to where it was, where it would wander on by what the samples and the pictures add up to
    double acc_run = 0;             // what the accelerometer reads otherwise once the motors run, m/s2
    // In a room, at a metre or so a second: nothing blows, so what the accelerometer reads sideways is
    // its speed; the pictures are kept farther apart, for the way between them to say something;
    // and a corner's word counts for less, as so slow a flight has many pictures of each. (Made-up
    // rooms, tools/test/ar_indoor_test: with the figures above a metre was found to be two.)
    VioConfig indoors() const {
        VioConfig c = *this;
        c.px = 6.0;
        c.keep_px = 8;
        c.wind_sd = 0.1;
        c.wind_walk = 0.01;
        c.plane = 0;
        c.bump_g = 3.0;
        c.bump_dps = 600;
        c.room_ms = 2.0;
        c.room_m = 4.0;
        c.room_far = 2.5;
        c.room_far_sd = 0.6;
        c.room_far_s = 0.3;
        c.px_least = 2.0;
        c.px_times = 4.0;
        c.acc_run = 0.7;
        c.remember = true;
        return c;
    }
};

// The state at one moment.
struct VioState {
    double t = -1e18;
    Quat q;                         // world from the airframe (forward, right, down)
    Vec3 p, v;                      // metres and m/s from the start: ahead, right, down
    Vec3 bg, ba;                    // the offsets, rad/s and m/s2
    double sd_v = 0, sd_p = 0;      // how sure it is of its speed and its place, each way
    Quat cam;                       // the camera on the airframe, as found so far,
    double late = 0;                // and how much after its stamp a picture was taken, s
    int points = 0;                 // corners that agreed lately
    bool placed = false;            // north is north, and the place and height those of the GPS and the barometer
    bool north = true;              // placed: its heading is known (false: only guessed yet, Vio::doubt_north)
    bool sure = false;              // and that by the way flown since, or carried over from when it was
    bool ok = false;
    GroundPlane ground;             // where it has the ground (VioConfig::plane)
};

// The samples summed on from a state to a time after it; what is drawn is this.
struct ImuSample { double t; Vec3 w, a; };   // rad/s and m/s2, forward right down
// MSP_RAW_IMU as an answer has it (its axes forward, left, up), come at t; one: its counts at 1 g.
ImuSample imu_sample(double t, const int16_t acc[3], double one, int16_t gx, int16_t gy, int16_t gz);
VioState vio_carry(VioState s, const std::vector<ImuSample>& imu, double t);

class Vio {
public:
    static constexpr int kClones = 11;
    static constexpr int kPoints = 90;

    void configure(const VioConfig& c) { cfg_ = c; }
    // How the camera sits, taken at start().
    void set_mount(const Quat& body_from_cam) { given_ = body_from_cam; }
    void reset();
    // The quad stands still, armed or about to be: this is the start. False: it was not still.
    bool start(double t);
    bool running() const { return ok_; }
    bool flown() const { return flown_; }    // it has left where it stood at start()
    void imu(const ImuSample& s);
    double newest() const { return imu_.empty() ? -1e18 : imu_.back().t; }
    // The flight controller's own attitude, degrees (as PoseFilter::fc_attitude). Used only to go on
    // after a gap: the video gone for a moment, and the samples that come with it.
    void attitude(double t, double roll, double pitch, double heading);
    // A fix or a height at t: put to use with the pictures about it, once placed().
    struct Told { double t; bool height; Vec3 p, v; double noise; };
    void told(const Told& x);
    // Seen in the picture given next (GroundTracker::known): it is where that says; and by as much as
    // the fixes are off then, they are taken to be for the rest of the flight, more or less.
    void known(const std::vector<Known>& k, double day_m) { next_ = k; day_m_ = day_m; }
    int marked() const { return marked_; }
    // Where the world is: turned by yaw (radians) and then moved by off, so sure of both. From then on
    // north is north. Can be told at any time; what was found before is kept.
    void place(double yaw, const Vec3& off, double yaw_sd, double sd);
    bool placed() const { return placed_; }
    // The heading placed with is a guess: a compass's, or none at all. From here on the fixes do not steer it (held
    // to a wrong heading by 8 degrees they drag the world round for a quarter of a minute, and bend the way flown
    // with it): it goes by the picture and the samples, and the way it finds it flew is laid on the way the
    // fixes went. The angle between the two is the heading's fault, put right at once (find_north).
    void doubt_north() { north_ = sure_ = false; way_.clear(); }
    void trust_north() { north_ = sure_ = true; way_.clear(); }
    bool north() const { return north_; }
    // Begun in the air, from a pose found another way (world from camera); north: its heading is known, no guess.
    bool begin(double t, const Quat& q, const Vec3& p, const Vec3& v, bool north = true);
    // Fixes in a row far from where it has itself.
    int astray() const { return astray_; }
    // A picture (as GroundTracker::step), its samples given already. False: lost, or not started.
    // After a gap it goes on from where it was, its speed not known at first (VioState::sd_v).
    bool step(const uint8_t* grey, const uint8_t* mask, int w, int h, const Lens& lens, double t);
    VioState state() const;

    // Where a picture's time went, summed since reset_cost(): microseconds, and how many pictures.
    struct Cost { double imu = 0, pyramid = 0, follow = 0, fit = 0, corners = 0; int pictures = 0; };
    const Cost& cost() const { return cost_; }
    void reset_cost() { cost_ = Cost(); }
    // The ground's plane as it is found, trusted or not: its height (NED z) under the camera, its slopes, how
    // sure of it over the ground; the corners held to it so far, and those that lay elsewhere.
    struct Plane { double z = 0, a = 0, b = 0, sd = 0; int on = 0, off = 0; };
    Plane plane() const { return { gz_, ga_, gb_, plane_sd(), on_, not_on_ }; }
    // The corners looked at for it in the last picture, where the pictures alone have them.
    struct Placed { Vec3 x; double sd = 0, dist = 0; bool on = false; };
    const std::vector<Placed>& corners_placed() const { return seen_; }

    int followed() const { return followed_; }
    int used() const { return used_; }
    int refused() const { return refused_; }
    int bumps() const { return bumps_; }     // times it hit something
    int remembered() const { return (int)spots_.size(); }   // corners (VioConfig::remember),
    int known_again() const { return again_; }              // and times they put it right
    // Printed markers in a room, on its walls or anywhere, for a quad that goes by the picture: seen in the
    // picture given next, all of them size metres across. What the picture and the samples add up to wanders;
    // a marker stays. Nothing about it is told but its size: where it hangs, and how, is one more thing that
    // is found while flying, along with the quad's own place and with how unsure the one is by the other
    // (a small flat square hardly says which way it leans). So the place wanders from one new marker to
    // the next, and not among those seen before. Found anew each flight; each number once in a room.
    static constexpr double kTagM = 0.167;            // the black square's side, on A4
    static constexpr int kTags = 10;                  // so many kept: another, and the one not seen for longest goes
    void seen(const std::vector<Sighting>& s, double size) { sights_ = s; tag_m_ = size; }
    int tags() const { return (int)tag_.size(); }
    int tagged() const { return tagged_; }   // pictures a printed marker in the room set it right in,
    int retagged() const { return retagged_; }   // and times it had to be put back by one from farther off than it thought
    // As found so far.
    Quat mount() const { return mount_; }
    double late() const { return late_; }
    double wide() const { return std::exp(wide_); }
    double drag() const { return cfg_.drag * std::exp(drag_); }
    Vec3 wind() const { return wind_; }

private:
    // turn, place, speed, the gyro's offset, the accelerometer's; how the camera sits on the
    // airframe, how late its pictures are against the samples, how wide the lens is (its log);
    // the wind along the ground, and the drag (its log)
    static constexpr int kCore = 26, kPlane = 23, kMount = 15, kLate = 18, kWide = 19, kWind = 20, kDrag = 22;
    static constexpr int kMax = kCore + 6 * (kTags + kClones);
    struct Clone { double t; double R[9]; Vec3 p; };  // world from camera
    struct TagAt { int id; double size; double R[9]; Vec3 c; double t; };   // world from it, as Marker has it; and last seen
    struct Track {
        bool live = false, only = false;              // only: to be remembered, and not gone by
        float u = 0, v = 0;
        int n = 0;                                    // pictures seen in, of those kept
        int8_t at[kClones];                           // which
        Vec3 ray[kClones];                            // and where: the camera's axes, unit
        double depth = 0;                             // from the newest, as last worked out (0: not)
    };
    double& P(int i, int j) { return P_[i * kMax + j]; }
    // The state: the core, the markers in the room, the pictures.
    int base() const { return kCore + 6 * (int)tag_.size(); }
    int dim() const { return base() + 6 * (int)cl_.size(); }
    void propagate(double t);
    void step_imu(const ImuSample& a, const ImuSample& b, double dt);
    Vec3 turning() const;
    void clone(double t);
    void drop_clone(int k);
    bool use(Track& a, double* dx);      // one corner's word; its share added to dx
    bool triangulate(const Track& a, Vec3* x) const;
    bool fuse(int m, double* H, double* r, double var, double bound, double* dx);
    void apply(const double* dx);
    bool on_ground(const Vec3& x, const double (*Hf)[3], int m, double* sp);
    void settle(const Track& a, double sig, double sp, Vec3* at) const;
    void still_update();
    void use_told();
    void find_north(const Told& x, const Vec3& at, const Vec3& go);
    void use_known(double t);
    void use_tags(double t);
    bool see_tag(const Sighting& s, double bound);
    void new_tag(const Marker& m);
    void drop_tag(int i);
    void sds(double yaw_sd);
    void unsure(double yaw_sd, double sd);
    void lever(const double th[3]);
    void drag_update();
    void room_update(double dt);
    bool bumped(double from, double to) const;
    void see_speed(double dt);
    double px() const { return cfg_.px_least > 0 && px_ > 0 ? std::min(cfg_.px, std::max(cfg_.px_least, px_ * cfg_.px_times)) : cfg_.px; }
    void find_corners(const uint8_t* mask);
    // A corner remembered: where it is, and how it looked from where: so many points each way about it, on a square facing
    // whoever saw it. Looked for again as that square would be seen from where it is now.
    static constexpr int kSpots = 200, kSide = 7, kDots = kSide * kSide;
    struct Spot { Vec3 x, from, e1, e2; double sd, t; float look[kDots]; int hits = 0, missed = 0; };
    struct Fresh { const Track* a; Vec3 x; double sd; };   // one worked out in this picture
    struct Again { Spot* s; Vec3 ray; double dist; };      // one found again in it
    void keep(const Track& a, const Vec3& x, const double (*Hf)[3], const double* r, int m);
    void remember(const Grey& im, const Fresh& f, const double* R, const Vec3& from, double t);
    bool find(const Spot& s, const Clone& c, double* u, double* v, bool* looked) const;
    void again(const uint8_t* mask, const Vec3& wc, double t);
    std::vector<Spot> spots_;
    std::vector<Fresh> fresh_;
    double again_t_ = -1e18;
    int again_ = 0;
    void lose();

    VioConfig cfg_;
    Quat given_ = camera_mount(25.0), mount_ = given_;
    double late_ = 0, wide_ = 0, drag_ = 0;
    Vec3 wind_;
    Lens lens_;
    bool ok_ = false, flown_ = false, placed_ = false;
    Vec3 stood_{ 0, 0, -0.1 };                        // where it stands before it has left it
    std::vector<Told> told_;
    std::vector<Known> next_;
    double day_m_ = 2, mark_t_ = -1e18;
    int marked_ = 0;
    Vec3 day_;                                         // how far off the fixes and heights are, by the markers,
    double day_var_[2] = { -1, -1 }, day_t_[2] = {};   // how sure (place, height; m^2, below 0: none seen yet), since when
    int astray_ = 0;
    // The heading not known yet: where the fixes and it have the quad, and how fast, over the last kWayS.
    struct Way { double t, wp, wv; Vec3 u, g, uv, gv; };
    static constexpr double kWayS = 12, kNorthDeg = 5;   // found once it is this sure
    std::vector<Way> way_;
    bool north_ = true, sure_ = false;
    double t_ = -1e18;
    double R_[9];
    Vec3 p_, v_, bg_, ba_;
    std::vector<double> P_ = std::vector<double>((size_t)kMax * kMax, 0.0);
    std::vector<double> hp_, work_;
    std::vector<Clone> cl_;
    std::vector<ImuSample> imu_;
    Track tr_[kPoints];
    Pyr last_, now_;
    bool have_ = false;
    int followed_ = 0, used_ = 0, refused_ = 0, bad_ = 0;
    double lv_t_ = -1e18, lv_r_ = 0, lv_p_ = 0, lv_h_ = 0;   // its newest attitude,
    double off_ = 0;                                  // and how far our heading is from its
    bool resume(double t);
    // The ground: z = gz + ga (x - at.x) + gb (y - at.y).
    static constexpr double kFixGoneS = 3.0;          // no fix for this long: nothing learned from it
    static constexpr double kTurnedDeg = 5.0, kTurnedS = 2.0;   // the heading put right by so much in about this long: found anew
    double gz_ = 0, ga_ = 0, gb_ = 0;
    Vec3 gat_;
    int on_ = 0, not_on_ = 0, lost_plane_ = 0;
    std::vector<Placed> seen_;
    double fix_t_ = -1e18, turned_ = 0;               // the last fix; and how much the heading was put right lately
    double on_lately_ = 0, off_lately_ = 0, new_t_ = -1e18, on_t_ = -1e18;
    int on_since_ = 0;                                // corners on it since it was found (anew, at new_t_)
    bool trust_ = false;
    bool plane_on() const { return cfg_.plane && placed_ && t_ - fix_t_ < kFixGoneS; }
    double plane_sd() const;
    void move_plane();
    void new_plane(double z, double sd);
    void see_plane(int on, int off, double dt);
    std::vector<double> agree_;                       // how far off the corners were with this picture, px,
    double px_ = 0;                                   // and lately (0: not known yet)
    int bumps_ = 0, tagged_ = 0, retagged_ = 0, untagged_ = 0;
    std::vector<TagAt> tag_;
    std::vector<Sighting> sights_;
    double tag_m_ = kTagM;
    std::vector<std::vector<SeenFrom>> new_;          // seen, and not placed yet: one to a marker
    struct Move { Vec3 was, now; };                   // a corner's direction in the last picture and in this one, the world's axes
    std::vector<Move> ways_;
    double flow_ = 0;                                 // how far the corners moved, median
    uint32_t phase_ = 0;
    Cost cost_;
};

// The samples and the attitude that came since the last picture handed over, and what is known
// of the quad: what a picture's step needs besides the picture.
struct VioFeed {
    std::vector<ImuSample> imu;
    struct Level { double t, roll, pitch, heading; };
    std::vector<Level> level;
    bool armed = false;
    bool fresh = false;              // from the beginning: another quad, or another clock
    Quat mount = camera_mount(25.0);
    bool mount_known = false, lens_known = false;
    bool indoors = false;            // taken up when it begins again
    // With a GPS: what it and the barometer said, and the pose they give by themselves at this picture
    // (world from camera), to be placed by and begun from.
    std::vector<Vio::Told> told;
    std::vector<Known> known;    // a marker's corners in this picture
    std::vector<Sighting> seen;  // indoors: the printed markers read in it (Vio::seen),
    double tag_m = Vio::kTagM;   // and how large they are
    double day_m = 2;
    bool have_pose = false;
    bool north = true;           // that pose knows north, or thinks so
    bool sure = false;           // and does: held by the camera's gyro since the tracker last found it
    Quat q;
    Vec3 p, v;
};

// That tracker over one flight after another: begun again whenever the quad stands still before
// it is armed, and never in the air.
class VioFlight {
public:
    enum Word { kOk = 0, kStill = 1, kLost = 2 };   // still: it has to stand still before it is armed
    static constexpr double kAgainS = 3.0;          // standing, it begins again this often
    static constexpr double kGraceS = 4.0;          // disarmed, this long before it asks for it
    struct Out { VioState s; int flight = 0; Word word = kOk; };   // flight: one more at each beginning
    void configure(const VioConfig& c) { cfg_ = c; }
    Out step(const VioFeed& f, const uint8_t* grey, const uint8_t* mask, int w, int h, const Lens& lens, double t);
    const Vio& vio() const { return v_; }
    void reset_cost() { v_.reset_cost(); }

private:
    Vio v_;
    VioConfig cfg_;
    int flight_ = 0;
    bool armed_ = false;
    // A picture the samples have not caught up with: looked at when the next one comes.
    struct Kept { bool have = false; std::vector<uint8_t> grey, mask; int w = 0, h = 0; Lens lens; double t = 0; std::vector<Known> known; std::vector<Sighting> seen; } kept_;
    void look(const uint8_t* grey, const uint8_t* mask, int w, int h, const Lens& lens, double t, const std::vector<Sighting>& seen);
    double tag_m_ = Vio::kTagM;
    Word why_ = kOk;                 // armed: why there is nothing of it
    double start_t_ = -1e18, down_t_ = -1e18;
};

}  // namespace ar
