#include "armod/library.hpp"
#include "armod/recipe.hpp"

#include "armod/program.hpp"
#include "armod/sha256.hpp"

#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>

#include "armod/devices.hpp"
#include "armod/mod_kinds.hpp"
#include "armod/script_game.hpp"

namespace armod {

Mod Library::make(std::shared_ptr<Package> pkg, bool builtin, const VmLimits& lim, const std::map<std::string, std::string>* programs) {
    Mod m;
    pkg->builtin = builtin;
    m.pkg = pkg;
    m.id = pkg->m.id;
    m.name = pkg->m.name;
    m.kind = pkg->m.kind;
    m.path = builtin ? std::string() : pkg->from;
    std::string why;
    if (!runs_here(pkg->m, &why)) {
        m.problem = why;
        m.detail = kind_refusal(pkg->m);
    } else if (!allowed_on(pkg->m.devices, this_device())) {
        m.problem = "NOT FOR THIS RECEIVER";
        m.detail = std::string("its \"devices\" does not list ") + this_device().id + " or soc:" + this_device().soc;
    } else if (std::any_of(pkg->m.settings.begin(), pkg->m.settings.end(), [&](const Manifest::Setting& s) { return s.kind == Manifest::Setting::kPage && !pkg->m.page(s); })) {
        m.problem = "CANNOT BE READ";
        m.detail = "a setting of \"kind\": \"page\" opens a page of the goggles' own: there is \"courses\", for a mod with \"uses\": [\"courses\"]";
    } else if (pkg->m.engine == "program" && (builtin || !Process::possible() || !pkg->program_here())) {
        m.problem = builtin ? "CANNOT BE READ" : "NOT FOR THIS RECEIVER";
        m.detail = builtin ? "a game that comes with the goggles has no program of its own" : std::string("it has no built program for this receiver (bin/") + this_device().soc + "/main)";
    } else if (pkg->m.engine == "program" && programs && (pkg->sum.empty() || programs->count(pkg->m.id) == 0 || programs->at(pkg->m.id) != pkg->sum)) {
        m.problem = "PUT IT ON WITH THE COMPANION";
        m.detail = "a mod with a program of its own runs only when the Companion put it on these goggles, from its release: copied to the card by hand it is not run";
    } else {
        auto src = std::make_shared<ScriptSource>();
        src->pkg = pkg;
        src->limits = lim;
        src->run.saves = &Saves::instance();
        // (and of where its saves are: a game begins with its bests, and one begun with another card's would write those over this one's)
        src->key = pkg->key() + "/" + std::to_string(Saves::instance().place());
        src->name = pkg->m.name;
        src->by_picture = pkg->m.plays_by("vision");
        src->indoor = pkg->m.plays_by("indoor");
        m.source = src;
    }
    return m;
}

namespace {
// The built-in mods' places in AR's panel, as ar_play numbers them (ar::GameId; 0: AR Gates).
const char* const kSlots[] = { "ar-gates", "popup-gates", "" /* a game that is gone */, "coin-run", "freestyle-playground", "air-race",
                               "bando", "snake", "worlds", "lockdown" };
}  // namespace

std::shared_ptr<const sound::SoundSet> default_sounds() {
    static const std::shared_ptr<const sound::SoundSet> set = [] {
        auto s = std::make_shared<sound::SoundSet>();
        s->key = "goggles";
        const nlohmann::json all = nlohmann::json::parse((const char*)kDefaultSounds, nullptr, false);
        for (auto it = all.begin(); it != all.end(); ++it) {
            sound::SoundSource one;
            std::string why;
            if (!read_recipe(it.value(), &one.recipe, &why)) { std::fprintf(stderr, "armod: the goggles' sound %s: %s\n", it.key().c_str(), why.c_str()); continue; }
            one.loop = one.recipe.loop;
            s->sounds[it.key()] = std::move(one);
        }
        return s;
    }();
    return set;
}

void Library::add(Mod m) {
    if (mods_.size() >= (size_t)kMost) return;
    if (m.pkg && find(m.id)) {
        m.problem = "THE SAME AS ANOTHER";
        m.detail = "another mod has the id \"" + m.id + "\" already";
        m.source.reset();
    }
    mods_.push_back(std::move(m));
}

std::string home_repo(const std::string& id) {
    std::string name = id.compare(0, 3, "ar-") == 0 ? id.substr(3) : id;
    std::replace(name.begin(), name.end(), '-', '_');
    return "gehee/fpvOS_mod_ar_" + name;
}
bool from_home(const std::string& id, const std::string& line) {
    if (from_sum(line).empty() || !from_ok(line)) return false;
    const std::string repo = line.substr(7, line.find('@') - 7), home = home_repo(id);
    return repo.size() == home.size() && std::equal(repo.begin(), repo.end(), home.begin(), [](unsigned char a, unsigned char b) { return std::tolower(a) == std::tolower(b); });
}
int version_order(const std::string& a, const std::string& b) {
    int x[3] = {}, y[3] = {};
    std::sscanf(a.c_str(), "%d.%d.%d", &x[0], &x[1], &x[2]);
    std::sscanf(b.c_str(), "%d.%d.%d", &y[0], &y[1], &y[2]);
    for (int i = 0; i < 3; i++)
        if (x[i] != y[i]) return x[i] < y[i] ? -1 : 1;
    return 0;
}

// A mod with the id of a game that came with the goggles: an update of it, from that game's own repository? Then it is
// played in its place, or listed with why not. False: it is somebody else's mod under that id.
bool Library::update(Mod* m, Package* pkg) {
    const Mod* own = came(m->id);
    if (!own || !from_home(m->id, m->from)) return false;
    m->included = own->included.empty() ? own->pkg->m.version : own->included;
    const auto known = programs_.find(m->id);
    if (m->ok()) {
        if (pkg->m.engine != "luau") {
            m->problem = "CANNOT BE READ";
            m->detail = "a game that comes with the goggles has no program of its own";
        } else if (pkg->sum.empty() || known == programs_.end() || known->second != pkg->sum) {
            m->problem = "PUT IT ON WITH THE COMPANION";
            m->detail = "an update of a game that came with the goggles is played only when the Companion put it on these goggles: the one that came is played";
        } else if (version_order(pkg->m.version, m->included) <= 0) {
            m->problem = "NOT NEEDED ANY MORE";
            m->detail = "this fpvOS came with " + m->included + " of it, which is played";
        } else if (!own->included.empty()) {
            m->problem = "THE SAME AS ANOTHER";
            m->detail = "another update of \"" + m->id + "\" is on already";
        }
    }
    if (!m->ok()) {
        m->source.reset();
        mods_.push_back(std::move(*m));
        return true;
    }
    pkg->builtin = true;
    m->slot = own->slot;
    mods_[size_t(own - mods_.data())] = std::move(*m);
    return true;
}

void Library::load_builtin(const VmLimits& lim) {
    std::map<std::string, std::vector<ZipFile>> by_mod;
    std::vector<std::string> order;
    for (int i = 0; i < kBuiltinFileCount; i++) {
        const BuiltinFile& f = kBuiltinFiles[i];
        if (!by_mod.count(f.mod)) order.push_back(f.mod);
        by_mod[f.mod].push_back({ f.name, std::string((const char*)f.data, f.size) });
    }
    std::vector<Mod> all;
    for (const std::string& name : order) {
        auto pkg = std::make_shared<Package>();
        std::string why;
        Mod m;
        if (make_package(std::move(by_mod[name]), PackageLimits(), pkg.get(), &why)) {
            pkg->from = "built in: " + name;
            m = make(pkg, true, lim);
            for (size_t i = 0; i < sizeof(kSlots) / sizeof(*kSlots); i++)
                if (m.id == kSlots[i]) m.slot = (int)i;
        } else {
            m.id = m.name = name;
            m.problem = "CANNOT BE READ";
            m.detail = why;
        }
        all.push_back(std::move(m));
    }
    // In the order the panel has always had them ("order" in none of them: by this list, then the rest by name).
    static const char* const kOrder[] = { "ar-gates", "popup-gates", "coin-run", "freestyle-playground", "air-race",
                                          "bando", "snake", "worlds", "lockdown" };
    auto rank = [](const Mod& m) {
        for (size_t i = 0; i < sizeof(kOrder) / sizeof(*kOrder); i++)
            if (m.id == kOrder[i]) return (int)i;
        return 1000;
    };
    std::stable_sort(all.begin(), all.end(), [&](const Mod& a, const Mod& b) { return rank(a) < rank(b); });
    for (Mod& m : all) add(std::move(m));
}

namespace {
std::string from_file(const std::string& mod_path) {
    const size_t at = mod_path.find_last_of('/');
    return at == std::string::npos ? "." + mod_path + ".from" : mod_path.substr(0, at + 1) + "." + mod_path.substr(at + 1) + ".from";
}
}  // namespace

void write_from(const std::string& mod_path, const std::string& from) {
    const std::string f = from_file(mod_path);
    if (from.empty()) { std::remove(f.c_str()); return; }
    std::ofstream out(f, std::ios::trunc);
    out << from << "\n";
}

// "github:OWNER/REPO@REF", then nothing, " TAG" (the older form: REF is a commit) or
// " sha256:<64 hex>" (a release). As the Companion writes it, and nothing else.
bool from_ok(const std::string& line) {
    if (line.size() > kMostFrom || line.compare(0, 7, "github:") != 0) return false;
    auto word = [&](size_t from, size_t to, size_t most, const char* also) {
        if (to <= from || to - from > most) return false;
        for (size_t i = from; i < to; i++) {
            const char c = line[i];
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || (c && std::strchr(also, c)))) return false;
        }
        return true;
    };
    const size_t slash = line.find('/', 7), at = line.find('@', 7), space = line.find(' ', 7), end = space == std::string::npos ? line.size() : space;
    if (slash == std::string::npos || at == std::string::npos || slash > at || at > end) return false;
    if (!word(7, slash, 39, "-") || !word(slash + 1, at, 100, "._-") || !word(at + 1, end, 100, "._/-")) return false;
    if (space == std::string::npos) return true;
    if (line.compare(space + 1, 7, "sha256:") == 0) return sha256_word(line.substr(space + 8));
    return word(space + 1, line.size(), 100, "._/-");
}
std::string from_sum(const std::string& line) {
    const size_t at = line.find(" sha256:");
    if (at == std::string::npos) return std::string();
    const std::string sum = line.substr(at + 8);
    return sha256_word(sum) ? sum : std::string();
}
std::string read_from(const std::string& mod_path) {
    std::ifstream in(from_file(mod_path));
    std::string line;
    if (!in || !std::getline(in, line) || !from_ok(line)) return std::string();
    return line;
}

