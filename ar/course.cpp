#include "ar/course.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>

namespace ar {

bool read_marker(const char* line, MarkerGeo* m) {
    return std::sscanf(line, "# marker %d %lf %lf %lf %lf %lf %lf %lf %lf", &m->id, &m->size, &m->lat, &m->lon, &m->height, &m->q.w, &m->q.x, &m->q.y, &m->q.z) == 9 &&
           m->size > 0.02 && m->size < 10 && std::fabs(m->lat) <= 90 && std::fabs(m->lon) <= 180 && std::isfinite(m->height) && sane(m->q);
}

namespace {
std::string gate_line(const Gate& g) {
    char s[160];
    int n = std::snprintf(s, sizeof(s), "%.8f %.8f %.1f %.1f %.1f", g.lat, g.lon, g.height, g.heading, g.size);
    if (g.over > 0 && n > 0 && n < (int)sizeof(s)) std::snprintf(s + n, sizeof(s) - n, " %.2f", g.over);
    return s;
}
}  // namespace

bool same_gates(const std::vector<Gate>& a, const std::vector<Gate>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); i++)
        if (gate_line(a[i]) != gate_line(b[i])) return false;
    return true;
}

bool load_course(const std::string& path, std::vector<Gate>* gates, std::vector<MarkerGeo>* markers) {
    gates->clear();
    if (markers) markers->clear();
    FILE* f = std::fopen(path.c_str(), "r");
    if (!f) return false;
    char line[256];
    while (std::fgets(line, sizeof(line), f) && (int)gates->size() < kMaxGates) {
        MarkerGeo m;
        if (markers && markers->size() < 16 && read_marker(line, &m)) markers->push_back(m);
        if (char* hash = std::strchr(line, '#')) *hash = 0;
        Gate g;
        const int n = std::sscanf(line, "%lf %lf %lf %lf %lf %lf", &g.lat, &g.lon, &g.height, &g.heading, &g.size, &g.over);
        if (n < 4) continue;
        if (n < 5 || g.size <= 0) g.size = 6;
        if (n < 6 || !(g.over > 0 && g.over < 200)) g.over = 0;
        // A file is anybody's: nothing that is not a number ("nan", "inf": no comparison refuses those), and
        // no gate the Companion's way in (Library::put) would not take either.
        if (!std::isfinite(g.lat) || !std::isfinite(g.lon) || !std::isfinite(g.height) || !std::isfinite(g.heading) || !std::isfinite(g.size)) continue;
        if (g.lat < -90 || g.lat > 90 || g.lon < -180 || g.lon > 180) continue;
        if (g.size < 1 || g.size > 100 || g.height < -500 || g.height + g.size / 2 > kMaxGateTopM + 0.05 || std::fabs(g.heading) > 720) continue;
        gates->push_back(g);
    }
    std::fclose(f);
    return true;
}

bool save_course(const std::string& path, const std::vector<Gate>& gates, const std::string& header,
                 const std::vector<MarkerGeo>& markers) {
    const std::string tmp = path + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "w");
    if (!f) return false;
    std::fputs(header.c_str(), f);
    for (const MarkerGeo& m : markers)
        std::fprintf(f, "# marker %d %.4f %.8f %.8f %.3f %.6f %.6f %.6f %.6f\n", m.id, m.size, m.lat, m.lon, m.height, m.q.w, m.q.x, m.q.y, m.q.z);
    std::fprintf(f, "# lat lon height heading size, and over the ground (degrees, metres)\n");
    for (const Gate& g : gates) std::fprintf(f, "%s\n", gate_line(g).c_str());
    const bool ok = std::fflush(f) == 0 && fsync(fileno(f)) == 0;
    std::fclose(f);
    if (!ok) { std::remove(tmp.c_str()); return false; }
    return std::rename(tmp.c_str(), path.c_str()) == 0;
}

GateNed to_ned(const Geo& geo, const Gate& g) {
    GateNed n;
    n.c = geo.to_ned(g.lat, g.lon, std::max(g.height, min_gate_centre(g.size)));
    n.heading = g.heading;
    n.size = g.size;
    n.over = g.over;
    return n;
}

Gate to_gate(const Geo& geo, const GateNed& n) {
    Gate g;
    geo.to_latlon(n.c, &g.lat, &g.lon);
    g.height = std::isfinite(n.stand) ? -n.stand : -n.c.z;
    g.over = n.over;
    g.heading = n.heading;
    g.size = n.size;
    return g;
}

bool drop_gate(const Pose& pose, double dist_m, double size_m, int n_gates, GateNed* out, const char** why, const GroundPlane& ground) {
    if (n_gates >= kMaxGates) { *why = "course full"; return false; }
    if (!pose.pos) { *why = "no GPS"; return false; }
    // Here (0 m) needs no heading: the gate faces the way the aircraft is going (the course
    // turns it along itself when finished). Ahead needs north to know where ahead is.
    Vec3 dir{ 1, 0, 0 };
    if (pose.att && pose.north) {
        const Vec3 fw = pose.forward();
        const double h = std::hypot(fw.x, fw.y);
        if (h < 0.3) { *why = "camera straight up or down"; return false; }
        dir = { fw.x / h, fw.y / h, 0 };
    } else if (dist_m > 0) {
        *why = "no heading";
        return false;
    } else if (std::hypot(pose.v.x, pose.v.y) > 1.0) {
        const double h = std::hypot(pose.v.x, pose.v.y);
        dir = { pose.v.x / h, pose.v.y / h, 0 };
    }
    const Vec3 at{ pose.p.x + dir.x * dist_m, pose.p.y + dir.y * dist_m, 0 };
    double height = std::max(-pose.p.z, min_gate_centre(size_m));
    out->over = 0;
    if (ground.has(at)) {
        out->over = std::max(ground.at(at) - pose.p.z, min_gate_centre(size_m));
        height = out->over - ground.at(at);
    }
    if (height + size_m / 2 > kMaxGateTopM) { *why = "above 120 m"; return false; }
    double hd = std::atan2(dir.y, dir.x) / kDeg;
    if (hd < 0) hd += 360;
    out->c = { at.x, at.y, -height };
    out->stand = -height;
    out->heading = hd;
    out->size = size_m;
    return true;
}

}  // namespace ar
