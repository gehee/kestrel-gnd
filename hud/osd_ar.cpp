// The AR gates in the HUD: race gates anchored to the flight controller's GPS, drawn into
// the picture as hologram portals (ar/: the pose, the course, the race and the scene;
// here what feeds it and where it lands on the screen).
//
// Time is the picture's. Each frame the scene is built for the moment the picture on the
// screen was captured, on the air unit's clock: the picture's own capture stamp
// (SliceTimes::air_cap_us), at which the gyro is read - the camera's, or on an air unit
// whose camera has none the flight controller's standing in for it (ar/fc_gyro) - and the
// flight controller's answers as the air unit stamped them (base/fc_answers). While those
// do not come, the answers as they reached us are moved onto it by the same picture's two
// stamps of its capture. Without either gyro, everything is on our clock and the flight
// controller's attitude is the pose.
//
// What differs from quad to quad is learned as it flies (ar/calib) and kept in a file for
// each air unit (ar_quads_dir); what is missing for the gates is said (ar/status).
//
// The scene is in the picture's pixels: the picture fills picture_rect (stretched, not
// cropped), so a scale and an offset put it on the screen.
//
// The pilot's own button, through Betaflight: a switch or button given the USER1 mode
// (ar/user_button). While a play area is being made (ar/area) a press is a corner of it, held
// it is done; with a game on, a press puts what the game has up anew. With the gates it
// records a course. Pressed and let go, a gate where the aircraft is - the first starts a
// new course (refused while one is raced); held 2 s, the course is finished: its gates
// turned to face along it, saved, raced (ar::Session::command). Nothing on the flight controller acts on the mode unless
// it is wired to a PINIO (set pinio_box = 40,... lists it in the Modes tab).
#include "armod/mod_kinds.hpp"
#include "armod/saves.hpp"
#include "armod/script_game.hpp"
#include "ar/places.hpp"
#include "hud/osd_detail.hpp"

#include <chrono>
#include <functional>
#include <filesystem>
#include <cctype>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <cmath>
#include <ctime>

#include "ar/fc_gyro.hpp"
#include "ar/session.hpp"
#include "ar/status.hpp"
#include "ar/user_button.hpp"
#include "base/ar_request.hpp"
#include "base/time_util.h"
#include "dvr/dvr_library.hpp"
#include "dvr/writer.hpp"
#include "hud/ar_files.hpp"
#include "hud/ar_view.hpp"
#include "hud/ar_vision.hpp"
#include "ui/hud_theme.hpp"
#include "region/zones.hpp"
#include "hud/settings.hpp"
#include "sound/game_sound.hpp"
#include "system/gnd/link_range.hpp"
#include "motion/imu_stream.hpp"
#include "base/fc_answers.hpp"
#ifdef KESTREL_AR_REPLAY
#include "base/replay_clock.hpp"
#include "hud/ar_replay.hpp"
#endif

struct ArState {
#ifdef KESTREL_AR_REPLAY
    std::unique_ptr<hud::ArReplay> replay;
    bool replay_asked = false;
#endif
    ar::Session s;
    uint32_t trick_seq = motion::Tricks::kFromNow;   // the tricks already given to it
    ar::Scene scene;
    uint64_t fed[MspOsd::kTelemGroups] = {};   // the MSP stamps already fed
    uint64_t imu_resets = 0, imu_losses = 0;
    int clock = -1;                  // 1: the air unit's (its IMU's), 0: ours
    ar::AirClock air;                // which: the air unit's held while the video is out
    int64_t air_minus_ground = 0;    // the air unit's clock less ours, from the last picture
    double last_t = 0;               // the last picture's time
    ar::PictureClock pclock;         // a picture stamped in the past is not taken (ar/session.hpp)
    uint64_t lead_log_us = 0;
    ar::HudLead lead;                // how much later the picture this frame goes up with
    int ahead_n = 0;                 // frames since the last log line turned on by the camera's samples (Session::ahead),
    int64_t ahead_left_us = 0;       // and how far short of the time drawn for the samples were, summed
    int lens_w = 0, lens_h = 0;
    double share = 0;                // of the sensor's width in the picture
    // The quad: whose file (the air unit's address), and where they are.
    std::string quads_dir, quad_id, model;
    bool lens_set = false;           // the lens as set (this quad's own, or ar_fov_deg)
    int fov = 0;                     // ar_fov_deg (0: not set)
    ar::QuadOwn own;                 // what is set for this quad alone (the Companion's AR page)
    ar::Learned kept;                // its file as it was read: the lens learned, while its own is used instead
    bool quad_again = false;         // its files were changed from outside: to be read again, on the ground
    double lens_known = 0;           // or as the air unit's camera has it (0: learned)
    // The flight controller's gyro, for a camera without one, or chosen.
    ar::CameraFromFc stand;
    ar::Learned stand_mount;         // as given to it
    bool stand_in = false;
    uint64_t stand_losses = 0;
    ar::GyroChoice gyro;             // which of the two
    int turns_by = 0;                // now: 1 the camera's, 2 the flight controller's, 0 neither
    uint64_t sei_us = 0, sei_imu_us = 0;      // an answer in the video last came; one with the gyro
    uint64_t no_ar_us = 0;           // since when the air unit is known but does not say ar=1
    float glow_alpha = 0.5f;         // ar_glow_alpha
    float cover = 1;                 // ar_walls_pct
    bool patches = false;            // ar_test_patches
    std::vector<float> buf;
    ar::UserButton user1;            // the pilot's button (Betaflight's USER1 mode)
    bool user1_held = false;         // as the session was told last
    bool noticed = false;            // a course nearby was said, once a session
    // The eye (hud/ar_vision), and when a picture was last handed to it.
    ArVision vision;
    bool vision_on = true;
    double vision_period = 0.1;
    double vsent_t = -1e9;
    double ground_period = 0;        // 0: off
    double gsent_t = -1e9;
    std::vector<ArVision::Reading> vread;
    std::vector<ArVision::Found> found;
    ArVision::Ground ground;
    // The ground is followed by an eye of its own: the direction of travel takes the other's
    // thread 70 to 100 ms at a time.
    ArVision ground_eye;
    // That eye finds the place, without a GPS or with what one says besides (ar/vio).
    bool together = true;            // ar_together
    int drawn_n = 0;                 // pictures since the last line of the log, and how long draw_ar took
    double drawn_ms = 0, drawn_most_ms = 0;
    int no_gps = 1;                  // ar_no_gps
    ar::PlaceBy place_by;
    double place_t = -1e9;
    int place_word = 0;              // ar::VioFlight::Word
    std::vector<ArVision::Place> places;
    bool record_imu = false;
    std::vector<MspOsd::FcImuAnswer> fcq;
    std::vector<base::FcAnswer> seiq;
    std::vector<motion::ImuStream::Raw> rawq;
    // The signal map: a file's, on its way from the files' thread; the link last heard.
    struct Loaded { std::atomic<bool> done{false}; bool found = false; ar::SignalMap::Kept map; };
    std::shared_ptr<Loaded> loading;
    std::string signal_dir;
    uint64_t link_us = 0;
    bool link_gone = false;
    // The coins of Coin Run, likewise.
    struct LoadedCoins { std::atomic<bool> done{false}; bool found = false; ar::CoinRun::Kept coins; };
    std::shared_ptr<LoadedCoins> loading_coins;
    std::string coins_dir;
    struct LoadedPlace { std::atomic<bool> done{false}; ar::Places::Place place; };
    std::shared_ptr<LoadedPlace> loading_place;
    std::shared_ptr<std::atomic<bool>> saving = std::make_shared<std::atomic<bool>>(false);
    // The play area, likewise.
    struct LoadedArea { std::atomic<bool> done{false}; bool found = false; ar::AreaFiles::Kept area; };
    std::shared_ptr<LoadedArea> loading_area;
    std::string areas_dir;
    // The other extras, as they were set last.
    ar::Extras extras;
    uint32_t zone_gen = 0;
    int ceiling_m = -1;              // -1: not worked out yet
    int area_m = 120;
    // The newest picture, and since when: none for a while, and the mini-map says where it was.
    uint64_t pic_cap = 0, pic_us = 0;
    float map_x = 0, map_y = 0, map_size = 0;   // on the screen, from the top left
    ArFiles files;
    FILE* rec = nullptr;             // this session's recording (ar_record)
    uint64_t rec_flush_us = 0;
    void rec_stop() {
        if (!rec) return;
        s.record(nullptr);
        files.record_end(rec);
        rec = nullptr;
    }
    ~ArState() { rec_stop(); }
};

