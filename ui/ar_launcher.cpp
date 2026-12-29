#include "ui/ar_launcher.hpp"
#include "ui/canopy.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace kestrel_ui {

ArLauncher ar_launcher_base() {
    ArLauncher a;
    using C = ArLauncher::Card;
    auto card = [](const char* id, const char* name, const char* help) { C c; c.id = id; c.name = name; c.help = help; return c; };
    a.cards = {
        card("ar_gates", "AR GATES", "Race a course of gates recorded where you fly, with lap times. In the air, Down sends you back to gate 1."),
        card("ar_runner", "SKY RUNNER", "Rings without end along a gentle curve that stays near you. Three missed end the run. "
             "It cannot see trees, wires or people."),
        card("ar_popup", "POP-UP GATES", "One gate at a time comes up ahead, for a few seconds. Gates in a row score more. "
             "It cannot see trees, wires or people."),
        card("ar_coins", "COIN RUN", "20 coins against the clock, in any order. In a Play Area they are spread over it; without one "
             "they are left where you fly. In the air, Down starts again, twice sets new ones."),
        card("ar_tower", "FREESTYLE PLAYGROUND", "A dive tower, a trick box that asks for a move, and a gate to loop over, in any order for one score. "
             "It cannot see trees, wires or people."),
        card("ar_air_race", "AIR RACE", "12 gates in the air. Fly each as the drawing in it shows; the nearer, the more points. Race Level, below, says how hard: "
             "banks, then steeper ones, then upside down and backward. It cannot see trees, wires or people."),
        card("ar_bando", "BANDO", "A building of light to fly into. Through the lit gap scores, more the sooner after the last; down the shaft from the roof scores most. "
             "Through a wall ends the chain. It cannot see trees, wires or people."),
        card("ar_snake", "SNAKE", "Take the pellets. The way you flew stays behind you as a tail, longer with each one: fly into it and the run is over. "
             "Over or under it is fair. It cannot see trees, wires or people."),
        card("ar_sky_rock", "FLOATING ISLAND", "An island of stone in the air, with tunnels through it. In at the lit entrance and out at the other end scores, more for a curve or the shaft, "
             "and the sooner after the last. Into the rock ends the chain. It cannot see trees, wires or people."),
        card("ar_none", "NONE", "No game in the picture. What is lit below stays on."),
    };
    auto tile = [](const char* id, const char* name, bool extra, const char* help) {
        ArLauncher::Tile t; t.id = id; t.name = name; t.extra = extra; t.help = help; return t;
    };
    a.tiles = {
        tile("ar_room_m", "ROOM SIZE", false, "Without a GPS: the clear floor, a square. Take off in the middle of one side, the nose to the other: all of it stays inside. "
             "NOT SET: a room, walls not known. OUTDOORS: larger, farther off. It cannot see walls or people."),
        tile("ar_courses", "AR COURSES", false, "The courses near you to race, and a new one to record: then a button on Betaflight's USER1 drops a "
             "gate where you are, held 2 s it finishes the course."),
        tile("ar_area", "PLAY AREA", false, "Keeps the games inside a field you have flown round. OK, then fly: each press of Betaflight's USER1 "
             "puts a corner where you are, held 2 s it is done. In a game, USER1 puts the targets up anew."),
        tile("ar_area_delete", "DELETE AREA", false, "The games then put things up round the take-off again. While one is being made: back to how it was before."),
        tile("ar_ceiling_m", "CEILING HEIGHT", false, "For Ceiling. BY COUNTRY: the limit for flying for fun in SYSTEM > Country, where one is known. "
             "Or your own, over the take-off. Check the rules where you fly."),
        tile("ar_air_race_level", "RACE LEVEL", false, "For Air Race. EASY: level and 45 degree banks. MEDIUM: 90 degrees too. "
             "HARD: upside down and backward as well. A best for each."),
        tile("ar_gyro", "GYRO", false, "Which gyro turns the AR view. AUTO: the camera's, or Betaflight's where the camera has none. "
             "To compare the two, choose one before you arm. One that is not there: the other is used."),
        tile("ar_style", "ART STYLE", false, "What the AR is made of. NEON: dark walls and lines of light. LOW POLY: solid and lit by a sun, with an island of grass, "
             "rock, pines and houses. What is solid and what is open is the same in both."),
        tile("ar_ghost", "GHOST QUAD", true, "Your best lap of the course flown beside you as a small quad, with how far ahead or behind you are. "
             "It needs a course, and a lap flown since the goggles were turned on."),
        tile("ar_rabbit", "PACE RABBIT", true, "Your best lap of the course flown a little faster, to chase. It needs a course, and a lap flown since the goggles were turned on."),
        tile("ar_lines", "GHOST LINES", true, "The way your last flight went, or your last three, as lines in the air to follow. Kept over a change of battery, "
             "until the goggles are turned off. Needs a GPS."),
        tile("ar_signal", "SIGNAL MAP", true, "The video link over the field, as dots in the air: green, amber, red where you have flown, grey where it "
             "has not been measured. Needs a GPS."),
        tile("ar_home", "HOME POINT", true, "A post of light where Betaflight has home, how far it is, and an arrow towards it when it is out of the "
             "picture. Needs a GPS."),
        tile("ar_map", "MINI-MAP", true, "From above, north up: your way, home, the gates or targets. If the video is lost it stays, with where the quad "
             "was last seen."),
        tile("ar_ceiling", "CEILING", true, "A net of light at the height allowed, when you come near it. Counted from take-off, not from the ground under "
             "you. An aid, not legal advice: it knows no zones and does not stop the quad."),
    };
    return a;
}

