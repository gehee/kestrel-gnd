#include "dvr/picture_sound.hpp"

#include "dvr/camera_track.hpp"
#include "dvr/mp4_api.hpp"

#include <cstdio>

namespace dvr {

void PictureSound::attach(CameraTrack& track, bool on) {
    track_ = &track;
    placer_.reset();
    pcm_.clear();
    enc_.reset();
    file_frames_ = 0;
    refused_ = said_ = false;
    track.clear_audio();
    track.set_audio_sink(nullptr, nullptr);
    if (!on) return;
    enc_ = std::make_unique<AudioEncoder>();
    if (!enc_->ok()) { enc_.reset(); return; }
    track.set_audio(AudioEncoder::kTrackTimescale, AudioEncoder::kChannels, enc_->config(), AudioEncoder::kFrameTicks);
    track.set_audio_sink([this](const rec::AudioMsg& m, uint64_t pic_t) { take(m, pic_t, kSlack); },
                         [this] { finish(); });
}

void PictureSound::arrived(const rec::AudioMsg& m, uint64_t mono_us) {
    if (!enc_ || !track_ || !track_->is_open() || !track_->ticks()) return;
    take(m, track_->ticks_at(mono_us), kArrivalSlack);
}

void PictureSound::take(const rec::AudioMsg& m, uint64_t at, int slack) {
    if (!enc_ || !track_ || track_->audio_track() < 0 || refused_) return;
    if (!placer_.place(m, at, slack, [&](int16_t s) { pcm_.push_back(s); })) {
        if (m.codec != 3 && (placer_.other_codec == 1 || placer_.other_codec % 1000 == 0))
            printf("DVR: audio in the video of a codec not known here (%d), dropped (count %llu)\n", m.codec,
                   (unsigned long long)placer_.other_codec);
        return;
    }
    if (!said_) {
        said_ = true;
        printf("DVR: audio in the video (first: %u samples, %d us from its picture, %lld ms into the file)\n", m.samples,
               m.dt_us, (long long)placer_.first_ms);
    }
    // 6 s the file did not take (no picture's fragment yet): the oldest go,
    // and leave the count of what is placed with them - the next message is
    // then put back in its place. A file that takes sound takes all of it
    // below: a long silence is never cut short there.
    if (pcm_.size() > 48000 && !track_->ticks()) {
        pcm_.erase(pcm_.begin(), pcm_.begin() + 24000);
        placer_.placed -= 24000;
    }
    encode(false);
}

void PictureSound::encode(bool flush) {
    if (!enc_ || !track_ || !track_->is_open() || track_->audio_track() < 0 || refused_) { pcm_.clear(); return; }
    // Not before the first picture's fragment: the moov written with it
    // takes its duration from the video track.
    if (!track_->ticks() && !flush) return;
    size_t at = 0;
    while (pcm_.size() - at >= size_t(AudioEncoder::kFrameSamples) || (flush && at < pcm_.size())) {
        int16_t frame[AudioEncoder::kFrameSamples] = {};
        const size_t n = std::min(pcm_.size() - at, size_t(AudioEncoder::kFrameSamples));
        std::copy(pcm_.begin() + long(at), pcm_.begin() + long(at + n), frame);
        at += n;
        if (!enc_->encode(frame, frame_)) { printf("DVR: Opus encode failed, audio packet dropped\n"); continue; }
        const int rc = track_->write_audio(frame_.data(), frame_.size(), AudioEncoder::kFrameTicks);
        if (rc != MP4E_STATUS_OK) {
            printf("DVR: the muxer refused an audio packet (%d) - no more sound in this file\n", rc);
            refused_ = true;
            at = pcm_.size();
            break;
        }
        ++frames_;
        ++file_frames_;
    }
    pcm_.erase(pcm_.begin(), pcm_.begin() + long(at));
}

void PictureSound::finish() {
    if (!enc_) return;
    encode(true);
    printf("DVR: audio in the video: %llu Opus packets in this file; so far %llu messages, %llu samples, %llu lost on the "
           "way, put back in place %llu times\n",
           (unsigned long long)file_frames_, (unsigned long long)placer_.msgs, (unsigned long long)placer_.samples,
           (unsigned long long)placer_.lost, (unsigned long long)placer_.moved);
    file_frames_ = 0;
}

}  // namespace dvr
