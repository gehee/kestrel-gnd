#include "hal/wifi_ap.hpp"
#include "kestrel_gnd_features.h"
#include "base/shell.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <thread>

static std::string s_root;                                   // tests: the files' own place
static std::string script() { return s_root + "/usr/sbin/fpvos-wifi"; }
static std::string ssh_file() { return s_root + "/etc/fpvos/wifi-ssh"; }     // ON=1, KEY=
static std::string network_file(WifiMode m) {                // SSID=, PASSPHRASE=, and OPEN=1 to join
    return s_root + (m == WifiMode::Join ? "/etc/fpvos/wifi-join" : "/etc/fpvos/wifi-ap");
}
static std::string ap_state() { return s_root + "/run/fpvos-wifi/state"; }   // "channel N" while the AP is up
// "joining", "joined ADDRESS", or why it is not (fpvos-wifi's join_failed).
static std::string join_state() { return s_root + "/run/fpvos-wifi/join"; }

static std::mutex s_run;                 // one start/join/stop at a time, in order
static std::atomic<int> s_busy{0};       // those not yet finished
static std::atomic<int> s_asked{0};      // counts them: only the latest matters
static std::atomic<int> s_want{0};       // what was last asked for, a WifiMode

// A build without KESTREL_WIFI has none, whatever the system has.
bool wifi_ap_available() { return KESTREL_WIFI && access(script().c_str(), X_OK) == 0; }
bool wifi_can_join() { return wifi_ap_available() && access((s_root + "/usr/sbin/wpa_supplicant").c_str(), X_OK) == 0; }

static std::atomic<int> s_test_force{-1};
void wifi_test_force(int mode) { s_test_force = mode; }
void wifi_test_root(const std::string& dir) { s_root = dir; s_want = 0; s_asked = 0; }

static std::string first_line(const std::string& path) {
    std::ifstream f(path);
    std::string line;
    std::getline(f, line);
    return line;
}

bool wifi_busy() { return s_busy.load() > 0; }

WifiMode wifi_mode() {
    if (s_test_force >= 0) return WifiMode(s_test_force.load());
    if (wifi_busy()) return WifiMode(s_want.load());
    // fpvos-wifi writes these while it is up; /run is cleared at boot.
    if (!first_line(ap_state()).empty()) return WifiMode::Ap;
    return first_line(join_state()).rfind("join", 0) == 0 ? WifiMode::Join : WifiMode::Off;
}

static void run(const char* what) {
    const std::string cmd = script() + " " + what + " >>" + s_root + "/var/log/fpvos-wifi.log 2>&1";
    if (run_shell(cmd.c_str()) != 0)
        printf("wifi: '%s %s' failed, see /var/log/fpvos-wifi.log\n", script().c_str(), what);
}

static void keep_mode(WifiMode mode);
static std::mutex s_keep;                // what is kept for the next boot: one writer at a time

// One at a time from here on, the latest asked for last. `kept`: it is also what the next boot
// starts with (wifi_set) - written here, on this thread and never on the caller's (a file written
// and synced on the card can take tens of ms, and the menu's caller holds what each frame needs),
// first, before the wait for a start or a join still running, so that it is on the card at once.
static void begin(WifiMode mode, int mine, bool kept = false) {
    s_want = int(mode);
    s_busy++;
    std::thread([mode, mine, kept] {
        if (kept) {
            std::lock_guard<std::mutex> lk(s_keep);
            if (s_asked.load() == mine) keep_mode(mode);   // asked again since: that one's is kept
        }
        std::lock_guard<std::mutex> lk(s_run);
        // Asked again while waiting: only the latest request matters.
        if (s_asked.load() == mine) {
            // (an access point that is up stays as it is when started again)
            if (mode != WifiMode::Join) run("stop");
            if (mode == WifiMode::Ap) run("start");
            if (mode == WifiMode::Join) run("join");
        }
        s_busy--;
    }).detach();
}

static std::atomic<int> s_ssh_busy{0}, s_kept_waits{0};
void wifi_wait() { while (s_kept_waits.load() || wifi_busy() || s_ssh_busy.load()) std::this_thread::sleep_for(std::chrono::milliseconds(5)); }

static std::string read_key(const std::string& path, const char* key) {
    std::ifstream f(path);
    std::string line, k = std::string(key) + "=";
    while (std::getline(f, line))
        if (line.compare(0, k.size(), k) == 0) return line.substr(k.size());
    return "";
}

bool wifi_ssid_ok(const std::string& s) {
    return !s.empty() && s.size() <= 32 && std::none_of(s.begin(), s.end(), [](unsigned char c) { return c < 0x20 || c == 0x7f; });
}
bool wifi_passphrase_ok(const std::string& s) {
    return s.size() >= 8 && s.size() <= 63 && std::all_of(s.begin(), s.end(), [](unsigned char c) { return c >= 0x20 && c <= 0x7e; });
}