namespace {
std::map<std::string, std::string> programs_of(const std::string& file) {
    std::map<std::string, std::string> all;
    std::ifstream in(file);
    std::string id, sum;
    while (in && all.size() < 256 && in >> id >> sum)
        if (id.size() <= 32 && sha256_word(sum)) all[id] = sum;
    return all;
}
}  // namespace

void Library::read_programs(const std::string& file) { programs_ = programs_of(file); }

bool allow_program(const std::string& file, const std::string& id, const std::string& sum) {
    std::map<std::string, std::string> all = programs_of(file);
    if (sum.empty()) {
        if (!all.erase(id)) return true;
    } else {
        if (!sha256_word(sum)) return false;
        all[id] = sum;
    }
    const std::string tmp = file + ".new";
    {
        std::ofstream out(tmp, std::ios::trunc);
        for (const auto& p : all) out << p.first << " " << p.second << "\n";
        out.flush();
        if (!out) { std::remove(tmp.c_str()); return false; }
    }
    return std::rename(tmp.c_str(), file.c_str()) == 0;
}

namespace {
// zip_sum() of a file that was summed already and has not changed since. The list is read again each time it is opened,
// and the HUD waits for it: an update of one of the goggles' games is up to 32 MB to read.
std::string kept_sum(const std::string& path) {
    struct Seen { uint64_t dev, ino; int64_t size, changed, written; std::string sum; };
    static std::mutex mu;
    static std::map<std::string, Seen> seen;
    struct stat st;
    if (stat(path.c_str(), &st) || !S_ISREG(st.st_mode)) return zip_sum(path);
    const auto ns = [](const timespec& t) { return (int64_t)t.tv_sec * 1000000000 + t.tv_nsec; };
#ifdef __linux__
    Seen now{ (uint64_t)st.st_dev, (uint64_t)st.st_ino, (int64_t)st.st_size, ns(st.st_ctim), ns(st.st_mtim), "" };
#else
    Seen now{ (uint64_t)st.st_dev, (uint64_t)st.st_ino, (int64_t)st.st_size, ns(st.st_ctimespec), ns(st.st_mtimespec), "" };
#endif
    std::lock_guard<std::mutex> l(mu);
    const auto it = seen.find(path);
    if (it != seen.end() && it->second.dev == now.dev && it->second.ino == now.ino && it->second.size == now.size && it->second.changed == now.changed && it->second.written == now.written)
        return it->second.sum;
    now.sum = zip_sum(path);
    if (now.sum.empty()) return now.sum;
    if (seen.size() >= 256) seen.clear();
    seen[path] = now;
    return now.sum;
}
}  // namespace

