#pragma once
// Best Settings as it runs, the same on every receiver: DISPLAY > Screen Mode
// and VIDEO > Video Mode both open its card (ui/best_card.hpp), where the
// screen's and the camera's settings are picked together - by a goal, or one by
// one from lists - then applied as one change, "Keep these settings?" with a
// time limit, and measured. Only the two rates are held together (the lock);
// the sizes are free. What is not a goal's pick is CUSTOM, kept as the pilot's
// own for the air unit. Another air unit gets its own choice back when it links.
// With no air unit the screen's half works alone. The receiver gives it what
// there is (best::Facts), what runs now (Live) and how to change things (Port).
//
// The camera and the radio link change first, on the screen mode that works;
// only once their pictures come does the screen follow. Not answered in time,
// or something did not take: everything back as it was. The camera's mode is
// kept by the air unit and the link profile by the radio's setting, so what
// they were is written down (Port::record) before anything is touched, and put
// back at the next start if the receiver went down in between; the screen mode,
// Refresh Sync and Frame Mode are saved only once kept.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <iterator>
#include <string>
#include <vector>

#include "screen/best_settings.hpp"
#include "system/air/encoder.hpp"   // Max Bitrate's steps
#include "ui/prompt.hpp"

namespace screen::best {

// What runs now, each pass.
struct Live {
    bool linked = false;
    bool pictures = false;      // coming now
    bool armed = false;
    bool holding = false;       // Refresh Sync holds the screen and the camera in step
    int camera = -1;            // the camera mode, as the air unit says it
    int link = kLeave;          // the link profile in force
    int kbps = kLeave;          // Max Bitrate in force, 0 AUTO
    float camera_fps = 0;       // the stream's rate, 0 not known
    float hz = 0;               // the screen's refresh, 0 not known
    bool link_weak = false;     // the radio is well under what it may use
    std::string busy;           // why nothing may be changed now ("" it may)
    bool free = true;           // nothing else has the screen: no menu, gallery or panel
};

struct Measured {
    float latency_ms = -1;      // the HUD's median, -1 not known
    float p99_ms = -1;          // one picture in a hundred took longer
    unsigned skipped = 0, pictures = 0;
};

// The median and the 99th percentile of v, which is reordered.
inline void set_latency(Measured& m, std::vector<float>& v) {
    if (v.empty()) return;
    const size_t mid = v.size() / 2, top = std::min(v.size() - 1, v.size() * 99 / 100);
    std::nth_element(v.begin(), v.begin() + long(mid), v.end());
    m.latency_ms = v[mid];
    std::nth_element(v.begin(), v.begin() + long(top), v.end());
    m.p99_ms = v[top];
}

struct Port {
    std::function<void(int)> camera, link, kbps;
    std::function<void(int)> frame;                    // live only: saved by keep
    std::function<void(int)> frame_kept;               // and saved at once
    std::function<void()> sync_auto;                   // live only
    std::function<bool(const std::string&)> screen;    // live only; true: the app or its session starts again in it
    std::function<bool()> restore;                     // frame, sync and screen as saved; true: starts again
    // All of it saved, Refresh Sync AUTO; the screen mode's setting only where it changed.
    std::function<void(int goal, const Pick&, bool screen_changed)> keep;
    std::function<void(const std::string&)> record;    // written down and on disk ("": gone)
    std::function<Measured(uint64_t since_us)> measure;
    std::function<void(const std::vector<Result>&)> measured;   // kept for this air unit
    std::function<void()> unit;                        // this air unit's settings are the ones on
};

// What is being tried, and the camera and link to go back to.
struct Record {
    int goal = kNoGoal, camera = -1, frame = kLeave;
    Preset to;                  // the camera mode, link and Max Bitrate; its screen mode "" not changed
    int camera_was = -1, link_was = kLeave, kbps_was = kLeave;
    std::string text() const {
        char b[96];
        std::snprintf(b, sizeof(b), "%d %d %d %d %d %d ", goal, camera, frame, camera_was, link_was, kbps_was);
        return b + to.text() + " " + (to.screen.empty() ? "-" : to.screen);
    }
    static bool parse(const std::string& s, Record& r) {
        char key[64] = "";
        int at = 0, end = 0, n[5];
        Record x;
        if (std::sscanf(s.c_str(), "%d %d %d %d %d %d %n", &x.goal, &x.camera, &x.frame, &x.camera_was, &x.link_was, &x.kbps_was,
                        &at) != 6 || !at || x.goal < kNoGoal || x.goal >= kChoices)
            return false;
        const std::string rest = s.substr(size_t(at));
        const bool alone = x.goal == kNoGoal;   // the screen's alone
        const auto to = alone ? std::optional<Preset>(Preset{}) : Preset::parse(rest);
        if (!to || std::sscanf(rest.c_str(), "%d %d %d %d %d %n%63s", n, n + 1, n + 2, n + 3, n + 4, &end, key) != 6) return false;
        x.to = *to;
        x.to.screen = std::string(key) == "-" ? "" : key;
        r = x;
        return true;
    }
};

class Flow {
public:
    enum class Phase { Off, Choose, Switching, Keep, Measuring, Done };
    static constexpr uint64_t kGuardUs = 700000;        // the Enter that opened it, held, applies nothing
    static constexpr uint64_t kSwitchUs = 15000000;     // for the camera's new pictures
    static constexpr uint64_t kSteadyUs = 1000000;      // ... coming this long
    static constexpr uint64_t kKeepUs = 15000000;
    static constexpr uint64_t kTakenUs = 4000000;       // the screen in its mode by then
    static constexpr uint64_t kSettleUs = 3000000;      // Refresh Sync takes hold
    static constexpr uint64_t kMeasureUs = 30000000;   // long enough for a steady p99
    static constexpr uint64_t kDoneUs = 60000000;
    static constexpr uint64_t kKeptUs = 2500000;        // "Kept" shows this long
    static constexpr uint64_t kUnitUs = 3000000;        // an air unit's pictures this long before its settings go on
    static constexpr uint64_t kOfferUs = 20000000;      // ... and the screen mode they need asked about
    static constexpr unsigned kEnough = 500;            // pictures, for a measurement worth keeping
    static constexpr uint64_t kRetryUs = 2000000;
    static constexpr int kTries = 10;

    Port port;
    bool menu_was_open = false;   // the app's: the menu back after it

    Phase phase() const { return phase_; }
    bool showing() const { return phase_ != Phase::Off; }
    // Changes are under way or on trial: nothing else may touch the modes.
    bool changing() const { return phase_ == Phase::Switching || phase_ == Phase::Keep; }
    bool recovering() const { return recovering_; }
    int goal() const { return goal_; }
    const Pick& chosen() const { return picks_[goal_]; }
    using Part = kestrel_ui::Fusion::Part;
    Part at() const { return at_; }
    bool locked() const { return locked_; }

