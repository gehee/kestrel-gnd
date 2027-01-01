#include "hud/ar_game_options.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iterator>

#include "hud/settings.hpp"

namespace {
namespace s = hud::setting;

// The options that had a setting of their own before: still kept there.
struct Old {
    const char* mod;
    const char* option;
    const Setting<int>* number;      // one or the other
    const Setting<bool>* flag;
    const int* words;                // a choice kept as what each word stands for (the rabbit's percent, the lines' flights): so many
    int n;
};
constexpr int kRabbit[] = { 0, 1, 2, 3, 5, 10 };
constexpr int kLines[] = { 0, 1, 3 };
constexpr Old kOld[] = {
    { "air-race", "race_level", &s::ar_air_race_level, nullptr, nullptr, 0 },
    { "air-race", "race_gap", &s::ar_race_gap_pct, nullptr, nullptr, 0 },
    { "worlds", "canyon", &s::ar_canyon_no, nullptr, nullptr, 0 },
    { "ar-gates", "ghost", nullptr, &s::ar_ghost, nullptr, 0 },
    { "ar-gates", "rabbit", &s::ar_rabbit, nullptr, kRabbit, (int)std::size(kRabbit) },
    { "ar-gates", "lines", &s::ar_lines, nullptr, kLines, (int)std::size(kLines) },
};
const Old* old_of(const std::string& mod, const std::string& option) {
    for (const Old& o : kOld)
        if (mod == o.mod && option == o.option) return &o;
    return nullptr;
}
MadeSetting<int> key_of(const std::string& mod, const ArGameOptions::Option& o) { return { "mod_" + mod + "_" + o.id, o.def }; }
// Where the builds before fpvOS ModKit kept it (some goggles have one): read while the pilot has not chosen
// again, and taken away at the next change, which is kept under the new name.
MadeSetting<int> key_before(const std::string& mod, const ArGameOptions::Option& o) { return { "ar_game_" + mod + "_" + o.id, o.def }; }

// In a game's own file: the option's id, and which of its values.
MadeSetting<int> key_in_file(const ArGameOptions::Option& o) { return { o.id, o.def }; }

// A game's own file is some 200 bytes at most: 8 options, an id of 16 letters and a number each.
constexpr std::uintmax_t kMostFileBytes = 4096;

// A whole number and nothing else: "2x" is not 2.
int number(const std::string& kept, int def) {
    char* end = nullptr;
    const long n = kept.empty() ? 0 : std::strtol(kept.c_str(), &end, 10);
    return kept.empty() || !end || *end || n < -100000 || n > 100000 ? def : (int)n;
}
}  // namespace

bool ArGameOptions::make_dir() const {
    std::error_code ec;
    std::filesystem::create_directories(dir_, ec);
    return !ec;
}

void ArGameOptions::keep_in(const std::string& dir, const armod::Library& mods) {
    std::lock_guard<std::mutex> l(mu_);
    if (dir != dir_) { files_.clear(); dir_ = dir; }
    if (dir_.empty()) return;
    for (const armod::Mod& m : mods.mods()) {
        if (!m.pkg || files_.count(m.id)) continue;
        auto f = std::make_unique<File>();
        const std::string path = dir_ + "/" + m.id + ".conf";
        std::error_code ec;
        f->there = std::filesystem::is_regular_file(path, ec);
        // One far larger than any written here (by hand, or the card's directory broken) is not a game's file. It
        // is not read - a file is read whole, a line at a time, as it starts - and it is left as it is: that
        // game's options are what the goggles' own memory has, until the folder is another.
        if (f->there && std::filesystem::file_size(path, ec) > kMostFileBytes) {
            std::printf("mods: %s.conf is too large to be a game's settings: not read\n", m.id.c_str());
            files_[m.id] = nullptr;
            continue;
        }
        f->kept.load(path);
        if (!f->there)
            for (const Option& o : m.pkg->m.settings) {
                if (o.kind == Option::kPage) continue;
                const int v = remembered(m.id, o);
                if (v == o.def || !make_dir()) continue;
                f->kept.set(key_in_file(o), v);
                f->there = true;
            }
        files_[m.id] = std::move(f);
    }
}