void Library::scan(const std::string& dir, const VmLimits& lim, bool older) {
    DIR* d = opendir(dir.c_str());
    if (!d) return;
    std::vector<std::string> names;
    while (dirent* e = readdir(d))
        if (e->d_name[0] != '.') names.push_back(e->d_name);
    closedir(d);
    std::sort(names.begin(), names.end());
    for (const std::string& n : names) {
        if (mods_.size() >= (size_t)kMost) break;   // (no place left: what would not be listed is not read)
        read_++;
        auto pkg = std::make_shared<Package>();
        std::string why;
        Mod m;
        bool read = false;
        // (whatever a file on the card makes the reading of it throw: that mod is listed as one that cannot be
        // read, and the others are read all the same)
        try {
            PackageLimits most;
            most.assets_left = true;               // (its models and pictures stay on the card until it is played)
            read = load_path(dir + "/" + n, most, pkg.get(), &why);
            if (read) {
                if (older && find(pkg->m.id)) continue;
                const std::string from = read_from(dir + "/" + n);
                if (pkg->sum.empty() && (programs_.count(pkg->m.id) || came(pkg->m.id))) pkg->sum = kept_sum(dir + "/" + n);
                m = make(pkg, false, lim, &programs_);
                m.from = from;
                if (m.ok() && m.game() && !old_ways && !pkg->m.own_process()) {
                    m.problem = "MADE FOR AN OLDER fpvOS";
                    m.detail = pkg->m.engine == "program" ? "a mod with a program of its own is not played by this fpvOS" : "its \"api\" is " + pkg->m.api + ": this fpvOS plays mods with \"api\": \"2.0\"";
                    m.source.reset();
                }
                if (m.source && from.empty()) std::const_pointer_cast<ScriptSource>(std::static_pointer_cast<const ScriptSource>(m.source))->run.author = true;
            }
        } catch (const std::exception&) {
            read = false;
            why = "it could not be read";
        }
        if (read && update(&m, pkg.get())) continue;
        if (!read) {
            m = Mod();
            m.id = m.name = n;
            m.path = dir + "/" + n;
            m.problem = "CANNOT BE READ";
            m.detail = why;
        }
        add(std::move(m));
    }
}

