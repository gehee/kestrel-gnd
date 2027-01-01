// modkit-check, the checker of fpvOS ModKit: is this mod right, and what does it do?
//
// For whoever writes a mod (modkit/README.md) - a person, or more often an assistant that cannot put
// goggles on: it reads the mod as the goggles do and says in plain words what is wrong with it and
// where. What comes next is the kind's own. An AR game: a made-up quad flies it, and what happened
// is written down - every event given to the script, every word it put on the HUD, what it cost -
// with pictures of what the pilot would see. A kind this checker has no part for yet (a theme) is
// said to be so, and is not passed.
//
//   modkit-check <folder or zip> [--fly seconds] [--field open|area|room] [--seed n] [--place n] [--angle-mode] [--pilot targets|hover|wander|away]
//               [--set id=value]... [--map file.json] [--pictures dir] [--every seconds] [--device id] [--quiet]
//
// The mod's options ("settings" in mod.json) are listed with what each can be. --set flies it with another value than
// the default, given to the script as the goggles give it (settings.<id> is new, then mode.settings_changed()).
//
// It ends with 0 when the mod is right and was not stopped, 1 when not, 2 when asked wrongly, 3 when
// the mod is of a kind it cannot check.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <sys/stat.h>
#include <vector>

#ifdef __APPLE__
#include <mach-o/dyld.h>
#include "modhost/host.hpp"
#endif
#include "ar/draw.hpp"
#include "ar/field.hpp"
#include "ar/games.hpp"
#include "ar/scene.hpp"
#include "armod/devices.hpp"
#include "armod/library.hpp"
#include "armod/mod_kinds.hpp"
#include "armod/package.hpp"
#include "armod/scene.hpp"
#include "armod/script_game.hpp"
#include "synth/wav.hpp"
#include "armod/unzip.hpp"
#include "tools/test/ar_pilot.hpp"

using namespace ar;
using ar_pilot::Pilot;

namespace {

// What the pilot would see, well enough to judge it: sky over grass, the mod's things, its words.
struct Image {
    int w, h;
    std::vector<float> rgb;
    Image(int w_, int h_) : w(w_), h(h_), rgb((size_t)w_ * h_ * 3) {
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                float* p = &rgb[((size_t)y * w + x) * 3];
                const bool sky = y < h * 0.45;
                p[0] = sky ? 0.42f : 0.16f; p[1] = sky ? 0.52f : 0.26f; p[2] = sky ? 0.66f : 0.12f;
            }
    }
    void tri(const float* a, const float* b, const float* c) {
        const int x0 = std::max(0, (int)std::floor(std::min({ a[0], b[0], c[0] }))), x1 = std::min(w - 1, (int)std::ceil(std::max({ a[0], b[0], c[0] })));
        const int y0 = std::max(0, (int)std::floor(std::min({ a[1], b[1], c[1] }))), y1 = std::min(h - 1, (int)std::ceil(std::max({ a[1], b[1], c[1] })));
        const float d = (b[1] - c[1]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[1] - c[1]);
        if (std::fabs(d) < 1e-9f) return;
        for (int y = y0; y <= y1; y++)
            for (int x = x0; x <= x1; x++) {
                const float px = x + 0.5f, py = y + 0.5f;
                const float l0 = ((b[1] - c[1]) * (px - c[0]) + (c[0] - b[0]) * (py - c[1])) / d;
                const float l1 = ((c[1] - a[1]) * (px - c[0]) + (a[0] - c[0]) * (py - c[1])) / d;
                const float l2 = 1 - l0 - l1;
                if (l0 < 0 || l1 < 0 || l2 < 0) continue;
                float* p = &rgb[((size_t)y * w + x) * 3];
                const float al = l0 * a[5] + l1 * b[5] + l2 * c[5];
                for (int i = 0; i < 3; i++) p[i] = std::min(1.0f, l0 * a[2 + i] + l1 * b[2 + i] + l2 * c[2 + i] + p[i] * (1 - al));
            }
    }
    void mesh(const Mesh2D& m) {
        for (size_t i = 0; i + 18 <= m.v.size(); i += 18) tri(&m.v[i], &m.v[i + 6], &m.v[i + 12]);
    }
    // A 5 by 7 letter, for the words: A-Z, 0-9 and a few signs; the rest a small box.
    void text(const std::string& s, int x, int y, int size, float r, float g, float b) {
        static const char* const kGlyphs[] = {
            "A01110100011000111111100011000110001", "B11110100011000111110100011000111110", "C01110100011000010000100001000101110", "D11110100011000110001100011000111110",
            "E11111100001000011110100001000011111", "F11111100001000011110100001000010000", "G01110100011000010111100011000101111", "H10001100011000111111100011000110001",
            "I01110001000010000100001000010001110", "J00111000100001000010000101001001100", "K10001100101010011000101001001010001", "L10000100001000010000100001000011111",
            "M10001110111010110101100011000110001", "N10001100011100110101100111000110001", "O01110100011000110001100011000101110", "P11110100011000111110100001000010000",
            "Q01110100011000110001101011001001101", "R11110100011000111110101001001010001", "S01111100001000001110000010000111110", "T11111001000010000100001000010000100",
            "U10001100011000110001100011000101110", "V10001100011000110001100010101000100", "W10001100011000110101101011010101010", "X10001100010101000100010101000110001",
            "Y10001100010101000100001000010000100", "Z11111000010001000100010001000011111", "001110100011001110101110011000101110", "100100011000010000100001000010001110",
            "201110100010000100010001000100011111", "311110000010000101110000010000111110", "400010001100101010010111110001000010", "511111100001111000001000011000101110",
            "601110100001000011110100011000101110", "711111000010001000100010000100001000", "801110100011000101110100011000101110", "901110100011000101111000010000101110",
            ":00000001000010000000001000010000000", ".00000000000000000000000000110001100", "-00000000000000011111000000000000000", "+00000001000010011111001000010000000",
            "%11001110010001000100010001001110011", "/00001000010001000100010001000010000", "'00100001000000000000000000000000000", ",00000000000000000000001100010001000",
            "!00100001000010000100001000000000100", "?01110100010000100010001000000000100",
        };
        for (char ch : s) {
            const char c = (char)std::toupper((unsigned char)ch);
            const char* g5 = nullptr;
            for (const char* k : kGlyphs)
                if (k[0] == c) g5 = k + 1;
            if (c != ' ')
                for (int row = 0; row < 7; row++)
                    for (int col = 0; col < 5; col++) {
                        const bool on = g5 ? g5[row * 5 + col] == '1' : (row == 0 || row == 6 || col == 0 || col == 4);
                        if (!on) continue;
                        for (int yy = 0; yy < size; yy++)
                            for (int xx = 0; xx < size; xx++) {
                                const int X = x + col * size + xx, Y = y + row * size + yy;
                                if (X < 0 || Y < 0 || X >= w || Y >= h) continue;
                                float* p = &rgb[((size_t)Y * w + X) * 3];
                                p[0] = r; p[1] = g; p[2] = b;
                            }
                    }
            x += 6 * size;
        }
    }
    static int wide(const std::string& s, int size) { return (int)s.size() * 6 * size; }

