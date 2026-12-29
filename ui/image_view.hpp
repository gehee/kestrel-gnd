#pragma once
// VIDEO > Image: the camera's picture settings changed over the live picture,
// the menu and the HUD out of the way and one bar at the foot of the screen.
// Up and Down pick the setting, Left and Right its value, on the camera at
// once; Enter shows the picture as it was and back; Back keeps what is on.
// ImageView is what it does (the Controller's keys and ticks), ImageBar what
// it shows, image_layout where. The same on every receiver, drawn by both
// engines through ui/prompt.hpp, which includes this.
#include "ui/backend_state.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace kestrel_ui {

struct ImageBar {
    bool on = false;
    std::vector<std::pair<std::string, std::string>> items;   // each setting's name and the value it is on
    int at = 0;                         // the one picked
    std::vector<std::string> options;   // every value it takes
    int option = -1, was = -1;          // the one it is on, the one it was on (-1: neither is listed)
    std::string help, warn;             // warn in its place, amber
    bool before = false;                // showing the picture as it was
    bool can_compare = false;           // something changed
    bool operator==(const ImageBar& o) const {
        return on == o.on && items == o.items && at == o.at && options == o.options && option == o.option && was == o.was &&
               help == o.help && warn == o.warn && before == o.before && can_compare == o.can_compare;
    }
    bool operator!=(const ImageBar& o) const { return !(*this == o); }
};

class ImageView {
public:
    using Controls = std::map<std::string, ReceiverControl>;
    // Puts a value on the camera; throws what went wrong.
    using Apply = std::function<void(const std::string& id, int value)>;

    struct Setting { const char* id; const char* name; const char* help; };
    static const std::vector<Setting>& settings() {
        static const std::vector<Setting> all = {
            {"EV", "Brightness", "The whole picture lighter or darker."},
            {"White Balance", "White Bal.", "Lower is bluer, higher is warmer. Lock holds the colours as they are now."},
            {"Saturation", "Saturation", "How strong the colours are."},
            {"Contrast", "Contrast", "Dark and light further apart."},
            {"Sharpness", "Sharpness", "Crisper edges, and more grain."},
            {"3D DNR", "Noise", "Noise reduction: less grain in low light, less fine detail."},
            {"Max Exposure", "Exposure", "The longest exposure. Shorter: less motion blur, more grain in the dark."},
            {"Anti-Flicker", "Flicker", "Your mains frequency: stops lamps flickering. 50 Hz: Europe, most of Asia; 60 Hz: the Americas."},
            {"Scene", "Scene", "The camera's own tuning for the light."}};
        return all;
    }
    static bool offered(const Controls& controls, const std::string& id) {
        const auto c = controls.find(id);
        return c != controls.end() && c->second.known && c->second.enabled && c->second.choices.size() > 1;
    }
    static bool available(const Controls& controls) {
        return std::any_of(settings().begin(), settings().end(), [&](const Setting& s) { return offered(controls, s.id); });
    }

    bool showing() const { return open_; }
    bool before() const { return before_; }
    bool owes() const { return !owed_.empty(); }
    bool weak = false;   // the link is, as the receiver sees it: what shows is not all the camera's

