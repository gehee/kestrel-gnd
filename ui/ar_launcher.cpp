#include "ui/ar_launcher.hpp"
#include "ui/canopy.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace kestrel_ui {

ArLauncher ar_launcher_base() {
    ArLauncher a;
    using C = ArLauncher::Card;
    int sign = 0;   // (no 1: the drawing of a game that is gone)
    auto card = [&](const char* id, const char* name, const char* help) { C c; c.id = id; c.name = name; c.help = help; c.sign = sign++; if (sign == 1) sign++; c.by = "fpvOS"; return c; };
    a.cards = {
        card("ar_gates", "AR GATES", "Race a course of gates recorded where you fly, with lap times. In the air, Down sends you back to gate 1."),
        card("ar_popup", "POP-UP GATES", "One gate at a time comes up ahead, for a few seconds. Gates in a row score more. "
             "It cannot see trees, wires or people."),
        card("ar_coins", "COIN RUN", "20 coins against the clock, in any order. In a Play Area they are spread over it; without one "
             "they are left where you fly. In the air, Down starts again, twice sets new ones."),
        card("ar_tower", "FREESTYLE PLAYGROUND", "A dive tower, a trick box that asks for a move, and a gate to loop over, in any order for one score. "
             "It cannot see trees, wires or people."),
        card("ar_air_race", "AIR RACE", "12 gates in the air. Fly each as the drawing in it shows; the nearer, the more points. Its Race Level says how hard: "
             "banks, then steeper ones, then upside down and backward. It cannot see trees, wires or people."),
        card("ar_bando", "BANDO", "A building of light to fly into. Through the lit gap scores, more the sooner after the last; down the shaft from the roof scores most. "
             "Through a wall ends the chain. It cannot see trees, wires or people."),
        card("ar_snake", "SNAKE", "Take the pellets. The way you flew stays behind you as a tail, longer with each one: fly into it and the run is over. "
             "Over or under it is fair. It cannot see trees, wires or people."),
        card("ar_worlds", "WORLDS", "A world in the air to fly in: an island with tunnels, or a canyon with a river. Its option World says which. "
             "They cannot see trees, wires or people."),
        card("ar_lockdown", "LOCKDOWN", "Security machines come in waves. Stand in the air and turn to face them: the gun fires by itself, or with USER1 (its option Fire). One that takes aim is put off by a hit. "
             "Made for a room, without a GPS; larger with one. Leave the quad still for 2 s before you arm. It cannot see walls or people."),
        card("ar_none", "DISABLED", ""),
    };
    a.cards.back().sign = ArLauncher::kSignNone;
    auto tile = [](const char* id, const char* name, bool extra, const char* help) {
        ArLauncher::Tile t; t.id = id; t.name = name; t.extra = extra; t.help = help; return t;
    };
    // What AR itself is set to, whatever the game. A game's own options are on its page (ArLauncher::Option).
    a.tiles = {
        tile("ar_room_m", "ROOM SIZE", false, "How large the clear floor is, for flying in a room without a GPS. The games stay inside it. A quad with a GPS is on OUTDOORS by itself. "
             "It cannot see walls or people."),
        tile("ar_area", "PLAY AREA", false, "Keeps the games inside a field you have flown round. OK, then fly: each press of Betaflight's USER1 "
             "puts a corner where you are, held 2 s it is done. In a game, USER1 puts the targets up anew; in Lockdown it can fire."),
        tile("ar_area_delete", "DELETE AREA", false, "The games then put things up round the take-off again. While one is being made: back to how it was before."),
        tile("ar_ceiling_m", "CEILING HEIGHT", false, "For Ceiling. BY COUNTRY: the limit for flying for fun in SYSTEM > Country, where one is known. "
             "Or your own, over the take-off. Check the rules where you fly."),
        tile("ar_sounds", "SOUNDS", false, "How loud the games are. They play over HDMI: to the screen's speakers, or headphones on it. A screen that takes no "
             "sound says so here. Battery and other warnings stay on the beeper, and the games go quiet for them."),
        tile("ar_gyro", "GYRO", false, "Which gyro turns the AR view. AUTO: the camera's, or Betaflight's where the camera has none. "
             "To compare the two, choose one before you arm. One that is not there: the other is used."),
        tile("ar_baro", "BAROMETER", false, "Holds the height with Betaflight's barometer. OFF: by the GPS, which wanders by several metres. "
             "To compare the two, choose one before you arm: in the air it stays as it was."),
        tile("ar_check", "QUAD CHECK", false, "What AR needs from your quad: what is fine, and what to change in Betaflight for the rest."),
        tile("ar_signal", "SIGNAL MAP", true, "The video link over the field, as dots in the air: green, amber, red where you have flown, grey where it "
             "has not been measured. Needs a GPS."),
        tile("ar_home", "HOME POINT", true, "A post of light where Betaflight has home, how far it is, and an arrow towards it when it is out of the "
             "picture. Needs a GPS."),
        tile("ar_map", "MINI-MAP", true, "From above, north up: your way, home, the gates or targets. If the video is lost it stays, with where the quad "
             "was last seen."),
        tile("ar_ceiling", "CEILING", true, "A net of light at the height allowed, when you come near it. Counted from take-off, not from the ground under "
             "you. An aid, not legal advice: it knows no zones and does not stop the quad."),
    };
    for (auto& t : a.tiles) t.opens = t.id == "ar_check";
    return a;
}