    // calibrated: from Calibrate Screen's end, which it then says. side: of the
    // menu it was opened from, 0 the ground's, 1 the air's.
    void open(const Facts& f, uint64_t now, bool calibrated = false, int side = 0) {
        phase_ = Phase::Choose;
        held_.reset();
        draft_.reset();
        list_ = {};
        led_ = 0;
        offer_until_ = 0;
        facts(f);
        const int used = in_use(), saved = facts_.goal_saved;
        goal_ = used >= 0 ? used : saved >= 0 && saved < kChoices ? saved : int(kSmooth);
        // What runs, as it runs - but after a calibration a goal, to be put on.
        if (used < 0 && now_.valid && !calibrated) {
            draft_ = draft_of(now_);
            goal_ = kMine;
        }
        facts(Facts(facts_));
        locked_ = calibrated || !now_.valid || now_.in_step;
        at_ = Part::Goals;
        if (!calibrated)
            for (Part p : side ? std::array<Part, 4>{Part::CameraRate, Part::CameraSize, Part::Lock, Part::Goals}
                               : std::array<Part, 4>{Part::ScreenRate, Part::ScreenSize, Part::Lock, Part::Goals})
                if (can(p)) { at_ = p; break; }
        opened_here();
        since_ = now;
        from_calibration_ = calibrated;
        notice_.clear();
    }
    void close() { phase_ = Phase::Off; list_ = {}; }

    void facts(const Facts& f) {
        facts_ = f;
        // The measure wanders by some ms: held while the panel shows, so the
        // goals' estimates differ by what the goals do and nothing else.
        if (!showing()) held_.reset();
        else if (!held_ && f.latency_ms > 0) held_ = latency_offset(f);
        facts_.latency_held = held_;
        for (int g = 0; g < kGoals; g++) picks_[g] = pick(facts_, g);
        now_ = current(facts_);
        mine_ = preset_pick(facts_);
        picks_[kMine] = mine_;
        if (!mine_.valid && now_.valid) picks_[kMine] = now_;   // none yet: what runs now would be it
        if (alone()) {
            const ScreenMode* s = screen_of(facts_, draft_ && draft_->camera < 0 ? draft_->screen : facts_.screen_now);
            if (!s) s = screen_of(facts_, facts_.screen_now);
            picks_[kMine] = s ? screen_pick(*s) : Pick();
            if (!s || (draft_ && draft_->camera >= 0)) draft_.reset();
        } else if (draft_) {
            const CameraMode* c = camera_of(facts_, draft_->camera);
            const ScreenMode* s = screen_of(facts_, draft_->screen);
            if (c && s) picks_[kMine] = make_pick(facts_, *c, *s, draft_->link, own_frame() ? facts_.frame_now : frame_for(facts_, draft_->link),
                                                  draft_->kbps);
            else { draft_.reset(); list_ = {}; }
        }
        if (!at_pick().valid) list_ = {};
        // The pilot's own preset may be out of step on purpose.
        out_ = screen::best::out_of_step(facts_) && in_use() != kMine;
    }
    // The camera and the screen are out of step and need not be.
    bool out_of_step() const { return out_; }

    // At a start, with what an earlier run wrote down. trial: the screen mode
    // this run started in on trial ("" none): that one's question goes on;
    // anything else is put back.
    void resume(const std::string& text, const std::string& trial, const Facts& f, uint64_t now) {
        Record r;
        if (!Record::parse(text, r)) return;
        tried_ = r;
        facts(f);
        if (!r.to.screen.empty() && r.to.screen == trial) {
            goal_ = r.goal == kNoGoal ? int(kMine) : r.goal;
            target_ = {};
            if (r.frame != kLeave) port.frame(r.frame);
            port.sync_auto();
            begin_keep(now);
            return;
        }
        std::printf("best settings: not kept last time - putting the camera and the link back\n");
        begin_recovery();
    }

    // The app's own way out while it shows (a new screen, the radio replaced).
    void abandon(uint64_t now) { if (changing()) undo(now, ""); close(); }

    // Every pass; facts(), a few times a second, before it.
    void tick(const Live& l, uint64_t now) {
        live_ = l;
        // Never in the air: a camera mode change drops the picture. What is
        // left to put back waits for the disarm.
        if (recovering_ && !l.armed) recover(now);
        unit_back(l, now);
        measure(l, now);
        if (phase_ == Phase::Off) return;
        // Armed: out of the way. What is on trial stays - nothing is moved back
        // in the air - and a switch half done stops where it is.
        if (l.armed) {
            if (phase_ == Phase::Keep) {
                keep();
                std::printf("best settings: kept (armed)\n");
            } else if (phase_ == Phase::Switching) {
                port.record("");
                std::printf("best settings: stopped with the camera and link changed (armed)\n");
            }
            close();
            return;
        }
        switch (phase_) {
        case Phase::Choose:
            if (offer_until_ && now >= offer_until_) close();
            break;
        case Phase::Switching: {
            const CameraMode& c = target_.camera;
            const bool camera = l.camera == c.index && (!camera_changed_ || std::fabs(l.camera_fps - float(c.fps)) <= 0.05f * float(c.fps));
            const bool there = l.linked && l.pictures && camera && (target_.link == kLeave || l.link == target_.link) &&
                               (target_.kbps == kLeave || l.kbps == target_.kbps);
            if (!there) steady_ = 0;
            else if (!steady_) steady_ = now;
            if (there && now - steady_ >= kSteadyUs) {
                if (target_.frame != kLeave) port.frame(target_.frame);
                port.sync_auto();
                begin_keep(now);
                if (!tried_.to.screen.empty()) port.screen(tried_.to.screen);
            } else if (now - since_ >= kSwitchUs) {
                undo(now, l.linked ? "The camera did not change. Everything is back as it was."
                                   : "The air unit went away. Everything goes back as it was.");
            }
            break;
        }
        case Phase::Keep:
            if (!target_.valid) target_ = target_from_record();
            if (!since_) since_ = now;
            if (!tried_.to.screen.empty() && target_.valid && l.hz > 0 && now - since_ >= kTakenUs &&
                std::fabs(l.hz - float(target_.screen.hz)) > 0.015f * float(target_.screen.hz))
                undo(now, "The screen did not take that mode. Everything is back as it was.");
            else if (now - since_ >= kKeepUs)
                undo(now, "Not kept in time. Everything is back as it was.");
            break;
        case Phase::Measuring:
            if (brief_ && now - since_ >= kKeptUs) close();
            break;
        case Phase::Done:
            if (now - since_ >= kDoneUs) close();
            break;
        default: break;
        }
    }

    enum class Key { Enter, Back, Left, Right, Up, Down, Other };
    void key(Key k, uint64_t now) {
        switch (phase_) {
        case Phase::Choose:
            offer_until_ = 0;
            from_calibration_ = false;
            if (k != Key::Other) notice_.clear();
            if (k == Key::Enter && now - since_ < kGuardUs) break;
            choose_key(k, now);
            break;
        case Phase::Switching:
            if (k == Key::Back) undo(now, "Everything is back as it was.");
            break;
        case Phase::Keep:
            if (k == Key::Enter && since_) {   // not before the screen is up in it
                keep();
                begin_measure(now, true);
            } else if (k == Key::Back) undo(now, "Everything is back as it was.");
            break;
        case Phase::Measuring:
        case Phase::Done:
            if (k == Key::Left || k == Key::Right) {
                phase_ = Phase::Choose;
                since_ = now;
                notice_.clear();
            } else if (k == Key::Enter || k == Key::Back) close();
            break;
        default: break;
        }
    }

