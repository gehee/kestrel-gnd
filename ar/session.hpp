#pragma once
// The AR gates as one thing to drive: the inputs as they arrive, a scene per picture.
// The goggles feed it from the radio (the camera's gyro, the flight controller's MSP
// answers); the replay tool feeds it a recording. No clocks, threads or drawing here:
// every call carries its time, seconds on the air unit's clock.
//
// After g3ar (github.com/hambats/g3ar, MIT), AR gates in the DJI Goggles 3: its race
// rules, its slow pull of the gyro's heading to north and its gate drop are followed here.
//
// Recording (.kar, text, one line each, times in seconds):
//   # kar 1                          the format
//   G t w x y z                      the gyro's orientation (motion/imu_stream)
//   Z t                              the gyro started over
//   J t                              gyro samples lost before t: the turn over them is not known
//   D t1 t2 x y z used parallax      the direction of travel seen between the pictures at t1 and t2
//                                    (ar/flow: camera axes of the first; points agreeing; their move, degrees)
//   U t x y z n g2                   the accelerometer summed up to t (motion/imu_stream: m/s in the
//                                    gyro's start frame, samples so far, their squared size summed, g)
//   A t roll pitch heading           MSP_ATTITUDE, degrees
//   P t north east fix sats speed course pdop   a GPS fix, metres from the first, m/s, degrees; pdop: the
//                                    receiver's own figure for how good it is (0, or missing: not said)
//   H t alt vario                    MSP_ALTITUDE, m and m/s up
//   Q t alt                          the GPS's altitude, m up from the first fix's (whole metres)
//   B t ax ay az gx gy gz            MSP_RAW_IMU, the flight controller's accelerometer and gyro as sent
//   X t x y z rx ry rz ok            the correction found in the picture at t (ar/ground): m, NED; degrees
//   N t id x y z (four times)        a marker seen (ar/marker): its corners' directions, camera axes
//   KM id size x y up w x y z        a marker's place, m, and how it stands
//   I t wx wy wz ax ay az            a camera IMU sample: rad/s and g, camera axes (with ar_record_imu)
//   S t cmd hex                      a flight controller answer as the air unit stamped it (its clock), from the
//                                    video's SEI: MSP command and payload, a GPS answer's latitude and
//                                    longitude blanked
//   E t 0|1                          the A, P and H lines are stamped as the answers arrived, as the air unit
//                                    stamped them
//   T t 0|1                          the G lines are the camera's gyro's, the flight controller's (ar/fc_gyro)
//   Y t left [warn]                  the video link: dB it had left (gnd::link_left_db), the HUD's link warning
//                                    (0 none, 1 amber, 2 red); "Y t lost": it went, or the picture froze
//   LB t 0|1                         heights from the barometer (1, as when it is not said), or from the GPS alone
//   LG t s                           how old a GPS fix is when it is stamped, set for this quad (not said: PoseConfig's)
//   LF t s                           the same of Betaflight's attitude and height
//   L t quad ...                     what is known of this quad (ar/calib: Learned::text)
//   V t1 t2 w x y z used hfov n s..  the turn seen between two pictures, the lens taken this wide, and how each of
//                                    n lenses swims (ar/flow; n 0: not said)
//   W t n                            what is missing (ar/status: Need; 0 nothing)
//   R t 0|1                          disarmed, armed
//   M t 0|1                          the flight controller has no compass, has one
//   KC t                             the course changed; its gates follow:
//   K north east height heading size [over]
//                                    height by the take-off's; over: over the ground under it, if that was known
//   C t command                      a command (drop, clear, race, ghost, area ...)
//   KA t [north east height]...      the play area's corners; none: there is none
//   F t                              a picture was drawn at t
//   O t 0|1|2                        by GPS and barometer (0), by the picture (1; ar/vio), by them all (2)
//   OS t flight ok q(4) p(3) v(3) bg(3) ba(3) cam(4) late sd_v sd_p points
//                                    and with 1 or 2: where the airframe was at t; with 1, metres from
//                                    where it stood, ahead (its nose there), right and down. ok 2: placed
//                                    then, if it knows the ground well enough to stand something on: z a b n e, the
//                                    ground's height down at n, e, and its slopes north and east (geom.hpp: GroundPlane)
// Positions are metres from the first fix, never latitude and longitude: a recording
// can be shared without saying where it was flown.
#include <cstdio>
#include <string>
#include <vector>

