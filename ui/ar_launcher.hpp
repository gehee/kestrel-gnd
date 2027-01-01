#pragma once
// AR, from the bottom edge of the live picture. Up turns it on, with what was last chosen, and a
// strip comes up along the edge: what is on, how the quad knows where it is, what is missing. Up
// again and the panel rises from it: one game at a time, its picture filling the right of the
// screen, beside it its name, what it is, what the quad still lacks for it - said before it is
// chosen - and its best. Under it every game there is in one row, Left and Right through them:
// DISABLED first (no game: the middle of the screen is empty), then the ones that came with the goggles
// and the mods the pilot put on. Down from them is a row
// of what is set most, whatever the game, and the way to the rest of it: a page of its own (ALL
// SETTINGS). Down or Back goes back a step, the last one turning AR off.
//
// A game's own options are on a page too: OK on the game that is on, and the games make way for a
// row for each option, beside its picture. Left and Right change one, kept at once; Back is the
// games again. The rows are a mod's "settings" (armod/package.hpp), the same for a game that came
// with the goggles and one that did not: nobody writes a page. Whose it is, is said there alone.
//
// The pictures are the mods' own (cover.jpg); a game without one has its drawing in the place of it.
//
// The receiver says what is so (ArLauncher, in BackendState); the keys are the model's (Controller::key);
// and all of it is laid out here, as flat shapes and words (ar_panel_page), which
// hud/osd_ar_launcher.cpp paints on the VRX Pro and ui_lvgl/view_ar.cpp on the DJI Goggles 3. Those two have AR
// (KESTREL_AR): the AR9311 receivers' build has none of this.
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "ui/hud_place.hpp"
#include "ui/hud_theme.hpp"

