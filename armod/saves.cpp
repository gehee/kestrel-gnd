#include "armod/saves.hpp"

#include <unistd.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

#include "armod/program.hpp"

namespace armod {

namespace {
bool id_ok(const std::string& s) {
    if (s.empty() || s.size() > 32) return false;
    for (char c : s) if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return false;
    return true;
}
std::string read_whole(const std::string& path) {
    std::error_code ec;
    const auto n = std::filesystem::file_size(path, ec);
    if (ec || n > Saves::kMost) return std::string();
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}
// Whole, or not at all: a battery is pulled a second after the landing.
bool write_whole(const std::string& path, const std::string& text) {
    if (text.empty()) { std::remove(path.c_str()); return true; }
    const std::string tmp = path + ".new";
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) return false;
    bool ok = std::fwrite(text.data(), 1, text.size(), f) == text.size() && std::fflush(f) == 0 && fsync(fileno(f)) == 0;
    ok = std::fclose(f) == 0 && ok;
    if (ok && std::rename(tmp.c_str(), path.c_str()) == 0) return true;
    std::remove(tmp.c_str());
    return false;
}
// A line each: the figure, a space, its name to the end of the line.
std::string best_text(const std::map<std::string, double>& best) {
    std::string s;
    for (const auto& b : best) {
        if (b.first.find('\n') != std::string::npos) continue;
        char v[40];
        std::snprintf(v, sizeof(v), "%.17g ", b.second);
        s += v + b.first + "\n";
    }
    return s;
}
std::map<std::string, double> best_of(const std::string& text) {
    std::map<std::string, double> all;
    for (size_t at = 0; at < text.size() && all.size() < 64;) {
        const size_t end = std::min(text.find('\n', at), text.size());
        const std::string l = text.substr(at, end - at);
        char* p = nullptr;
        const double v = std::strtod(l.c_str(), &p);
        if (p != l.c_str() && *p == ' ' && std::isfinite(v)) all[std::string(p + 1)] = v;
        at = end + 1;
    }
    return all;
}
}  // namespace

Saves& Saves::instance() {
    static Saves* one = new Saves();
    return *one;
}

void Saves::keep_in(const std::string& dir) {
    std::lock_guard<std::mutex> f(files_);
    {
        std::lock_guard<std::mutex> l(mu_);
        if (dir == dir_) return;
    }
    write_all();
    std::lock_guard<std::mutex> l(mu_);
    dir_ = dir;
    place_++;
    for (auto it = all_.begin(); it != all_.end();) it = it->second.changed == it->second.written ? all_.erase(it) : std::next(it);
}

int Saves::place() const {
    std::lock_guard<std::mutex> l(mu_);
    return place_;
}

void Saves::load(const std::string& id) {
    if (!id_ok(id)) return;
    std::lock_guard<std::mutex> f(files_);
    std::string dir;
    {
        std::lock_guard<std::mutex> l(mu_);
        if (dir_.empty() || all_[id].there) return;
        dir = dir_;
    }
    const std::string saved = read_whole(dir + "/" + id + ".json"), best = read_whole(dir + "/" + id + ".best");
    std::lock_guard<std::mutex> l(mu_);
    One& o = all_[id];
    if (!o.changed) o.saved = saved;
    if (!o.changed) o.best = best_of(best);
    o.there = true;
}

Saves::One Saves::get(const std::string& id) const {
    std::lock_guard<std::mutex> l(mu_);
    const auto it = all_.find(id);
    return it == all_.end() ? One() : it->second;
}

void Saves::put_saved(const std::string& id, std::string text) {
    std::lock_guard<std::mutex> l(mu_);
    if (text.size() > kMost || (!all_.count(id) && all_.size() >= 256)) return;
    One& o = all_[id];
    if (o.saved == text) return;
    o.saved = std::move(text);
    o.changed++;
}
void Saves::put_best(const std::string& id, const std::map<std::string, double>& best) {
    std::lock_guard<std::mutex> l(mu_);
    if (!all_.count(id) && all_.size() >= 256) return;
    One& o = all_[id];
    if (o.best == best) return;
    o.best = best;
    o.changed++;
}

bool Saves::waiting() const {
    std::lock_guard<std::mutex> l(mu_);
    if (dir_.empty() || Process::now_ms() - wrote_ < kBetweenMs) return false;
    for (const auto& o : all_) if (o.second.changed != o.second.written) return true;
    return false;
}

void Saves::write() {
    std::lock_guard<std::mutex> f(files_);
    write_all();
}

void Saves::write_all() {
    std::vector<std::pair<std::string, One>> todo;
    std::string dir;
    {
        std::lock_guard<std::mutex> l(mu_);
        if (dir_.empty()) return;
        dir = dir_;
        for (auto& o : all_)
            if (o.second.changed != o.second.written) { todo.push_back(o); o.second.written = o.second.changed; }   // (tried once: a card that cannot be written is not tried every picture)
    }
    std::error_code ec;
    if (todo.empty()) return;
    std::filesystem::create_directories(dir, ec);
    for (const auto& o : todo) {
        if (!id_ok(o.first)) continue;
        const bool saved = write_whole(dir + "/" + o.first + ".json", o.second.saved == "{}" ? "" : o.second.saved), best = write_whole(dir + "/" + o.first + ".best", best_text(o.second.best));
        if (!saved || !best) std::printf("mods: what %s keeps was not written to %s\n", o.first.c_str(), dir.c_str());
    }
    std::lock_guard<std::mutex> l(mu_);
    wrote_ = Process::now_ms();
}

void Saves::forget(const std::string& id) {
    if (!id_ok(id)) return;
    std::lock_guard<std::mutex> f(files_);
    std::lock_guard<std::mutex> l(mu_);
    all_.erase(id);
    if (dir_.empty()) return;
    std::remove((dir_ + "/" + id + ".json").c_str());
    std::remove((dir_ + "/" + id + ".best").c_str());
}

}  // namespace armod