    // A PNG, not packed (a few hundred KB): anything opens it.
    bool save(const std::string& path) const {
        std::string raw;
        raw.reserve((size_t)h * (w * 3 + 1));
        for (int y = 0; y < h; y++) {
            raw += '\0';
            for (int x = 0; x < w * 3; x++) raw += (char)std::lround(std::min(1.0f, std::max(0.0f, rgb[(size_t)y * w * 3 + x])) * 255);
        }
        std::string z = "\x78\x01";
        uint32_t a = 1, b = 0;
        for (unsigned char c : raw) { a = (a + c) % 65521; b = (b + a) % 65521; }
        for (size_t at = 0; at < raw.size(); at += 65535) {
            const size_t n = std::min<size_t>(65535, raw.size() - at);
            z += (char)(at + n >= raw.size() ? 1 : 0);
            z += (char)(n & 255); z += (char)(n >> 8); z += (char)(~n & 255); z += (char)(~n >> 8 & 255);
            z.append(raw, at, n);
        }
        auto be = [](std::string& s, uint32_t v) { for (int i = 3; i >= 0; i--) s += (char)(v >> (8 * i) & 255); };
        be(z, b << 16 | a);
        std::string out = "\x89PNG\r\n\x1a\n";
        auto chunk = [&](const char* type, const std::string& data) {
            be(out, (uint32_t)data.size());
            const std::string body = std::string(type, 4) + data;
            out += body;
            be(out, armod::crc32((const uint8_t*)body.data(), body.size()));
        };
        std::string head;
        be(head, (uint32_t)w); be(head, (uint32_t)h);
        head += std::string("\x08\x02\x00\x00\x00", 5);
        chunk("IHDR", head);
        chunk("IDAT", z);
        chunk("IEND", "");
        FILE* f = std::fopen(path.c_str(), "wb");
        if (!f) return false;
        const bool ok = std::fwrite(out.data(), 1, out.size(), f) == out.size();
        return std::fclose(f) == 0 && ok;
    }
};

int usage() {
    std::fprintf(stderr,
                 "usage: modkit-check <mod folder or zip> [--fly seconds] [--field open|area|room] [--seed n] [--place n] [--angle-mode]\n"
                 "                   [--pilot targets|hover|wander|away] [--set id=value]... [--map file.json] [--pictures dir] [--every seconds]\n"
                 "                   [--sounds dir] [--saved file] [--device id] [--quiet]\n"
                 "  --fly       how long the made-up quad flies it (60; 0: only read the mod)\n"
                 "  --field     an open field (the default), a play area 120 m across, or a room 8 m across without GPS\n"
                 "  --pilot     targets: to whatever the mod puts up (the default); hover: stays where it is;\n"
                 "              wander: flies about and ignores the mod; away: out of the field, to see the warnings\n"
                 "  --map       flies it on a map of the pilot's (\"content\" in mod.json): a file the Companion's Map Editor exported\n"
                 "  --set       flies it with one of its options (\"settings\" in mod.json) at another value than its default;\n"
                 "              once for each. A choice: its word or its number from 0; a switch: on or off; a number: the number\n"
                 "  --pictures  writes what the pilot would see there, a PNG every --every seconds (5)\n"
                 "  --sounds    writes each of its sounds there as a .wav, as the goggles make them\n"
                 "  --device    checks it as that receiver would (caddx-ascent-vrx-pro; the default takes every mod)\n"
                 "  --place     the number of the field it is flown at (field.place), from 1; without it the script is told none\n"
                 "  --angle-mode  the quad is in Angle mode (drone.angle_mode)\n"
                 "  --saved     what the mod kept from the flight before (its table \"saved\") is read from there, and written there after\n"
                 "              this one: fly twice with the same file to see that it is kept\n");
    return 2;
}

