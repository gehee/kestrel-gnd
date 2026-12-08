#pragma once
// The keys every receiver reads from a terminal and from Linux input devices,
// as the UI's keys: one decoder for the VRX Pro's (app/input.cpp) and the
// AR9311s' (ui_lvgl/input.cpp).
#include "ui/model.hpp"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

namespace kestrel_ui {
// A key, and whether it is a held key's repeat.
using KeySink = std::function<void(Key, bool)>;

// A terminal's bytes: WASD and the arrows (their escape sequences may come in
// pieces, with modifiers), Enter (CR LF is one), M the menu, Esc / Backspace
// back, Tab right, Q quit. A lone Esc is Back once 150 ms pass without more
// (expire).
class TerminalDecoder {
public:
    void feed(const char* data, size_t size, uint64_t now, const KeySink& sink);
    void expire(uint64_t now, const KeySink& sink);
private:
    std::string escape_;
    uint64_t escape_at_ = 0;
    bool last_cr_ = false;
};

// A Linux input key code (EV_KEY) as the UI's key: the arrows and WASD, Tab
// right, Enter, Esc / Back / Backspace back, M / Menu the menu, Q quit,
// Record. False: none of them.
bool evdev_key(unsigned code, Key& key);
} // namespace kestrel_ui