#include "ar/area.hpp"
#include "ar/calib.hpp"
#include "ar/ceiling.hpp"
#include "ar/games.hpp"
#include "ar/minimap.hpp"
#include "ar/ghost_lines.hpp"
#include "ar/course.hpp"
#include "ar/lens.hpp"
#include "ar/library.hpp"
#include "ar/ground.hpp"
#include "ar/marker.hpp"
#include "ar/pose.hpp"
#include "ar/race.hpp"
#include "ar/home.hpp"
#include "ar/scene.hpp"
#include "ar/signal_map.hpp"
#include "ar/status.hpp"
#include "ar/vio.hpp"

namespace ar {

struct SessionConfig {
    PoseConfig pose;
    Lens lens;
    double gate_size_m = 6.0;        // a dropped gate across, metres (5 looked small in the goggles)
    double drop_dist_m = 15.0;       // how far ahead a goggle button's drop puts a gate (the owner's)
    bool learn = false;              // learn the quad (ar/calib); off, the figures here are its
    bool defer_best = false;         // a new best lap is given to take_best(), not written at once
    bool cam_turn = true;            // what the tracker places turns on by the camera's own gyro (vio_pose)
    bool seat = true;                // what stands on the ground stands on the plane found for it (ar/vio), when there is one
    double marker_m = 0.67;          // a printed marker's black square, across (ar/marker)
    std::string library_dir;         // where the courses are kept (ar/library); "": in memory only
};

// What else may be drawn, each by itself or with the rest (HUD > the AR rows). All off, there
// is nothing of it in memory and nothing done.
struct Extras {
    GameId game = GameId::kNone;     // one at a time: they would each want the quad elsewhere
    std::shared_ptr<const GameSource> mod;   // what makes it, where it is a mod's (armod/): kMod, or one of the others converted
    int race_level = 0;              // Air Race's: 0 easy, 1 medium, 2 hard (AirRace::Level)
    int canyon = 0;                  // Sky Canyon's number (Canyon::ask), 0: another each flight
    double race_gap = 1;             // how far apart its gates are, times the level's own
    // What the pilot chose on the game's own page (a mod's "settings"), by id: given to a game that is a
    // mod's script as it is made, and whenever one changes. The three above are the built-in games' own.
    std::vector<std::pair<std::string, double>> options;
    std::vector<GameMap> maps;       // and the pilot's own maps for it that are chosen: taken on the ground
    bool ghost = false;              // the best lap as a quad, with the gap to it (else a ring, with the gates)
    int lines = 0;                   // the last flights' ways as lines in the air, so many (GhostLines)
    double rabbit = 0;               // and again, so much faster (0.03: 3 %; 0: none)
    bool ceiling_on = false;
    Ceiling ceiling;                 // known or set: the games stay under it, drawn or not
    bool map = false;
    double area_m = 120;             // the games stay this near to the take-off, with no play area
    bool indoor = false;             // by the picture, in a room: the games that can (ar::Room)
    double room_m = 0;               // that room's side, 0: not known
    int lockdown_fire = 0;           // Lockdown's gun: 0 fires by itself, 1 with the pilot's button
    int lockdown_aim = 0;            // and aims where the nose points, or (1) by itself
    bool angle_mode = false;         // the quad flies in Betaflight's Angle mode
    bool coin_files = false;         // the coins are kept: want_coins() is answered
    bool area_files = false;         // the play areas are: want_area() is
};

// A course's gates turned to face along it: each along the smooth line through all the
// gates in order, around the loop (the line the racing line follows) - the way it is
// flown, whatever way the aircraft pointed when each was dropped. Two gates face from
// the first to the second; one keeps its heading.
void smooth_headings(std::vector<GateNed>* gates);

// The pictures' times, as the air unit stamped them: one stamped well before the newest
// (the 12-10 21:06 flight: when the radio went from 20 to 40 MHz, some pictures came stamped
// 16.3 s in the past for 4 s, and the gates jumped 100 m) is not taken - the newest time is
// held instead - unless they stay in the past for kRestartS: then the clock started over.
// One stamped well past where the newest and our own clock since say it can be is not taken
// either: taken, every good picture after it would be in the past, and the pose and the lap
// would start over.
class PictureClock {
public:
    static constexpr double kStaleS = 0.5;    // this far behind the newest, or ahead of its time: stamped wrong
    static constexpr double kRestartS = 2.0;  // wrong this long without a right one, by our clock: started over
    // A picture stamped t, at wall (our clock, seconds). Its time to use in *use; false if
    // it was stamped wrong (*use is then the newest time).
    bool take(double t, double wall, double* use);
private:
    bool have_ = false;
    double newest_ = 0, newest_wall_ = 0, stale_since_ = -1;
};

// Whether the gates are on the air unit's clock (its camera's IMU live, the pictures stamped)
// or on ours. The video gone for a moment is not another clock: the air unit's is kept for
// kHoldS, and with it the pose and the lap. (It was given up after a second, and both were
// started over twice - when the video went and when it came back.)
class AirClock {
public:
    static constexpr double kHoldS = 10.0;
    // live: the IMU's samples are coming and the picture has its stamps, at wall (our clock,
    // seconds). True: on the air unit's.
    bool take(bool live, double wall) {
        if (live) { on_ = true; live_ = wall; }
        else if (on_ && wall - live_ > kHoldS) on_ = false;
        return on_;
    }
private:
    bool on_ = false;
    double live_ = 0;
};

// How much later than the picture it was drawn for a HUD frame goes up. The HUD draws for the
// picture just shown; the flip after it carries the frame, with a newer picture - 10 to 20 ms
// newer at 100 pictures a second on a 60 Hz screen (the 12-10 21:27 flight: the gates turned
// 16 ms behind the picture and shook between the two, 50 px a frame in 600 deg/s turns). The
// gates are drawn for the picture time plus this: the median of what the newest frames met.
class HudLead {
public:
    static constexpr int kKeep = 64;          // frames the median is of
    static constexpr double kMaxS = 0.05;     // longer: not the next picture, not taken
    // The frame numbered gen drawn for the picture stamped t, seconds.
    void drawn(uint64_t gen, double t);
    // The frame numbered gen went up with the picture stamped t.
    void lit(uint64_t gen, double t);
    // The same with the vblank it went up on (any steady clock, seconds): the pattern of pictures
    // and flips is then followed, and lead(t) is for the very picture the next frame goes up with.
    // At 100 pictures a second on a 60 Hz screen that is 10 ms for one frame and 20 for the
    // next: the median is 10 ms wrong for a third of them, and the gates shake.
    void lit(uint64_t gen, double t, double vblank);
    // Seconds; 0 until 8 frames have been met.
    double lead() const { return lead_; }
    // For the frame about to be drawn for the picture stamped t. The median when not known.
    double lead(double t) const;
private:
    uint64_t gen_[16] = {};
    double t_[16] = {};
    double got_[kKeep] = {};
    int n_ = 0, at_ = 0;
    uint64_t last_gen_ = 0;
    double last_t_ = -1, lead_ = 0;
    // lit(gen, t, vblank): the flips, each with its picture.
    static constexpr int kFlips = 64;
    struct Flip { double v, t; };
    Flip flip_[kFlips] = {};
    uint64_t flips_ = 0;             // seen so far (one between two HUD frames may be missed)
    uint64_t lit_new_ = 0;           // the newest frame counted in after_
    double at_vb_[16] = {};          // for a frame drawn (by its number): the newest vblank seen by then
    double after_[16] = {};          // how much later than it the newest frames went up, seconds
    int after_n_ = 0;
};

class Session {
public:
    void configure(const SessionConfig& c);
    const SessionConfig& config() const { return cfg_; }
    // Every input is also written here (nullptr: none). The course is written at once.
    void record(FILE* f);
    // The recording's time t is goggles_s on the goggles' running clock ("# clock t goggles"):
    // called at every picture, written when it says something new.
    void clock(double t, double goggles_s);