std::string lower(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

// What an option can be, in a few words: "LARGE, MEDIUM, SMALL", "OFF, ON", "20 to 60 M, by 10".
std::string values_of(const armod::Manifest::Setting& st) {
    using S = armod::Manifest::Setting;
    std::string all;
    if (st.kind == S::kChoice)
        for (const std::string& c : st.choices) all += (all.empty() ? "" : ", ") + c;
    else if (st.kind == S::kSwitch) all = "OFF, ON";
    else if (st.kind == S::kNumber) {
        all = std::to_string(st.from) + " to " + st.says(st.to);
        if (st.step != 1) all += ", by " + std::to_string(st.step);
        if (!st.zero.empty()) all += " (0 reads " + st.zero + ")";
    }
    return all;
}

// What was written after --set id= as one of the option's values. False: it is not one, and why.
bool value_of(const armod::Manifest::Setting& st, const std::string& text, int* out, std::string* why) {
    using S = armod::Manifest::Setting;
    const std::string t = lower(text);
    char* end = nullptr;
    const long n = std::strtol(text.c_str(), &end, 10);
    const bool whole = !text.empty() && !*end && n > -100000 && n < 100000;
    if (st.kind == S::kChoice) {
        for (size_t i = 0; i < st.choices.size(); i++)
            if (lower(st.choices[i]) == t) { *out = (int)i; return true; }
        if (whole && st.takes((int)n)) { *out = (int)n; return true; }
        *why = "it is one of " + values_of(st) + ", or its number, 0 to " + std::to_string(st.choices.size() - 1);
        return false;
    }
    if (st.kind == S::kSwitch) {
        const bool on = t == "on" || t == "true" || t == "1", off = t == "off" || t == "false" || t == "0";
        *out = on;
        *why = "a switch is on or off";
        return on || off;
    }
    if (st.kind == S::kNumber) {
        *out = (int)n;
        *why = "it is a whole number, " + values_of(st);
        return whole && st.takes((int)n);
    }
    *why = "it is a page of the goggles' own, not a value";
    return false;
}

// Whether a script of the mod has settings.<id> (or settings["<id>"]) in it. Comments are left out; nothing
// cleverer than that, so what it finds is a note and never an error.
bool reads_setting(const armod::Package& pkg, const std::string& id) {
    std::vector<std::string> forms = { "settings[\"" + id + "\"]", "settings['" + id + "']" };
    if (id.find('-') == std::string::npos) forms.push_back("settings." + id);
    for (const auto& file : pkg.files) {
        const std::string& name = file.first;
        const std::string& text = file.second;
        if (name.size() < 5 || name.compare(name.size() - 5, 5, ".luau") != 0) continue;
        for (size_t at = 0; at < text.size();) {
            size_t end = text.find('\n', at);
            if (end == std::string::npos) end = text.size();
            std::string line = text.substr(at, end - at);
            at = end + 1;
            const size_t note = line.find("--");
            if (note != std::string::npos) line.resize(note);
            for (const std::string& form : forms)
                for (size_t p = line.find(form); p != std::string::npos; p = line.find(form, p + 1)) {
                    const char after = p + form.size() < line.size() ? line[p + form.size()] : ' ';
                    if (form.back() == ']' || !(std::isalnum((unsigned char)after) || after == '_')) return true;
                }
        }
    }
    return false;
}

Area square(double half) {
    Area a;
    a.n = 4;
    a.c[0] = { -half + 20, -half, 0 };
    a.c[1] = { half + 20, -half, 0 };
    a.c[2] = { half + 20, half, 0 };
    a.c[3] = { -half + 20, half, 0 };
    return a;
}

}  // namespace

// This program's own file: it is what runs a mod's script in a process of its own, where no other was built in.
static std::string this_file() {
#ifdef __APPLE__
    char b[4096];
    uint32_t n = sizeof(b);
    return _NSGetExecutablePath(b, &n) == 0 ? std::string(b) : std::string();
#else
    return std::string();
#endif
}