namespace {

constexpr double kPlaceS = 1.0 / 15;   // without a GPS: as often as a picture is looked at

// A recording is a few MB a minute. One file stops here (most of an hour), and any before the
// partition has less left than half of what the DVR keeps free for itself.
constexpr long kRecMaxBytes = 200l << 20;
constexpr uint64_t kRecMinFree = kDvrMinFreeBytes / 2;

bool room_to_record(const std::string& dir) {
    struct statvfs v{};
    return statvfs(dir.c_str(), &v) == 0 && (uint64_t)v.f_bavail * v.f_frsize >= kRecMinFree;
}

// What of the settings may change while it runs: at its start, and when the Companion's AR page changed one.
void take_live(ArState& a, Settings& settings) {
    a.glow_alpha = std::min(100, std::max(0, settings.get(hud::setting::ar_glow_alpha))) / 100.0f;
    a.cover = std::clamp(settings.get(hud::setting::ar_walls_pct), 50, 140) / 100.0f;
    a.area_m = settings.get(hud::setting::ar_area_m);
    a.vision_on = settings.get(hud::setting::ar_vision);
    const int hz = settings.get(hud::setting::ar_ground_hz);
    a.ground_period = hz >= 1 ? 1.0 / std::min(hz, 60) : 0;
    a.together = settings.get(hud::setting::ar_together) && a.ground_period > 0;
}

// The session, made the first time it is needed: the courses' folder (the older single
// course file brought into it, once), and the course last raced, selected again.
void ensure(std::shared_ptr<ArState>& ar, Settings& settings) {
    if (ar) return;
    ar = std::make_shared<ArState>();
    const int fov = settings.get(hud::setting::ar_fov_deg);
    ar->lens_set = fov >= 60 && fov <= 200;
    ar->fov = ar->lens_set ? fov : 0;
    ar->patches = settings.get(hud::setting::ar_test_patches);
    ar::SessionConfig c;
    c.library_dir = settings.get(hud::setting::ar_courses_dir);
    c.learn = true;
    c.defer_best = true;
    c.pose.ekf = settings.get(hud::setting::ar_ekf);
    {
        const int hz = settings.get(hud::setting::ar_vision_hz);
        ar->vision_period = 1.0 / (hz >= 1 && hz <= 60 ? hz : 10);
    }
    {
        const int mm = settings.get(hud::setting::ar_marker_mm);
        if (mm >= 50 && mm <= 5000) c.marker_m = mm / 1000.0;
    }
    c.pose.ekf_accel = settings.get(hud::setting::ar_ekf_accel);
    ar->s.configure(c);
    if (ar->lens_set) ar->s.fix_lens(0, fov);
    ar->quads_dir = settings.get(hud::setting::ar_quads_dir);
    ar->signal_dir = settings.get(hud::setting::ar_signal_dir);
    ar->coins_dir = settings.get(hud::setting::ar_coins_dir);
    ar->areas_dir = settings.get(hud::setting::ar_areas_dir);
    ar->no_gps = settings.get(hud::setting::ar_no_gps);
    {
        ar::VioConfig v;
        v.plane = settings.get(hud::setting::ar_ground_plane);
        ar->ground_eye.configure(v);
    }
    take_live(*ar, settings);
    ar::Library(c.library_dir).import(settings.get(hud::setting::ar_course), (int64_t)std::time(nullptr));
    // Recorded from the start, the course selected below included.
    // Only on the recordings partition, as the DVR: without it that folder is the root file
    // system's, and a recording would fill it.
    const bool record = settings.get(hud::setting::ar_record);
    if (record && (!dvr_lib::mounted(dvr_lib::dir()) || !room_to_record(dvr_lib::dir()))) {
        printf("ar: no recording (%s: no recordings partition, or no room on it)\n", dvr_lib::dir().c_str());
    } else if (record) {
        const std::string dir = dvr_lib::dir() + "/ar";
        mkdir(dir.c_str(), 0755);
        char name[64];
        const std::time_t now = std::time(nullptr);
        std::tm tm{};
        localtime_r(&now, &tm);
        std::strftime(name, sizeof(name), "/%Y%m%d-%H%M%S.kar", &tm);
        ar->rec = ar->files.record(dir + name, kRecMaxBytes, [] { return room_to_record(dvr_lib::dir()); });
        if (ar->rec) { ar->s.record(ar->rec); printf("ar: recording %s%s\n", dir.c_str(), name); }
        else printf("ar: no recording (%s not writable)\n", dir.c_str());
        ar->record_imu = ar->rec && settings.get(hud::setting::ar_record_imu);
        motion::ImuStream::get().raw_tap(ar->record_imu);
    }
    const std::string last = settings.get(hud::setting::ar_course_id);
    std::string reply;
    if (!last.empty()) ar->s.command(0, "select " + last, &reply);
    std::string id;
    ar->s.take_course_change(&id);   // (as it is kept already)
}

// The course raced, kept for the next start, whatever changed it. Under ar_mu_.
void keep_course(ArState& a, Settings& settings) {
    std::string id;
    if (a.s.take_course_change(&id)) settings.set(hud::setting::ar_course_id, id);
}

// The air unit's address as a file's name ("" for none, or all zeros).
std::string quad_file(const char* mac) {
    std::string s;
    bool any = false;
    for (const char* p = mac; *p; p++) {
        if (!std::isxdigit((unsigned char)*p)) continue;
        s += (char)std::toupper((unsigned char)*p);
        any |= *p != '0';
    }
    return any ? s : std::string();
}

// The quad linked now: what its file says of it, the lens of its air unit's camera where that is
// known, and the file again when more is learned.
void follow_quad(ArState& a, const char* mac, const std::string& model, const std::string& sensor, double t) {
    const std::string id = quad_file(mac);
    // The model comes a moment after the link, and could still be the last unit's then: another
    // quad's lens is not left in what is known of this one.
    const double lens = model.empty() ? a.lens_known : ar::known_lens(model, sensor);
    const bool other = !id.empty() && id != a.quad_id;
    // Its files changed from outside: read again as if it had just come, but not in the air.
    const bool again = !other && a.quad_again && !a.quad_id.empty() && a.s.armed() != 1;
    if (other || again) {
        a.quad_again = false;
        a.files.wait();   // (its file could be on its way)
        const bool had = a.own.lens_deg > 0;
        a.own = ar::load_own(a.quads_dir + "/" + (other ? id : a.quad_id) + ".own");
        if (a.own.lens_deg > 0) a.s.fix_lens(t, a.own.lens_deg);
        else if (had) a.s.fix_lens(t, a.fov);
        a.lens_set = a.own.lens_deg > 0 || a.fov > 0;
        a.s.set_gps_delay(t, a.own.gps_delay_s());
        a.s.set_fc_delay(t, a.own.fc_delay_s());
        a.s.give(t, a.own.given());
        if (a.own.set()) printf("ar: set for this quad: %s\n", a.own.text().c_str());
    }
    if (!again && !a.lens_set && !a.quad_id.empty() && !other && lens != a.lens_known && lens > 0) {
        a.s.fix_lens(t, a.lens_known = lens);
        printf("ar: the lens of the %s%s%s: %.0f degrees\n", model.c_str(), sensor.empty() ? "" : ", camera ", sensor.c_str(), lens);
    } else if (other || again || (!a.lens_set && lens != a.lens_known && !a.quad_id.empty())) {
        if (other) { a.quad_id = id; a.model.clear(); }
        if (!a.lens_set) a.s.fix_lens(t, a.lens_known = 0);
        a.files.wait();   // (its file could be on its way)
        ar::Learned l;
        const bool known = ar::load_quad(a.quads_dir + "/" + a.quad_id + ".txt", &l);
        a.kept = l;
        a.s.set_quad(t, l);
        if (!again) {
            a.s.clear_signal();   // (another quad's antennas and power: its own map)
            a.loading.reset();
        }
        printf("ar: quad %s: %s\n", a.quad_id.c_str(), known ? l.text().c_str() : "not flown with the gates before, to be learned");
    }
    // Whose files these are, for the Companion to name them (a wrong one just after the link is put right the same way).
    if (!model.empty() && !a.quad_id.empty() && model != a.model) {
        a.model = model;
        if (model != a.own.model) {
            a.own.model = model;
            a.files.run([dir = a.quads_dir, path = a.quads_dir + "/" + a.quad_id + ".own", model] {
                mkdir(dir.c_str(), 0755);
                ar::change_own(path, [&](ar::QuadOwn& o) { o.model = model; });
            });
        }
    }
    ar::Learned l;
    if (a.quad_id.empty() || a.quad_again || !a.s.take_quad(&l)) return;
    if (a.own.lens_deg > 0) {   // (set, not learned: the file keeps what was)
        l.lens = a.kept.lens;
        l.hfov_deg = a.kept.hfov_deg;
    }
    printf("ar: quad %s learned: %s\n", a.quad_id.c_str(), l.text().c_str());
    a.files.run([dir = a.quads_dir, path = a.quads_dir + "/" + a.quad_id + ".txt", l] {
        mkdir(dir.c_str(), 0755);
        if (!ar::save_quad(path, l)) printf("ar: %s not written\n", path.c_str());
    });
}

// The signal map: the link as it is now and the HUD's warning of it (link_warning_, the last frame's), and the map from and to its file.
void follow_signal(ArState& a, const gnd::LinkStats& link, int air_live_dbm, int warn, double t, bool stale, uint64_t now) {
    if (link.state == 2) {
        a.link_us = now;
        a.link_gone = false;
        if (!stale && link.rx_mcs_val >= 0 && link.snr > 0)
            a.s.signal(t, gnd::link_left_db(link.snr, link.fec_error, link.bw_step, link.air_pwr_mw, air_live_dbm), warn);
        else if (stale && warn == 2)
            a.s.signal_lost(t);   // (the picture froze: red where the quad was last seen)
    } else if (!a.link_gone && a.link_us && now - a.link_us > 600000) {   // (a status missed is not a loss)
        a.link_gone = true;
        a.s.signal_lost(t);
    }
    if (a.quad_id.empty()) return;
    double lat = 0, lon = 0;
    if (!a.loading && a.s.want_signal(&lat, &lon)) {
        a.loading = std::make_shared<ArState::Loaded>();
        a.files.run([to = a.loading, dir = a.signal_dir, id = a.quad_id, lat, lon] {
            to->found = ar::SignalFiles(dir).load(id, lat, lon, &to->map);
            to->done.store(true, std::memory_order_release);
        });
    }
    if (a.loading && a.loading->done.load(std::memory_order_acquire)) {
        if (a.loading->found) {
            a.s.give_signal(a.loading->map);
            printf("ar: the signal map of here: %d cells\n", (int)a.loading->map.cells.size());
        }
        a.loading.reset();
    }
    ar::SignalMap::Kept k;
    if (a.s.take_signal(&k))
        a.files.run([dir = a.signal_dir, id = a.quad_id, k = std::move(k)] {
            if (!ar::SignalFiles(dir).save(id, k, (int64_t)std::time(nullptr))) printf("ar: signal map not written to %s\n", dir.c_str());
        });
}

// What a mod keeps, to its file. (Also when nothing is drawn: a result of the last two seconds waits for its turn, and
// the quad may be unplugged by then.)
void keep_saves(ArState& a) {
    if (armod::Saves::instance().waiting() && !a.saving->exchange(true))
        a.files.run([on = a.saving] { armod::Saves::instance().write(); on->store(false); });
}

// The same; and the field's number, for a mod that is told where it is only so.
void follow_mod(ArState& a) {
    keep_saves(a);
    double lat = 0, lon = 0;
    if (!a.loading_place && a.s.want_place(&lat, &lon)) {
        a.loading_place = std::make_shared<ArState::LoadedPlace>();
        a.files.run([to = a.loading_place, lat, lon] {
            to->place = ar::Places(hud::setting::kPlacesFile).here(lat, lon);
            to->done.store(true, std::memory_order_release);
        });
    }
    if (a.loading_place && a.loading_place->done.load(std::memory_order_acquire)) {
        a.s.give_place(a.loading_place->place.id, a.loading_place->place.lat, a.loading_place->place.lon);
        a.loading_place.reset();
    }
}

// Coin Run's coins, from and to the file of this place.
void follow_coins(ArState& a) {
    if (!a.s.games().game() || a.s.games().id() != ar::GameId::kCoins) { a.loading_coins.reset(); return; }
    double lat = 0, lon = 0;
    if (!a.loading_coins && a.s.want_coins(&lat, &lon)) {
        a.loading_coins = std::make_shared<ArState::LoadedCoins>();
        a.files.run([to = a.loading_coins, dir = a.coins_dir, lat, lon] {
            to->found = ar::CoinFiles(dir).load(lat, lon, &to->coins);
            to->done.store(true, std::memory_order_release);
        });
    }
    if (a.loading_coins && a.loading_coins->done.load(std::memory_order_acquire)) {
        a.s.give_coins(a.loading_coins->found ? &a.loading_coins->coins : nullptr);
        a.loading_coins.reset();
    }
    ar::CoinRun::Kept k;
    if (a.s.take_coins(&k))
        a.files.run([dir = a.coins_dir, k = std::move(k)] {
            if (!ar::CoinFiles(dir).save(k, (int64_t)std::time(nullptr))) printf("ar: coins not written to %s\n", dir.c_str());
        });
}

// The play area as it is now, into the file of this field, or that file gone.
void keep_area(ArState& a) {
    ar::AreaFiles::Kept k, was;
    if (!a.s.take_area(&k, &was)) return;
    a.files.run([dir = a.areas_dir, k, was] {
        const ar::AreaFiles files(dir);
        if (!k.a.ok()) files.remove(was);
        else if (!files.save(k, was.a.ok() ? &was : nullptr, (int64_t)std::time(nullptr))) printf("ar: play area not written to %s\n", dir.c_str());
    });
}

void follow_area(ArState& a) {
    double lat = 0, lon = 0;
    if (!a.loading_area && a.s.want_area(&lat, &lon)) {
        a.loading_area = std::make_shared<ArState::LoadedArea>();
        a.files.run([to = a.loading_area, dir = a.areas_dir, lat, lon] {
            to->found = ar::AreaFiles(dir).load(lat, lon, &to->area);
            to->done.store(true, std::memory_order_release);
        });
    }
    if (a.loading_area && a.loading_area->done.load(std::memory_order_acquire)) {
        a.s.give_area(a.loading_area->found ? &a.loading_area->area : nullptr);
        if (a.loading_area->found) printf("ar: the play area of here: %d corners\n", a.loading_area->area.a.n);
        a.loading_area.reset();
    }
    keep_area(a);
}

ar::Rgb rgb(const float c[3]) { return { c[0], c[1], c[2] }; }

int bit(unsigned g) {
    int i = 0;
    while (g > 1) { g >>= 1; i++; }
    return i;
}



// What is missing, or waited for, by the name of what is on.
const char* name_on(bool area, bool gates, const char* game, bool signal, bool home) {
    return area ? "PLAY AREA" : game && *game ? game : gates ? "AR GATES" : signal ? "SIGNAL MAP" : home ? "HOME POINT" : "AR";
}

// For the menu: 0 there is none, 1 there is one here, 2 one is being made, 3 just made and shown.
int area_state(const ArState& a) {
    return a.s.area_maker().on() ? 2 : a.s.area_showing() ? 3 : a.s.area().ok() ? 1 : 0;
}

}  // namespace

// The ceiling: the pilot's, or the country's where one is known - or why there is none.
ar::Ceiling ar_ceiling_of(int set_m) {
    ar::Ceiling c;
    const int cc = zones::selected_country();
    const zones::HeightLimit* l = cc >= 0 ? zones::height_limit(cc) : nullptr;
    const std::string name = cc >= 0 ? upper(zones::country(cc).name) : std::string();
    if (set_m > 0) {
        c.metres = set_m;
        std::snprintf(c.from, sizeof(c.from), "SET BY YOU");
    } else if (cc < 0) std::snprintf(c.from, sizeof(c.from), "NO COUNTRY SET");
    else if (!l) std::snprintf(c.from, sizeof(c.from), "NO LIMIT KNOWN FOR %s", name.c_str());
    else if (l->metres > 0) {
        c.metres = l->metres;
        std::snprintf(c.from, sizeof(c.from), "%s", name.c_str());
    } else std::snprintf(c.from, sizeof(c.from), "%s: %s", name.c_str(), l->why);
    return c;
}