std::string ar_launcher_line(const ArLauncher& a, int most) {
    static const char* const kDot = "  \xE2\x80\xA2  ";
    std::string s = a.chosen != ArLauncher::kNone ? a.cards[size_t(a.chosen)].name : std::string();
    int more = 0;
    for (const auto& t : a.tiles) {
        if (!t.extra || !t.on) continue;
        if (most-- > 0) s += (s.empty() ? "" : kDot) + t.name;
        else more++;
    }
    if (more) s += (s.empty() ? "" : kDot) + std::to_string(more) + (s.empty() ? " EXTRAS" : " MORE");
    return s.empty() ? "NO GAME CHOSEN" : s;
}

bool ArStrip::update(uint64_t now, bool on, bool linked, bool armed, int trouble) {
    if (!on) { until_ = 0; armed_ = armed; trouble_ = 0; return up_ = false; }
    if (armed && !armed_) until_ = now + kArmedUs;
    else if (armed && trouble && trouble != trouble_) until_ = std::max(until_, now + kTroubleUs);
    armed_ = armed;
    trouble_ = trouble;
    const bool up = (linked && !armed) || now < until_;
    if (up && !up_) hints_until_ = now + kHintsUs;
    return up_ = up;
}

namespace {
// Everything of the page in rows, and the middle of each on the 1920 wide page.
struct Row { int first, n; float w, gap; };
constexpr float kPageX = 130, kPageW = 1680;
constexpr float kCardW = (kPageW - (ArLauncher::kCardCols - 1) * 20) / ArLauncher::kCardCols;
constexpr Row kRows[] = {
    { 0, ArLauncher::kCardCols, kCardW, 20 },
    { ArLauncher::kCardCols, ArLauncher::kCards - ArLauncher::kCardCols, kCardW, 20 },
    { ArLauncher::kCards, ArLauncher::kPlaceTiles, (kPageW - (ArLauncher::kPlaceTiles - 1) * 12) / ArLauncher::kPlaceTiles, 12 },
    { ArLauncher::kCards + ArLauncher::kPlaceTiles, ArLauncher::kTiles - ArLauncher::kPlaceTiles, (kPageW - 6 * 14) / 7, 14 },
};
constexpr int kRowCount = int(std::size(kRows));
float middle(int at, const Row& r) {
    const float x = kPageX + (at - r.first) * (r.w + r.gap);
    return x + (at == ArLauncher::kNone ? ArLauncher::kNoneCols * (r.w + r.gap) - r.gap : r.w) / 2;   // (NONE has the rest of its row)
}
}  // namespace

int ar_launcher_move(int focus, ArMove m) {
    focus = std::clamp(focus, 0, ArLauncher::kCards + ArLauncher::kTiles - 1);
    int row = 0;
    while (row + 1 < kRowCount && focus >= kRows[row + 1].first) row++;
    const Row& r = kRows[row];
    if (m == ArMove::Left) return std::max(r.first, focus - 1);
    if (m == ArMove::Right) return std::min(r.first + r.n - 1, focus + 1);
    const int other = row + (m == ArMove::Up ? -1 : 1);
    if (other < 0 || other >= kRowCount) return focus;
    // What is nearest to being over or under it.
    const Row& o = kRows[other];
    int best = o.first;
    for (int i = o.first; i < o.first + o.n; i++)
        if (std::fabs(middle(i, o) - middle(focus, r)) < std::fabs(middle(best, o) - middle(focus, r)) - 0.5f) best = i;
    return best;
}

namespace {

struct Painter {
    std::vector<PageOp> ops;
    const PageWidth& width;
    float ox, oy, sx, sy;   // the design's 1920 x 1080 onto the screen
    float ts;               // the words' scale besides

