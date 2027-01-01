#include "hud/ar_mods_page.hpp"

#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "armod/devices.hpp"
#include "armod/mod_kinds.hpp"
#include "armod/script_game.hpp"
#include "armod/unzip.hpp"
#include "hud/base64.hpp"

namespace {

const char* const kComing = "/.coming.zip.new";   // a zip on its way, in the folder it is to stay in

// Plain letters only, for a line of the list: whatever a mod's maker wrote.
std::string plain(const std::string& s, size_t most) {
    std::string out;
    for (char c : s)
        if (c >= 0x20 && c <= 0x7e && out.size() < most) out += c;
    return out;
}

bool under(const std::string& path, const std::string& dir) {
    return !dir.empty() && path.size() > dir.size() + 1 && path.compare(0, dir.size() + 1, dir + "/") == 0 && path.find("/../") == std::string::npos;
}

}  // namespace

bool ArModsPage::ours(const std::string& path, const std::string& card_dir) const { return under(path, dir_) || under(path, card_dir); }

void ArModsPage::drop() {
    if (!coming_.empty()) unlink(coming_.c_str());
    coming_.clear();
    have_ = 0;
    sum_ = 0;
    next_ = 0;
}

std::string ArModsPage::refuse(const std::string& why) {
    last_ = plain(why, 600);
    return last_.substr(0, 63);
}

bool ArModsPage::text(const std::string& which, std::string* out) {
    out->clear();
    if (!which.empty()) return false;
    // One that stopped coming when the goggles were switched off: up to 32 MB that nothing reads.
    if (!next_ && (!busy || busy().empty()))
        for (const std::string& home : { dir_, card ? card() : std::string() })
            if (!home.empty()) unlink((home + kComing).c_str());
    const armod::Device& dev = *device;
    for (const armod::ModKind& k : armod::kModKinds) {
        const bool takes = k.here && (std::strcmp(k.id, armod::kArGame) || dev.ar);   // (an AR game: where there is AR)
        *out += std::string(takes ? "takes." : "later.") + k.id + ": " + k.title + "\n";
    }
    *out += std::string("api: ") + armod::kApiText + "\n";
    *out += std::string("device: ") + dev.id + "\nsoc: " + dev.soc + "\n";
    const bool on_card = card && !card().empty();
    *out += "most: " + std::to_string(on_card ? kMostZip : kMostHere) + "\n";
    // What an AR game's rules may be here: a script, and where there is AR and a box for it, a program of its own.
    *out += std::string("engines: luau") + (armod::Library::old_ways && dev.ar && armod::Process::possible() ? " program" : "") + "\n";
    *out += "updates: own\n";   // (a newer one of a game that came with them goes on in its place)
    *out += std::string("keeps: ") + (on_card ? "card" : "goggles") + "\n";
    const std::shared_ptr<const armod::Library> all = mods ? mods() : nullptr;
    if (all)
        for (const armod::Mod& m : all->mods()) {
            if (!m.pkg) continue;   // (a file in the folder that is no mod: nothing to call it by)
            const std::string id = m.id, version = plain(m.pkg->m.version, 24);
            if (m.pkg->builtin) *out += "own." + id + ": " + (m.included.empty() ? version : m.included) + "\n";
            if (!m.pkg->builtin || !m.included.empty()) {
                *out += "mod." + id + ": " + version + " " + m.pkg->mark() + (m.ok() ? " ok\n" : " bad\n");
                if (!m.ok()) *out += "why." + id + ": " + plain(m.problem, 60) + "\n";
                *out += "by." + id + ": " + plain(m.pkg->m.author, 40) + "\n";
                if (!under(m.path, dir_)) *out += "at." + id + ": card\n";
                *out += "of." + id + ": " + plain(m.kind, 16) + "\n";
                // (worked out only where it decides something: else the one its release named, which it was held to as it came)
                const std::string sum = m.pkg->sum.empty() ? armod::from_sum(m.from) : m.pkg->sum;
                if (!sum.empty()) *out += "sum." + id + ": " + sum + "\n";
                if (!m.from.empty()) *out += "from." + id + ": " + plain(m.from, armod::kMostFrom) + "\n";
            }
            *out += "name." + id + ": " + plain(m.name, 40) + "\n";
        }
    const std::string now = chosen ? chosen() : "";
    if (!now.empty()) *out += "now: " + now + "\n";
    if (!last_.empty()) *out += "last: " + last_ + "\n";
    return true;
}