    // Inputs.
    void gyro(double t, const Quat& q);
    // How the camera has turned from gyro(t)'s picture to `to` (the camera at t from the camera
    // at `to`), by its own gyro's samples that came after that picture. The HUD draws for a
    // picture later than the one it has (HudLead), and those samples reach most of the way
    // there: given before frame(to), what is drawn turns by it, in place of a rate held. Only
    // what is drawn: nothing the place is worked out from. Until the next gyro().
    void ahead(double t, double to, const Quat& turn);
    void gyro_reset(double t);
    // Samples of the gyro were lost before t (PoseFilter::gyro_gap), before gyro(t).
    void gyro_gap(double t);
    // The direction of travel seen in the picture (ar/flow's fit_travel; PoseFilter::travel).
    void travel(double t1, double t2, const Vec3& dir, int used, double parallax90_deg);
    // The accelerometer summed up to t (motion/imu_stream's velocity_at), after gyro(t).
    void accel(double t, const Vec3& u, double samples, double sum_g2);
    void fc_attitude(double t, double roll, double pitch, double heading);
    // A fix as the flight controller gives it. The first 3D fix with 6 satellites or more
    // is the origin; until then (and with no fix) nothing moves.
    void gps(double t, double lat, double lon, int fix, int sats, double speed, double course, double pdop = 0);
    void gps_ned(double t, const Vec3& ne, int fix, int sats, double speed, double course, double pdop = 0);
    // From here on the flight controller's attitude, fixes and height come from fc_answer, as
    // the air unit stamped them; off, from gps(), fc_attitude() and height() as they arrived.
    void set_exact_times(double t, bool on);
    bool exact_times() const { return exact_; }
    // The gyro() orientations are the flight controller's gyro's, not the camera's.
    void set_stand_in(double t, bool on);
    // The turn seen between two pictures with the lens taken hfov wide, and how each lens swims
    // (Calibrator::seen).
    void seen(double t1, double t2, const Quat& turn, int used, double hfov, const float* swim);
    // How far off the pose is, as the picture has it (ar/ground), found for the eye's epoch() then:
    // added to every pose from here on. One of an epoch gone is not taken.
    struct Epoch {
        int all = 0, turn = 0, height = 0;   // each counts up when that much of the pose starts over
        bool operator==(const Epoch& o) const { return all == o.all && turn == o.turn && height == o.height; }
    };
    const Epoch& epoch() const { return epoch_; }
    void correct(const Correction& c, const Epoch& e);
    // A marker was seen: one not known yet is placed, a course being out or recorded, once it
    // has been seen well; kept with the course when that is finished.
    void sighted(const Sighting& s);
    const std::vector<Marker>& markers() const { return markers_; }
    // How far off this flight's GPS may be from the one the markers were placed with, m
    // (GroundTracker::known): the same session's, or another day's.
    double markers_day_m() const { return markers_new_ ? 0.4 : 2.0; }
    // The pose as the filter has it, not corrected: what the eye is given.
    Pose filter_pose(double t) const { return pf_.at(t); }
    // The quad flown from here on: what is known of it (nothing: Learned()).
    void set_quad(double t, const Learned& known);
    bool stand_in() const { return stand_in_; }   // turned by the flight controller's gyro
    const Learned& quad() const { return known_; }
    // What is known of the quad is complete, and has changed since the last call: to be kept.
    bool take_quad(Learned* l);
    // Learning still: laps do not count. How far along, percent.
    bool learning() const { return learned_mode_ && !enough(); }
    int learning_percent() const { return cal_.percent(by_picture_); }
    std::string learning_debug() const { return known_.text() + ": " + cal_.debug(); }
    // By the picture instead of GPS and barometer (ar/vio), for a quad without: the pose is then
    // from where the quad stood when it was armed, its nose north. It wanders some metres a
    // minute, so only what is put up ahead and soon flown through is drawn: Pop-up Gates.
    // Nothing that has a place on the map, or a height that counts.
    void set_by_picture(double t, bool on);
    bool by_picture() const { return by_picture_; }
    static bool plays_by_picture(GameId g) { return g == GameId::kPopup || g == GameId::kLockdown; }
    static bool plays_by_picture(const Extras& x) { return x.game == GameId::kMod ? x.mod && x.mod->by_picture : plays_by_picture(x.game); }
    // With a GPS and a barometer: that same tracker, given what they say as well, says where the camera
    // is; without a picture to go by, until it is placed, or with no fix for kAloneS, they do by
    // themselves (PoseFilter).
    void set_together(double t, bool on);
    bool together() const { return together_ && !by_picture_; }
    bool placed(double t) const { return by_vio(t); }   // that tracker is the one that says
    // It goes, but does not know north yet: the heading at take-off was a guess, and nothing is drawn till the way
    // flown has told it (Vio::doubt_north).
    bool no_north(double t) const { return together() && vio_.ok && vio_.placed && !vio_.north && std::fabs(t - vio_.t) < 2; }
    static constexpr double kAloneS = 10;      // (some 2 m off by then, twice that after 20 s)
    // What came since the last picture, for VioFlight (t: the next one's); and its answer.
    void take_feed(double t, VioFeed* f);
    void vio(const VioState& s, int flight);
    static constexpr double kUnsureMs = 1.5;   // its speed less sure than this: nothing is drawn
    // What is missing (ar/status): with anything, no gates and no race.
    void set_need(double t, Need n, int sats);
    // The GPS's own altitude, m (MSP_RAW_GPS: whole metres), after gps(): recorded from the
    // first fix's; the height only without the barometer (set_baro).
    void gps_alt(double t, double alt_m);
    // Without the barometer: the height is the GPS's own, whole metres that wander by several, and not
    // Betaflight's. To see what the barometer is good for; for the next flight, not in the middle of one.
    void set_baro(double t, bool on);
    bool baro() const { return baro_; }
    // Recorded only: the flight controller's IMU (MSP_RAW_IMU, as sent) and the camera IMU's samples.
    void fc_imu(double t, const int16_t acc[3], const int16_t gyro[3]);
    void imu_raw(double t, const float w[3], const float a[3]);
    void fc_answer(double t, int cmd, const uint8_t* p, int n);
    void height(double t, double alt_m, double vario);
    // The flight controller armed (PoseFilter::set_armed), and whether it has a compass:
    // without one north comes from the GPS course once flying (PoseFilter), and until then
    // the gates are not drawn - NO HEADING YET.
    void set_armed(double t, bool armed);
    void set_compass(double t, bool compass);
    // Courses, kept in the library: "select <id>" races one, "none" puts it away,
    // "delete <id>" removes one. A new one is recorded by flying it: "record" starts it,
    // each "drop [m]" (no distance: where the aircraft is) is the next gate, in order -
    // with no course out the first drop starts recording too, with one being raced it is
    // refused - "undo" takes the last one away, "finish" ends
    // it: the gates turned to face along the course (smooth_headings), kept as a course
    // of its own, and raced; "cancel" goes back to the course before. Gates are where the
    // aircraft has been, so none lands in a tree it has not met. No race while recording.
    // Also "race" (back to gate 1) and "ghost on|off".
    //
    // The play area (ar/area): "area new" starts one, the one there is staying until it is
    // finished; "area corner" puts a corner where the quad is, or was when the button went down
    // ("area down"); "area undo" takes the last back, "area done" closes it, "area cancel" goes
    // back to the one before, "area delete" removes that. "again": a game puts all it has up
    // anew, somewhere else.
    //
    // The pilot's button is "user1 down", then "user1 press" or "user1 hold" (ar/user_button),
    // and does what goes with what is on: a corner and done, while an area is being made; again,
    // with a game (held: nothing); drop and finish, with the gates. For a game that is fired with it
    // (Game::takes_trigger) it is the trigger instead, from "user1 down" to "user1 up", which comes
    // each time it is let go or not heard of any more. The reply says what happened, and
    // is shown in the picture for a moment. False: not done.
    bool command(double t, const std::string& cmd, std::string* reply);

