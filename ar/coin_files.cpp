// The coins' files (ar/games.hpp's CoinFiles).
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ar/games.hpp"

namespace ar {

namespace {
std::vector<std::string> names(const std::string& dir) {
    std::vector<std::string> v;
    DIR* d = opendir(dir.c_str());
    if (!d) return v;
    while (dirent* e = readdir(d)) {
        const std::string n = e->d_name;
        if (n.size() > 4 && n.compare(n.size() - 4, 4, ".txt") == 0) v.push_back(n);
    }
    closedir(d);
    return v;
}

bool read_coins(const std::string& path, CoinRun::Kept* k) {
    FILE* f = std::fopen(path.c_str(), "r");
    if (!f) return false;
    *k = CoinRun::Kept();
    bool place = false;
    char l[128];
    while (std::fgets(l, sizeof(l), f)) {
        double a, b, c;
        if (std::sscanf(l, "pilot %lf %lf", &a, &b) == 2) {
            place = std::isfinite(a + b) && std::fabs(a) <= 90 && std::fabs(b) <= 180;
            k->lat = a;
            k->lon = b;
        } else if (std::sscanf(l, "best %lf", &a) == 1) {
            k->best_s = std::isfinite(a) && a > 0 ? a : 0;
        } else if (std::sscanf(l, "%lf %lf %lf", &a, &b, &c) == 3) {
            const Vec3 p{ a, b, -c };
            // (one put where none would be now: too low, or kilometres off)
            if (!finite(p) || c < Field::kClearM || std::hypot(a, b) > 5000 || k->coins.size() >= CoinRun::kCoins) { place = false; break; }
            k->coins.push_back(p);
        }
    }
    std::fclose(f);
    return place && k->coins.size() == CoinRun::kCoins;
}
}  // namespace

std::string CoinFiles::find(double lat, double lon) const {
    std::string best;
    double best_m = kSamePlaceM;
    Geo g;
    g.set_origin(lat, lon);
    for (const std::string& n : names(dir_)) {
        CoinRun::Kept k;
        if (!read_coins(dir_ + "/" + n, &k)) continue;
        const double m = norm(g.to_ned(k.lat, k.lon, 0));
        if (m <= best_m) { best_m = m; best = dir_ + "/" + n; }
    }
    return best;
}

bool CoinFiles::load(double lat, double lon, CoinRun::Kept* k) const {
    const std::string p = find(lat, lon);
    return !p.empty() && read_coins(p, k);
}

bool CoinFiles::save(const CoinRun::Kept& k, int64_t now_s) const {
    mkdir(dir_.c_str(), 0755);
    std::string p = find(k.lat, k.lon);
    if (p.empty()) p = dir_ + "/" + std::to_string((long long)now_s) + ".txt";
    const std::string tmp = p + ".new";
    FILE* f = std::fopen(tmp.c_str(), "w");
    if (!f) return false;
    std::fprintf(f, "# Coin Run's coins (ar/games): metres north and east of the take-off, and up\n");
    std::fprintf(f, "pilot %.7f %.7f\nbest %.2f\n", k.lat, k.lon, k.best_s);
    for (const Vec3& c : k.coins) std::fprintf(f, "%.1f %.1f %.1f\n", c.x, c.y, -c.z);
    bool ok = !std::ferror(f) && std::fflush(f) == 0 && fsync(fileno(f)) == 0;
    ok = std::fclose(f) == 0 && ok;
    if (!ok || std::rename(tmp.c_str(), p.c_str()) != 0) {
        std::remove(tmp.c_str());
        return false;
    }
    std::vector<std::pair<time_t, std::string>> all;   // the oldest go
    for (const std::string& n : names(dir_)) {
        struct stat st {};
        if (stat((dir_ + "/" + n).c_str(), &st) == 0 && dir_ + "/" + n != p) all.push_back({ st.st_mtime, n });
    }
    std::sort(all.begin(), all.end());
    for (size_t i = 0; i + kKeep <= all.size(); i++) std::remove((dir_ + "/" + all[i].second).c_str());
    return true;
}

}  // namespace ar