    // The goal whose pick is what runs, or kNoGoal: the row reads CUSTOM then.
    // The one kept, where two goals come to the same.
    int in_use() const {
        const int saved = facts_.goal_saved;
        if (saved == kMine && same(mine_, now_)) return kMine;
        if (saved >= 0 && saved < kGoals && same(picks_[saved], now_)) return saved;
        for (int g : {int(kSmooth), int(kLowLatency), int(kQuality)}) if (same(picks_[g], now_)) return g;
        return same(mine_, now_) ? int(kMine) : int(kNoGoal);
    }

    // The two rows that open it: DISPLAY > Screen Mode and VIDEO > Video Mode,
    // each its own half, the help the rest. "": not known.
    std::string row_text(int side) const {
        if (side) { const CameraMode* c = camera_of(facts_, facts_.camera_now); return c ? size(c->lines) + " " + fps(*c) : ""; }
        const ScreenMode* s = screen_of(facts_, facts_.screen_now);
        return s ? size(s->h) + " " + hz(*s) : "";
    }
    std::string row_help(int side) const {
        if (!now_.valid) return side ? "The camera's size and rate, with the screen's." : "The screen's size and rate. With an air unit linked, the camera's with it.";
        const int g = in_use();
        return std::string(goal_label(g)) + (now_.in_step ? ", in step with " : ", not in step with ") +
               (side ? "the screen at " + hz(now_.screen) : "the camera at " + fps(now_.camera)) + ". ENTER opens both.";
    }

    kestrel_ui::Prompt view(uint64_t now) const {
        using Stage = kestrel_ui::Fusion::Stage;
        enum { Plain, Good, Warn, Quiet };   // Fusion::tone
        kestrel_ui::Prompt p;
        if (phase_ == Phase::Off) return p;
        p.title = "BEST SETTINGS";
        kestrel_ui::Fusion& f = p.fusion;
        f.on = true;
        f.stage = phase_ == Phase::Choose ? Stage::Choose : phase_ == Phase::Switching ? Stage::Changing
                : phase_ == Phase::Keep ? Stage::Trial : Stage::Bar;
        const Pick& t = phase_ == Phase::Choose || !target_.valid ? at_pick() : target_;
        const bool chosen_runs = !changed(t);
        for (int g = 0; g < kChoices; g++) f.goals.push_back(goal_label(g));
        f.goal = (phase_ == Phase::Choose ? alone() : tried_.goal == kNoGoal) ? int(kNoGoal) : goal_;
        if (phase_ == Phase::Choose) f.focus = at_;
        const uint64_t gone = since_ && now > since_ ? now - since_ : 0;
        if (phase_ == Phase::Keep) {
            f.left = left(kKeepUs, gone);
            f.status = f.bar = "Keep these settings?  " + seconds(kKeepUs, gone);
            p.keys = {{"ENTER", "Keep"}, {"BACK", "Undo"}};
        }
        if (!t.valid) {
            f.ground = {{{"Size", "--", false}, {"Rate", "--", false}}};
            f.air = {{{"Size", "--", false}, {"Rate", "--", false}, {"Radio Priority", "--", false}, {"Max Bitrate", "--", false}}};
            // A start in the mode on trial, the air unit not heard again yet:
            // the screen is what is asked about.
            if (phase_ == Phase::Keep) {
                f.goal = tried_.goal;
                if (const ScreenMode* s = screen_of(facts_, tried_.to.screen)) {
                    f.ground[0].value = size(s->h);
                    f.ground[1].value = hz(*s);
                }
                return p;
            }
            f.none = true;
            f.status = f.bar = live_.linked ? "Waiting for the air unit's settings." : "This screen says no mode to change to.";
            f.tone = Quiet;
            p.keys = {{"BACK", "Close"}};
            return p;
        }
        fill(f, t, chosen_runs);
        fill_list(f);
        switch (phase_) {
        case Phase::Choose: {
            const std::string held_down = note(t);
            const auto say = [&](const std::string& s, int tone) { f.status = s; f.tone = tone; };
            if (!notice_.empty()) say(notice_, Warn);
            else if (!live_.busy.empty()) say(live_.busy, Warn);
            else if (list_.of != Part::None) say(list_about(), Plain);
            else if (alone()) say(chosen_runs ? "No air unit: the screen alone." : "Changed, not applied yet.", Plain);
            else if (from_calibration_ && t.in_step) say("Screen calibrated. LEFT / RIGHT picks what suits you.", Good);
            else if (!t.in_step && !can_step()) say(facts_.calibrated ? "No screen mode here runs in step with this camera."
                                                       : "Nothing in step here. Calibrate Screen may find a mode that is.", Warn);
            else if (!t.in_step) say("May stutter: pictures are skipped or shown twice. No tearing.", Warn);
            else if (!chosen_runs && at_ != Part::Goals) say("Changed, not applied yet.", Plain);
            else if (!held_down.empty()) say(held_down, Warn);
            else if (live_.link_weak && live_.linked) say("Weak signal: less bitrate for now.", Warn);
            else if (at_ == Part::Goals) say(goal_about(goal_), Plain);
            else if (at_ == Part::Lock) say(locked_ ? "The two rates move together." : "Each side changes alone.", Plain);
            else if (!facts_.can_sync) say("This air unit cannot be held to a screen.", Plain);
            else say("Boxes with an arrow can be changed.", Plain);
            f.apply = !chosen_runs && list_.of == Part::None;
            if (list_.of != Part::None) p.keys = {{"UP / DOWN", "Pick"}, {"ENTER", "OK"}, {"BACK", "Cancel"}};
            else {
                if (at_ == Part::Goals) p.keys.push_back({"LEFT / RIGHT", "Pick"});
                if (at_ == Part::Apply) p.keys.push_back({"ENTER", ""});
                else if (at_ == Part::Goals) p.keys.push_back({"ENTER", !chosen_runs ? "Apply" : keeps_only() ? "Keep" : "Measure"});
                else p.keys.push_back({"ENTER", at_ == Part::Lock ? (locked_ ? "Unlock" : "Lock") : "Open list"});
                if (chosen_runs) p.keys.push_back({"BACK", "Close"});
                else if (at_ != Part::Goals && at_ != Part::Apply && at_ != Part::CameraSize && at_ != Part::CameraRate) p.keys.push_back({"DOWN", ""});
            }
            break;
        }
        case Phase::Switching:
            f.status = f.bar = "Changing the camera and the link";
            p.keys = {{"BACK", "Undo"}};
            break;
        case Phase::Keep:
            f.joined = live_.holding;
            break;
        case Phase::Measuring:
            f.joined = live_.holding;
            f.status = f.bar = brief_ ? (tried_.goal == kNoGoal ? "Kept for this screen" : "Kept for this air unit") : "Measuring  " + seconds(kSettleUs + kMeasureUs, gone);
            if (!brief_) {
                f.left = left(kSettleUs + kMeasureUs, gone);
                p.keys = {{"BACK", "Close"}};
            }
            break;
        default:
            f.joined = live_.holding;
            f.status = f.bar = result_.latency_ms > 0
                ? whole_ms(light_ms(measured_pick_.camera, result_.latency_ms)) + ", p99 " + whole_ms(light_ms(measured_pick_.camera, result_.p99_ms)) + ", " + std::to_string(result_.skipped) + " skipped in 30 s"
                : "No pictures came to measure";
            p.keys = {{"ENTER", "Close"}};
            break;
        }
        return p;
    }

private:
    // Of a time, in 200 steps: the bar's line redrawn when it is seen to move.
    static float left(uint64_t all, uint64_t gone) { return float((all - std::min(gone, all)) * 200 / all) / 200.0f; }
    static std::string whole_ms(float v) { return std::to_string(int(std::lround(v))) + " ms"; }
    static std::string seconds(uint64_t all, uint64_t gone) { return std::to_string((all - std::min(gone, all) + 999999) / 1000000) + " s"; }
    static std::string size(int lines) { return std::to_string(lines) + "p"; }
    static std::string hz(const ScreenMode& s) { return std::to_string(s.hz) + " Hz"; }
    static std::string fps(const CameraMode& c) { return std::to_string(c.fps) + " fps"; }
    static const char* priority(int link) {
        return link == kLeave ? "STOCK" : link == kLinkLowLatency ? "STEADY" : link == kLinkQuality ? "BITRATE" : "BALANCED";
    }
    static std::string mbps(int kbps) { return kbps > 0 ? std::to_string(kbps / 1000) + " Mbps" : kbps == 0 ? "AUTO" : "--"; }
    static std::string whole_mbps(float v) { return std::to_string(int(std::lround(v))); }

