#pragma once
// What the Companion sends in parts (a mod's zip, a map): base64, a request's worth at a time.
#include <cstdint>
#include <string>

// Base64, with line ends and spaces between: false on anything else.
inline bool unbase64(const std::string& in, std::string* out) {
    uint32_t acc = 0;
    int bits = 0, pad = 0;
    for (char ch : in) {
        if (ch == '\n' || ch == '\r' || ch == ' ') continue;
        int v;
        if (ch >= 'A' && ch <= 'Z') v = ch - 'A';
        else if (ch >= 'a' && ch <= 'z') v = ch - 'a' + 26;
        else if (ch >= '0' && ch <= '9') v = ch - '0' + 52;
        else if (ch == '+') v = 62;
        else if (ch == '/') v = 63;
        else if (ch == '=') { pad++; continue; }
        else return false;
        if (pad) return false;
        acc = acc << 6 | (uint32_t)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out->push_back((char)(acc >> bits & 0xff));
        }
    }
    return pad <= 2;
}