WifiNetwork wifi_network(WifiMode which) {
    const std::string f = network_file(which);
    return { read_key(f, "SSID"), read_key(f, "PASSPHRASE"), which == WifiMode::Join && read_key(f, "OPEN") == "1" };
}

// Written beside it and renamed over it, readable by root alone from the start.
static bool keep(const std::string& path, const std::string& text) {
    const std::string tmp = path + ".new";
    mkdir((s_root + "/etc/fpvos").c_str(), 0755);
    unlink(tmp.c_str());
    const int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0) return false;
    const bool whole = write(fd, text.data(), text.size()) == ssize_t(text.size()) && fsync(fd) == 0;
    if (close(fd) != 0 || !whole || rename(tmp.c_str(), path.c_str()) != 0) { unlink(tmp.c_str()); return false; }
    return true;
}

static std::string on_file() { return s_root + "/etc/fpvos/wifi-on"; }      // MODE=ap or join; not there: off
WifiMode wifi_kept() {
    const std::string m = read_key(on_file(), "MODE");
    return m == "ap" ? WifiMode::Ap : m == "join" ? WifiMode::Join : WifiMode::Off;
}
WifiMode wifi_setting() {
    if (s_test_force >= 0) return WifiMode(s_test_force.load());
    const WifiMode up = wifi_mode();
    if (up != WifiMode::Off || wifi_busy()) return up;
    const WifiMode kept = wifi_kept();
    return kept == WifiMode::Join && !wifi_can_join() ? WifiMode::Off : kept;   // (an image that cannot join: no such choice)
}
static void keep_mode(WifiMode mode) {
    if (mode == wifi_kept()) return;
    const bool kept = mode == WifiMode::Off ? unlink(on_file().c_str()) == 0 : keep(on_file(), mode == WifiMode::Ap ? "MODE=ap\n" : "MODE=join\n");
    if (!kept) printf("wifi: could not keep it for the next boot\n");
}
void wifi_set(WifiMode mode) {
    if (!wifi_ap_available()) return;
    begin(mode, ++s_asked, true);
}
void wifi_start_kept(int after_ms) {
    // /run is empty after a boot: anything there, up or failed, is of this one.
    if (!wifi_ap_available() || wifi_kept() == WifiMode::Off || !first_line(ap_state()).empty() || !first_line(join_state()).empty()) return;
    s_kept_waits++;
    std::thread([after_ms] {
        std::this_thread::sleep_for(std::chrono::milliseconds(after_ms));
        int none = 0;
        const WifiMode mode = wifi_kept();
        if (mode != WifiMode::Off && s_asked.compare_exchange_strong(none, 1)) {
            printf("wifi: left on - %s\n", mode == WifiMode::Ap ? "starting the access point" : "joining the network");
            begin(mode, 1);
        }
        s_kept_waits--;
    }).detach();
}
bool wifi_keep_network(WifiMode which, const WifiNetwork& n) {
    return keep(network_file(which), "SSID=" + n.ssid + "\nPASSPHRASE=" + n.passphrase + "\n" + (n.open ? "OPEN=1\n" : ""));
}

bool wifi_can_ssh() {
    if (!wifi_can_join() || access((s_root + "/usr/sbin/dropbear").c_str(), X_OK) != 0) return false;
    std::ifstream f(script());
    std::string line;
    while (std::getline(f, line)) if (line.rfind("SSH=", 0) == 0) return true;
    return false;
}
WifiSsh wifi_ssh() { return { read_key(ssh_file(), "ON") == "1", read_key(ssh_file(), "KEY") }; }
bool wifi_keep_ssh(const WifiSsh& s) { return keep(ssh_file(), (s.on ? "ON=1\nKEY=" : "KEY=") + s.key + "\n"); }
void wifi_ssh_apply() {
    if (!wifi_can_ssh()) return;
    s_ssh_busy++;
    std::thread([] {
        { std::lock_guard<std::mutex> lk(s_run); run("ssh"); }
        s_ssh_busy--;
    }).detach();
}
std::string wifi_ssh_address() { return first_line(s_root + "/run/fpvos-wifi/ssh"); }

std::string wifi_ssh_key(const std::string& line) {
    const size_t from = line.find_first_not_of(' '), gap = from == std::string::npos ? from : line.find(' ', from);
    if (gap == std::string::npos) return "";
    const std::string type = line.substr(from, gap - from);
    if (type != "ssh-ed25519" && type != "ssh-rsa" && type != "ecdsa-sha2-nistp256" && type != "ecdsa-sha2-nistp384" && type != "ecdsa-sha2-nistp521") return "";
    const std::string blob = line.substr(gap + 1, line.find(' ', gap + 1) - (gap + 1));
    if (blob.size() < 60 || blob.size() % 4 != 0) return "";
    // What is in it begins with its type again, the length before it: a key cut short at the front, or another's.
    std::string head;
    unsigned bits = 0; int n = 0;
    for (size_t i = 0; i < blob.size(); ++i) {
        const char c = blob[i];
        const int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
        if (v < 0) { if (c != '=' || blob.find_first_not_of('=', i) != std::string::npos || blob.size() - i > 2) return ""; break; }
        bits = bits << 6 | unsigned(v); n += 6;
        if (n >= 8) { n -= 8; head += char(bits >> n & 0xff); }
    }
    if (type == "ssh-ed25519" && head.size() != 51) return "";
    const std::string want = std::string({0, 0, 0, char(type.size())}) + type;
    return head.compare(0, want.size(), want) == 0 ? type + " " + blob : "";
}

