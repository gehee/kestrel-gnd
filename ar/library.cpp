#include "ar/library.hpp"

#include "ar/race.hpp"

#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <utility>

namespace ar {

namespace {
constexpr const char* kPrefix = "course-";

// The comment lines a course file starts with: its name and when it was recorded.
void read_header(const std::string& path, std::string* name, int64_t* recorded, double* best = nullptr) {
    FILE* f = std::fopen(path.c_str(), "r");
    if (!f) return;
    char line[256];
    while (std::fgets(line, sizeof(line), f)) {
        if (line[0] != '#') break;
        char* v = line + 1;
        while (*v == ' ') v++;
        if (!std::strncmp(v, "name ", 5)) {
            std::string s = v + 5;
            while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
            *name = s;
        } else if (!std::strncmp(v, "recorded ", 9)) {
            *recorded = std::strtoll(v + 9, nullptr, 10);
        } else if (best && !std::strncmp(v, "best ", 5)) {
            const double b = std::strtod(v + 5, nullptr);
            if (b >= Race::kMinLapS && b < 36000) *best = b;   // (shorter: kept before laps had a least time)
        }
    }
    std::fclose(f);
}

// A comment line of the file that is the library's own to write, or ar/course's.
bool ours(const std::string& line) {
    for (const char* k : { "# name ", "# recorded ", "# best ", "# marker ", "# lat lon height heading size" })
        if (line.compare(0, std::strlen(k), k) == 0) return true;
    return false;
}

constexpr size_t kLineMax = 250;   // (load_course reads 255 at a time)
constexpr int kExtraMax = 8;

// The comment lines before the first gate that somebody else wrote, whole: kept as they are.
std::string others(const std::string& text) {
    std::istringstream in(text);
    std::string line, out;
    int n = 0;
    while (std::getline(in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.empty()) continue;
        if (line[0] != '#') break;
        const bool plain = std::all_of(line.begin(), line.end(), [](unsigned char c) { return c >= 0x20 && c <= 0x7e; });
        if (ours(line) || !plain || line.size() > kLineMax || n >= kExtraMax) continue;
        out += line + "\n";
        n++;
    }
    return out;
}

std::string header_of(const std::string& name, int64_t recorded, double best_s, const std::string& more) {
    char at[96];
    std::string h = "# name " + name + "\n";
    std::snprintf(at, sizeof(at), "# recorded %lld\n", (long long)recorded);
    h += at;
    if (best_s > 0) { std::snprintf(at, sizeof(at), "# best %.3f\n", best_s); h += at; }
    return h + more;
}

int number_of(const std::string& id) {
    if (id.compare(0, std::strlen(kPrefix), kPrefix) != 0) return 0;
    return std::atoi(id.c_str() + std::strlen(kPrefix));
}
}  // namespace

double distance_m(double lat0, double lon0, double lat1, double lon1) {
    const double r = 6371000.0, p0 = lat0 * kDeg, p1 = lat1 * kDeg;
    const double dp = (lat1 - lat0) * kDeg, dl = (lon1 - lon0) * kDeg;
    const double a = std::sin(dp / 2) * std::sin(dp / 2) + std::cos(p0) * std::cos(p1) * std::sin(dl / 2) * std::sin(dl / 2);
    return 2 * r * std::atan2(std::sqrt(a), std::sqrt(1 - a));
}

CourseInfo describe(const std::vector<Gate>& gates) {
    CourseInfo c;
    c.gates = (int)gates.size();
    if (gates.empty()) return c;
    for (const Gate& g : gates) { c.lat += g.lat; c.lon += g.lon; }
    c.lat /= gates.size();
    c.lon /= gates.size();
    if (gates.size() > 1)
        for (size_t i = 0; i < gates.size(); i++) {
            const Gate& a = gates[i];
            const Gate& b = gates[(i + 1) % gates.size()];
            c.length_m += std::hypot(distance_m(a.lat, a.lon, b.lat, b.lon), b.height - a.height);
        }
    return c;
}

std::vector<CourseInfo> Library::list() const {
    std::vector<CourseInfo> out;
    DIR* d = opendir(dir_.c_str());
    if (!d) return out;
    while (dirent* e = readdir(d)) {
        const std::string f = e->d_name;
        if (f.size() < 5 || f.compare(f.size() - 4, 4, ".txt") != 0 || f[0] == '.') continue;
        const std::string id = f.substr(0, f.size() - 4);
        std::vector<Gate> g;
        if (!load_course(path(id), &g) || g.empty()) continue;
        CourseInfo c = describe(g);
        c.id = id;
        c.name = id;
        read_header(path(id), &c.name, &c.recorded, &c.best_s);
        out.push_back(c);
    }
    closedir(d);
    std::sort(out.begin(), out.end(), [](const CourseInfo& a, const CourseInfo& b) { return number_of(a.id) < number_of(b.id); });
    return out;
}

std::vector<CourseInfo> Library::nearby(double lat, double lon, double radius_m) const {
    std::vector<CourseInfo> out;
    for (CourseInfo c : list()) {
        c.dist_m = distance_m(lat, lon, c.lat, c.lon);
        if (c.dist_m <= radius_m) out.push_back(c);
    }
    std::sort(out.begin(), out.end(), [](const CourseInfo& a, const CourseInfo& b) { return a.dist_m < b.dist_m; });
    return out;
}

bool Library::find(const std::string& id, CourseInfo* info) const {
    for (const CourseInfo& c : list())
        if (c.id == id) { *info = c; return true; }
    return false;
}

bool Library::load(const std::string& id, std::vector<Gate>* gates, std::vector<MarkerGeo>* markers) const {
    if (id.empty() || id.find('/') != std::string::npos) return false;
    return load_course(path(id), gates, markers) && !gates->empty();
}

std::string Library::add(const std::vector<Gate>& gates, int64_t now_s, const std::vector<MarkerGeo>& markers) {
    if (gates.empty()) return "";
    mkdir(dir_.c_str(), 0755);
    int n = 0;
    for (const CourseInfo& c : list()) n = std::max(n, number_of(c.id));
    const std::string id = kPrefix + std::to_string(n + 1);
    char header[96];
    std::snprintf(header, sizeof(header), "# name COURSE %d\n# recorded %lld\n", n + 1, (long long)now_s);
    if (!save_course(path(id), gates, header, markers)) return "";
    return id;
}

bool Library::remove(const std::string& id) {
    if (id.empty() || id.find('/') != std::string::npos) return false;
    return std::remove(path(id).c_str()) == 0;
}

bool Library::set_best(const std::string& id, double best_s) {
    std::vector<Gate> g;
    std::vector<MarkerGeo> m;
    if (best_s < Race::kMinLapS || !load(id, &g, &m)) return false;
    std::string name = id;
    int64_t recorded = 0;
    read_header(path(id), &name, &recorded);
    return save_course(path(id), g, header_of(name, recorded, best_s, others(file(id))), m);
}

bool Library::id_ok(const std::string& id) {
    return !id.empty() && id.size() <= 48 && std::all_of(id.begin(), id.end(), [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
    });
}

std::string Library::file(const std::string& id) const {
    if (!id_ok(id)) return "";
    FILE* f = std::fopen(path(id).c_str(), "r");
    if (!f) return "";
    std::string text(65536, 0);
    text.resize(std::fread(&text[0], 1, text.size(), f));
    const bool whole = std::fgetc(f) == EOF;
    std::fclose(f);
    return whole ? text : "";
}

std::string Library::mark(const std::string& text) {
    uint32_t h = 2166136261u;   // FNV-1a
    for (unsigned char c : text) h = (h ^ c) * 16777619u;
    char s[9];
    std::snprintf(s, sizeof(s), "%08x", h);
    return s;
}

std::string Library::put(const std::string& id, const std::string& text, int64_t now_s, std::string* made) {
    std::string was;
    if (!id.empty() && (was = file(id)).empty()) return "that course is not on the goggles";
    std::vector<Gate> gates;
    std::vector<MarkerGeo> markers;
    std::string name;
    int64_t recorded = 0;
    std::istringstream in(text);
    std::string line;
    for (int n = 1; std::getline(in, line); n++) {
        const std::string at = "line " + std::to_string(n);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.size() > kLineMax) return at + " is too long";
        for (unsigned char c : line) if (c < 0x20 || c > 0x7e) return at + " is not plain text";
        if (line.empty()) continue;
        if (line[0] == '#') {
            MarkerGeo m;
            if (!line.compare(0, 7, "# name ")) {
                const size_t a = line.find_first_not_of(' ', 7);
                if (a != std::string::npos) name = line.substr(a, 24);
            } else if (!line.compare(0, 11, "# recorded ")) {
                recorded = std::strtoll(line.c_str() + 11, nullptr, 10);
            } else if (!line.compare(0, 9, "# marker ")) {
                if (markers.size() >= 16 || !read_marker(line.c_str(), &m)) return at + " is not a marker the goggles take";
                markers.push_back(m);
            }
            continue;
        }
        double v[6] = { 0, 0, 0, 0, 6, 0 };
        std::istringstream words(line);
        int k = 0;
        bool ok = true;
        for (std::string w; ok && words >> w; k++) {
            char* end = nullptr;
            ok = k < 6 && w.find_first_not_of("+-.0123456789eE") == std::string::npos;
            if (!ok) break;
            v[k] = std::strtod(w.c_str(), &end);
            ok = !*end && std::isfinite(v[k]);
        }
        ok = ok && k >= 4;
        if (!ok) return at + " is not a gate";
        if (std::fabs(v[0]) > 90 || std::fabs(v[1]) > 180) return at + ": no such place";
        if (v[4] < 1 || v[4] > 100) return at + ": a gate is 1 to 100 m across";
        if (v[2] < -500 || v[2] + v[4] / 2 > kMaxGateTopM + 0.05) return at + ": its top is over 120 m, or it is too low";
        if (std::fabs(v[3]) > 720 || v[5] < 0 || v[5] >= 200) return at + " is not a gate";
        if ((int)gates.size() >= kMaxGates) return "more than 32 gates";
        Gate g;
        g.lat = v[0]; g.lon = v[1]; g.height = v[2]; g.heading = std::fmod(std::fmod(v[3], 360) + 360, 360); g.size = v[4]; g.over = v[5];
        gates.push_back(g);
    }
    if (gates.empty()) return "no gates in it";
    // Far apart: a wrong number, and the goggles place gates on a flat map around the first fix.
    for (const Gate& g : gates)
        if (distance_m(gates[0].lat, gates[0].lon, g.lat, g.lon) > 20000) return "gates more than 20 km apart";
    if (recorded <= 0 || recorded > 99999999999LL) recorded = now_s;
    std::string to = id;
    double best = 0;
    if (id.empty()) {
        mkdir(dir_.c_str(), 0755);
        const std::vector<CourseInfo> all = list();
        if ((int)all.size() >= kMost) return "200 courses are kept: delete one first";
        int n = 0;
        for (const CourseInfo& c : all) n = std::max(n, number_of(c.id));
        // (a file with no gates is not listed, and not written over)
        do { to = kPrefix + std::to_string(++n); } while (!access(path(to).c_str(), F_OK));
        if (name.empty()) name = "COURSE " + std::to_string(n);
    } else {
        std::vector<Gate> old;
        std::string old_name = id;
        int64_t old_recorded = 0;
        double old_best = 0;
        read_header(path(id), &old_name, &old_recorded, &old_best);
        if (name.empty()) name = old_name;
        if (load(id, &old) && same_gates(old, gates)) best = old_best;
    }
    if (!save_course(path(to), gates, header_of(name, recorded, best, others(text)), markers)) return "it could not be written on the goggles";
    if (made) *made = to;
    return "";
}

bool Library::import(const std::string& old_file, int64_t now_s) {
    if (!list().empty()) return false;
    std::vector<Gate> g;
    if (!load_course(old_file, &g) || g.empty()) return false;
    return !add(g, now_s).empty();
}

}  // namespace ar