void ar_dress(ar::Session& s, float add_alpha, float cover, int style) {
    const HudTheme& th = hud_theme_current();
    ar::Palette pal;
    pal.next = rgb(th.accent);
    pal.after = rgb(th.data);
    pal.other = rgb(th.quiet);
    pal.ground = rgb(th.ground);
    pal.text = rgb(th.text);
    s.set_look(pal, true, true, true);
    s.set_add_alpha(add_alpha);
    s.set_cover(cover);
    s.set_style((ar::Look)style);
}

bool OSD::ar_command(const char* cmd) {
    bool ok;
    {
        std::lock_guard<std::mutex> l(ar_mu_);
        ensure(ar_, settings_);
        ar_->files.wait();   // (a best lap on its way into a course's file)
        // At the last picture's time: the pose is known up to it, not past it.
        std::string reply;
        ok = ar_->s.command(ar_->last_t, cmd, &reply);
        ar_reply_ = upper(reply);
        ar_area_ = area_state(*ar_);
        keep_area(*ar_);   // (deleted with nothing of the AR on: no picture's drawing does it)
        keep_course(*ar_, settings_);
    }
    signal_render(prof::kWakeOther);   // takes no lock
    return ok;
}

void OSD::ar_answer(const base::FcAnswer& q, uint64_t now) {
    ar_sei_us_ = now;
    if (q.cmd != 102) return;
    ar_answers_.add((double)q.t_us * 1e-6);
    ar_answers_hz_ = ar_answers_.hz();
}

// What the flight controller says of itself, for ar::need_of.
void OSD::ar_fc_facts(const MspTelemState& m, const uint64_t* us, uint64_t now, ar::Facts* k) const {
    const uint64_t sei = ar_sei_us_;
    std::memcpy(k->variant, m.variant, sizeof(k->variant));
    k->fc_alive = sei && now - sei < 3000000;
    for (int i = 0; i < MspOsd::kTelemGroups; i++) k->fc_alive |= us[i] && now - us[i] < 3000000;
    k->have_sensors = m.have_sensors;
    k->sensors = m.sensors | (settings_.get(hud::setting::ar_baro) ? 0 : 2);   // (not used: not missed)
    k->have_gps = m.have_gps;
    k->fix = m.fix != 0;
    k->sats = m.sats;
}

// Under osd_mutex. The quad linked: from the session where it follows it, else from its file.
OSD::ArNow OSD::ar_now(const char* mac) {
    ArNow n;
    const std::string id = quad_file(mac);
    std::lock_guard<std::mutex> l(ar_mu_);
    if (ar_courses_on_) ensure(ar_, settings_);   // (its course and best lap)
    if (ar_) {
        const ar::Session& s = ar_->s;
        n.recording = s.recording();
        n.lap = s.race().has_best();
        n.flown = s.ghost_lines().flights() > 0;
        n.turns_by = ar_->turns_by;
        n.area_known = s.area_known();
        n.course = s.course_id().empty() ? std::string() : s.course_name();
        if (ar_courses_on_) {
            if (const ar::Game* g = s.games().game(); g && g->own_course()) {   // (one the game made: its best is the game's own)
                n.best = g->best_text();
                n.lap = !n.best.empty();
            } else if (s.course_best() > 0) n.best = ar::format_time(s.course_best());
        } else if (ar_game_ && (int)s.games().id() == ar_game_ && s.games().game()) {
            n.best = s.games().game()->best_text();
            n.offers = s.games().game()->offers();
        }
    }
    if (!ar_) {   // (none is made for this: with one a recording begins)
        const std::string kept = settings_.get(hud::setting::ar_course_id);
        if (kept != arl_course_id_) {
            arl_course_id_ = kept;
            arl_course_.clear();
            if (!kept.empty())
                for (const ar::CourseInfo& c : ar::Library(settings_.get(hud::setting::ar_courses_dir)).list())
                    if (c.id == kept) arl_course_ = c.name;
        }
        n.course = arl_course_;
    }
    if (ar_ && !id.empty() && ar_->quad_id == id) n.quad = arl_quad_ = ar_->s.quad();
    else if (id != arl_quad_id_) {
        arl_quad_ = {};
        const std::string file = settings_.get(hud::setting::ar_quads_dir) + "/" + id;
        if (!id.empty()) ar::load_quad(file + ".txt", &arl_quad_);
        if (!id.empty()) {
            const ar::QuadOwn own = ar::load_own(file + ".own");
            arl_quad_ = own.given().over(arl_quad_);
            arl_quad_.lens |= own.lens_deg > 0;
        }
    }
    arl_quad_id_ = id;
    n.quad = arl_quad_;
    return n;
}

// The Companion's AR page (hud/ar_settings): the quad linked, and what is on its way to the files.
void OSD::ar_page_start() {
    ar_page_ = std::make_unique<ArSettings>(settings_, &ar_options_);
    ar_page_->linked = [this] {
        ArSettings::Quad q;
        pthread_mutex_lock(&osd_mutex);
        if (osd_vars.radio_link.state == gnd::kLinkUp && !analog_on()) q = { quad_file(osd_vars.radio_link.peer_mac), air_unit_.info.get("model"), air_unit_.info.get("sensor") };
        pthread_mutex_unlock(&osd_mutex);
        return q;
    };
    ar_page_->settle = [this] {
        std::lock_guard<std::mutex> l(ar_mu_);
        if (ar_) ar_->files.wait();
    };
    // Each game's own options, from its mod, as AR's panel has them.
    ar_page_->mods = [this] { return ar_mods(); };
    ar_page_->game_on = [this] {
        pthread_mutex_lock(&osd_mutex);
        const ArChoice c = ar_choice();
        pthread_mutex_unlock(&osd_mutex);
        const armod::Mod* m = c.mod_on();
        return m ? m->id : std::string();
    };
    ar_page_->busy = [this]() -> std::string { return msp_osd.get_telem().arm == 1 ? "not while the aircraft is armed" : ""; };
    configurator_->add_page(ar_page_.get());
    ar_courses_ = std::make_unique<ArCoursesPage>(settings_.get(hud::setting::ar_courses_dir));
    ar_courses_->busy = [this]() -> std::string {
        if (msp_osd.get_telem().arm == 1) return "not while the aircraft is armed";
        std::lock_guard<std::mutex> l(ar_mu_);
        if (!ar_) return "";
        if (ar_->s.recording()) return "a course is being recorded on the goggles";
        // A best lap just flown is written first: it is for the course as it is now.
        std::string id;
        double best = 0;
        if (ar_->s.take_best(&id, &best))
            ar_->files.run([dir = settings_.get(hud::setting::ar_courses_dir), id, best] { ar::Library(dir).set_best(id, best); });
        ar_->files.wait();
        return "";
    };
    ar_courses_->chosen = [this] {
        std::lock_guard<std::mutex> l(ar_mu_);
        return ar_ ? ar_->s.course_id() : settings_.get(hud::setting::ar_course_id);
    };
    ar_courses_->changed = [this](const std::string& id, bool gone) { ar_course_changed(id, gone); };
    configurator_->add_files(ar_courses_.get());
    ar_maps_page_ = std::make_unique<ArMapsPage>(ar_maps_);
    ar_maps_page_->busy = [this]() -> std::string { return msp_osd.get_telem().arm == 1 ? "not while the aircraft is armed" : ""; };
    ar_maps_page_->mods = [this] { ar_options_home(); return ar_mods(); };
    ar_maps_page_->changed = [this] {   // (the game that is on takes it with the next picture: ar_choice)
        pthread_mutex_lock(&osd_mutex);
        if (arp_open_) arp_refresh();
        pthread_mutex_unlock(&osd_mutex);
        signal_render(prof::kWakeOther);
    };
    configurator_->add_files(ar_maps_page_.get());

    const int mod_slot = armod::Library::kModSlot;
    ar_mods_page_ = std::make_unique<ArModsPage>(settings_.get(hud::setting::mods_dir));
    ar_mods_page_->card = [this] { return ar_card_mods_dir(); };
    // DVR > Format erases the card, the pilot's mods on it too: they are taken into the goggles' own
    // memory first, as many as fit in 8 MB of it, and go back to the card the next time the mods are
    // read (after the format, which restarts kestrel-gnd; at once if the format did not start).
    format_card_.on_card = [this](bool back) {
        if (back) { ar_mods_load(); return; }
        const std::string card = ar_card_mods_dir();
        if (card.empty()) return;
        int left = 0;
        const int kept = armod::move_mods(card, settings_.get(hud::setting::mods_dir), 8u << 20, &left);
        if (kept || left) printf("mods: before the format, %d taken off the SD card to be put back, %d too large to keep\n", kept, left);
    };
    ar_mods_page_->busy = [this]() -> std::string { return msp_osd.get_telem().arm == 1 ? "not while the aircraft is armed" : ""; };
    ar_mods_page_->mods = [this] { return ar_mods(); };
    ar_mods_page_->chosen = [this, mod_slot] { return ar_game_ == mod_slot ? ar_mod() : std::string(); };
    ar_mods_page_->changed = [this, mod_slot] {
        pthread_mutex_lock(&osd_mutex);
        ar_mods_load();
        if (ar_game_ == mod_slot && !ar_mods()->source(mod_slot, ar_mod())) ar_stop(mod_slot);   // (the one that was on is gone)
        if (arp_open_ && arp_mods_) arp_refresh();
        pthread_mutex_unlock(&osd_mutex);
        signal_render(prof::kWakeOther);
    };
    ar_mods_page_->choose = [this, mod_slot](const std::string& id) {
        pthread_mutex_lock(&osd_mutex);
        const bool can = id.empty() || ar_mods()->source(mod_slot, id);
        if (id.empty() && ar_game_ == mod_slot) ar_stop(mod_slot);
        else if (can && !id.empty()) ar_play_mod(id);
        if (arp_open_ && arp_mods_) arp_refresh();
        pthread_mutex_unlock(&osd_mutex);
        signal_render(prof::kWakeOther);
        return can;
    };
    configurator_->add_files(ar_mods_page_.get());
}

// The Companion wrote or deleted a course: the one raced is read again, or put away.
void OSD::ar_course_changed(const std::string& id, bool gone) {
    pthread_mutex_lock(&osd_mutex);
    arl_course_id_ = "?";   // (its name read again)
    {
        std::lock_guard<std::mutex> l(ar_mu_);
        if (ar_ && ar_->s.course_id() == id) {
            std::string reply;
            ar_->s.command(ar_->last_t, gone ? "none" : "select " + id, &reply);
            keep_course(*ar_, settings_);
        } else if (!ar_ && gone && settings_.get(hud::setting::ar_course_id) == id) {
            settings_.set(hud::setting::ar_course_id, std::string());
        }
    }
    if (arp_open_) arp_refresh();
    pthread_mutex_unlock(&osd_mutex);
    signal_render(prof::kWakeOther);
}

// It changed something: taken now, but for what says it waits for the next start.
void OSD::ar_page_taken() {
    std::set<std::string> quads;
    if (!ar_page_ || !ar_page_->changed(&quads)) return;
    pthread_mutex_lock(&osd_mutex);
    ar_ceiling_m_ = std::clamp(settings_.get(hud::setting::ar_ceiling_m), 0, 500);
    ar_gyro_ = std::clamp(settings_.get(hud::setting::ar_gyro), 0, 2);
    ar_sounds_ = std::clamp(settings_.get(hud::setting::ar_sounds), 0, 3);
    sound::GameSound::instance().loud(ar_sounds_);
    ar_room_.load(settings_.get(hud::setting::ar_room_m));
    ar_options_take();   // (a game's own options, set on the page of its group)
    if (!quads.empty()) arl_quad_id_ = "?";   // (read again)
    {
        std::lock_guard<std::mutex> l(ar_mu_);
        if (ar_) {
            take_live(*ar_, settings_);
            if (quads.count(ar_->quad_id)) ar_->quad_again = true;
        }
    }
    pthread_mutex_unlock(&osd_mutex);
}

bool OSD::ar_recording() {
    std::lock_guard<std::mutex> l(ar_mu_);
    return ar_ && ar_->s.recording();
}