std::string ArModsPage::change(const std::string& what, const std::string& body) {
    std::istringstream in(what);
    std::string word, a, b, more;
    in >> word >> a >> b;
    if (in >> more) return refuse("the goggles do not know that request");
    const std::string why = busy ? busy() : "";
    if (!why.empty()) return refuse(why);
    if (word == "from") {   // where the zip on its way is from: kept as said, shown in the list
        const std::string all = a + (b.empty() ? "" : " " + b);
        // (a release: github:owner/repo@TAG sha256:<64 hex>; from before releases: github:owner/repo@<commit> REF)
        if (!next_ || a.size() <= 8 || !armod::from_ok(all) || (b.compare(0, 7, "sha256:") == 0 && armod::from_sum(all).empty())) return refuse("the goggles do not know that request");
        from_ = all;
        return "";
    }
    if (word == "begin") {
        char* end = nullptr;
        const unsigned long long size = std::strtoull(a.c_str(), &end, 10);
        if (a.empty() || *end || b.size() != 8 || b.find_first_not_of("0123456789abcdef") != std::string::npos) return refuse("the goggles do not know that request");
        drop();
        from_.clear();
        const std::string card_dir = card ? card() : std::string(), home = card_dir.empty() ? dir_ : card_dir;
        if (size == 0 || size > kMostZip) return refuse("that zip is too large: a mod has " + std::to_string(kMostZip >> 20) + " MB at the most");
        if (card_dir.empty() && size > kMostHere) return refuse("without an SD card in, a mod has " + std::to_string(kMostHere >> 20) + " MB at the most: put a card in");
        std::error_code ec;
        std::filesystem::create_directories(home, ec);
        const auto room = std::filesystem::space(home, ec);
        if (!ec && room.available < size + (1u << 20)) return refuse(card_dir.empty() ? "there is no room for it on the goggles" : "there is no room for it on the SD card");
        coming_ = home + kComing;
        // (open only while it is written to: one that stops coming must not keep the card from USB Storage)
        std::FILE* to = std::fopen(coming_.c_str(), "wb");
        if (!to || std::fclose(to) != 0) { drop(); return refuse("it could not be written on the goggles"); }
        size_ = (size_t)size;
        crc_ = (uint32_t)std::strtoul(b.c_str(), nullptr, 16);
        next_ = 1;
        last_.clear();
        return "";
    }
    if (word == "part") {
        if (!next_ || a != std::to_string(next_) || !b.empty()) { drop(); return refuse("the parts did not come in order: send it again"); }
        std::string part;
        if (!unbase64(body, &part) || part.size() > size_ - have_) { drop(); return refuse("a part was not as it was sent: send it again"); }
        std::FILE* to = std::fopen(coming_.c_str(), "r+b");   // (not made anew: another card may be in by now)
        const bool there = to && std::fseek(to, 0, SEEK_END) == 0 && std::ftell(to) == (long)have_;
        const bool written = there && std::fwrite(part.data(), 1, part.size(), to) == part.size();
        const bool closed = to && std::fclose(to) == 0;
        if (!written || !closed) { drop(); return refuse("it could not be written: is the SD card in, and has it room?"); }
        sum_ = armod::crc32((const uint8_t*)part.data(), part.size(), sum_);
        have_ += part.size();
        next_++;
        return "";
    }
    if (word == "install" && a.empty()) {
        const std::string wrong = install();
        drop();
        from_.clear();
        if (!wrong.empty()) return refuse(wrong);
        last_.clear();
        if (changed) changed();
        return "";
    }
    if (word == "delete" && !b.empty()) {
        const std::shared_ptr<const armod::Library> all = mods ? mods() : nullptr;
        const armod::Mod* m = all ? all->put_on(a) : nullptr;
        if (!m) return refuse("that mod is not one put on the goggles");
        if (m->pkg->mark() != b) return refuse("it has changed on the goggles: read the list again");
        if (!ours(m->path, card ? card() : std::string())) return refuse("it is on the SD card, which cannot be written now");
        std::error_code ec;
        std::filesystem::remove_all(m->path, ec);
        if (ec) return refuse("it could not be taken off");
        armod::write_from(m->path, "");
        armod::allow_program(dir_ + "/.programs", a, "");
        if (chosen && choose && chosen() == a) choose("");
        last_.clear();
        if (changed) changed();
        return "";
    }
    if (word == "choose" && !a.empty() && b.empty()) {
        if (!choose || !choose(a == "none" ? "" : a)) return refuse("that mod cannot be played on this receiver");
        last_.clear();
        return "";
    }
    return refuse("the goggles do not know that request");
}

