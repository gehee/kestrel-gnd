#pragma once
// What a mod keeps from one flight to the next: a table of its script's, as text and back. Made and read in the mod's
// own process: to the goggles it is so many bytes, kept in a file and handed back.
#include <string>

struct lua_State;

namespace modhost {

constexpr const char* kSavedFile = "saved\n";          // among the files it is handed (no file of a mod can have that name)

namespace saved {
constexpr size_t kMost = 256u << 10;
constexpr int kDeep = 12;
// The table at idx as JSON. False: there is something in it that cannot be kept, and what.
bool write(lua_State* L, int idx, std::string* out, std::string* why);
// And back: a table on the stack. False: nothing is on it.
bool read(lua_State* L, const std::string& text, std::string* why);
}  // namespace saved

}  // namespace modhost