int ArGameOptions::get(const std::string& mod, const Option& o) const {
    if (o.kind == Option::kPage) return 0;
    std::lock_guard<std::mutex> l(mu_);
    const auto f = files_.find(mod);
    if (f == files_.end() || !f->second || !f->second->there) return remembered(mod, o);
    const int v = number(f->second->kept.text(key_in_file(o)), o.def);
    return o.takes(v) ? v : o.def;
}

int ArGameOptions::remembered(const std::string& mod, const Option& o) const {
    int v = o.def;
    if (const Old* old = old_of(mod, o.id)) {
        if (old->flag) v = settings_.get(*old->flag);
        else {
            v = settings_.get(*old->number);
            if (old->words) {   // (what is kept is the word's figure: which word that is)
                const int* at = std::find(old->words, old->words + old->n, v);
                v = at == old->words + old->n ? -1 : (int)(at - old->words);
            }
        }
    } else {
        const MadeSetting<int> key = key_of(mod, o);
        std::string kept = settings_.text(key);
        if (kept.empty()) kept = settings_.text(key_before(mod, o));
        v = number(kept, o.def);
    }
    return o.takes(v) ? v : o.def;
}

bool ArGameOptions::set(const std::string& mod, const Option& o, int value) {
    if (o.kind == Option::kPage || !o.takes(value)) return false;
    std::lock_guard<std::mutex> l(mu_);
    remember(mod, o, value);
    const auto f = files_.find(mod);
    if (f == files_.end() || !f->second || !make_dir()) return true;   // (nowhere to write it but the goggles' own memory)
    if (value == o.def) f->second->kept.remove(key_in_file(o));
    else {
        f->second->kept.set(key_in_file(o), value);
        f->second->there = true;
    }
    return true;
}

void ArGameOptions::remember(const std::string& mod, const Option& o, int value) {
    if (const Old* old = old_of(mod, o.id)) {
        if (old->flag) settings_.set(*old->flag, value != 0);
        else settings_.set(*old->number, old->words ? old->words[std::min(std::max(value, 0), old->n - 1)] : value);
        return;
    }
    const MadeSetting<int> key = key_of(mod, o);
    settings_.remove(key_before(mod, o));
    // As the game came: not kept at all, so that a mod's new default is taken by those who never chose.
    if (value == o.def) settings_.remove(key);
    else settings_.set(key, value);
}

int ArGameOptions::defaults(const armod::Manifest& m) {
    int n = 0;
    for (const Option& o : m.settings) {
        if (o.kind == Option::kPage || get(m.id, o) == o.def) continue;
        set(m.id, o, o.def);
        n++;
    }
    return n;
}

void ArGameOptions::flush() {
    std::lock_guard<std::mutex> l(mu_);
    for (auto& f : files_)
        if (f.second) f.second->kept.flush();   // (nothing new for a file: nothing written)
}

ArGameOptions::Values ArGameOptions::all(const armod::Library& mods) const {
    Values v;
    for (const armod::Mod& m : mods.mods()) {
        // The mod that has the id, not another put on with the same one (listed as THE SAME AS ANOTHER and
        // never played): its options, read against its own values, would be written over the real game's.
        if (!m.pkg || mods.find(m.id) != &m) continue;
        for (const Option& o : m.pkg->m.settings)
            if (o.kind != Option::kPage) v[m.id + "." + o.id] = get(m.id, o);
    }
    return v;
}

int ArGameOptions::of(const Values& v, const armod::Library* mods, const char* mod, const char* option) {
    const auto it = v.find(std::string(mod) + "." + option);
    if (it != v.end()) return it->second;
    const armod::Mod* m = mods ? mods->find(mod) : nullptr;
    const Option* o = m && m->pkg ? m->pkg->m.setting(option) : nullptr;
    return o ? o->def : 0;
}

