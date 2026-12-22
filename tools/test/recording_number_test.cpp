// Recordings made with no clock (the time reads as 1970 after every boot)
// carry a number that only grows, and the gallery, the card's clean-up and
// the labels go by it.
#include "dvr/dvr_library.hpp"
#include "dvr/writer.hpp"
#include "ui/gallery_strip.hpp"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <unistd.h>
namespace fs = std::filesystem;
namespace {
void check(bool ok, const char* what) { if (!ok) throw std::runtime_error(what); }
void touch(const fs::path& p, time_t mtime) {
    std::ofstream(p) << "x";
    struct timeval tv[2] = {{mtime, 0}, {mtime, 0}};
    utimes(p.c_str(), tv);
}
}
int main() try {
    const fs::path dir = fs::temp_directory_path() / ("recording_number_test." + std::to_string(getpid()));
    fs::create_directories(dir);
    check(!dvr_lib::mounted(dir.string()) && !dvr_lib::mounted((dir / "none").string()), "A plain folder, or none, is no partition");
    check(dvr_lib::clock_unset(0) && dvr_lib::clock_unset(1500000000) && !dvr_lib::clock_unset(1765000000), "Clock unset before 2024");
    check(dvr_lib::number_of("fpvOS_19700101_000312_n000012.mp4") == 12, "Number read");
    check(dvr_lib::number_of("fpvOS_19700101_000312_1_n000013.mp4") == 13, "Number read past a suffix");
    check(dvr_lib::number_of("fpvOS_20261003_164012.mp4") == -1, "No number");
    check(dvr_lib::number_of("fpvOS_19700101_000312_nx.mp4") == -1, "Not a number");

    // Counts on from the kept number, and from the highest on the card.
    check(dvr_lib::next_number(dir) == 1 && dvr_lib::next_number(dir) == 2, "Counts from 1");
    touch(dir / "fpvOS_19700101_000100_n000041.mp4", 100);
    check(dvr_lib::next_number(dir) == 42, "Never below the card's highest");
    fs::remove(dir / ".recording-number");
    check(dvr_lib::next_number(dir) == 42, "Kept number lost: the card's still counts");
    fs::remove(dir / "fpvOS_19700101_000100_n000041.mp4");

    // Two boots: the second's first flight early after power-on, the first's
    // late. Plus an old dated recording and one from before numbering.
    dvr_lib::set_dir(dir.string());
    touch(dir / "fpvOS_19700101_002000_n000007.mp4", 1200);   // boot 1, 20 min in
    touch(dir / "fpvOS_19700101_000030_n000008.mp4", 30);     // boot 2, 30 s in
    touch(dir / "fpvOS_19700101_001000.mp4", 600);            // before numbering
    touch(dir / "fpvOS_20261003_164012.mp4", 1759509612);     // with a clock
    const auto recs = dvr_lib::list_recordings();
    check(recs.size() == 4, "Four recordings");
    check(recs[0].name == "fpvOS_20261003_164012.mp4", "Dated newest");
    check(recs[1].name == "fpvOS_19700101_000030_n000008.mp4", "Then the higher number, earlier in its boot");
    check(recs[2].name == "fpvOS_19700101_002000_n000007.mp4", "Then the lower");
    check(recs[3].name == "fpvOS_19700101_001000.mp4", "Unnumbered oldest");

    // The card's clean-up deletes in that order, oldest first: one byte
    // short of what it asks for, it takes one recording (each is one byte).
    struct statvfs st{};
    check(statvfs(dir.c_str(), &st) == 0, "statvfs");
    purge_oldest_recordings(dir.string(), uint64_t(st.f_bavail) * st.f_frsize + 1);
    const auto after = dvr_lib::list_recordings();
    check(after.size() == 3 && after.back().name == "fpvOS_19700101_002000_n000007.mp4", "Clean-up took the oldest first");

    check(kestrel_ui::gallery::stamp_label("fpvOS_19700101_000030_n000008.mp4") == "RECORDING 8", "Numbered label");
    check(kestrel_ui::gallery::stamp_label("fpvOS_20261003_164012.mp4") == "2026-10-03  16:40:12", "Dated label");
    check(kestrel_ui::gallery::stamp_label("fpvOS_20261003_164012_n000003.mp4") == "2026-10-03  16:40:12", "Dated wins over a number");
    check(kestrel_ui::gallery::stamp_label("fpvOS_19700101_001000.mp4") == "1970-01-01  00:10:00", "Unnumbered label");
    fs::remove_all(dir);
    puts("recording_number_test: ok");
    return 0;
} catch (const std::exception& e) {
    fprintf(stderr, "recording_number_test: %s\n", e.what());
    return 1;
}
