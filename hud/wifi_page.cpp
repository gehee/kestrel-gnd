#include "hud/wifi_page.hpp"

#include <cctype>
#include <cstdio>

namespace wifi_text {
std::string encode(const std::string& s) {
    std::string o = "=";
    for (unsigned char c : s) {
        if ((c < 0x80 && std::isalnum(c)) || c == '-' || c == '.' || c == '_') { o += char(c); continue; }
        char x[4];
        std::snprintf(x, sizeof x, "%%%02X", c);
        o += x;
    }
    return o;
}
bool decode(const std::string& s, std::string* out) {
    auto hex = [](unsigned char c) { return std::isdigit(c) ? c - '0' : std::isxdigit(c) ? std::tolower(c) - 'a' + 10 : -1; };
    out->clear();
    if (s.empty() || s[0] != '=') return false;
    for (size_t i = 1; i < s.size(); ++i) {
        if (s[i] != '%') { *out += s[i]; continue; }
        if (i + 2 >= s.size() || hex(s[i + 1]) < 0 || hex(s[i + 2]) < 0) return false;
        *out += char(hex(s[i + 1]) * 16 + hex(s[i + 2]));
        i += 2;
    }
    return true;
}
}  // namespace wifi_text

namespace {
constexpr const char *kMode = "wifi_mode", *kJoinName = "wifi_join_name", *kJoinOpen = "wifi_join_open", *kJoinPass = "wifi_join_pass",
                     *kApName = "wifi_ap_name", *kApPass = "wifi_ap_pass", *kSsh = "wifi_ssh", *kSshKey = "wifi_ssh_key";

void line(std::string& t, const std::string& key, const std::string& value) { t += key + ": " + value + "\n"; }
void item(std::string& t, const char* key, const char* group_kind, const std::string& value, const char* def, const char* label, const char* help) {
    line(t, std::string("item.") + key, group_kind);
    line(t, key, value);
    line(t, std::string("default.") + key, def);
    line(t, std::string("label.") + key, label);
    line(t, std::string("help.") + key, help);
}
}  // namespace

std::string WifiPage::text() {
    std::string t;
    const WifiNetwork ap = wifi_network(WifiMode::Ap), join = wifi_network(WifiMode::Join);
    // Mode is what it is set to: after a join that failed the radio is off and the next boot tries again,
    // and the Companion sends only what was changed - it could not turn off a mode shown as Off.
    const WifiMode mode = wifi_setting();
    const std::string url = wifi_mode() == WifiMode::Off || wifi_busy() ? "" : wifi_page_url();
    line(t, "group.wifi", "Wi-Fi");
    line(t, "about.wifi", "Plug an antenna into the goggles' Wi-Fi connector first. It sends on 2.4 GHz, as many radio controls do: "
                          "range-test yours with the Wi-Fi on before you fly.");
    line(t, "facts.wifi", "State=" + wifi_state() + (url.empty() ? "" : "|Video and recordings=" + url) +
                          (wifi_ssh_address().empty() ? "" : "|SSH=ssh root@" + wifi_ssh_address()));
    if (wifi_busy()) line(t, "again", "2");
    item(t, kMode, "wifi choice", std::to_string(int(mode)), "0", "Mode",
         "Kept when the goggles are switched off: left on, it is on again. It can also be changed on the goggles: SYSTEM, WiFi.");
    line(t, std::string("choices.") + kMode, std::string("0=Off|1=Own network") + (wifi_can_join() ? "|2=Join a network" : ""));
    if (wifi_can_join()) {
        line(t, "group.join", "Network to join");
        line(t, "about.join", "A phone's hotspot or a router, on 2.4 GHz. Everyone on that network can watch your video and open or delete your "
                              "recordings, so join only one you trust. The goggles do not use its internet.");
        item(t, kJoinName, "join text", wifi_text::encode(join.ssid), "=", "Network name", "Exactly as it is written, capitals too.");
        line(t, std::string("length.") + kJoinName, "0,32");
        item(t, kJoinPass, "join secret", join.passphrase.empty() ? "none" : "set", "none", "Password",
             "8 to 63 characters. It is kept on the goggles and never shown.");
        line(t, std::string("length.") + kJoinPass, "8,63");
        item(t, kJoinOpen, "join switch", join.open ? "on" : "off", "off", "Open network",
             "On only for a network that has no password. Anyone nearby can get into one.");
    }
    line(t, "group.ap", "The goggles' own network");
    line(t, "about.ap", "What a phone joins to watch your video, with the mode Own network.");
    item(t, kApName, "ap text", wifi_text::encode(ap.ssid), "=", "Network name", "Left empty, the goggles choose one: fpvOS and four characters.");
    line(t, std::string("length.") + kApName, "0,32");
    item(t, kApPass, "ap secret", ap.passphrase.empty() ? "none" : "set", "none", "Password",
         "8 to 63 characters. Unless you set your own it is 12345678, which everyone knows.");
    line(t, std::string("length.") + kApPass, "8,63");
    if (wifi_can_ssh()) {
        const WifiSsh ssh = wifi_ssh();
        line(t, "group.ssh", "Advanced: SSH over Wi-Fi");
        line(t, "about.ssh", "For developers: full control of the goggles from a computer on the network they joined. Only with your own "
                             "key, never with a password, and never on the goggles' own network.");
        item(t, kSsh, "ssh switch", ssh.on ? "on" : "off", "off", "SSH over Wi-Fi", "It stays on from one flight to the next, whenever a network is joined.");
        item(t, kSshKey, "ssh text", wifi_text::encode(ssh.key), "=", "Your public key",
             "The one line in the file whose name ends in .pub, such as ~/.ssh/id_ed25519.pub. Whoever has the private key to it gets in.");
        line(t, std::string("length.") + kSshKey, "0,1100");
    }
    return t;
}