    // The video link's strength over the field (ar/signal_map). signal: how much the link had
    // left at t, dB; taken while armed and the place is known, ten times a second at most.
    // signal_lost: it went; the last place it was heard from is marked, once.
    // warn: the HUD's link warning then (0 none, 1 amber, 2 red; below 0: by left_db). Called at
    // every frame: the worst of it since the last reading kept counts.
    void signal(double t, double left_db, int warn = -1);
    // A trick was read from the gyro (motion/tricks): Freestyle Playground's trick box scores it.
    void trick(double t, const motion::Trick& tr);
    void signal_lost(double t);
    // What frame() draws: the gates with their race, the signal's dots, the home point. Without the gates
    // there is no race: no laps are counted.
    void set_layers(bool gates, bool signal, bool home = false) { gates_on_ = gates; signal_on_ = signal; home_on_ = home; }
    void set_extras(const Extras& x);
    const Games& games() const { return games_; }
    const MiniMap& mini_map() const { return mini_; }
    // Where the mini-map goes: a square, in the picture's pixels.
    void set_map_box(float x, float y, float size) { map_x_ = x; map_y_ = y; map_size_ = size; }
    // The video is gone: the mini-map alone, with where the quad was last seen. False: it is not
    // on, or the quad had landed at home and there is nothing to look for.
    bool lost_scene(Scene* out);
    // The coins kept for here (CoinFiles), as the signal map's: asked for once, then given, and
    // to be kept when they or their best time change.
    bool want_coins(double* lat, double* lon);
    // The field's number, for a mod (ar/places), likewise: asked for once it has taken off.
    bool want_place(double* lat, double* lon);
    void give_place(int id, double lat, double lon);
    void give_coins(const CoinRun::Kept* k);   // nullptr: there are none
    bool take_coins(CoinRun::Kept* k);
    // The play area of here (AreaFiles), likewise: asked for where the quad stands, and again
    // where it takes off if that is somewhere else.
    bool want_area(double* lat, double* lon);
    void give_area(const AreaFiles::Kept* k);  // nullptr: there is none
    // The area is another, to be kept: now in the place of was, either of them nothing (no corners).
    bool take_area(AreaFiles::Kept* now, AreaFiles::Kept* was);
    const Area& area() const { return area_; }
    bool area_known() const { return area_here_; }   // whether there is one where the quad is has been looked up
    const AreaMaker& area_maker() const { return maker_; }
    // One is being made, or has just been, and is shown.
    bool area_showing() const { return maker_.on() || last_t_ < area_until_; }
    // Betaflight has the pilot's button (its USER1 mode is set up).
    void set_button(bool there);
    // What happened in the game or the race since the last call, to be heard (ar/cue).
    CueSet take_cues() { const CueSet c = cues_; cues_ = 0; return c; }
    // The same as sounds to be played, with a mod's own (sound/game_sound).
    void take_sounds(base::SoundList* to) { to->take(&sounds_); }
    // They were not heard, and will not be: but for what goes round.
    void skip_sounds() { sounds_.settle(); }
    // The course's game flies one of its own, and the pilot's is put aside.
    bool own_course() { return gates_on_ && !recording_ && course_game() && course_game()->own_course(); }
    // The game that is out is being flown: its "bed" is heard.
    bool in_flight() const { return armed_ == 1 && (ruling() ? ruling()->in_flight() : gates_on_); }
    static constexpr double kAreaShownS = 6.0;   // once finished
    const Home& home() const { return home_; }
    const SignalMap& signal_map() const { return map_; }
    void clear_signal() { map_.clear(); map_asked_ = map_changed_ = false; }
    // The map to look for in the files: true once, where the quad stands before its first flight.
    bool want_signal(double* lat, double* lon);
    // As found there. Not taken if this flight has made its own by now.
    void give_signal(const SignalMap::Kept& k);
    // The map, to be kept: true after a landing or a loss, if there is anything new in it.
    bool take_signal(SignalMap::Kept* k);