    // unit: what tells this air unit from another ("" where it has not said).
    bool open(const Controls& controls, const std::string& unit, uint64_t now) {
        std::vector<Item> items;
        for (const Setting& s : settings()) {
            if (!offered(controls, s.id)) continue;
            const ReceiverControl& c = controls.at(s.id);
            Item i;
            i.setting = &s; i.choices = c.choices; i.was = i.now = i.sent = c.value;
            for (auto& x : i.choices) {
                if (const size_t n = x.label.size(); n > 3 && x.label.compare(n - 3, 3, " EV") == 0) x.label.resize(n - 3);   // the name says what it is
                if (x.label == "OFF") x.label = "Off";   // as the others write it
            }
            items.push_back(std::move(i));
        }
        if (items.empty()) return false;
        items_ = std::move(items);
        // On the setting it was left on.
        at_ = 0;
        for (size_t i = 0; i < items_.size(); ++i) if (last_ == items_[i].setting->id) at_ = int(i);
        open_ = true; before_ = false; unit_ = unit; error_.clear(); seen_us_ = now; stepped_us_ = 0; due_us_ = 0;
        owed_.clear();
        return true;
    }
    void pick(int step) {
        before_ = false;
        const int n = int(items_.size());
        at_ = (at_ + step + n) % n;
        last_ = items_[size_t(at_)].setting->id;
        error_.clear();
    }
    // One step along the values, held at the ends. A single press goes on at
    // once; a held key's or quick presses' once they rest: the air unit saves
    // each one it is sent.
    void step(int by, uint64_t now) {
        before_ = false; error_.clear();
        Item& i = items_[size_t(at_)];
        const int n = int(i.choices.size()), k = i.index(i.now);
        i.now = i.choices[size_t(k < 0 ? 0 : std::clamp(k + by, 0, n - 1))].value;
        const bool alone = !stepped_us_ || now < stepped_us_ || now - stepped_us_ >= kAloneUs;
        stepped_us_ = now;
        due_us_ = alone ? now : now + kRestUs;
    }
    void compare(uint64_t now) {
        if (!before_ && !changed()) return;
        before_ = !before_; due_us_ = now;
    }
    // Every loop, open or not. False: it closed by itself (the link gone).
    bool tick(const Controls& controls, const std::string& unit, bool linked, const Apply& apply, uint64_t now) {
        if (!open_) { pay(controls, unit, linked, apply, now); return true; }
        if (linked) seen_us_ = now;
        else if (now > seen_us_ && now - seen_us_ >= kLinkUs) { close(controls, false, apply, now); return false; }
        if (!linked) return true;
        if (now >= due_us_) send(controls, apply, now);
        // What the air unit says it runs, once it had the time to take ours:
        // a value it refused, or one changed elsewhere (the Companion).
        for (Item& i : items_) {
            if (!offered(controls, i.setting->id) || want(i) != i.sent) continue;
            const int said = controls.at(i.setting->id).value;
            if (said == i.sent || (i.sent_us && now - i.sent_us < kSettleUs)) continue;
            if (before_) i.was = said;
            else { if (!i.sent_us) i.was = said; i.now = said; }
            i.sent = said;
        }
        return true;
    }
    // Closed on what was picked, whichever of the two was showing.
    void close(const Controls& controls, bool linked, const Apply& apply, uint64_t now) {
        if (!open_) return;
        before_ = false;
        if (linked) send(controls, apply, now);
        for (const Item& i : items_)
            if (i.now != i.sent) owed_.push_back({i.setting->id, i.sent, i.now});
        owed_us_ = now;
        open_ = false;
    }
    ImageBar bar(bool linked) const {
        ImageBar b;
        if (!open_) return b;
        b.on = true; b.at = at_; b.before = before_; b.can_compare = before_ || changed();
        for (const Item& i : items_) {
            const int k = i.index(shown(i));
            b.items.push_back({i.setting->name, k < 0 ? "--" : i.choices[size_t(k)].label});
        }
        const Item& i = items_[size_t(at_)];
        for (const auto& c : i.choices) b.options.push_back(c.label);
        b.option = i.index(shown(i)); b.was = i.index(i.was); b.help = i.setting->help;
        b.warn = !linked ? "No link to the air unit." : !error_.empty() ? error_ :
                 weak ? "Weak link: the picture is softer than the camera's." : "";
        return b;
    }

private:
    static constexpr uint64_t kAloneUs = 400000, kRestUs = 200000, kLinkUs = 2000000, kSettleUs = 6000000, kOwedUs = 60000000;
    struct Item {
        const Setting* setting = nullptr;
        std::vector<ReceiverChoice> choices;
        int was = 0, now = 0, sent = 0;   // as it opened, as picked, as last put on the camera
        uint64_t sent_us = 0;             // when; 0: not by us
        int index(int value) const {
            for (size_t k = 0; k < choices.size(); ++k) if (choices[k].value == value) return int(k);
            return -1;
        }
        // Lock takes the colours of the moment it is sent, so putting it back
        // would lock others: left out of the comparison.
        bool compares() const {
            return std::string(setting->id) != "White Balance" || (was >= 0 && now >= 0);
        }
    };
    struct Owed { std::string id; int from, to; };
    int shown(const Item& i) const { return before_ && i.compares() ? i.was : i.now; }
    int want(const Item& i) const { return shown(i); }
    bool changed() const {
        return std::any_of(items_.begin(), items_.end(), [](const Item& i) { return i.was != i.now && i.compares(); });
    }
    void send(const Controls& controls, const Apply& apply, uint64_t now) {
        for (Item& i : items_) {
            if (want(i) == i.sent || !offered(controls, i.setting->id)) continue;
            const int was_sent = i.sent;
            i.sent = want(i); i.sent_us = now;
            try { apply(i.setting->id, i.sent); }
            catch (const std::exception& e) {
                error_ = std::string("Not applied: ") + std::string(e.what()).substr(0, 60);
                before_ = false; i.now = i.sent = was_sent;
            }
        }
    }
    // What was picked and could not be sent as it closed (the link gone while
    // the old picture was showing): sent once that air unit is back.
    void pay(const Controls& controls, const std::string& unit, bool linked, const Apply& apply, uint64_t now) {
        if (owed_.empty()) return;
        if (unit_.empty() || (now > owed_us_ && now - owed_us_ >= kOwedUs)) { owed_.clear(); return; }
        if (!linked || unit.empty()) return;
        if (unit != unit_) { owed_.clear(); return; }
        for (const Owed& o : owed_) if (!offered(controls, o.id)) return;   // not said yet
        for (const Owed& o : owed_)
            if (controls.at(o.id).value == o.from) try { apply(o.id, o.to); } catch (const std::exception&) {}
        owed_.clear();
    }

