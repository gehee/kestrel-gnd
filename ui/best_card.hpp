#pragma once
// Best Settings' card, the same in both engines, opened from either blade of
// the menu (DISPLAY > Screen Mode, VIDEO > Video Mode): the blade folds into
// its own half, GND SCREEN or AIR CAMERA, the other half comes in from its
// side, and the lock on the two rates stands between them; a slim bar once the
// settings are on, so the picture can be judged. What it says is the flow's
// (screen/best_flow.hpp), how far each part has moved is CardMotion's, and
// card_layout places it. Included by ui/prompt.hpp.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace kestrel_ui {

// The menu's blade as it was left, for the card to be drawn out of.
struct CardMenu {
    struct Row { std::string name, value; bool heading = false; };
    int side = 0;               // 0 the ground's, 1 the air's
    float scale = 1;            // UI Scaling
    std::vector<Row> rows;      // the first is the one it opened from
    std::vector<std::string> tabs;
    int tab = 0;                // which of them is open
};

// How far each part has moved; as it is here, all settled.
struct CardPose {
    static constexpr float kOpened = 620;   // ms from the menu to the card
    static constexpr float kTurn = 1100, kFollow = 1700;
    float open_ms = kOpened;    // counts back down on the way back to the menu
    bool from_menu = false, returning = false;
    float goal = -1;            // the light on the goals, by index
    float gap = 0;              // the halves stood back from the lock
    float drop = 0;             // the air half lower: out of step
    float lit = 0, ring = 1;    // held in step once on: the outline's light, how far round it is
    float beat = 0;             // the lock's rim while the settings change
    float fold = 0;             // 0 the card .. 1 the bar
    float alpha = 1;
    // A value that changed: the old one goes, the new one comes in the accent. Under 0: about to.
    struct Turn { std::string was; float ms = kTurn; bool operator==(const Turn& o) const { return was == o.was && ms == o.ms; } };
    std::array<Turn, 8> turn;   // the ground's two boxes, the air's four, the two facts
    int follow = 0;             // 1 the screen follows the camera, 2 the camera the screen
    float follow_ms = kFollow;
    bool operator==(const CardPose& o) const {
        const auto all = [](const CardPose& p) {
            return std::tie(p.open_ms, p.from_menu, p.returning, p.goal, p.gap, p.drop, p.lit, p.ring, p.beat, p.fold, p.alpha, p.turn, p.follow, p.follow_ms);
        };
        return all(*this) == all(o);
    }
};

struct Fusion {
    enum class Stage { Choose, Changing, Trial, Bar };
    // What the keys are on; the boxes in the order they are drawn.
    enum class Part { None, Goals, ScreenSize, ScreenRate, CameraSize, CameraRate, Priority, Bitrate, Lock, Apply };
    bool on = false;
    Stage stage = Stage::Choose;
    struct Box {
        std::string name, value;
        bool can = false;                     // it can be changed: drawn as a box, with an arrow
        bool operator==(const Box& o) const { return name == o.name && value == o.value && can == o.can; }
    };
    struct Fact { std::string name, value; bool operator==(const Fact& o) const { return name == o.name && value == o.value; } };
    std::array<Box, 2> ground;                // Size, Rate
    std::array<Box, 4> air;                   // Size, Rate; Radio Priority, Max Bitrate
    std::vector<Fact> facts;                  // the camera's: Field of view, Up to
    std::string ground_note, air_note;
    bool none = false;                        // no camera to sync with
    bool locked = true, in_step = true;       // the two rates held together; they are in step
    bool joined = false;                      // the receiver holds the screen to the camera now
    int led = 0;                              // the last change: 1 the screen followed, 2 the camera did
    std::string latency, change;              // "~20 ms", "2 ms faster"
    bool quicker = false;
    std::vector<std::string> goals;
    int goal = -1;                            // the one lit
    Part focus = Part::None;
    bool apply = false;                       // the button in the foot
    struct List {                             // over its box, while open
        struct Item { std::string label, note; bool out = false; bool operator==(const Item& o) const { return label == o.label && note == o.note && out == o.out; } };
        Part of = Part::None;
        std::string title, count;             // "4 of 13", where not all of it shows
        std::vector<Item> items;
        int sel = 0;
        bool operator==(const List& o) const { return of == o.of && title == o.title && count == o.count && items == o.items && sel == o.sel; }
    } list;
    std::string status, bar;                  // the foot's line, on the card and on the bar
    int tone = 0;                             // the status: 0 as text, 1 good, 2 a warning, 3 quiet
    float left = 1;                           // of the time to answer, for the bar's line
    CardPose pose;
    CardMenu menu;
    bool operator==(const Fusion& o) const {   // (the menu stays as it was through one showing)
        const auto all = [](const Fusion& f) {
            return std::tie(f.on, f.stage, f.ground, f.air, f.facts, f.ground_note, f.air_note, f.none, f.locked, f.in_step, f.joined, f.led,
                            f.latency, f.change, f.quicker, f.goals, f.goal, f.focus, f.apply, f.list, f.status, f.bar, f.tone, f.left, f.pose);
        };
        return all(*this) == all(o);
    }
    // The HUD's wings make room for it; not for the bar, between them.
    bool covers_hud() const { return on && pose.fold < 0.5f && pose.alpha > 0.5f; }
};