const Mod* Library::find(const std::string& id) const {
    for (const Mod& m : mods_)
        if (m.pkg && m.id == id) return &m;
    return nullptr;
}

const Mod* Library::slot(int game) const {
    for (const Mod& m : mods_)
        if (m.pkg && m.pkg->builtin && m.slot == game && game >= 0) return &m;
    return nullptr;
}

std::shared_ptr<const ar::GameSource> Library::source(int game, const std::string& id) const {
    const Mod* m = game == kModSlot ? find(id) : slot(game);
    if (game == kModSlot && m && m->pkg->builtin && m->slot >= 0) m = nullptr;   // (those are chosen by their place)
    return m && m->ok() ? m->source : nullptr;
}

namespace {
// What a file or a folder takes, all of it.
uint64_t bytes_of(const std::filesystem::path& p) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (!fs::is_directory(p, ec)) { const uint64_t n = fs::file_size(p, ec); return ec ? 0 : n; }
    uint64_t sum = 0;
    for (fs::recursive_directory_iterator it(p, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e2;
        if (it->is_regular_file(e2)) { const uint64_t n = it->file_size(e2); if (!e2) sum += n; }
    }
    return sum;
}

// The names in a folder, but for the hidden ones. False: the folder could not be read to its end (a card
// that is damaged, or was pulled), and nothing in it is to be moved. Nothing here throws: the goggles
// read these folders at their start.
bool names_in(const std::string& dir, std::vector<std::string>* names) {
    namespace fs = std::filesystem;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string n = it->path().filename().string();
        if (!n.empty() && n[0] != '.') names->push_back(n);
    }
    if (ec) std::printf("mods: %s could not be read (%s)\n", dir.c_str(), ec.message().c_str());
    return !ec;
}
}  // namespace

