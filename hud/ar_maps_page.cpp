#include "hud/ar_maps_page.hpp"

#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <vector>

#include "armod/unzip.hpp"
#include "hud/base64.hpp"
#include "third_party/nlohmann/json.hpp"

namespace {
const char* const kUnknown = "the goggles do not know that request";
std::string plain(const std::string& s, size_t most) {
    std::string out;
    for (char c : s) if (c >= 0x20 && c <= 0x7e && out.size() < most) out += c;
    return out;
}
}  // namespace

bool ArMapsPage::text(const std::string& which, std::string* out) {
    out->clear();
    const std::shared_ptr<const armod::Library> all = mods ? mods() : nullptr;
    if (!which.empty()) {
        std::istringstream in(which);
        std::string mod, content, id, more;
        std::getline(in, mod, '/');
        std::getline(in, content, '/');
        std::getline(in, id, '/');
        if (std::getline(in, more)) return false;
        const armod::Mod* m = all ? all->find(mod) : nullptr;
        if (!m || !m->pkg || !m->pkg->m.map(content)) return false;
        if (!id.empty()) *out = armod::json_lines(maps_.file(mod, content, id));
        else {
            const auto j = nlohmann::json::parse(m->pkg->m.content_text, nullptr, false);
            if (j.is_array())
                for (const auto& e : j)   // (the first of the id: what is read of two)
                    if (out->empty() && e.is_object() && e.contains("id") && e["id"] == content && e.contains("kind") && e["kind"] == "map") *out = armod::json_lines(e.dump());
        }
        return !out->empty();
    }
    *out += "most: " + std::to_string(armod::MapFile::kMostBytes) + "\n";
    const auto kept = maps_.all();
    if (!all) return true;
    for (const armod::Mod& m : all->mods()) {
        if (!m.pkg || !m.ok() || all->find(m.id) != &m || m.pkg->m.engine == "program") continue;
        if (!m.pkg->m.content.empty()) *out += "mod." + m.id + ": " + plain(m.pkg->m.name, 40) + "\n";
        for (const armod::ContentMap& c : m.pkg->m.content) {
            const std::string is = m.id + "." + c.id;
            *out += "takes." + is + ": " + plain(c.name, 24) + "\n";
            const ArMaps::Kind* k = ArMaps::of(kept.get(), m.id, c.id);
            if (!k) continue;
            for (const ArMaps::One& one : k->maps) {
                *out += "map." + is + "." + one.id + ": " + std::to_string(one.things) + " " + one.mark + "\n";
                *out += "name." + is + "." + one.id + ": " + plain(one.name, 40) + "\n";
                if (!one.map) *out += "why." + is + "." + one.id + ": " + plain(one.problem, 80) + "\n";
            }
            if (!k->chosen.empty()) *out += "now." + is + ": " + k->chosen + "\n";
        }
    }
    return true;
}

std::string ArMapsPage::change(const std::string& what, const std::string& body) {
    std::istringstream in(what);
    std::vector<std::string> w;
    for (std::string s; w.size() < 7 && in >> s;) w.push_back(s);
    if (w.empty() || w.size() > 5) return kUnknown;
    if (const std::string why = busy ? busy() : ""; !why.empty()) return why;
    const auto no = [&](const char* why) { next_ = 0; file_.clear(); return std::string(why); };
    if (w[0] == "begin" && w.size() == 3) {
        char* end = nullptr;
        const unsigned long long size = std::strtoull(w[1].c_str(), &end, 10);
        if (*end || w[2].size() != 8 || w[2].find_first_not_of("0123456789abcdef") != std::string::npos) return no(kUnknown);
        if (!size || size > armod::MapFile::kMostBytes) return no("the map is too large (64 KB at the most)");
        file_.clear();
        size_ = (size_t)size;
        crc_ = (uint32_t)std::strtoul(w[2].c_str(), nullptr, 16);
        next_ = 1;
        return "";
    }
    if (w[0] == "part" && w.size() == 2) {
        if (!next_ || w[1] != std::to_string(next_)) return no("the parts did not come in order: send it again");
        if (!unbase64(body, &file_) || file_.size() > size_) return no("a part was not as it was sent: send it again");
        next_++;
        return "";
    }
    std::string wrong;
    if (w[0] == "choose" && w.size() == 4) wrong = maps_.choose(w[1], w[2], w[3] == "none" ? "" : w[3]);
    else if ((w[0] == "save" && (w.size() == 5 || (w.size() == 4 && w[3] == "new"))) || (w[0] == "delete" && w.size() == 5)) {
        const bool fresh = w.size() == 4, save = w[0] == "save";
        if (!fresh) {
            const auto all = maps_.all();
            const ArMaps::Kind* k = ArMaps::of(all.get(), w[1], w[2]);
            const ArMaps::One* m = k ? k->find(w[3]) : nullptr;
            if (!m) return no("that map is not on the goggles");
            if (m->mark != w[4]) return no("it has changed on the goggles: read the list again");
        }
        if (save) {
            if (!next_ || file_.size() != size_ || armod::crc32((const uint8_t*)file_.data(), file_.size()) != crc_) return no("the map did not come whole: send it again");
            std::string to;
            wrong = maps_.put(w[1], w[2], fresh ? "" : w[3], file_, &to);
            no("");
            if (wrong.empty() && fresh) {
                const auto all = maps_.all();
                const ArMaps::Kind* k = ArMaps::of(all.get(), w[1], w[2]);
                if (k && k->maps.size() == 1) wrong = maps_.choose(w[1], w[2], to);
            }
        } else wrong = maps_.remove(w[1], w[2], w[3]);
    } else return kUnknown;
    if (!wrong.empty()) return wrong.substr(0, 63);
    if (changed) changed();
    return "";
}