void OSD::draw_ar(Frame& f) {
    const auto began = std::chrono::steady_clock::now();
    const bool gates_on = ar_courses_on_, signal_on = ar_signal_, home_on = ar_home_;
    const bool any = ar_on();
    // The air unit polls for them (base/ar_request.hpp), and while the strip or the panel says what the quad lacks.
    const bool said = ar_power_ && arm_seen_ != 1 && !analog_on();
    g_ar_gates.store(any || said, std::memory_order_relaxed);
    if (!any && said) {   // nobody else takes the answers
        std::vector<base::FcAnswer> q;
        base::fc_answers_take(&q);
        for (const base::FcAnswer& o : q) ar_answer(o, get_time_us());
    }
    if (!any || analog_on() || !dev) {
        // Nothing of it is on: the game that was out is put away, and a mod's own program ends with it.
        if (!any) {
            std::lock_guard<std::mutex> l(ar_mu_);
            if (ar_ && ar_->extras.game != ar::GameId::kNone) {
                ar_->extras.game = ar::GameId::kNone;
                ar_->extras.mod.reset();
                ar_->s.set_extras(ar_->extras);
                // Its models too, here and on the chip: up to 64 MB of them, and nothing is drawn any more that would drop them.
                ar_->scene.clear();
                if (canvas_->has_models()) canvas_->models(ar_->scene.stage.whole(), px_mvp_);
            }
            if (ar_) keep_saves(*ar_);
        }
        return;
    }
    if (test_ar_) {
        std::lock_guard<std::mutex> l(ar_mu_);
        ensure(ar_, settings_);
        ar_->lens_w = 1920;
        ar_->lens_h = 1080;
        place_ar_map(f, *ar_);
        test_ar_(&ar_->scene);
        draw_ar_scene(f, *ar_, true);
        return;
    }
    if (!hud_connected_ || !f.v_width || !f.v_height) {
        {
            std::lock_guard<std::mutex> l(ar_mu_);
            if (ar_) keep_saves(*ar_);
        }
        if (ar_map_) draw_ar_lost(f);
        return;
    }
    // Released before signal_render, which takes osd_mutex: the AR page's keys take the
    // two the other way round (osd_mutex, then ar_command's ar_mu_).
    std::unique_lock<std::mutex> l(ar_mu_);
    ensure(ar_, settings_);
    ArState& a = *ar_;

    // The lens: the picture's size, the camera's field of view; its tilt as learned.
    if (a.lens_w != (int)f.v_width || a.lens_h != (int)f.v_height) {
        a.lens_w = (int)f.v_width;
        a.lens_h = (int)f.v_height;
        a.share = 0;
    }
    // The share of the sensor the video mode shows, where the air unit says it (fov=).
    const air::CameraState cs = parts_.camera.state();
    const int shown = cs.video_mode >= 0 && cs.video_mode < 32 ? air_unit_.mode_fov[cs.video_mode] : 0;
    const double share = shown > 0 ? shown / 100.0 : 1.0;
    if (share != a.share) {
        a.share = share;
        a.s.set_picture(a.lens_w, a.lens_h, share);
    }
    a.s.set_tilt(msp_osd.cam_tilt_deg());

    // Worlds from models on the chip, where it has a depth buffer (KESTREL_AR_DRAW=old: every triangle worked out here).
    a.scene.stage.on = canvas_->has_models();

#ifdef KESTREL_AR_REPLAY
    if (const char* poses = getenv("KESTREL_AR_REPLAY")) {
        if (!a.replay_asked) {
            a.replay_asked = true;
            a.replay = std::make_unique<hud::ArReplay>();
            if (!a.replay->load(poses)) { a.replay.reset(); printf("ar replay: %s cannot be used\n", poses); }
        }
        const base::ReplayClock& clock = base::ReplayClock::get();
        const uint64_t start = clock.start_us, period = clock.period_us;
        std::shared_ptr<DecodedUnit> shown = dev->shown_picture();
        const uint64_t cap = shown ? shown->recv_ts : 0;   // when it was handed over
        if (!a.replay || !start || !period || cap + period < start) return;
        const HudTheme& th = hud_theme_current();
        ar::SceneState st;
        st.pal.next = rgb(th.accent);
        st.pal.after = rgb(th.data);
        st.pal.other = rgb(th.quiet);
        st.pal.ground = rgb(th.ground);
        st.pal.text = rgb(th.text);
        st.add_alpha = a.glow_alpha;
        st.cover = a.cover;
        static const char* const look = getenv("KESTREL_AR_LOOK");   // neon, lowpoly; else as it is set
        st.look = look ? (!strcmp(look, "neon") ? ar::Look::kNeon : ar::Look::kLowPoly) : (ar::Look)ar_style_;
        a.replay->frame(clock.pass, (int)((cap + period / 4 - std::min(cap, start)) / period), a.lens_w, a.lens_h, st, &a.scene);
        draw_ar_scene(f, a, true);
        l.unlock();
        ar_flips_.store(true, std::memory_order_relaxed);      // as over the live picture
        phase_lock_.store(true, std::memory_order_relaxed);
        signal_render(prof::kWakeAnim);
        return;
    }
#endif

    // The picture on the screen: its capture, on the air unit's clock and on ours.
    std::shared_ptr<DecodedUnit> pic = dev->shown_picture();
    uint64_t gcap = 0, acap = 0;
    if (pic && pic->slices) {
        gcap = pic->slices->frame_cap_us;
        acap = pic->slices->air_cap_us;
    }
    motion::ImuStream& imu = motion::ImuStream::get();
    const motion::ImuStream::Status st = imu.status();
    const uint64_t now = get_time_us();
    const bool new_pic = gcap != a.pic_cap;
    if (new_pic) {
        a.pic_cap = gcap;
        a.pic_us = now;
    }
    // The flight controller's answers as the air unit stamped them, from the video's SEI.
    base::fc_answers_take(&a.seiq);
    for (const base::FcAnswer& q : a.seiq) {
        ar_answer(q, now);
        a.sei_us = now;
        if (q.cmd != 102 || q.n < 12) continue;
        a.sei_imu_us = now;
        const int16_t g[3] = { (int16_t)(q.p[6] | q.p[7] << 8), (int16_t)(q.p[8] | q.p[9] << 8), (int16_t)(q.p[10] | q.p[11] << 8) };
        a.stand.add((double)q.t_us * 1e-6, g);
    }
    // Which gyro: the camera's when it has one, else the flight controller's; or as chosen (AR panel > Gyro).
    const bool stand_in = a.gyro.fc((ar::GyroFrom)ar_gyro_, (double)now * 1e-6, st.live, a.sei_imu_us ? (double)a.sei_imu_us * 1e-6 : -1, new_pic);
    // On the air unit's clock, and still on it while the video is out for a moment: the last
    // picture's time is held then (ar::AirClock).
    const bool stamped = gcap && acap;
    const bool air = a.air.take((st.live || stand_in) && stamped, (double)now * 1e-6);
    // A picture stamped well before the last (the radio's clock being found again): the
    // newest time held, and nothing from it - not its gyro, not its clocks' difference,
    // which times the flight controller's answers.
    double held_t = a.last_t;
    const bool stale = air && (!stamped || !a.pclock.take((double)acap * 1e-6, (double)now * 1e-6, &held_t));
    if (air && !stale) a.air_minus_ground = (int64_t)acap - (int64_t)gcap;
    if ((air ? 1 : 0) != a.clock) {   // another clock: what is known of the pose is not on it
        a.s.reset_pose();
        a.clock = air ? 1 : 0;
    }
    const double t = stale ? held_t : air ? (double)acap * 1e-6 : (double)(gcap ? gcap : now) * 1e-6;
    a.last_t = t;
    if (!stale) a.s.clock(t, (double)(gcap ? gcap : now) * 1e-6);
    follow_quad(a, f.link_copy.peer_mac, air_unit_.info.get("model"), air_unit_.info.get("sensor"), t);
    if (air && !stale && stand_in != a.stand_in) {
        a.stand_in = stand_in;
        a.s.gyro_reset(t);
        a.s.set_stand_in(t, stand_in);
        a.imu_losses = imu.losses_at((int64_t)acap);
        a.stand_losses = a.stand.losses();
        printf("ar: turning by the %s gyro\n", stand_in ? "flight controller's" : "camera's");
    }
    {
        const ar::Learned& k = a.s.quad();
        ar::Learned& s = a.stand_mount;
        if (k.tilt_deg != s.tilt_deg || k.yaw_deg != s.yaw_deg || k.roll_deg != s.roll_deg) {
            a.stand.set_mount(k.body_from_cam());
            s = k;
        }
    }
    a.turns_by = !air ? 0 : a.stand_in ? 2 : 1;
    auto at = [&](uint64_t ground_us) {
        return (double)((int64_t)ground_us + (air ? a.air_minus_ground : 0)) * 1e-6;
    };
    if (air && !stale) {
        if (a.stand_in) {
            if (a.stand.losses() != a.stand_losses) {
                a.s.gyro_gap(t);
                a.stand_losses = a.stand.losses();
            }
        } else if (st.resets != a.imu_resets) {   // the gyro started over
            a.imu_resets = st.resets;
            a.imu_losses = imu.losses_at((int64_t)acap);
            a.s.gyro_reset(t);
        }
        // Samples lost since the last picture: the turn over them is not in the orientation.
        const uint64_t losses = imu.losses_at((int64_t)acap);
        if (!a.stand_in && losses > a.imu_losses) {
            a.s.gyro_gap(t);
            a.imu_losses = losses;
        }
        motion::Quat q;
        if (a.stand_in ? a.stand.at(t, &q) : imu.orientation_at((int64_t)acap, &q)) {
            a.s.gyro(t, q);
            double u[3], n = 0, g2 = 0;
            if (!a.stand_in && imu.velocity_at((int64_t)acap, u, &n, &g2)) a.s.accel(t, ar::Vec3{ u[0], u[1], u[2] }, n, g2);
            // The eye: a whole picture (not one shown early, part decoded), when it is time
            // and the eye is free. Its buffer is held only until the eye has read it.
            const bool whole = !pic->early && (!pic->slices || pic->slices->complete.load());
            if (t < a.vsent_t) a.vsent_t = -1e9;   // the air clock started over
            if (t < a.gsent_t) a.gsent_t = -1e9;
            // (it is for north by the GPS alone, and for a lens not known yet)
            const bool travel = a.vision_on && ((!a.s.by_picture() && !a.s.placed(t) && !a.s.no_north(t)) || a.s.learning()) && t - a.vsent_t >= a.vision_period * 0.9;
            bool ground = a.ground_period > 0 && t - a.gsent_t >= a.ground_period * 0.9 && a.ground_eye.idle() && !a.s.learning() && !a.s.by_picture() && !a.s.together();
            if (ground) {
                const ar::Pose p = a.s.filter_pose(t);
                ground = p.pos && p.att && p.north;
                a.ground.q = p.q;
                a.ground.p = p.p;
                a.ground.epoch = a.s.epoch();
                a.ground.markers = a.s.markers();
                a.ground.day_m = a.s.markers_day_m();
            }
            auto keep = [&]() -> std::shared_ptr<void> { return pic->frame_ref ? pic->frame_ref : (pic->hold && pic->buf ? pic->hold(pic->buf) : nullptr); };
            if (whole && travel && a.vision.submit(pic, keep(), t, q, a.s.hfov(), nullptr)) a.vsent_t = t;
            if (whole && ground && a.ground_eye.submit(pic, keep(), t, q, a.s.hfov(), &a.ground)) a.gsent_t = t;
        }
        if (a.record_imu) {
            imu.take_raw(&a.rawq);
            for (const motion::ImuStream::Raw& r : a.rawq) a.s.imu_raw((double)r.t * 1e-6, r.w, r.a);
        }
        a.vision.drain(&a.vread);
        for (const ArVision::Reading& r : a.vread) {
            a.s.travel(r.t1, r.t2, r.dir, r.used, r.parallax90_deg);
            a.s.seen(r.t1, r.t2, r.turn, r.used, r.hfov, r.swims ? r.swim : nullptr);
        }
        a.ground_eye.drain(&a.found);
        for (const ArVision::Found& f : a.found) {
            for (const ar::Sighting& s : f.seen) a.s.sighted(s);
            a.s.correct(f.c, f.epoch);
        }
    }

    // The flight controller's answers that came since the last frame.
    uint64_t us[MspOsd::kTelemGroups];
    const MspTelemState m = msp_osd.polled(us);
    auto came = [&](unsigned g) {
        const int i = bit(g);
        if (!us[i] || us[i] == a.fed[i]) return false;
        a.fed[i] = us[i];
        return true;
    };
    // As the air unit stamped them, while they come so: the same ones as they reached us, up to
    // 30 ms late and unevenly, are left alone then.
    const bool exact = air && a.sei_us && now - a.sei_us < 2000000;
    a.s.set_exact_times(t, exact);
    if (came(MspTelem::G_ATT) && m.have_att && !exact)
        a.s.fc_attitude(at(us[bit(MspTelem::G_ATT)]), m.roll_deg, m.pitch_deg, m.heading_deg);
    if (came(MspTelem::G_GPS) && m.have_gps && !exact)   // Betaflight's fix byte is a flag: anything but 0 is a fix
    {
        a.s.gps(at(us[bit(MspTelem::G_GPS)]), m.lat, m.lon, m.fix ? 2 : 0, m.sats, m.gps_speed_kmh / 3.6, m.course_deg);
        if (m.fix && m.sats >= 6) a.s.gps_alt(at(us[bit(MspTelem::G_GPS)]), m.gps_alt_m);
    }
    // The flight controller's IMU, recorded (on the picture's clock as the rest).
    msp_osd.take_fc_imu(&a.fcq);
    // Always fed: Betaflight's accelerometer among them is the Kalman filter's velocity
    // (Session::fc_answer records them only while recording).
    if (air) for (const base::FcAnswer& q : a.seiq) a.s.fc_answer((double)q.t_us * 1e-6, q.cmd, q.p, q.n);
    if (a.rec) for (const MspOsd::FcImuAnswer& q : a.fcq) a.s.fc_imu(at(q.us), q.acc, q.gyro);
    // Armed or not, and a compass or not, before the height they change.
    if (m.have_arm) a.s.set_armed(t, m.armed);
    // The tricks read since the last picture: the playground's trick box scores them.
    for (motion::Trick tr; motion::Tricks::get().take_landed(&a.trick_seq, &tr);) a.s.trick(t, tr);
    if (m.have_sensors) a.s.set_compass(t, m.compass);
    // By the picture, with a GPS or without: with this picture's samples given above.
    if ((a.s.by_picture() || a.s.together()) && air && !stale) {
        a.ground_eye.drain(&a.places);
        for (const ArVision::Place& p : a.places) {
            ar_word_ = a.place_word = p.at.word;
            for (const ar::Sighting& s : p.seen) a.s.sighted(s);
            a.s.vio(p.at.s, p.at.flight);
        }
        if (t < a.place_t) a.place_t = -1e9;
        const bool whole = !pic->early && (!pic->slices || pic->slices->complete.load());
        if (whole && !a.s.learning() && t - a.place_t >= (a.s.together() ? a.ground_period : kPlaceS) * 0.9 && a.ground_eye.idle()) {
            ar::VioFeed feed;
            a.ground.markers = a.s.markers();
            a.ground.day_m = a.s.markers_day_m();
            a.s.take_feed(t, &feed);
            feed.lens_known = a.lens_set || a.lens_known > 0;
            std::shared_ptr<void> held = pic->frame_ref ? pic->frame_ref : (pic->hold && pic->buf ? pic->hold(pic->buf) : nullptr);
            if (a.ground_eye.submit(pic, std::move(held), t, a.s.hfov(), std::move(feed), a.s.together() ? &a.ground : nullptr)) a.place_t = t;
        }
    }
    if (came(MspTelem::G_ALT) && m.have_alt && !exact)
        a.s.height(at(us[bit(MspTelem::G_ALT)]), m.alt_m, m.vario_ms);
    if (a.rec && now - a.rec_flush_us > 1000000) {   // a second lost at most if the power goes
        a.files.tick();
        a.rec_flush_us = now;
        if (a.files.recording_full()) {
            printf("ar: recording stopped (the file is full size, or the partition nearly full)\n");
            a.rec_stop();
            a.record_imu = false;
            motion::ImuStream::get().raw_tap(false);
        }
    }

    // What is missing for the gates.
    {
        ar::Facts k;
        const air::UnitState& u = air_unit_;
        // Its info says it a moment after the link is up: given 5 s.
        if ((!u.info.kestrel && !u.stock) || u.takes_ar) a.no_ar_us = 0;
        else if (!a.no_ar_us) a.no_ar_us = now;
        k.unit_known = u.takes_ar || (a.no_ar_us && now - a.no_ar_us > 5000000);
        k.unit_takes_ar = u.takes_ar;
        ar_fc_facts(m, us, now, &k);
        if (a.s.quad().gps) k.gps_period_s = a.s.quad().gps_period_s;
        // The picture unless the quad has a GPS (ar::PlaceBy), whatever is on: a game turned on later finds it going.
        const bool can = ar_by_picture(ar_game_) && ar_area_ != 2;
        const bool armed = m.have_arm && m.armed;
        ar_room_.heard(k, a.place_by.fixed(), armed);
        const bool by_picture = a.place_by.picture(t, k, a.no_gps, can, ar_room_.now() > 0, armed, a.s.by_picture());
        ar_gps_fixed_ = a.place_by.fixed();
        if (by_picture != a.s.by_picture()) {
            a.s.set_by_picture(t, by_picture);
            ar_word_ = a.place_word = 0;
            printf("ar: the place by %s\n", by_picture ? "the picture" : "GPS and barometer");
        }
        // (it goes by the flight controller's gyro: none coming, as before)
        if (!armed) a.s.set_baro(t, settings_.get(hud::setting::ar_baro));
        a.s.set_together(t, a.together && a.sei_imu_us && now - a.sei_imu_us < 3000000);
        k.by_picture = by_picture && can;
        k.word = a.place_word;
        a.s.set_need(t, ar::need_of(k), m.sats);
    }

    a.s.set_layers(gates_on, signal_on, home_on);
    if (a.ceiling_m != ar_ceiling_m_ || a.zone_gen != zones::generation()) {
        a.ceiling_m = ar_ceiling_m_;
        a.zone_gen = zones::generation();
        a.extras.ceiling = ar_ceiling_of(a.ceiling_m);
    }
    const ar::Extras before = a.extras;
    ar_choice().extras(&a.extras);
    a.extras.area_m = a.area_m;
    if (a.extras.indoor != before.indoor || a.extras.room_m != before.room_m)
        printf("ar: by the picture, %s, room %.0f m\n", a.extras.indoor ? "in a room" : "outdoors", a.extras.room_m);
    a.extras.angle_mode = m.have_modes && !std::strcmp(m.mode, "ANGL");
    a.extras.coin_files = a.extras.area_files = true;
    a.s.set_extras(a.extras);
    follow_area(a);
    follow_coins(a);
    follow_mod(a);
    if (signal_on) follow_signal(a, f.link_copy, air_live_dbm(), link_warning_.level(), t, stale, now);

    // Arriving with no course out: one near here, said once.
    if (gates_on && !a.noticed && m.have_gps && m.fix && m.sats >= 6 && a.s.course_id().empty() && !a.s.recording() && !a.s.own_course()) {
        a.noticed = true;
        const std::vector<ar::CourseInfo> near = a.s.library().nearby(m.lat, m.lon, 300);
        if (!near.empty()) a.s.notify("course nearby: " + near[0].name, t);
    }

    // The pilot's switches: what they did since the last frame.
    auto run = [&](const char* cmd) {
        std::string reply;
        a.s.command(t, cmd, &reply);
        if (!reply.empty()) ar_reply_ = upper(reply);
        keep_course(a, settings_);
    };
    const uint64_t modes_us = us[bit(MspTelem::G_MODES)];
    const bool modes = modes_us && now - modes_us <= 2000000;
    if (modes) a.s.set_button(m.have_user);
    const bool for_it = gates_on || ar_game_ || a.s.area_maker().on();
    switch (a.user1.step(for_it && m.have_user && modes, m.user1, now)) {
    case ar::UserButton::kDown:  run("user1 down"); break;
    case ar::UserButton::kPress: run("user1 press"); break;
    case ar::UserButton::kHold:  run("user1 hold"); break;
    default: break;
    }
    if (a.user1_held && !a.user1.held()) run("user1 up");   // (let go, or not heard of any more)
    a.user1_held = a.user1.held();
    ar_area_ = area_state(a);

    // The scene, in the theme's colours.
    const HudTheme& th = hud_theme_current();
    ar_dress(a.s, a.glow_alpha, a.cover, ar_style_);
    // Drawn for the picture this frame will go up with, not the one shown now (HudLead).
    double lead = 0;
    if (air && !stale) {
        uint64_t gen = 0, cap = 0, vb = 0;
        if (dev->hud_with_picture(&gen, &cap, &vb)) {
            if (vb) a.lead.lit(gen, (double)cap * 1e-6, (double)vb * 1e-6);
            else a.lead.lit(gen, (double)cap * 1e-6);
        }
        a.lead.drawn(dev->last_osd_gen() + 1, t);
        lead = a.lead.lead(t);
        if (now - a.lead_log_us > 10000000) {
            a.lead_log_us = now;
            printf("ar: the HUD goes up with pictures %.1f ms after the one it is drawn for; the camera's samples reach all but %.1f ms of that (%d frames)\n",
                   a.lead.lead() * 1e3, a.ahead_n ? a.ahead_left_us * 1e-3 / a.ahead_n : 0.0, a.ahead_n);
            a.ahead_n = 0;
            a.ahead_left_us = 0;
            const armod::Waits w = armod::take_waits();
            if (a.drawn_n)
                printf("ar: %d HUD pictures, %.1f ms of the processor's each (%.1f the most); the game waited for in %d: %.2f ms each, %.1f the most, late in %d\n", a.drawn_n,
                       a.drawn_ms / a.drawn_n, a.drawn_most_ms, w.pictures, w.pictures ? w.ms / w.pictures : 0.0, w.most_ms, w.late);
            a.drawn_n = 0;
            a.drawn_ms = a.drawn_most_ms = 0;
        }
    }
    // The camera's turn up to then by its own samples, which are ahead of the pictures.
    if (lead > 0 && air && !stale && !a.stand_in) {
        motion::Quat turn;
        int64_t newest = 0;
        if (imu.turn_ahead((int64_t)acap, (int64_t)acap + (int64_t)std::llround(lead * 1e6), &turn, &newest)) {
            a.s.ahead(t, t + lead, turn);
            a.ahead_n++;
            a.ahead_left_us += std::max<int64_t>(0, (int64_t)acap + (int64_t)std::llround(lead * 1e6) - newest);
        }
    }
    place_ar_map(f, a);
    a.s.frame(t + lead, &a.scene);
    ar_hear(a.s, ar_choice());
    if (ar_map_ && a.pic_us && now - a.pic_us > 1500000) a.s.lost_scene(&a.scene);   // the picture stands still
    {
        std::string id;
        double best = 0;
        if (a.s.take_best(&id, &best))
            a.files.run([dir = settings_.get(hud::setting::ar_courses_dir), id, best] { ar::Library(dir).set_best(id, best); });
    }
    // ar_test_patches: four squares in a row, two thirds down the picture (see the setting).
    if (a.patches) {
        const float s = a.lens_h * 0.11f, y0 = a.lens_h * 0.6f, gap = s * 0.5f;
        const float x0 = a.lens_w * 0.5f - 2 * s - 1.5f * gap;
        const float al[4] = { 0.0f, 0.5f, 1.0f, 0.0f };
        for (int k = 0; k < 4; k++) {
            const float* c = k == 3 ? th.data : th.accent;
            const float x = x0 + k * (s + gap);
            const float q[6][2] = { { x, y0 }, { x + s, y0 }, { x + s, y0 + s }, { x, y0 }, { x + s, y0 + s }, { x, y0 + s } };
            for (const auto& v : q) a.scene.mesh.vertex(v[0], v[1], c[0], c[1], c[2], al[k]);
        }
    }

    draw_ar_scene(f, a, m.armed);
    // Gates on the live picture: a frame for every picture, else they stand still on every
    // other one at 100 Hz (the 12-10 21:27 flight: drawn 60 times a second, they shook).
    const bool every_picture = air && a.scene.world;
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
    a.drawn_n++;
    a.drawn_ms += ms;
    a.drawn_most_ms = std::max(a.drawn_most_ms, ms);
    l.unlock();
    if (every_picture) {
        ar_flips_.store(true, std::memory_order_relaxed);
        phase_lock_.store(true, std::memory_order_relaxed);
    }
    signal_render(prof::kWakeAnim);        // its rings and racing line move
}

