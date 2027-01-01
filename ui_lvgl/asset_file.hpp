#pragma once
// An asset file, open for reading: as it is on the card, or packed. Where the
// room on the receiver is small (the DJI goggles', whose mods may take 32 MB
// in all) tools/goggles_assets.py packs each file whole: "KUIZ", the length
// it unpacks to (u32 LE), a zlib stream.
#include <cstdint>
#include <cstring>
#include <fstream>
#include <istream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <zlib.h>

namespace kestrel_ui {

constexpr uint32_t kAssetMost = 64u * 1024 * 1024;   // none is as large

// Inflates the zlib stream in `in` to exactly n bytes at out.
inline bool inflate_exactly(const uint8_t* in, size_t in_n, uint8_t* out, size_t n) {
    uLongf got = uLongf(n);
    return uncompress(out, &got, in, uLong(in_n)) == Z_OK && got == n;
}

// Null where the file is not there. A packed one that is damaged throws.
inline std::unique_ptr<std::istream> open_asset(const std::string& path) {
    auto file = std::make_unique<std::ifstream>(path, std::ios::binary);
    if (!*file) return nullptr;
    uint8_t head[8]{};
    if (!file->read(reinterpret_cast<char*>(head), sizeof head) || std::memcmp(head, "KUIZ", 4)) {
        file->clear();
        file->seekg(0);
        return file;
    }
    const uint32_t n = uint32_t(head[4]) | uint32_t(head[5]) << 8 | uint32_t(head[6]) << 16 | uint32_t(head[7]) << 24;
    if (!n || n > kAssetMost) throw std::runtime_error("Invalid packed asset: " + path);
    std::vector<uint8_t> packed((std::istreambuf_iterator<char>(*file)), std::istreambuf_iterator<char>());
    std::string plain(n, '\0');
    if (!inflate_exactly(packed.data(), packed.size(), reinterpret_cast<uint8_t*>(&plain[0]), n))
        throw std::runtime_error("Damaged packed asset: " + path);
    return std::make_unique<std::istringstream>(std::move(plain), std::ios::binary);
}

}  // namespace kestrel_ui