// What has come, checked as a whole and put where the mods are read from. "": done.
std::string ArModsPage::install() {
    if (!next_ || have_ != size_ || sum_ != crc_) return "the zip did not come whole: send it again";
    std::FILE* zip = std::fopen(coming_.c_str(), "r+b");
    const bool written = zip && fsync(fileno(zip)) == 0;
    const bool closed = zip && std::fclose(zip) == 0;
    if (!written || !closed) return "it could not be written on the goggles";
    auto pkg = std::make_shared<armod::Package>();
    std::string why;
    armod::PackageLimits most;
    most.assets_left = true;             // (its models and pictures are read from the file, by the mod's own process below)
    if (!armod::load_zip(coming_, most, pkg.get(), &why)) return why;
    pkg->sum = armod::zip_sum(coming_);
    if (pkg->sum.empty()) return "it could not be read again: is the SD card in?";
    const armod::Manifest& m = pkg->m;
    // A kind these goggles do not take (a theme, for now) or do not know: said plainly, and nothing is put on.
    if (const std::string other = armod::kind_refusal(m); !other.empty()) return other;
    if (m.kind == armod::kArGame && !device->ar) return "this is an AR game: this receiver has no AR";
    if (!armod::runs_here(m, &why)) return "this mod " + std::string(why == "NEEDS A NEWER fpvOS" ? "needs a newer fpvOS than these goggles have" : "was made for an older fpvOS");
    if (!armod::allowed_on(m.devices, *device))
        return std::string("this mod is not for this receiver: its \"devices\" does not list ") + device->id + " or soc:" + device->soc;
    if (m.kind == armod::kArGame && !armod::Library::old_ways && !m.own_process())
        return m.engine == "program" ? "a mod with a program of its own is not played by this fpvOS" : "this mod was made for an older fpvOS (its \"api\" is " + m.api + "): it needs a newer version of it";
    // A release names its zip: what came must be that one.
    const std::string named = armod::from_sum(from_);
    if (!named.empty() && named != pkg->sum) return "the zip is not the one that release names: nothing was put on";
    if (m.engine == "program") {
        if (!armod::Process::possible()) return "this receiver does not run a mod's own program";
        if (!pkg->program_for(device->soc)) return std::string("this mod has no built program for this receiver (bin/") + device->soc + "/main)";
        // Whose program it is cannot be seen from the zip: only one that comes as a release, named by the Companion, is put on.
        if (named.empty()) return "a mod with a program of its own is put on from its release on GitHub, with the Companion's Mods page";
    }
    const std::shared_ptr<const armod::Library> all = mods ? mods() : nullptr;
    const armod::Mod *own = all ? all->came(m.id) : nullptr, *was = all ? all->put_on(m.id) : nullptr;
    if (own) {   // Only a newer one of that very game, from its own repository's releases.
        if (!armod::from_home(m.id, from_)) return "\"" + m.id + "\" is the id of a game that came with the goggles: a mod needs one of its own";
        if (m.engine != "luau") return "a game that comes with the goggles has no program of its own";
        const std::string& came = own->included.empty() ? own->pkg->m.version : own->included;
        if (armod::version_order(m.version, came) <= 0) return "these goggles came with " + came + " of it already";
    }
    const bool vouched = m.engine == "program" || own;
    const std::string card_dir = card ? card() : std::string(), home = card_dir.empty() ? dir_ : card_dir;
    if (was && !ours(was->path, card_dir)) return "a mod \"" + m.id + "\" is on the SD card, which cannot be written now";
    {   // Would it be stopped as soon as it is chosen? Then it is not worth putting on.
        armod::ProgramRun run;
        run.wait_load = true;        // (a script of its own process: with its models)
        armod::ScriptGame trial(pkg, armod::VmLimits(), run);
        if (trial.stopped()) return std::string(m.engine == "program" ? "its program does not start: " : "its script does not load: ") + trial.vm().why_text();
    }
    if (!under(coming_, home)) return "the SD card was put in or taken out meanwhile: send it again";
    // (asked again: the trial above can take a while, and what follows waits for the card)
    if (const std::string now = busy ? busy() : ""; !now.empty()) return now;
    std::error_code ec;
    const std::string to = home + "/" + m.id + ".zip";
    if (std::rename(coming_.c_str(), to.c_str()) != 0) return "it could not be written on the goggles";
    coming_.clear();
    if (was && was->path != to) {   // (the same mod as a folder, or in the other place, from before: only once the new one is there)
        std::filesystem::remove_all(was->path, ec);
        armod::write_from(was->path, "");
    }
    armod::write_from(to, from_);   // (none said: one put on from a zip has no such place, whatever the one before had)
    std::filesystem::create_directories(dir_, ec);
    if (!armod::allow_program(dir_ + "/.programs", m.id, vouched ? pkg->sum : std::string()) && vouched)
        return "it was put on, but the goggles could not note that it may run: put it on again";
    sync();
    std::printf("mods: %s %s put on %s (%zu bytes)\n", m.id.c_str(), plain(m.version, 24).c_str(), card_dir.empty() ? "the goggles" : "the SD card", size_);
    return "";
}