    // The boxes and what stands by them, for t.
    void fill(kestrel_ui::Fusion& f, const Pick& t, bool runs) const {
        const bool pick = phase_ == Phase::Choose, solo = t.camera.index < 0;
        f.ground = {{{"Size", size(t.screen.h), pick && can(Part::ScreenSize)}, {"Rate", hz(t.screen), pick && can(Part::ScreenRate)}}};
        if (pick && !f.ground[0].can) f.ground_note = "This screen has one size.";
        else if (pick && !f.ground[1].can) f.ground_note = size(t.screen.h) + " has one rate.";
        f.locked = locked_;
        f.led = led_;
        f.in_step = t.in_step;
        f.joined = live_.holding;
        if (solo) {
            f.air = {{{"Size", "--", false}, {"Rate", "--", false}, {"Radio Priority", "--", false}, {"Max Bitrate", "--", false}}};
            f.air_note = "No air unit linked.";
            f.none = true;
            return;
        }
        f.air = {{{"Size", size(t.camera.lines), pick && can(Part::CameraSize)}, {"Rate", fps(t.camera), pick && can(Part::CameraRate)},
                  {"Radio Priority", priority(t.link), pick && can(Part::Priority)}, {"Max Bitrate", mbps(t.kbps), pick && can(Part::Bitrate)}}};
        if (t.camera.fov > 0) f.facts.push_back({"Field of view", std::to_string(t.camera.view()) + "%"});
        if (t.mbps > 0) f.facts.push_back({"Up to", whole_mbps(t.mbps) + " Mbps"});
        if (size_class(t.camera.lines) > size_class(t.screen.h)) f.air_note = "Shrunk to " + size(t.screen.h) + " to fit the screen.";
        else if (pick && !f.air[1].can) f.air_note = size(t.camera.lines) + (locked_ && can_step() ? " has one rate in step." : " has one rate.");
        const Result* m = runs ? nullptr : measured_of(facts_, t);
        const bool known = m || (runs && facts_.latency_ms > 0);
        const int ms = int(std::lround(m ? light_ms(t.camera, m->p50) : t.latency_ms));
        f.latency = (known ? "" : "~") + std::to_string(ms) + " ms";
        if (!runs && now_.valid) {
            const int by = ms - int(std::lround(now_.latency_ms));
            if (by) f.change = std::to_string(std::abs(by)) + (by < 0 ? " ms faster" : " ms slower");
            f.quicker = by < 0;
        }
    }
    void fill_list(kestrel_ui::Fusion& f) const {
        if (list_.of == Part::None) return;
        kestrel_ui::Fusion::List& l = f.list;
        l.of = list_.of;
        l.title = list_.of == Part::ScreenSize ? "GND SCREEN, SIZE" : list_.of == Part::ScreenRate ? "GND SCREEN, RATE"
                : list_.of == Part::CameraSize ? "AIR CAMERA, SIZE" : list_.of == Part::CameraRate ? "AIR CAMERA, RATE"
                : list_.of == Part::Priority ? "AIR CAMERA, RADIO PRIORITY" : "AIR CAMERA, MAX BITRATE";
        const int n = int(list_.items.size()), from = std::max(0, std::min(n - kListed, list_.i - 2));
        if (n > kListed) l.count = std::to_string(list_.i + 1) + " of " + std::to_string(n);
        for (int i = from; i < std::min(n, from + kListed); i++) l.items.push_back({list_.items[size_t(i)].label, list_.items[size_t(i)].note, list_.items[size_t(i)].out});
        l.sel = list_.i - from;
    }
    std::string list_about() const {
        if (list_.of == Part::Priority) return "Range is the same for all three.";
        if (list_.of == Part::Bitrate) return "A lower cap gives a steadier picture.";
        if (alone()) return "";
        if (!locked_) return "Only this side changes.";
        return list_.of == Part::ScreenRate ? "The camera follows the screen." : list_.of == Part::CameraRate ? "The screen follows the camera."
             : "Only the rates are synced.";
    }
    // ENTER on what runs already: the preset not kept yet is only kept.
    bool keeps_only() const { return goal_ == kMine && !same(mine_, picks_[kMine]); }
    std::string note(const Pick& t) const {
        const int profile = t.link == kLinkQuality ? 10 : 8;
        if (t.link != kLeave && facts_.max_mcs >= 0 && facts_.max_mcs < profile)
            return "RADIO > Max MCS is set to MCS " + std::to_string(facts_.max_mcs) + ", which holds the bitrate down.";
        if (t.link != kLeave && facts_.max_bw_mhz > 0 && facts_.max_bw_mhz < 40)
            return "RADIO > Max Bandwidth is set to " + std::to_string(facts_.max_bw_mhz) + " MHz, which holds the bitrate down.";
        return "";
    }

