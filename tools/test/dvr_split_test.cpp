// Host test of a recording whose stream changes camera mode part way
// (gehee/fpvOS#35): the air unit went from 1536x864 at 120 fps to 1280x720 at
// 60, and the one file the DVR wrote had both modes' VPS and SPS in its hvcC -
// the VPS array counted 1 with 2 in it, so no player could read it, and both
// SPS have id 0, so the first mode's pictures could not have played anyway.
// Now the recording goes on in a new file at the change, each file with its
// own mode's sets. The sets are the reporter's, from that file's hvcC.
//   ctest -R dvr_split_test (cmake -DKESTREL_TESTS=ON)
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <pthread.h>
#include <string>
#include <unistd.h>
#include <vector>

#include "base/settings.hpp"
#include "dvr/dvr.hpp"
#include "dvr/param_sets.hpp"

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

namespace {

using Bytes = std::vector<uint8_t>;

// 1536x864 at 120 fps, then 1280x720 at 60: VPS, SPS and PPS (the same PPS).
const Bytes kVps864 = {0x40, 0x01, 0x0c, 0x01, 0xff, 0xff, 0x01, 0x60, 0x00, 0x00, 0x03, 0x00, 0xa0, 0x00, 0x00, 0x03, 0x00, 0x00, 0x03, 0x00, 0x7b, 0xac, 0x09};
const Bytes kVps720 = {0x40, 0x01, 0x0c, 0x01, 0xff, 0xff, 0x01, 0x60, 0x00, 0x00, 0x03, 0x00, 0xa0, 0x00, 0x00, 0x03, 0x00, 0x00, 0x03, 0x00, 0x5d, 0xac, 0x09};
const Bytes kSps864 = {0x42, 0x01, 0x01, 0x01, 0x60, 0x00, 0x00, 0x03, 0x00, 0xa0, 0x00, 0x00, 0x03, 0x00, 0x00, 0x03, 0x00, 0x7b, 0xa0, 0x03, 0x00, 0x80, 0x36, 0x16, 0x34, 0xbb, 0x93, 0x2f, 0xcd, 0xc1, 0x41, 0x81, 0x40, 0x20};
const Bytes kSps720 = {0x42, 0x01, 0x01, 0x01, 0x60, 0x00, 0x00, 0x03, 0x00, 0xa0, 0x00, 0x00, 0x03, 0x00, 0x00, 0x03, 0x00, 0x5d, 0xa0, 0x02, 0x80, 0x80, 0x2d, 0x16, 0x34, 0xbb, 0x93, 0x2f, 0xcd, 0xc1, 0x41, 0x81, 0x40, 0x20};
const Bytes kPps    = {0x44, 0x01, 0xc0, 0xf2, 0x8e, 0x78, 0x3b, 0x34};
// A second PPS, id 1 (ue 010), the SPS id 0 after it.
const Bytes kPps1   = {0x44, 0x01, 0x58, 0xf2, 0x8e, 0x78, 0x3b, 0x34};
// Pictures: an IDR_W_RADL and a TRAIL_R slice, each the first of its picture
// (the muxer reads no more of them than that).
const Bytes kIdr = {0x26, 0x01, 0xaf, 0x19, 0xdd, 0x00, 0x40, 0xf1, 0xb5, 0x84};
const Bytes kP   = {0x02, 0x01, 0xd0, 0x00, 0x09, 0x7f, 0x08, 0x33, 0xba, 0x02};

std::shared_ptr<Bytes> annexb(const Bytes& nal) {
    auto v = std::make_shared<Bytes>(Bytes{0, 0, 0, 1});
    v->insert(v->end(), nal.begin(), nal.end());
    return v;
}

Bytes read_file(const std::string& path) {
    Bytes b;
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return b;
    uint8_t buf[65536];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) b.insert(b.end(), buf, buf + n);
    std::fclose(f);
    return b;
}

uint32_t be(const Bytes& b, size_t at, int n) {
    uint32_t v = 0;
    for (int i = 0; i < n; i++) v = (v << 8) | (at + i < b.size() ? b[at + i] : 0);
    return v;
}

// Where a box's type is in the file, or 0.
size_t find_box(const Bytes& b, const char* type) {
    for (size_t i = 4; i + 4 <= b.size(); i++)
        if (!std::memcmp(&b[i], type, 4)) return i;
    return 0;
}

// What a file's hvcC and hvc1 say.
struct HvcC {
    bool ok = false;
    std::vector<std::vector<Bytes>> arrays;   // VPS, SPS, PPS: their NAL units
    int width = 0, height = 0;                // hvc1's
    uint32_t samples = 0;                     // stsz's
};