// Where the mini-map goes: top left under the strip, the race's lap counter's other side.
void OSD::place_ar_map(Frame& f, ArState& a) {
    ArView v{ a.scene, a.lens_w, a.lens_h };
    dev->picture_rect(f.screen_w, f.screen_h, v.x, v.y, v.w, v.h);
    v.place_map(f.s);
    v.box(&a.s);
    a.map_x = v.map_x;
    a.map_y = v.map_y;
    a.map_size = v.map_size;
}

// The link is down, or no picture has come since it was up: the mini-map alone, as the flight
// left it.
void OSD::draw_ar_lost(Frame& f) {
    std::lock_guard<std::mutex> l(ar_mu_);
    if (!ar_ || !ar_->lens_w || f.is_menu_open) return;
    place_ar_map(f, *ar_);
    if (ar_->s.lost_scene(&ar_->scene)) draw_ar_scene(f, *ar_, true);
}

// Under ar_mu_.
void OSD::draw_ar_scene(Frame& f, ArState& a, bool armed) {
    if (f.image) return;   // VIDEO > Image: nothing over the picture
    ArView v{ a.scene, a.lens_w, a.lens_h };
    dev->picture_rect(f.screen_w, f.screen_h, v.x, v.y, v.w, v.h);
    v.map_x = a.map_x;
    v.map_y = a.map_y;
    v.map_size = a.map_size;
    v.armed = armed;
    v.by_picture = a.s.by_picture();
    v.patches = a.patches;
    v.making = ar_area_ == 2;
    v.gates = ar_courses_on_;
    v.signal = ar_signal_;
    v.home = ar_home_;
    v.game = ar_game_;
    if (ar_game_ || ar_gates_) v.game_name = ar_choice().game_name();
    v.room_m = ar_room_.now();
    v.said = ui_strip_ >= 0.5f;
    paint_ar_scene(f, v);
}

