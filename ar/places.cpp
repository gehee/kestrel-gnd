#include "ar/places.hpp"

#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "ar/geom.hpp"

namespace ar {

Places::Place Places::here(double lat, double lon) const {
    std::vector<Place> all;
    if (FILE* f = std::fopen(file_.c_str(), "r")) {
        char l[128];
        Place p;
        while (all.size() < 1000 && std::fgets(l, sizeof(l), f))
            if (std::sscanf(l, "%d %lf %lf", &p.id, &p.lat, &p.lon) == 3 && p.id > 0 && std::fabs(p.lat) <= 90 && std::fabs(p.lon) <= 180) all.push_back(p);
        std::fclose(f);
    }
    Geo g;
    g.set_origin(lat, lon);
    double best = kSamePlaceM;
    Place found;
    int last = 0;
    for (const Place& p : all) {
        last = std::max(last, p.id);
        const double m = norm(g.to_ned(p.lat, p.lon, 0));
        if (m <= best) { best = m; found = p; }
    }
    if (found.id) return found;
    found = { last + 1, lat, lon };
    all.push_back(found);
    if ((int)all.size() > kKeep) all.erase(all.begin(), all.end() - kKeep);
    const std::string tmp = file_ + ".new";
    FILE* f = std::fopen(tmp.c_str(), "w");
    if (!f) return Place();
    for (const Place& p : all) std::fprintf(f, "%d %.7f %.7f\n", p.id, p.lat, p.lon);
    bool ok = std::fflush(f) == 0 && fsync(fileno(f)) == 0;
    ok = std::fclose(f) == 0 && ok;
    if (ok && std::rename(tmp.c_str(), file_.c_str()) == 0) return found;
    std::remove(tmp.c_str());
    return Place();
}

}  // namespace ar