namespace card {
inline float at(float t, float from, float to) { return std::clamp((t - from) / (to - from), 0.0f, 1.0f); }
inline float smooth(float t) { return t * t * t * (t * (t * 6 - 15) + 10); }
inline float out(float t) { return 1 - (1 - t) * (1 - t) * (1 - t); }
inline float mix(float a, float b, float t) { return a + (b - a) * t; }
}  // namespace card

// Moves the card from what the flow says to what it says next. frame() every
// frame while visible(); by the clock, not by the frame.
class CardMotion {
public:
    // The menu it opens from; none: it comes in from the sides.
    void from_menu(CardMenu m) { menu_ = std::move(m); have_menu_ = true; }
    // Closed, and the menu it came from opens again: the way back, played in
    // reverse. Until pose.returning ends the engine keeps that blade away.
    void to_menu() { back_ = last_.on && from_menu_ && last_.stage == Fusion::Stage::Choose && last_.pose.fold == 0; }

    // f: the flow's, its pose filled in here. Not on: closed, and what was
    // shown last goes. Returns what to draw; not on: nothing.
    Fusion frame(Fusion f, uint64_t real) {
        // Its own clock: on the move, a slow frame (the first draws all its
        // words) moves it on by 50 ms at most, so none of it is passed over.
        const uint64_t step = real > real_us_ ? real - real_us_ : 0;
        const uint64_t now = clock_us_ += moving_ ? std::min<uint64_t>(step, 50000) : step;
        real_us_ = real;
        moving_ = false;
        if (!f.on) {
            have_menu_ = false;
            if (!last_.on) { back_ = false; return {}; }
            if (!gone_us_) gone_us_ = now;
            const float t = since(gone_us_, now);
            Fusion g = last_;
            if (back_) {
                g.pose.returning = true;
                g.pose.open_ms = last_.pose.open_ms - t * 1.15f;
                if (g.pose.open_ms <= 0) { last_ = {}; back_ = false; return {}; }
            } else {
                if (t >= kGoneMs) { last_ = {}; return {}; }
                g.pose.alpha = 1 - t / kGoneMs;
            }
            moving_ = true;
            return g;
        }
        using S = Fusion::Stage;
        const bool first = !last_.on || gone_us_;
        const bool on_now = f.joined && f.stage != S::Choose;   // put on, and held: lit
        gone_us_ = 0;
        back_ = false;
        const float drop = f.in_step || f.none ? 0.0f : 18.0f;
        if (first) {
            opened_us_ = now;
            from_menu_ = have_menu_;
            have_menu_ = false;
            if (from_menu_) shown_menu_ = std::move(menu_); else shown_menu_ = {};
            trial_us_ = locked_us_ = follow_us_ = 0;
            goal_.set(float(f.goal)); drop_.set(drop);
            fold_.set(f.stage == S::Trial || f.stage == S::Bar ? 1.0f : 0.0f);
            lit_.set(on_now ? 1.0f : 0.0f);
            gap_.set(gap_for(f));
            turn_ = {};
        } else {
            // One side taken along by the other: it changes a moment later.
            bool follows = false;
            const auto value = [](const Fusion& x, size_t i) -> std::string {
                return i < 2 ? x.ground[i].value : i < 6 ? x.air[i - 2].value : i - 6 < x.facts.size() ? x.facts[i - 6].value : std::string();
            };
            for (size_t i = 0; i < turn_.size(); i++) {
                const std::string was = value(last_, i);
                if (was == value(f, i)) continue;
                const bool led = (f.led == 1 && i < 2) || (f.led == 2 && i >= 2);
                turn_[i] = {was, now + (led ? 230000 : 0)};
                follows = follows || (led && i < 4);
            }
            if (follows) { follow_us_ = now; follow_ = f.led; }
        }
        if (f.stage != S::Trial) trial_us_ = 0;
        else if (!trial_us_) trial_us_ = now;
        if (f.stage == S::Changing && (first || last_.stage != S::Changing)) beat_us_ = now;
        // Held under the pilot's eyes: the light runs round it. Else it is just there.
        if (!on_now) locked_us_ = 0;
        else if (!first && !last_.joined && f.stage == S::Trial) locked_us_ = now;
        // On trial it stays a card until the lock was seen, then folds.
        bool bar = f.stage == S::Bar;
        if (f.stage == S::Trial)
            bar = fold_.to == 1 || (locked_us_ ? since(locked_us_, now) >= 1400 : since(trial_us_, now) >= (f.joined ? 1000.0f : f.in_step ? 3000.0f : 1800.0f));
        goal_.go(float(f.goal), 220, now);
        gap_.go(gap_for(f), 220, now);
        drop_.go(drop, 220, now);
        lit_.go(on_now ? 1.0f : 0.0f, 150, now);
        fold_.go(bar ? 1.0f : 0.0f, 420, now);

        CardPose& p = f.pose;
        p.from_menu = from_menu_;
        p.open_ms = std::min(since(opened_us_, now), CardPose::kOpened);
        p.goal = goal_.value(now); p.gap = gap_.value(now); p.drop = drop_.value(now); p.lit = lit_.value(now); p.fold = fold_.value(now);
        p.ring = locked_us_ ? std::min(1.0f, since(locked_us_, now) / 620) : 1.0f;
        p.beat = f.stage == S::Changing ? 0.5f - 0.5f * std::cos(since(beat_us_, now) / 700 * 6.2832f) : 0.0f;
        p.alpha = 1;
        moving_ = p.open_ms < CardPose::kOpened || (f.stage == S::Trial && !bar) || p.ring < 1 || f.stage == S::Changing;
        for (size_t i = 0; i < turn_.size(); i++) {
            const float ms = !turn_[i].us ? CardPose::kTurn : now >= turn_[i].us ? since(turn_[i].us, now) : -float(turn_[i].us - now) / 1000;
            if (ms >= CardPose::kTurn) turn_[i] = {};
            else { p.turn[i] = {turn_[i].was, ms}; moving_ = true; }
        }
        if (follow_us_ && since(follow_us_, now) < CardPose::kFollow) { p.follow = follow_; p.follow_ms = since(follow_us_, now); moving_ = true; }
        f.menu = shown_menu_;
        for (const Tween* t : {&goal_, &gap_, &drop_, &lit_, &fold_}) moving_ = moving_ || !t->done(now);
        return last_ = f;
    }
    bool visible() const { return last_.on; }
    bool moving() const { return moving_; }

private:
    static constexpr float kGoneMs = 160;
    static float since(uint64_t from, uint64_t now) { return now > from ? float(now - from) / 1000.0f : 0.0f; }
    static float gap_for(const Fusion& f) {
        return f.stage == Fusion::Stage::Changing || (!f.locked && !f.none) ? 40.0f : f.joined && f.stage != Fusion::Stage::Choose ? -14.0f : 0.0f;
    }
    struct Tween {
        float from = 0, to = 0, ms = 1;
        uint64_t t0 = 0;
        void set(float v) { from = to = v; t0 = 0; }
        void go(float v, float d, uint64_t now) { if (v == to) return; from = value(now); to = v; ms = d; t0 = now; }
        bool done(uint64_t now) const { return !t0 || since(t0, now) >= ms; }
        float value(uint64_t now) const { return done(now) ? to : card::mix(from, to, card::smooth(since(t0, now) / ms)); }
    };
    struct Changed { std::string was; uint64_t us = 0; };
    CardMenu menu_, shown_menu_;
    bool have_menu_ = false, from_menu_ = false, moving_ = false, back_ = false;
    Fusion last_;
    uint64_t real_us_ = 0, clock_us_ = 0;
    uint64_t opened_us_ = 0, gone_us_ = 0, trial_us_ = 0, locked_us_ = 0, beat_us_ = 0, follow_us_ = 0;
    int follow_ = 0;
    Tween goal_, gap_, drop_, lit_, fold_;
    std::array<Changed, 8> turn_;
};