    // The picture at t: the race run up to t, then its scene (cleared first). The events
    // of this step are in events() until the next.
    void frame(double t, Scene* out);
    // How it looks: the HUD theme's colours, the dark rim by day, the racing line, the ghost.
    void set_look(const Palette& pal, bool day, bool line, bool ghost);
    void set_add_alpha(float a) { scene_.add_alpha = a; }
    void set_cover(float k) { scene_.cover = k; }
    void set_style(Look l) { scene_.look = l; }
    // The camera's uptilt (when it is learned again) and the lens (the picture's size).
    void set_tilt(double deg);
    void set_lens(const Lens& lens) { cfg_.lens = lens; pic_w_ = 0; }
    // The picture's size and the share of the sensor's width it shows: the lens from what is
    // known of the quad's.
    void set_picture(int w, int h, double share);
    // How wide the picture is taken to be, degrees.
    double hfov() const { return known_.hfov_deg * pic_share_; }
    double whole_hfov() const { return known_.hfov_deg; }
    // The lens is given, not learned.
    void fix_lens(double t, double hfov_deg);   // (0: to be learned again)
    // How old a GPS fix is when the air unit stamps it (PoseConfig::gps_delay_exact_s; as it arrives, as
    // much later as ever), for this quad's receiver; 0: PoseConfig's own.
    void set_gps_delay(double t, double exact_s);
    // The same of Betaflight's attitude and height (PoseConfig::fc_delay_exact_s); <0: PoseConfig's own.
    void set_fc_delay(double t, double exact_s);
    // What the pilot gave for this quad, instead of what is learned of it: before set_quad.
    void give(double t, const Given& g);
    int armed() const { return armed_; }   // 1 armed, 0 not, -1 not known
    // Everything known of where the camera is and points, forgotten: its times are on
    // another clock from now on. The course and the race stay.
    void reset_pose() { pf_.reset(); start_over(); forget_vio(); if (games_.game()) games_.game()->other_clock(); }
    const std::vector<RaceEvent>& events() const { return events_; }