// The Wi-Fi QR format's special characters, backslash-escaped.
static std::string wifi_escape(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '\\' || c == ';' || c == ',' || c == ':' || c == '"') o += '\\';
        o += c;
    }
    return o;
}

std::string wifi_ap_join_text() {
    const WifiNetwork n = wifi_network(WifiMode::Ap);
    if (n.ssid.empty() || wifi_mode() == WifiMode::Join) return "";
    // fpvos-wifi runs WPA2-PSK; with no passphrase it would be an open network.
    if (n.passphrase.empty()) return "WIFI:T:nopass;S:" + wifi_escape(n.ssid) + ";;";
    return "WIFI:T:WPA;S:" + wifi_escape(n.ssid) + ";P:" + wifi_escape(n.passphrase) + ";;";
}

// The address the joined network gave ("": not joined).
static std::string joined_address() {
    const std::string s = first_line(join_state());
    return s.rfind("joined ", 0) == 0 ? s.substr(7) : "";
}
// Joined, and the network is there now (wpa_supplicant looks for it while it is not).
static bool link_up() { return first_line(s_root + "/sys/class/net/wlan0/operstate") == "up"; }

// The page's address: fpvos-wifi's fixed one, or the one given; and its port (web_port).
static std::atomic<int> g_page_port{80};
void wifi_set_page_port(int port) { g_page_port = port; }
std::string wifi_page_url() {
    const std::string at = wifi_mode() == WifiMode::Join ? joined_address() : "192.168.4.1";
    if (at.empty()) return "";
    const int port = g_page_port.load();
    return "http://" + at + (port == 80 ? "" : ":" + std::to_string(port));
}

static const char* why_not(const std::string& word) {
    if (word == "no-name") return "no network chosen";
    if (word == "no-password") return "no password given";
    if (word == "wrong-password") return "wrong password";
    if (word == "not-found") return "network not found";
    if (word == "no-address") return "the network gave no address";
    if (word == "usb-address") return "its addresses are the USB link's (192.168.3.x)";
    return "the WiFi did not start";
}

std::string wifi_state() {
    const WifiMode want = WifiMode(s_want.load());
    if (wifi_busy()) return want == WifiMode::Off ? "Stopping" : want == WifiMode::Join ? "Joining" : "Starting";
    const std::string ap = first_line(ap_state()), joined = first_line(join_state());
    if (!ap.empty()) return "On, " + ap;
    if (joined.rfind("joined ", 0) == 0) return link_up() ? "Joined" : "Lost the network, looking for it";
    if (joined == "joining") return "Joining";
    if (!joined.empty()) return std::string("Not joined: ") + why_not(joined);
    return want == WifiMode::Off ? "Off" : "Could not start";
}

std::string wifi_describe() {
    if (!wifi_ap_available()) return "This system has no WiFi support.";
    const WifiMode mode = wifi_mode();
    if (wifi_busy())
        return mode == WifiMode::Off ? "Stopping..." : mode == WifiMode::Join
            ? "Joining " + wifi_network(mode).ssid + "..." : "Starting the access point...";
    if (mode == WifiMode::Ap) {
        const WifiNetwork n = wifi_network(mode);
        return "Network " + n.ssid + "   Password " + n.passphrase + "   (" + first_line(ap_state()) +
               "). Watch the video at " + wifi_page_url();
    }
    const std::string joined = first_line(join_state());
    if (mode == WifiMode::Join) {
        const std::string url = wifi_page_url();
        return wifi_state() + ": " + wifi_network(mode).ssid + (url.empty() || !link_up() ? "" : ". Watch the video at " + url);
    }
    if (joined == "no-name" || joined == "no-password")
        return "No network to join is set yet. Set it in fpvOS Companion: Configuration, Wi-Fi.";
    if (!joined.empty()) return "Could not join " + wifi_network(WifiMode::Join).ssid + ": " + why_not(joined) + ".";
    if (s_want.load() != 0) return "Could not start - see /var/log/fpvos-wifi.log.";
    return wifi_can_join() ? "Access point: the goggles' own network, for spectators. Join network: the one set in fpvOS Companion."
                           : "Wifi access point for spectators";
}
