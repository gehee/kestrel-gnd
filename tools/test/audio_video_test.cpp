// The air unit's sound in the video (kestrel-air-AUD1 SEI after each
// picture): the message read and taken off the picture, and a recording
// that places it by the picture it came with - at the start, across lost
// pictures. The Opus parts need
// libopus (dvr/audio_encoder.hpp); without it the recording has no audio
// track and the pictures keep what they came with.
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
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <functional>
#include <stdexcept>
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
std::string record_track(const std::string& path, bool screen, const std::function<int(uint32_t)>& code, int late_ms = 0) {
    auto inbox = std::make_shared<dvr::RecInbox>();
    dvr::PictureSound sound;   // before the track: the track calls into it as it closes
    dvr::CameraTrack track(true, 60);
    const int fd = ::open(path.c_str(), O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    check(fd >= 0, "track recording file");
    auto writer = std::make_unique<DvrWriter>(fd);
    track.attach(inbox, screen);
    inbox->set_recording(true, !screen);
    track.params().replace(recording_ps);
    sound.attach(track, true);
    check(track.open(writer.get(), 64, 64, true), "the track opens");
    check(track.write_sets(), "its parameter sets");
    check(sound.on() == dvr::AudioEncoder::available(), "the sound is on where there is an encoder");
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
            const Tracks t = demux(record(rec, 90, tone));
            check(t.video_samples == 90, "the video is all there");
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
            check(demux(record(rec, 30, tone)).count == 2, "switch off: no audio track");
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
