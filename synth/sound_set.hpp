#pragma once
// The sounds of one mod by name: what each is made from (SoundSet), and, made, the sounds themselves
// (SoundBank).
#include <map>
#include <memory>
#include <string>

#include "synth/synth.hpp"
#include "synth/wav.hpp"

namespace sound {

struct SoundSource {
    Recipe recipe;                 // a recipe, or
    std::string wav;               // a .wav's bytes, already looked at (read_wav),
    WavInfo info;
    float volume = 1;              // so loud,
    bool loop = false;             // and round and round
    bool file() const { return !wav.empty(); }
};

struct SoundSet {
    std::string key;               // another when anything in it is
    std::map<std::string, SoundSource> sounds;
};

struct SoundBank {
    std::string key;
    std::map<std::string, Pcm> sounds;
    const Pcm* find(const char* name) const {
        const auto it = sounds.find(name);
        return it == sounds.end() || it->second.lr.empty() ? nullptr : &it->second;
    }
    size_t bytes() const { size_t n = 0; for (const auto& s : sounds) n += s.second.lr.size() * 2; return n; }
};

inline Pcm make(const SoundSource& s, bool (*give_up)(void*) = nullptr, void* arg = nullptr) {
    if (!s.file()) return render(s.recipe, give_up, arg);
    Pcm p = decode_wav(s.wav, s.info);
    p.loop = s.loop;
    for (int16_t& v : p.lr) v = int16_t(float(v) * s.volume);
    return p;
}

}  // namespace sound
