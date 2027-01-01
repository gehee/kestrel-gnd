#include "ui/remote_config.hpp"
#include "ui/settings.hpp"
#include <cerrno>
#include <cstring>
#include <cstdio>
#include <fstream>
#include <set>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>

namespace kestrel_ui::remote_config {
namespace {
std::string trim(const std::string& s) {
    const auto a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
// The configurator's keys: each spot of both blades, and the kind it takes.
bool spot_of(const std::string& key, canopy::Slot& slot) {
    for (int side = 0; side < 2; ++side)
        for (int i = 0; i < canopy::kSlots; ++i)
            if (key == canopy::setting_key(side, canopy::Slot(i))) { slot = canopy::Slot(i); return true; }
    return false;
}
// The canopy's place on the screen (ui/hud_place.hpp) and its size (DISPLAY >
// UI Scaling, in percent here: 100 is 1.0x): a number in its range, on its steps.
struct Place { const char* key; int min, max, step; };
constexpr Place kPlaces[] = {{"hud_height", hud_place::kHeightMin, hud_place::kHeightMax, hud_place::kStep},
                             {"hud_inset", hud_place::kInsetMin, hud_place::kInsetMax, hud_place::kStep},
                             {"ui_scale", 50, 200, 10}};
const Place* place_of(const std::string& key) {
    for (const Place& p : kPlaces) if (key == p.key) return &p;
    return nullptr;
}
bool place_value(const Place& p, const std::string& value) {
    if (value.empty() || value.size() > 4) return false;
    size_t used = 0;
    int v = 0;
    try { v = std::stoi(value, &used); } catch (...) { return false; }
    return used == value.size() && v >= p.min && v <= p.max && (v - p.min) % p.step == 0;
}
// What the settings file keeps for a value: UI Scaling as its scale ("1.5"),
// the rest as given.
std::string stored(const std::string& key, const std::string& value) {
    if (key != "ui_scale") return value;
    const int v = std::stoi(value);
    return std::to_string(v / 100) + "." + std::to_string(v % 100 / 10);
}
MadeSetting<std::string> setting_of(const std::string& key) {
    for (int side = 0; side < 2; ++side)
        for (int i = 0; i < canopy::kSlots; ++i)
            if (key == canopy::setting_key(side, canopy::Slot(i))) return hud::setting::canopy_slot(side, canopy::Slot(i));
    if (key == "ui_scale") return {key, "1.0"};
    if (place_of(key)) return {key, "0"};
    return {key, ""};
}
// A whole file, written safely: a .tmp renamed over it.
bool write_file(const std::string& path, const std::string& text) {
    const std::string tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::trunc);
        if (!out || !(out << text) || !out.flush()) { unlink(tmp.c_str()); return false; }
    }
    if (rename(tmp.c_str(), path.c_str())) { unlink(tmp.c_str()); return false; }
    return true;
}
}  // namespace

bool parse(const std::string& text, std::vector<std::pair<std::string, std::string>>& out, std::string& error,
           const std::vector<Page*>& pages) {
    out.clear();
    if (text.size() > kMaxRequest) { error = "request too long"; return false; }
    std::istringstream in(text);
    std::string line;
    std::set<std::string> seen;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        const auto colon = line.find(':');
        if (colon == std::string::npos) { error = "not a setting: " + line; return false; }
        const std::string key = trim(line.substr(0, colon)), value = trim(line.substr(colon + 1));
        if (key == "format") {
            if (value != std::to_string(kFormat)) { error = "format " + value + " not known here"; return false; }
            continue;
        }
        canopy::Slot slot;
        const Place* place = place_of(key);
        const bool ours = place || spot_of(key, slot);
        Page::Check theirs = Page::Check::NotMine;
        for (Page* page : pages)
            if (!ours && theirs == Page::Check::NotMine) theirs = page->check(key, value, error);
        if (theirs == Page::Check::Bad) return false;
        if (!ours && theirs == Page::Check::NotMine) { error = "not a setting the configurator can change: " + key; return false; }
        if (!seen.insert(key).second) { error = "given twice: " + key; return false; }
        if (!ours) { out.emplace_back(key, value); continue; }
        bool ok = value == "default";
        if (!ok && place) ok = place_value(*place, value);
        else if (!ok) canopy::field_from_id(value, canopy::slot_kind(slot), &ok);
        if (!ok) { error = key + " does not take " + value; return false; }
        out.emplace_back(key, value);
    }
    if (out.empty()) { error = "nothing to change"; return false; }
    return true;
}