void OSD::paint_ar_scene(Frame& f, const ArView& a) {
    const bool armed = a.armed;
    const HudTheme& th = hud_theme_current();
    const bool gates_on = a.gates;
    // Onto the screen: the picture's pixels into picture_rect.
    const int W = f.screen_w, H = f.screen_h;
    const int px = a.x, py = a.y, pw = a.w, ph = a.h;
    const float top = (float)(H - py - ph);
    const float sx = (float)pw / (float)a.lens_w, sy = (float)ph / (float)a.lens_h;
    px_begin(W, H, 0, 0, 1.0f, 1.0f);
    // By the matrix, not vertex by vertex: x to px + x sx, y to GL's, up: H - top - y sy.
    float m[16];
    for (int k = 0; k < 4; k++) {
        m[k] = px_mvp_[k] * sx;
        m[4 + k] = px_mvp_[4 + k] * -sy;
        m[8 + k] = px_mvp_[8 + k];
        m[12 + k] = px_mvp_[12 + k] + px_mvp_[k] * (float)px + px_mvp_[4 + k] * ((float)H - top);
    }
    if (a.scene.stage.on) canvas_->models(a.scene.stage.whole(), m);
    if (a.scene.mesh.vertices()) {
        canvas_->triangles(a.scene.mesh.v.data(), a.scene.mesh.vertices(), m);
        canvas_->set_transform(px_mvp_);
    }
#ifdef KESTREL_AR_REPLAY
    // KESTREL_AR_SHOTS=DIR:N,N,...: what is drawn at those pictures of the first pass, as RGBA rows from the bottom.
    static const char* const shots = getenv("KESTREL_AR_SHOTS");
    if (shots && ar_ && ar_->replay) {
        static std::vector<int> want;
        static std::string dir;
        if (dir.empty()) {
            const char* p = strchr(shots, ':');
            dir.assign(shots, p ? (size_t)(p - shots) : strlen(shots));
            while (p) { want.push_back(atoi(p + 1)); p = strchr(p + 1, ','); }
        }
        const int n = ar_->replay->picture();
        const auto at = std::find(want.begin(), want.end(), n);
        if (at != want.end()) {
            want.erase(at);
            std::vector<uint8_t> px((size_t)W * (size_t)H * 4);
            canvas_->read_drawn(W, H, px.data());
            if (FILE* o = fopen((dir + "/" + std::to_string(n) + "-" + std::to_string(W) + "x" + std::to_string(H) + ".rgba").c_str(), "wb")) { fwrite(px.data(), 1, px.size(), o); fclose(o); }
        }
    }
#endif

    // The next two gates' numbers, on plates of the theme's ground.
    for (const ar::Plate& p : a.scene.plates) {
        const float x = (float)px + p.x * sx, y = top + p.y * sy, s = p.size * sy;
        const float c[3] = { p.colour.r, p.colour.g, p.colour.b };
        px_fill(x - s * 0.5f, y - s * 0.5f, s, s, th.ground, 0.78f * p.alpha);
        px_text(std::to_string(p.number).c_str(), x, y + s * 0.3f, s * 0.8f, 1, c, p.alpha);
    }

    if (a.patches) {
        const float s = a.lens_h * 0.11f, y0 = a.lens_h * 0.6f, gap = s * 0.5f;
        const float x0 = a.lens_w * 0.5f - 2 * s - 1.5f * gap;
        for (int k = 0; k < 4; k++) {
            const std::string n = std::to_string(k + 1);
            px_text(n.c_str(), (float)px + (x0 + k * (s + gap) + s / 2) * sx, top + (y0 + s * 1.45f) * sy, 40.0f * sy, 1, th.text, 1.0f);
        }
    }

    // The race, top centre under the strip: the lap and its time with how it goes against
    // the best (green ahead, amber behind - fixed colours, as the canopy's warnings), then
    // the course, the best, the next gate and how far.
    const ar::RaceText& r = a.scene.race;
    const float u = (float)ph / 1080.0f * f.s;
    const float cx = (float)px + pw * 0.5f;
    // Something missing, or the quad being learned: said with a course out, and without one on
    // the ground where the strip does not say it already (AR Gates left on is no reason to have it in every flight's picture).
    struct Panel { float x0 = 0, y0 = 0, x1 = 0, y1 = 0; } panels[5];   // where they are drawn, for home's text
    const bool missing = !r.need.empty(), learning = !missing && r.learning >= 0;
    const ar::GameText& game = a.scene.game;
    static const float kAhead[3] = { 0.35f, 1.0f, 0.45f }, kBehind[3] = { 1.0f, 0.72f, 0.15f }, kOver[3] = { 1.0f, 0.35f, 0.28f };
    if (game.show && !missing && !learning) {   // a game: its figure, the rest under it, the time left
        const char* sub = r.no_heading ? "NO HEADING YET: FLY FORWARD A FEW SECONDS" : game.sub;
        const bool warn = game.warn || r.no_heading;
        const float y0 = top + 120.0f * u, w = std::max(300.0f * u, std::max(px_text_w(game.title, 46.0f * u), px_text_w(sub, 18.0f * u)) + 64.0f * u);
        panels[0] = { cx - w * 0.5f, y0, cx + w * 0.5f, y0 + 86.0f * u };
        px_fill(cx - w * 0.5f, y0, w, 86.0f * u, th.ground, a.plate);
        px_text(game.title, cx, y0 + 48.0f * u, 46.0f * u, 1, warn && !r.no_heading ? kBehind : th.text, 1.0f);
        px_text(sub, cx, y0 + 74.0f * u, 18.0f * u, 1, warn ? kBehind : th.quiet, 0.95f);
        if (game.bar >= 0) {
            px_fill(cx - w * 0.5f, y0 + 82.0f * u, w, 4.0f * u, th.quiet, 0.35f);
            px_fill(cx - w * 0.5f, y0 + 82.0f * u, w * std::min(1.0f, game.bar), 4.0f * u, game.bar < 0.25f ? kBehind : th.accent, 1.0f);
        }
    } else if ((r.show || game.show || ((missing || learning) && !armed && !a.said)) && !r.summary.show) {
        char lap[48], sub[128], delta[16] = "";
        if (r.recording) {
            std::snprintf(lap, sizeof(lap), "RECORDING");
            std::snprintf(sub, sizeof(sub), "%d %s    HOLD TO FINISH", r.gates, r.gates == 1 ? "GATE" : "GATES");
            if (missing) std::snprintf(sub, sizeof(sub), "%s", r.need.c_str());
        } else if (missing) {
            std::snprintf(lap, sizeof(lap), "NO %s", name_on(a.making, gates_on, a.game_name.c_str(), a.signal, a.home));
            std::snprintf(sub, sizeof(sub), "%s", r.need.c_str());
        } else if (learning) {
            std::snprintf(lap, sizeof(lap), "LEARNING THIS QUAD  %d%%", r.learning);
            if (gates_on && !a.making) std::snprintf(sub, sizeof(sub), "FLY AND TURN FOR A MINUTE: GATES AND LAPS START BY THEMSELVES");
            else if (a.room_m >= 0 && a.by_picture) std::snprintf(sub, sizeof(sub), "FLY AND LOOK LEFT AND RIGHT: %s STARTS BY ITSELF", name_on(false, false, a.game_name.c_str(), a.signal, a.home));
            else std::snprintf(sub, sizeof(sub), "FLY AND TURN FOR A MINUTE: %s STARTS BY ITSELF", name_on(a.making, false, a.game_name.c_str(), a.signal, a.home));
        } else {
            if (r.in_lap) std::snprintf(lap, sizeof(lap), "LAP %d   %s", r.lap, ar::format_time(r.lap_s).c_str());
            else std::snprintf(lap, sizeof(lap), "GATE 1 TO START");
            if (r.in_lap && r.has_delta)   // U+2212 minus
                std::snprintf(delta, sizeof(delta), "%s%.2f", r.delta_s < 0 ? "\xE2\x88\x92" : "+", std::fabs(r.delta_s));
            const std::string name = r.course.empty() ? std::string() : upper(r.course) + "    ";
            if (r.dist_m < 0) std::snprintf(sub, sizeof(sub), "%sNO GPS", name.c_str());
            else if (r.no_heading) std::snprintf(sub, sizeof(sub), "%sNO HEADING YET: FLY FORWARD A FEW SECONDS", name.c_str());
            else std::snprintf(sub, sizeof(sub), "%sBEST %s    GATE %d/%d  %.0f M", name.c_str(),
                               r.best_s > 0 ? ar::format_time(r.best_s).c_str() : "--.--", r.gate, r.gates, r.dist_m);
        }
        const float y0 = top + 120.0f * u;
        const float wl = px_text_w(lap, 46.0f * u), wd = delta[0] ? px_text_w(delta, 30.0f * u) + 18.0f * u : 0.0f;
        const float w = std::max(wl + wd, px_text_w(sub, 18.0f * u)) + 64.0f * u;
        panels[0] = { cx - w * 0.5f, y0, cx + w * 0.5f, y0 + 86.0f * u };
        px_fill(cx - w * 0.5f, y0, w, 86.0f * u, th.ground, a.plate);
        px_text(lap, cx - wd * 0.5f, y0 + 48.0f * u, 46.0f * u, 1, th.text, 1.0f);
        if (delta[0])
            px_text(delta, cx - wd * 0.5f + wl * 0.5f + 18.0f * u, y0 + 46.0f * u, 30.0f * u, 0,
                    r.delta_s < 0 ? kAhead : kBehind, 1.0f);
        const bool warn = missing || (!r.recording && !learning && (r.dist_m < 0 || r.no_heading));
        px_text(sub, cx, y0 + 76.0f * u, 18.0f * u, 1, warn ? kBehind : th.quiet, 0.95f);
    }
    // The lap counter, top right: the lap being flown (or how many are done), a block for
    // each lap of this flight - the best in the accent, as the HUD's meters - and the last.
    if (r.show && !r.recording && !r.summary.show && (r.in_lap || !r.laps.empty())) {
        const float w = 250.0f * u, h = 86.0f * u;
        const float x1 = (float)px + pw - 48.0f * u, x0 = x1 - w, y0 = top + 120.0f * u;
        panels[1] = { x0, y0, x1, y0 + h };
        px_fill(x0, y0, w, h, th.ground, 0.62f);
        px_fill(x0 + 14.0f * u, y0, w - 28.0f * u, 3.0f * u, th.accent, 0.9f);
        char b[32];
        px_text("LAP", x0 + 22.0f * u, y0 + 30.0f * u, 18.0f * u, 0, th.quiet, 0.95f);
        std::snprintf(b, sizeof(b), "%d", r.in_lap ? r.lap : (int)r.laps.size());
        px_text(b, x0 + 22.0f * u, y0 + 76.0f * u, 50.0f * u, 0, th.text, 1.0f);
        const int n = (int)r.laps.size();
        if (n) {
            std::snprintf(b, sizeof(b), "%d DONE", n);
            px_text(b, x1 - 22.0f * u, y0 + 30.0f * u, 18.0f * u, 2, th.quiet, 0.95f);
            const int best = (int)(std::min_element(r.laps.begin(), r.laps.end()) - r.laps.begin());
            const int shown = std::min(n, 10);
            const float bw = 12.0f * u, gap = 4.0f * u;
            for (int k = 0; k < shown; k++) {
                const int i = n - shown + k;
                const float bx = x1 - 22.0f * u - (shown - k) * (bw + gap) + gap;
                px_fill(bx, y0 + 42.0f * u, bw, 12.0f * u, i == best ? th.accent : th.quiet, i == best ? 1.0f : 0.7f);
            }
            std::snprintf(b, sizeof(b), "LAST %s", ar::format_time(r.laps.back()).c_str());
            px_text(b, x1 - 22.0f * u, y0 + 76.0f * u, 18.0f * u, 2, th.text, 0.95f);
        }
    }

    // Landed: the flight's race on a card - under the tricks' card when that one is up, at
    // the top while Betaflight's STATS page is - the best lap (NEW BEST if it beat the
    // course's before this flight), the laps, the average, the last, the time in all, and a
    // bar for each lap, as long as it took (the best in the accent).
    if (r.summary.show) {
        const ar::RaceText::Summary& m = r.summary;
        const float sn = (float)m.since;
        auto ramp = [](float x) { return x < 0 ? 0.0f : x > 1 ? 1.0f : x; };
        const float al = ramp(sn / 0.25f) * ramp(((float)ar::Session::kSummaryS - sn) / 0.6f);
        const float cw = 1180.0f * u, ch = 196.0f * u;
        const float x0 = cx - cw / 2;
        const bool stats = msp_osd.stats_page();
        const motion::TrickView tv = motion::Tricks::get().view((int64_t)get_time_ms());
        const bool tcard = motion::Tricks::get().mode() != motion::Tricks::kOff && tv.on && tv.summary;
        const float tricks_y = stats ? top + 34.0f * u : top + ph * 0.30f - 75.0f * u;
        const float y0 = tcard ? tricks_y + 150.0f * u + 18.0f * u : stats ? top + 34.0f * u : top + ph * 0.30f - ch / 2;
        panels[2] = { x0, y0, x0 + cw, y0 + ch };
        px_fill(x0, y0, cw, ch, th.ground, 0.82f * al);
        px_frame(x0, y0, cw, ch, std::max(1.0f, 3.0f * u), th.accent, 0.55f * al);
        px_fill(x0 + 20.0f * u, y0, cw - 40.0f * u, 4.0f * u, th.accent, al);
        char b[96];
        std::snprintf(b, sizeof(b), "RACE%s%s", m.course.empty() ? "" : "  \xC2\xB7  ", upper(m.course).c_str());
        px_text(b, x0 + 40.0f * u, y0 + 52.0f * u, 22.0f * u, 0, th.quiet, al);
        px_text("BEST LAP", x0 + 40.0f * u, y0 + 84.0f * u, 18.0f * u, 0, th.quiet, al);
        px_text_fx(ar::format_time(m.best).c_str(), x0 + 40.0f * u, y0 + 160.0f * u, 74.0f * u, 0, th.text, al,
                   th.accent, m.new_best ? ramp((sn - 0.8f) / 0.3f) : 0.0f);
        if (m.new_best && m.before > 0 && sn > 0.8f) {
            const float ba = al * ramp((sn - 0.8f) / 0.2f);
            px_fill(x0 + 330.0f * u, y0 + 104.0f * u, 168.0f * u, 46.0f * u, th.accent, ba);
            static const float kInk[3] = { 0.02f, 0.05f, 0.08f };
            px_text("NEW BEST", x0 + 414.0f * u, y0 + 136.0f * u, 24.0f * u, 1, kInk, ba);
        } else if (m.before > 0) {
            std::snprintf(b, sizeof(b), "BEST BEFORE %s", ar::format_time(m.before).c_str());
            px_text(b, x0 + 330.0f * u, y0 + 136.0f * u, 20.0f * u, 0, th.quiet, al * ramp((sn - 0.8f) / 0.2f));
        }
        // The figures, one after the other.
        const float fx = x0 + 560.0f * u;
        const char* label[4] = { "LAPS", "AVERAGE", "LAST", "TOTAL" };
        std::string val[4] = { std::to_string(m.laps.size()), ar::format_time(m.avg), ar::format_time(m.last),
                               ar::format_time(m.total) };
        for (int k = 0; k < 4; k++) {
            const float fa = al * ramp((sn - 0.35f - 0.18f * k) / 0.3f);
            px_text(label[k], fx + 150.0f * u * k, y0 + 52.0f * u, 19.0f * u, 0, th.quiet, fa);
            px_text_fx(val[k].c_str(), fx + 150.0f * u * k, y0 + 96.0f * u, 32.0f * u, 0, th.text, fa);
        }
        // The laps as bars, from the bottom up, as long as each took against the slowest.
        const int n = (int)m.laps.size(), shown = std::min(n, 24);
        if (shown > 0) {
            double hi = 0, lo = 1e9;
            for (double l : m.laps) { hi = std::max(hi, l); lo = std::min(lo, l); }
            const int best = (int)(std::min_element(m.laps.begin(), m.laps.end()) - m.laps.begin());
            const float area = cw - (fx - x0) - 40.0f * u, gap = 6.0f * u;
            const float bw = std::min(34.0f * u, area / shown - gap), base = y0 + ch - 22.0f * u, full = 60.0f * u;
            for (int k = 0; k < shown; k++) {
                const int i = n - shown + k;
                const float rise = ramp((sn - 1.0f - 0.05f * k) / 0.25f);
                const double f0 = hi > lo ? 0.35 + 0.65 * (m.laps[i] - lo * 0.9) / (hi - lo * 0.9) : 1.0;
                const float bh = (float)std::min(1.0, f0) * full * rise;
                px_fill(fx + k * (bw + gap), base - bh, bw, bh, i == best ? th.accent : th.data, (i == best ? 1.0f : 0.75f) * al);
            }
        }
        // (moving: the wake at the end, after ar_mu_ is let go, keeps it drawn)
    }

    // Its heading being put right: whatever is on turns with it. Under the panels, over the ceiling.
    float under = panels[0].x1 > 0 ? panels[0].y1 : top + 120.0f * u;
    const bool waiting = r.waiting && !missing && !learning && !(panels[0].x1 > 0);   // (the panel says it itself)
    if ((r.turning || waiting) && !r.summary.show) {
        const char* say = waiting ? "NO HEADING YET: FLY FORWARD A FEW SECONDS" : "INACCURATE HEADING: FLY A BIT TO SETTLE IT";
        const float size = 26.0f * u, w = px_text_w(say, size) + 48.0f * u, h = 46.0f * u, y0 = under + (panels[0].x1 > 0 ? 8.0f * u : 0.0f);
        panels[4] = { cx - w * 0.5f, y0, cx + w * 0.5f, y0 + h };
        px_fill(cx - w * 0.5f, y0, w, h, th.ground, 0.72f);
        px_text(say, cx, y0 + 32.0f * u, size, 1, kBehind, 1.0f);
        under = y0 + h;
    }

    // The ceiling's figure, under the panels.
    if (a.scene.ceiling.text[0] && !r.summary.show) {
        const ar::CeilingText& c = a.scene.ceiling;
        const float size = (c.level == 2 ? 32.0f : 24.0f) * u, w = px_text_w(c.text, size);
        const float y = under + size + 14.0f * u;
        panels[3] = { cx - w * 0.5f, y - size, cx + w * 0.5f, y + 8.0f * u };
        px_text_fx(c.text, cx, y, size, 1, c.level == 2 ? kOver : c.level ? kBehind : th.text, 1.0f);
    }

    // The mini-map's words: north, how far its edge is, and once the video is gone where the
    // quad was last seen.
    if (a.scene.map.show) {
        const ar::MapText& t = a.scene.map;
        const float x0 = (float)px + a.map_x, y0 = top + a.map_y, s = a.map_size;
        px_text_fx("N", x0 + s * 0.5f, y0 + 22.0f * u, 18.0f * u, 1, th.text, 0.95f);
        px_text_fx(t.range, x0 + s - 8.0f * u, y0 + s - 9.0f * u, 16.0f * u, 2, th.text, 0.95f);
        if (t.line[0]) px_text_fx(t.line, x0, y0 + s + 34.0f * u, 26.0f * u, 0, kBehind, 1.0f);
    }

    // The ghost's and the rabbit's names, with the gap.
    for (int i = 0; i < a.scene.labels; i++) {
        const ar::Label& t = a.scene.label[i];
        const float c[3] = { t.colour.r, t.colour.g, t.colour.b };
        px_text_fx(t.text, (float)px + t.x * sx, top + t.y * sy, t.size * u, 1, c, t.alpha);
    }

    // Home's distance, over its post or by its arrow; under the race's panels where it would
    // run into one.
    if (a.scene.home.show) {
        const ar::HomeText& h = a.scene.home;
        const float k = (float)ph / 1080.0f, x = (float)px + h.x * sx;
        float y = top + h.y * sy;
        char b[32];
        std::snprintf(b, sizeof(b), h.none_in_fc ? "NO RESCUE HOME  %.0f M" : "HOME %.0f M", h.dist_m);
        const float w = px_text_w(b, 24.0f * k) + 20.0f * k, half = 18.0f * k, gap = 8.0f * k;
        for (const Panel& p : panels)
            if (p.x1 > p.x0 && x + w * 0.5f + gap > p.x0 && x - w * 0.5f - gap < p.x1 && y + half + gap > p.y0 && y - half - gap < p.y1)
                y = p.y1 + half + gap;
        px_fill(x - w * 0.5f, y - half, w, 2 * half, th.ground, 0.7f);
        const float amber[3] = { ar::kWarn.r, ar::kWarn.g, ar::kWarn.b };
        px_text(b, x, y + 9.0f * k, 24.0f * k, 1, h.none_in_fc ? amber : th.text, 1.0f);
    }

    // A lap's time, or what a switch or the menu just did: with or without a course.
    if (r.flash.empty() && game.show && game.flash[0])
        px_text_fx(game.flash, cx, top + ph * 0.34f, 54.0f * u, 1, game.good ? th.accent : th.text, 1.0f);
    if (!r.flash.empty())
        px_text(upper(r.flash).c_str(), cx, top + ph * 0.34f, (r.flash.size() > 18 ? 40.0f : 60.0f) * u, 1,
                r.flash_best ? th.accent : th.text, 1.0f);
    px_flush();
    canvas_->set_transform(f.mvp_hud_c);   // as draw_shade left it, for what draws next
    canvas_->set_fade(1.0f);
}