namespace kestrel_ui {

struct ArLauncher {
    // The cards that are always there: the games that came with the goggles, then NONE. The pilot's
    // mods are the cards after them. In the row NONE comes first, then the games, then the mods (ar_card_at).
    static constexpr int kCards = 10, kNone = kCards - 1, kMostCards = 80;
    static constexpr int kTiles = 12, kPlaceTiles = 8;   // all that is set whatever the game: the first so many where and how, then the extras
    static constexpr int kMostOptions = 9;   // (a mod's eight, and to take it off)
    // Card::sign, the drawings by number: Worlds' are its worlds', and one that asks.
    static constexpr int kSignIsland = 8, kSignCanyon = 10, kSignNone = 11, kSignSurprise = 12;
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
        bool third = false;               // it did not come with the goggles: said on its page
        std::string by, version;          // and who made it, and which one it is, as its mod says; empty: not said
        std::string cover;                // its picture, by the name PageOp::Image has it ("worlds/cover.jpg"); empty: its drawing instead
        bool dead = false;                // it cannot be played on these goggles at all: OK opens the list it is taken off in
        int sign = -1;                    // its drawing: one of the games'; -1, a mod's
    };
    // A row of the page of the game that is on.
    struct Option {
        std::string id, name, help;
        std::string set;                  // what is asked for to change it ("opt.race_level"; "ar_courses")
        std::string value;                // "EASY", "ON", "40 M"
        std::string note;                 // what it still lacks, in amber
        int now = 0;
        int less = 0, more = 0;           // what Left and Right make it (as it is: there is none that way)
        int ok = 0;                       // and OK: the next, round again
        bool open = false;                // OK opens a page of its own instead (AR Courses)
        bool off = false;                 // greyed: of no use as things are
        bool changed = false;             // not as the game came
    };
    // One of all that a setting can be, for the page they are on together (ArCursor::Pick).
    struct Pick { int value = 0; std::string name, help; };
    struct Tile {
        std::string id, name, help;
        std::string value;                // "ON", "6 M"
        std::string note;                 // what it still lacks, in amber after the value
        int next = 0;                     // what OK sets it to
        std::vector<Pick> picks;          // or OK opens a page of all it can be, to choose from
        int now = 0;                      // and which of them it is
        bool opens = false;               // or the page of what the quad has and lacks (checks)
        bool on = false;                  // lit
        bool off = false;                 // greyed: it has no use as things are
        bool unset = false;               // it waits to be made: the whole of it amber in the row under the games
        bool extra = false;               // named on the line when it is on
    };
    // A line of Quad Check: Ready, as it should be; Soon, not known yet; Missing, to put right.
    struct Check { std::string name, value, help, command; State state = State::Soon; };
    std::vector<Check> checks;            // none: nothing known of a quad
    int to_fix() const { int n = 0; for (const auto& c : checks) n += c.state == State::Missing; return n; }
    std::vector<Card> cards;              // kCards of them, and the pilot's mods
    std::array<Tile, kTiles> tiles;
    int chosen = kNone;                   // the card that is on
    std::vector<Option> options;          // the game that is on has a page: its rows (none: it has no page)
    std::string quad;                     // top right: the quad, as it is heard now
    bool on = false;                      // AR is on (Up); off, what is chosen is only remembered
    bool strip = false;                   // the strip shows now (ArStrip)
    bool hints = false;                   // and what the buttons do, on its second line
    bool armed = false, making = false;   // flying; a play area is being made: the arrows are its
    const char* off_key = "DOWN";         // what turns AR off from the strip (and Back does)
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

// The cursor: on a game, on the row under them, on the page of all settings, on the page of the
// game that is on, or on all that one setting can be (Tile::picks). Each keeps its own place while the cursor is on another.
struct ArCursor {
    enum Where { Games, Chips, Settings, Page, Pick, Check } where = Games;
    int card = 0;                         // the game shown: a card's number
    int chip = 0;                         // of the row under them
    int tile = 0;                         // of the settings
    int row = 0;                          // of the page; one past the options: BACK TO DEFAULTS
    int check = 0;                        // of Quad Check's lines
    int of = 0, pick = 0;                 // of all that a setting can be: which setting, and which of them
    Where from = Settings;                // where that was opened from, and Back is
};
// The games as they are in the row: which card is at a place, and the place of one.
int ar_card_at(const ArLauncher& a, int place);
int ar_place_of(const ArLauncher& a, int card);
// The tile a chip of the row under them is; -1: it opens the page of all settings.
int ar_chip_tile(const ArLauncher& a, int chip);
// How many there are: what is set most, and ALL SETTINGS, the last.
int ar_chips(const ArLauncher& a);
enum class ArKey { Up, Down, Left, Right, Ok, Back };
// What a key asks for besides moving the cursor: nothing; the panel closed; or something set.
struct ArAsk {
    enum What { kNothing, kLeave, kSet } what = kNothing;
    std::string id;
    int value = 0;
};
// A key, on the panel or on the page. Held (repeat), a key moves and steps a number on, and does
// nothing that a single press should be needed for.
ArAsk ar_panel_key(const ArLauncher& a, ArCursor* at, ArKey key, bool repeat);
// The cursor where there is something, after what it shows changed under it (a mod taken off, the
// game stopped with its page open).
void ar_cursor_fit(const ArLauncher& a, ArCursor* at);
// On a card, as the panel opens.
ArCursor ar_cursor_at(const ArLauncher& a, int card);

// A shape or a word of the page, in screen pixels from the top left. Painted in order.
struct PageOp {
    // Shade: a fill from alpha at its left (align 1: its top) to `size` at the other side. Image: the
    // cover named `text`, filling the box, what of it is over cut off evenly; only what is between
    // the screen's x clip0 and clip1 is drawn. small: a small one of it will do. Alpha 0: not drawn, but
    // it will be wanted soon. Whole: the panel's page as it is all the way up, kept as one image, from
    // its top edge at y on (ArRise::kept).
    enum Kind { Fill, Frame, Line, Text, Slab, Shade, Image, Whole } kind = Fill;
    float x = 0, y = 0, w = 0, h = 0;     // Line: from x, y to w, h; Text: x and the baseline y
    float size = 0;                       // a frame's or line's width, a word's size; how much further out a Slab's foot is, each side
    int align = 0;                        // 0 from x, 1 centred on it, 2 up to it
    float rgb[3] = {0, 0, 0};
    float alpha = 1;
    float clip0 = 0, clip1 = 0;
    bool small = false;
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
    float page = 0;                       // the page of the game that is on, over the games
    float settings = 0;                   // the page of all settings, likewise
    float pick = 0;                       // and the page of all one setting can be
    float check = 0;                      // and Quad Check
    float place = -1;                     // where in the row of games the picture is, between two on the way; under 0: where the cursor is
    float armed = 0;                      // how much of the strip's outline is the armed colour, from its ends in
    bool kept = false;                    // on its way: what is on the panel is one PageOp::Whole
};
// The panel's own movement, each picture: the row sliding to the game the cursor is on, the pages coming and going.
struct ArEase {
    float place = -1, page = 0, settings = 0, pick = 0, check = 0;
    void closed() { *this = ArEase(); }
    // On by dt seconds. Whether anything still moves.
    bool step(const ArLauncher& a, const ArCursor& at, float dt);
    void to(ArRise* r) const;
};
// The panel on its way down turns into the strip: its edge comes to the strip's, its words go, its sides
// close in to the strip's ends and the strip's words come. How far it has (0: all panel, 1: all strip).
float ar_panel_folded(float panel);
// The row from which the panel hides all behind it, y and h the picture's; -1: it does not (folding, or down).
int ar_panel_covers(const ArRise& rise, float y, float h, float ui_scale);
// The strip and the panel in the picture's rectangle. ui_scale: DISPLAY > UI Scaling (1: as designed).
std::vector<PageOp> ar_panel_page(const ArLauncher& a, const ArCursor& at, const ArRise& rise, float x, float y, float w, float h,
                                  float ui_scale, const StripEnd& end, const HudTheme& theme, const PageWidth& width);

}  // namespace kestrel_ui
