// Host test of the countries' height limits (region/height_limits.cpp): the table is whole,
// and what is not known is not made up.
#include <cstdio>
#include <cstring>
#include <set>
#include <string>

#include "region/zones.hpp"

static int fails = 0;
#define CHECK(x) do { if (!(x)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)

static int code(const char* cc) {
    for (int i = 0; i < zones::country_count(); i++) if (!std::strcmp(zones::country(i).code, cc)) return i;
    return -1;
}

int main() {
    std::set<std::string> seen;
    for (int i = 0; i < zones::data::kHeightLimitCount; i++) {
        const zones::HeightLimit& h = zones::data::kHeightLimits[i];
        CHECK(code(h.country) >= 0);
        CHECK(seen.insert(h.country).second);                      // one line each
        CHECK(h.metres == 0 || (h.metres >= 30 && h.metres <= 150));
        CHECK((h.metres == 0) == (h.why[0] != 0));                 // no figure, and it says why
        CHECK(std::strlen(h.why) < 40);                            // it fits the picture
        CHECK(std::strlen(h.source) > 10 && std::strlen(h.checked) == 10);
        CHECK(zones::height_limit(code(h.country)) == &h);
    }
    // Where 120 m would be wrong.
    CHECK(zones::height_limit(code("BR"))->metres == 60);
    CHECK(zones::height_limit(code("BA"))->metres == 30);
    CHECK(zones::height_limit(code("JP"))->metres == 150);
    CHECK(zones::height_limit(code("FR"))->metres == 120);
    CHECK(zones::height_limit(code("SG"))->metres == 0);           // counted from the sea
    // Not looked up, or not found: not known. Nor with no country set.
    for (const char* cc : { "VN", "EG", "RU", "UA", "AQ", "RE" }) CHECK(!zones::height_limit(code(cc)));
    CHECK(!zones::height_limit(-1) && !zones::height_limit(100000));
    std::printf(fails ? "%d FAILED\n" : "height_limits_test: ok, %d countries\n", fails ? fails : zones::data::kHeightLimitCount);
    return fails ? 1 : 0;
}
