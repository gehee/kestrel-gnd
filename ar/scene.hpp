#pragma once
// What the AR draws over one picture - the gates as hologram portals - in the picture's
// pixels, with no drawing API: one mesh of coloured triangles, the gates' number plates,
// and the race's text. The HUD draws the mesh with its canvas in one call; the replay tool
// rasterizes it.
//
// Every vertex is a point in the world bent through the lens (ar/lens.hpp) on the CPU, so
// the gates curve as the fisheye curves the picture, and nothing needs more than GLES 2's
// coloured triangles. Colours are premultiplied; alpha 0 adds light (a glow), alpha above
// 0 covers (the dark rim that keeps a glow legible over bright sky).
//
// A gate: a hoop of light (a soft glow, a bright core, and by day a dark rim under them),
// a faint pane filling it, brighter towards the hoop, rings sliding in through it towards
// its centre, and a small ring at the centre. Nothing holds it up: it is where it is in the
// air. The next gate is the theme's accent (the HUD's colour for "live"), the one after
// its data colour, the rest its quiet grey. A pass flares the pane and the hoop, and streaks rush out from the middle of the picture (the gate is behind the camera by then). A racing line runs
// on to the next gates, a little below their centres; an arrow at the edge points to the
// next gate when it is out of the picture; the best lap's ghost is a ring.
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "ar/course.hpp"
#include "ar/draw.hpp"
#include "ar/lens.hpp"
#include "ar/race.hpp"
#include "ar/stage.hpp"

