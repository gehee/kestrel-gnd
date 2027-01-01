// The sounds of a sounds.json (modkit/MOD.md) made as the goggles make them, each a .wav to listen to:
//
//   mod_sounds sounds.json out-folder
#include <chrono>
#include <cstdio>
#include <fstream>
#include <string>

#include "armod/recipe.hpp"
#include "synth/wav.hpp"
#include "third_party/nlohmann/json.hpp"

int main(int argc, char** argv) {
    if (argc < 3) { std::fprintf(stderr, "usage: mod_sounds sounds.json out-folder\n"); return 2; }
    std::ifstream in(argv[1]);
    const nlohmann::json j = nlohmann::json::parse(in, nullptr, false);
    if (!j.is_object()) { std::fprintf(stderr, "%s: not JSON\n", argv[1]); return 1; }
    int bad = 0;
    for (auto it = j.begin(); it != j.end(); ++it) {
        sound::Recipe r;
        std::string why;
        if (!armod::read_recipe(it.value(), &r, &why)) { std::printf("%s: %s\n", it.key().c_str(), why.c_str()); bad = 1; continue; }
        const auto t0 = std::chrono::steady_clock::now();
        const sound::Pcm p = sound::render(r);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        std::printf("%-10s %5.2f s  made in %.0f ms\n", it.key().c_str(), double(p.frames()) / p.kRate, ms);
        if (!sound::write_wav(std::string(argv[2]) + "/" + it.key() + ".wav", p)) { std::perror(argv[2]); return 1; }
    }
    return bad;
}
