#pragma once
// A mod as a zip, read in memory and never unpacked to a disk: its files by name, each no larger
// than it says and all of them within the limits. A zip is somebody else's bytes: every length in
// it is checked before it is used, and anything it has no need of is refused, with the reason.
//
// Refused: a path that is absolute, has "..", a backslash, a drive, or a character outside
// A-Z a-z 0-9 _ - . /; a link; two files of one name, or of names that differ only by case; a
// password; any packing but "stored" and "deflate"; zip64 and split zips; a file that unpacks to
// more than it says, to more than the limit, or to more than `most_ratio` times its packed size.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace armod {

struct ZipLimits {
    size_t most_zip = 32u << 20;      // the zip itself
    size_t most_files = 400;
    size_t most_file = 2u << 20;      // one file, unpacked
    size_t most_program = 4u << 20;   // one under bin/ (a mod's built program)
    size_t most_model = 32u << 20;    // a model or a picture under assets/ (.glb, .png, .jpg)
    size_t most_all = 64u << 20;      // all of them, unpacked
    size_t most_ratio = 100;          // unpacked to packed, over the first KB
    size_t most(const std::string& name) const;   // of the file of this name
};

// One file of a zip, still packed: where its bytes are, and what they are to be.
struct ZipEntry {
    std::string name;
    size_t at = 0, packed = 0, size = 0;
    uint32_t crc = 0;
    bool stored = false;
};

struct ZipFile {
    std::string name;                 // as in the mod: "main.luau", "assets/tower.mesh"
    std::string data;
};

// A file's name in a mod. False: not one, and why.
bool safe_name(const std::string& name, std::string* why);

// Raw deflate (RFC 1951) into exactly out_n bytes. False: it is not that.
bool inflate(const uint8_t* in, size_t n, uint8_t* out, size_t out_n, std::string* why);

uint32_t crc32(const uint8_t* p, size_t n, uint32_t so_far = 0);

// What is in a zip: all of its list looked at, and none of its files unpacked. A single folder that holds everything
// is taken off the names.
bool zip_index(const uint8_t* zip, size_t n, const ZipLimits& lim, std::vector<ZipEntry>* out, std::string* why);
// Where each file's own header is by the zip's list, nothing else of it looked at (that is zip_index's): for a zip of which
// only its last part, from tail on, has been read yet. False: the list is not there.
bool zip_heads(const uint8_t* zip, size_t n, size_t tail, std::vector<size_t>* out);
// One of them, unpacked and checked. The zip is the one the list was made of.
bool zip_read(const uint8_t* zip, const ZipEntry& e, std::string* out, std::string* why);

// All the files of a zip. A single folder that holds everything (as a zip of a git repository
// has) is taken off the names. False: refused, and why; nothing of it is kept.
bool unzip(const uint8_t* zip, size_t n, const ZipLimits& lim, std::vector<ZipFile>* out, std::string* why);

}  // namespace armod