    void apply(uint64_t now) {
        const Pick t = at_pick();
        if (!t.valid || !live_.busy.empty() || recovering_) return;
        list_ = {};
        if (alone()) {
            if (!changed(t)) return;
            target_ = t;
            tried_ = {};
            tried_.to.screen = t.screen.key;
            port.record(tried_.text());
            std::printf("best settings: trying screen %s, no air unit\n", t.screen.key.c_str());
            begin_keep(now);
            port.screen(t.screen.key);
            return;
        }
        if (!live_.linked) return;
        target_ = t;
        if (same(t, now_)) {   // nothing to change: kept as the goal, and measured
            tried_ = {};
            port.sync_auto();
            const bool brief = keeps_only();
            tried_.goal = goal_;
            keep();
            begin_measure(now, brief);
            return;
        }
        tried_ = {};
        tried_.goal = goal_;
        tried_.camera = t.camera.index;
        tried_.frame = t.frame;
        tried_.to = preset_of(t);
        if (t.screen.key == facts_.screen_now) tried_.to.screen.clear();
        tried_.camera_was = live_.camera;
        tried_.link_was = live_.link;
        tried_.kbps_was = live_.kbps;
        port.record(tried_.text());
        std::printf("best settings: trying %s - camera %s, screen %s, link %d, frame mode %d, max bitrate %d\n", goal_label(goal_),
                    t.camera.label().c_str(), t.screen.key.c_str(), t.link, t.frame, t.kbps);
        camera_changed_ = live_.camera != t.camera.index;
        if (camera_changed_) port.camera(t.camera.index);
        put_link(t);
        phase_ = Phase::Switching;
        since_ = now;
        steady_ = 0;
    }

    // since_ 0: counted from the first pass that shows it, which after a
    // start in the new mode is the new run's.
    void begin_keep(uint64_t now) {
        phase_ = Phase::Keep;
        since_ = tried_.to.screen.empty() ? now : 0;
    }
    Pick target_from_record() const {
        if (tried_.goal == kNoGoal) {
            const ScreenMode* s = screen_of(facts_, tried_.to.screen);
            return s ? screen_pick(*s) : Pick();
        }
        const CameraMode* c = camera_of(facts_, tried_.camera);
        const ScreenMode* s = screen_of(facts_, tried_.to.screen.empty() ? facts_.screen_now : tried_.to.screen);
        return c && s ? make_pick(facts_, *c, *s, tried_.to.link, tried_.frame, tried_.to.kbps) : Pick();
    }
    void keep() {
        const bool screen_changed = !tried_.to.screen.empty();
        if (!target_.valid) {   // answered before the air unit was back: what was asked for
            target_.camera = {tried_.camera, tried_.to.lines, tried_.to.fps, 0, tried_.to.wide};
            target_.link = tried_.to.link;
            target_.kbps = tried_.to.kbps;
            target_.frame = tried_.frame;
            target_.screen.key = screen_changed ? tried_.to.screen : facts_.screen_now;
        }
        port.keep(tried_.goal, target_, screen_changed);
        port.record("");
        if (tried_.goal == kNoGoal) return;
        // As it is read back from here on.
        facts_.goal_saved = facts_.unit_goal = tried_.goal;
        facts_.unit_last = facts_.unit_id;
        if (tried_.goal == kMine) {
            facts_.preset = preset_of(target_);
            draft_.reset();
        }
        facts(Facts(facts_));
    }
    void put_link(const Pick& t) {
        if (t.link != kLeave && live_.link != t.link) port.link(t.link);
        if (t.kbps != kLeave && live_.kbps != t.kbps) port.kbps(t.kbps);
    }

    // --- the settings changed one by one ---
    struct Draft { int camera; std::string screen; int link, kbps; };
    struct Item { std::string label, note; bool out = false; Draft to; };
    struct List {
        Part of = Part::None;
        std::vector<Item> items;
        int i = 0;
        std::optional<Draft> was;   // and the goal, for Back
        int goal = kSmooth;
    };
    static constexpr int kListed = 6;   // lines of a list shown at once
    static Draft draft_of(const Pick& p) { return {p.camera.index, p.screen.key, p.link, p.kbps}; }

    // No air unit, or its modes not said: the screen's half works alone.
    bool alone() const { return facts_.cameras.empty(); }
    static Pick screen_pick(const ScreenMode& s) {
        Pick p;
        p.valid = p.in_step = true;
        p.screen = s;
        return p;
    }
    const Pick& at_pick() const { return picks_[alone() ? int(kMine) : goal_]; }
    bool changed(const Pick& t) const { return t.valid && (t.camera.index < 0 ? t.screen.key != facts_.screen_now : !same(t, now_)); }

    // The camera modes of the shape it has, and the screen modes, one of each
    // size and rate: the one in use, else one the screen shows as it is.
    std::vector<CameraMode> cameras() const {
        std::vector<CameraMode> v;
        const Pick& t = at_pick();
        for (const CameraMode& c : facts_.cameras) if (c.wide == t.camera.wide && c.fps > 0) v.push_back(c);
        std::sort(v.begin(), v.end(), [](const CameraMode& a, const CameraMode& b) { return a.lines != b.lines ? a.lines > b.lines : a.fps > b.fps; });
        return v;
    }
    std::vector<ScreenMode> screens() const {
        std::vector<ScreenMode> v;
        for (const ScreenMode& s : facts_.screens) {
            if (s.hz <= 0) continue;
            const auto had = std::find_if(v.begin(), v.end(), [&](const ScreenMode& x) { return x.h == s.h && x.hz == s.hz; });
            if (had == v.end()) v.push_back(s);
            else if (had->key != facts_.screen_now && (s.key == facts_.screen_now || (s.native && !had->native))) *had = s;
        }
        std::sort(v.begin(), v.end(), [](const ScreenMode& a, const ScreenMode& b) { return a.h != b.h ? a.h > b.h : a.hz > b.hz; });
        return v;
    }
    static bool fits(const CameraMode& c, const std::vector<ScreenMode>& v) {
        return std::any_of(v.begin(), v.end(), [&](const ScreenMode& s) { return pair_in_step(c, s); });
    }
    static bool fits(const ScreenMode& s, const std::vector<CameraMode>& v) {
        return std::any_of(v.begin(), v.end(), [&](const CameraMode& c) { return pair_in_step(c, s); });
    }
    // Some camera mode and some screen mode here run in step.
    bool can_step() const {
        const auto s = screens();
        const auto c = cameras();
        return std::any_of(c.begin(), c.end(), [&](const CameraMode& m) { return fits(m, s); });
    }
    // What is offered: locked, only modes the other side has a match for.
    std::vector<CameraMode> offered_cameras() const {
        auto v = cameras();
        if (locked_ && can_step()) { const auto s = screens(); v.erase(std::remove_if(v.begin(), v.end(), [&](const CameraMode& c) { return !fits(c, s); }), v.end()); }
        return v;
    }
    std::vector<ScreenMode> offered_screens() const {
        auto v = screens();
        if (!alone() && locked_ && can_step()) { const auto c = cameras(); v.erase(std::remove_if(v.begin(), v.end(), [&](const ScreenMode& s) { return !fits(s, c); }), v.end()); }
        return v;
    }
    // The other side taken along: the same size where it can be, the largest else, at its highest rate.
    ScreenMode screen_for(const CameraMode& c, const ScreenMode& is) const {
        if (!locked_ || pair_in_step(c, is)) return is;
        const ScreenMode* best = nullptr;
        const auto v = screens();
        for (const ScreenMode& s : v) if (pair_in_step(c, s) && (!best || (s.h == is.h && best->h != is.h))) best = &s;
        return best ? *best : is;
    }
    CameraMode camera_for(const ScreenMode& s, const CameraMode& is) const {
        if (!locked_ || is.index < 0 || pair_in_step(is, s)) return is;
        const CameraMode* best = nullptr;
        const auto v = cameras();
        for (const CameraMode& c : v) if (pair_in_step(c, s) && (!best || (c.lines == is.lines && best->lines != is.lines))) best = &c;
        return best ? *best : is;
    }
    // The boxes that can be changed.
    bool can(Part p) const {
        const Pick& t = at_pick();
        if (p == Part::Goals) return !alone();
        if (!t.valid) return false;
        const auto more = [](const auto& v, auto&& of) { return std::any_of(v.begin(), v.end(), of); };
        switch (p) {
        case Part::ScreenSize: return more(offered_screens(), [&](const ScreenMode& s) { return s.h != t.screen.h; });
        case Part::ScreenRate: return more(offered_screens(), [&](const ScreenMode& s) { return s.h == t.screen.h && s.hz != t.screen.hz; });
        case Part::Lock: return !alone();
        case Part::CameraSize: return more(offered_cameras(), [&](const CameraMode& c) { return c.lines != t.camera.lines; });
        case Part::CameraRate: return more(offered_cameras(), [&](const CameraMode& c) { return c.lines == t.camera.lines && c.fps != t.camera.fps; });
        case Part::Priority: return !alone() && t.link != kLeave;
        case Part::Bitrate: return !alone() && t.kbps != kLeave;
        default: return false;
        }
    }