    float X(float v) const { return ox + v * sx; }
    float Y(float v) const { return oy + v * sy; }
    void put(PageOp::Kind k, float x, float y, float w, float h, float size, const float* c, float a) {
        PageOp o;
        o.kind = k; o.x = x; o.y = y; o.w = w; o.h = h; o.size = size; o.alpha = a;
        std::copy(c, c + 3, o.rgb);
        ops.push_back(std::move(o));
    }
    // (on whole pixels)
    void fill(float x, float y, float w, float h, const float* c, float a = 1) {
        const float x0 = std::round(X(x)), y0 = std::round(Y(y));
        put(PageOp::Fill, x0, y0, std::max(1.0f, std::round(X(x + w)) - x0), std::max(1.0f, std::round(Y(y + h)) - y0), 0, c, a);
    }
    void frame(float x, float y, float w, float h, float t, const float* c, float a = 1) {
        const float x0 = std::round(X(x)), y0 = std::round(Y(y));
        put(PageOp::Frame, x0, y0, std::round(X(x + w)) - x0, std::round(Y(y + h)) - y0, std::max(1.0f, std::round(t * sy)), c, a);
    }
    void line(float x0, float y0, float x1, float y1, float w, const float* c) {
        if (x0 == x1 || y0 == y1) {   // upright or level: on whole pixels
            const float t = std::max(1.0f, std::round(w * sy)), ax = std::round(X(x0) - (x0 == x1 ? t / 2 : 0)), ay = std::round(Y(y0) - (x0 == x1 ? 0 : t / 2));
            const float bx = x0 == x1 ? ax + t : std::round(X(x1)), by = x0 == x1 ? std::round(Y(y1)) : ay + t;
            put(PageOp::Fill, std::min(ax, bx), std::min(ay, by), std::abs(bx - ax), std::abs(by - ay), 0, c, 1);
            return;
        }
        put(PageOp::Line, X(x0), Y(y0), X(x1), Y(y1), std::max(1.0f, w * sy), c, 1);
    }
    // A long line goes in pieces, parted at spaces: the VRX Pro draws a word from a texture of a
    // limited width, 51 times its height. at: where each starts, from the line's own start.
    struct Piece { std::string text; float at; };
    std::vector<Piece> pieces(const std::string& s, float px, float* all) const {
        std::vector<Piece> out;
        const float space = width("M M", px) - width("MM", px);
        float x = 0;
        for (size_t from = 0; from < s.size();) {
            size_t to = s.size();
            if (to - from > 48) { to = s.rfind(' ', from + 48); if (to == std::string::npos || to <= from) to = s.size(); }
            out.push_back({s.substr(from, to - from), x});
            x += width(out.back().text, px);
            for (from = to; from < s.size() && s[from] == ' '; from++) x += space;
        }
        *all = x;
        return out;
    }
    float wide(const std::string& s, float px) const { float w; pieces(s, px, &w); return w; }
    // Made smaller where it would be wider than room (design units).
    float fit(const std::string& s, float size, float room) const {
        const float px = size * sy * ts, w = wide(s, px);
        return w > room * sx && w > 0 ? px * room * sx / w : px;
    }
    float text(const std::string& s, float x, float base, float size, int align, const float* c, float room) {
        if (s.empty()) return 0;
        const float px = fit(s, size, room);
        float all = 0;
        const auto parts = pieces(s, px, &all);
        const float from = X(x) - (align == 1 ? all / 2 : align == 2 ? all : 0);
        for (const auto& q : parts) {
            PageOp o;
            o.kind = PageOp::Text; o.x = parts.size() > 1 ? from + q.at : X(x); o.y = Y(base); o.size = px;
            o.align = parts.size() > 1 ? 0 : align; o.text = q.text;
            std::copy(c, c + 3, o.rgb);
            ops.push_back(std::move(o));
        }
        return all / sx;
    }
    // An ellipse's outline, or a part of it: a0 to a1, turns from three o'clock, downwards.
    void ring(float x, float y, float rx, float ry, float w, const float* c, float a0 = 0, float a1 = 1) {
        const int n = std::max(4, int(std::lround(32 * (a1 - a0))));
        for (int i = 0; i < n; i++) {
            const float t0 = (a0 + (a1 - a0) * i / n) * 6.2831853f, t1 = (a0 + (a1 - a0) * (i + 1) / n) * 6.2831853f;
            line(x + rx * std::cos(t0), y + ry * std::sin(t0), x + rx * std::cos(t1), y + ry * std::sin(t1), w, c);
        }
    }
};

struct Rgb {
    float c[3];
    operator const float*() const { return c; }
};
Rgb mix(const float* a, const float* b, float t) {
    return {{a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t}};
}

// The game's sign, about 150 x 110 round x, y: line work, the near part in `near`, the rest in `far`.
void icon(Painter& p, int card, float x, float y, const float* near, const float* far) {
    switch (card) {
    case 0:   // two gates as they hang in the air, numbered, and the dashed line through them
        p.ring(x - 38, y + 12, 36, 42, 6, near);
        p.ring(x - 38, y + 12, 20, 24, 2.5f, near);
        p.ring(x - 38, y + 12, 6, 8, 2.5f, near);
        p.text("1", x - 38, y - 39, 26, 1, near, 40);
        p.ring(x + 64, y - 2, 16, 21, 4, far);
        p.text("2", x + 64, y - 32, 24, 1, far, 40);
        for (int i = 0; i < 3; i++) p.line(x + 5 + i * 15, y + 14 - i * 4, x + 14 + i * 15, y + 11.6f - i * 4, 5, far);
        break;
    case 1:   // rings along a bend
        p.ring(x + 62, y - 32, 9, 13, 3, far);
        p.ring(x + 40, y - 25, 15, 20, 3.5f, far);
        p.ring(x + 8, y - 10, 24, 30, 4, far);
        p.ring(x - 38, y + 6, 36, 44, 6, near);
        break;
    case 2:   // a gate, and its time running out round it
        p.ring(x, y, 34, 34, 6, near);
        p.ring(x, y, 54, 54, 4, far, -0.25f, 0.4f);
        for (int i = 0; i < 4; i++) {
            const float dx = i == 0 ? 1.0f : i == 1 ? -1.0f : 0, dy = i == 2 ? 1.0f : i == 3 ? -1.0f : 0;
            p.line(x + dx * 8, y + dy * 8, x + dx * 20, y + dy * 20, 3, near);
        }
        break;
    case 3: {   // the six-sided chips, each turned further, and the lights of those after them
        auto chip = [&](float cx, float cy, float rx, float ry, float w, const float* c) {
            const float hy = ry * 0.866f;
            for (float at = -hy; at < hy; at += 3) {
                const float half = rx * (1 - std::fabs(at + 1.5f) / hy * 0.5f);
                p.fill(cx - half, cy + at, 2 * half, std::min(3.0f, hy - at), c, 0.3f);
            }
            const float px[6] = {rx, rx / 2, -rx / 2, -rx, -rx / 2, rx / 2}, py[6] = {0, hy, hy, 0, -hy, -hy};
            for (int i = 0; i < 6; i++) p.line(cx + px[i], cy + py[i], cx + px[(i + 1) % 6], cy + py[(i + 1) % 6], w, c);
        };
        chip(x - 32, y + 4, 42, 46, 6, near);
        chip(x + 30, y - 8, 13, 27, 4, far);
        chip(x + 58, y - 17, 9, 16, 3, far);
        p.fill(x + 76, y - 27, 6, 6, far);
        break;
    }
    case 4:   // rings one over the other, and the way down through them
        p.ring(x, y - 46, 48, 12, 4, far);
        p.ring(x, y - 16, 48, 12, 4, far);
        p.ring(x, y + 14, 48, 12, 6, near);
        p.line(x, y - 62, x, y + 58, 4, near);
        p.line(x - 14, y + 44, x, y + 60, 4, near);
        p.line(x + 14, y + 44, x, y + 60, 4, near);
        break;
    case 5:   // a quad banked in a gate
        p.ring(x, y, 60, 60, 4, far);
        p.line(x - 26, y + 22, x + 26, y - 22, 7, near);
        p.line(x - 46, y + 20, x - 20, y - 2, 4, near); p.line(x + 6, y - 24, x + 32, y - 46, 4, near);
        p.line(x - 26, y + 22, x - 33, y + 9, 5, near); p.line(x + 26, y - 22, x + 19, y - 35, 5, near);
        break;
    case 6:   // a building, its windows, one of them lit and the way into it
        p.line(x - 58, y - 44, x + 58, y - 44, 4, far); p.line(x + 58, y - 44, x + 58, y + 46, 4, far);
        p.line(x + 58, y + 46, x - 58, y + 46, 4, far); p.line(x - 58, y + 46, x - 58, y - 44, 4, far);
        p.line(x - 58, y + 1, x + 58, y + 1, 3, far);
        for (int r = 0; r < 2; r++)
            for (int c = 0; c < 3; c++) {
                const float wx = x - 44 + c * 33, wy = y - 34 + r * 45;
                const bool lit = r == 0 && c == 1;
                const float* col = lit ? near : far;
                const float w = lit ? 5 : 3;
                p.line(wx, wy, wx + 22, wy, w, col); p.line(wx + 22, wy, wx + 22, wy + 25, w, col);
                p.line(wx + 22, wy + 25, wx, wy + 25, w, col); p.line(wx, wy + 25, wx, wy, w, col);
            }
        p.line(x - 84, y + 22, x - 6, y - 20, 4, near);
        p.line(x - 6, y - 20, x - 24, y - 20, 4, near); p.line(x - 6, y - 20, x - 14, y - 4, 4, near);
        break;
    case 7: {   // its tail winding behind it, a pellet ahead
        const auto at = [&](float u, float* qx, float* qy) { *qx = x - 60 + 86 * u; *qy = y + 12 - 30 * std::sin(u * 7.854f); };
        float ax, ay, bx, by;
        at(0, &ax, &ay);
        for (int i = 1; i <= 20; i++, ax = bx, ay = by) {
            at(i / 20.0f, &bx, &by);
            p.line(ax, ay, bx, by, i > 14 ? 7 : 5, i > 14 ? near : far);
        }
        const float gx = x + 54, gy = y - 20;
        p.line(gx, gy - 21, gx + 14, gy, 4, near); p.line(gx + 14, gy, gx, gy + 21, 4, near);
        p.line(gx, gy + 21, gx - 14, gy, 4, near); p.line(gx - 14, gy, gx, gy - 21, 4, near);
        break;
    }
    case 8: {   // a flat-topped island, its cliffs columns broken off at depths of their own; the mouth of a tunnel in it, and the way in
        const float edge[13][2] = { { -70, -24 }, { -40, -36 }, { 44, -36 }, { 70, -24 }, { 70, 14 }, { 46, 22 }, { 46, 40 }, { 18, 46 }, { 18, 30 },
                                    { -14, 34 }, { -14, 52 }, { -44, 40 }, { -44, 16 } };
        for (int i = 0; i < 12; i++) p.line(x + edge[i][0], y + edge[i][1], x + edge[i + 1][0], y + edge[i + 1][1], 4, far);
        p.line(x - 44, y + 16, x - 70, y + 8, 4, far); p.line(x - 70, y + 8, x - 70, y - 24, 4, far);
        p.line(x - 70, y - 24, x - 44, y - 16, 3, far); p.line(x - 44, y - 16, x + 46, y - 16, 3, far); p.line(x + 46, y - 16, x + 70, y - 24, 3, far);
        p.line(x + 46, y - 16, x + 46, y + 22, 3, far); p.line(x - 44, y - 16, x - 44, y + 16, 3, far);
        p.ring(x + 2, y + 6, 15, 15, 5, near);
        p.line(x - 88, y + 34, x - 4, y + 10, 4, near);
        p.line(x - 4, y + 10, x - 22, y + 7, 4, near); p.line(x - 4, y + 10, x - 16, y + 23, 4, near);
        break;
    }
    default:   // none
        p.ring(x, y, 40, 40, 5, far);
        p.line(x - 28, y + 28, x + 28, y - 28, 5, far);
        break;
    }
}

}  // namespace

