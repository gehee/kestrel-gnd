#pragma once
// A sound's recipe as a mod writes it (modkit/MOD.md, "Sounds"): an entry of its sounds.json, or a
// table given to sound.make in its script. Both are read here, by the same rules.
#include <string>

#include "synth/synth.hpp"
#include "third_party/nlohmann/json.hpp"

namespace armod {

// False: what is wrong with it, by the key ("layer 2: \"decay\" is 0.005 to 8, not 12").
bool read_recipe(const nlohmann::json& j, sound::Recipe* out, std::string* why);

}  // namespace armod