    bool open_ = false, before_ = false;
    std::vector<Item> items_;
    int at_ = 0;
    std::string last_, unit_, error_;
    uint64_t seen_us_ = 0, stepped_us_ = 0, due_us_ = 0, owed_us_ = 0;
    std::vector<Owed> owed_;
};

// (cx, cy) the picture's middle, u pixels to a 1080p pixel of it, wide its
// width in those, scale UI Scaling. For prompt_layout.
template <class Op, class Rgb, class Theme, class Measure>
std::vector<Op> image_layout(const ImageBar& b, float cx, float cy, float u, float wide, float scale, const Theme& T, Measure measure) {
    std::vector<Op> ops;
    const float s = std::clamp(scale, 0.8f, 1.15f);
    const float x0 = cx - wide * u / 2, y0 = cy - 540 * u;
    auto fill = [&](float x, float y, float w, float h, const float* c, float a) {
        Op o;
        o.x = std::round(x0 + x * u); o.y = std::round(y0 + y * u);
        o.w = std::max(1.0f, std::round(x0 + (x + w) * u) - o.x); o.h = std::max(1.0f, std::round(y0 + (y + h) * u) - o.y);
        o.rgb = c; o.alpha = a; ops.push_back(o);
    };
    auto say = [&](const std::string& t, float x, float y, float size, int align, const float* c, float room) {
        if (t.empty()) return;
        Op o; o.text = true; o.s = t; o.x = x0 + x * u; o.y = y0 + y * u; o.size = size * u; o.align = align; o.rgb = c;
        if (const float w = measure(t, o.size); room > 0 && w > room * u) o.size *= room * u / w;
        ops.push_back(o);
    };
    auto width = [&](const std::string& t, float size) { return measure(t, size * u) / u; };
    auto mixed = [&](const float* l, const float* r, float t) {
        float c[3];
        for (int i = 0; i < 3; ++i) c[i] = l[i] + (r[i] - l[i]) * t;
        return Rgb(c);
    };
    const Rgb cell = mixed(T.ground, T.text, 0.14f);

    const float L = wide * 0.06f, W = wide * 0.88f, pad = 32, foot = 1026;
    const float tabs_h = 100 * s, opt_h = 60 * s, gap = 20 * s, foot_h = 58 * s;
    const float top = foot - (tabs_h + gap + opt_h + foot_h);
    fill(L, top, W, foot - top, T.ground, 0.94f);

    // The settings, each with the value it is on.
    const int n = int(b.items.size());
    for (int i = 0; i < n; ++i) {
        const float w = W / float(n), x = L + w * float(i);
        const bool on = i == b.at;
        if (on) fill(x, top, w, tabs_h, T.accent, 1);
        say(b.items[size_t(i)].first, x + w / 2, top + 41 * s, 25 * s, 1, on ? T.ground : T.quiet, w - 18);
        say(b.items[size_t(i)].second, x + w / 2, top + 79 * s, 31 * s, 1, on ? T.ground : T.text, w - 18);
    }
    fill(L, top + tabs_h, W, 2, T.quiet, 0.35f);

    // Every value of the one picked; of a long list, those around it.
    constexpr int kShown = 11;
    const int all = int(b.options.size()), shown = std::min(all, kShown);
    const int first = std::clamp(std::max(b.option, 0) - kShown / 2, 0, all - shown);
    const float oy = top + tabs_h + gap, side = 34, ox = L + pad + side, ow = W - 2 * (pad + side), g = 8;
    const float cw = shown ? (ow - g * float(shown - 1)) / float(shown) : 0;
    for (int k = 0; k < shown; ++k) {
        const int i = first + k;
        const float x = ox + (cw + g) * float(k);
        const bool on = i == b.option;
        fill(x, oy, cw, opt_h, on ? Rgb(T.accent) : cell, 1);
        if (i == b.was && !on) fill(x, oy + opt_h - 5, cw, 5, T.text, 0.8f);
        say(b.options[size_t(i)], x + cw / 2, oy + opt_h / 2 + 11 * s, 30 * s, 1, on ? T.ground : T.text, cw - 12);
    }
    auto arrow = [&](float x, float d) {
        const float y = oy + opt_h / 2, h = 13 * s;
        Op o; o.tri = true; o.rgb = T.accent;
        o.p = {std::round(x0 + (x - d * 7) * u), std::round(y0 + (y - h) * u), std::round(x0 + (x - d * 7) * u), std::round(y0 + (y + h) * u),
               std::round(x0 + (x + d * 9) * u), std::round(y0 + y * u)};
        ops.push_back(o);
    };
    if (first > 0) arrow(L + pad + 8, -1);
    if (first + shown < all) arrow(L + W - pad - 8, 1);

    // What it does, and the keys.
    const float base = foot - 20 * s, size = 25 * s;
    float x = L + W - pad;
    auto key = [&](const char* name, const char* does) {
        say(does, x, base, size, 2, T.text, 0); x -= width(does, size) + 10;
        say(name, x, base, size, 2, T.accent, 0); x -= width(name, size) + 34;
    };
    key("BACK", "Keep");
    if (b.can_compare) key("ENTER", b.before ? "After" : "Before");
    say(b.warn.empty() ? b.help : b.warn, L + pad, base, size, 0, b.warn.empty() ? T.quiet : T.warn, x - L - pad);
    if (b.before) {
        const float bw = width("BEFORE", 34 * s) + 48;
        fill(L, 60, bw, 66 * s, T.ground, 0.94f);
        say("BEFORE", L + bw / 2, 60 + 45 * s, 34 * s, 1, T.accent, 0);
    }
    return ops;
}

}  // namespace kestrel_ui
