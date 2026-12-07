#include "analog/analog_system.hpp"

#include "base/shell.hpp"

#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cctype>
#include <cstdio>
#include <fstream>
#include <regex>
#include <sstream>

namespace analog {
namespace {

std::string read_file(const std::string& path) {
    std::ifstream f(path);
    if (!f) return std::string();
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}
std::string trim(std::string s) {
    while (!s.empty() && std::isspace((unsigned char)s.back())) s.pop_back();
    size_t i = 0;
    while (i < s.size() && std::isspace((unsigned char)s[i])) i++;
    return s.substr(i);
}
bool write_file(const std::string& path, const std::string& v) {
    FILE* f = fopen(path.c_str(), "w");
    if (!f) return false;
    // An empty value is written as a newline: writing nothing to a sysfs file
    // leaves it as it is.
    const std::string out = v.empty() ? std::string("\n") : v;
    const bool ok = fwrite(out.data(), 1, out.size(), f) == out.size();
    return fclose(f) == 0 && ok;
}
bool exists(const std::string& p) { struct stat st; return stat(p.c_str(), &st) == 0; }

// All whitespace out and the "freq" list emptied: what must not change.
std::string flat(const std::string& s) {
    std::string t;
    for (char c : s) if (!std::isspace((unsigned char)c)) t += c;
    return std::regex_replace(t, std::regex("\"freq\":\\[[0-9,]*\\]"), "\"freq\":[]");
}

void save_and_set_governors(SystemState& st, const SystemPaths& p) {
    if (st.governors.empty()) {
        DIR* d = opendir(p.cpufreq.c_str());
        if (d) {
            while (dirent* e = readdir(d)) {
                if (std::string(e->d_name).rfind("policy", 0) != 0) continue;
                const std::string g = p.cpufreq + "/" + e->d_name + "/scaling_governor";
                if (exists(g)) st.governors.emplace_back(g, trim(read_file(g)));
            }
            closedir(d);
        }
    }
    for (auto& g : st.governors) write_file(g.first, "performance");
}

// The radio's USB interrupts (8000 a second) to core 3, the memory card, 2D
// engine and video codec to core 1: core 0 belongs to the receiver's tracking
// thread (AnalogAscention measured twice the dropped blocks with a recording's
// interrupts on core 0).
void save_and_move_irqs(SystemState& st, const SystemPaths& p) {
    if (st.irqs.empty()) {
        std::ifstream f(p.interrupts);
        std::string line;
        while (std::getline(f, line)) {
            const size_t colon = line.find(':');
            if (colon == std::string::npos) continue;
            const std::string irq = trim(line.substr(0, colon));
            if (irq.empty() || !std::isdigit((unsigned char)irq[0])) continue;
            const char* mask = nullptr;
            if (line.find("ehci_hcd:usb1") != std::string::npos || line.find("dwc3") != std::string::npos) mask = "8";
            else for (const char* n : {"dw-mci", "rga2", "rkvenc", "rkvdec", "vepu", "vdpu"})
                if (line.find(n) != std::string::npos) { mask = "2"; break; }
            if (!mask) continue;
            const std::string a = p.irq_dir + "/" + irq + "/smp_affinity";
            if (!exists(a)) continue;
            st.irqs.emplace_back(a, trim(read_file(a)) + " " + mask);
        }
    }
    for (auto& i : st.irqs) write_file(i.first, i.second.substr(i.second.find(' ') + 1));
}

void restore_cpu(SystemState& st) {
    for (auto& i : st.irqs) write_file(i.first, i.second.substr(0, i.second.find(' ')));
    for (auto& g : st.governors) write_file(g.first, g.second);
    st.irqs.clear();
    st.governors.clear();
}

void restore_fwpath(SystemState& st, const SystemPaths& p) {
    if (st.fwpath_saved) write_file(p.fw_path, st.fwpath);
    st.fwpath_saved = false;
}

}  // namespace

bool installed(const SystemPaths& p) {
    return exists(p.firmware_dir + "/" + p.image) && exists(p.hd_config) && access(p.bringup.c_str(), X_OK) == 0;
}

std::string make_radio_config(const std::string& src, const std::string& dst, int start_khz) {
    const std::string s = read_file(src);
    if (s.empty()) return src + " could not be read";
    const std::regex key("\"freq\"\\s*:");
    const auto n = std::distance(std::sregex_iterator(s.begin(), s.end(), key), std::sregex_iterator());
    if (n == 0) return src + " has no \"freq\" list";
    if (n > 1) return src + " has more than one \"freq\"";
    std::smatch m;
    if (!std::regex_search(s, m, std::regex("\"freq\"\\s*:\\s*\\[[\\s0-9,]*\\]")))
        return src + ": \"freq\" is not a list of numbers";
    const std::string out = m.prefix().str() + "\"freq\": [" + std::to_string(start_khz) + "]" + m.suffix().str();
    if (flat(s) != flat(out)) return "made from " + src + ", but it differs from it in more than the channel list";
    if (out.size() > 16384) return "made from " + src + ", but larger than 16 KiB";
    const std::string tmp = dst + ".tmp";
    {
        std::ofstream f(tmp);
        if (!(f << out)) return "could not write " + tmp;
    }
    if (rename(tmp.c_str(), dst.c_str()) != 0) return "could not write " + dst;
    return std::string();
}

std::string enter(SystemState& st, int start_khz, const SystemPaths& p) {
    if (!installed(p)) return "the analog radio image is not installed";
    mkdir(p.state_dir.c_str(), 0755);
    const std::string why = make_radio_config(p.hd_config, p.state_dir + "/" + p.config_name, start_khz);
    if (!why.empty()) return "radio config: " + why;
    // The firmware loader looks in its one extra directory first, then in
    // /lib/firmware: the config made now is found there, the image in
    // /lib/firmware.
    if (!st.fwpath_saved) { st.fwpath = trim(read_file(p.fw_path)); st.fwpath_saved = true; }
    write_file(p.fw_path, p.state_dir);
    const std::string cmd = "BB_FW=" + p.image + " BB_CFG=" + p.config_name + " " + p.bringup +
                            " < /dev/null > " + p.radio_log + " 2>&1";
    const int rc = run_shell(cmd.c_str());
    if (rc != 0 || trim(read_file(p.fw_name)) != p.image) {
        const std::string r = "the radio did not come up with " + p.image + " (see " + p.radio_log + ")";
        leave(st, p);
        return r;
    }
    save_and_set_governors(st, p);
    save_and_move_irqs(st, p);
    return std::string();
}

std::string leave(SystemState& st, const SystemPaths& p) {
    restore_cpu(st);
    restore_fwpath(st, p);
    unlink((p.state_dir + "/" + p.config_name).c_str());
    const std::string cmd = p.bringup + " < /dev/null > " + p.radio_log + " 2>&1";
    if (run_shell(cmd.c_str()) != 0) return "the radio did not come back with its normal firmware (see " + p.radio_log + ")";
    return std::string();
}

}  // namespace analog
