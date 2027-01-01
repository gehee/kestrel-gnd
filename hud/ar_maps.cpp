#include "hud/ar_maps.hpp"

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "armod/unzip.hpp"

namespace fs = std::filesystem;

namespace {
// Read whole, as far as a map can go: one more byte says that it is no map.
std::string slurp(const std::string& path, size_t most = armod::MapFile::kMostBytes) {
    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) return "";
    std::ifstream in(path, std::ios::binary);
    std::string s(most + 1, '\0');
    in.read(s.data(), (std::streamsize)s.size());
    s.resize((size_t)std::max<std::streamsize>(0, in.gcount()));
    return s;
}
bool settled(const std::string& path, int how) {
    const int fd = open(path.c_str(), how | O_CLOEXEC);
    if (fd < 0) return false;
    const bool ok = fsync(fd) == 0;
    close(fd);
    return ok;
}
// Whole or not at all: a card pulled out half way leaves the file there was.
bool write(const std::string& path, const std::string& text) {
    const std::string tmp = path + ".new";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out.write(text.data(), (std::streamsize)text.size());
        out.flush();
        if (!out) { unlink(tmp.c_str()); return false; }
    }
    // (its bytes are on the card before it takes the other's name, and the name after it. Not all there is to write, as
    // sync() does: a recording's may take the card seconds)
    if (!settled(tmp, O_RDWR) || std::rename(tmp.c_str(), path.c_str())) { unlink(tmp.c_str()); return false; }
    settled(fs::path(path).parent_path().string(), O_RDONLY | O_DIRECTORY);
    return true;
}
std::string mark_of(const std::string& text) {
    char s[12];
    std::snprintf(s, sizeof(s), "%08x", armod::crc32((const uint8_t*)text.data(), text.size()));
    return s;
}
}  // namespace

