#ifndef WIFI_AP_HPP
#define WIFI_AP_HPP

// The goggle's WiFi, as the SYSTEM tab and the Companion's Wi-Fi page see it: off, its own access
// point, or joined to a network that is there already.
//
// fpvOS does the work in /usr/sbin/fpvos-wifi (chip power, driver, channel choice, hostapd or
// wpa_supplicant, DHCP); this only asks it to start, join or stop, on a thread of its own because
// that takes a few seconds, and reads back what it wrote so the menu can say how it went.
//
// What it was last set to is kept (/etc/fpvos/wifi-on), and is so again after a boot: left on, it comes
// back on. A network that is not there then is looked for once, about 20 s, and the WiFi goes off until
// the next boot or until it is asked for. kestrel leaves it running when it exits, so a restart of
// kestrel alone does not drop a phone that is watching.

#include <string>

enum class WifiMode { Off = 0, Ap = 1, Join = 2 };

bool wifi_ap_available();         // the fpvOS script is on this system
bool wifi_can_join();             // and what joining a network needs (an image from before it has not)
WifiMode wifi_mode();             // what is up, or was asked for - what the menu shows
// Tools only (tools/test/hud_shot): what wifi_mode() says, whatever the
// system has; -1 back to the system's.
void wifi_test_force(int mode);
// Tests only: the files and the script under this directory instead of /.
void wifi_test_root(const std::string& dir);
// In the background. Asked for the mode it is in: from the start again, with the network as it is
// kept now.
void wifi_set(WifiMode mode);
WifiMode wifi_kept();             // what a boot starts it with
// What it is set to, for the menu's row and the Companion's page: what is up or being brought up, else
// what a boot will start. After a join or a start that failed the radio is off (wifi_mode() is Off) and
// the next boot tries again: this still says JOIN NETWORK or ACCESS POINT then, so that it is seen and
// can be turned off. wifi_mode() is for what needs the radio up now (the HUD's sign, the QR codes).
WifiMode wifi_setting();
// At kestrel's start: after a boot, as it was left, in the background and `after_ms` later (the video
// first). Nothing where kestrel alone was restarted, or where the menu was quicker.
void wifi_start_kept(int after_ms);
void wifi_wait();                 // tests: until what was asked for is done

// The access point's network (Ap), or the one to join (Join), as kept on the goggle.
struct WifiNetwork {
    std::string ssid, passphrase;
    bool open = false;            // Join only: it has no password
};
WifiNetwork wifi_network(WifiMode which);
bool wifi_keep_network(WifiMode which, const WifiNetwork& n);
// What WPA2 takes: a name of 1-32 bytes without control characters, a password of 8-63 printable
// ASCII ones (as fpvos-wifi checks them again).
bool wifi_ssid_ok(const std::string& s);
bool wifi_passphrase_ok(const std::string& s);

// SSH over a joined network, for one public key and no password; never on the access point.
struct WifiSsh {
    bool on = false;
    std::string key;              // "ssh-ed25519 AAAA...", without the comment after it
};
bool wifi_can_ssh();              // the image's fpvos-wifi knows it
WifiSsh wifi_ssh();
bool wifi_keep_ssh(const WifiSsh& s);
void wifi_ssh_apply();            // in the background: as it is kept now, the network joined left alone
std::string wifi_ssh_address();   // where it answers now ("": nowhere)
// The one key of a .pub file's line, its comment left out; "" when it is not one.
std::string wifi_ssh_key(const std::string& line);

std::string wifi_describe();      // one line for the menu help
std::string wifi_state();         // a few words: "Off", "Joined", "Not joined: wrong password"
bool wifi_busy();                 // starting, joining or stopping
// For the menu's QR codes: the access point's network as a phone camera joins it
// ("WIFI:T:WPA;S:...;P:...;;", "" when joined to another's), and the spectator page's address ("":
// there is none now).
std::string wifi_ap_join_text();
std::string wifi_page_url();
void wifi_set_page_port(int port);   // main(): the web view's (web_port)

#endif
