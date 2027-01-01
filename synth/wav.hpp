#pragma once
// A .wav a mod brings (sounds/<name>.wav): 16-bit samples, or IMA ADPCM, which is a quarter of the size.
#include <string>

#include "synth/synth.hpp"

namespace sound {

struct WavInfo {
    int rate = 0, channels = 0;
    bool adpcm = false;
    size_t frames = 0, data = 0, bytes = 0;   // where in the file its samples are
    int block = 0, per_block = 0;             // ADPCM: bytes and frames of one block
    double seconds() const { return rate ? double(frames) / rate : 0; }
};
// From its head alone. False: why it cannot be played ("it has 24-bit samples: 16-bit or IMA ADPCM").
bool read_wav(const std::string& file, WavInfo* out, std::string* why);
// All of it at 48 kHz, left and right.
Pcm decode_wav(const std::string& file, const WavInfo& w);

// As a .wav file: to listen to on a computer. False: it could not be written.
bool write_wav(const std::string& path, const Pcm& p);

}  // namespace sound
