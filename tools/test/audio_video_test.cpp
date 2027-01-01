// The air unit's sound in the video (kestrel-air-AUD1 SEI after each
// picture): the message read and taken off the picture, and a recording
// that places it by the picture it came with - at the start, across lost
// pictures. The Opus parts need
// libopus (dvr/audio_encoder.hpp); without it the recording has no audio
// track. With or without an audio track, no picture of a recording keeps
// the sound it came with: a file made with Audio Record off holds nothing of
// what the microphone heard.
//
// With a folder as its argument it also leaves there a recording whose
// sound starts 0.73 s in (onset.mp4), for a player or ffmpeg to say when it
// is heard (ffmpeg's decoder, 2026-12-29: at 0.730 s).
#include "dvr/audio_encoder.hpp"
#include "dvr/camera_track.hpp"
#include "dvr/picture_sound.hpp"
#include "dvr/rec_tracks.hpp"
#include "dvr/writer.hpp"
#include "dvr/stream_recorder.hpp"
#include "recording_fixture.hpp"
#include "dvr/mp4_api.hpp"
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <functional>
#include <stdexcept>
#include <string>
#include <thread>
#include <unistd.h>
namespace {
void check(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
template <class F> void wait(F f) {
    for (int i = 0; i < 4000; ++i) { if (f()) return; std::this_thread::sleep_for(std::chrono::milliseconds(2)); }
    throw std::runtime_error("Recorder timeout");
}
void le(std::vector<uint8_t>& o, uint64_t v, int bytes) { for (int i = 0; i < bytes; ++i) o.push_back(uint8_t(v >> (8 * i))); }

// 3-bit codes packed LSB-first, as the air unit packs them.
std::vector<uint8_t> pack(const std::vector<int>& codes) {
    std::vector<uint8_t> out((codes.size() * 3 + 7) / 8, 0);
    size_t bit = 0;
    for (int c : codes)
        for (int k = 0; k < 3; ++k, ++bit)
            if (c >> k & 1) out[bit / 8] |= uint8_t(1u << (bit % 8));
    return out;
}
// A suffix SEI NAL unit with one user_data_unregistered message, start code first.
std::vector<uint8_t> sei_nal(const std::vector<uint8_t>& body) {
    std::vector<uint8_t> rb = {5};
    size_t sz = body.size();
    for (; sz >= 255; sz -= 255) rb.push_back(255);
    rb.push_back(uint8_t(sz));
    rb.insert(rb.end(), body.begin(), body.end());
    rb.push_back(0x80);
    std::vector<uint8_t> out = {0, 0, 0, 1, 40 << 1, 1};
    int zeros = 0;
    for (uint8_t c : rb) {
        if (zeros >= 2 && c <= 3) { out.push_back(3); zeros = 0; }
        out.push_back(c);
        zeros = c == 0 ? zeros + 1 : 0;
    }
    return out;
}
// kestrel-air's message (its src/audio/sei.c): the codes of `samples` samples from `first` on.
std::vector<uint8_t> audio_sei(uint16_t pic, uint64_t pts, uint32_t first, int32_t dt_us, const std::vector<int>& codes,
                               bool lost = false, uint8_t codec = 3) {
    std::vector<uint8_t> b(dvr::rec::kAudioUuid, dvr::rec::kAudioUuid + 16);
    b.push_back(1);
    b.push_back(lost ? 1 : 0);
    le(b, pic, 2);
    le(b, pts, 8);
    b.push_back(codec);
    le(b, first, 4);
    le(b, uint32_t(dt_us), 4);
    le(b, codes.size(), 2);
    const auto p = pack(codes);
    b.insert(b.end(), p.begin(), p.end());
    return sei_nal(b);
}
std::vector<uint8_t> other_sei() {
    std::vector<uint8_t> b = {'k', 'e', 's', 't', 'r', 'e', 'l', '-', 'a', 'i', 'r', '-', 'M', 'S', 'P', '1', 1, 0, 0, 0};
    b.resize(40, 0);
    return sei_nal(b);
}

// kestrel-air's IMU message of one sample (radio/air_imu.hpp has its layout), as rides before the sound.
std::vector<uint8_t> imu_sei(uint64_t pts) {
    std::vector<uint8_t> b(dvr::rec::kImuUuid, dvr::rec::kImuUuid + 16);
    b.push_back(1);
    b.push_back(0);
    le(b, 0, 2);
    le(b, pts, 8);
    le(b, pts, 8);
    le(b, 1, 2);
    le(b, 164, 2);
    le(b, 2048, 2);
    le(b, 0, 2);
    for (int v : {100, 200, 300, 0, 0, 2048}) le(b, uint16_t(v), 2);
    return sei_nal(b);
}
// A file's bytes hold `uuid` (a message's 16 letters) somewhere.
bool holds(const std::string& path, const char* uuid) {
    FILE* f = fopen(path.c_str(), "rb");
    check(f, "file to look through");
    std::vector<uint8_t> all;
    uint8_t buf[65536];
    for (size_t n; (n = fread(buf, 1, sizeof buf, f)) > 0;) all.insert(all.end(), buf, buf + n);
    fclose(f);
    return memmem(all.data(), all.size(), uuid, 16) != nullptr;
}

struct Tracks { int count = 0; unsigned audio_samples = 0, video_samples = 0; };
Tracks demux(const std::string& path) {
    FILE* f = fopen(path.c_str(), "rb");
    check(f, "file exists");
    fseek(f, 0, SEEK_END);
    const auto size = ftell(f);
    MP4D_demux_t m{};
    check(MP4D_open(&m, [](int64_t off, void* buf, size_t n, void* ctx) -> int {
              FILE* f = static_cast<FILE*>(ctx);
              return fseek(f, off, SEEK_SET) || fread(buf, 1, n, f) != n;
          }, f, size), "file demuxes");
    Tracks t;
    t.count = int(m.track_count);
    for (unsigned i = 0; i < m.track_count; ++i) {
        const auto& tr = m.track[i];
        if (tr.object_type_indication == MP4_OBJECT_TYPE_OPUS) t.audio_samples = tr.sample_count;
        else if (tr.handler_type != 0x6d657461) t.video_samples = tr.sample_count;   // not 'meta'
    }
    MP4D_close(&m);
    fclose(f);
    return t;
}

// A recording of `pictures` pictures at 60 a second, the sound of each riding
// after it: 160, 160 then 80 samples (400 every three pictures, 8000 a
// second), one after another from 20 ms before the first picture. code(n):
// the code of sample n. drop(i): picture i never arrives, nor its sound.
std::string record(dvr::StreamRecorder& rec, int pictures, const std::function<int(uint32_t)>& code,
                   const std::function<bool(int)>& drop = nullptr) {
    rec.toggle();
    wait([&] { return rec.state().recording; });
    uint32_t sample = 0;
    unsigned fed = 0;
    for (int i = 0; i < pictures; ++i) {
        const int n = i % 3 == 2 ? 80 : 160;
        std::vector<int> codes((size_t)n);
        for (int k = 0; k < n; ++k) codes[(size_t)k] = code(sample + uint32_t(k));
        const uint64_t pts = 1000000 + uint64_t(i) * 16667;
        std::vector<uint8_t> au = recording_frames[i < 8 ? size_t(i) : size_t(1 + (i - 1) % 7)];
        const int32_t dt = int32_t(int64_t(sample) * 125 - 20000 - int64_t(i) * 16667);
        const auto sei = audio_sei(uint16_t(i), pts, sample, dt, codes);
        au.insert(au.end(), sei.begin(), sei.end());
        sample += uint32_t(n);
        if (drop && drop(i)) continue;
        rec.feed(std::make_shared<std::vector<uint8_t>>(std::move(au)), pts);
        ++fed;
        if (fed % 16 == 0) wait([&] { return rec.state().frames >= fed; });
    }
    wait([&] { return rec.state().frames >= fed; });
    const std::string file = rec.state().file;
    rec.stop();
    wait([&] { const auto s = rec.state(); return !s.recording && !s.finishing; });
    check(rec.state().error.empty(), "the recording has no error");
    return file;
}

// The VRX Pro's way (dvr/dvr.cpp): a CameraTrack and a PictureSound, no
// StreamRecorder. 90 pictures at 60 a second, and the same sound as record():
// camera - each picture carries its sound; screen - the pictures are another
// encoder's and carry none, the messages come beside them with when they
// arrived (late ms after their picture's time).
std::string record_track(const std::string& path, bool screen, const std::function<int(uint32_t)>& code, int late_ms = 0,
                         bool audio = true, bool imu = false) {
    auto inbox = std::make_shared<dvr::RecInbox>();
    dvr::PictureSound sound;   // before the track: the track calls into it as it closes
    dvr::CameraTrack track(true, 60);
    const int fd = ::open(path.c_str(), O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    check(fd >= 0, "track recording file");
    auto writer = std::make_unique<DvrWriter>(fd);
    track.attach(inbox, screen);
    inbox->set_recording(true, !screen);
    track.params().replace(recording_ps);
    sound.attach(track, audio);
    check(track.open(writer.get(), 64, 64, true), "the track opens");
    check(track.write_sets(), "its parameter sets");
    check(sound.on() == (audio && dvr::AudioEncoder::available()), "the sound is on where it is wanted and there is an encoder");
    uint32_t sample = 0;
    const uint64_t t0 = 5000000000ull;
    for (int i = 0; i < 90; ++i) {
        const int n = i % 3 == 2 ? 80 : 160;
        std::vector<int> codes((size_t)n);
        for (int k = 0; k < n; ++k) codes[(size_t)k] = code(sample + uint32_t(k));
        const uint64_t mono = t0 + uint64_t(i) * 16667;
        const int32_t dt = int32_t(int64_t(sample) * 125 - 20000 - int64_t(i) * 16667);
        const auto sei = audio_sei(uint16_t(i), 1000000 + uint64_t(i) * 16667, sample, dt, codes);
        sample += uint32_t(n);
        std::vector<uint8_t> au = recording_frames[i < 8 ? size_t(i) : size_t(1 + (i - 1) % 7)];
        if (imu) {
            const auto g = imu_sei(1000000 + uint64_t(i) * 16667);
            au.insert(au.end(), g.begin(), g.end());
        }
        if (!screen) au.insert(au.end(), sei.begin(), sei.end());
        check(track.write_picture(au.data(), au.size(), 1500, mono) == MP4E_STATUS_OK, "the track takes the picture");
        if (screen) {
            std::vector<dvr::rec::AudioMsg> msgs;
            check(dvr::rec::parse_audio_sei(sei.data() + 4, sei.size() - 4, msgs) && msgs.size() == 1, "the message alone is read");
            sound.arrived(msgs[0], mono + uint64_t(late_ms) * 1000);
        }
    }
    track.close();
    writer->finish();
    writer.reset();
    ::close(fd);
    return path;
}
// The same recorders over minutes, with sound that is not there all the time
// (REC before the quad is on, or the link gone for a while): a picture each
// 100 ms and, while sounding(ms), a message of 80 samples each 10 ms, numbered
// by the air unit's clock - with the next picture (a camera recording), or
// beside the pictures with when it came (a screen recording).
std::vector<uint8_t> long_picture(int ms, bool with_sound, const std::function<bool(int)>& sounding,
                                  const std::function<int(uint32_t)>& code) {
    std::vector<uint8_t> au = recording_frames[ms ? size_t(1 + (ms / 100 - 1) % 7) : 0];
    for (int cap = ms - 100; with_sound && cap < ms; cap += 10) {
        if (cap < 0 || !sounding(cap)) continue;
        std::vector<int> codes(80);
        for (int k = 0; k < 80; ++k) codes[size_t(k)] = code(uint32_t(cap) * 8 + uint32_t(k));
        const auto sei = audio_sei(uint16_t(ms / 100), 1000000 + uint64_t(ms) * 1000, uint32_t(cap) * 8, (cap - ms) * 1000, codes);
        au.insert(au.end(), sei.begin(), sei.end());
    }
    return au;
}
std::string record_track_long(const std::string& path, bool screen, int total_ms, const std::function<bool(int)>& sounding,
                              const std::function<int(uint32_t)>& code) {
    auto inbox = std::make_shared<dvr::RecInbox>();
    dvr::PictureSound sound;
    dvr::CameraTrack track(true, 60);
    const int fd = ::open(path.c_str(), O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    check(fd >= 0, "long recording file");
    auto writer = std::make_unique<DvrWriter>(fd);
    track.attach(inbox, screen);
    inbox->set_recording(true, !screen);
    track.params().replace(recording_ps);
    sound.attach(track, true);
    check(track.open(writer.get(), 64, 64, true), "the long track opens");
    check(track.write_sets(), "its parameter sets");
    const uint64_t t0 = 7000000000ull;
    for (int ms = 0; ms <= total_ms; ms += 10) {
        const uint64_t mono = t0 + uint64_t(ms) * 1000;
        if (ms % 100 == 0) {
            const auto au = long_picture(ms, !screen, sounding, code);
            check(track.write_picture(au.data(), au.size(), 9000, mono) == MP4E_STATUS_OK, "the long track takes the picture");
        }
        if (screen && sounding(ms)) {
            dvr::rec::AudioMsg m;
            m.codec = 3;
            m.first = uint32_t(ms) * 8;
            m.samples = 80;
            std::vector<int> codes(80);
            for (int k = 0; k < 80; ++k) codes[size_t(k)] = code(m.first + uint32_t(k));
            m.codes = pack(codes);
            sound.arrived(m, mono);
        }
    }
    track.close();
    writer->finish();
    writer.reset();
    ::close(fd);
    return path;
}
std::string record_long(dvr::StreamRecorder& rec, int total_ms, const std::function<bool(int)>& sounding,
                        const std::function<int(uint32_t)>& code) {
    rec.toggle();
    wait([&] { return rec.state().recording; });
    unsigned fed = 0;
    for (int ms = 0; ms <= total_ms; ms += 100) {
        rec.feed(std::make_shared<std::vector<uint8_t>>(long_picture(ms, true, sounding, code)), 1000000 + uint64_t(ms) * 1000);
        if (++fed % 16 == 0) wait([&] { return rec.state().frames >= fed; });
    }
    wait([&] { return rec.state().frames >= fed; });
    const std::string file = rec.state().file;
    rec.stop();
    wait([&] { const auto s = rec.state(); return !s.recording && !s.finishing; });
    check(rec.state().error.empty(), "the long recording has no error");
    return file;
}
// A long recording's audio packets; the file, megabytes of it, is not left behind.
unsigned packets_of(const std::string& path) {
    const unsigned n = demux(path).audio_samples;
    unlink(path.c_str());
    return n;
}
// A recording's sound ends where it truly ended: `packets` of 20 ms, within one of end_ms.
int out_of_place = 0;
void check_end(const char* what, unsigned packets, int end_ms) {
    const long off = long(packets) * 20 - long(end_ms);
    printf("audio_video_test: %s: the sound ends at %.2f s, truly at %.2f s (%+.2f s)\n", what, packets * 0.02, end_ms * 0.001,
           off * 0.001);
    if (off < -20 || off > 20) ++out_of_place;
}
}  // namespace

int main(int argc, char** argv) {
    try {
        // The message: read, and cut off the picture's end with whatever
        // audio is behind it; anything else stays.
        {
            std::vector<int> codes(160);
            for (size_t i = 0; i < codes.size(); ++i) codes[i] = int(i % 8);
            std::vector<uint8_t> au = recording_frames[1];
            const size_t picture = au.size();
            const auto msp = other_sei();
            au.insert(au.end(), msp.begin(), msp.end());
            const size_t before_audio = au.size();
            const auto a = audio_sei(7, 123456789012ull, 4000, -17000, codes, true);
            const auto b = audio_sei(7, 123456789012ull, 4160, -7000, std::vector<int>(80, 7));
            au.insert(au.end(), a.begin(), a.end());
            au.insert(au.end(), b.begin(), b.end());
            std::vector<dvr::rec::AudioMsg> msgs;
            size_t n = au.size();
            check(dvr::rec::strip_trailing_audio_sei(au.data(), n, msgs), "audio SEI found at the picture's end");
            check(n == before_audio, "the picture is cut to before its audio, the other SEI kept");
            check(msgs.size() == 2, "both messages, in order");
            check(msgs[0].pts_us == 123456789012ull && msgs[0].first == 4000 && msgs[0].dt_us == -17000 &&
                  msgs[0].samples == 160 && msgs[0].codec == 3 && msgs[0].lost, "the first message's fields");
            check(msgs[0].codes == pack(codes), "its codes, emulation prevention taken out");
            check(msgs[1].first == 4160 && msgs[1].dt_us == -7000 && msgs[1].samples == 80 && !msgs[1].lost,
                  "the second message's fields");
            // No audio at the end: nothing taken, nothing cut.
            msgs.clear();
            n = before_audio;
            check(!dvr::rec::strip_trailing_audio_sei(au.data(), n, msgs) && n == before_audio && msgs.empty(),
                  "another SEI at the end is left alone");
            n = picture;
            check(!dvr::rec::strip_trailing_audio_sei(au.data(), n, msgs) && n == picture, "a bare picture is left alone");
            // A message that says more samples than it holds is not taken.
            auto bad = audio_sei(7, 1, 0, 0, std::vector<int>(80, 7));
            bad.resize(bad.size() - 12);
            bad.push_back(0x80);
            std::vector<uint8_t> au2 = recording_frames[1];
            au2.insert(au2.end(), bad.begin(), bad.end());
            n = au2.size();
            check(!dvr::rec::strip_trailing_audio_sei(au2.data(), n, msgs) && n == au2.size(), "a cut-short message is refused");
        }
        // A picture with the IMU's message and then the sound's, as the air
        // unit sends them: the sound cut off first, the IMU's is the last and
        // comes off the end too - no pass over the whole picture.
        {
            std::vector<uint8_t> au = recording_frames[1];
            const size_t picture = au.size();
            for (const auto& x : {imu_sei(1000000), audio_sei(7, 1000000, 0, -10000, std::vector<int>(80, 7))})
                au.insert(au.end(), x.begin(), x.end());
            size_t n = au.size();
            std::vector<dvr::rec::AudioMsg> msgs;
            std::vector<dvr::rec::ImuMsg> imu;
            check(!dvr::rec::strip_trailing_imu_sei(au.data(), n, imu) && n == au.size(), "under the sound, the IMU's message is not the last");
            check(dvr::rec::strip_trailing_audio_sei(au.data(), n, msgs) && msgs.size() == 1, "the sound comes off the end");
            check(dvr::rec::strip_trailing_imu_sei(au.data(), n, imu) && imu.size() == 1 && n == picture,
                  "then the IMU's message comes off the end, the bare picture left");
        }
        // A message that asks for more than an air unit ever would is not
        // taken: sound captured more than 2 s from its picture, or more than
        // half a second of it at once (kestrel-air: 640 ms and 160 ms at most).
        {
            const auto taken = [](int32_t dt_us, size_t samples) {
                const auto sei = audio_sei(7, 1, 0, dt_us, std::vector<int>(samples, 7));
                std::vector<dvr::rec::AudioMsg> msgs;
                return dvr::rec::parse_audio_sei(sei.data() + 4, sei.size() - 4, msgs) && msgs.size() == 1;
            };
            check(taken(-640000, 1280) && taken(2000000, 80) && taken(-2000000, 80) && taken(0, 4000), "the most a message may ask is taken");
            check(!taken(INT32_MAX, 80) && !taken(INT32_MIN, 80), "a message 35 minutes from its picture is refused");
            check(!taken(2000001, 80) && !taken(-2000001, 80), "a message more than 2 s from its picture is refused");
            check(!taken(0, 65528) && !taken(0, 4008), "a message of more than half a second of sound is refused");
        }
        // And whatever a message says, it puts no more than 30 s of silence
        // on a file's timeline: the first of a file as any later one.
        {
            dvr::rec::AudioMsg m;
            m.codec = 3;
            m.samples = 80;
            m.codes = pack(std::vector<int>(80, 7));
            for (int which = 0; which < 3; ++which) {
                dvr::SoundPlacer placer;
                uint64_t pushed = 0, most = 0;
                const auto push = [&](int16_t) { ++pushed; };
                m.first = 0;
                m.dt_us = which == 0 ? INT32_MAX : 0;                               // (not through the reader)
                uint64_t at = which == 1 ? uint64_t(3600) * 90000 : 0;              // an hour into the file
                if (which == 2) {                                                   // a first in its place, then one that is not
                    check(placer.place(m, 0, dvr::PictureSound::kSlack, push), "a first message placed");
                    m.first = 80;
                    m.dt_us = INT32_MAX;
                    pushed = 0;
                }
                placer.place(m, at, dvr::PictureSound::kSlack, push);
                most = pushed;
                printf("audio_video_test: one message put %.1f s on the timeline (case %d)\n", double(most) / 8000, which);
                check(most <= uint64_t(30 * 8000 + 80), "one message puts at most 30 s of silence on the timeline");
            }
        }

        const bool have_enc = dvr::AudioEncoder().ok();
        if (!have_enc) printf("audio_video_test: no libopus in this build - Opus checks skipped\n");
        char dir[] = "audio-video-test-XXXXXX";
        check(mkdtemp(dir), "Create recording test folder");
        const auto tone = [](uint32_t n) { return (n / 8) % 2 ? 3 : 4; };
        unsigned whole = 0;
        {
            // 1.5 s, the sound in the video and no packets at all.
            dvr::StreamRecorder rec(dir, VideoCodec::H265, 64, 64, 60);
            rec.set_parameter_sets(recording_ps);
            rec.set_audio_enabled(true);
            const std::string first = record(rec, 90, tone);
            const Tracks t = demux(first);
            check(t.video_samples == 90, "the video is all there");
            // In its own track, or (no libopus: the AR9311s' runtime today,
            // though the menu's switch is on) nowhere - never left in the pictures.
            check(!holds(first, dvr::rec::kAudioUuid), "switch on: the sound is not left in the pictures");
            if (have_enc) {
                check(t.count == 3, "video, metadata and audio tracks");
                // 12000 samples came, the first 160 from before the first
                // picture: 11840, 160 to an Opus packet.
                whole = t.audio_samples;
                check(whole == 74, "1.5 s of sound, all but what was before the first picture");
            } else
                check(t.count == 2, "no libopus: no audio track");

            // Six pictures lost on the way, 100 ms, with their sound: the
            // sound after them is still in its place, so the track is as long.
            const Tracks g = demux(record(rec, 90, tone, [](int i) { return i >= 30 && i < 36; }));
            check(g.video_samples == 84, "the pictures that came");
            if (have_enc) check(g.audio_samples == whole, "lost sound is silence of the same length");

            // The packets came first: they feed that recording, the video's sound is left.
            rec.toggle();
            wait([&] { return rec.state().recording; });
            std::vector<uint8_t> p = {6, 0x10, 3, 0, 0xe8, 0x03, 0, 0};
            const auto payload = pack(std::vector<int>(512, 3));
            p.insert(p.end(), payload.begin(), payload.end());
            rec.feed_audio(p.data(), p.size(), 2);
            for (int i = 0; i < 8; ++i) {
                std::vector<uint8_t> au = recording_frames[size_t(i)];
                const auto sei = audio_sei(uint16_t(i), 1000000 + uint64_t(i) * 16667, uint32_t(i) * 160, -20000,
                                           std::vector<int>(160, 4));
                au.insert(au.end(), sei.begin(), sei.end());
                rec.feed(std::make_shared<std::vector<uint8_t>>(std::move(au)), 1000000 + uint64_t(i) * 16667);
            }
            wait([&] { return rec.state().frames == 8; });
            const std::string both = rec.state().file;
            rec.stop();
            wait([&] { const auto s = rec.state(); return !s.recording && !s.finishing; });
            check(rec.state().error.empty() && demux(both).video_samples == 8, "packets and video sound together: one source, no error");

            // The switch off: the sound in the video is not taken.
            rec.set_audio_enabled(false);
            const std::string off = record(rec, 30, tone);
            check(demux(off).count == 2, "switch off: no audio track");
            // ... nor left in the pictures it came with: the file holds
            // nothing of what the microphone heard.
            check(!holds(off, dvr::rec::kAudioUuid), "switch off: the sound is not left in the pictures");
        }
        {
            // The VRX Pro's recorder: the same sound, from the pictures of a
            // camera recording and beside those of a screen recording.
            const Tracks c = demux(record_track(std::string(dir) + "/track-camera.mp4", false, tone));
            check(c.video_samples == 90, "track, camera: the video is all there");
            if (have_enc) check(c.count == 3 && c.audio_samples == whole, "track, camera: the same sound as the stream recorder's");
            else check(c.count == 2, "track, camera, no libopus: no audio track");
            const Tracks s = demux(record_track(std::string(dir) + "/track-screen.mp4", true, tone));
            check(s.video_samples == 90, "track, screen: the video is all there");
            if (have_enc) check(s.audio_samples == whole, "track, screen: the same sound, placed by its arrival");
            // Arriving 30 ms after its picture's time: 240 samples of silence
            // first: 12080 samples, the last packet filled out - two more.
            const Tracks l = demux(record_track(std::string(dir) + "/track-screen-late.mp4", true, tone, 30));
            if (have_enc) check(l.audio_samples == whole + 2, "track, screen: late arrival moves it, loses none");
            // Audio Record off, and the air unit sends its sound all the
            // same (HDMI Sound asked for it): no audio track, and the sound
            // is in no picture of the file. The IMU's messages before it
            // still leave the pictures for their own track.
            check(!holds(std::string(dir) + "/track-camera.mp4", dvr::rec::kAudioUuid), "track, camera: the sound is in its track only");
            const std::string off = record_track(std::string(dir) + "/track-camera-off.mp4", false, tone, 0, false);
            const Tracks o = demux(off);
            check(o.video_samples == 90 && o.audio_samples == 0 && o.count == 2, "track, Audio Record off: the video, no audio track");
            check(!holds(off, dvr::rec::kAudioUuid), "track, Audio Record off: the sound is not left in the pictures");
            const std::string off_imu = record_track(std::string(dir) + "/track-camera-off-imu.mp4", false, tone, 0, false, true);
            check(demux(off_imu).video_samples == 90, "track, Audio Record off, with an IMU: the video is all there");
            check(!holds(off_imu, dvr::rec::kAudioUuid), "track, Audio Record off, with an IMU: the sound is not left in the pictures");
            check(!holds(off_imu, dvr::rec::kImuUuid), "track, Audio Record off, with an IMU: its messages left the pictures too");
        }
        if (have_enc) {
            // Sound that comes late into a file, and sound gone for minutes:
            // the silence before it is all in the file, so what follows is
            // heard with its picture - not 3 s early for each 30 s of silence.
            const auto late = [](int ms) { return ms >= 10000 && ms < 30000; };
            const auto gone = [](int ms) { return (ms >= 500 && ms < 20500) || (ms >= 320500 && ms < 340500); };
            check_end("screen, first sound 10 s in",
                      packets_of(record_track_long(std::string(dir) + "/late-screen.mp4", true, 30100, late, tone)), 30000);
            check_end("camera, first sound 10 s in",
                      packets_of(record_track_long(std::string(dir) + "/late-camera.mp4", false, 30100, late, tone)), 30000);
            check_end("screen, no sound for 300 s",
                      packets_of(record_track_long(std::string(dir) + "/gone-screen.mp4", true, 340600, gone, tone)), 340500);
            check_end("camera, no sound for 300 s",
                      packets_of(record_track_long(std::string(dir) + "/gone-camera.mp4", false, 340600, gone, tone)), 340500);
            dvr::StreamRecorder rec(dir, VideoCodec::H265, 64, 64, 60);
            rec.set_parameter_sets(recording_ps);
            rec.set_audio_enabled(true);
            check_end("stream recorder, first sound 10 s in", packets_of(record_long(rec, 30100, late, tone)), 30000);
            check_end("stream recorder, no sound for 300 s", packets_of(record_long(rec, 340600, gone, tone)), 340500);
            // A first sound a whole minute in: more silence than one message
            // may put there, the next ones put the rest.
            const auto minute = [](int ms) { return ms >= 60000 && ms < 80000; };
            check_end("screen, first sound 60 s in",
                      packets_of(record_track_long(std::string(dir) + "/minute-screen.mp4", true, 80100, minute, tone)), 80000);
            check_end("camera, first sound 60 s in",
                      packets_of(record_track_long(std::string(dir) + "/minute-camera.mp4", false, 80100, minute, tone)), 80000);
            check_end("stream recorder, first sound 60 s in", packets_of(record_long(rec, 80100, minute, tone)), 80000);
            check(!out_of_place, "sound after a long silence is in its place");
        }
        if (argc > 1 && have_enc) {
            // The same through the track alone, as a screen recording.
            const std::string to = std::string(argv[1]) + "/onset-screen.mp4";
            record_track(to, true, [&](uint32_t n) { return n < 6000 ? 7 : tone(n); });
            printf("audio_video_test: %s - its tone starts at 0.730 s\n", to.c_str());
        }
        if (argc > 1) {
            // Silence, then the tone from sample 6000 on. Sample 0 is 20 ms
            // before the first picture, so that is 0.73 s into the
            // recording: heard there if the sound is in its place.
            dvr::StreamRecorder rec(argv[1], VideoCodec::H265, 64, 64, 60);
            rec.set_parameter_sets(recording_ps);
            rec.set_audio_enabled(true);
            const std::string f = record(rec, 120, [&](uint32_t n) { return n < 6000 ? 7 : tone(n); });
            const std::string to = std::string(argv[1]) + "/onset.mp4";
            check(rename(f.c_str(), to.c_str()) == 0, "onset recording kept");
            printf("audio_video_test: %s - its tone starts at 0.730 s\n", to.c_str());
        }
        printf("audio_video_test: ok\n");
        return 0;
    } catch (const std::exception& e) {
        printf("audio_video_test: FAIL %s\n", e.what());
        return 1;
    }
}