StripEnd ar_strip_end(float w, float h, float ui_scale, const hud_place::Edges& place) {
    // A blade's inner end below its tip, and the line beside it, clear of what the blade sways by.
    const auto tip = canopy::project(int(w), int(h), true, canopy::kWedgeX[3], canopy::kWedgeTop[3], ui_scale, place);
    const auto foot = canopy::project(int(w), int(h), true, canopy::kWedgeX[2], canopy::kWedgeBot[2], ui_scale, place);
    StripEnd e;
    e.lean = (tip.x - foot.x) / std::max(1.0f, foot.y - tip.y);
    // Blades grown, or brought in, until they all but meet are high enough for it to go under them.
    e.at = std::clamp(foot.x + h * 40 / 1080 - (h - foot.y) * e.lean, w * 0.06f, w / 2 - h * 400 / 1080);
    return e;
}

namespace {

// What is on, how it knows where it is and what is missing, in the middle of a piece between the blades.
void draw_strip(std::vector<PageOp>* out, const ArLauncher& a, const ArRise& r, float x, float y, float w, float h,
                float ui_scale, const StripEnd& end, const HudTheme& T, const PageWidth& width) {
    static const float kInk[3] = {0.02f, 0.05f, 0.08f}, kAmber[3] = {1.0f, 0.72f, 0.15f};
    const float shrink = std::clamp(ui_scale, 0.5f, 1.0f), grow = std::clamp(ui_scale, 1.0f, 1.25f), u = h * shrink / 1080;
    const Rgb soft = mix(T.ground, T.text, 0.72f), edge = mix(T.ground, T.text, 0.30f);
    Painter p{{}, width, 0, 0, 1, 1, 1};   // in pixels
    const float high = 46 * u, more = 28 * u * grow, up = high + more * r.hints;
    const float foot = y + h, top = std::round(foot - up + (1 - r.strip) * (up + 4 * u));
    const float xt = x + end.at + (foot - top) * end.lean, xb = x + end.at, mid = x + w / 2;
    PageOp o;
    o.kind = PageOp::Slab; o.x = xt; o.y = top; o.w = 2 * (mid - xt); o.h = foot - top; o.size = xt - xb; o.alpha = 0.86f;
    std::copy(T.ground, T.ground + 3, o.rgb);
    p.ops.push_back(o);

    // Its outline, from the foot of an end up and along to the middle: the blades' rails go on into
    // it, slate at rest, and arming draws the accent in from the ends as it does along them.
    const float t = std::max(2.0f, std::round(3 * u)), side = std::hypot(xt - xb, foot - top), all = side + mid - xt;
    const float cut = std::clamp(r.armed, 0.0f, 1.0f) * all;
    auto run = [&](float from, float to, const float* c) {
        if (to - from < 0.5f) return;
        for (const float m : {1.0f, -1.0f}) {   // each half, the right one mirrored
            auto X = [&](float v) { return mid + m * (v - mid); };
            if (from < side) {
                const float s0 = from / side, s1 = std::min(1.0f, to / side);
                p.put(PageOp::Line, X(xb + (xt - xb) * s0), foot + (top - foot) * s0 + t / 2, X(xb + (xt - xb) * s1), foot + (top - foot) * s1 + t / 2, t, c, 0.95f);
            }
            if (to > side) {
                const float x0 = X(xt + std::max(0.0f, from - side)), x1 = X(xt + to - side);
                p.put(PageOp::Fill, std::min(x0, x1), top, std::abs(x1 - x0), t, 0, c, 0.95f);
            }
        }
    };
    run(0, cut, T.accent);
    run(cut, all, canopy::kRestRgb);

    // One line, as much of what is on by name as there is room for, smaller where it is still too long.
    const float room = 2 * (mid - xt) - 32 * u;
    float px = 21 * u * grow;
    const bool ready = a.need_state == ArLauncher::State::Ready;
    int most = ArLauncher::kTiles;
    std::string what;
    auto takes = [&](const std::string& s) { return s.empty() ? 0.0f : p.wide(s, px); };
    auto total = [&] { return px * 3.2f + takes(what) + (a.place.empty() ? 0 : takes(a.place) + px * 1.8f) + (a.need.empty() ? 0 : takes(a.need) + px * 1.8f); };
    do what = ar_launcher_line(a, most); while (total() > room && most-- > 0);
    if (total() > room) px *= room / total();
    const float base = top + 23 * u + px * 0.36f, tag = px * 2.3f, box = px * 1.35f;
    float at = mid - total() / 2;
    p.put(PageOp::Fill, std::round(at), std::round(top + 23 * u - box / 2), std::round(tag), std::round(box), 0, T.accent, 1);
    p.text("AR", at + tag / 2, base, px * 0.95f, 1, kInk, tag);
    at += px * 3.2f;
    at += p.text(what, at, base, px, 0, T.text, w);
    auto next = [&](const std::string& s, const float* c) {
        if (s.empty()) return;
        p.put(PageOp::Fill, std::round(at + px * 0.9f - 1), std::round(top + 13 * u), std::max(1.0f, std::round(2 * u)), std::round(20 * u), 0, edge, 1);
        at += px * 1.8f;
        at += p.text(s, at, base, px, 0, c, w);
    };
    next(a.place, soft);
    next(a.need, ready ? T.data : kAmber);

    // What the buttons do, under it.
    if (r.hints > 0.02f) {
        static const std::vector<std::pair<const char*, const char*>> kGround{{"UP", "GAMES AND SETTINGS"}, {"DOWN", "OFF"}},
            kFlown{{"UP", "CORNER"}, {"DOWN", "UNDO"}, {"OK", "FINISH"}}, kMaking{{"OK", "FINISH OR CANCEL"}};
        const auto& keys = !a.making ? kGround : a.armed ? kFlown : kMaking;
        const float ks = 16 * u * grow, gap = ks * 0.6f, apart = ks * 2.4f, y1 = top + high + ks * 0.75f;
        float wide = -apart;
        for (const auto& k : keys) wide += p.wide(k.first, ks) + gap + p.wide(k.second, ks) + apart;
        float kx = mid - wide / 2;
        const size_t from = p.ops.size();
        for (const auto& k : keys) {
            kx += p.text(k.first, kx, y1, ks, 0, T.accent, w) + gap;
            kx += p.text(k.second, kx, y1, ks, 0, soft, w) + apart;
        }
        for (size_t i = from; i < p.ops.size(); i++) p.ops[i].alpha = r.hints;
    }
    out->insert(out->end(), std::make_move_iterator(p.ops.begin()), std::make_move_iterator(p.ops.end()));
}

}  // namespace