    Pose pose(double t) const;
    PoseFilter& pose_filter() { return pf_; }   // tests and tools
    const std::vector<GateNed>& gates() const { return gates_; }
    const Race& race() const { return race_; }
    bool has_origin() const { return geo_.has_origin(); }
    const GhostLines& ghost_lines() const { return lines_; }

    // One recorded line, played: false if it is not one. A frame line sets *frame_t.
    bool play(const char* line, double* frame_t);

    // The ground, where the tracker has found it (nothing: as high as the take-off).
    GroundPlane ground(double t) const { return cfg_.seat && by_vio(t) ? vio_.ground : GroundPlane(); }

    // The course, all at once (not saved to the course file). The race starts over.
    void set_gates(const std::vector<GateNed>& g, double t);

    bool recording() const { return recording_; }
    // The course raced has changed since the last call - however: a menu's command, USER1's
    // finish - and is *id now ("": none): to be selected again at the next start. Not while
    // recording: that ends in a course, or back at the one before.
    bool take_course_change(std::string* id);
    // Something said in the picture for a few seconds (as a command's reply is).
    // A new best lap to be kept in the course's file (SessionConfig::defer_best).
    bool take_best(std::string* id, double* best_s);
    void notify(const std::string& text, double t) { notice_ = text; notice_until_ = t + 3.0; }
    static constexpr double kSummaryS = 15.0;   // the race's summary, after landing
    const std::string& course_id() const { return course_id_; }      // "": none
    const std::string& course_name() const { return course_name_; }
    double course_best() const { return course_best_ > 0 ? course_best_ : race_.has_best() ? race_.best() : 0; }   // 0: no lap yet
    const Library& library() const { return library_; }

private:
    // The game that is out, but for one that is flown over the pilot's course: with that the gates are what is on.
    Game* ruling() { return games_.game() && !games_.game()->on_course() ? games_.game() : nullptr; }
    const Game* ruling() const { return const_cast<Session*>(this)->ruling(); }
    Game* course_game() { return games_.game() && games_.game()->on_course() ? games_.game() : nullptr; }
    // What flies along: as the course's game wants it, or as it is set (Extras).
    CourseMates mates() const {
        const Game* g = games_.game();
        if (g && g->on_course()) return g->mates();
        return { x_.ghost, x_.rabbit, x_.lines };
    }
    CourseNow course_now(double t, const Pose& p) const;
    bool run(double t, const std::string& cmd, std::string* reply);
    bool select(const std::string& id, double t, std::string* reply);
    void put_away(double t);
    // Every timed input passes here first: time far behind what came before is the air unit
    // restarted (its clock starts again from zero), and what is known on the old clock goes.
    // False: a time no input can have (not a number, or far ahead of everything before it).
    bool clock(double t);
    void apply(double t);                          // what the calibrator found since
    void set_learned(double t, const Learned& l);
    bool enough() const { return by_picture_ ? known_.ready_by_picture() : known_.ready(); }
    void forget_vio();
    Pose vio_pose(double t) const;
    // ahead(), as far as t: the turn since the picture it was given for, and that picture's time.
    bool ahead_turn(double t, Quat* q, double* from) const;
    double ahead_t_ = -1e18, ahead_to_ = -1e18;
    Quat ahead_q_;
    bool learns() const { return cfg_.learn; }
    void start_over(bool turn = true, bool height = true, bool place = true);
    void play_game(double t, const Pose& p);
    void draw_map(Scene* out, bool lost);
    std::string user1(const std::string& what) const;   // the command that is now
    bool run_area(double t, const std::string& what, std::string* reply);
    bool quad_at(double t, Vec3* p, std::string* why) const;
    void set_area(const Area& a, double t);
    void area_text(GameText* out) const;
    void show_correction(double t);                // a step of shown_ towards fix_
    void place_seen(double t);
    // What stands on the ground - gates, the home point, the play area's posts - put where the ground is.
    // It moves only while it is not in the picture and not near, so nothing the pilot is flying at does.
    static constexpr double kSeatNearM = 15.0, kSeatMs = 2.0, kSeatLeastM = 0.1, kSeatMostM = 20.0;
    void seat_all(double t, const Pose& p);
    void unseat();
    bool in_sight(const Pose& p, const Vec3& c, double r) const;
    double seat_gate(const GateNed& g, const GroundPlane& gr) const;
    const Area& shown_area() const { return maker_.on() ? maker_.area() : area_; }
    double seat_t_ = -1, home_z_ = 0, foot_[Area::kMax] = {};
    Vec3 foot_of_[Area::kMax];       // the corner each is of
    int feet_ = 0;
    void add_marker(const Marker& m);