std::string ar_launcher_line(const ArLauncher& a, int most) {
    static const char* const kDot = "  \xE2\x80\xA2  ";
    std::string s = a.chosen != ArLauncher::kNone && a.chosen >= 0 && a.chosen < int(a.cards.size()) ? a.cards[size_t(a.chosen)].name : std::string();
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

int ar_card_at(const ArLauncher& a, int place) {
    const int n = int(a.cards.size());
    place = std::clamp(place, 0, std::max(0, n - 1));
    return n <= ArLauncher::kNone || place > ArLauncher::kNone ? place : place == 0 ? ArLauncher::kNone : place - 1;
}
int ar_place_of(const ArLauncher& a, int card) {
    const int n = int(a.cards.size());
    return n <= ArLauncher::kNone || card > ArLauncher::kNone ? card : card == ArLauncher::kNone ? 0 : card + 1;
}
static const std::vector<const char*>& ar_chip_ids(const ArLauncher& a) {
    // The play area, then what can be in the picture beside a game. Without a GPS none of it can: then what is set in a room.
    static const std::vector<const char*> kField = {"ar_area", "ar_home", "ar_ceiling", "ar_map", "ar_signal"}, kRoom = {"ar_room_m", "ar_sounds", "ar_gyro"};
    for (const auto& t : a.tiles) if (t.id == "ar_home") return t.off ? kRoom : kField;
    return kField;
}
int ar_chips(const ArLauncher& a) { return int(ar_chip_ids(a).size()) + 1; }
int ar_chip_tile(const ArLauncher& a, int chip) {
    const auto& ids = ar_chip_ids(a);
    if (chip >= 0 && chip < int(ids.size()))
        for (int i = 0; i < ArLauncher::kTiles; i++) if (a.tiles[size_t(i)].id == ids[size_t(chip)]) return i;
    return -1;
}

void ar_cursor_fit(const ArLauncher& a, ArCursor* c) {
    c->card = std::clamp(c->card, 0, std::max(0, int(a.cards.size()) - 1));
    c->chip = std::clamp(c->chip, 0, ar_chips(a) - 1);
    c->tile = std::clamp(c->tile, 0, ArLauncher::kTiles - 1);
    if (c->where == ArCursor::Page && (a.options.empty() || c->card != a.chosen || a.chosen == ArLauncher::kNone)) c->where = ArCursor::Games;
    c->row = std::clamp(c->row, 0, int(a.options.size()));
    c->of = std::clamp(c->of, 0, ArLauncher::kTiles - 1);
    const auto& picks = a.tiles[size_t(c->of)].picks;
    if (c->where == ArCursor::Pick && picks.empty()) c->where = c->from;
    c->pick = std::clamp(c->pick, 0, std::max(0, int(picks.size()) - 1));
    if (c->where == ArCursor::Check && a.checks.empty()) c->where = ArCursor::Settings;
    c->check = std::clamp(c->check, 0, std::max(0, int(a.checks.size()) - 1));
}

ArCursor ar_cursor_at(const ArLauncher& a, int card) {
    ArCursor c;
    c.card = card;
    ar_cursor_fit(a, &c);
    return c;
}

ArAsk ar_panel_key(const ArLauncher& a, ArCursor* c, ArKey key, bool repeat) {
    ar_cursor_fit(a, c);
    ArAsk ask;
    auto set = [&](const std::string& id, int v) { ask.what = ArAsk::kSet; ask.id = id; ask.value = v; };
    auto set_tile = [&](int i) {
        const auto& t = a.tiles[size_t(i)];
        if (t.off) return;
        if (t.opens) {   // on the first thing to put right
            c->where = ArCursor::Check; c->check = 0;
            for (size_t k = a.checks.size(); k-- > 0;) if (a.checks[k].state == ArLauncher::State::Missing) c->check = int(k);
            return;
        }
        if (t.picks.empty()) { set(t.id, t.next); return; }
        c->from = c->where; c->where = ArCursor::Pick; c->of = i; c->pick = 0;   // (on the one it is)
        for (size_t k = 0; k < t.picks.size(); k++) if (t.picks[k].value == t.now) c->pick = int(k);
    };
    switch (c->where) {
    case ArCursor::Page: {
        // The page of the game that is on: a row for each option, and under them BACK TO DEFAULTS.
        const int n = int(a.options.size());
        const ArLauncher::Option* o = c->row < n ? &a.options[size_t(c->row)] : nullptr;
        switch (key) {
        case ArKey::Back: if (!repeat) c->where = ArCursor::Games; break;
        case ArKey::Up:   c->row = std::max(0, c->row - 1); break;
        case ArKey::Down: c->row = std::min(n, c->row + 1); break;
        case ArKey::Left:
        case ArKey::Right: {
            if (!o || o->off || o->open || a.armed) break;   // (nothing of a game's is changed in the air)
            const int to = key == ArKey::Left ? o->less : o->more;
            if (to != o->now) set(o->set, to);
            break;
        }
        case ArKey::Ok:
            if (repeat || a.armed) break;
            if (!o) {
                if (std::any_of(a.options.begin(), a.options.end(), [](const ArLauncher::Option& x) { return x.changed; })) set("opt.defaults", 1);
            } else if (!o->off && (o->open || o->ok != o->now)) set(o->set, o->ok);
            break;
        }
        break;
    }
    case ArCursor::Pick: {
        // All that a setting can be, in a row: OK takes the one the cursor is on, Back leaves it as it was.
        const auto& t = a.tiles[size_t(c->of)];
        switch (key) {
        case ArKey::Back:  if (!repeat) c->where = c->from; break;
        case ArKey::Left:  c->pick = std::max(0, c->pick - 1); break;
        case ArKey::Right: c->pick = std::min(int(t.picks.size()) - 1, c->pick + 1); break;
        case ArKey::Ok:
            if (repeat) break;
            if (const int v = t.picks[size_t(c->pick)].value; v != t.now) set(t.id, v);
            c->where = c->from;
            break;
        case ArKey::Up: case ArKey::Down: break;
        }
        break;
    }
    case ArCursor::Check:
        if (key == ArKey::Back && !repeat) c->where = ArCursor::Settings;
        else if (key == ArKey::Up) c->check = std::max(0, c->check - 1);
        else if (key == ArKey::Down) c->check++;   // (no further than the last: ar_cursor_fit)
        break;
    case ArCursor::Settings: {
        // Two columns: where and how, and the extras.
        const int first = c->tile < ArLauncher::kPlaceTiles ? 0 : ArLauncher::kPlaceTiles, end = first ? ArLauncher::kTiles : ArLauncher::kPlaceTiles;
        switch (key) {
        case ArKey::Back:  if (!repeat) c->where = ArCursor::Chips; break;
        case ArKey::Up:    c->tile = std::max(first, c->tile - 1); break;
        case ArKey::Down:  c->tile = std::min(end - 1, c->tile + 1); break;
        case ArKey::Left:  if (first) c->tile -= first; break;
        case ArKey::Right: if (!first) c->tile = std::min(ArLauncher::kTiles - 1, c->tile + ArLauncher::kPlaceTiles); break;
        case ArKey::Ok:    if (!repeat) set_tile(c->tile); break;
        }
        break;
    }
    case ArCursor::Chips:
        switch (key) {
        case ArKey::Back:  if (!repeat) ask.what = ArAsk::kLeave; break;
        case ArKey::Up:    c->where = ArCursor::Games; break;
        case ArKey::Down:  if (!repeat) ask.what = ArAsk::kLeave; break;   // past the last row: the strip
        case ArKey::Left:  c->chip = std::max(0, c->chip - 1); break;
        case ArKey::Right: c->chip = std::min(ar_chips(a) - 1, c->chip + 1); break;
        case ArKey::Ok:
            if (repeat) break;
            if (const int t = ar_chip_tile(a, c->chip); t >= 0) set_tile(t);
            else { c->where = ArCursor::Settings; c->tile = 0; }
            break;
        }
        break;
    case ArCursor::Games: {
        const int place = ar_place_of(a, c->card);
        switch (key) {
        case ArKey::Back:  if (!repeat) ask.what = ArAsk::kLeave; break;
        case ArKey::Up:    break;
        case ArKey::Down:  c->where = ArCursor::Chips; break;
        case ArKey::Left:  c->card = ar_card_at(a, place - 1); break;
        case ArKey::Right: c->card = ar_card_at(a, place + 1); break;
        case ArKey::Ok:
            if (repeat || a.cards.empty()) break;
            // On the game that is on: its page, if it has one; else there is no more to do here.
            if (c->card == a.chosen) {
                if (a.options.empty() || a.chosen == ArLauncher::kNone || a.armed) ask.what = ArAsk::kLeave;
                else { c->where = ArCursor::Page; c->row = 0; }
            } else if (a.cards[size_t(c->card)].dead) set("ar_mods", 1);   // (why, and to take it off)
            else if (!a.cards[size_t(c->card)].off) set(a.cards[size_t(c->card)].id, 1);
            break;
        }
        break;
    }
    }
    ar_cursor_fit(a, c);
    return ask;
}

bool ArEase::step(const ArLauncher& a, const ArCursor& at, float dt) {
    bool moving = false;
    auto follow = [&](float* v, float to, float tau, float near) {
        *v += (to - *v) * (1 - std::exp(-dt / tau));
        if (std::fabs(to - *v) < near) *v = to; else moving = true;
    };
    const float to = float(ar_place_of(a, at.card));
    if (place < 0) place = to;
    follow(&place, to, 0.075f, 0.002f);
    follow(&page, at.where == ArCursor::Page ? 1.0f : 0.0f, 0.06f, 0.004f);
    follow(&settings, at.where == ArCursor::Settings ? 1.0f : 0.0f, 0.06f, 0.004f);
    follow(&pick, at.where == ArCursor::Pick ? 1.0f : 0.0f, 0.06f, 0.004f);
    follow(&check, at.where == ArCursor::Check ? 1.0f : 0.0f, 0.06f, 0.004f);
    return moving;
}
void ArEase::to(ArRise* r) const {
    auto ease = [](float t) { return t * t * (3 - 2 * t); };
    r->place = place; r->page = ease(page); r->settings = ease(settings); r->pick = ease(pick); r->check = ease(check);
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
    // What was put from `from` on, a group: so much of it showing, and moved down by dy.
    void fade(size_t from, float a, float dy = 0) {
        if (a <= 0.003f) { ops.resize(from); return; }   // (not showing at all: not drawn)
        for (size_t i = from; i < ops.size(); i++) {
            ops[i].alpha *= a;
            if (ops[i].kind == PageOp::Shade) ops[i].size *= a;
            ops[i].y += dy * sy;
            if (ops[i].kind == PageOp::Line) ops[i].h += dy * sy;
        }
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
    case 9:   // a machine held in the sight, and two shots at it
        p.ring(x, y - 8, 34, 34, 5, far);
        p.ring(x, y - 8, 13, 13, 7, near);
        p.line(x - 34, y - 8, x - 58, y - 8, 5, far); p.line(x + 34, y - 8, x + 58, y - 8, 5, far);
        p.line(x - 58, y - 20, x - 58, y + 4, 6, far); p.line(x + 58, y - 20, x + 58, y + 4, 6, far);
        for (const float a : {-1.0f, 1.0f}) {
            for (const float b : {-1.0f, 1.0f}) {
                p.line(x + a * 76, y - 8 + b * 48, x + a * 54, y - 8 + b * 48, 4, near);
                p.line(x + a * 76, y - 8 + b * 48, x + a * 76, y - 8 + b * 28, 4, near);
            }
            p.line(x + a * 30, y + 60, x + a * 10, y + 16, 4, near);
        }
        break;
    case 10: {   // two walls and the river that winds out from between them, an arch over it
        const float l[8][2] = { { -80, -40 }, { -56, -50 }, { -34, -34 }, { -30, -8 }, { -36, 14 }, { -48, 24 }, { -52, 48 }, { -80, 54 } };
        const float r[8][2] = { { 80, -46 }, { 60, -54 }, { 38, -42 }, { 32, -14 }, { 34, 12 }, { 48, 22 }, { 54, 46 }, { 80, 52 } };
        for (int i = 0; i < 7; i++) {
            p.line(x + l[i][0], y + l[i][1], x + l[i + 1][0], y + l[i + 1][1], 4, far);
            p.line(x + r[i][0], y + r[i][1], x + r[i + 1][0], y + r[i + 1][1], 4, far);
        }
        p.line(x - 34, y - 34, x, y - 46, 4, far); p.line(x, y - 46, x + 38, y - 42, 4, far);
        p.line(x - 31, y - 14, x - 14, y - 26, 4, far); p.line(x - 14, y - 26, x + 14, y - 27, 4, far); p.line(x + 14, y - 27, x + 32, y - 16, 4, far);
        const float a[6][2] = { { 6, -8 }, { 12, 4 }, { 2, 16 }, { -14, 28 }, { -18, 42 }, { -8, 58 } }, b[6][2] = { { 14, -8 }, { 24, 4 }, { 18, 18 }, { 10, 30 }, { 14, 44 }, { 32, 58 } };
        for (int i = 0; i < 5; i++) {
            p.line(x + a[i][0], y + a[i][1], x + a[i + 1][0], y + a[i + 1][1], 5, near);
            p.line(x + b[i][0], y + b[i][1], x + b[i + 1][0], y + b[i + 1][1], 5, near);
        }
        break;
    }
    case ArLauncher::kSignSurprise: {   // a globe, its middle lit: a world, whichever
        p.ring(x, y, 50, 50, 5, far);
        p.ring(x, y, 22, 50, 4, far);
        p.line(x - 50, y, x - 22, y, 4, far); p.line(x + 22, y, x + 50, y, 4, far);
        p.line(x - 43, y - 25, x - 19, y - 25, 3, far); p.line(x + 19, y - 25, x + 43, y - 25, 3, far);
        p.line(x - 43, y + 25, x - 19, y + 25, 3, far); p.line(x + 19, y + 25, x + 43, y + 25, 3, far);
        p.line(x - 10, y - 14, x - 2, y - 24, 6, near); p.line(x - 2, y - 24, x + 10, y - 16, 6, near); p.line(x + 10, y - 16, x, y, 6, near);
        p.line(x, y, x, y + 8, 6, near); p.line(x, y + 19, x, y + 24, 6, near);
        break;
    }
    case -1: {   // a mod: a part of six sides that goes in, and what it brings
        const float r = 50, hy = r * 0.866f;
        const float px[6] = {r, r / 2, -r / 2, -r, -r / 2, r / 2}, py[6] = {0, hy, hy, 0, -hy, -hy};
        for (int i = 0; i < 6; i++) p.line(x + px[i], y + py[i], x + px[(i + 1) % 6], y + py[(i + 1) % 6], 4, far);
        p.ring(x, y, 17, 17, 6, near);
        p.line(x + r, y, x + r + 22, y, 4, far); p.line(x - r, y, x - r - 22, y, 4, far);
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

// The strip's top edge, as far up as it is.
float strip_top(const ArRise& r, float y, float h, float ui_scale) {
    const float shrink = std::clamp(ui_scale, 0.5f, 1.0f), grow = std::clamp(ui_scale, 1.0f, 1.25f), u = h * shrink / 1080;
    const float up = 46 * u + 28 * u * grow * r.hints;
    return std::round(y + h - up + (1 - r.strip) * (up + 4 * u));
}
// How far down the panel is, from its place to the strip's edge.
float panel_down(const ArRise& r, float y, float h, float ui_scale) {
    const float shrink = std::clamp(ui_scale, 0.5f, 1.0f);
    return std::round((1 - std::clamp(r.panel, 0.0f, 1.0f)) * (strip_top(r, y, h, ui_scale) - y - h * (1 - shrink)));
}

// What is on, how it knows where it is and what is missing, in the middle of a piece between the blades.
void draw_strip(std::vector<PageOp>* out, const ArLauncher& a, const ArRise& r, float x, float y, float w, float h,
                float ui_scale, const StripEnd& end, const HudTheme& T, const PageWidth& width, float edge_at = -1, float fold = 1) {
    static const float kInk[3] = {0.02f, 0.05f, 0.08f}, kAmber[3] = {1.0f, 0.72f, 0.15f};
    const float shrink = std::clamp(ui_scale, 0.5f, 1.0f), grow = std::clamp(ui_scale, 1.0f, 1.25f), u = h * shrink / 1080;
    const Rgb soft = mix(T.ground, T.text, 0.72f), edge = mix(T.ground, T.text, 0.30f);
    Painter p{{}, width, 0, 0, 1, 1, 1};   // in pixels
    // (the panel folding into it: its top at the panel's edge, its ends on their way in from the picture's sides)
    const float high = 46 * u, foot = y + h, rest = strip_top(r, y, h, ui_scale), top = edge_at < 0 ? rest : edge_at, mid = x + w / 2;
    const float xb = x + end.at * fold - (foot - top) * end.lean * (1 - fold), xt = xb + (foot - top) * end.lean;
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
    const float room = 2 * (mid - x - end.at - (foot - rest) * end.lean) - 32 * u;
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
        const std::vector<std::pair<const char*, const char*>> kGround{{"UP", "GAMES AND SETTINGS"}, {a.off_key, "OFF"}};
        static const std::vector<std::pair<const char*, const char*>> kFlown{{"UP", "CORNER"}, {"DOWN", "UNDO"}, {"OK", "FINISH"}}, kMaking{{"OK", "FINISH OR CANCEL"}};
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

float ar_panel_folded(float panel) {
    const float t = std::clamp(1 - panel / 0.40f, 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}

int ar_panel_covers(const ArRise& r, float y, float h, float ui_scale) {
    if (r.panel <= 0.003f || ar_panel_folded(r.panel) > 0) return -1;
    return int(std::ceil(std::round(y + h * (1 - std::clamp(ui_scale, 0.5f, 1.0f)) + panel_down(r, y, h, ui_scale))));
}

std::vector<PageOp> ar_panel_page(const ArLauncher& a, const ArCursor& at, const ArRise& rise, float x, float y, float w, float h,
                                  float ui_scale, const StripEnd& end, const HudTheme& T, const PageWidth& width) {
    static const float kInk[3] = {0.02f, 0.05f, 0.08f}, kAmber[3] = {1.0f, 0.72f, 0.15f};
    // Below 1 it is all smaller, along the bottom edge; above it the words grow as far as their boxes let them.
    const float shrink = std::min(1.0f, std::max(0.5f, ui_scale)), grow = std::min(1.25f, std::max(1.0f, ui_scale));
    static constexpr float kFoot = 1034, kLeft = 130, kRight = 1790;   // the strip's top edge; the words' sides
    const float strip = std::clamp(rise.strip, 0.0f, 1.0f), panel = std::clamp(rise.panel, 0.0f, 1.0f);
    const float unit = h * shrink / 1080, bottom = y + h;
    const Rgb box = mix(T.ground, T.text, 0.07f), lit = mix(T.ground, T.text, 0.17f), edge = mix(T.ground, T.text, 0.22f);
    const Rgb soft = mix(T.ground, T.text, 0.72f), gone = mix(T.ground, T.text, 0.42f);
    std::vector<PageOp> out;
    const int n = int(a.cards.size());
    if (strip > 0.003f && (panel <= 0.003f || !n)) draw_strip(&out, a, rise, x, y, w, h, ui_scale, end, T, width);
    if (panel <= 0.003f || !n) return out;
    const int shown = std::clamp(at.card, 0, n - 1);
    const auto& card = a.cards[size_t(shown)];
    const float place = rise.place >= 0 ? std::min(rise.place, float(n - 1)) : float(ar_place_of(a, shown));
    // The two pages over the games: the one of the game that is on, and all settings. The games' own goes
    // first and the page's comes after, so that the one is not read through the other.
    const float page = std::clamp(rise.page, 0.0f, 1.0f), settings = std::clamp(rise.settings, 0.0f, 1.0f), picks = std::clamp(rise.pick, 0.0f, 1.0f), checks = std::clamp(rise.check, 0.0f, 1.0f);
    const float plain = std::min(1.0f, settings + picks + checks), over = std::max(page, plain);   // (from the one to the other the games stay away)
    auto going = [](float t) { return std::clamp(1 - t / 0.6f, 0.0f, 1.0f); };
    auto coming = [](float t) { return std::clamp((t - 0.4f) / 0.6f, 0.0f, 1.0f); };

    // It rises out of the strip, whole: what is not up yet is under the edge.
    const float down = panel_down(rise, y, h, ui_scale), folded = ar_panel_folded(panel);
    Painter p{{}, width, x + w * (1 - shrink) / 2, y + h * (1 - shrink) + down, w * shrink / 1920, unit, grow};
    const float top = std::round(p.Y(0)), foot = std::round(p.Y(kFoot));
    // The picture above it, dimmed; all of it as the sides close in, or the corners would be brighter.
    if (top > y + 1) p.put(PageOp::Fill, x, y, w, folded > 0 ? h : top - y, 0, T.ground, 0.45f * panel);
    std::vector<PageOp> small;   // the strip it folds into: its piece first, under all
    if (folded > 0) {
        draw_strip(&small, a, rise, x, y, w, h, ui_scale, end, T, width, top, folded);
        small[0].alpha = 1 + (small[0].alpha - 1) * folded;
        p.ops.push_back(small[0]);
    } else p.put(PageOp::Fill, x, top, w, bottom - top, 0, T.ground, 1);
    // Its own words and pictures are gone as its sides begin to close, and the strip's come after.
    const float words = std::clamp((panel - 0.40f) / 0.28f, 0.0f, 1.0f), theirs = std::clamp((folded - 0.25f) / 0.75f, 0.0f, 1.0f);
    const size_t own = p.ops.size();
    if (rise.kept && words > 0.003f) p.put(PageOp::Whole, x, top, w, bottom - top, 0, T.text, 1);
    if (top > y + 1) p.put(PageOp::Fill, x, top, w, std::max(1.0f, std::round(4 * unit)), 0, T.accent, 1);
    auto finish = [&] {
        if (words < 1) p.fade(own, words);
        for (size_t i = 1; i < small.size(); i++) if (theirs > 0.003f) { p.ops.push_back(small[i]); p.ops.back().alpha *= theirs; }
        out.insert(out.end(), std::make_move_iterator(p.ops.begin()), std::make_move_iterator(p.ops.end()));
    };
    if (rise.kept) { finish(); return out; }

    // ---- the pieces
    // Where the cursor is: corners round it.
    auto corners = [&](float cx, float cy, float cw, float ch) {
        const float l = std::min(26.0f, ch * 0.34f), t = 5, o = 6;
        const float x0 = cx - o, y0 = cy - o, x1 = cx + cw + o, y1 = cy + ch + o;
        p.fill(x0, y0, l, t, T.text); p.fill(x0, y0, t, l, T.text);
        p.fill(x1 - l, y0, l, t, T.text); p.fill(x1 - t, y0, t, l, T.text);
        p.fill(x0, y1 - t, l, t, T.text); p.fill(x0, y1 - l, t, l, T.text);
        p.fill(x1 - l, y1 - t, l, t, T.text); p.fill(x1 - t, y1 - l, t, l, T.text);
    };
    auto takes = [&](const std::string& s, float px) { return s.empty() ? 0.0f : p.wide(s, px * p.sy * p.ts) / p.sx; };   // (design units)
    // Words on lines no wider than `room`, as large as leaves them no more than `most` lines (never under 16).
    auto lines_of = [&](const std::string& words, float room, size_t most, float* size) {
        std::vector<std::string> lines;
        for (;; *size -= 1) {
            lines.assign(1, "");
            for (size_t from = 0; from < words.size();) {
                size_t e = words.find(' ', from);
                if (e == std::string::npos) e = words.size();
                const std::string word = words.substr(from, e - from), trial = lines.back().empty() ? word : lines.back() + " " + word;
                if (!lines.back().empty() && takes(trial, *size) > room) lines.push_back(word);
                else lines.back() = trial;
                from = e + 1;
            }
            if (lines.size() <= most || *size <= 16) break;
        }
        if (lines.size() > most) lines.resize(most);
        return lines;
    };
    auto paragraph = [&](const std::string& words, float px, float base, float room, size_t most, float size, float foot) {   // (none of its lines under `foot`)
        const auto lines = lines_of(words, room, most, &size);
        const float pitch = std::min(size * std::max(1.36f, 1.27f * p.ts), lines.size() > 1 ? (foot - base) / float(lines.size() - 1) : 1e9f);
        for (size_t i = 0; i < lines.size(); i++) p.text(lines[i], px, base + pitch * float(i), size, 0, soft, room);
        return base + pitch * float(lines.size());
    };
    // Part of the ground colour over a picture, from a0 to a1, in steps along a curve: no edge to be seen.
    auto shade = [&](float x0, float y0, float wide, float high, bool upright, float a0, float a1) {
        constexpr int kSteps = 6;
        auto curve = [&](int i) { const float t = float(i) / kSteps; return a0 + (a1 - a0) * t * t * (3 - 2 * t); };
        for (int i = 0; i < kSteps; i++) {
            const float from = std::round((upright ? y0 : x0) + (upright ? high : wide) * i / kSteps), to = std::round((upright ? y0 : x0) + (upright ? high : wide) * (i + 1) / kSteps);
            if (to <= from) continue;
            if (upright) p.put(PageOp::Shade, x0, from, wide, to - from, curve(i + 1), T.ground, curve(i));
            else p.put(PageOp::Shade, from, y0, to - from, high, curve(i + 1), T.ground, curve(i));
            p.ops.back().align = upright;
        }
    };
    auto picture = [&](const std::string& cover, float x0, float y0, float wide, float high, float alpha, bool small) {
        p.put(PageOp::Image, x0, y0, wide, high, 0, T.text, alpha);
        p.ops.back().text = cover; p.ops.back().small = small;
        p.ops.back().clip0 = x; p.ops.back().clip1 = x + w;
    };
    auto sign = [&](const ArLauncher::Card& c, float mx, float my, float scale, const float* near, const float* far) {
        Painter q{{}, width, p.X(mx), p.Y(my), p.sx * scale, p.sy * scale, p.ts};
        icon(q, c.sign, 0, 0, near, far);
        p.ops.insert(p.ops.end(), q.ops.begin(), q.ops.end());
    };
    // What the game lacks, full where it is ready, an outline where not yet; and the best so far after it.
    auto standing = [&](const ArLauncher::Card& c, float y0, float high) {
        float px = kLeft;
        if (!c.pill.empty()) {
            const bool ready = c.state == ArLauncher::State::Ready;
            const float* col = ready ? T.data : c.state == ArLauncher::State::Soon ? kAmber : c.off ? gone.c : soft.c;
            const float pw = std::min(620.0f, takes(c.pill, 22) + 32);
            if (ready) p.fill(px, y0, pw, high, col); else p.frame(px, y0, pw, high, 2, col);
            p.text(c.pill, px + pw / 2, y0 + high / 2 + 8, 22, 1, ready ? kInk : col, pw - 24);
            px += pw + 24;
        }
        if (!c.best.empty()) {
            px += p.text("BEST", px, y0 + high / 2 + 9, 24, 0, soft, 120) + 12;
            p.text(c.best, px, y0 + high / 2 + 12, 34, 0, T.text, 460);
        }
    };

    // ---- the game's picture, over the right of the screen and into the ground at its left and foot. Between two
    // games on the way, both; on the game's page, down to the foot.
    {
        const size_t from = p.ops.size();
        const float x0 = std::round(p.X(600)), y1 = std::round(p.Y(752 + (kFoot - 752) * page)), wide = x + w - x0, high = y1 - top;
        const int under = int(std::floor(place));
        const float part = place - float(under);
        auto one = [&](int i, float alpha) {
            if (i < 0 || i >= n) return;
            const auto& c = a.cards[size_t(ar_card_at(a, i))];
            if (ar_card_at(a, i) == ArLauncher::kNone) return;   // (no game, nothing in the middle of the screen)
            if (!c.cover.empty()) picture(c.cover, x0, top, wide, high, alpha * (c.off ? 0.4f : 1.0f), false);
            else if (alpha > 0) {
                const size_t s = p.ops.size();
                sign(c, 1330 + 130 * page, 400 + 80 * page, 3.2f, mix(T.ground, T.accent, c.off ? 0.25f : 0.75f), mix(T.ground, T.text, 0.22f));
                p.fade(s, alpha);
            }
        };
        const bool covered = part > 0 && under + 1 < n && !a.cards[size_t(ar_card_at(a, under + 1))].cover.empty();
        one(under, covered ? 1 : 1 - part);
        if (part > 0) one(under + 1, part);
        shade(x0, top, p.X(1140) - x0, high, false, 1, 0);
        shade(x0, top, wide, p.Y(170) - top, true, 0.8f, 0);
        shade(x0, y1 - 210 * unit, wide, 210 * unit, true, 0, 1);
        if (plain > 0.003f) p.fade(from, going(plain));
        // The ones beside it, for when the cursor is there.
        if (over < 0.003f) for (const int i : {ar_place_of(a, shown) - 1, ar_place_of(a, shown) + 1}) one(i, 0);
    }
    p.text(a.quad, kRight, 94, 24, 2, soft, 900);

    // A tick, an exclamation mark, or three dots: as it should be, to put right, not known yet.
    auto state_mark = [&](ArLauncher::State s, float mx, float mid, const float* col) {
        if (s == ArLauncher::State::Ready) { p.line(mx - 11, mid, mx - 3, mid + 9, 4, col); p.line(mx - 3, mid + 9, mx + 12, mid - 9, 4, col); }
        else if (s == ArLauncher::State::Missing) { p.fill(mx - 2.5f, mid - 12, 5, 15, col); p.fill(mx - 2.5f, mid + 7, 5, 5, col); }
        else for (int d = -1; d <= 1; d++) p.fill(mx - 2 + 10 * float(d), mid - 2, 4, 4, col);
    };

    // ---- the games
    if (over < 0.6f) {
        const size_t all = p.ops.size();
        const int here = ar_place_of(a, shown);
        size_t from = p.ops.size();
        if (shown != ArLauncher::kNone) {   // (DISABLED, the first in the row, is no game)
            const float tag = p.text("AR", kLeft, 94, 24, 0, soft, 80);
            p.text(std::to_string(here) + " / " + std::to_string(n - 1), kLeft + tag + 14, 94, 24, 0, T.accent, 200);
        }
        // The game: its name, and of a mod of several the one it is; what it is; what it lacks; what OK does.
        // With none, nothing: DISABLED is said on its card in the row.
        from = p.ops.size();
        if (shown != ArLauncher::kNone) {
            const size_t cut = card.name.find(": ");
            const std::string name = card.name.substr(0, cut), which = cut == std::string::npos ? "" : card.name.substr(cut + 2);
            const float* nc = card.off ? gone.c : T.text;
            size_t part = std::string::npos;   // too long for one line: on two, parted at the space nearest its middle
            if (takes(name, 104) > 880)
                for (size_t i = 0; i < name.size(); i++)
                    if (name[i] == ' ' && (part == std::string::npos || std::abs(int(2 * i) - int(name.size())) < std::abs(int(2 * part) - int(name.size())))) part = i;
            if (part != std::string::npos) {
                p.text(name.substr(0, part), kLeft, 212, 80, 0, nc, 880);
                p.text(name.substr(part + 1), kLeft, 292, 80, 0, nc, 880);
            } else p.text(name, kLeft, 268, 104, 0, nc, 880);
            float base = 352;
            if (!which.empty()) { p.text(which, kLeft, 342, 44, 0, T.accent, 700); base = 402; }
            paragraph(card.help, kLeft, base, 640, 5, 26, 530);
            standing(card, 546, 42);
            const bool on = shown == a.chosen;
            const char* ok = on ? a.options.empty() ? "DONE" : "OPTIONS" : card.dead ? "WHAT IS WRONG" : card.off ? "" : "PLAY THIS";
            if (*ok && at.where == ArCursor::Games) {   // (under the games, OK is that setting's)
                const float k = p.text("OK", kLeft, 652, 27, 0, T.accent, 80);
                p.text(ok, kLeft + k + 16, 652, 27, 0, T.accent, 400);
            }
        }
        p.fade(from, std::clamp(1 - 2.5f * std::fabs(place - float(here)), 0.0f, 1.0f));

        // All of them in a row, the one shown larger. The row slides so that there are always some on both sides.
        from = p.ops.size();
        constexpr float kW = 210, kH = 128, kMore = 76, kTaller = 48, kGap = 16, kMid = 806;
        const float slide = std::clamp((place - 3) * (kW + kGap), 0.0f, std::max(0.0f, n * (kW + kGap) - kGap + kMore - (kRight - kLeft)));
        float tx = kLeft - slide;
        const float wide0 = (x - p.ox) / p.sx, wide1 = (x + w - p.ox) / p.sx;   // (the screen's sides)
        for (int i = 0; i < n; i++) {
            const int k = ar_card_at(a, i);
            const auto& c = a.cards[size_t(k)];
            const float e = std::max(0.0f, 1 - std::fabs(float(i) - place)), tw = kW + kMore * e, th = kH + kTaller * e, ty = kMid - th / 2, x0 = tx;
            tx += tw + kGap;
            if (x0 + tw <= wide0 + 1 || x0 >= wide1 - 1) continue;
            const float cx0 = std::max(x0, wide0), cx1 = std::min(x0 + tw, wide1), cw = cx1 - cx0;   // (what of it is on the screen)
            const bool whole = cw > tw - 1;
            const float sx0 = std::round(p.X(cx0)), sw = std::round(p.X(cx1)) - sx0;
            p.fill(cx0, ty, cw, th, box);
            if (!c.cover.empty()) picture(c.cover, std::round(p.X(x0)), std::round(p.Y(ty)), std::round(p.X(x0 + tw)) - std::round(p.X(x0)), std::round(p.Y(ty + th)) - std::round(p.Y(ty)), c.off ? 0.35f : 0.82f + 0.18f * e, true);
            else if (whole) sign(c, x0 + tw / 2, ty + th * 0.40f, 0.62f + 0.24f * e, mix(T.ground, T.text, c.off ? 0.34f : 0.8f), mix(T.ground, T.text, 0.38f));
            const float sy = std::round(p.Y(ty + th * 0.40f));
            shade(sx0, sy, sw, std::round(p.Y(ty + th)) - sy, true, 0, 0.94f);
            const bool on_now = k == a.chosen;
            if (e > 0.02f) {
                const size_t f = p.ops.size();
                p.frame(cx0, ty, cw, th, 5, at.where == ArCursor::Games ? T.accent : soft.c);
                p.fade(f, e);
            }
            if (e < 0.98f) p.frame(cx0, ty, cw, th, 1.5f, on_now ? T.accent : edge.c, 1 - e);
            if (!whole) continue;   // (its words come with the whole of it)
            const float* tc = on_now ? T.accent : c.off ? gone.c : T.text;
            const float size = 21 + 5 * e, room = tw - 32, foot_y = ty + th - 16 - 4 * e;
            const std::string tn = c.name.substr(0, c.name.find(": "));
            const size_t gap = tn.rfind(' ');
            if (gap != std::string::npos && takes(tn, size) > room) {
                p.text(tn.substr(0, gap), x0 + 16, foot_y - size * p.ts * 1.1f, size, 0, tc, room);
                p.text(tn.substr(gap + 1), x0 + 16, foot_y, size, 0, tc, room);
            } else p.text(tn, x0 + 16, foot_y, size, 0, tc, room);
            if (on_now) {
                p.fill(x0 + tw - 66, ty, 66, 32, T.accent);
                p.text("ON", x0 + tw - 33, ty + 23, 19, 1, kInk, 54);
            }
        }

        // Under them what is set most, whatever the game.
        struct Chip { std::string name, value, note, help; bool on, off, unset; };
        std::vector<Chip> chips;
        for (int i = 0; i < ar_chips(a); i++) {
            const int t = ar_chip_tile(a, i);
            if (t >= 0) { const auto& q = a.tiles[size_t(t)]; chips.push_back({q.name, q.note.empty() ? q.value : std::string(), q.note, q.help, q.on, q.off, q.unset && !q.off}); }   // (what it lacks, in place of its value)
            else chips.push_back({"ALL SETTINGS", "", "", "All that is the same for every game: the play area, the sounds, how the quad is tracked, and what else is in the picture.", false, false, false});
        }
        // At the end of them how Quad Check goes, only to be read: no box, and the cursor is never on it.
        const ArLauncher::Tile* quad = nullptr;
        if (!a.checks.empty()) for (const auto& t : a.tiles) if (t.opens) quad = &t;
        const std::string how = !quad ? "" : quad->note.empty() ? quad->value : quad->note;
        float px = 22, need = 0;
        auto quad_wide = [&] { return quad ? 36 + px * (1.8f + 0.55f) + takes("AR", px) + takes(how, px) : 0.0f; };   // (the mark is as large whatever the words)
        auto chip_wide = [&](const Chip& c) { return px * 2 + takes(c.name, px) + (c.value.empty() ? 0 : px * 0.64f + takes(c.value, px)) + (c.note.empty() ? 0 : px * 0.64f + takes(c.note, px)); };
        for (;; px -= 0.5f) {
            need = px * 0.82f * float(chips.size() - 1);
            for (const auto& c : chips) need += chip_wide(c);
            if (need + quad_wide() <= kRight - kLeft || px <= 10) break;
        }
        if (quad) {
            const auto state = !quad->note.empty() ? ArLauncher::State::Missing : quad->on ? ArLauncher::State::Ready : ArLauncher::State::Soon;
            const float* col = state == ArLauncher::State::Missing ? kAmber : state == ArLauncher::State::Ready ? T.accent : soft.c;
            const float hw = p.text(how, kRight, 951, px, 2, col, 400), qw = p.text("AR", kRight - hw - px * 0.55f, 951, px, 2, soft, 200);
            state_mark(state, kRight - hw - px * 0.55f - qw - 22, 943, col);
        }
        float cx = kLeft;
        for (int i = 0; i < int(chips.size()); i++) {
            const auto& c = chips[size_t(i)];
            const float wide = chip_wide(c);
            const bool cursor = at.where == ArCursor::Chips && at.chip == i;
            p.fill(cx, 918, wide, 50, c.unset ? kAmber : cursor ? lit.c : box.c);
            if (!c.unset) p.frame(cx, 918, wide, 50, 1.5f, edge);
            float wx = cx + px;
            wx += p.text(c.name, wx, 951, px, 0, c.unset ? kInk : c.off ? gone.c : T.text, wide) + px * 0.64f;
            if (!c.value.empty()) wx += p.text(c.value, wx, 951, px, 0, c.off ? gone.c : c.on ? T.accent : soft.c, wide) + px * 0.64f;
            p.text(c.note, wx, 951, px, 0, c.unset ? kInk : kAmber, wide);
            if (cursor) {
                corners(cx, 918, wide, 50);
                float hs = 20;
                const auto said = lines_of(c.help, kRight - kLeft, 2, &hs);
                for (size_t l = 0; l < said.size(); l++) p.text(said[l], kLeft, (said.size() > 1 ? 993 : 1005) + 26 * float(l), hs, 0, soft, kRight - kLeft);
            }
            cx += wide + px * 0.82f;
        }
        p.fade(from, 1, over * 90);
        p.fade(all, going(over));
    }

    // ---- a row of a page: its name, its value at the right, what it lacks before it. Where Left and Right change it, marks of both.
    struct Row { std::string name, value, note; bool off, here, changed, on; int less, more; bool open; };   // less, more: 0 no mark, 1 greyed, 2 it can
    auto row = [&](const Row& o, float x0, float y0, float wide, float high) {
        const float base = y0 + high / 2 + 9, size = std::min(24.0f, high * 0.47f), names = wide * 0.40f;
        p.fill(x0, y0, wide, high, o.here ? lit : box);
        if (o.changed) p.fill(x0, y0, 5, high, T.accent);   // not as the game came
        p.text(o.name, x0 + 24, base, size, 0, o.off ? gone.c : T.text, names);
        const bool marks = o.less || o.more || o.open;
        const float vx = x0 + wide - (marks ? 62 : 24);
        const float vw = p.text(o.value, vx, base, size, 2, o.off ? gone.c : o.on ? T.accent : soft.c, wide * 0.32f);
        if (!o.note.empty()) p.text(o.note, vx - vw - (vw > 0 ? 44 : 0), base - 1, size * 0.8f, 2, kAmber, wide - names - 160 - vw);   // (clear of Left's mark, as the value is)
        if (o.here && marks && !o.off) {
            const float my = y0 + high / 2;
            auto mark = [&](float mx, float dir, bool can) {
                const float* col = can ? T.text : edge.c;
                p.line(mx - dir * 6, my - 11, mx + dir * 6, my, 4, col);
                p.line(mx + dir * 6, my, mx - dir * 6, my + 11, 4, col);
            };
            if (o.open) mark(x0 + wide - 28, 1, true);
            else { mark(vx - vw - 22, -1, o.less == 2); mark(x0 + wide - 28, 1, o.more == 2); }
        }
        if (o.here) corners(x0, y0, wide, high);
    };

    // ---- the page of the game that is on
    if (page > 0.4f) {
        const size_t from = p.ops.size();
        // Whose it is: with the goggles, or somebody else's. Said here and nowhere among the games, where a game is a game.
        const std::string whose = card.third ? "THIRD-PARTY" : "OFFICIAL";
        const float* wc = card.third ? kAmber : T.accent;
        const float mark = takes(whose, 20) + 28;
        p.frame(kLeft, 66, mark, 38, 2, wc);
        p.text(whose, kLeft + mark / 2, 92, 20, 1, wc, mark - 12);
        std::string by = card.by.empty() ? "" : "by " + card.by;
        if (!card.version.empty()) by += (by.empty() ? "" : "  \xE2\x80\xA2  ") + card.version;
        p.text(by, kLeft + mark + 20, 92, 22, 0, soft, 560);
        p.text(card.name, kLeft, 184, 76, 0, T.text, 960);
        standing(card, 212, 40);
        paragraph(card.help, kLeft, 294, 960, 3, 22, 370);
        const int count = int(a.options.size());
        const float pitch = std::min(62.0f, (930.0f - 392) / float(count + 1)), high = std::min(52.0f, pitch - 7);
        const size_t rows = p.ops.size();
        for (int i = 0; i <= count; i++) {
            const float ry = 392 + float(i) * pitch;
            const bool here = at.where == ArCursor::Page && at.row == i;
            if (i == count) {   // back as the game came
                const bool any = std::any_of(a.options.begin(), a.options.end(), [](const ArLauncher::Option& o) { return o.changed; });
                p.fill(kLeft, ry, 360, high, here ? lit : box);
                p.text("BACK TO DEFAULTS", kLeft + 24, ry + high / 2 + 8, 21, 0, any ? T.text : gone.c, 312);
                if (here) corners(kLeft, ry, 360, high);
                break;
            }
            const auto& o = a.options[size_t(i)];
            row({o.name, o.value, o.note, o.off, here, o.changed, true, o.less != o.now ? 2 : 1, o.more != o.now ? 2 : 1, o.open}, kLeft, ry, 960, high);
        }
        p.fade(rows, 1, (1 - page) * 90);
        static const std::string kDefaults = "Every option of this game back as it came.";
        paragraph(at.row < count ? a.options[size_t(at.row)].help : kDefaults, kLeft, 970, kRight - kLeft, 2, 22, 1012);
        p.fade(from, coming(page));
    }

    // ---- the page of all settings: where and how, and beside it the extras
    if (settings > 0.4f) {
        const size_t from = p.ops.size();
        p.text("SETTINGS", kLeft, 184, 76, 0, T.text, 960);
        p.text("THE SAME FOR EVERY GAME", kLeft, 226, 22, 0, soft, 900);
        constexpr float kWide = 820, kSecond = 970;
        p.text("WHERE YOU FLY, AND HOW", kLeft, 306, 20, 0, soft, kWide);
        p.text("EXTRAS, WITH ANY GAME OR WITH NONE", kSecond, 306, 20, 0, soft, kWide);
        for (int i = 0; i < ArLauncher::kTiles; i++) {
            const auto& t = a.tiles[size_t(i)];
            const bool second = i >= ArLauncher::kPlaceTiles;
            row({t.name, t.value, t.note, t.off, at.where == ArCursor::Settings && at.tile == i, false, t.on, 0, 0, t.opens},
                second ? kSecond : kLeft, 326 + float(second ? i - ArLauncher::kPlaceTiles : i) * 65, kWide, 54);
        }
        paragraph(a.tiles[size_t(std::clamp(at.tile, 0, ArLauncher::kTiles - 1))].help, kLeft, 912, kRight - kLeft, 2, 24, 990);
        p.fade(from, coming(settings), (1 - settings) * 90);
    }

    // ---- Quad Check: a line for each thing, and beside them what the one the cursor is on is for and what puts it right.
    if (checks > 0.4f && !a.checks.empty()) {
        const size_t from = p.ops.size();
        const int count = int(a.checks.size()), here = std::clamp(at.check, 0, count - 1), fix = a.to_fix();
        const bool waits = std::any_of(a.checks.begin(), a.checks.end(), [](const ArLauncher::Check& c) { return c.state == ArLauncher::State::Soon; });
        p.text("QUAD CHECK", kLeft, 184, 76, 0, T.text, 960);
        p.text(fix ? std::to_string(fix) + " TO FIX" : waits ? "NOTHING TO FIX" : "READY FOR EVERY GAME", kLeft, 230, 26, 0, fix ? kAmber : T.data, 900);
        constexpr float kWide = 820, kSide = 1030, kTop = 286;
        const float pitch = std::min(66.0f, (1000 - kTop) / float(count)), high = std::min(56.0f, pitch - 8);
        for (int i = 0; i < count; i++) {
            const auto& c = a.checks[size_t(i)];
            const float ry = kTop + float(i) * pitch, mid = ry + high / 2, mx = kLeft + 36;
            const float* col = c.state == ArLauncher::State::Ready ? T.data : c.state == ArLauncher::State::Missing ? kAmber : gone.c;
            p.fill(kLeft, ry, kWide, high, i == here ? lit : box);
            p.fill(kLeft, ry, 5, high, col);
            state_mark(c.state, mx, mid, col);
            p.text(c.name, kLeft + 70, mid + 9, 24, 0, T.text, 360);
            p.text(c.value, kLeft + kWide - 24, mid + 9, 24, 2, c.state == ArLauncher::State::Soon ? soft.c : col, 340);
            if (i == here) corners(kLeft, ry, kWide, high);
        }
        const auto& on = a.checks[size_t(here)];
        p.text(on.name, kSide, kTop + 40, 44, 0, T.text, kRight - kSide);
        const float end = paragraph(on.help, kSide, kTop + 96, kRight - kSide, 7, 26, 660);
        if (!on.command.empty()) {
            const float y0 = std::max(end + 12, 600.0f);
            p.text("BETAFLIGHT CLI", kSide, y0, 20, 0, soft, kRight - kSide);
            p.fill(kSide, y0 + 20, kRight - kSide, 124, box);
            p.fill(kSide, y0 + 20, 5, 124, T.accent);
            p.text(on.command, kSide + 28, y0 + 72, 30, 0, T.text, kRight - kSide - 52);
            p.text("save", kSide + 28, y0 + 120, 30, 0, T.text, 300);
        }
        p.fade(from, coming(checks), (1 - checks) * 90);
    }

    // ---- all that one setting can be: the row of them, and over it what the one the cursor is on is.
    if (picks > 0.4f && !a.tiles[size_t(std::clamp(at.of, 0, ArLauncher::kTiles - 1))].picks.empty()) {
        const size_t from = p.ops.size();
        const auto& t = a.tiles[size_t(std::clamp(at.of, 0, ArLauncher::kTiles - 1))];
        const int count = int(t.picks.size()), here = std::clamp(at.pick, 0, count - 1);
        const auto& on = t.picks[size_t(here)];
        p.text(t.name, kLeft, 184, 76, 0, T.text, 900);
        p.text(on.name, kLeft, 330, 104, 0, T.accent, 700);
        paragraph(on.help, kLeft, 400, 700, 5, 26, 560);
        if (!t.note.empty()) p.text(t.note, kLeft, 620, 22, 0, kAmber, 700);
        // The square of floor to scale, seen from above, in the largest there is; the quad where it takes off.
        int most = 0;
        for (const auto& q : t.picks) most = std::max(most, q.value);
        if (most > 0) {
            constexpr float kSide = 560, kFloor = 720, kX = 1340;
            auto square = [&](float side, float line, const float* c, float alpha) { p.frame(kX - side / 2, kFloor - side, side, side, line, c, alpha); };
            for (const auto& q : t.picks) if (q.value > 0) square(kSide * float(q.value) / float(most), 1.5f, edge, 1);
            if (on.value > 0) {
                const float side = kSide * float(on.value) / float(most);
                p.fill(kX - side / 2, kFloor - side, side, side, T.accent, 0.16f);
                square(side, 4, T.accent, 1);
            } else if (on.value < 0) p.fill(kX - kSide / 2, kFloor - kSide, kSide, kSide, T.accent, 0.10f);
            p.line(kX - 13, kFloor + 9, kX, kFloor - 15, 5, T.text);
            p.line(kX, kFloor - 15, kX + 13, kFloor + 9, 5, T.text);
        }
        // As wide as their words, all of them on the screen.
        constexpr float kGap = 12;
        float px = 26, need = 0;
        auto wide_of = [&](const ArLauncher::Pick& q) { return std::max(84.0f, takes(q.name, px) + 32); };
        for (;; px -= 0.5f) {
            need = kGap * float(count - 1);
            for (const auto& q : t.picks) need += wide_of(q);
            if (need <= kRight - kLeft || px <= 12) break;
        }
        float cx = kLeft;
        for (int i = 0; i < count; i++) {
            const auto& q = t.picks[size_t(i)];
            const float wide = wide_of(q);
            const bool now = q.value == t.now;
            p.fill(cx, 830, wide, 76, now ? T.accent : i == here ? lit.c : box.c);
            p.text(q.name, cx + wide / 2, 830 + 38 + px * 0.36f, px, 1, now ? kInk : T.text, wide - 12);
            if (i == here) corners(cx, 830, wide, 76);
            cx += wide + kGap;
        }
        p.fade(from, coming(picks), (1 - picks) * 90);
    }

    // ---- its foot: what is on, what it lacks or why not, and what the buttons do.
    p.put(PageOp::Fill, x, foot, w, std::round(p.Y(1080)) - foot, 0, box, 1);
    p.put(PageOp::Fill, x, foot, w, std::max(1.0f, std::round(2 * unit)), 0, edge, 1);
    p.ox = x;   // (its words from edge to edge, whatever the scale)
    const float wide = 1920 / shrink, base = 1066, size = 21;
    p.fill(48, kFoot + 10, 52, 28, T.accent);
    p.text("AR", 74, kFoot + 31, 20, 1, kInk, 44);
    std::string keys;
    switch (at.where) {
    case ArCursor::Games:    keys = std::string(shown == ArLauncher::kNone && a.chosen != ArLauncher::kNone ? "OK  NO GAME      " : "") + "LEFT RIGHT  GAME      DOWN  SETTINGS      BACK  CLOSE"; break;
    case ArCursor::Chips:    keys = std::string("OK  ") + (ar_chip_tile(a, at.chip) >= 0 && a.tiles[size_t(ar_chip_tile(a, at.chip))].picks.empty() ? "CHANGE" : "OPEN") + "      UP  GAMES      BACK  CLOSE"; break;
    case ArCursor::Settings: keys = std::string("OK  ") + (a.tiles[size_t(at.tile)].picks.empty() && !a.tiles[size_t(at.tile)].opens ? "CHANGE" : "OPEN") + "      BACK  GAMES"; break;
    case ArCursor::Check:    keys = "UP DOWN  MOVE      BACK  SETTINGS"; break;
    case ArCursor::Pick:     keys = "LEFT RIGHT  MOVE      OK  USE IT      BACK  AS IT WAS"; break;
    case ArCursor::Page: {
        const bool defaults = at.row >= int(a.options.size());
        const bool opens = !defaults && a.options[size_t(at.row)].open;
        keys = std::string(defaults ? "OK  BACK TO DEFAULTS" : opens ? "OK  OPEN" : "LEFT RIGHT  CHANGE") + "      BACK  GAMES";
    }
    }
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
    float from_x = 122 + p.text(what, 122, base, size, 0, T.text, room);
    auto next = [&](const std::string& s, const float* c) {
        if (s.empty()) return;
        p.fill(from_x + gap / 2 - 1, kFoot + 14, 2, 20, edge);
        from_x += gap + p.text(s, from_x + gap, base, size, 0, c, std::max(80.0f, right - from_x - gap));
    };
    next(a.place, soft);
    next(need, ready ? T.data : kAmber);
    finish();
    return out;
}

}  // namespace kestrel_ui
