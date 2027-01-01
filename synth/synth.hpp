#pragma once
// A sound made from a recipe: layers of tones and noise, each with its own shape in time, pitch,
// filter and place between the ears, then a room and an echo over all of them. This is what a mod's
// sounds are made with (armod/sounds, modkit/MOD.md); it is worked out once, on a thread of its own,
// before the sound is ever played, and is 48 kHz stereo from then on.
//
// The same recipe gives the same sound everywhere: the noise is dice with a fixed start, and nothing
// here looks at a clock.
#include <cstdint>
#include <string>
#include <vector>

namespace sound {

struct Slide {               // from one value to another, evenly to the ear
    float from = 0, to = 0;
    Slide() = default;
    Slide(float v) : from(v), to(v) {}
    Slide(float a, float b) : from(a), to(b) {}
};

struct Layer {
    enum Wave : uint8_t { kSine, kTriangle, kSaw, kSquare, kNoise, kBell, kGlass, kWaves };
    enum Filter : uint8_t { kNone, kLow, kHigh, kBand };
    static constexpr int kMostNotes = 6, kMostVoices = 7;
    Wave wave = kSine;
    float at = 0;                         // seconds into the sound
    float attack = 0.002f, hold = 0, decay = 0.2f;   // up over attack, stays for hold, gone (-60 dB) after decay
    bool swell = false;                   // the attack comes slowly and then fast, as a sound played backwards
    Slide hz{440};                        // the pitch
    float glide = 0;                      // seconds its slide takes; 0: as long as the layer
    int n_notes = 0;
    float notes[kMostNotes] = {};         // a chord: semitones from the pitch. None: the pitch alone
    int voices = 1;                       // so many of it a little apart in pitch
    float detune = 12;                    // how far apart, cents, the outermost two
    float width = 0;                      // how far to the sides those voices are, 0 to 1
    float level = 0.5f, pan = 0;          // pan: -1 left, 1 right
    Filter filter = kNone;
    Slide cutoff{8000};                   // Hz, sliding as the pitch does, over
    float sweep = 0;                      // so many seconds; 0: as long as the layer
    float q = 0.7f;                       // how much it rings at the cutoff, 0.5 to 12
    float drive = 0;                      // pushed into a soft clip: warmth, then grit. 0 to 1
    float fm = 0, fm_ratio = 2, fm_decay = 0;   // the pitch moved by a tone of its own: how much, at which multiple, gone after
    float vibrato = 0, vibrato_hz = 5;    // semitones
    float tremolo = 0, tremolo_hz = 8;    // 0 to 1
    float length() const { return attack + hold + decay; }
};

struct Recipe {
    static constexpr int kMostLayers = 12;
    static constexpr float kMostSeconds = 8;
    std::vector<Layer> layers;
    float volume = 0.7f;                  // how loud beside the mod's other sounds, 0 to 1
    float room = 0, room_seconds = 1.2f, room_tone = 5000;   // how much of a room, how long it rings, and how bright (Hz)
    float echo = 0, echo_seconds = 0.18f; // one repeat after another, each this much quieter, left and right in turn
    float punch = 0;                      // the start brought forward, 0 to 1
    bool loop = false;                    // made to go round without a seam
    float seconds = 0;                    // cut (or a loop: made) to this long; 0: until it has died away
};

struct Pcm {                              // 48 kHz, left and right
    static constexpr int kRate = 48000;
    std::vector<int16_t> lr;
    bool loop = false;
    size_t frames() const { return lr.size() / 2; }
};

// How long it will be, at the most: what it takes up is known before it is made.
float length(const Recipe& r);
// give_up, asked between layers: true ends it with nothing (the mod was taken off).
Pcm render(const Recipe& r, bool (*give_up)(void*) = nullptr, void* arg = nullptr);

}  // namespace sound