std::string snapshot(const UiPreferences& p) {
    std::string s = "format: " + std::to_string(kFormat) + "\n";
    for (int side = 0; side < 2; ++side)
        for (int i = 0; i < canopy::kSlots; ++i) {
            const auto slot = canopy::Slot(i);
            s += canopy::setting_key(side, slot) + ": " + canopy::field_id(p.canopy_layout.at(side, slot)) + "\n";
        }
    // The canopy's place and size, and each one's range: "range.<key>: min,max,step".
    s += std::string("hud_height: ") + std::to_string(p.hud_height) + "\n";
    s += std::string("hud_inset: ") + std::to_string(p.hud_inset) + "\n";
    s += std::string("ui_scale: ") + std::to_string(p.ui_scale * 10) + "\n";
    for (const Place& pl : kPlaces)
        s += std::string("range.") + pl.key + ": " + std::to_string(pl.min) + "," + std::to_string(pl.max) + "," +
             std::to_string(pl.step) + "\n";
    for (const auto& [kind, name] : {std::pair{canopy::Kind::Figure, "figure"}, std::pair{canopy::Kind::Track, "track"},
                                     std::pair{canopy::Kind::Row, "row"}}) {
        s += std::string("fields.") + name + ": ";
        bool first = true;
        for (const auto& f : canopy::fields())
            if (f.kind == kind) { s += (first ? "" : ",") + std::string(f.id); first = false; }
        s += "\n";
    }
    return s;
}

std::vector<std::string> split(const std::string& text, size_t most) {
    std::vector<std::string> parts(1);
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        if (!parts.back().empty() && parts.back().size() + line.size() + 1 > most) parts.emplace_back();
        parts.back() += line + "\n";
    }
    return parts;
}

Watcher::Watcher(Settings& settings, std::string dir) : settings_(settings), dir_(std::move(dir)) {
    mkdir(dir_.c_str(), 0755);   // the updater makes it too, whichever starts first
}

void Watcher::answer(const std::string& text) {
    if (!write_file(dir_ + "/result", text + "\n"))
        std::fprintf(stderr, "configurator: cannot answer in %s: %s\n", dir_.c_str(), std::strerror(errno));
}

void Watcher::write_current(const std::string& text) {
    if (!write_file(dir_ + "/current", text))
        std::fprintf(stderr, "configurator: cannot write %s/current: %s\n", dir_.c_str(), std::strerror(errno));
}

bool Watcher::show(const std::string& text, uint64_t now_us) {
    if (trim(text).rfind("show:", 0) != 0) return false;
    std::istringstream in(trim(text).substr(5));
    std::string id, more;
    int part = 1;
    in >> id;
    if (id == "hud" && !(in >> more)) {
        shown_until_ = 0; parts_.clear();
        write_current(current_);
        answer("ok");
        return true;
    }
    in >> part;
    if (in.fail() || in >> more) { answer("error: no such page"); return true; }
    Page* page = nullptr;
    for (Page* p : pages_) if (id == p->id()) page = p;
    Files* const files = page ? nullptr : files_of(id);
    if (!page && !files) { answer("error: no such page"); return true; }
    if (part == 1) {
        parts_.clear();
        std::string all;
        if (page) all = page->text();
        else if (!files->text(id == files->id() ? "" : id.substr(files->id().size() + 1), &all)) { answer("error: it is not on the goggles"); return true; }
        parts_ = split(all);
        shown_ = id;
    }
    if (id != shown_) parts_.clear();   // (parts of one, asked for as another's)
    if (part < 1 || part > int(parts_.size())) { answer("error: no such part of it"); return true; }
    write_current("format: " + std::to_string(kFormat) + "\npage: " + id + " " + std::to_string(part) + " " +
                  std::to_string(parts_.size()) + "\n" + parts_[size_t(part - 1)]);
    shown_until_ = now_us + kShowUs;
    answer("ok");
    return true;
}