    SessionConfig cfg_;
    PoseFilter pf_;
    Geo geo_;
    Race race_;
    SceneState scene_;
    std::vector<Gate> pending_;      // loaded before the origin was known
    std::vector<GateNed> gates_;
    std::vector<RaceEvent> events_;
    CueSet cues_ = 0;
    void hear(Cue c) { sounds_.play(kCueNames[(int)c]); cues_ |= cue_bit(c); }
    base::SoundList sounds_;
    bool trigger_ = false;           // the pilot's button is a game's trigger, and held
    FILE* rec_ = nullptr;
    double clock_t_ = 0, clock_diff_ = 0;    // the last "# clock" line's
    bool clock_said_ = false;
    double flash_until_ = -1, flash_lap_ = 0;
    bool flash_best_ = false;
    bool ghost_on_ = true;
    bool recording_ = false;   // a course is being recorded
    Library library_{ "" };
    std::string course_id_, course_name_;   // the course raced ("": none)
    std::string before_id_;                 // the one raced before recording started
    std::string kept_id_;                   // as take_course_change last said
    std::vector<Marker> markers_;
    bool markers_new_ = true;               // placed in this session
    std::vector<MarkerGeo> pending_markers_;
    std::vector<SeenFrom> seeing_;          // one not placed yet
    Epoch epoch_;
    Correction fix_, shown_;                // the newest, and as it is drawn: a jump is glided over
    double shown_t_ = -1;
    int armed_ = -1, compass_flag_ = -1;    // as last recorded (-1: not yet)
    std::string notice_;
    double notice_until_ = -1;
    bool playing_ = false;
    double last_t_ = -1;     // the latest time seen (-1: none yet)
    static constexpr double kBackS = 0.5;
    double back_t_ = -1;             // since when what comes is from long before that
    bool alt0_ok_ = false;   // the GPS altitude at the first fix
    double alt0_ = 0;
    bool baro_ = true;
    void gps_height(double t, double up_m);   // ... over the first fix, without the barometer
    double gps_ground_ = 0;  // where that says the take-off is
    bool gps_ground_ok_ = false;
    // This flight's laps (since arming), the best before it, and its summary after landing.
    std::vector<double> flight_laps_;
    double flight_best_before_ = 0;
    double course_best_ = 0;   // the course's best lap, as its file keeps it (0: none)
    RaceText::Summary summary_;
    double landed_t_ = -1;
    // The quad.
    Calibrator cal_;
    Learned known_;
    bool learned_mode_ = false, quad_changed_ = false, was_learning_ = false;
    bool exact_ = false, stand_in_ = false;
    int pic_w_ = 0, pic_h_ = 0;
    double pic_share_ = 1;
    Need need_ = Need::kNone;
    int sats_ = 0;
    // The signal map.
    SignalMap map_;
    bool gates_on_ = true, signal_on_ = false, home_on_ = false;
    Home home_;
    double home_dist_m_ = 0, home_dist_t_ = -1e9;   // Betaflight's own distance to it, and when it said so
    bool map_asked_ = false, map_changed_ = false, map_due_ = false;
    int signal_warn_ = -1;           // the worst warning since it
    double signal_t_ = -1;           // the last reading taken (-1: none since arming)
    Vec3 signal_p_;                  // and where
    // The extras.
    Extras x_;
    Games games_;
    std::unique_ptr<Field> field_;   // while a game is out
    bool place_asked_ = false;
    bool coins_asked_ = false, coins_here_ = false;   // here: the answer has come
    // The game's maps (Extras::maps): as they were given to it; and whether this flight's take-off is in it.
    void give_maps(bool taking_off);
    std::vector<GameMap> maps_given_;
    bool maps_home_ = false;
    Vec3 coins_at_;                  // the place asked for (NED)
    // The play area.
    Area area_;
    AreaMaker maker_;
    AreaFiles::Kept area_kept_;      // as its file has it (no corners: there is no file)
    bool area_asked_ = false, area_here_ = false, area_changed_ = false, button_ = true;
    Vec3 area_at_;                   // the place asked for
    double area_until_ = -1;
    bool down_ok_ = false;           // where the quad was when the button went down
    double down_t_ = -1e9;
    Vec3 down_p_;
    std::string down_why_;
    MiniMap mini_;
    GhostLines lines_;               // kept whether they are drawn or not
    float map_x_ = 48, map_y_ = 120, map_size_ = 230;
    // By the picture.
    bool by_picture_ = false, together_ = false;
    bool by_vio(double t) const { return together() && vio_.ok && vio_.placed && vio_.north && std::fabs(t - vio_.t) < 0.5 && t - fix_t_ < kAloneS; }
    double fix_t_ = -1e18;           // the last fix
    std::vector<ImuSample> imu_;     // the last seconds' samples
    VioFeed feed_;
    VioState vio_;
    int vio_flight_ = -1;
    double glide_t_ = -1e18;         // a new answer moved it by so much, then: let go of smoothly
    Vec3 glide_p_, glide_r_;
    // Its heading put right in the air: how far its answers turned that the camera's gyro did not.
    struct Off { double t; Quat q; };   // its world from the gyro's, at each answer
    std::vector<Off> off_;              // the last kTurnS
    Quat off_g_;                        // the gyro's turn since the first of them
    double turning_until_ = -1e18;
    static constexpr double kTurnS = 2, kTurnDeg = 10, kTurnHoldS = 3;
    void see_turning(double t);
    // North kept from one flight to the next: what turns the camera's gyro's world to north, since the tracker last had it.
    static constexpr double kKeptS = 600, kKeptFcS = 60;   // so long; with the flight controller's gyro for the camera's
    static constexpr double kUnkeptS = 60;     // by themselves for longer, the GPS and barometer's own north is as good
    Quat kept_;
    double kept_t_ = -1e18;
    std::string best_id_;            // waiting for take_best()
    double best_wait_ = 0;
};

}  // namespace ar
