// The goggle's WiFi (hal/wifi_ap) and the Companion's Wi-Fi page (hud/wifi_page), over a made-up
// system: its own directory with a stand-in for fpvOS's script.
//   wifi_page_test --text    the page's text: the Companion's tests are fed it
//                            (its test/fixtures/wifi-page.txt)
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

#include "hud/wifi_page.hpp"
#include "kestrel_gnd_features.h"

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
using Check = kestrel_ui::remote_config::Page::Check;

static std::string root;
static void write(const std::string& at, const std::string& text) { std::ofstream(root + at) << text; }
static std::string read(const std::string& at) {
    std::ifstream f(root + at);
    std::ostringstream s; s << f.rdbuf();
    return s.str();
}
static std::map<std::string, std::string> lines(const std::string& text) {
    std::map<std::string, std::string> m;
    std::istringstream in(text);
    std::string l;
    while (std::getline(in, l)) {
        const size_t c = l.find(": ");
        CHECK(c != std::string::npos && l.size() < 600);
        for (unsigned char x : l) CHECK(x >= 0x20 && x <= 0x7e);
        if (c != std::string::npos) CHECK(m.emplace(l.substr(0, c), l.substr(c + 2)).second);   // each once
    }
    return m;
}

int main(int argc, char** argv) {
    char tmp[] = "/tmp/wifi_page_XXXXXX";
    root = mkdtemp(tmp);
    for (const char* d : {"/usr", "/usr/sbin", "/etc", "/run", "/run/fpvos-wifi", "/var", "/var/log", "/sys", "/sys/class", "/sys/class/net", "/sys/class/net/wlan0"})
        mkdir((root + d).c_str(), 0755);
    wifi_test_root(root);
    WifiPage page;
    std::string why;
#if KESTREL_WIFI
    CHECK(!wifi_ap_available() && wifi_mode() == WifiMode::Off);
    // The script: says what it was told, and leaves behind what the real one would.
    write("/usr/sbin/fpvos-wifi",
          "#!/bin/sh\necho $1 >> " + root + "/told\nR=" + root + "/run/fpvos-wifi\nrm -f $R/state $R/join\ncase $1 in\n"
          "start) echo 'channel 6' > $R/state;;\njoin) cat " + root + "/outcome > $R/join;;\nssh) echo joined 10.1.2.3 > $R/join;;\nesac\n");
    chmod((root + "/usr/sbin/fpvos-wifi").c_str(), 0755);
    write("/outcome", "joined 10.1.2.3\n");
    write("/sys/class/net/wlan0/operstate", "up\n");

    // An image from before joining: the access point alone.
    CHECK(wifi_ap_available() && !wifi_can_join());
    auto m = lines(page.text());
    CHECK(m["choices.wifi_mode"] == "0=Off|1=Own network" && !m.count("item.wifi_join_name"));
    CHECK(page.check("wifi_mode", "2", why) == Check::Bad && page.check("wifi_join_name", "=x", why) == Check::Bad && why.size() < 64);

    write("/usr/sbin/wpa_supplicant", "");
    chmod((root + "/usr/sbin/wpa_supplicant").c_str(), 0755);
    CHECK(wifi_can_join());
    auto send = [&](std::initializer_list<std::pair<const char*, std::string>> c) {
        for (const auto& [k, v] : c) CHECK(page.check(k, v, why) == Check::Ok);
        for (const auto& [k, v] : c) CHECK(page.take(k, v));
        const std::string r = page.done();
        wifi_wait();
        return r;
    };
    auto refused = [&](const char* k, const std::string& v) { why.clear(); return page.check(k, v, why) == Check::Bad && !why.empty() && why.size() < 64; };
    auto told = [&] { const std::string t = read("/told"); unlink((root + "/told").c_str()); return t; };

    // Every setting described, at its default, and its default taken.
    m = lines(page.text());
    int items = 0;
    for (const auto& [key, v] : m) {
        if (key.rfind("item.", 0) != 0) continue;
        items++;
        const std::string k = key.substr(5), group = v.substr(0, v.find(' '));
        CHECK(m.count("group." + group) && m[k] == m["default." + k] && !m["label." + k].empty() && m["help." + k].size() > 20);
        CHECK(page.check(k, "default", why) == Check::Ok);
    }
    CHECK(items == 6 && m["facts.wifi"] == "State=Off" && !m.count("again"));
    CHECK(page.check("ar_x", "1", why) == Check::NotMine && page.check("wifi", "1", why) == Check::NotMine);

    // What cannot be: refused, and never said back.
    CHECK(refused("wifi_mode", "3") && refused("wifi_mode", "") && refused("wifi_join_open", "1"));
    CHECK(refused("wifi_join_name", "Field") && refused("wifi_join_name", wifi_text::encode(std::string(33, 'x'))) && refused("wifi_join_name", "=a%0Ab") &&
          refused("wifi_join_name", "=a%4") && refused("wifi_join_name", "=a%zz"));
    CHECK(refused("wifi_join_pass", "=seven77") && refused("wifi_join_pass", wifi_text::encode(std::string(64, 'x'))) && refused("wifi_ap_pass", "=p%C3%A4ssword"));
    CHECK(refused("wifi_join_pass", "=hunter2") && why.find("hunter2") == std::string::npos);

    // Text, any of it, there and back.
    for (const std::string& s : {std::string("G\xc3\xb6gg \"x\" `id` $(id) \\ %41 "), std::string(" lead"), std::string("default"), std::string("a=b:c|d#")}) {
        std::string back;
        CHECK(wifi_text::decode(wifi_text::encode(s), &back) && back == s);
        CHECK(send({{"wifi_join_name", wifi_text::encode(s)}}).empty() && wifi_network(WifiMode::Join).ssid == s);
        CHECK(lines(page.text())["wifi_join_name"] == wifi_text::encode(s));
    }
    CHECK(told().empty());   // the WiFi is off: nothing to start again

    // Joining needs a name, and a password or the word that there is none; a request refused keeps nothing.
    CHECK(send({{"wifi_join_name", "default"}}).empty());
    CHECK(!send({{"wifi_mode", "2"}}).empty() && !send({{"wifi_mode", "2"}, {"wifi_join_name", "=Field"}}).empty());
    CHECK(wifi_network(WifiMode::Join).ssid.empty() && told().empty() && wifi_mode() == WifiMode::Off);

    const std::string password = " made up: one#";
    CHECK(send({{"wifi_mode", "2"}, {"wifi_join_name", "=Field"}, {"wifi_join_pass", wifi_text::encode(password)}}).empty());
    CHECK(told() == "join\n" && wifi_mode() == WifiMode::Join && wifi_state() == "Joined" && wifi_page_url() == "http://10.1.2.3");
    CHECK(wifi_ap_join_text().empty());
    CHECK(read("/etc/fpvos/wifi-join") == "SSID=Field\nPASSPHRASE=" + password + "\n");
    struct stat st{};
    CHECK(stat((root + "/etc/fpvos/wifi-join").c_str(), &st) == 0 && (st.st_mode & 0777) == 0600);
    std::string t = page.text();
    m = lines(t);
    CHECK(m["wifi_mode"] == "2" && m["wifi_join_pass"] == "set" && t.find("made up") == std::string::npos && t.find("made%20up") == std::string::npos);
    CHECK(m["facts.wifi"] == "State=Joined|Video and recordings=http://10.1.2.3");
    CHECK(wifi_describe().find("made up") == std::string::npos && wifi_describe().find("http://10.1.2.3") != std::string::npos);
    wifi_set_page_port(8080);
    CHECK(wifi_page_url() == "http://10.1.2.3:8080");
    wifi_set_page_port(80);

    // Lost and looked for; its name changed: joined again; the access point's changed: not touched.
    write("/sys/class/net/wlan0/operstate", "down\n");
    CHECK(wifi_mode() == WifiMode::Join && wifi_state().rfind("Lost", 0) == 0);
    write("/sys/class/net/wlan0/operstate", "up\n");
    CHECK(send({{"wifi_ap_name", "=Mine"}}).empty() && told().empty());
    CHECK(send({{"wifi_join_name", "=Other"}}).empty() && told() == "join\n");

    // Each way it can fail: off, and said. It is still set to join - the next boot tries again - and the row
    // and the page say so, with why it is not joined; nothing that needs the radio up is shown.
    for (const char* w : {"no-name", "no-password", "wrong-password", "not-found", "no-address", "usb-address", "no-radio"}) {
        write("/outcome", std::string(w) + "\n");
        CHECK(send({{"wifi_mode", "2"}}).empty() && wifi_mode() == WifiMode::Off && wifi_state().rfind("Not joined: ", 0) == 0);
        CHECK(wifi_kept() == WifiMode::Join && wifi_setting() == WifiMode::Join);
        m = lines(page.text());
        CHECK(!wifi_describe().empty() && m["wifi_mode"] == "2" && m["facts.wifi"].rfind("State=Not joined: ", 0) == 0 && m["facts.wifi"].find("http") == std::string::npos);
    }
    told();
    // The network was not found (at the field): the Companion, which sends only what it changed, turns it off -
    // nothing is kept for the next boot - and a boot after that starts nothing.
    write("/outcome", "not-found\n");
    CHECK(send({{"wifi_mode", "2"}}).empty() && told() == "join\n" && lines(page.text())["wifi_mode"] == "2" && wifi_describe() == "Could not join Other: network not found.");
    CHECK(access((root + "/etc/fpvos/wifi-on").c_str(), F_OK) == 0);
    CHECK(send({{"wifi_mode", "0"}}).empty() && told() == "stop\n" && access((root + "/etc/fpvos/wifi-on").c_str(), F_OK) != 0);
    CHECK(wifi_kept() == WifiMode::Off && wifi_setting() == WifiMode::Off && lines(page.text())["wifi_mode"] == "0");
    // Set to join and not joined, another name given without the mode: joined with it (it may be the right one now).
    CHECK(send({{"wifi_mode", "2"}}).empty() && told() == "join\n" && wifi_setting() == WifiMode::Join);
    write("/outcome", "joined 10.1.2.3\n");
    CHECK(send({{"wifi_join_name", "=Third"}}).empty() && told() == "join\n" && wifi_mode() == WifiMode::Join);
    CHECK(send({{"wifi_join_name", "=Other"}, {"wifi_mode", "0"}}).empty() && told() == "stop\n" && wifi_setting() == WifiMode::Off);

    // The access point: its own name and password, started again when they change; and off.
    CHECK(send({{"wifi_mode", "1"}, {"wifi_ap_pass", "=another1"}}).empty() && told() == "stop\nstart\n" && wifi_mode() == WifiMode::Ap);
    CHECK(wifi_ap_join_text() == "WIFI:T:WPA;S:Mine;P:another1;;" && wifi_page_url() == "http://192.168.4.1" && wifi_state() == "On, channel 6");
    CHECK(send({{"wifi_ap_name", "=Yours"}}).empty() && told() == "stop\nstart\n");
    CHECK(send({{"wifi_mode", "default"}}).empty() && told() == "stop\n" && wifi_mode() == WifiMode::Off && wifi_state() == "Off");

    // An open network; and nothing while armed.
    write("/outcome", "joined 10.1.2.3\n");
    CHECK(send({{"wifi_mode", "2"}, {"wifi_join_open", "on"}, {"wifi_join_pass", "default"}}).empty() && wifi_mode() == WifiMode::Join);
    CHECK(read("/etc/fpvos/wifi-join") == "SSID=Other\nPASSPHRASE=\nOPEN=1\n");
    page.armed = [] { return true; };
    CHECK(refused("wifi_mode", "0") && refused("wifi_join_name", "=x"));
    page.armed = nullptr;

    // SSH over a joined network: only where the image has it.
    CHECK(!wifi_can_ssh() && !lines(page.text()).count("item.wifi_ssh") && refused("wifi_ssh", "on"));
    write("/usr/sbin/dropbear", "");
    chmod((root + "/usr/sbin/dropbear").c_str(), 0755);
    std::ofstream(root + "/usr/sbin/fpvos-wifi", std::ios::app) << "SSH=/etc/fpvos/wifi-ssh\n";
    CHECK(wifi_can_ssh());
    // Made up: 0 0 0 11 "ssh-ed25519" 0 0 0 32 and 32 bytes of nothing.
    const std::string key = "ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIA" + std::string(42, 'A');
    CHECK(wifi_ssh_key(key) == key && wifi_ssh_key(key + " someone@somewhere") == key && wifi_ssh_key("  " + key) == key);
    for (const std::string& k : {std::string(), std::string("ssh-ed25519"), std::string("ssh-ed25519 "), key.substr(0, key.size() - 4), "command=\"x\" " + key,
                                 "ssh-rsa" + key.substr(11), key.substr(0, 40) + "$(id)" + key.substr(45), std::string("-----BEGIN OPENSSH PRIVATE KEY-----"),
                                 key.substr(0, 12) + "BBBB" + key.substr(16)})
        CHECK(wifi_ssh_key(k).empty() && (k.empty() || refused("wifi_ssh_key", wifi_text::encode(k))));
    told();
    CHECK(!send({{"wifi_ssh", "on"}}).empty() && !wifi_ssh().on && told().empty());   // no key yet
    CHECK(send({{"wifi_ssh", "on"}, {"wifi_ssh_key", wifi_text::encode(key + " someone@somewhere")}}).empty() && told() == "ssh\n");   // not joined anew
    CHECK(read("/etc/fpvos/wifi-ssh") == "ON=1\nKEY=" + key + "\n");
    write("/run/fpvos-wifi/ssh", "10.1.2.3\n");
    m = lines(page.text());
    CHECK(m["wifi_ssh"] == "on" && m["wifi_ssh_key"] == wifi_text::encode(key) && m["facts.wifi"].find("|SSH=ssh root@10.1.2.3") != std::string::npos);
    CHECK(send({{"wifi_mode", "2"}, {"wifi_ssh", "off"}}).empty() && told() == "join\n" && !wifi_ssh().on && wifi_ssh().key == key);
    CHECK(!send({{"wifi_ssh", "on"}, {"wifi_ssh_key", "default"}}).empty() && wifi_ssh().key == key);
    CHECK(send({{"wifi_ssh_key", "default"}}).empty() && wifi_ssh().key.empty());
    unlink((root + "/run/fpvos-wifi/ssh").c_str());

    // Asked twice at once: the last one stands.
    wifi_set(WifiMode::Ap); wifi_set(WifiMode::Off); wifi_wait();
    CHECK(wifi_mode() == WifiMode::Off);
    // And it is the last one that is kept for the next boot, whichever way round (it is written behind the
    // caller's back, each time).
    CHECK(wifi_kept() == WifiMode::Off);
    for (int k = 0; k < 20; k++) {
        wifi_set(WifiMode::Off); wifi_set(WifiMode::Ap); wifi_wait();
        CHECK(wifi_kept() == WifiMode::Ap && wifi_mode() == WifiMode::Ap);
        wifi_set(WifiMode::Ap); wifi_set(WifiMode::Join); wifi_set(WifiMode::Off); wifi_wait();
        CHECK(wifi_kept() == WifiMode::Off && wifi_mode() == WifiMode::Off && access((root + "/etc/fpvos/wifi-on.new").c_str(), F_OK) != 0);
    }
    told();

    // Left on, it is on again after a boot (/run empty); a restart of kestrel alone starts nothing.
    auto boot = [&](bool run_too) {
        if (run_too) for (const char* f : {"/run/fpvos-wifi/state", "/run/fpvos-wifi/join"}) unlink((root + f).c_str());
        wifi_test_root(root); told();
        wifi_start_kept(20);
    };
    CHECK(wifi_kept() == WifiMode::Off);
    boot(true); wifi_wait();
    CHECK(told().empty() && wifi_mode() == WifiMode::Off);
    for (const WifiMode m2 : {WifiMode::Join, WifiMode::Ap}) {
        const std::string want = m2 == WifiMode::Join ? "join\n" : "stop\nstart\n";
        wifi_set(m2); wifi_wait();
        CHECK(wifi_kept() == m2 && wifi_mode() == m2);
        boot(true); wifi_wait();
        CHECK(told() == want && wifi_mode() == m2 && wifi_kept() == m2);
        boot(false); wifi_wait();
        CHECK(told().empty() && wifi_mode() == m2);
        boot(true); wifi_set(WifiMode::Off); wifi_wait();   // the menu was quicker
        CHECK(told() == "stop\n" && wifi_mode() == WifiMode::Off && wifi_kept() == WifiMode::Off);
    }
    write("/outcome", "not-found\n");   // the network is not there: off, and looked for again at the next boot
    wifi_set(WifiMode::Join); wifi_wait(); boot(true); wifi_wait();
    CHECK(told() == "join\n" && wifi_mode() == WifiMode::Off && wifi_kept() == WifiMode::Join);
    CHECK(wifi_setting() == WifiMode::Join && lines(page.text())["wifi_mode"] == "2");   // (and shown as set, though the radio is off)
    boot(false); wifi_wait();
    CHECK(told().empty());
    write("/outcome", "joined 10.1.2.3\n");
    write("/etc/fpvos/wifi-on", "MODE=$(id)\n");
    CHECK(wifi_kept() == WifiMode::Off);
    wifi_set(WifiMode::Off); wifi_wait();

    if (argc > 1 && std::string(argv[1]) == "--text") {
        send({{"wifi_join_name", "=Field"}, {"wifi_join_open", "off"}, {"wifi_ap_name", "default"}, {"wifi_ap_pass", "default"}});
        std::fputs(page.text().c_str(), stdout);
    }
#else
    (void)argc; (void)argv;
    CHECK(!wifi_ap_available() && !wifi_can_join());
#endif
    if (std::system(("rm -rf '" + root + "'").c_str()) != 0) fails++;
    std::fprintf(stderr, "wifi_page_test: %d failure(s)\n", fails);
    return fails != 0;
}
