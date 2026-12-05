#pragma once
// The parameter sets (H.265 VPS/SPS/PPS, H.264 SPS/PPS) a recording's file
// is made with, against the ones the stream carries now.
//
// An MP4 track keeps its parameter sets out of band, in one decoder
// configuration (hvcC, avcC) for the whole file. A stream whose sets changed
// part way - the air unit switched from 1536x864 at 120 fps to 1280x720 at
// 60 - put both modes' sets in that one hvcC under the same ids: the second
// replaced the first in every decoder, and nothing before the switch played
// (gehee/fpvOS#35). So a set that changes after the file's first picture
// starts a new file, with the new sets in its own hvcC; one that changes
// before it (a recording started on the sets of the mode before) replaces
// the old one.
//
// Sets are kept by kind and id, as the radio keeps them (radio/video_out):
// the stream may use more than one PPS, and a set with a new id is added to
// the file, not a change. A set seen again unchanged changes nothing.
#include <cstddef>
#include <cstdint>
#include <map>
#include <utility>
#include <vector>

class RecordingParamSets {
public:
    explicit RecordingParamSets(bool hevc) : hevc_(hevc) {}

    // The kind of parameter set a NAL unit is (0 VPS, 1 SPS, 2 PPS), or -1
    // for anything else. p is Annex-B: its start code first (3 or 4 bytes).
    static int kind(bool hevc, const uint8_t* p, size_t n) {
        const size_t at = header_at(p, n);
        if (!at) return -1;
        if (hevc) {
            const int t = (p[at] >> 1) & 0x3F;
            return t >= 32 && t <= 34 ? t - 32 : -1;
        }
        const int t = p[at] & 0x1F;
        return t == 7 ? 1 : t == 8 ? 2 : -1;
    }
    int kind(const uint8_t* p, size_t n) const { return kind(hevc_, p, n); }

    // A parameter set from the stream, as it came (Annex-B). Anything else
    // is not taken.
    void seen(const uint8_t* p, size_t n) {
        const int k = kind(p, n);
        if (k < 0) return;
        latest_[{k, id(k, p, n)}].assign(p, p + n);
    }

    // The stream's whole list of sets, as a receiver hands it over each time
    // it changes (StreamRecorder): the sets it no longer has are forgotten.
    void replace(const std::vector<std::vector<uint8_t>>& sets) {
        latest_.clear();
        for (const auto& s : sets) seen(s.data(), s.size());
    }

    // Whether going from BEFORE to AFTER changes a set under the same kind
    // and id - what starts a new file. A set only added, or gone, is not.
    static bool changed(bool hevc, const std::vector<std::vector<uint8_t>>& before,
                        const std::vector<std::vector<uint8_t>>& after) {
        RecordingParamSets a(hevc), b(hevc);
        a.replace(before); b.replace(after);
        for (const auto& l : b.latest_) {
            const auto f = a.latest_.find(l.first);
            if (f != a.latest_.end() && f->second != l.second) return true;
        }
        return false;
    }

    enum class Before {
        Nothing,   // the file has the stream's sets
        Write,     // to_write() first: the file has no picture yet, or a set is new
        NewFile,   // one changed under the file's pictures: a new file for them
    };
    // What has to happen before the next picture goes in the file, which has
    // pictures in it already or not.
    Before before_picture(bool file_has_pictures) const {
        if (latest_ == file_) return Before::Nothing;
        if (!file_has_pictures) return Before::Write;
        for (const auto& f : file_) {
            const auto l = latest_.find(f.first);
            if (l != latest_.end() && l->second != f.second) return Before::NewFile;
        }
        return Before::Write;
    }

    // The sets to write into the file, in order (VPS, SPS, PPS), each
    // Annex-B: all of the stream's into a file with no picture yet (its sets
    // cleared first), else those it lacks.
    std::vector<std::vector<uint8_t>> to_write(bool file_has_pictures) const {
        std::vector<std::vector<uint8_t>> v;
        for (const auto& l : latest_)
            if (!file_has_pictures || !file_.count(l.first)) v.push_back(l.second);
        return v;
    }
    // The stream's SPS (the first by id) without its start code, empty if none.
    std::vector<uint8_t> latest_sps_nal() const {
        for (const auto& l : latest_) {
            if (l.first.first != 1) continue;
            const size_t at = header_at(l.second.data(), l.second.size());
            return std::vector<uint8_t>(l.second.begin() + at, l.second.end());
        }
        return {};
    }

    // to_write() was written into the file.
    void written() { file_ = latest_; }
    // A new file, with no sets in it yet.
    void new_file() { file_.clear(); }

private:
    using Key = std::pair<int, int>;   // kind, id
    bool hevc_;
    std::map<Key, std::vector<uint8_t>> latest_, file_;

    // Where the NAL header starts, past the start code; 0 if there is none.
    static size_t header_at(const uint8_t* p, size_t n) {
        size_t at = 0;
        while (at < n && p[at] == 0) at++;
        if (at < 2 || at + 2 >= n || p[at] != 1) return 0;
        return at + 1;
    }

    // Exp-Golomb over the RBSP (emulation prevention bytes skipped).
    struct Bits {
        const uint8_t* p; size_t n; size_t byte = 0; int bit = 0; int zeros = 0;
        unsigned u(int k) {
            unsigned v = 0;
            while (k-- > 0) {
                if (bit == 0) {
                    if (zeros >= 2 && byte < n && p[byte] == 3) { byte++; zeros = 0; }
                    if (byte < n) zeros = p[byte] ? 0 : zeros + 1;
                }
                const unsigned b = byte < n ? (p[byte] >> (7 - bit)) & 1 : 0;
                v = (v << 1) | b;
                if (++bit == 8) { bit = 0; byte++; }
            }
            return v;
        }
        unsigned ue() {
            int z = 0;
            while (z < 31 && byte < n && !u(1)) z++;
            return (1u << z) - 1 + u(z);
        }
    };
    // The set's id: what tells two sets of a kind apart in one file.
    int id(int k, const uint8_t* p, size_t n) const {
        size_t at = header_at(p, n);
        at += hevc_ ? 2 : 1;                        // the NAL header
        if (at >= n) return 0;
        Bits b{p + at, n - at};
        if (!hevc_) {
            if (k == 1) b.u(24);                    // profile_idc, constraint flags, level_idc
            return (int)b.ue();                     // seq/pic_parameter_set_id
        }
        if (k == 0) return (int)b.u(4);             // vps_video_parameter_set_id
        if (k == 2) return (int)b.ue();             // pps_pic_parameter_set_id
        b.u(4);                                     // sps_video_parameter_set_id
        const unsigned sub = b.u(3);                // sps_max_sub_layers_minus1
        b.u(1);
        if (sub > 6) return 0;
        b.u(88); b.u(8);                            // general profile_tier_level
        unsigned prof[8] = {0}, lvl[8] = {0};
        for (unsigned i = 0; i < sub; i++) { prof[i] = b.u(1); lvl[i] = b.u(1); }
        if (sub > 0) for (unsigned i = sub; i < 8; i++) b.u(2);
        for (unsigned i = 0; i < sub; i++) { if (prof[i]) b.u(88); if (lvl[i]) b.u(8); }
        return (int)b.ue();                         // sps_seq_parameter_set_id
    }
};
