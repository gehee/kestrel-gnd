#pragma once
// The pilot's maps for the mods (hud/ar_maps.hpp), for the Companion's Map Editor: ui/remote_config's files "maps".
//
// The list, with nothing of where any of them is:
//     mod.MOD: LOCKDOWN                        a mod that takes maps, by its name
//     takes.MOD.WHICH: ARENAS                  and what it lets the pilot make
//     map.MOD.WHICH.ID: things mark            one there is; mark: of its file as it is now
//     name.MOD.WHICH.ID: Barn yard
//     why.MOD.WHICH.ID: ...                    it cannot be played, and why
//     now.MOD.WHICH: ID                        the one played on, if there is one
//     most: 65536                              bytes a map can have
// Asked for by name, JSON in short lines:
//     maps/MOD/WHICH                           its declaration, as the mod's mod.json has it
//     maps/MOD/WHICH/ID                        the map's file, its place too
// A map comes in parts, as a mod's zip does (hud/ar_mods_page.hpp), and is then checked and put there whole:
//     maps: begin BYTES CRC32
//     maps: part N                             base64 follows; 1, 2, ...
//     maps: save MOD WHICH new                 the first of its kind there is the one played on at once
//     maps: save MOD WHICH ID MARK             in that one's place
// and
//     maps: delete MOD WHICH ID MARK
//     maps: choose MOD WHICH ID                (or none)
// MARK is what the list said: one that has changed since is left alone. Nothing is changed while the aircraft is armed.
#include <cstdint>
#include <functional>
#include <string>

#include "hud/ar_maps.hpp"
#include "ui/remote_config.hpp"

class ArMapsPage : public kestrel_ui::remote_config::Files {
public:
    explicit ArMapsPage(ArMaps& maps) : maps_(maps) {}
    std::function<std::string()> busy;                                      // why nothing may be changed now ("": it may)
    std::function<std::shared_ptr<const armod::Library>()> mods;
    std::function<void()> changed;                                          // one was written, deleted or chosen

    std::string id() const override { return "maps"; }
    bool text(const std::string& which, std::string* out) override;
    std::string change(const std::string& what, const std::string& body) override;

private:
    ArMaps& maps_;
    std::string file_;            // what has come so far
    size_t size_ = 0;
    uint32_t crc_ = 0;
    int next_ = 0;                // the part to come; 0: none is
};
