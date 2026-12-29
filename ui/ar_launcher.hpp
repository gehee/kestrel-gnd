#pragma once
// AR, from the bottom edge of the live picture. Up turns it on, with what was last chosen, and a
// strip comes up along the edge: what is on, how the quad knows where it is, what is missing. Up
// again and the panel rises from it: ten cards, one of them the game that is on, each with what the
// quad still lacks for it, said before it is chosen; under them two rows of tiles, what is set
// besides. Down or Back goes back a step, the last one turning AR off.
//
// The receiver says what is so (ArLauncher, in BackendState); the keys are the model's (Controller::key);
// and all of it is laid out here, as flat shapes and words (ar_panel_page), which
// hud/osd_ar_launcher.cpp paints. The VRX Pro alone has AR (KESTREL_AR, CMakeLists.txt): the AR9311
// receivers' build has none of this.
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "ui/hud_place.hpp"
#include "ui/hud_theme.hpp"

namespace kestrel_ui {

struct ArLauncher {
    static constexpr int kCards = 10, kCardCols = 5, kTiles = 15, kPlaceTiles = 8, kNone = kCards - 1;
    static constexpr int kNoneCols = 2 * kCardCols - kNone;   // NONE has the rest of the second row
    enum class State {
        Ready,     // choose it and fly
        Soon,      // it comes by itself, or in the air: satellites, the quad learned
        Missing,   // something to put right first
    };
    struct Card {
        std::string id, name, help;
        std::string pill;                 // "READY", "NEEDS GPS"; empty: no pill
        State state = State::Missing;
        std::string best;                 // "1:02.40"; empty: none yet
        bool off = false;                 // greyed, and not to be chosen: this quad cannot play it
    };
    struct Tile {
        std::string id, name, help;
        std::string value;                // "ON", "6 M"
        std::string note;                 // what it still lacks, in amber after the value
        int next = 0;                     // what OK sets it to
        bool on = false;                  // lit
        bool off = false;                 // greyed: it has no use as things are
        bool extra = false;               // named on the line when it is on
    };
    std::array<Card, kCards> cards;
    std::array<Tile, kTiles> tiles;
    int chosen = kNone;                   // the card that is on
    std::string quad;                     // top right: the quad, as it is heard now
    bool on = false;                      // AR is on (Up); off, what is chosen is only remembered
    bool strip = false;                   // the strip shows now (ArStrip)
    bool hints = false;                   // and what the buttons do, on its second line
    bool armed = false, making = false;   // flying; a play area is being made: the arrows are its
    std::string place;                    // how it knows where it is: "GPS 17 SATS", "VISION ONLY"
    std::string need;                     // for what is on: "READY", or what is missing
    State need_state = State::Missing;
    std::string said;                     // why what was just asked for was not done; empty: nothing to say
};

// The cards and tiles with their names and help, nothing said of them yet.
ArLauncher ar_launcher_base();
// What is on: the game, then the extras, no more of them than `most` by name.
std::string ar_launcher_line(const ArLauncher& a, int most = ArLauncher::kTiles);

// When the strip shows: on the ground for as long as AR is on; flying, a few seconds at the arming
// and again whenever something new is wrong, then out of the picture. With no quad, likewise only
// for a moment.
class ArStrip {
public:
    static constexpr uint64_t kArmedUs = 4000000, kTroubleUs = 8000000, kAskedUs = 8000000, kHintsUs = 8000000;
    void asked(uint64_t now) { until_ = now + kAskedUs; }   // by a key
    // trouble: what is wrong, a number for each thing; 0, nothing.
    bool update(uint64_t now, bool on, bool linked, bool armed, int trouble);
    // What the buttons do is said for a moment, each time it comes up on the ground.
    bool hints(uint64_t now) const { return up_ && !armed_ && now < hints_until_; }
private:
    uint64_t until_ = 0, hints_until_ = 0;
    bool up_ = false;
    bool armed_ = false;
    int trouble_ = 0;
};

// The cursor: 0-9 the cards, five in a row, the last (NONE) as wide as the rest of its row (no wider than another now); then the tiles of where you fly, then the extras.
enum class ArMove { Up, Down, Left, Right };
int ar_launcher_move(int focus, ArMove m);

// A shape or a word of the page, in screen pixels from the top left. Painted in order.
struct PageOp {
    enum Kind { Fill, Frame, Line, Text, Slab } kind = Fill;
    float x = 0, y = 0, w = 0, h = 0;     // Line: from x, y to w, h; Text: x and the baseline y
    float size = 0;                       // a frame's or line's width, a word's size; how much further out a Slab's foot is, each side
    int align = 0;                        // 0 from x, 1 centred on it, 2 up to it
    float rgb[3] = {0, 0, 0};
    float alpha = 1;
    std::string text;
};
// How wide a word is at a size, in pixels: the engine's own.
using PageWidth = std::function<float(const std::string&, float)>;
// The strip's left end, a line in the picture's own pixels: it is at `at` at the picture's foot, and
// `lean` further in for each pixel up. The right end is its mirror image. ar_strip_end: in the gap
// between the canopy's blades, along the slant of their inner ends (ui/canopy.hpp).
struct StripEnd { float at = 0, lean = 0; };
StripEnd ar_strip_end(float w, float h, float ui_scale, const hud_place::Edges& place = {});
// How far everything is up by now, 0 to 1.
struct ArRise {
    float strip = 0, hints = 0, panel = 0;
    float armed = 0;                      // how much of the strip's outline is the armed colour, from its ends in
};
// The strip and the panel in the picture's rectangle. ui_scale: DISPLAY > UI Scaling (1: as designed).
std::vector<PageOp> ar_panel_page(const ArLauncher& a, int focus, const ArRise& rise, float x, float y, float w, float h,
                                  float ui_scale, const StripEnd& end, const HudTheme& theme, const PageWidth& width);

}  // namespace kestrel_ui