HvcC read_hvcc(const Bytes& f) {
    HvcC h;
    const size_t c = find_box(f, "hvcC"), e = find_box(f, "hvc1"), z = find_box(f, "stsz");
    if (!c || !e || !z) return h;
    const size_t end = c - 4 + be(f, c - 4, 4);
    h.width = (int)be(f, e + 4 + 24, 2);
    h.height = (int)be(f, e + 4 + 26, 2);
    h.samples = be(f, z + 4 + 8, 4);
    size_t at = c + 4 + 22;
    const int arrays = f[at++];
    for (int a = 0; a < arrays; a++) {
        if (at + 3 > end) return h;
        at++;                                   // completeness, type
        const int n = (int)be(f, at, 2);
        at += 2;
        std::vector<Bytes> nals;
        for (int i = 0; i < n; i++) {
            const size_t len = be(f, at, 2);
            at += 2;
            if (at + len > end) return h;
            nals.emplace_back(f.begin() + at, f.begin() + at + len);
            at += len;
        }
        h.arrays.push_back(nals);
    }
    h.ok = at == end;                           // every array as long as it says
    return h;
}

std::vector<std::string> mp4s(const std::string& dir) {
    std::vector<std::string> v;
    if (DIR* d = opendir(dir.c_str())) {
        while (dirent* e = readdir(d)) {
            const std::string n = e->d_name;
            if (n.size() > 4 && n.compare(n.size() - 4, 4, ".mp4") == 0) v.push_back(dir + "/" + n);
        }
        closedir(d);
    }
    return v;
}

// A recording of the units through a DVR, as DvrRecorder runs one: its
// thread draining what is queued. Returns the files it wrote, the first first.
std::vector<std::string> record(const std::vector<std::shared_ptr<Bytes>>& units,
                                std::vector<std::string>* done = nullptr) {
    char tmpl[] = "/tmp/dvr_split_test.XXXXXX";
    const std::string dir = mkdtemp(tmpl);
    Settings settings;
    std::atomic<bool> stop{false};
    const std::string first = dir + "/first.mp4";
    DVR dvr(settings, first, VideoCodec::H265, 120, DvrFormat::MP4, &stop, false, true, false);
    std::vector<std::string> order{first}, finished;
    dvr.set_split(dir + "/fpvOS.mp4", [&](const std::string& d, const std::string& n) {
        finished.push_back(d);
        order.push_back(n);
    });
    CHECK(dvr.init(1920, 1080) == 0);
    pthread_t t;
    pthread_create(&t, nullptr, DVR::run_dvr_thread, &dvr);
    uint64_t us = 1000000;
    for (const auto& u : units) {
        dvr.enqueueDvrPacket(u, us);
        us += 8333;
    }
    dvr.stop();
    pthread_join(t, nullptr);
    CHECK(mp4s(dir).size() == order.size());
    if (done) *done = finished;
    return order;
}

void clean(const std::vector<std::string>& files) {
    for (const auto& f : files) ::unlink(f.c_str());
    if (!files.empty()) ::rmdir(files[0].substr(0, files[0].find_last_of('/')).c_str());
}

}  // namespace