Files* Watcher::files_of(const std::string& id) const {
    for (Files* f : files_)
        if (id == f->id() || id.rfind(f->id() + "/", 0) == 0) return f;
    return nullptr;
}

bool Watcher::files(const std::string& text) {
    Files* files = nullptr;
    for (Files* f : files_)
        if (text.rfind(f->id() + ":", 0) == 0) files = f;
    if (!files) return false;
    const size_t end = text.find('\n');
    const std::string what = trim(text.substr(files->id().size() + 1, end == std::string::npos ? end : end - files->id().size() - 1));
    const std::string why = files->change(what, end == std::string::npos ? "" : text.substr(end + 1));
    shown_until_ = 0; parts_.clear();
    write_current(current_);
    std::printf("configurator: %s: %s\n", files->id().c_str(), why.empty() ? "changed" : why.c_str());
    answer(why.empty() ? "ok" : "error: " + why);
    return true;
}

bool Watcher::poll(uint64_t now_us) {
    // Four times a second; in every picture while a mod comes in, part after part (32 MB took the better part of an hour).
    if (looked_ && now_us >= busy_until_us_ && now_us - last_us_ < 250000) return false;
    looked_ = true; last_us_ = now_us;
    if (shown_until_ && now_us > shown_until_) {   // left there: the next to read expects the usual one
        shown_until_ = 0; parts_.clear();
        write_current(current_);
    }
    const std::string path = dir_ + "/set";
    struct stat st;
    if (stat(path.c_str(), &st)) return false;
    std::string text;
    {
        std::ifstream in(path);
        std::ostringstream all; all << in.rdbuf();
        text = all.str();
    }
    unlink(path.c_str());
    if (st.st_size <= off_t(kMaxRequest)) {
        if (show(text, now_us)) return false;
        if (files(text)) { busy_until_us_ = now_us + 2000000; return false; }
    }
    std::vector<std::pair<std::string, std::string>> changes;
    std::string error;
    if (st.st_size > off_t(kMaxRequest) || !parse(text, changes, error, pages_)) {
        if (error.empty()) error = "request too long";
        std::fprintf(stderr, "configurator: refused: %s\n", error.c_str());
        answer("error: " + error);
        return false;
    }
    for (const auto& [key, value] : changes) {
        std::string why;
        Page* page = nullptr;
        for (Page* p : pages_) if (!page && p->check(key, value, why) != Page::Check::NotMine) page = p;
        if (page) {
            if (!page->take(key, value)) refused_ = "not all of it could be written on the goggles";
            continue;
        }
        const auto setting = setting_of(key);
        if (value == "default") settings_.remove(setting);
        else settings_.set(setting, stored(key, value));
    }
    for (Page* p : pages_)
        if (const std::string why = p->done(); refused_.empty()) refused_ = why;
    settings_.flush();   // the unit may be switched off as soon as the page says done
    std::printf("configurator: %zu setting%s changed\n", changes.size(), changes.size() == 1 ? "" : "s");
    answer_pending_ = true;   // once publish() has the new values out
    return true;
}

void Watcher::publish(const UiPreferences& p) {
    current_ = snapshot(p);
    std::string pages;
    for (const Page* p : pages_) pages += (pages.empty() ? "" : ",") + p->id();
    for (const Files* f : files_) pages += (pages.empty() ? "" : ",") + f->id();
    if (!pages.empty()) current_ += "pages: " + pages + "\n";
    shown_until_ = 0; parts_.clear();
    write_current(current_);
    if (answer_pending_) { answer_pending_ = false; answer(refused_.empty() ? "ok" : "error: " + refused_); }
    refused_.clear();
}

}  // namespace kestrel_ui::remote_config
