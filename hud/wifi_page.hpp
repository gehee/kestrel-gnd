#pragma once
// The goggle's WiFi as the fpvOS Companion's Wi-Fi page has it: ui/remote_config's page "wifi", its
// lines as hud/ar_settings.hpp describes them, and two more kinds of setting:
//
//   item.KEY: G text                a line of text. Its value, here and in a request, is "=" and the text
//                                   with all but letters, digits and -._ as %XX (so that spaces at its ends
//                                   and any language's letters come through; "=" alone: none)
//   item.KEY: G secret              the same, but its value here is only "set" or "none": a password is
//                                   never sent out
//   length.KEY: 8,63                how long it may be, bytes
//   again: 2                        something is under way: read the page again in so many seconds
//
// A request is taken whole: the networks' names and passwords are kept, then the WiFi goes to the mode
// asked for, or starts again if the network it is using was changed. SSH over a joined network is
// opened or closed without leaving it.
#include <functional>
#include <string>

#include "hal/wifi_ap.hpp"
#include "ui/remote_config.hpp"

class WifiPage : public kestrel_ui::remote_config::Page {
public:
    std::function<bool()> armed;   // the aircraft is: nothing is changed then

    std::string id() const override { return "wifi"; }
    std::string text() override;
    Check check(const std::string& key, const std::string& value, std::string& error) override;
    bool take(const std::string& key, const std::string& value) override;
    std::string done() override;

private:
    void begin();
    bool begun_ = false;           // a request's settings are being taken
    int mode_ = -1;                // -1: not asked for
    WifiNetwork ap_, join_;
    WifiSsh ssh_;
};

namespace wifi_text {
std::string encode(const std::string& s);
bool decode(const std::string& s, std::string* out);
}