    void open_list(Part p) {
        const Pick t = at_pick();
        List l;
        l.of = p;
        l.was = draft_;
        l.goal = goal_;
        const Draft is = draft_of(t);
        const auto add = [&](std::string label, std::string note, Draft to, bool now, bool out) {
            if (now) l.i = int(l.items.size());
            l.items.push_back({std::move(label), std::move(note), out, std::move(to)});
        };
        const auto step = [&](const CameraMode& c, const ScreenMode& s) { return std::string(pair_in_step(c, s) ? "in step" : "out of step"); };
        const auto view = [](const CameraMode& c) { return c.fov > 0 ? std::to_string(c.view()) + "% view" : std::string(); };
        const auto join = [](std::initializer_list<std::string> v) {
            std::string s;
            for (const std::string& x : v) if (!x.empty()) s += (s.empty() ? "" : ", ") + x;
            return s;
        };
        const auto near = [](int a, int b, int to) { return std::abs(a - to) < std::abs(b - to); };
        if (p == Part::CameraRate || p == Part::CameraSize) {
            std::vector<CameraMode> v;
            for (const CameraMode& c : offered_cameras()) {
                if (p == Part::CameraRate) { if (c.lines == t.camera.lines) v.push_back(c); }
                else if (v.empty() || v.back().lines != c.lines) v.push_back(c);   // of each size the rate nearest to it
                else if (near(c.fps, v.back().fps, t.camera.fps)) v.back() = c;
            }
            for (const CameraMode& c : v) {
                const ScreenMode s = screen_for(c, t.screen);
                Draft to = is;
                to.camera = c.index;
                to.screen = s.key;
                const bool out = !pair_in_step(c, s);
                if (p == Part::CameraRate) {
                    const std::string other = !locked_ ? step(c, s) : s.key == t.screen.key ? "screen stays " + hz(s)
                                            : "screen to " + (s.h == t.screen.h ? "" : size(s.h) + " ") + hz(s);
                    add(fps(c), join({view(c), other}), to, c.fps == t.camera.fps, out);
                } else {
                    const std::string other = !locked_ ? step(c, s) : size_class(c.lines) > size_class(s.h) ? "shrunk to " + size(s.h) : "";
                    add(size(c.lines), join({fps(c), view(c), other}), to, c.lines == t.camera.lines, out);
                }
            }
        } else if (p == Part::ScreenRate || p == Part::ScreenSize) {
            std::vector<ScreenMode> v;
            for (const ScreenMode& s : offered_screens()) {
                if (p == Part::ScreenRate) { if (s.h == t.screen.h) v.push_back(s); }
                else if (v.empty() || v.back().h != s.h) v.push_back(s);
                else if (near(s.hz, v.back().hz, t.screen.hz)) v.back() = s;
            }
            for (const ScreenMode& s : v) {
                const CameraMode c = camera_for(s, t.camera);
                Draft to = is;
                to.screen = s.key;
                to.camera = c.index;
                std::string other;
                if (!alone()) {
                    if (!locked_) other = step(c, s);
                    else if (c.index != t.camera.index) other = "camera to " + (c.lines == t.camera.lines ? "" : size(c.lines) + " ") + fps(c);
                    else if (p == Part::ScreenRate) other = "camera stays " + fps(c);
                }
                const bool out = !alone() && !pair_in_step(c, s);
                if (p == Part::ScreenRate) add(hz(s), other, to, s.hz == t.screen.hz, out);
                else add(size(s.h), join({hz(s), other}), to, s.h == t.screen.h, out);
            }
        } else if (p == Part::Priority) {
            static const char* const late[] = {"fewest late", "some late", "more late"};
            for (int i = kLinkLowLatency; i <= kLinkQuality; i++) {
                Draft to = is;
                to.link = i;
                const float up = video_mbps(facts_, i, 0);
                add(priority(i), join({late[i], up > 0 ? "up to " + whole_mbps(up) + " Mbps" : ""}), to, i == t.link, false);
            }
        } else if (p == Part::Bitrate) {
            const float up = video_mbps(facts_, t.link, 0);
            for (int i = 0; i < air::kArMaxBrCount; i++) {
                const int kbps = air::kArMaxBrVals[i];
                Draft to = is;
                to.kbps = kbps;
                add(mbps(kbps), !kbps ? join({"follows the link", up > 0 ? "up to " + whole_mbps(up) + " Mbps" : ""})
                                : up > 0 && float(kbps) / 1000.0f >= up ? "no effect, radio carries " + whole_mbps(up) : "", to, kbps == t.kbps, false);
            }
        }
        if (l.items.size() < 2) return;
        list_ = std::move(l);
    }
    // d put in place of what was chosen: a goal, where it comes to the same.
    void take(const Draft& d) {
        draft_ = d;
        goal_ = kMine;
        facts(Facts(facts_));
        if (alone()) return;
        for (int g : {facts_.goal_saved, int(kSmooth), int(kLowLatency), int(kQuality)})
            if (g >= 0 && g < kGoals && same(picks_[g], picks_[kMine])) { goal_ = g; return; }
    }
    void opened_here() {
        open_goal_ = goal_;
        open_draft_ = draft_;
        open_locked_ = locked_;
        open_pick_ = at_pick();
        mid_ = at_ == Part::Goals ? Part::Lock : at_;
    }
    static bool one(const Pick& a, const Pick& b) {
        return a.valid && b.valid && (a.camera.index < 0 || b.camera.index < 0 ? a.camera.index == b.camera.index && a.screen.key == b.screen.key : same(a, b));
    }

