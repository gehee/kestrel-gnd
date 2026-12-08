#pragma once
// SYSTEM > Where You Fly: the area, country, time zone and licence, as the
// menu's controls, on every receiver. The rules are region/zones.hpp's.
#include "ui/backend_state.hpp"
#include "region/zones.hpp"
#include "system/gnd/radio.hpp"
#include <algorithm>
#include <map>
#include <stdexcept>
#include <string>

namespace kestrel_ui {

// The four rows as choices, for a zone (-1: none chosen) and the licence: the
// zone in force, or the one a menu is showing before it is applied. Country
// and Timezone are disabled until an area is chosen.
inline std::map<std::string, ReceiverControl> region_choices(int zone, bool licensed) {
    std::map<std::string, ReceiverControl> out;
    auto add = [&](const char* id, int value, std::vector<ReceiverChoice> choices) {
        auto& c = out[id]; c.known = true; c.enabled = true; c.value = value; c.choices = std::move(choices);
    };
    const int area = zone < 0 ? -1 : zones::zone(zone).area;
    std::vector<ReceiverChoice> areas{{-1, "NOT SET"}}, countries, tz;
    for (int i = 0; i < zones::area_count(); ++i) areas.push_back({i, zones::area_name(i)});
    add("area", area, std::move(areas));
    add("licence", licensed, {{0, "NO"}, {1, "YES"}});
    if (zone >= 0) {
        const int country = zones::zone(zone).country;
        for (int c : zones::countries_in(area)) countries.push_back({c, zones::country(c).name});
        for (int z : zones::zones_in(area, country)) tz.push_back({z, zones::zone(z).city});
        add("country", country, std::move(countries));
        add("timezone", zone, std::move(tz));
        // Which zone exactly, and whose rules the channel page uses.
        const std::string rules = std::string(". Only the clock follows this; the channel rules are ") +
            zones::country(country).name + "'s either way" +
            (zones::has_rules(country) ? "." : ", and none are known for it yet.");
        for (const auto& z : out["timezone"].choices) out["timezone"].choice_help.push_back(zones::zone(z.value).name + rules);
    } else {
        add("country", -1, {{-1, "NOT SET"}});
        add("timezone", -1, {{-1, "NOT SET"}});
        for (const char* id : {"country", "timezone"}) { out[id].enabled = false; out[id].reason = "Choose an area first."; }
    }
    return out;
}

// Timezone is listed only where the country has more than one zone: the
// channel rules are the country's, so there is nothing else to choose.
inline bool region_timezone_listed(int zone) {
    if (zone < 0) return false;
    const zones::Zone& z = zones::zone(zone);
    return zones::zones_in(z.area, z.country).size() > 1;
}

// The zone a choice on Area, Country or Timezone lands on, from `zone`: a
// new area on its first country's first zone, a new country on its first
// zone. Throws when the value is not one of the row's choices.
inline int region_pick(const std::string& id, int value, int zone) {
    const auto all = region_choices(zone, false);
    const auto at = all.find(id);
    if (id == "licence" || at == all.end() || !at->second.enabled ||
        std::none_of(at->second.choices.begin(), at->second.choices.end(), [&](const auto& v) { return v.value == value; }))
        throw std::invalid_argument("Region choices changed; reopen this setting");
    if (id == "area") {
        if (value < 0) return -1;
        if (zone >= 0 && zones::zone(zone).area == value) return zone;
        const auto countries = zones::countries_in(value);
        if (countries.empty()) throw std::runtime_error("No countries in this area");
        return zones::zones_in(value, countries.front()).front();
    }
    if (id == "country") {
        const auto& current = zones::zone(zone);
        return current.country == value ? zone : zones::zones_in(current.area, value).front();
    }
    return value;
}

class RegionControls {
public:
    // The radio is told when the region changes: AUTO's channels are judged
    // by the country, the licence and the time zone.
    explicit RegionControls(gnd::Radio& radio) : radio_(radio) {}
    bool owns(const std::string& id) const { return id=="area" || id=="country" || id=="timezone" || id=="licence"; }
    void update(BackendState& state) const {
        for (auto& [id, control] : region_choices(zones::selected(), zones::licensed())) state.controls[id] = std::move(control);
    }
    std::string apply(const std::string& id,int value) const {
        if (id == "licence") {
            if (value != 0 && value != 1) throw std::invalid_argument("Region choices changed; reopen this setting");
            zones::set_licensed(value != 0);
        } else zones::select(region_pick(id, value, zones::selected()));
        zones::apply_pending_tz();
        radio_.region_changed();
        return "Region preference applied";
    }
private:
    gnd::Radio& radio_;
};
} // namespace kestrel_ui