// ---- AR's panel > AR Courses: the page ----------------------------------------------------
//
// What to race, before taking off: record a new course (then USER1 drops the gates), the
// courses near here - within 2 km, nearest first, by the GPS - to race, the one out put
// away. Left twice on a course deletes it. Picking anything closes the menu, to fly.

// ---- A mod's own page > REMOVE THIS MOD: the same page, with the mods the pilot put on ----
//
// Each is a card of the panel too, where it is turned on and has its options; this is where one is
// read about and taken off the goggles.
//
// One row each, with who made it and for which receivers; one that cannot be played says why.
// Enter turns one on (or, on the one that is on, off); Left twice takes it off the goggles.
void OSD::arp_open_mods() {
    if (msp_osd.get_telem().arm != 1) ar_mods_load();   // (a card put in since. Not in flight: every mod on the card is read, and the HUD stands still for it)
    if (ar_game_ == armod::Library::kModSlot && !ar_mods()->source(armod::Library::kModSlot, ar_mod())) ar_stop(armod::Library::kModSlot);
    arp_open_ = true;
    arp_mods_ = true;
    arp_sel_ = 0;
    arp_confirm_.clear();
    arp_refresh();
    for (size_t i = 0; i < arp_rows_.size(); i++) if (arp_rows_[i].kind == ArRow::kMod && arp_rows_[i].current) arp_sel_ = (int)i;   // (come from its page)
    printf("menu: AR mods open\n");
}

void OSD::arp_open() {
    arp_open_ = true;
    arp_mods_ = false;
    arp_sel_ = 0;
    arp_confirm_.clear();
    arp_refresh();
    printf("menu: AR courses open\n");
}