    void choose_key(Key k, uint64_t now) {
        if (list_.of != Part::None) {
            if (k == Key::Up || k == Key::Down) {
                const int to = list_.i + (k == Key::Down ? 1 : -1);
                if (to < 0 || to >= int(list_.items.size())) return;
                list_.i = to;
                led_ = list_.of == Part::ScreenSize || list_.of == Part::ScreenRate ? 2 : list_.of == Part::CameraSize || list_.of == Part::CameraRate ? 1 : 0;
                take(Draft(list_.items[size_t(to)].to));
            } else if (k == Key::Enter) list_ = {};
            else if (k == Key::Back) {
                draft_ = list_.was;
                goal_ = list_.goal;
                list_ = {};
                led_ = 0;
                facts(Facts(facts_));
            }
            return;
        }
        const auto rest = [&] {   // where the light goes when its box can no more
            if (can(mid_)) return mid_;
            for (Part p : {Part::Lock, Part::ScreenRate, Part::ScreenSize}) if (can(p)) return p;
            return Part::Goals;
        };
        const bool new_ones = changed(at_pick());
        if (at_ == Part::Apply ? !new_ones : !can(at_)) at_ = rest();
        const bool low = at_ == Part::Priority || at_ == Part::Bitrate;
        switch (k) {
        case Key::Back:
            if (!one(at_pick(), open_pick_) && at_pick().valid) {
                goal_ = open_goal_;
                draft_ = open_draft_;
                locked_ = open_locked_;
                led_ = 0;
                facts(Facts(facts_));
                at_ = rest();
            } else close();
            return;
        case Key::Up:
            if (at_ == Part::Apply) at_ = rest();
            else if (low) {
                const Part a = at_ == Part::Bitrate ? Part::CameraRate : Part::CameraSize, b = at_ == Part::Bitrate ? Part::CameraSize : Part::CameraRate;
                at_ = mid_ = can(a) ? a : can(b) ? b : Part::Lock;
            } else if (at_ != Part::Goals && can(Part::Goals)) { mid_ = at_; at_ = Part::Goals; }
            return;
        case Key::Down:
            if (at_ == Part::Goals) {
                if (mid_ == Part::Priority) mid_ = Part::CameraSize;
                if (mid_ == Part::Bitrate) mid_ = Part::CameraRate;
                at_ = rest();
                return;
            }
            if (at_ == Part::CameraSize || at_ == Part::CameraRate) {
                const Part a = at_ == Part::CameraSize ? Part::Priority : Part::Bitrate, b = at_ == Part::CameraSize ? Part::Bitrate : Part::Priority;
                if (can(a) || can(b)) { at_ = mid_ = can(a) ? a : b; return; }
            }
            if (at_ != Part::Apply && new_ones) { mid_ = at_; at_ = Part::Apply; }
            return;
        case Key::Left:
        case Key::Right: {
            const int by = k == Key::Left ? -1 : 1;
            if (at_ == Part::Goals) {
                if (draft_ && one(at_pick(), open_pick_)) draft_.reset();   // looked at, not changed: CUSTOM is the one kept
                goal_ = std::clamp(goal_ + by, 0, kChoices - 1);
                locked_ = locked_ || goal_ != kMine;
                led_ = 0;
                facts(Facts(facts_));
                return;
            }
            if (at_ == Part::Apply) return;
            const std::vector<Part> row = low ? std::vector<Part>{Part::Lock, Part::Priority, Part::Bitrate}
                                              : std::vector<Part>{Part::ScreenSize, Part::ScreenRate, Part::Lock, Part::CameraSize, Part::CameraRate};
            int i = int(std::find(row.begin(), row.end(), at_) - row.begin());
            for (i += by; i >= 0 && i < int(row.size()); i += by) if (can(row[size_t(i)])) { at_ = mid_ = row[size_t(i)]; return; }
            // A side with nothing to change above: its other row.
            if (by > 0 && !low) for (Part p : {Part::Priority, Part::Bitrate}) if (can(p) && at_ == Part::Lock) { at_ = mid_ = p; return; }
            return;
        }
        case Key::Enter:
            if (at_ == Part::Goals || at_ == Part::Apply) apply(now);
            else if (at_ == Part::Lock) lock(!locked_);
            else open_list(at_);
            return;
        default: return;
        }
    }
    // Locked again, what is out of step is brought in: the screen, else the camera.
    void lock(bool on) {
        locked_ = on;
        const Pick t = at_pick();
        if (!on || !t.valid || t.in_step) return;
        Draft d = draft_of(t);
        const ScreenMode s = screen_for(t.camera, t.screen);
        if (pair_in_step(t.camera, s)) { d.screen = s.key; led_ = 1; }
        else { d.camera = camera_for(t.screen, t.camera).index; led_ = 2; }
        if (d.screen != t.screen.key || d.camera != t.camera.index) take(d);
    }

    // --- measuring what was kept, whether the panel stays or not ---
    // brief: the panel says it is kept and goes, onto the picture and not the
    // menu; the measuring goes on, and the goal shows its figures from then on.
    void begin_measure(uint64_t now, bool brief) {
        phase_ = Phase::Measuring;
        brief_ = brief;
        if (brief) menu_was_open = false;
        since_ = measure_since_ = now;
        if (tried_.goal == kNoGoal) measure_since_ = 0;   // no air unit: nothing to measure
        measured_pick_ = {};
    }
    void measure(const Live& l, uint64_t now) {
        if (!measure_since_) return;
        if (!l.linked && !measured_pick_.valid && !l.armed) {   // a start in the new mode: the air unit is not back yet
            measure_since_ = now;
            if (phase_ == Phase::Measuring) since_ = now;
            return;
        }
        bool stop = l.armed || !l.linked || changing() || recovering_;
        if (!stop && now - measure_since_ >= kSettleUs) {
            if (!measured_pick_.valid) measured_pick_ = now_;
            stop = !now_.valid || !same(measured_pick_, now_);
        }
        if (stop) {
            measure_since_ = 0;
            if (phase_ == Phase::Measuring) {
                phase_ = Phase::Choose;
                since_ = now;
                notice_ = "Not measured: the settings or the link changed.";
            }
            return;
        }
        if (now - measure_since_ < kSettleUs + kMeasureUs) return;
        measure_since_ = 0;
        const Measured m = port.measure(now - kMeasureUs);
        std::printf("best settings: %s - median %.1f ms, p99 %.1f ms by the HUD, %u of %u pictures skipped, %s\n",
                    pick_key(measured_pick_).c_str(), m.latency_ms, m.p99_ms, m.skipped, m.skipped + m.pictures,
                    l.holding ? "in step" : "not in step");
        if (m.latency_ms > 0 && m.pictures >= kEnough) {
            add_result(facts_.measured, {pick_key(measured_pick_), m.latency_ms, std::max(m.latency_ms, m.p99_ms)});
            port.measured(facts_.measured);
        }
        if (phase_ != Phase::Measuring) return;
        result_ = m;
        if (m.latency_ms > 0) {   // the better one to go by from here
            Facts f = facts_;
            f.latency_held.reset();
            f.latency_ms = m.latency_ms;
            held_ = latency_offset(f);
            facts(f);
        }
        phase_ = Phase::Done;
        since_ = now;
    }

