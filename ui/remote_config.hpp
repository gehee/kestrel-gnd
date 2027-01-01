#pragma once
// Settings from the fpvOS configurator (the Flasher's HUD page), through the
// unit's updater (fpvOS, fpvos-update's receiver.c: GET_CONFIG and
// SET_CONFIG). The updater never writes the settings file itself - this app
// keeps it, and would write its own copy over the top - so the two meet in a
// RAM directory:
//
//   current  this app's: every key the configurator may set, as it is now,
//            and the choices each takes. Written at start and after each change.
//   set      the updater's: "key: value" lines, the change asked for. Taken
//            (and removed) here, checked whole, then applied or refused.
//   result   this app's answer to it: "ok", or "error: <why>".
//
// Only the keys listed here can be set, each to a value it takes: anything
// else refuses the whole request, and nothing of it is applied. They are the
// canopy's spots (canopy_<side>_<spot>: a field's id), its place on the
// screen (hud_height, hud_inset) and its size (ui_scale, DISPLAY > UI Scaling:
// 100 is 1.0x): each a number of percent in the range `current` gives as
// "range.<key>: min,max,step". A configurator that finds no hud_height (or
// ui_scale) in `current` talks to a receiver from before them.
//
// Pages (Page, below): settings a part of the app describes itself, for the
// configurator to draw. `current` then names them ("pages: ar,wifi"), and nothing
// more: a reply is 4000 bytes at most (receiver.c CONFIG_MAX). A request of one
// line, "show: ar 1", puts the first part of a page in `current` instead,
// headed "page: ar 1 3" (which, and of how many), "show: ar 2" the next, all
// of them as things were at the first; "show: hud", a change, or kShowUs
// without another "show" puts the usual `current` back.
//
// Files (Files, below): what a part of the app keeps as files of its own (AR's courses), named beside
// the pages ("pages: ar,courses"). "show: courses 1" puts the list in `current` as a page,
// "show: courses/ID 1" one file; "courses: <what to do>" on a request's first line, a file's text on
// those after it, changes them. Answered at once, done whole or not at all.
#include "base/settings.hpp"
#include "ui/model.hpp"
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace kestrel_ui::remote_config {

inline constexpr const char* kDir = "/run/kestrel-config";
// The format of `current` and of a request; a configurator that reads a newer
// one than it knows should say so rather than guess.
inline constexpr int kFormat = 1;
// The longest request taken, bytes: every spot of both blades with room to spare.
inline constexpr size_t kMaxRequest = 4096;
// The most of a page in one part, under the updater's 4000 with its heading.
inline constexpr size_t kMaxPart = 3800;
inline constexpr uint64_t kShowUs = 5000000;

// Settings described by the part of the app that keeps them (AR's: hud/ar_settings.hpp).
class Page {
public:
    enum class Check { NotMine, Ok, Bad };
    virtual ~Page() = default;
    virtual std::string id() const = 0;
    // Everything the configurator needs to draw them: "key: value" lines, none longer than kMaxPart.
    virtual std::string text() = 0;
    // Whether `key` is one of them and takes `value` ("default" too); Bad: why, in error.
    virtual Check check(const std::string& key, const std::string& value, std::string& error) = 0;
    // One change of a request that was checked whole. False: it could not be kept.
    virtual bool take(const std::string& key, const std::string& value) = 0;
    // The request's last change was taken. "": all is well; else why it is not, 63 characters at most.
    virtual std::string done() { return ""; }
};

// "key: value" lines, checked: each key one the configurator may set, given
// once, with a value it takes ("default": the receiver's own). False and why
// on the first that is not.
// The pages' keys too, where there are any.
bool parse(const std::string& text, std::vector<std::pair<std::string, std::string>>& out, std::string& error,
           const std::vector<Page*>& pages = {});
// The configurator's view of `p`: the format, each key and its value, the
// HUD place's ranges, then the fields each kind of spot takes
// ("fields.figure: voltage,current,...").
std::string snapshot(const UiPreferences& p);
// A page's text in parts of whole lines, each kMaxPart at most.
std::vector<std::string> split(const std::string& text, size_t most = kMaxPart);

// What a part of the app keeps as files (AR's courses: hud/ar_courses_page.hpp).
class Files {
public:
    virtual ~Files() = default;
    virtual std::string id() const = 0;
    // The list (which: ""), or one of them. False: there is no such one.
    virtual bool text(const std::string& which, std::string* out) = 0;
    // A change: what to do, and the file's text. "": done; else why not, 63 characters at most.
    virtual std::string change(const std::string& what, const std::string& body) = 0;
};

class Watcher {
public:
    explicit Watcher(Settings& settings, std::string dir = kDir);
    // A page besides the HUD's settings; outlives this. Before the first publish().
    void add_page(Page* page) { pages_.push_back(page); }
    void add_files(Files* files) { files_.push_back(files); }   // likewise
    // A request waiting? Takes it, applies it to the settings (written to the
    // file at once) and answers it. True when the settings changed: the caller
    // reloads its preferences, then publishes them. Looks at most every 250 ms.
    bool poll(uint64_t now_us);
    // Writes `current` for the configurator to read; then answers a request
    // poll() applied, so the configurator reading back after "ok" sees it.
    void publish(const UiPreferences& p);
private:
    void answer(const std::string& text);
    bool show(const std::string& text, uint64_t now_us);   // a "show" request: answered; false: not one
    bool files(const std::string& text);                    // a change to the files: likewise
    void write_current(const std::string& text);
    Settings& settings_;
    std::vector<Page*> pages_;
    std::vector<Files*> files_;
    Files* files_of(const std::string& id) const;   // whose "id" or "id/..." it is
    std::string current_;                // as publish() last had it
    std::vector<std::string> parts_;     // the page being read
    std::string shown_;                  // which one that is
    uint64_t shown_until_ = 0;           // a part of it is in `current` until then; 0: none is
    std::string dir_;
    uint64_t last_us_ = 0, busy_until_us_ = 0;
    bool looked_ = false, answer_pending_ = false;
    std::string refused_;                // a page's answer to the request being taken
};

}  // namespace kestrel_ui::remote_config