namespace ar {

// The HUD theme's roles (hud/hud_theme.hpp), as the AR uses them.
struct Palette {
    Rgb next{ 0.7f, 1.0f, 0.0f };          // accent: the gate to fly through
    Rgb after{ 0.0f, 0.9f, 1.0f };         // data: the one after it, the racing line
    Rgb other{ 0.55f, 0.62f, 0.7f };       // quiet: the rest
    Rgb ground{ 0.024f, 0.125f, 0.2f };    // the dark under the light
    Rgb text{ 1, 1, 1 };
};

struct Plate {                   // a gate's number, over its top
    float x = 0, y = 0;          // the plate's centre, picture pixels
    float size = 40;             // its height
    Rgb colour;
    float alpha = 1;
    int number = 1;
};

struct RaceText {
    bool show = false;
    bool in_lap = false;
    double lap_s = 0, best_s = 0;  // best_s 0: none yet
    int gate = 1, gates = 0;       // the next, 1-based
    double dist_m = -1;            // to it; -1: no position
    std::string flash;             // "BEST LAP 18.21" after a lap, or a command's reply, for a moment
    bool flash_best = false;
    bool recording = false;        // a course being recorded: gates is how many so far
    int lap = 0;                   // the lap being flown, from 1 (0: none)
    bool has_delta = false;        // against the best lap (Race::delta)
    double delta_s = 0;
    std::string course;            // its name ("COURSE 3")
    bool no_heading = false;       // north not known yet (no compass, not flown fast yet)
    bool turning = false;          // its heading was off and is being put right: the world turns with it
    bool waiting = false;     // no_heading, flying, and something would be drawn if it were known (home, the map, the ceiling)
    std::string need;              // what is missing (ar/status), nothing drawn meanwhile ("": nothing)
    int learning = -1;             // the quad being learned, percent; laps do not count yet (-1: known)
    std::vector<double> laps;      // this flight's laps so far, oldest first (the corner's counter)
    // After landing (disarmed) with laps flown: the flight's race, for a while.
    struct Summary {
        bool show = false;
        double since = 0;          // seconds since landing
        std::string course;
        std::vector<double> laps;  // each lap's time, oldest first
        double best = 0, avg = 0, last = 0, total = 0;
        bool new_best = false;     // better than any lap on this course before this flight
        double before = 0;         // the best before this flight (0: none)
    } summary;
};

constexpr Rgb kWarn{ 1.0f, 0.72f, 0.15f };   // amber, whatever the theme

struct HomeText {                // "HOME" and how far, by the home point or by its arrow
    bool show = false;
    float x = 0, y = 0;          // the text's middle, picture pixels
    bool none_in_fc = false;     // Betaflight has no home: said, in amber, not to be taken for GPS Rescue's
    double dist_m = 0;           // along the ground: Betaflight's, or without it the pose's
};

// A few words in the picture, beside what they are about.
struct Label {
    float x = 0, y = 0;          // the text's middle, picture pixels
    Rgb colour;
    float alpha = 1;
    float size = 24;             // its height, pixels at 1080p
    char text[32] = "";
};

// What a game says (ar/games), at the top of the picture.
struct GameText {
    bool show = false;
    char title[48] = "";         // the figure to look at: "SCORE 12"
    char sub[96] = "";           // the rest, small
    float bar = -1;              // time left, 0..1 (-1: no bar)
    bool warn = false;           // in amber: something to do first
    char flash[48] = "";         // said large for a moment
    bool good = false;           // that in the accent
};

struct CeilingText {             // the ceiling's figure ("": nothing to say)
    char text[128] = "";
    int level = 0;               // 1: near it, 2: over it, or none is known
};

struct MapText {                 // what goes on the mini-map
    bool show = false;
    char range[16] = "";         // how far its edge is from its middle: "100 M"
    char line[64] = "";          // under it: "LAST SEEN 143 M NW OF HOME"
    bool lost = false;           // that is it: the video is gone
};

struct Scene {
    static constexpr int kLabels = 24;
    Mesh2D mesh;
    Stage stage;                 // under the mesh: what the chip draws from models of its own (none unless it is on)
    bool by_processor = false;   // the processor draws it (render/soft_mesh): models go to soft, under the mesh, and less is lit
    std::vector<scene3d::SoftTri> soft;
    bool world = false;          // something in it hangs in the world, and moves with every picture
    std::vector<Plate> plates;
    RaceText race;
    HomeText home;
    Label label[kLabels];
    int labels = 0;
    GameText game;
    CeilingText ceiling;
    MapText map;
    // Is there? In the mesh, or among what the chip draws: a ModKit 2 game has all of it there.
    bool in_world() const { return !mesh.v.empty() || !soft.empty() || (stage.on && stage.any()); }
    void clear() {
        mesh.clear();
        stage.reset();
        soft.clear();
        plates.clear();
        race = RaceText();
        home = HomeText();
        labels = 0;
        world = false;
        game.show = map.show = map.lost = false;
        ceiling.text[0] = 0;
        ceiling.level = 0;
    }
};

// What the AR's things are made of: lines and panes of light, or solid facets (ar/lowpoly).
enum class Look : uint8_t { kNeon = 0, kLowPoly };

struct SceneState {
    Palette pal;
    Look look = Look::kNeon;
    bool low_poly() const { return look == Look::kLowPoly; }
    bool lean = false;               // the processor draws it (render/soft_mesh): less of the picture is lit
    bool day = true;                 // the dark rim under the light
    bool line = true;                // the racing line
    bool ghost = true;
    bool course = true;              // the gates and all that goes with them (else only what the race's panel says)
    std::vector<double> pass_t;      // when each gate was last passed (bursts its bubble)
    std::vector<Vec3> pass_p;        // where the aircraft was then
    float add_alpha = 0.5f;          // light added also covers this much of its brightness (0: added alone)
    float cover = 1;                 // how much of the picture walls cover (Bando, Floating Island, Sky Canyon), times what they do by themselves
    float covers(float a) const { return std::min(0.95f, a * cover); }
};

// A gate's circle.
Hoop hoop_of(const GateNed& g);
// A ring of light with its pane: light, how bright the ring; pane, the pane and the rings
// sliding through it (0: none); flash, 0..1, just passed; rim: the dark under it at its darkest;
// thin: its lines this much of a big gate's.
void draw_hoop(const Pen& pen, const Hoop& h, const Rgb& c, float light, float pane, float flash, bool rim, double t,
               const SceneState& st, double thin = 1);
// Streaks rushing out from the middle of the picture, for a moment after a pass (since, seconds).
void draw_streaks(const Pen& pen, double since, const SceneState& st);

// Adds this moment's AR to out. Nothing without attitude; the gates need a position too.
void build_scene(const Lens& lens, const Pose& pose, const std::vector<GateNed>& gates,
                 const Race& race, double t, const SceneState& st, Scene* out);

// The home point: a ring on the ground at home (NED), a post of light over it, and where its
// text goes. Out of the picture: an arrow towards it, inside the next gate's. Very near, as
// at take-off, it is not drawn. none_in_fc: in amber, a warning (Home::none_in_fc). Nothing without attitude, north and a position.
void build_home(const Lens& lens, const Pose& pose, const Vec3& home, const SceneState& st, Scene* out,
                bool none_in_fc = false);

// The best lap flown again beside this one, as a small quad with its trail and the gap to it in
// seconds: as it was (faster 0: BEST), or faster (0.03: RABBIT). Nearer than kMateFadeM it
// fades, and nearer than kMateGoneM it is not there: nothing is in the way of the gate.
constexpr double kMateFadeM = 5.0, kMateGoneM = 2.5;
void build_mate(const Pen& pen, const Race& race, double t, double faster, const Rgb& c, const SceneState& st, Scene* out);

// "1:02.34" or "12.34"
std::string format_time(double s);

}  // namespace ar