int main() {
    // The sets as the recorder tracks them.
    {
        RecordingParamSets p(true);
        CHECK(p.kind(annexb(kVps864)->data(), annexb(kVps864)->size()) == 0);
        CHECK(p.kind(annexb(kSps864)->data(), annexb(kSps864)->size()) == 1);
        CHECK(p.kind(annexb(kPps)->data(), annexb(kPps)->size()) == 2);
        CHECK(p.kind(annexb(kIdr)->data(), annexb(kIdr)->size()) == -1);
        CHECK(p.before_picture(false) == RecordingParamSets::Before::Nothing);
        for (const Bytes* s : {&kVps864, &kSps864, &kPps}) p.seen(annexb(*s)->data(), annexb(*s)->size());
        CHECK(p.before_picture(false) == RecordingParamSets::Before::Write);
        CHECK(p.to_write(false).size() == 3);
        p.written();
        CHECK(p.before_picture(true) == RecordingParamSets::Before::Nothing);
        // The same again (ahead of each keyframe): nothing.
        for (const Bytes* s : {&kVps864, &kSps864, &kPps}) p.seen(annexb(*s)->data(), annexb(*s)->size());
        CHECK(p.before_picture(true) == RecordingParamSets::Before::Nothing);
        // A second PPS, another id: added, not a change.
        p.seen(annexb(kPps1)->data(), annexb(kPps1)->size());
        CHECK(p.before_picture(true) == RecordingParamSets::Before::Write);
        CHECK(p.to_write(true).size() == 1 && p.to_write(true)[0] == *annexb(kPps1));
        p.written();
        // A new mode: a new file.
        p.seen(annexb(kVps720)->data(), annexb(kVps720)->size());
        CHECK(p.before_picture(true) == RecordingParamSets::Before::NewFile);
        CHECK(p.before_picture(false) == RecordingParamSets::Before::Write);
        p.seen(annexb(kSps720)->data(), annexb(kSps720)->size());
        CHECK(p.latest_sps_nal() == kSps720);
        p.new_file();
        CHECK(p.to_write(false).size() == 4);   // VPS, SPS, both PPS
        int w = 0, h = 0;
        CHECK(MP4E_hevc_sps_size(kSps864.data(), (int)kSps864.size(), &w, &h) && w == 1536 && h == 864);
        CHECK(MP4E_hevc_sps_size(kSps720.data(), (int)kSps720.size(), &w, &h) && w == 1280 && h == 720);
    }

    // A camera mode change part way: two files, each with its own mode's sets.
    {
        std::vector<std::shared_ptr<Bytes>> units;
        for (const Bytes* s : {&kVps864, &kSps864, &kPps}) units.push_back(annexb(*s));
        units.push_back(annexb(kIdr));
        for (int i = 0; i < 9; i++) units.push_back(annexb(kP));
        for (const Bytes* s : {&kVps720, &kSps720, &kPps}) units.push_back(annexb(*s));
        units.push_back(annexb(kIdr));
        for (int i = 0; i < 4; i++) units.push_back(annexb(kP));
        std::vector<std::string> done;
        const auto files = record(units, &done);
        CHECK(files.size() == 2);
        CHECK(done.size() == 1 && !files.empty() && done[0] == files[0]);
        if (files.size() == 2) {
            const HvcC a = read_hvcc(read_file(files[0])), b = read_hvcc(read_file(files[1]));
            CHECK(a.ok && b.ok);
            CHECK(a.arrays.size() == 3 && b.arrays.size() == 3);
            if (a.arrays.size() == 3 && b.arrays.size() == 3) {
                CHECK(a.arrays[0] == std::vector<Bytes>{kVps864});
                CHECK(a.arrays[1] == std::vector<Bytes>{kSps864});
                CHECK(a.arrays[2] == std::vector<Bytes>{kPps});
                CHECK(b.arrays[0] == std::vector<Bytes>{kVps720});
                CHECK(b.arrays[1] == std::vector<Bytes>{kSps720});
                CHECK(b.arrays[2] == std::vector<Bytes>{kPps});
            }
            CHECK(a.width == 1536 && a.height == 864);
            CHECK(b.width == 1280 && b.height == 720);
            CHECK(a.samples == 10 && b.samples == 5);
        }
        clean(files);
    }

    // A recording started on the mode before's sets (DvrRecorder replays the
    // ones it has), the new ones arriving ahead of its first picture: one
    // file, with only the new sets.
    {
        std::vector<std::shared_ptr<Bytes>> units;
        for (const Bytes* s : {&kVps864, &kSps864, &kPps, &kVps720, &kSps720, &kPps}) units.push_back(annexb(*s));
        units.push_back(annexb(kIdr));
        for (int i = 0; i < 4; i++) units.push_back(annexb(kP));
        const auto files = record(units);
        CHECK(files.size() == 1);
        if (!files.empty()) {
            const HvcC a = read_hvcc(read_file(files[0]));
            CHECK(a.ok && a.arrays.size() == 3);
            if (a.arrays.size() == 3) {
                CHECK(a.arrays[0] == std::vector<Bytes>{kVps720});
                CHECK(a.arrays[1] == std::vector<Bytes>{kSps720});
            }
            CHECK(a.width == 1280 && a.height == 720);
            CHECK(a.samples == 5);
        }
        clean(files);
    }

    // The sets sent again unchanged ahead of a keyframe: still one file.
    {
        std::vector<std::shared_ptr<Bytes>> units;
        for (int k = 0; k < 3; k++) {
            for (const Bytes* s : {&kVps864, &kSps864, &kPps}) units.push_back(annexb(*s));
            units.push_back(annexb(kIdr));
            for (int i = 0; i < 3; i++) units.push_back(annexb(kP));
        }
        const auto files = record(units);
        CHECK(files.size() == 1);
        if (!files.empty()) {
            const HvcC a = read_hvcc(read_file(files[0]));
            CHECK(a.ok && a.arrays.size() == 3 && a.arrays[0].size() == 1 && a.samples == 12);
        }
        clean(files);
    }

    // hvcC's VPS array counts its own NAL units (minimp4 counted the PPS).
    {
        struct Mem { Bytes b; } mem;
        auto wr = [](int64_t off, const void* p, size_t n, void* tok) -> int {
            Bytes& b = static_cast<Mem*>(tok)->b;
            if (b.size() < size_t(off) + n) b.resize(size_t(off) + n);
            std::memcpy(&b[size_t(off)], p, n);
            return 0;
        };
        MP4E_mux_t* mux = MP4E_open(0, 0, &mem, wr);
        mp4_h26x_writer_t w;
        CHECK(mux && mp4_h26x_write_init(&w, mux, 1536, 864, 1) == MP4E_STATUS_OK);
        for (const Bytes* s : {&kVps864, &kVps720, &kSps864, &kPps, &kIdr})
            mp4_h26x_write_nal(&w, annexb(*s)->data(), (int)annexb(*s)->size(), 750);
        MP4E_close(mux);
        mp4_h26x_write_close(&w);
        const HvcC h = read_hvcc(mem.b);
        CHECK(h.ok && h.arrays.size() == 3 && h.arrays[0].size() == 2 && h.arrays[2].size() == 1);
    }

    std::printf("%s (%d failures)\n", fails ? "FAILED" : "ok", fails);
    return fails ? 1 : 0;
}