// Under osd_mutex.
void OSD::arp_refresh() {
    if (arp_mods_) {
        // By kind, each under its heading: the kinds this fpvOS takes, then what is of none of them.
        std::vector<ArRow> rows;
        const auto mods = ar_mods();
        const std::string on = ar_game_ == armod::Library::kModSlot ? ar_mod() : std::string();
        const std::vector<const armod::Mod*> all = mods->removable();
        auto list = [&](const char* heading, const char* under, const std::function<bool(const armod::Mod&)>& of) {
            bool any = false;
            for (const armod::Mod* m : all) {
                if (!of(*m)) continue;
                if (!any) rows.push_back({ ArRow::kNote, "", heading, under, false });
                any = true;
                std::string d;
                if (!m->ok()) d = m->problem;
                else {
                    const armod::Manifest& f = m->pkg->m;
                    d = "VERSION " + upper(f.version) + (f.author.empty() ? "" : "   BY " + upper(f.author));
                    if (!m->included.empty()) d += "   AN UPDATE: TAKEN OFF, " + upper(m->included) + " IS BACK";
                    if (!f.help.empty()) d += "   " + upper(f.help.substr(0, f.help.find('.')));
                }
                rows.push_back({ ArRow::kMod, m->id, upper(m->name), d,
                                 m->slot < 0 ? m->id == on : m->slot ? ar_game_ == m->slot : ar_gates_, !m->ok(), m->path });
            }
        };
        for (const armod::ModKind& k : armod::kModKinds)
            list(k.names, "", [&](const armod::Mod& m) { return m.kind == k.id; });   // (one that is not used yet says so itself)
        list("OTHER", "NOT FOR THIS fpvOS, OR NOT A MOD", [](const armod::Mod& m) { return !armod::mod_kind(m.kind); });
        if (rows.empty()) rows.push_back({ ArRow::kNote, "", "NO MODS PUT ON", "PUT ONE ON WITH THE FPVOS COMPANION, OR IN THE FOLDER FPVOS/MODS ON THE SD CARD", false });
        arp_title_ = std::any_of(all.begin(), all.end(), [](const armod::Mod* m) { return !m->included.empty(); }) ? "MODS AND UPDATES PUT ON" : "THIRD-PARTY MODS";
        arp_rows_ = rows;
        arp_sel_ = std::max(0, std::min(arp_sel_, (int)arp_rows_.size() - 1));
        // (a heading is not a place for the cursor: the mod under it, or the one over it)
        while (arp_sel_ + 1 < (int)arp_rows_.size() && arp_rows_[arp_sel_].kind == ArRow::kNote) arp_sel_++;
        while (arp_sel_ > 0 && arp_rows_[arp_sel_].kind == ArRow::kNote) arp_sel_--;
        return;
    }
    uint64_t us[MspOsd::kTelemGroups];
    const MspTelemState m = msp_osd.polled(us);
    const uint64_t gps_us = us[bit(MspTelem::G_GPS)];
    const bool fix = m.have_gps && m.fix && m.sats >= 6 && gps_us && get_time_us() - gps_us < 4000000;
    std::vector<ArRow> rows;
    {
        std::lock_guard<std::mutex> l(ar_mu_);
        ensure(ar_, settings_);
        const ar::Session& s = ar_->s;
        char d[128];
        if (s.recording()) {
            const int n = (int)s.gates().size();
            std::snprintf(d, sizeof(d), "%d %s SO FAR", n, n == 1 ? "GATE" : "GATES");
            rows.push_back({ ArRow::kFinish, "", "FINISH COURSE", d, false });
            rows.push_back({ ArRow::kCancel, "", "CANCEL RECORDING", "BACK TO THE COURSE BEFORE", false });
        } else {
            rows.push_back({ ArRow::kRecord, "", "RECORD NEW COURSE", "USER1: A GATE WHERE YOU ARE, HELD: FINISH", false });
            if (!s.course_id().empty())
                rows.push_back({ ArRow::kNone, "", "PUT AWAY " + upper(s.course_name()), "NO GATES IN THE PICTURE", false });
        }
        const std::vector<ar::CourseInfo> courses = fix ? s.library().nearby(m.lat, m.lon, 2000) : s.library().list();
        arp_title_ = fix ? "COURSES WITHIN 2 KM, NEAREST FIRST" : "NO GPS FIX YET: EVERY COURSE";
        for (const ar::CourseInfo& c : courses) {
            const std::string best = c.best_s > 0 ? "  BEST " + ar::format_time(c.best_s) : std::string();
            if (c.dist_m >= 0) std::snprintf(d, sizeof(d), "%d GATES  %.0f M LAP  %.0f M AWAY%s", c.gates, c.length_m, c.dist_m, best.c_str());
            else std::snprintf(d, sizeof(d), "%d GATES  %.0f M LAP%s", c.gates, c.length_m, best.c_str());
            rows.push_back({ ArRow::kCourse, c.id, upper(c.name), d, c.id == s.course_id() });
        }
        if (courses.empty()) rows.push_back({ ArRow::kNote, "", fix ? "NO COURSE NEAR HERE" : "NO COURSE YET", "", false });
    }
    arp_rows_ = rows;
    if (arp_sel_ >= (int)arp_rows_.size()) arp_sel_ = (int)arp_rows_.size() - 1;
    while (arp_sel_ > 0 && arp_rows_[arp_sel_].kind == ArRow::kNote) arp_sel_--;
}

// Under osd_mutex. Up and down choose; Enter does it; Left twice deletes a course; Back,
// or the menu key, leaves the page. The radio's sticks come as the arrow keys.
void OSD::arp_key(int key) {
    const bool up = key == 'w' || key == 'W' || key == KEY_UP || key == 0x101;
    const bool down = key == 's' || key == 'S' || key == KEY_DOWN || key == 0x102;
    const bool left = key == 'a' || key == 'A' || key == KEY_LEFT || key == 0x104;
    const bool enter = key == 13 || key == '\n';
    if (key == kKeyBack || key == 27 || key == 'm' || key == 'M') {
        arp_open_ = false;
        return;
    }
    const int n = (int)arp_rows_.size();
    if (!n) return;
    if (up || down) {
        arp_confirm_.clear();
        for (int k = 1; k <= n; k++) {
            const int i = (arp_sel_ + (up ? -k : k) % n + n * 2) % n;
            if (arp_rows_[i].kind != ArRow::kNote) { arp_sel_ = i; break; }
        }
        return;
    }
    const ArRow row = arp_rows_[std::max(0, std::min(n - 1, arp_sel_))];
    if (row.kind == ArRow::kMod) {
        const int slot = armod::Library::kModSlot;
        if (left || (enter && arp_confirm_ == row.id)) {
            if (arp_confirm_ != row.id) { arp_confirm_ = row.id; return; }   // the first Left: asked
            arp_confirm_.clear();
            // Off the goggles: its folder or zip, where the pilot's are kept and nowhere else. The row's own:
            // of two with one id, the first by that id is the other one (or a game that came with the goggles).
            const armod::Mod* m = ar_mods()->find(row.id);
            const std::string path = row.path;
            const bool played = !m || m->path == path;   // (it is the one a game of that id is made from)
            bool ours = false;
            for (const std::string& dir : { settings_.get(hud::setting::mods_dir), dvr_lib::dir() + "/" + hud::setting::kModsOnCard,
                                            std::string(hud::setting::kModsDirBefore), dvr_lib::dir() + "/" + hud::setting::kModsOnCardBefore })
                ours |= !dir.empty() && path.size() > dir.size() + 1 && path.compare(0, dir.size() + 1, dir + "/") == 0 && path.find("/../") == std::string::npos;
            if (ours) {
                std::error_code ec;
                std::filesystem::remove_all(path, ec);
                armod::write_from(path, "");
                printf("mods: %s taken off (%s)\n", row.id.c_str(), ec ? ec.message().c_str() : "gone");
            }
            if (played && ar_game_ == slot && ar_mod() == row.id) ar_stop(slot);
            ar_mods_load();
            arp_refresh();
            return;
        }
        arp_confirm_.clear();
        if (!enter || row.off) return;
        // (an update is played in the place of the game that came)
        const armod::Mod* m = ar_mods()->find(row.id);
        const int place = m && m->slot >= 0 ? m->slot : slot;
        if (row.current) ar_stop(place);
        else if (place == slot) ar_play_mod(row.id);
        else ar_play(place);
        arp_refresh();
        return;
    }
    if (row.kind == ArRow::kCourse && (left || (enter && arp_confirm_ == row.id))) {
        if (arp_confirm_ != row.id) { arp_confirm_ = row.id; return; }   // the first Left: asked
        arp_confirm_.clear();
        ar_command(("delete " + row.id).c_str());
        arp_refresh();
        return;
    }
    arp_confirm_.clear();
    if (!enter) return;
    switch (row.kind) {
    case ArRow::kRecord: ar_command("record"); break;
    case ArRow::kFinish: ar_command("finish"); break;
    case ArRow::kCancel: ar_command("cancel"); break;
    case ArRow::kNone:   ar_command("none"); break;
    case ArRow::kCourse: ar_command(("select " + row.id).c_str()); break;
    case ArRow::kNote:   return;
    case ArRow::kMod:    return;
    }
    // Done: out of the menu, to fly. AR Gates comes on with it.
    if (!ar_courses_on_) ar_play(0);
    arp_open_ = false;
    menu_open = false;
}

void OSD::draw_ar_page(int W, int H, float x0, float y0, float pw, float ph, float t) {
    pthread_mutex_lock(&osd_mutex);
    const std::vector<ArRow> rows = arp_rows_;
    const int sel = arp_sel_;
    const std::string title = arp_title_, confirm = arp_confirm_;
    const bool mods = arp_mods_;
    pthread_mutex_unlock(&osd_mutex);

    const HudTheme& th = hud_theme_current();
    static const float kAmber[3] = { 1.0f, 0.72f, 0.15f };
    const float u = ph / 1080.0f * std::clamp(osd_vars.ui_scale, 0.5f, 2.0f);
    px_begin_xf(W, H, PxXf(), 1.0f);
    px_fill(x0, y0, pw, ph, th.ground, 0.55f * t);   // the picture, dimmed under the page
    const float w = std::min(pw - 80.0f * u, 1100.0f * u), x = x0 + (pw - w) * 0.5f;
    const float row_h = 74.0f * u, head = 150.0f * u, foot = 60.0f * u;
    const int shown = std::max(1, (int)((ph - 160.0f * u - head - foot) / row_h));
    const int n = (int)rows.size();
    const int first = std::max(0, std::min(sel - shown / 2, n - shown));
    const float h = head + std::min(n, shown) * row_h + foot;
    const float y = y0 + (ph - h) * 0.5f;
    px_fill(x, y, w, h, th.ground, 0.9f * t);
    px_fill(x, y, w, 4.0f * u, th.accent, t);
    px_text(mods ? "MODS" : "AR COURSES", x + 40.0f * u, y + 72.0f * u, 44.0f * u, 0, th.text, t);
    px_text(title.c_str(), x + 40.0f * u, y + 112.0f * u, 20.0f * u, 0, th.quiet, t);
    for (int i = first; i < n && i < first + shown; i++) {
        const ArRow& r = rows[i];
        const float ry = y + head + (i - first) * row_h;
        const bool on = i == sel && r.kind != ArRow::kNote;
        if (on) {
            px_fill(x + 24.0f * u, ry + 4.0f * u, w - 48.0f * u, row_h - 8.0f * u, th.accent, 0.14f * t);
            px_fill(x + 24.0f * u, ry + 4.0f * u, 6.0f * u, row_h - 8.0f * u, th.accent, t);
        }
        const float* c = r.kind == ArRow::kNote || r.off ? th.quiet : on ? th.accent : th.text;
        px_text(r.label.c_str(), x + 52.0f * u, ry + 34.0f * u, 28.0f * u, 0, c, t);
        const bool asking = (r.kind == ArRow::kCourse || r.kind == ArRow::kMod) && confirm == r.id;
        const std::string detail = asking ? r.kind == ArRow::kMod ? "LEFT AGAIN TO TAKE IT OFF THE GOGGLES" : "LEFT AGAIN TO DELETE" : r.detail;
        const float room = w - 104.0f * u, wide = px_text_w(detail.c_str(), 18.0f * u);   // (smaller, to stay inside)
        px_text(detail.c_str(), x + 52.0f * u, ry + 62.0f * u, 18.0f * u * std::min(1.0f, room / std::max(1.0f, wide)), 0, asking || r.off ? kAmber : th.quiet, t);
        if (r.current) px_text(mods ? "ON" : "RACING", x + w - 52.0f * u, ry + 34.0f * u, 20.0f * u, 2, th.data, t);
    }
    px_text(mods ? "UP / DOWN  CHOOSE     ENTER  ON / OFF     LEFT TWICE  TAKE OFF     BACK  LEAVE"
                 : "UP / DOWN  CHOOSE     ENTER  GO     LEFT TWICE  DELETE     BACK  LEAVE",
            x + w * 0.5f, y + h - 24.0f * u, 16.0f * u, 1, th.quiet, t);
    px_flush();
}