std::vector<PageOp> ar_panel_page(const ArLauncher& a, int focus, const ArRise& rise, float x, float y, float w, float h,
                                  float ui_scale, const StripEnd& end, const HudTheme& T, const PageWidth& width) {
    static const float kInk[3] = {0.02f, 0.05f, 0.08f}, kAmber[3] = {1.0f, 0.72f, 0.15f};
    // Below 1 it is all smaller, along the bottom edge; above it the words grow as far as their boxes let them.
    const float shrink = std::min(1.0f, std::max(0.5f, ui_scale)), grow = std::min(1.25f, std::max(1.0f, ui_scale));
    static constexpr float kTop = 44, kStrip = 1034;   // the panel's top edge and the strip's
    const float strip = std::clamp(rise.strip, 0.0f, 1.0f), panel = std::clamp(rise.panel, 0.0f, 1.0f);
    const float unit = h * shrink / 1080, bottom = y + h;
    const Rgb box = mix(T.ground, T.text, 0.07f), lit = mix(T.ground, T.text, 0.17f), edge = mix(T.ground, T.text, 0.22f);
    const Rgb soft = mix(T.ground, T.text, 0.72f);
    std::vector<PageOp> out;
    const bool card = focus < ArLauncher::kCards;
    if (strip > 0.003f && panel < 0.997f) draw_strip(&out, a, rise, x, y, w, h, ui_scale, end, T, width);
    if (panel <= 0.003f) return out;

    // It rises over the strip, whole: what is not up yet is under the edge.
    const float down = std::round((1 - panel) * (kStrip - kTop) * unit);
    Painter p{{}, width, x + w * (1 - shrink) / 2, y + h * (1 - shrink) + down, w * shrink / 1920, unit, grow};
    const float top = std::round(p.Y(kTop));
    p.put(PageOp::Fill, x, y, w, h, 0, T.ground, 0.45f * panel);         // the picture, dimmed
    p.put(PageOp::Fill, x, top, w, bottom - top, 0, T.ground, 0.98f);
    p.put(PageOp::Fill, x, top, w, std::max(1.0f, std::round(4 * unit)), 0, T.accent, 1);
    p.text("AR GAMES", 130, 109, 42, 0, T.text, 700);
    p.text(a.quad, 1790, 106, 22, 2, soft, 900);

    // Where the cursor is: corners round it, whatever it is on.
    auto corners = [&](float cx, float cy, float cw, float ch) {
        const float l = std::min(26.0f, ch * 0.34f), t = 5, o = 6;
        const float x0 = cx - o, y0 = cy - o, x1 = cx + cw + o, y1 = cy + ch + o;
        p.fill(x0, y0, l, t, T.text); p.fill(x0, y0, t, l, T.text);
        p.fill(x1 - l, y0, l, t, T.text); p.fill(x1 - t, y0, t, l, T.text);
        p.fill(x0, y1 - t, l, t, T.text); p.fill(x0, y1 - l, t, l, T.text);
        p.fill(x1 - l, y1 - t, l, t, T.text); p.fill(x1 - t, y1 - l, t, l, T.text);
    };

    // Five in a row, the last one (NONE) as wide as what is left of the second: its sign and name
    // side by side, under them what it lacks and the best so far.
    const float cw = kCardW, ch = 212, cgap = 20;
    for (int i = 0; i < ArLauncher::kCards; i++) {
        const auto& c = a.cards[size_t(i)];
        const float cx = 130 + (i % ArLauncher::kCardCols) * (cw + cgap), cy = 140 + (i / ArLauncher::kCardCols) * (ch + cgap);
        const float wide = i == ArLauncher::kNone ? ArLauncher::kNoneCols * (cw + cgap) - cgap : cw;
        const bool on = i == a.chosen, here = i == focus;
        p.fill(cx, cy, wide, ch, here ? lit : box);
        if (on) {
            p.fill(cx, cy, wide, ch, T.accent, 0.10f);
            p.frame(cx, cy, wide, ch, 4, T.accent);
        } else p.frame(cx, cy, wide, ch, 1.5f, edge);
        const Rgb dim = mix(T.ground, T.text, 0.38f), bright = mix(T.ground, T.text, c.off ? 0.34f : here ? 0.95f : 0.75f);
        const Rgb behind = mix(T.ground, T.accent, 0.55f);
        const float mid = c.pill.empty() ? cy + ch / 2 : cy + 68;
        {   // (smaller than it is drawn)
            constexpr float kSmall = 0.64f;
            Painter q{{}, width, p.X(cx + 70), p.Y(mid), p.sx * kSmall, p.sy * kSmall, p.ts};
            icon(q, i, 0, 0, on ? T.accent : bright.c, on ? behind : dim);
            p.ops.insert(p.ops.end(), q.ops.begin(), q.ops.end());
        }
        const float tx = cx + 132, room = cx + wide - 16 - tx, x0 = cx + 20, all = wide - 40;
        const Rgb gone = mix(T.ground, T.text, 0.42f);
        const float* name = on ? T.accent : c.off ? gone.c : T.text;
        // A long name on two lines rather than small.
        const size_t gap = c.name.rfind(' ');
        if (gap != std::string::npos && p.wide(c.name, 32 * p.sy) > room * p.sx) {
            p.text(c.name.substr(0, gap), tx, mid - 3, 30, 0, name, room);
            p.text(c.name.substr(gap + 1), tx, mid + 31, 30, 0, name, room);
        } else p.text(c.name, tx, mid + 12, 32, 0, name, room);
        if (on) {
            const float tw = 70;
            p.fill(cx + wide - tw - 4, cy + 4, tw, 28, T.accent);
            p.text("ON", cx + wide - 4 - tw / 2, cy + 25, 18, 1, kInk, tw - 12);
        }
        if (!c.pill.empty()) {   // full: ready; an outline: not yet
            const bool best = on && !c.best.empty();
            const float px = c.state == ArLauncher::State::Ready ? 21.0f : 19.0f;
            const float long_px = p.width(c.pill, px * p.sy * p.ts) / p.sx;
            // Too long for one line at a size to be read: on two, parted at the space nearest its middle.
            size_t cut = std::string::npos;
            if (long_px > (all - 24) * 1.2f)
                for (size_t i = 0; i < c.pill.size(); i++)
                    if (c.pill[i] == ' ' && (cut == std::string::npos || std::abs(int(2 * i) - int(c.pill.size())) < std::abs(int(2 * cut) - int(c.pill.size())))) cut = i;
            const bool two = cut != std::string::npos;
            const float py = cy + (best ? two ? 114.0f : 122.0f : two ? 134.0f : 138.0f), ph = two ? 56 : 40, pw = std::min(all, two ? all : long_px + 32);
            const float* col = c.state == ArLauncher::State::Ready ? T.data : c.state == ArLauncher::State::Soon ? kAmber : c.off ? gone.c : soft.c;
            const float* ink = c.state == ArLauncher::State::Ready ? kInk : col;
            if (c.state == ArLauncher::State::Ready) p.fill(x0, py, pw, ph, col);
            else p.frame(x0, py, pw, ph, 2, col);
            if (two) {
                p.text(c.pill.substr(0, cut), x0 + pw / 2, py + 24, 18, 1, ink, pw - 24);
                p.text(c.pill.substr(cut + 1), x0 + pw / 2, py + 46, 18, 1, ink, pw - 24);
            } else p.text(c.pill, x0 + pw / 2, py + 27, px, 1, ink, pw - 24);
            if (best) p.text("BEST  " + c.best, x0, cy + 192, 20, 0, T.text, all);
        }
        if (here) corners(cx, cy, wide, ch);
    }

    const float th = 86;
    for (int i = 0; i < ArLauncher::kTiles; i++) {
        const auto& t = a.tiles[size_t(i)];
        const int row = i >= ArLauncher::kPlaceTiles, col = i - row * ArLauncher::kPlaceTiles;
        const Row& in = kRows[2 + row];
        const float tw = in.w, x0 = kPageX + col * (in.w + in.gap), y0 = 652 + row * 132, pad = tw < 210 ? 14 : 18, room = tw - 2 * pad;
        if (col == 0) p.text(row ? "EXTRAS, WITH ANY GAME" : "WHERE YOU FLY, AND HOW", x0, y0 - 12, 18, 0, soft, 900);
        const bool here = ArLauncher::kCards + i == focus;
        p.fill(x0, y0, tw, th, here ? lit : box);
        if (t.on) p.fill(x0, y0 + th - 4, tw, 4, t.off ? edge : T.accent);
        const Rgb gone = mix(T.ground, T.text, 0.42f);
        p.text(t.name, x0 + pad, y0 + 35, 21, 0, t.off ? gone.c : T.text, room);
        // Its value, and what it still lacks after it, both smaller where they would not fit.
        const float* vc = t.off ? gone.c : t.on ? T.accent : soft.c;
        // Where both would be too small to read, what it lacks alone: whether it is on, the tile shows.
        std::string value = t.value, gap = value.empty() ? "" : "  ";
        float px = p.fit(value + gap + t.note, 20, room) / (p.sy * p.ts);
        if (px < 14 && !t.note.empty() && !value.empty()) {
            value = gap = "";
            px = p.fit(t.note, 20, room) / (p.sy * p.ts);
        }
        const float vw = p.text(value, x0 + pad, y0 + 66, px, 0, vc, room);
        if (!t.note.empty()) p.text(t.note, x0 + pad + vw + (gap.empty() ? 0 : px * 0.5f), y0 + 66, px, 0, kAmber, room);
        if (here) corners(x0, y0, tw, th);
    }

    // What the cursor is on does.
    const std::string& help = card ? a.cards[size_t(focus)].help : a.tiles[size_t(focus - ArLauncher::kCards)].help;
    float size = 22;
    std::vector<std::string> lines;
    for (;; size -= 1) {   // two lines, whatever the scale
        lines.assign(1, "");
        for (size_t at = 0; at < help.size();) {
            size_t e = help.find(' ', at);
            if (e == std::string::npos) e = help.size();
            const std::string word = help.substr(at, e - at), trial = lines.back().empty() ? word : lines.back() + " " + word;
            if (!lines.back().empty() && p.wide(trial, size * p.sy * p.ts) > 1660 * p.sx) lines.push_back(word);
            else lines.back() = trial;
            at = e + 1;
        }
        if (lines.size() <= 2 || size <= 14) break;
    }
    for (size_t i = 0; i < lines.size() && i < 2; i++) p.text(lines[i], 130, 922 + 32 * float(i), size, 0, soft, 1660);
    // Its foot: what is on, what it lacks or why not, and what the buttons do.
    p.put(PageOp::Fill, x, std::round(p.Y(kStrip)), w, std::round(p.Y(1080)) - std::round(p.Y(kStrip)), 0, box, 1);
    p.put(PageOp::Fill, x, std::round(p.Y(kStrip)), w, std::max(1.0f, std::round(2 * unit)), 0, edge, 1);
    p.ox = x;   // (its words from edge to edge, whatever the scale)
    const float wide = 1920 / shrink, base = 1066;
    size = 21;
    auto takes = [&](const std::string& s, float px) { return s.empty() ? 0.0f : p.wide(s, px * p.sy * p.ts) / p.sx; };
    p.fill(48, kStrip + 10, 52, 28, T.accent);
    p.text("AR", 74, kStrip + 31, 20, 1, kInk, 44);
    const std::string keys = std::string("OK  ") + (card ? focus == a.chosen ? "DONE" : "CHOOSE" : "CHANGE") + "      BACK  CLOSE";
    const float right = wide - 88 - p.text(keys, wide - 48, base, 18, 2, T.accent, wide * 0.4f);
    // Then what is on, as much of it by name as there is room for, and the rest after it.
    const bool said = !a.said.empty();
    const std::string& need = said ? a.said : a.need;
    const bool ready = !said && a.need_state == ArLauncher::State::Ready;
    const float gap = 34, rest = (a.place.empty() ? 0 : takes(a.place, size) + gap) + (need.empty() ? 0 : takes(need, size) + gap);
    const float room = std::max(200.0f, right - 122 - rest);
    int most = ArLauncher::kTiles;
    std::string what = ar_launcher_line(a, most);
    while (most > 0 && takes(what, size) > room) what = ar_launcher_line(a, --most);
    float at = 122 + p.text(what, 122, base, size, 0, T.text, room);
    auto next = [&](const std::string& s, const float* c) {
        if (s.empty()) return;
        p.fill(at + gap / 2 - 1, kStrip + 14, 2, 20, edge);
        at += gap + p.text(s, at + gap, base, size, 0, c, std::max(80.0f, right - at - gap));
    };
    next(a.place, soft);
    next(need, ready ? T.data : kAmber);
    out.insert(out.end(), std::make_move_iterator(p.ops.begin()), std::make_move_iterator(p.ops.end()));
    return out;
}

}  // namespace kestrel_ui