// (cx, cy) the picture's middle, u0 pixels to a 1080p pixel of it, wide its
// width in those, scale UI Scaling. For prompt_layout.
template <class Op, class Rgb, class Theme, class Key, class Measure>
std::vector<Op> card_layout(const Fusion& f, const std::vector<Key>& all_keys, float cx, float cy, float u0, float wide, float scale,
                            const Theme& T, Measure measure) {
    using namespace card;
    using Part = Fusion::Part;
    std::vector<Op> ops;
    const CardPose& p = f.pose;
    // Everything below in the card's units, its foot at 1010 of 1080: the
    // goals, the halves with a notch for the lock, the foot.
    constexpr float L = 200, R = 1720, gy = 374, gh = 92, hy = 478, hh = 428, fy = 926, fh = 84, hl = 892, hr = 1028, cut = 100, mid = hy + hh / 2;
    constexpr float bw = 252, bh = 136, sh = 92, pad = 32, by1 = hy + 66, by2 = by1 + bh + 12;   // the boxes
    // As large as an open list leaves room for above the card.
    const float s = std::min({scale, wide * 0.94f / (R - L), 1.08f}), u = u0 * s;
    const float x0 = cx - 960 * u, y0 = cy + 470 * u0 - 1010 * u;
    auto X = [&](float x) { return std::round(x0 + x * u); };
    auto Y = [&](float y) { return std::round(y0 + y * u); };
    // A place on the menu's blade, in 1080p pixels from the picture's corner.
    auto MX = [&](float x) { return 960 + (x - wide / 2) / s; };
    auto MY = [&](float y) { return 1010 + (y - 1010) / s; };
    auto mixed = [](const float* a, const float* b, float t) { Rgb c; for (int i = 0; i < 3; i++) c.v[i] = a[i] + (b[i] - a[i]) * t; return c; };
    auto fill = [&](float x, float y, float w, float h, const float* c, float a = 1) {
        a *= p.alpha;
        if (a <= 0.004f || w <= 0 || h <= 0) return;
        Op o; o.x = X(x); o.y = Y(y); o.w = std::max(1.0f, X(x + w) - o.x); o.h = std::max(1.0f, Y(y + h) - o.y);
        o.rgb = c; o.alpha = std::min(1.0f, a); ops.push_back(o);
    };
    auto tri = [&](float ax, float ay, float bx, float by, float px, float py, const float* c, float a = 1) {
        a *= p.alpha;
        if (a <= 0.004f) return;
        Op o; o.tri = true; o.p = {X(ax), Y(ay), X(bx), Y(by), X(px), Y(py)}; o.rgb = c; o.alpha = std::min(1.0f, a); ops.push_back(o);
    };
    auto say = [&](const std::string& t, float x, float y, float size, int align, const float* c, float a = 1, float room = 0) {
        a *= p.alpha;
        if (a <= 0.02f || t.empty()) return;
        Op o; o.text = true; o.s = t; o.x = x0 + x * u; o.y = y0 + y * u; o.size = size * u; o.align = align; o.rgb = c; o.alpha = std::min(1.0f, a);
        if (room > 0) if (const float w = measure(t, o.size); w > room * u) o.size *= room * u / w;
        ops.push_back(o);
    };
    auto width = [&](const std::string& t, float size) { return measure(t, size * u) / u; };
    auto frame = [&](float x, float y, float w, float h, float t, const float* c, float a) {
        fill(x, y, w, t, c, a); fill(x, y + h - t, w, t, c, a); fill(x, y + t, t, h - 2 * t, c, a); fill(x + w - t, y + t, t, h - 2 * t, c, a);
    };

    const float ms = p.open_ms, open = smooth(at(ms, 60, 570));
    const float words = 1 - at(p.fold, 0, 0.38f), body = 1 - at(p.fold, 0.1f, 0.62f);
    const float show = at(ms, 400, 610) * words;
    const bool menu = p.from_menu && ms < CardPose::kOpened;
    const float in = out(at(ms, 130, 610));   // a half coming in from its side
    const Rgb half = mixed(T.ground, T.text, 0.055f), box = mixed(T.ground, T.text, 0.17f), focus = mixed(T.ground, T.data, 0.16f), soft = mixed(T.quiet, T.text, 0.55f);
    const float ms_ = f.menu.scale / s, blade = 0.34f * wide / s;   // the blade's scale and width, in the card's units
    const float blade_x = MX(f.menu.side ? 0.66f * wide : 0), k = menu ? open : 1;
    auto carried = [&](int side) { return p.from_menu && f.menu.side == side; };

    // A value: the old one out, the new one in, in the accent for a while.
    auto value = [&](const std::string& now, const CardPose::Turn& t, float x, float y, float size, const float* c, float a, float room) {
        const bool turns = t.ms < CardPose::kTurn;
        const float go = turns && !t.was.empty() ? 1 - at(t.ms, 0, 110) : 0, come = turns ? at(t.ms, 90, 230) : 1, by = size * 0.3f;
        say(t.was, x, y - by * (1 - go), size, 0, c, go * a, room);
        say(now, x, y + by * (1 - come), size, 0, mixed(c, T.accent, turns ? 1 - at(t.ms, 600, CardPose::kTurn) : 0), come * a, room);
    };
    auto field = [&](const Fusion::Box& b, Part part, size_t i, float x, float y, float h, float a) {
        const bool lit = f.focus == part, small = h < bh;
        if (b.can || lit) fill(x, y, bw, h, lit ? focus : box, a);
        if (lit) frame(x, y, bw, h, 4, T.text, a);
        say(b.name, x + 18, y + (small ? 34 : 38), small ? 21 : 22, 0, b.can ? soft : Rgb(T.quiet), a, bw - 36);
        value(b.value, p.turn[i], x + 18, y + (small ? 72 : 102), small ? 25 : 44, b.can ? T.text : T.quiet, a, bw - (b.can ? 62 : 30));
        if (b.can) { const float ay = y + h - (small ? 34 : 50); tri(x + bw - 44, ay, x + bw - 20, ay, x + bw - 32, ay + 15, T.accent, a); }
    };
    // FOLLOWS by a half's name, and the half lit up as it changes.
    auto follows = [&](int side) { return p.follow == side + 1 ? at(p.follow_ms, 200, 350) * (1 - at(p.follow_ms, 1400, CardPose::kFollow)) : 0.0f; };
    auto flash = [&](int side) { return p.follow == side + 1 ? at(p.follow_ms, 230, 360) * (1 - at(p.follow_ms, 360, 880)) : 0.0f; };

    // ---- the halves: the one it opened from out of its blade, the other in from its side ----
    for (int side = 0; side < 2 && body > 0; side++) {
        const bool own = menu && carried(side);
        const float d = side ? 1.0f : -1.0f, away = carried(side) ? 0 : (1 - in) * 1120 * d, dy = side ? p.drop : 0;
        const float sx = side ? hr + p.gap : L, sw = side ? R - sx : hl - p.gap - L;
        const float x = own ? mix(blade_x, sx, k) : sx + away, w = own ? mix(blade, sw, k) : sw;
        const float y = own ? mix(MY(64.8f), hy + dy, k) : hy + dy, h = own ? mix(993.6f / s, hh, k) : hh, c = own ? cut * k : cut;
        const Rgb gc = mixed(own ? mixed(T.ground, half, k) : half, T.text, 0.12f * flash(side));
        // Its inner side cut to the lock's point: a rectangle and two triangles.
        const float a = 0.94f * body;
        if (side) {
            fill(x + c, y, w - c, h, gc, a);
            tri(x, y, x + c, y, x + c, y + h / 2, gc, a); tri(x + c, y + h / 2, x + c, y + h, x, y + h, gc, a);
        } else {
            fill(x, y, w - c, h, gc, a);
            tri(x + w - c, y, x + w, y, x + w - c, y + h / 2, gc, a); tri(x + w - c, y + h / 2, x + w, y + h, x + w - c, y + h, gc, a);
        }
        if (own) {
            // The blade's words go as it folds; its first row's value to its half.
            const float gone = 1 - at(ms, 0, 170), pad_ = 22 * ms_, row_h = 50 * ms_;
            fill(x, y, w, 3, T.accent, 1 - k);
            say(side ? "AIR UNIT" : "GROUND UNIT", x + pad_, y + 36 * ms_, 15 * ms_, 0, T.accent, gone);
            float tx = x + pad_;
            for (size_t i = 0; i < f.menu.tabs.size(); i++) {
                say(f.menu.tabs[i], tx, y + 74 * ms_, 21 * ms_, 0, int(i) == f.menu.tab ? T.text : T.quiet, gone);
                tx += width(f.menu.tabs[i], 21 * ms_) + 26 * ms_;
            }
            for (size_t i = 1; i < f.menu.rows.size(); i++) {
                const CardMenu::Row& r = f.menu.rows[i];
                const float from = 100 * ms_ + row_h * float(i) + 33.3f * ms_;   // its baseline, from the blade's top
                if (from + 60 * ms_ > 993.6f / s) break;                          // below what the blade showed
                if (r.heading) { say(r.name, x + pad_, y + from, 15 * ms_, 0, T.quiet, gone); continue; }
                say(r.name, x + pad_, y + from, 23 * ms_, 0, mixed(T.ground, T.text, 0.85f), gone);
                say(r.value, x + w - pad_, y + from, 20 * ms_, 2, T.text, gone * 0.85f);
            }
        }
        const float a_ = (carried(side) ? at(ms, 400, 610) : 1) * words, o = carried(side) ? 0 : away;
        const float name_y = hy + dy + 46;
        if (!side) {
            say("GND SCREEN", L + pad + o, name_y, 27, 0, T.text, a_);
            say("FOLLOWS", L + pad + 24 + width("GND SCREEN", 27) + o, name_y, 27, 0, T.accent, a_ * follows(0));
            for (size_t i = 0; i < 2; i++) field(f.ground[i], i ? Part::ScreenRate : Part::ScreenSize, i, L + pad + o + (bw + 16) * float(i), by1, bh, a_);
            say(f.ground_note, L + pad + 18 + o, by2 + 26, 23, 0, T.quiet, a_, 520);
        } else {
            const float r = R - pad + o, l = r - 2 * bw - 16;
            say("AIR CAMERA", r, name_y, 27, 2, T.text, a_);
            say("FOLLOWS", r - 24 - width("AIR CAMERA", 27), name_y, 27, 2, T.accent, a_ * follows(1));
            static constexpr Part parts[] = {Part::CameraSize, Part::CameraRate, Part::Priority, Part::Bitrate};
            for (size_t i = 0; i < 4; i++) field(f.air[i], parts[i], i + 2, l + (bw + 16) * float(i % 2), (i < 2 ? by1 : by2) + dy, i < 2 ? bh : sh, a_);
            // The facts and the note, from the right: the lock's point takes the left.
            float fx = r;
            for (size_t i = f.facts.size(); i-- > 0;) {
                const Fusion::Fact& q = f.facts[i];
                const float vw = width(q.value, 25);
                value(q.value, i < 2 ? p.turn[6 + i] : CardPose::Turn(), fx - vw, by2 + sh + 38 + dy, 25, T.text, a_, 0);
                fx -= vw + 12;
                say(q.name, fx, by2 + sh + 38 + dy, 25, 2, soft, a_);
                fx -= width(q.name, 25) + 30;
            }
            say(f.air_note, r, by2 + sh + 72 + dy, 23, 2, T.quiet, a_, 560);
        }
    }
    // ---- the lock on the two rates, between them ----
    if (const float key = out(at(ms, 340, 610)); key > 0 && body > 0) {
        const bool lit = f.focus == Part::Lock, off = !f.in_step && !f.none;
        const Rgb hue = off ? Rgb(T.warn) : f.locked && !f.none ? Rgb(T.accent) : Rgb(T.quiet);
        const Rgb rim = lit ? Rgb(T.text) : mixed(hue, T.text, p.beat), face = lit ? focus : mixed(box, T.accent, p.ring < 1 ? 0.45f * (1 - p.ring) * p.lit : 0);
        auto hex = [&](float inset, const float* c) {
            const float g = mix(0.7f, 1, key), xl = 960 - 146 * g + inset * 1.13f, xr = 1920 - xl, t = mid - 214 * g + inset, b = 2 * mid - t, cc = 96 * g;
            fill(xl + cc, t, xr - xl - 2 * cc, b - t, c, key * body);
            tri(xl, mid, xl + cc, t, xl + cc, b, c, key * body);
            tri(xr, mid, xr - cc, t, xr - cc, b, c, key * body);
        };
        hex(0, rim);
        hex(lit ? 7 : 4, face);
        const float t = hy;
        say("RATE SYNC", 960, t + 54, 22, 1, soft, show, 118);
        // The padlock: its shackle up and off one side when free.
        const float up = f.locked ? 0 : 13, sy = t + 74 - up;
        fill(945, sy, 30, 9, hue, show);
        // Its corners a pixel row at a time: LVGL draws triangles this small wrong.
        for (float y = Y(sy), end = Y(sy + 18); y < end; y++) {
            const float h = (y + 0.5f - y0) / u - sy, out = std::min(h, 14.0f), in = std::max(0.0f, (h - 9) * 5 / 9), w = out - in;
            const float at_y = (y - y0) / u;
            fill(945 - out, at_y, w, 1 / u, hue, show);
            fill(975 + in, at_y, w, 1 / u, hue, show);
        }
        fill(931, sy + 14, 9, 32 + up, hue, show);
        fill(980, sy + 14, 9, f.locked ? 32 : 16, hue, show);
        fill(922, t + 118, 76, 48, hue, show);
        if (!f.none) {
            say(f.locked ? "LOCKED" : "FREE", 960, t + 206, 29, 1, hue, show);
            say(f.in_step ? "In step" : "Out of step", 960, t + 237, 23, 1, off ? Rgb(T.warn) : Rgb(T.text), show);
            if (!f.latency.empty()) say("light to screen", 960, t + 283, 21, 1, soft, show);
            say(f.latency, 960, t + 323, 38, 1, T.text, show);
            say(f.change, 960, t + 356, 22, 1, f.quicker ? Rgb(T.accent) : soft, show, 152);
        }
        // One side takes the other along: chevrons over the lock, towards it.
        if (p.follow && p.follow_ms < 480) {
            const float q = p.follow_ms / 480, d = p.follow == 2 ? 1.0f : -1.0f, a = at(q, 0, 0.3f) * (1 - at(q, 0.7f, 1)) * words, c = 960 + d * mix(-120, 140, smooth(q));
            for (int i = 0; i < 4; i++) {
                const float cx_ = c + d * (float(i) - 1.5f) * 50, cy_ = t + 142;
                for (float v : {-1.0f, 1.0f}) {
                    tri(cx_ - d * 14, cy_ + v * 20, cx_ - d * 2, cy_ + v * 20, cx_ + d * 6, cy_, T.text, a);
                    tri(cx_ - d * 2, cy_ + v * 20, cx_ + d * 18, cy_, cx_ + d * 6, cy_, T.text, a);
                }
            }
        }
        // The outline once held: from the lock out along both halves, then down their ends.
        if (const float a = p.lit * show; a > 0) {
            const float len = out(at(p.ring, 0, 0.9f)) * (960 - L), rise = out(at(p.ring, 0.62f, 1)) * hh;
            for (float y : {hy, hy + hh - 3}) fill(960 - len, y, 2 * len, 3, T.accent, a);
            for (float x : {L, R - 3}) fill(x, hy + (hh - rise) / 2, 3, rise, T.accent, a);
        }
    }
    // ---- the goals: the menu's row grown to a bar, its frame the light on one ----
    if (body > 0 && !f.goals.empty()) {
        const float a = (p.from_menu ? 1 : in) * body;
        const float x = mix(blade_x + 11 * ms_, L, k), y = mix(MY(64.8f) + 102 * ms_, gy, k), w = mix(blade - 22 * ms_, R - L, k), h = mix(46 * ms_, gh, k);
        fill(x, y, w, h, T.ground, 0.94f * a);
        const float cw = (R - L) / float(f.goals.size()), g = menu ? at(ms, 290, 550) : 1;
        if (g < 1) { fill(x, y, w, h, focus, (1 - g) * a); frame(x, y, w, h, 3, T.accent, (1 - g) * a); }
        if (p.goal >= 0) fill(mix(x, L + cw * p.goal, k), y, std::min(w, mix(w, cw, k)), h, T.accent, g * a);
        if (menu && !f.menu.rows.empty()) {
            const CardMenu::Row& r = f.menu.rows[0];
            say(r.name, x + 11 * ms_, y + h / 2 + 8 * ms_, 23 * ms_, 0, T.text, 1 - at(ms, 40, 200));
            // Its value flies to the boxes it stands for.
            const float vw = width(r.value, 20 * ms_), tx = f.menu.side ? R - pad - 2 * bw + 2 : L + pad + 18;
            say(r.value, mix(blade_x + blade - 22 * ms_ - vw, tx, k), mix(MY(64.8f) + 133.3f * ms_, by1 + 102, k), mix(20 * ms_, 44, k), 0, mixed(T.accent, T.text, k), 1 - at(ms, 440, 600));
        }
        for (size_t i = 0; i < f.goals.size(); i++) {
            const float on = std::clamp(1 - std::fabs(p.goal - float(i)), 0.0f, 1.0f);
            say(f.goals[i], L + cw * (float(i) + 0.5f), gy + 57, 30, 1, mixed(p.goal < 0 ? T.quiet : T.text, T.ground, on), show, cw - 24);
        }
        if (f.focus == Part::Goals) frame(L, gy, R - L, gh, 4, T.text, show);
    }
    // ---- the foot: a line on it and the keys; folded, the bar between the HUD's wings ----
    const float foot = at(ms, 380, 600), z = p.fold;
    const float bx = mix(L, 530, z), fw = mix(R - L, 860, z), fy_ = mix(fy, 976, z), fh_ = mix(fh, 72, z);
    fill(bx, fy_, fw, fh_, T.ground, 0.94f * foot);
    const float base = fy_ + fh_ / 2 + 9;
    auto line = [&](const std::string& t, float left, const float* c, float size, float a, bool button) {
        float right = bx + fw - 28;
        if (button) {
            const float w = width("APPLY", 26) + 56, x = right + 8 - w;
            fill(x, fy_ + 12, w, fh_ - 24, T.accent, a);
            if (f.focus == Part::Apply) frame(x - 6, fy_ + 6, w + 12, fh_ - 12, 4, T.text, a);
            say("APPLY", x + w / 2, base, 26, 1, T.ground, a);
            right = x - 26;
        }
        // The keys at the right, all of them smaller where they would leave the line no room.
        float need = 0;
        for (const Key& key : all_keys) need += width(key.key, size) + (key.does.empty() ? 0 : 10 + width(key.does, size)) + 30;
        const float ks = need > fw * 0.55f ? size * fw * 0.55f / need : size;
        for (size_t i = all_keys.size(); i-- > 0;) {
            if (!all_keys[i].does.empty()) { say(all_keys[i].does, right, base, ks, 2, T.text, a); right -= width(all_keys[i].does, ks) + 10; }
            say(all_keys[i].key, right, base, ks, 2, T.accent, a); right -= width(all_keys[i].key, ks) + 30;
        }
        say(t, left, base, size, 0, c, a, right - left);
    };
    if (z < 0.5f) line(f.status, L + 32, f.tone == 1 ? T.accent : f.tone == 2 ? T.warn : f.tone == 3 ? T.quiet : T.text, 25, foot * words, f.apply);
    else {
        const float a = foot * at(z, 0.62f, 1);
        const std::string name = f.goal >= 0 && f.goal < int(f.goals.size()) ? f.goals[size_t(f.goal)] : std::string();
        say(name, bx + 28, base, 24, 0, T.accent, a);
        line(f.bar, bx + 28 + (name.empty() ? 0 : width(name, 24) + 22), T.text, 22, a, false);
        fill(bx, fy_, fw * f.left, 3, T.accent, a);
    }
    // ---- a box's list, over it ----
    if (f.list.of != Part::None && show > 0) {
        const int i = int(f.list.of) - int(Part::ScreenSize);
        const float n = float(f.list.items.size()), lw = 624, row = 58, lh = 58 + row * n + 14;
        const float bx_ = i < 2 ? L + pad + (bw + 16) * float(i) : R - pad - 2 * bw - 16 + (bw + 16) * float(i % 2);
        const float x = std::min(bx_, R - lw), y = (i < 4 ? by1 : by2) + (i < 2 ? 0 : p.drop) - lh;
        fill(x, y, lw, lh, T.ground, show);
        frame(x, y, lw, lh, 4, T.text, show);
        say(f.list.title, x + 28, y + 40, 22, 0, T.quiet, show, 420);
        say(f.list.count, x + lw - 28, y + 40, 22, 2, T.quiet, show);
        for (size_t j = 0; j < f.list.items.size(); j++) {
            const Fusion::List::Item& it = f.list.items[j];
            const float ry = y + 58 + row * float(j), at_ = ry + 40;
            const bool sel = int(j) == f.list.sel;
            if (sel) fill(x + 4, ry, lw - 8, row, it.out ? T.warn : T.accent, show);
            say(it.label, x + 28, at_, 31, 0, sel ? T.ground : T.text, show);
            say(it.note, x + lw - 28, at_ - 2, 24, 2, sel ? T.ground : it.out ? T.warn : T.quiet, show, lw - 76 - width(it.label, 31));
        }
    }
    return ops;
}
}  // namespace kestrel_ui