bool ArMaps::id_ok(const std::string& s) {
    if (s.empty() || s.size() > 32 || s == "new" || s == "none") return false;
    return std::all_of(s.begin(), s.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_'; });
}

const ArMaps::One* ArMaps::Kind::find(const std::string& id) const {
    for (const One& m : maps) if (m.id == id) return &m;
    return nullptr;
}
int ArMaps::Kind::at() const {
    for (size_t i = 0; i < maps.size(); i++) if (maps[i].id == chosen) return (int)i + 1;
    return 0;
}
const ArMaps::Kind* ArMaps::of(const All* all, const std::string& mod, const std::string& content) {
    if (!all) return nullptr;
    const auto it = all->find(mod + "." + content);
    return it == all->end() ? nullptr : &it->second;
}
std::vector<ar::GameMap> ArMaps::chosen(const All* all, const armod::Manifest& m) {
    std::vector<ar::GameMap> out;
    for (const armod::ContentMap& c : m.content)
        if (const Kind* k = of(all, m.id, c.id))
            if (const One* on = k->on()) out.push_back({ c.id, on->map, on->map->placed, on->map->lat, on->map->lon });
    return out;
}

void ArMaps::keep_in(const std::string& dir, std::shared_ptr<const armod::Library> mods) {
    std::lock_guard<std::mutex> l(mu_);
    if (dir == dir_ && mods == mods_) return;
    dir_ = dir;
    mods_ = std::move(mods);
    read();
}
std::shared_ptr<const ArMaps::All> ArMaps::all() const {
    std::lock_guard<std::mutex> l(all_mu_);
    return all_;
}
void ArMaps::give(std::shared_ptr<const All> all) {
    std::lock_guard<std::mutex> l(all_mu_);
    all_.swap(all);
}

const armod::ContentMap* ArMaps::declared(const std::string& mod, const std::string& content) const {
    const armod::Mod* m = mods_ ? mods_->find(mod) : nullptr;
    return m && m->pkg ? m->pkg->m.map(content) : nullptr;
}
std::string ArMaps::dir_of(const std::string& mod, const std::string& content) const { return dir_ + "/" + mod + "/" + content; }

void ArMaps::read() {
    auto all = std::make_shared<All>();
    if (mods_)
        for (const armod::Mod& m : mods_->mods()) {
            if (!m.pkg || mods_->find(m.id) != &m) continue;
            for (const armod::ContentMap& c : m.pkg->m.content) {
                Kind& k = (*all)[m.id + "." + c.id];
                if (dir_.empty()) continue;
                const std::string dir = dir_of(m.id, c.id);
                std::error_code ec;
                std::vector<std::string> ids;
                for (fs::directory_iterator it(dir, ec), end; !ec && it != end && ids.size() < 400; it.increment(ec)) {
                    const std::string name = it->path().filename().string();
                    if (name.size() > 5 && name.compare(name.size() - 5, 5, ".json") == 0 && id_ok(name.substr(0, name.size() - 5))) ids.push_back(name.substr(0, name.size() - 5));
                }
                std::sort(ids.begin(), ids.end(), [](const std::string& a, const std::string& b) { return a.size() != b.size() ? a.size() < b.size() : a < b; });
                if (ids.size() > (size_t)c.most) ids.resize((size_t)c.most);
                for (const std::string& id : ids) {
                    const std::string text = slurp(dir + "/" + id + ".json");
                    if (text.empty()) continue;
                    One one;
                    one.id = id;
                    one.mark = mark_of(text);
                    auto map = std::make_shared<armod::MapFile>();
                    if (armod::read_map(text, m.id, c, map.get(), &one.problem)) {
                        one.name = map->name;
                        one.things = (int)map->things.size();
                        one.map = std::move(map);
                    } else {
                        one.name = id;
                        std::printf("mods: %s: map %s/%s: %s\n", m.id.c_str(), c.id.c_str(), id.c_str(), one.problem.c_str());
                    }
                    k.maps.push_back(std::move(one));
                }
                std::string on = slurp(dir + "/chosen", 64);
                while (!on.empty() && (unsigned char)on.back() <= ' ') on.pop_back();
                if (k.find(on)) k.chosen = on;
            }
        }
    give(std::move(all));
}

std::string ArMaps::file(const std::string& mod, const std::string& content, const std::string& id) const {
    std::lock_guard<std::mutex> l(mu_);
    if (dir_.empty() || !declared(mod, content) || !id_ok(id)) return "";
    const std::string s = slurp(dir_of(mod, content) + "/" + id + ".json");
    return s.size() > armod::MapFile::kMostBytes ? "" : s;
}

std::string ArMaps::put(const std::string& mod, const std::string& content, const std::string& id, const std::string& text, std::string* to) {
    std::lock_guard<std::mutex> l(mu_);
    const armod::ContentMap* c = declared(mod, content);
    if (!c) return "that mod is not on the goggles, or takes no such map";
    if (dir_.empty()) return "there is no SD card to keep it on";
    armod::MapFile map;
    std::string why;
    if (!armod::read_map(text, mod, *c, &map, &why)) return why;
    const std::string dir = dir_of(mod, content);
    std::string name = id;
    if (name.empty()) {
        const Kind* k = of(all_.get(), mod, content);
        if (k && (int)k->maps.size() >= c->most) return "no room: " + std::to_string(c->most) + " of these at the most";
        std::error_code ec;
        for (int i = 1; i < 1000 && name.empty(); i++)
            if (!fs::exists(dir + "/" + std::to_string(i) + ".json", ec)) name = std::to_string(i);
    }
    if (!id_ok(name)) return "the goggles do not know that request";
    std::error_code ec;
    if (fs::create_directories(dir, ec)) sync();   // (the first of its kind: the folders themselves have to be there after a battery is pulled)
    if (!write(dir + "/" + name + ".json", text)) return "it could not be written on the goggles";
    if (to) *to = name;
    read();
    return "";
}

std::string ArMaps::remove(const std::string& mod, const std::string& content, const std::string& id) {
    std::lock_guard<std::mutex> l(mu_);
    if (dir_.empty() || !declared(mod, content) || !id_ok(id)) return "that map is not on the goggles";
    std::error_code ec;
    if (!fs::remove(dir_of(mod, content) + "/" + id + ".json", ec) || ec) return "it could not be deleted";
    const Kind* k = of(all_.get(), mod, content);
    if (k && k->chosen == id) fs::remove(dir_of(mod, content) + "/chosen", ec);
    settled(dir_of(mod, content), O_RDONLY | O_DIRECTORY);
    read();
    return "";
}

std::string ArMaps::choose(const std::string& mod, const std::string& content, const std::string& id) {
    std::lock_guard<std::mutex> l(mu_);
    const Kind* k = of(all_.get(), mod, content);
    if (!k || dir_.empty()) return "that map is not on the goggles";
    if (k->chosen == id) return "";
    if (id.empty()) {
        std::error_code ec;
        fs::remove(dir_of(mod, content) + "/chosen", ec);
        if (ec) return "it could not be written on the goggles";
        settled(dir_of(mod, content), O_RDONLY | O_DIRECTORY);
    } else {
        const One* m = k->find(id);
        if (!m) return "that map is not on the goggles";
        if (!m->map) return m->problem;
        if (!write(dir_of(mod, content) + "/chosen", id + "\n")) return "it could not be written on the goggles";
    }
    // (only which one: nothing is read again)
    auto all = std::make_shared<All>(*all_);
    (*all)[mod + "." + content].chosen = id;
    give(std::move(all));
    return "";
}
