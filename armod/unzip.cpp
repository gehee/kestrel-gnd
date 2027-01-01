#include "armod/unzip.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <set>

namespace armod {

namespace {

bool fail(std::string* why, const std::string& s) {
    if (why) *why = s;
    return false;
}

// ---- inflate

struct Bits {
    const uint8_t* in;
    size_t n, at = 0;
    uint32_t hold = 0;
    int have = 0;
    bool short_ = false;
    uint32_t get(int count) {
        while (have < count) {
            if (at >= n) { short_ = true; return 0; }
            hold |= (uint32_t)in[at++] << have;
            have += 8;
        }
        const uint32_t v = hold & ((count < 32 ? 1u << count : 0u) - 1u);
        hold = count < 32 ? hold >> count : 0;
        have -= count;
        return v;
    }
};

// A canonical Huffman code: how many symbols of each length, and the symbols in order.
struct Code {
    uint16_t count[16] = {}, symbol[288] = {};
    // False: more codes of a length than there can be.
    bool make(const uint8_t* length, int n) {
        std::memset(count, 0, sizeof(count));
        for (int i = 0; i < n; i++) count[length[i]]++;
        count[0] = 0;
        int left = 1;
        for (int l = 1; l < 16; l++) {
            left = (left << 1) - count[l];
            if (left < 0) return false;
        }
        uint16_t off[16];
        off[1] = 0;
        for (int l = 1; l < 15; l++) off[l + 1] = (uint16_t)(off[l] + count[l]);
        for (int i = 0; i < n; i++)
            if (length[i]) symbol[off[length[i]]++] = (uint16_t)i;
        return true;
    }
    int read(Bits& b) const {
        int code = 0, first = 0, index = 0;
        for (int l = 1; l < 16; l++) {
            code |= (int)b.get(1);
            if (b.short_) return -1;
            const int c = count[l];
            if (code - c < first) return symbol[index + (code - first)];
            index += c;
            first = (first + c) << 1;
            code <<= 1;
        }
        return -1;
    }
};

const uint16_t kLenBase[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
const uint8_t kLenMore[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
const uint16_t kDistBase[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
const uint8_t kDistMore[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

}  // namespace

bool inflate(const uint8_t* in, size_t n, uint8_t* out, size_t out_n, std::string* why) {
    Bits b{ in, n };
    size_t at = 0;
    bool last = false;
    while (!last) {
        last = b.get(1) != 0;
        const uint32_t type = b.get(2);
        if (b.short_) return fail(why, "packed data ends early");
        if (type == 0) {
            b.hold = 0;
            b.have = 0;
            if (b.at + 4 > n) return fail(why, "packed data ends early");
            const uint32_t len = in[b.at] | (uint32_t)in[b.at + 1] << 8, inv = in[b.at + 2] | (uint32_t)in[b.at + 3] << 8;
            b.at += 4;
            if ((len ^ 0xFFFF) != inv) return fail(why, "packed data is damaged");
            if (b.at + len > n) return fail(why, "packed data ends early");
            if (len > out_n - at) return fail(why, "unpacks to more than it says");
            std::memcpy(out + at, in + b.at, len);
            at += len;
            b.at += len;
            continue;
        }
        if (type == 3) return fail(why, "packed data is damaged");
        Code lit, dist;
        if (type == 1) {
            uint8_t l[288];
            for (int i = 0; i < 288; i++) l[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            lit.make(l, 288);
            uint8_t d[30];
            std::memset(d, 5, sizeof(d));
            dist.make(d, 30);
        } else {
            const int nlit = (int)b.get(5) + 257, ndist = (int)b.get(5) + 1, ncode = (int)b.get(4) + 4;
            if (b.short_ || nlit > 286 || ndist > 30) return fail(why, "packed data is damaged");
            static const uint8_t order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
            uint8_t l[320] = {};
            for (int i = 0; i < ncode; i++) l[order[i]] = (uint8_t)b.get(3);
            if (b.short_) return fail(why, "packed data ends early");
            Code len;
            if (!len.make(l, 19)) return fail(why, "packed data is damaged");
            std::memset(l, 0, sizeof(l));
            for (int i = 0; i < nlit + ndist;) {
                const int s = len.read(b);
                if (s < 0) return fail(why, "packed data is damaged");
                if (s < 16) { l[i++] = (uint8_t)s; continue; }
                int rep = 0;
                uint8_t v = 0;
                if (s == 16) {
                    if (!i) return fail(why, "packed data is damaged");
                    v = l[i - 1];
                    rep = 3 + (int)b.get(2);
                } else if (s == 17) rep = 3 + (int)b.get(3);
                else rep = 11 + (int)b.get(7);
                if (b.short_ || i + rep > nlit + ndist) return fail(why, "packed data is damaged");
                while (rep--) l[i++] = v;
            }
            if (!l[256] || !lit.make(l, nlit) || !dist.make(l + nlit, ndist)) return fail(why, "packed data is damaged");
        }
        for (;;) {
            const int s = lit.read(b);
            if (s < 0) return fail(why, b.short_ ? "packed data ends early" : "packed data is damaged");
            if (s < 256) {
                if (at >= out_n) return fail(why, "unpacks to more than it says");
                out[at++] = (uint8_t)s;
                continue;
            }
            if (s == 256) break;
            if (s > 285) return fail(why, "packed data is damaged");
            const size_t len = kLenBase[s - 257] + b.get(kLenMore[s - 257]);
            const int ds = dist.read(b);
            if (ds < 0 || ds > 29) return fail(why, "packed data is damaged");
            const size_t back = kDistBase[ds] + b.get(kDistMore[ds]);
            if (b.short_) return fail(why, "packed data ends early");
            if (back > at) return fail(why, "packed data is damaged");
            if (len > out_n - at) return fail(why, "unpacks to more than it says");
            for (size_t i = 0; i < len; i++, at++) out[at] = out[at - back];
        }
    }
    if (at != out_n) return fail(why, "unpacks to less than it says");
    return true;
}

size_t ZipLimits::most(const std::string& name) const {
    if (name.compare(0, 4, "bin/") == 0) return most_program;
    if (name.compare(0, 7, "assets/") == 0 && name.rfind('.') != std::string::npos) {
        std::string end = name.substr(name.rfind('.'));
        for (char& c : end) if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        if (end == ".glb" || end == ".png" || end == ".jpg" || end == ".jpeg") return most_model;
    }
    return most_file;
}

uint32_t crc32(const uint8_t* p, size_t n, uint32_t so_far) {
    // (made once, whichever thread is first)
    struct Table {
        uint32_t of[256];
        Table() {
            for (uint32_t i = 0; i < 256; i++) {
                uint32_t c = i;
                for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
                of[i] = c;
            }
        }
    };
    static const Table made;
    const uint32_t* const table = made.of;
    uint32_t c = so_far ^ 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) c = table[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

bool safe_name(const std::string& name, std::string* why) {
    if (name.empty()) return fail(why, "a file with no name");
    if (name.size() > 120) return fail(why, "a file's name is over 120 characters");
    if (name[0] == '/') return fail(why, "\"" + name + "\": a path from the root, outside the mod");
    for (char c : name) {
        if (c == '\\') return fail(why, "a path with a backslash: use /");
        if (!(std::isalnum((unsigned char)c) || c == '_' || c == '-' || c == '.' || c == '/'))
            return fail(why, "\"" + name + "\": names may have only A-Z a-z 0-9 _ - . /");
    }
    size_t from = 0;
    while (from <= name.size()) {
        const size_t to = std::min(name.find('/', from), name.size());
        const std::string part = name.substr(from, to - from);
        if (part == "..") return fail(why, "\"" + name + "\": a path with \"..\", outside the mod");
        if (part == ".") return fail(why, "\"" + name + "\": a path with \".\"");
        if (part.empty() && to != name.size()) return fail(why, "\"" + name + "\": a path with \"//\"");
        from = to + 1;
    }
    return true;
}

namespace {
uint32_t u16(const uint8_t* p) { return p[0] | (uint32_t)p[1] << 8; }
uint32_t u32(const uint8_t* p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
std::string lower(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}
}  // namespace

bool zip_index(const uint8_t* zip, size_t n, const ZipLimits& lim, std::vector<ZipEntry>* out, std::string* why) {
    out->clear();
    if (n > lim.most_zip) return fail(why, "the zip is over " + std::to_string(lim.most_zip >> 20) + " MB");
    if (n < 22) return fail(why, "not a zip");
    // The end record: the last one there is, within the longest comment a zip may have.
    size_t end = n;
    for (size_t i = n - 22, tries = 0; tries <= 65535; i--, tries++) {
        if (u32(zip + i) == 0x06054b50 && i + 22 + u16(zip + i + 20) == n) { end = i; break; }
        if (!i) break;
    }
    if (end == n) return fail(why, "not a zip");
    const uint8_t* e = zip + end;
    if (u16(e + 4) || u16(e + 6)) return fail(why, "a zip in several parts");
    const size_t count = u16(e + 10), dir_n = u32(e + 12), dir_at = u32(e + 16);
    if (count != u16(e + 8)) return fail(why, "a zip in several parts");
    if (count == 0xFFFF || dir_n == 0xFFFFFFFFu || dir_at == 0xFFFFFFFFu) return fail(why, "a zip64: too large for a mod");
    if (dir_at > end || dir_n > end - dir_at) return fail(why, "the zip's list of files is outside it");
    if (count > lim.most_files) return fail(why, "over " + std::to_string(lim.most_files) + " files");

    std::set<std::string> seen;
    size_t all = 0, at = dir_at;
    std::vector<ZipEntry> files;
    for (size_t k = 0; k < count; k++) {
        if (at + 46 > dir_at + dir_n || u32(zip + at) != 0x02014b50) return fail(why, "the zip's list of files is damaged");
        const uint8_t* h = zip + at;
        const uint32_t made = u16(h + 4), flags = u16(h + 8), method = u16(h + 10), crc = u32(h + 16);
        const size_t packed = u32(h + 20), size = u32(h + 24), name_n = u16(h + 28), extra_n = u16(h + 30), note_n = u16(h + 32);
        const size_t local = u32(h + 42);
        const uint32_t attr = u32(h + 38);
        if (at + 46 + name_n + extra_n + note_n > dir_at + dir_n) return fail(why, "the zip's list of files is damaged");
        const std::string name((const char*)h + 46, name_n);
        at += 46 + name_n + extra_n + note_n;
        if (name.find('\0') != std::string::npos) return fail(why, "a file's name has a zero byte in it");
        const bool folder = !name.empty() && name.back() == '/';
        std::string bad;
        if (!safe_name(folder ? name.substr(0, name.size() - 1) : name, &bad)) return fail(why, bad);
        if ((made >> 8) == 3 && ((attr >> 16) & 0170000) == 0120000) return fail(why, "\"" + name + "\" is a link");
        if (folder) continue;
        if (flags & 1) return fail(why, "\"" + name + "\" has a password");
        if (method != 0 && method != 8) return fail(why, "\"" + name + "\" is packed in a way that is not allowed");
        if (packed == 0xFFFFFFFFu || size == 0xFFFFFFFFu || local == 0xFFFFFFFFu) return fail(why, "a zip64: too large for a mod");
        const size_t most = lim.most(name);
        if (size > most) return fail(why, "\"" + name + "\" is over " + std::to_string(most >> 10) + " KB");
        if (size > 1024 && size / lim.most_ratio > packed) return fail(why, "\"" + name + "\" unpacks to over " + std::to_string(lim.most_ratio) + " times its size");
        all += size;
        if (all > lim.most_all) return fail(why, "unpacks to over " + std::to_string(lim.most_all >> 20) + " MB");
        if (!seen.insert(lower(name)).second) return fail(why, "\"" + name + "\" is there twice (names differing only by case count as one)");
        // Its own header, and the bytes after it.
        if (local > dir_at || dir_at - local < 30 || u32(zip + local) != 0x04034b50) return fail(why, "\"" + name + "\" is not where the zip says");
        const uint8_t* l = zip + local;
        const size_t ln = u16(l + 26), le = u16(l + 28);
        if (ln != name_n || local + 30 + ln + le > dir_at || std::memcmp(l + 30, name.data(), name_n) != 0)
            return fail(why, "\"" + name + "\" has another name where its bytes are");
        const size_t data = local + 30 + ln + le;
        if (packed > dir_at - data) return fail(why, "\"" + name + "\" runs past the end of the zip");
        if (method == 0 && packed != size) return fail(why, "\"" + name + "\" is damaged");
        ZipEntry f;
        f.name = name;
        f.at = data;
        f.packed = packed;
        f.size = size;
        f.crc = crc;
        f.stored = method == 0;
        files.push_back(std::move(f));
    }
    // One folder round all of it: off the names.
    if (!files.empty()) {
        const size_t slash = files[0].name.find('/');
        bool one = slash != std::string::npos;
        const std::string top = one ? files[0].name.substr(0, slash + 1) : std::string();
        for (const ZipEntry& f : files) one = one && f.name.compare(0, top.size(), top) == 0 && f.name.size() > top.size();
        if (one)
            for (ZipEntry& f : files) f.name.erase(0, top.size());
    }
    *out = std::move(files);
    return true;
}

bool zip_heads(const uint8_t* zip, size_t n, size_t tail, std::vector<size_t>* out) {
    out->clear();
    if (n < 22) return false;
    for (size_t i = n - 22;; i--) {
        if (i < tail || n - i > 22 + 65535) return false;
        if (u32(zip + i) != 0x06054b50 || i + 22 + u16(zip + i + 20) != n) { if (!i) return false; continue; }
        const size_t dir_n = u32(zip + i + 12), dir_at = u32(zip + i + 16);
        if (dir_at < tail || dir_at > i || dir_n > i - dir_at) return false;
        for (size_t at = dir_at; at + 46 <= dir_at + dir_n && u32(zip + at) == 0x02014b50;) {
            const size_t local = u32(zip + at + 42);
            if (local < n) out->push_back(local);
            at += 46 + u16(zip + at + 28) + u16(zip + at + 30) + u16(zip + at + 32);
        }
        return true;
    }
}

bool zip_read(const uint8_t* zip, const ZipEntry& e, std::string* out, std::string* why) {
    out->resize(e.size);
    std::string bad;
    if (e.stored) std::memcpy(&(*out)[0], zip + e.at, e.size);
    else if (!inflate(zip + e.at, e.packed, (uint8_t*)&(*out)[0], e.size, &bad)) return fail(why, "\"" + e.name + "\": " + bad);
    if (crc32((const uint8_t*)out->data(), e.size) != e.crc) return fail(why, "\"" + e.name + "\" is damaged (its checksum is wrong)");
    return true;
}

bool unzip(const uint8_t* zip, size_t n, const ZipLimits& lim, std::vector<ZipFile>* out, std::string* why) {
    out->clear();
    std::vector<ZipEntry> all;
    if (!zip_index(zip, n, lim, &all, why)) return false;
    std::vector<ZipFile> files(all.size());
    for (size_t i = 0; i < all.size(); i++) {
        files[i].name = all[i].name;
        if (!zip_read(zip, all[i], &files[i].data, why)) return false;
    }
    *out = std::move(files);
    return true;
}

}  // namespace armod