int main(int argc, char** argv) {
#ifdef __APPLE__
    if (argc == 2 && std::strcmp(argv[1], armod::kModHostWord) == 0) return modhost::run();
#endif
    std::string path, where = "open", how = "targets", pictures, sounds, device, program, map_file, saved_file;
    bool old_ways = false;   // (--old: fpvOS's own first games, written the way mods no longer are)
    std::vector<std::pair<std::string, std::string>> sets;   // --set id=value, as written
    double fly_s = 60, every = 5;
    uint32_t seed = 1;
    int place = 0;
    bool angle_mode = false;
    bool quiet = false;
    for (int i = 1; i < argc; i++) {
        const std::string a = argv[i];
        auto next = [&]() -> const char* { return i + 1 < argc ? argv[++i] : nullptr; };
        const char* v = nullptr;
        if (a == "--quiet") quiet = true;
        else if (a == "--fly" && (v = next())) fly_s = std::atof(v);
        else if (a == "--field" && (v = next())) where = v;
        else if (a == "--pilot" && (v = next())) how = v;
        else if (a == "--seed" && (v = next())) seed = (uint32_t)std::atoi(v);
        else if (a == "--place" && (v = next())) place = std::atoi(v);
        else if (a == "--angle-mode") angle_mode = true;
        else if (a == "--pictures" && (v = next())) pictures = v;
        else if (a == "--sounds" && (v = next())) sounds = v;
        else if (a == "--every" && (v = next())) every = std::atof(v);
        else if (a == "--device" && (v = next())) device = v;
        else if (a == "--program" && (v = next())) program = v;
        else if (a == "--map" && (v = next())) map_file = v;
        else if (a == "--saved" && (v = next())) saved_file = v;
        else if (a == "--old") old_ways = true;
        else if (a == "--set" && (v = next())) {
            const char* eq = std::strchr(v, '=');
            if (!eq || eq == v) { std::fprintf(stderr, "--set %s: write --set id=value, like --set ring_size=SMALL\n\n", v); return usage(); }
            sets.push_back({ std::string(v, eq), std::string(eq + 1) });
        }
        else if (a[0] != '-' && path.empty()) path = a;
        else {
            std::fprintf(stderr, a[0] == '-' ? "%s: there is no such option, or its value is missing\n\n" : "%s: one mod at a time\n\n", a.c_str());
            return usage();
        }
    }
    if (path.empty() || (where != "open" && where != "area" && where != "room") || (how != "targets" && how != "hover" && how != "wander" && how != "away") ||
        !(fly_s >= 0 && fly_s <= 3600) || !(every >= 0.1))
        return usage();
    while (path.size() > 1 && path.back() == '/') path.pop_back();

    // ---- the mod as it is on disk
    auto pkg = std::make_shared<armod::Package>();
    std::string why;
    armod::PackageLimits limits;
    limits.program_apart = true;   // (a mod's source folder has no built program in it until it is released)
    if (!armod::load_path(path, limits, pkg.get(), &why)) {
        std::printf("NOT A MOD THE GOGGLES CAN READ\n  %s\n", why.c_str());
        return 1;
    }
    const armod::Manifest& m = pkg->m;
    if (const std::string other = armod::kind_refusal(m); !other.empty()) {
        // Not an error of the mod's: this checker (and the fpvOS it was built from) has no part for that kind.
        const armod::ModKind* k = armod::mod_kind(m.kind);
        std::printf("mod.json    read as far as every mod's: %s %s (id %s), by %s; kind %s\n", m.name.c_str(), m.version.c_str(), m.id.c_str(),
                    m.author.empty() ? "nobody named" : m.author.c_str(), m.kind.c_str());
        for (const std::string& n : pkg->notes) std::printf("note        %s\n", n.c_str());
        std::printf("kind        %s\n", other.c_str());
        std::printf("RESULT      NOT CHECKED: %s\n", k ? "this checker has no part for that kind yet" : "not a kind this checker knows");
        return 3;
    }
    std::printf("mod.json    ok: %s %s (id %s), by %s; kind %s, engine %s, api %s\n", m.name.c_str(), m.version.c_str(), m.id.c_str(), m.author.empty() ? "nobody named" : m.author.c_str(),
                m.kind.c_str(), m.engine.c_str(), m.api.c_str());
    for (const std::string& n : pkg->notes) std::printf("note        %s\n", n.c_str());
    int bad = 0;
    // What a camera writes into a picture may say where it was taken.
    for (const auto& f : pkg->files)
        if ((f.first.find(".jp") != std::string::npos || f.first.find(".JP") != std::string::npos || f.first.find(".png") != std::string::npos || f.first.find(".PNG") != std::string::npos || f.first.find(".glb") != std::string::npos) &&
            (f.second.find(std::string("Exif\0\0", 6)) != std::string::npos || f.second.find("eXIf") != std::string::npos)) {
            std::printf("privacy     \"%s\" has a camera's notes in it, which may say where it was taken: take them out (exiftool -all= <file>)\n", f.first.c_str());
            bad++;
        }
    // (noted above; here they are errors)
    if (const std::string* j = pkg->file("mod.json")) bad += (int)armod::reserved_problems(*j).size();
    if (!m.content_text.empty()) {
        std::vector<armod::ContentMap> maps;
        std::vector<std::string> wrong;
        armod::read_content(m.content_text, &maps, &wrong);
        bad += (int)wrong.size();
    }
    {
        // (said here, not found out when a pilot tries to put it on)
        armod::Library own;
        own.load_builtin();
        const char* const repo = std::getenv("GITHUB_REPOSITORY");   // (set in a release's own run: there it is an error)
        if (own.find(m.id) && repo && armod::home_repo(m.id) != repo) bad++;
        if (own.find(m.id)) std::printf("note        the id \"%s\" is a game's that comes with fpvOS: goggles take a newer one only as a release of %s. Give a mod of yours an id of its own\n", m.id.c_str(), armod::home_repo(m.id).c_str());
    }
    std::string list;
    for (const armod::Device& d : armod::kDevices)
        if (std::strcmp(d.id, "pc") != 0 && armod::allowed_on(m.devices, d)) list += std::string(list.empty() ? "" : ", ") + d.name + (d.ar ? "" : " (which has no AR yet)");
    std::printf("devices     %s\n", list.empty() ? "none of the receivers there are: nobody could play it" : list.c_str());
    bad += list.empty() ? 1 : 0;
    if (!device.empty()) {
        const armod::Device* d = armod::device_named(device);
        if (!d) { std::printf("            there is no receiver \"%s\"\n", device.c_str()); return 2; }
        if (!armod::allowed_on(m.devices, *d)) { std::printf("            NOT FOR THIS RECEIVER: its \"devices\" does not list %s or soc:%s\n", d->id, d->soc); bad++; }
    }
    if (!old_ways && !m.own_process()) {
        std::printf("api         %s: a mod is written for \"api\": \"2.0\" with \"engine\": \"luau\". The older way is not played any more\n", m.engine != "luau" ? "a program of its own" : m.api.c_str());
        std::printf("RESULT      1 THING TO PUT RIGHT (above)\n");
        return 1;
    }
    if (!armod::runs_here(m, &why)) { std::printf("api         %s (this checker has api %s)\n", why.c_str(), armod::kApiText); bad++; }
    size_t bytes = 0;
    for (const auto& f : pkg->files) bytes += f.second.size();
    std::printf("files       %zu, %zu bytes\n", pkg->files.size(), bytes);
    // Its sounds. (Those that cannot be played are notes above.)
    if (pkg->sounds) {
        size_t made = 0;
        std::string all;
        for (const auto& e : pkg->sounds->sounds) {
            made += armod::size_of_sound(e.second);
            all += (all.empty() ? "" : ", ") + e.first + (e.second.file() ? " (file)" : "") + (e.second.loop ? " (loop)" : "");
        }
        std::printf("sounds      %zu, %.1f MB of 16 once made: %s\n", pkg->sounds->sounds.size(), (double)made / (1 << 20), all.c_str());
    } else std::printf("sounds      none of its own: the goggles' are played\n");
    // Its pictures on the AR page. (One that cannot be shown is a note above, and is not among the files here.)
    if (const std::string* c = pkg->file("cover.jpg")) {
        int cw = 0, ch = 0;
        armod::jpeg_size(*c, &cw, &ch);
        size_t more = 0;
        for (const auto& f : pkg->files) more += f.first.compare(0, 6, "cover-") == 0;
        std::printf("cover       ok: %d x %d, %zu KB%s%s\n", cw, ch, (c->size() + 1023) / 1024, more ? (", and " + std::to_string(more) + " for its options").c_str() : "",
                    std::abs(cw * 9 - ch * 16) > 32 ? "; it is not 16 to 9, so its edges are cut off" : "");
    } else std::printf("cover       none: the AR page shows a drawing instead (cover.jpg, 1280 x 720: see MOD.md, Its picture)\n");

    for (const armod::ContentMap& c : m.content) {
        std::string all;
        for (const armod::ContentItem& i : c.items) all += (all.empty() ? "" : ", ") + i.id;
        std::printf("maps        content.%s \"%s\", made in the Companion's Map Editor: %s (fly one: --map file.json)\n", c.id.c_str(), c.name.c_str(), all.c_str());
    }
    // ---- its options: what the goggles draw on the game's page, and what --set can give
    using Setting = armod::Manifest::Setting;
    if (!m.settings.empty()) {
        size_t wide = 2, wide_v = 0, wide_d = 0;
        for (const Setting& st : m.settings) {
            wide = std::max(wide, st.id.size());
            wide_v = std::max(wide_v, values_of(st).size());
            wide_d = std::max(wide_d, st.says(st.def).size());
        }
        std::printf("options     %zu, on the game's page in the goggles and in the Companion (fly another value: --set id=value)\n", m.settings.size());
        for (const Setting& st : m.settings) {
            if (st.kind == Setting::kPage) { std::printf("            %-*s  page\n", (int)wide, st.id.c_str()); continue; }
            std::printf("            %-*s  %-6s  %-*s  default %-*s%s\n", (int)wide, st.id.c_str(), st.kind_name(), (int)wide_v, values_of(st).c_str(),
                        st.difficulty ? (int)wide_d : 0, st.says(st.def).c_str(), st.difficulty ? "  difficulty: a best of its own for each" : "");
        }
        for (const Setting& st : m.settings) {
            if (st.kind == Setting::kPage) {
                if (!m.page(st)) {
                    std::printf("options     \"%s\": \"kind\": \"page\" opens a page of the goggles' own: there is \"courses\", for a mod with \"uses\": [\"courses\"]. The goggles would refuse this mod\n", st.id.c_str());
                    bad++;
                }
                continue;
            }
            if (st.help.empty()) std::printf("note        option \"%s\" has no \"help\": one line, read while its row has the cursor\n", st.id.c_str());
            if (m.engine != "program" && st.id != "art_style" && !reads_setting(*pkg, st.id))
                std::printf("note        no script has %s in it: an option that is not read changes nothing\n",
                            (st.id.find('-') == std::string::npos ? "settings." + st.id : "settings[\"" + st.id + "\"]").c_str());
        }
    }
    // (--set: each must be one of them, and one of its values - said before anything is flown)
    std::vector<std::pair<const Setting*, int>> chosen;
    for (const auto& set : sets) {
        const Setting* st = m.setting(set.first);
        int value = 0;
        std::string all, wrong;
        for (const Setting& o : m.settings)
            if (o.kind != Setting::kPage) all += (all.empty() ? "" : ", ") + o.id;
        if (!st || st->kind == Setting::kPage) {
            std::printf("--set       the mod has no option \"%s\". %s\n", set.first.c_str(), all.empty() ? "It has none (they go under \"settings\" in mod.json)" : ("Its options: " + all).c_str());
            return 2;
        }
        if (!value_of(*st, set.second, &value, &wrong)) {
            std::printf("--set       \"%s\" is not a value of %s: %s\n", set.second.c_str(), st->id.c_str(), wrong.c_str());
            return 2;
        }
        chosen.push_back({ st, value });
    }

    // ---- its script, loaded as the goggles load it
    auto src = std::make_shared<armod::ScriptSource>();
    src->pkg = pkg;
    src->key = pkg->key();
    const bool is_program = m.engine == "program";
    const char* const rules = is_program ? "program  " : "main.luau";
    if (is_program) {
        std::string built;
        for (const auto& f : pkg->files)
            if (f.first.compare(0, 4, "bin/") == 0) built += std::string(built.empty() ? "" : ", ") + f.first.substr(4, f.first.find('/', 4) - 4);
        std::printf("program     built for: %s\n", built.empty() ? "no receiver yet (a release builds it)" : built.c_str());
        if (program.empty()) {
            // The one built for the goggles is not one this computer runs: everything but the flight.
            std::printf("            not flown: --program <its build for this computer>\n");
            std::printf(bad ? "RESULT      %d THINGS TO PUT RIGHT (above)\n" : "RESULT      OK (not flown)\n", bad);
            return bad ? 1 : 0;
        }
        FILE* f = std::fopen(program.c_str(), "rb");
        char buf[65536];
        size_t n;
        while (f && (n = std::fread(buf, 1, sizeof(buf), f)) > 0 && src->run.elf.size() < (16u << 20)) src->run.elf.append(buf, n);
        if (f) std::fclose(f);
        if (src->run.elf.empty()) { std::printf("--program   cannot read \"%s\"\n", program.c_str()); return 2; }
        src->run.file = program;
        src->run.all_walls = false;
        src->run.box.answer_ms = 2000;   // (here every answer is waited for, so that the same flight plays the same way; how long each took is said below)
        src->run.box.late_s = 4;
    }
    const bool own = m.own_process();
    armod::Saves saves;
    if (own) {
        armod::mod_host_file = this_file();
        src->run.all_walls = false;
        src->run.wait_load = true;
        src->run.saves = &saves;
        if (!saved_file.empty()) {
            std::ifstream in(saved_file, std::ios::binary);
            saves.put_saved(m.id, std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()));
        }
        src->run.box.answer_ms = 2000;
        src->run.box.late_s = 4;
    }
    Games games;
    games.set(GameId::kMod, seed, src);   // (with its dice, as the goggles give them)
    armod::ScriptGame& game = static_cast<armod::ScriptGame&>(*games.game());
    if (!sounds.empty()) {   // (those the script makes among them)
        ::mkdir(sounds.c_str(), 0755);
        const auto all = game.sound_set();
        for (const auto& e : all ? all->sounds : std::map<std::string, sound::SoundSource>())
            if (!sound::write_wav(sounds + "/" + e.first + ".wav", sound::make(e.second))) { std::fprintf(stderr, "%s: cannot be written to\n", sounds.c_str()); return 2; }
        std::printf("sounds      to listen to, as the goggles make them: %s/*.wav\n", sounds.c_str());
    }
    game.keep_log(true, 4000);
    if (game.stopped()) {
        std::printf("%s   DOES NOT %s\n  %s\n", rules, is_program ? "START" : "LOAD", game.vm().why_text().c_str());
        return 1;
    }
    if (is_program) std::printf("program     starts, in a box with these walls here: %s (the goggles add: its own names, user nobody)\n", game.walls().empty() ? "none" : game.walls().c_str());
    else if (own) {
        std::printf("main.luau   loads, in a process of its own; its box here: %s\n", game.walls().empty() ? "none" : game.walls().c_str());
        const armod::ModScene& w = *game.scene();
        if (!w.models().empty()) std::printf("models      %zu, %.1f MB of %zu with their pictures\n", w.models().size(), (double)w.bytes() / (1 << 20), armod::ModScene::kMostBytes >> 20);
        for (const auto& e : w.models()) {
            const auto& o = e.second;
            std::printf("            %u: %d triangles, %zu pictures", e.first, o.triangles[0], (size_t)o.pictures());
            if (o.mesh) std::printf(", made by the script");
            if (o.joints) std::printf(", %d joints, %zu animations, within %.1f m of its middle whatever it plays", o.joints, o.clip.size(), o.radius);
            std::printf("\n");
            if (o.triangles[0] > armod::ModScene::kMostTriangles / 4)
                std::printf("note        model %u has %d triangles: all that is drawn in one picture is %d, so few of it can be seen at once\n", e.first, o.triangles[0], armod::ModScene::kMostTriangles);
        }
    }
    if (own && !game.scene()->looks().empty()) {
        for (const auto& l : game.scene()->looks()) {
            std::printf("shader      %u: about %.1f of the %.0f ns a place in the picture it may take\n", l.first, l.second.ns, armod::kMostNs);
            if (l.second.ns > 0.7 * armod::kMostNs) std::printf("note        shader %u may be too slow for the goggles, which would then not run the mod: they time it, this is an estimate. Fewer turns of its loops, fewer texture2D\n", l.first);
        }
        std::printf("note        shaders are built and timed on the goggles only: here their text was read, and the pictures show things without them\n");
    }
    if (!is_program && !own) std::printf("main.luau   loads: %zu KB of the %zu it may use\n", game.vm().peak() >> 10, game.vm().limits().heap >> 10);
    if (game.listens("box_trick") && !m.wants("tricks")) std::printf("note        a trick_box reads no trick: that takes \"uses\": [\"tricks\"] in mod.json\n");
    if (game.listens("trick") && !m.wants("tricks")) std::printf("note        mode.trick is never called: that takes \"uses\": [\"tricks\"] in mod.json\n");
    for (const char* e : { "gate", "lap", "lap_start" })
        if (game.listens(e) && !m.wants("courses")) std::printf("note        mode.%s is never called: that takes \"uses\": [\"courses\"] in mod.json\n", e);
    // The options asked for, given as the goggles give them: on the ground, before the flight.
    for (const auto& c : chosen) {
        const bool same = c.second == c.first->def;
        game.set_setting(c.first->id, c.second);
        std::printf("set         %s = %s%s\n", c.first->id.c_str(), c.first->says(c.second).c_str(),
                    same ? " (its default: nothing changes)" : "");
        if (game.stopped()) {
            std::printf("main.luau   STOPPED when %s changed (mode.settings_changed)\n  %s\n", c.first->id.c_str(), game.vm().why_text().c_str());
            return 1;
        }
    }
    // A map of the pilot's, given as the goggles give it: on the ground, and again with the take-off (below).
    ar::GameMap map;
    if (!map_file.empty()) {
        std::ifstream in(map_file, std::ios::binary);
        std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()), why = "it cannot be read";
        auto read = std::make_shared<armod::MapFile>();
        const armod::ContentMap* of = nullptr;
        for (const armod::ContentMap& c : m.content)
            if (!of && armod::read_map(text, m.id, c, read.get(), &why)) of = &c;
        if (m.content.empty()) why = "the mod takes none (they go under \"content\" in mod.json)";
        if (!of || is_program) { std::printf("--map       \"%s\": %s\n", map_file.c_str(), is_program ? "a program gets no maps yet" : why.c_str()); return 2; }
        map = { of->id, read, false, 0, 0 };   // (its take-off is this one)
        game.set_map(0, map, ar::MapPlace::kHere, {}, false);
        std::printf("map         content.%s = \"%s\", %zu things\n", of->id.c_str(), read->name.c_str(), read->things.size());
        if (game.stopped()) { std::printf("main.luau   STOPPED when it got the map (mode.content_changed)\n  %s\n", game.vm().why_text().c_str()); return 1; }
    }
    if (fly_s <= 0) {
        std::printf(bad ? "RESULT      %d THINGS TO PUT RIGHT (above)\n" : "RESULT      OK (not flown)\n", bad);
        return bad ? 1 : 0;
    }

    // ---- flown
    Field f;
    f.known = true;
    f.radius = 120;
    f.limit = 120;
    const bool room = where == "room";
    if (where == "area") f.play.set(square(60));
    if (room) { f.room.on = true; f.room.size = 8; }
    if (room && !m.plays_by("indoor")) std::printf("note        its \"plays\" does not list \"indoor\": the goggles would not offer it in a room\n");
    std::printf("\nflight      %.0f s %s, seed %u; the pilot: %s\n", fly_s, room ? "in a room 8 m across, without GPS" : where == "area" ? "in a play area 120 m across" : "over an open field",
                seed, how == "targets" ? "flies to what the mod puts up" : how == "hover" ? "stays where it is" : how == "wander" ? "flies about, ignoring the mod" : "flies out of the field");
    Lens lens = Lens::fisheye_hfov(1280, 720, 150);
    f.lens = lens;
    f.angle_mode = angle_mode;
    armod::ModScene::flat_triangles = armod::ModScene::kMostTriangles;
    if (!pictures.empty()) { std::error_code ec; std::filesystem::create_directories(pictures, ec); }
    SceneState st;
    Pilot q;
    std::unique_ptr<ar_pilot::MadeUpCourse> course;
    if (game.on_course()) {
        course.reset(new ar_pilot::MadeUpCourse);
        std::printf("course      it is flown over the pilot's own: here a made-up one of %zu gates\n", course->gates.size());
    }
    const double up = room ? 1.2 : 10, speed = room ? 1.5 : 12;
    GameText said;
    std::string title, sub, flash;
    size_t logged = 0;
    int shots = 0, pictures_n = 0;
    if (map.map) game.set_map(0, map, ar::MapPlace::kHere, {}, true);
    double next_shot = 2, worst_t = 0, read_t = -1e9;
    int worst = 0;
    auto report = [&] {
        const std::vector<std::string>& log = game.log();
        if (!quiet)
            for (; logged < log.size(); logged++)
                if (log[logged].find("  hud.title ") == std::string::npos && log[logged].find("  hud.sub ") == std::string::npos)   // (said below, as the pilot reads it)
                    std::printf("  %s\n", log[logged].c_str());
        logged = log.size();
    };
    auto look = [&] {
        static_cast<const Game&>(game).text(q.t, true, &said);
        if (course && !game.speaks(q.t)) course->says(q.t, q.p, &said);
        // (when only numbers change - a clock, a distance - one line a second)
        auto shape = [](std::string s) { for (char& c : s) if (std::isdigit((unsigned char)c)) c = '#'; return s; };
        const bool other = shape(title) != shape(said.title) || shape(sub) != shape(said.sub);
        if (!quiet && (title != said.title || sub != said.sub) && (other || q.t - read_t >= 1)) {
            read_t = q.t;
            title = said.title;
            sub = said.sub;
            std::printf("  %8.2f  the pilot reads: %s | %s%s\n", q.t, said.title, said.sub, said.warn ? "  (in amber)" : "");
        }
        if (game.vm().worst() > worst) { worst = game.vm().worst(); worst_t = q.t; }
    };
    auto shot = [&] {
        if (pictures.empty()) return;
        Mesh2D mesh;
        static_cast<const Game&>(game).draw(q.t, Pen(lens, q.pose(), 0.5f, &mesh), st);
        Image img(lens.w, lens.h);
        if (course && !game.draws_course()) {
            Scene gates;
            course->draw(lens, q.pose(), q.t, &gates);
            img.mesh(gates.mesh);
        }
        img.mesh(mesh);
        Scene words;
        static_cast<const Game&>(game).labels(q.t, Pen(lens, q.pose(), 0.5f, &mesh), st, &words);
        for (int i = 0; i < words.labels; i++) {
            const Label& l = words.label[i];
            const int size = std::max(1, (int)std::lround(l.size * lens.h / 1080 / 7));
            img.text(l.text, (int)l.x - Image::wide(l.text, size) / 2, (int)l.y - 4 * size, size, l.colour.r, l.colour.g, l.colour.b);
        }
        static_cast<const Game&>(game).text(q.t, true, &said);
        if (course && !game.speaks(q.t)) course->says(q.t, q.p, &said);
        img.text(said.title, (lens.w - Image::wide(said.title, 5)) / 2, 40, 5, 1, 1, 1);
        img.text(said.sub, (lens.w - Image::wide(said.sub, 3)) / 2, 90, 3, said.warn ? 1.0f : 0.85f, said.warn ? 0.72f : 0.9f, said.warn ? 0.15f : 0.95f);
        if (said.flash[0]) img.text(said.flash, (lens.w - Image::wide(said.flash, 6)) / 2, 240, 6, said.good ? 0.3f : 1.0f, said.good ? 1.0f : 0.5f, 0.3f);
        if (said.bar >= 0)
            for (int x = 440; x < 440 + (int)(400 * said.bar); x++)
                for (int y = 124; y < 132; y++) { float* p = &img.rgb[((size_t)y * img.w + x) * 3]; p[0] = p[1] = p[2] = 0.95f; }
        char name[64], note[96];
        std::snprintf(note, sizeof(note), "T %.1f S   HEIGHT %.0f M   %s", q.t, -q.p.z, m.name.c_str());
        img.text(note, 20, lens.h - 30, 2, 0.8f, 0.8f, 0.8f);
        std::snprintf(name, sizeof(name), "/%s-%03d.png", m.id.c_str(), ++shots);
        if (img.save(pictures + name)) pictures_n++;
        else std::printf("  could not write %s%s\n", pictures.c_str(), name);
    };
    look();
    if (place > 0) static_cast<Game&>(game).set_place(q.t, place, f.home);   // (as a field the pilot has flown at before)
    if (static_cast<const Game&>(game).wants_ground()) {   // (some pictures before the take-off)
        for (int i = 0; i < 150 && !game.stopped(); i++) {
            if (course) course->step(game, q.t, q.p);
            game.rest(q.t, q.pose(), f);
            q.to(q.p, 0.1, true);
            report();
            if (i == 100) shot();
        }
    }
    int most_copies = 0, plain = 0, most_things = 0, most_tri = 0, left_out = 0, covers = 0;
    double most_cover = 0;
    Mesh2D measured;
    Vec3 roam{ 40, 0, -up };
    bool stopped = false;
    while (q.t < fly_s && !stopped) {
        game.trigger(game.takes_trigger() && std::fmod(q.t, 4) < 1);   // (a mod that has the pilot's button: held for a second, now and then)
        Vec3 to;
        bool has = game.targets(&to, 1) > 0;
        if (course && !has) { to = course->next(q.p); has = true; }
        if (-q.p.z < up - 0.5 && q.t < 4) q.to({ q.p.x, q.p.y, -up }, room ? 1 : 6);                 // up first
        else if (how == "targets" && has) q.to(to, speed);
        else if (how == "away") q.to({ f.radius + 80, 0, -up }, 15);
        else if (how == "wander" || (how == "targets" && !room)) {
            if (norm(roam - q.p) < 8) roam = { 50 * std::cos(q.t * 0.7), 50 * std::sin(q.t * 0.45) + 10, -up - 4 * std::sin(q.t * 0.2) };
            if (room) q.to({ 1.5 * std::cos(q.t * 0.5), 1.5 * std::sin(q.t * 0.5), -up }, 1);
            else q.to(roam, speed);
        } else q.to(q.p, 1, true);
        f.flown.add(q.p);
        if (f.room.on) f.room.hold(f.home, q.p);
        if (course) course->step(game, q.t, q.p);
        static_cast<Game&>(game).step(q.t, q.pose(), f);
        if (own) {
            const armod::ModScene& w = *game.scene();
            int tri = 0;
            for (const auto& p : w.place(q.t, Pen(lens, q.pose(), 0.5f, &measured))) tri += p.model->triangles[p.level];
            most_things = std::max(most_things, w.count());
            most_copies = std::max(most_copies, w.copies());
            plain += w.plain() > 0;
            most_tri = std::max(most_tri, tri);
            double middle = 0;
            const double cover = w.cover(Pen(lens, q.pose(), 0.5f, &measured), &middle);
            most_cover = std::max(most_cover, cover);
            left_out += w.left_out() > 0;
            covers += cover > 0.5 || middle > 0.5;
        }
        report();
        look();
        if (q.t >= next_shot) { shot(); next_shot += every; }
        stopped = game.stopped();
    }
    if (!stopped && how != "away")
        for (const std::string& s : game.unplaced(5)) std::printf("note        %s\n", s.c_str());
    if (!stopped) {
        static_cast<Game&>(game).landed(q.t);
        report();
        for (int i = 0; i < 60 && static_cast<const Game&>(game).wants_ground() && !game.stopped(); i++) {   // (it stands there)
            q.to(q.p, 0.1, true);
            if (course) course->step(game, q.t, q.p);
            game.rest(q.t, q.pose(), f);
            report();
        }
        if (!static_cast<const Game&>(game).wants_ground()) q.t += 1;
        look();
        shot();
        stopped = game.stopped();   // (mode.land may be what stops it)
    }
    if (own) {
        std::printf("\ncost        at the most %d things and %d triangles in a picture (of %d and %d); %.0f%% of a picture covered\n", most_things, most_tri, armod::wire::kMostItems, armod::ModScene::kMostTriangles, 100 * most_cover);
        if (most_copies) std::printf("            and %d of %d in crowds\n", most_copies, armod::wire::kMostCopies);
        if (plain) std::printf("note        in %d pictures its shaders covered more than there is time for: the farthest things would be drawn without theirs\n", plain);
        if (left_out) std::printf("note        there were too many triangles, or pieces, in %d pictures: the farthest things were left out\n", left_out);
        if (covers) std::printf("note        in %d pictures its things covered half of the view, or half of its middle: can the pilot still see where to fly? We look at this before a mod is listed\n", covers);
        const std::string kept = saves.get(m.id).saved;
        if (!kept.empty()) std::printf("saved       %zu bytes, of %zu%s\n", kept.size(), armod::Saves::kMost, saved_file.empty() ? " (--saved file: to fly again with them)" : "");
        if (!saved_file.empty() && !(std::ofstream(saved_file, std::ios::binary | std::ios::trunc) << kept)) std::printf("--saved     cannot write \"%s\"\n", saved_file.c_str());
        if (game.scene()->refused()) std::printf("note        %d times a thing was left out for its figures\n", game.scene()->refused());
    }
    else std::printf("\ncost        at the most %d steps in a picture (at %.1f s) of the %d a mod may take; memory %zu KB at its most, of %zu\n", worst, worst_t,
                game.vm().limits().frame_steps, game.vm().peak() >> 10, game.vm().limits().heap >> 10);
    if (!game.program() && !own) std::printf("time        %.2f ms the slowest picture on this computer, of the %.0f ms a mod may take; the goggles are several times slower\n", game.vm().slowest_ms(), game.vm().limits().frame_ms);
    if (game.vm().making_ms() > 0.05) std::printf("            and %.2f ms the slowest at making its world, which is not counted\n", game.vm().making_ms());
    if (!own && worst > game.vm().limits().frame_steps / 2) std::printf("note        over half of what a picture allows: on a bad day the goggles would stop it. Do less in update\n");
    if (game.program() || own) {
        std::printf("answers     %.3f ms each as a rule on this computer, %.2f the slowest; the goggles wait %.0f ms a picture, and are several times slower\n", game.usual_ms(),
                    game.slowest_ms(), armod::BoxLimits().answer_ms);
        if (game.usual_ms() > armod::BoxLimits().answer_ms / 2) std::printf("note        that is slow: on the goggles its answers would come a picture late, or it would be stopped. Do less in one event\n");
    }
    if (pictures_n) std::printf("pictures    %d in %s (%s-001.png ...): sky and grass stand in for the camera\n", pictures_n, pictures.c_str(), m.id.c_str());
    if (game.log().size() >= 4000) std::printf("note        the list above was cut at 4000 lines\n");
    if (stopped) {
        std::printf("RESULT      STOPPED at %.2f s: %s\n            the pilot would read: MOD STOPPED | %s\n", q.t, game.vm().why_text().c_str(), said.sub);
        return 1;
    }
    std::printf(bad ? "RESULT      FLEW, BUT %d THINGS TO PUT RIGHT (above)\n" : "RESULT      OK\n", bad);
    return bad ? 1 : 0;
}