    // --- another air unit than the last: its own choice again ---
    // The camera, the link and Max Bitrate at once; a screen mode is asked
    // about, as it blanks the screen. Not on a link that was armed.
    void unit_back(const Live& l, uint64_t now) {
        const unsigned id = facts_.unit_id;
        if (!l.linked || !id) { unit_since_ = 0; unit_armed_ = 0; return; }
        if (id == facts_.unit_last || id == unit_armed_) return;
        if (l.armed) { unit_armed_ = id; return; }
        if (!l.pictures || !now_.valid || !l.free || !l.busy.empty() || showing() || recovering_) { unit_since_ = 0; return; }
        if (!unit_since_) unit_since_ = now;
        if (now - unit_since_ < kUnitUs) return;
        unit_since_ = 0;
        const bool before = facts_.last_chose;
        const int goal = facts_.unit_goal;
        port.unit();
        facts_.unit_last = id;
        if (goal == kNoGoal) {
            // Nothing kept for it: not the last one's link and cap, though.
            if (!before) return;
            std::printf("best settings: %08X has none kept - link BALANCED, Max Bitrate AUTO\n", id);
            Pick p;
            p.link = now_.link == kLeave ? kLeave : int(kLinkBalanced);
            p.kbps = goal_kbps(facts_);
            put_link(p);
            put_frame(frame_for(facts_, p.link));
            return;
        }
        const Pick t = goal == kMine ? mine_ : picks_[goal];
        if (!t.valid || same(t, now_)) return;
        std::printf("best settings: %s again for %08X - camera %s, link %d, max bitrate %d\n", goal_label(goal), id,
                    t.camera.label().c_str(), t.link, t.kbps);
        if (l.camera != t.camera.index) port.camera(t.camera.index);
        put_link(t);
        put_frame(t.frame);
        if (t.screen.key == facts_.screen_now) return;
        menu_was_open = false;
        open(Facts(facts_), now);
        goal_ = goal;
        draft_.reset();
        locked_ = true;
        facts(Facts(facts_));
        at_ = Part::Goals;
        opened_here();
        notice_ = "This air unit was last used with this screen mode. ENTER puts it on.";
        offer_until_ = now + kOfferUs;
    }
    // SPLIT and FULL DECODE are the pilot's own: only their row changes them,
    // or a goal applied.
    bool own_frame() const { return facts_.frame_now == kSplit || facts_.frame_now == kWholeDecode; }
    void put_frame(int frame) {
        if (frame == kLeave || own_frame() || frame == facts_.frame_now || !port.frame_kept) return;
        port.frame_kept(frame);
    }
    void undo(uint64_t now, const std::string& why) {
        std::printf("best settings: undone%s%s\n", why.empty() ? "" : " - ", why.c_str());
        phase_ = Phase::Choose;
        since_ = now;
        notice_ = why;
        begin_recovery();
        port.restore();
    }
    void begin_recovery() {
        recovering_ = true;
        tries_ = 0;
        retry_ = 0;
    }
    // The camera and the link asked back until both say so: a start in
    // between, or a link that was away, loses a request.
    void recover(uint64_t now) {
        const bool link = tried_.link_was == kLeave || live_.link == tried_.link_was;
        const bool kbps = tried_.kbps_was == kLeave || live_.kbps == kLeave || live_.kbps == tried_.kbps_was;
        const bool camera = tried_.camera_was < 0 || (live_.linked && live_.camera == tried_.camera_was);
        if ((link && kbps && camera) || tries_ >= kTries) {
            if (!(link && kbps && camera)) std::printf("best settings: the camera or the link did not go back - left as it is\n");
            recovering_ = false;
            port.record("");
            return;
        }
        if (retry_ && now - retry_ < kRetryUs) return;
        if (!link) port.link(tried_.link_was);
        if (!kbps) port.kbps(tried_.kbps_was);
        if (!camera && live_.linked && live_.camera >= 0) port.camera(tried_.camera_was);
        if (live_.linked && live_.camera >= 0) tries_++;
        retry_ = now;
    }

    Phase phase_ = Phase::Off;
    Facts facts_;
    Live live_;
    Pick picks_[kChoices], now_, target_;
    Pick mine_;                   // the preset kept (picks_[kMine]: with what is being changed in it)
    std::optional<Draft> draft_;
    List list_;
    Part at_ = Part::Goals, mid_ = Part::Lock;   // the light, and the box it was on last
    bool locked_ = true;          // the two rates move together
    int led_ = 0;                 // the last change: 1 the screen followed the camera, 2 the other way
    int open_goal_ = kSmooth;     // as the card opened, for Back
    std::optional<Draft> open_draft_;
    bool open_locked_ = true;
    Pick open_pick_;
    uint64_t measure_since_ = 0;
    Pick measured_pick_;
    uint64_t unit_since_ = 0, offer_until_ = 0;
    unsigned unit_armed_ = 0;     // armed before its settings went on: left alone on this link
    int goal_ = kSmooth;
    uint64_t since_ = 0, steady_ = 0, retry_ = 0;
    int tries_ = 0;
    bool out_ = false, recovering_ = false, camera_changed_ = false, brief_ = false, from_calibration_ = false;
    Record tried_;
    Measured result_;
    std::optional<float> held_;   // Facts::latency_held
    std::string notice_;
};

// The HUD's out-of-step sign and the row's warning: up once the camera and the
// screen have been out of step for a while and need not be (out_of_step), down
// at once when they are not. Never while armed.
class StepSign {
public:
    static constexpr uint64_t kAfterUs = 5000000;
    // out: Flow::out_of_step.
    bool update(bool out, const Live& l, bool quiet, uint64_t now) {
        out = out && !quiet && !l.armed && l.linked && l.pictures;
        if (!out) since_ = 0;
        else if (!since_) since_ = now;
        on_ = out && now - since_ >= kAfterUs;
        return on_;
    }
    bool on() const { return on_; }
private:
    uint64_t since_ = 0;
    bool on_ = false;
};

inline constexpr const char* kOutOfStepWarning =
    "Out of step: the camera and the screen run at different rates, so some pictures are skipped. ENTER shows the settings that match.";

}  // namespace screen::best