WifiPage::Check WifiPage::check(const std::string& key, const std::string& value, std::string& error) {
    const bool name = key == kJoinName || key == kApName, pass = key == kJoinPass || key == kApPass;
    const bool ssh = key == kSsh || key == kSshKey;
    if (!name && !pass && !ssh && key != kMode && key != kJoinOpen) return Check::NotMine;
    auto bad = [&](const char* why) { error = why; return Check::Bad; };   // (never with what was sent)
    if (armed && armed()) return bad("not while the aircraft is armed");
    if (!wifi_can_join() && (key == kJoinName || key == kJoinPass || key == kJoinOpen || (key == kMode && value == "2")))
        return bad("this fpvOS cannot join a network: update the goggles");
    if (ssh && !wifi_can_ssh()) return bad("this fpvOS has no SSH over Wi-Fi: update the goggles");
    if (value == "default") return Check::Ok;
    if (key == kSsh) return value == "on" || value == "off" ? Check::Ok : bad("SSH over Wi-Fi is on or off");
    if (key == kMode) return value == "0" || value == "1" || value == "2" ? Check::Ok : bad("no such Wi-Fi mode");
    if (key == kJoinOpen) return value == "on" || value == "off" ? Check::Ok : bad("Open network is on or off");
    std::string s;
    if (!wifi_text::decode(value, &s)) return bad("the text did not arrive whole");
    if (s.empty()) return Check::Ok;
    if (key == kSshKey) return !wifi_ssh_key(s).empty() ? Check::Ok : bad("that is not a public key (the line in the .pub file)");
    if (name) return wifi_ssid_ok(s) ? Check::Ok : bad("a network name is 1 to 32 bytes long");
    return wifi_passphrase_ok(s) ? Check::Ok : bad("a password is 8 to 63 plain characters");
}

void WifiPage::begin() {
    if (begun_) return;
    begun_ = true;
    mode_ = -1;
    ap_ = wifi_network(WifiMode::Ap);
    join_ = wifi_network(WifiMode::Join);
    ssh_ = wifi_ssh();
}

bool WifiPage::take(const std::string& key, const std::string& value) {
    begin();
    std::string s;
    if (value != "default") wifi_text::decode(value, &s);
    if (key == kMode) mode_ = value == "default" ? 0 : std::stoi(value);
    else if (key == kJoinOpen) join_.open = value == "on";
    else if (key == kJoinName) join_.ssid = s;
    else if (key == kJoinPass) join_.passphrase = s;
    else if (key == kApName) ap_.ssid = s;
    else if (key == kApPass) ap_.passphrase = s;
    else if (key == kSsh) ssh_.on = value == "on";
    else if (key == kSshKey) ssh_.key = wifi_ssh_key(s);
    return true;
}

std::string WifiPage::done() {
    if (!begun_) return "";
    begun_ = false;
    const WifiMode now = wifi_setting(), to = mode_ < 0 ? now : WifiMode(mode_);
    if (to == WifiMode::Join && join_.ssid.empty()) return "give the name of the network to join first";
    if (to == WifiMode::Join && !join_.open && join_.passphrase.empty()) return "give the network's password first";
    if (ssh_.on && ssh_.key.empty()) return "SSH over Wi-Fi needs your public key first";
    auto keep = [](WifiMode which, const WifiNetwork& n, bool* changed) {
        const WifiNetwork was = wifi_network(which);
        *changed = was.ssid != n.ssid || was.passphrase != n.passphrase || was.open != n.open;
        return !*changed || wifi_keep_network(which, n);
    };
    bool ap = false, join = false;
    if (!keep(WifiMode::Ap, ap_, &ap) || !keep(WifiMode::Join, join_, &join)) return "it could not be written on the goggles";
    const WifiSsh was = wifi_ssh();
    const bool ssh = was.on != ssh_.on || was.key != ssh_.key;
    if (ssh && !wifi_keep_ssh(ssh_)) return "it could not be written on the goggles";
    // A mode asked for is started even if it is the one it is in: it may have failed.
    if (mode_ >= 0 || (to == WifiMode::Ap && ap) || (to == WifiMode::Join && join)) wifi_set(to);   // (and SSH with it)
    else if (ssh) wifi_ssh_apply();
    ap_ = join_ = {};
    return "";
}
