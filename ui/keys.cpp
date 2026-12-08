#include "ui/keys.hpp"
#if __has_include(<linux/input-event-codes.h>)
#include <linux/input-event-codes.h>
#define KESTREL_EVDEV 1
#endif

namespace kestrel_ui {
void TerminalDecoder::feed(const char* data, size_t size, uint64_t now, const KeySink& sink) {
    for (size_t i = 0; i < size; ++i) {
        const unsigned char c = data[i];
        if (last_cr_ && c == '\n') { last_cr_ = false; continue; }
        last_cr_ = c == '\r';
        if (!escape_.empty()) {
            if (escape_.size() == 1 && (c == '[' || c == 'O')) { escape_ += char(c); continue; }
            if (escape_.size() > 1) {
                if ((c >= '0' && c <= '9') || c == ';') {
                    if (escape_.size() < 16) escape_ += char(c);
                    else escape_.clear();
                    continue;
                }
                if (c == 'A') sink(Key::Up, false);
                if (c == 'B') sink(Key::Down, false);
                if (c == 'C') sink(Key::Right, false);
                if (c == 'D') sink(Key::Left, false);
                escape_.clear(); continue;
            }
            sink(Key::Back, false); escape_.clear();
        }
        if (c == 27) { escape_ = "\x1b"; escape_at_ = now; }
        else if (c == 'm' || c == 'M') sink(Key::Menu, false);
        else if (c == 'w' || c == 'W') sink(Key::Up, false);
        else if (c == 's' || c == 'S') sink(Key::Down, false);
        else if (c == 'a' || c == 'A') sink(Key::Left, false);
        else if (c == 'd' || c == 'D' || c == '\t') sink(Key::Right, false);
        else if (c == '\n' || c == '\r') sink(Key::Enter, false);
        else if (c == 8 || c == 127) sink(Key::Back, false);
        else if (c == 'q' || c == 'Q') sink(Key::Quit, false);
    }
}
void TerminalDecoder::expire(uint64_t now, const KeySink& sink) {
    if (!escape_.empty() && now >= escape_at_ && now - escape_at_ > 150000) {
        if (escape_.size() == 1) sink(Key::Back, false);
        escape_.clear();
    }
}
bool evdev_key(unsigned code, Key& key) {
#ifdef KESTREL_EVDEV
    switch (code) {
        case KEY_UP: case KEY_W: key = Key::Up; return true;
        case KEY_DOWN: case KEY_S: key = Key::Down; return true;
        case KEY_LEFT: case KEY_A: key = Key::Left; return true;
        case KEY_RIGHT: case KEY_D: case KEY_TAB: key = Key::Right; return true;
        case KEY_ENTER: case KEY_KPENTER: key = Key::Enter; return true;
        case KEY_ESC: case KEY_BACK: case KEY_BACKSPACE: key = Key::Back; return true;
        case KEY_M: case KEY_MENU: key = Key::Menu; return true;
        case KEY_Q: key = Key::Quit; return true;
        case KEY_RECORD: key = Key::Record; return true;
        default: return false;
    }
#else
    (void)code; (void)key;
    return false;
#endif
}
} // namespace kestrel_ui