int move_mods(const std::string& from, const std::string& to, uint64_t most_bytes, int* left) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (left) *left = 0;
    if (from.empty() || to.empty() || !fs::is_directory(from, ec)) return 0;
    std::vector<std::string> names;
    if (!names_in(from, &names) || names.empty()) return 0;
    if (most_bytes) {   // the smallest first, as many as fit
        std::vector<std::pair<uint64_t, std::string>> by;
        for (const std::string& n : names) by.push_back({ bytes_of(fs::path(from) / n), n });
        std::sort(by.begin(), by.end());
        names.clear();
        uint64_t sum = 0;
        for (const auto& b : by) {
            if (sum + b.first > most_bytes) { if (left) (*left)++; continue; }
            sum += b.first;
            names.push_back(b.second);
        }
        if (names.empty()) return 0;
    }
    fs::create_directories(to, ec);
    int moved = 0;
    for (const std::string& n : names) {
        const fs::path src = fs::path(from) / n, dst = fs::path(to) / n, tmp = fs::path(to) / ("." + n + ".new");
        fs::remove_all(tmp, ec);
        ec.clear();
        fs::copy(src, tmp, fs::copy_options::recursive | fs::copy_options::skip_symlinks, ec);
        if (ec) {   // (no room, or the card is gone: it stays where it was)
            std::printf("mods: %s could not be moved to %s (%s)\n", n.c_str(), to.c_str(), ec.message().c_str());
            fs::remove_all(tmp, ec);
            continue;
        }
        fs::remove_all(dst, ec);
        ec.clear();
        fs::rename(tmp, dst, ec);
        if (ec) { fs::remove_all(tmp, ec); continue; }
        write_from(dst.string(), read_from(src.string()));   // (where it was got from goes with it)
        write_from(src.string(), "");
        fs::remove_all(src, ec);
        moved++;
    }
    return moved;
}

int adopt_mods(const std::string& old_dir, const std::string& dir) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (old_dir.empty() || dir.empty() || old_dir == dir || !fs::is_directory(old_dir, ec)) return 0;
    std::vector<std::string> names;
    if (!names_in(old_dir, &names)) return 0;
    std::sort(names.begin(), names.end());
    int moved = 0;
    if (!names.empty()) fs::create_directories(dir, ec);
    for (const std::string& n : names) {
        const fs::path src = fs::path(old_dir) / n, dst = fs::path(dir) / n;
        ec.clear();
        if (fs::exists(dst, ec)) continue;   // (one of that name is here already: the old one is left as it is)
        ec.clear();
        fs::rename(src, dst, ec);            // (the same card: no copy, nothing half done)
        if (ec) {                            // (another disk: copied whole first)
            const fs::path tmp = fs::path(dir) / ("." + n + ".new");
            fs::remove_all(tmp, ec);
            ec.clear();
            fs::copy(src, tmp, fs::copy_options::recursive | fs::copy_options::skip_symlinks, ec);
            if (!ec) fs::rename(tmp, dst, ec);
            if (ec) { fs::remove_all(tmp, ec); continue; }
            fs::remove_all(src, ec);
        }
        moved++;
    }
    ec.clear();
    fs::remove(old_dir, ec);   // (only if nothing is left in it)
    return moved;
}

std::vector<const Mod*> Library::installed() const {
    std::vector<const Mod*> out;
    for (const Mod& m : mods_)
        if ((!m.pkg || !m.pkg->builtin) && m.included.empty()) out.push_back(&m);
    return out;
}

std::vector<const Mod*> Library::removable() const {
    std::vector<const Mod*> out;
    for (const Mod& m : mods_)
        if (!m.pkg || !m.pkg->builtin || !m.included.empty()) out.push_back(&m);
    return out;
}

const Mod* Library::put_on(const std::string& id) const {
    for (const Mod* m : removable())
        if (m->pkg && m->id == id) return m;
    return nullptr;
}

const Mod* Library::came(const std::string& id) const {
    for (const Mod& m : mods_)
        if (m.pkg && m.pkg->builtin && m.id == id) return &m;
    return nullptr;
}

}  // namespace armod
