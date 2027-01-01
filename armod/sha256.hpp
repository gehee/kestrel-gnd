#pragma once
// SHA-256 of a mod's zip: what a release of a mod is named by (the Companion sends the one its
// release says, and the goggles work out their own of what came).
#include <cstddef>
#include <cstdint>
#include <string>

namespace armod {

// A piece at a time.
class Sha256 {
public:
    void add(const uint8_t* p, size_t n);
    std::string hex();                                 // once, at the end
private:
    uint32_t h_[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
    uint8_t part_[64] = {};
    size_t n_ = 0;
};
// 64 small letters and digits.
std::string sha256_hex(const void* data, size_t n);
inline std::string sha256_hex(const std::string& s) { return sha256_hex(s.data(), s.size()); }
// Whether a text is one: 64 of 0-9 a-f.
bool sha256_word(const std::string& s);

}  // namespace armod
