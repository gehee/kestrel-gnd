#pragma once
// The mods the pilot put on the goggles (fpvOS ModKit), of every kind, for the fpvOS Companion:
// ui/remote_config's files "mods".
//
// The list ("show: mods 1"), a mod a few lines:
//     takes.ar-game: AR games          a kind of mod these goggles take, and the heading of its group: a line each
//     later.theme: Themes              a kind they know of and do not take yet
//     api: 0.1                         what an AR game may ask for here
//     device: caddx-ascent-vrx-pro     which receiver this is, and its chip: a mod's "devices" is held against them
//     soc: rk3568
//     most: 33554432                   the largest zip taken, bytes: 32 MB with a card to put it on, 4 MB without
//     keeps: card                      where a mod put on now goes: "card", the folder fpvos/mods on the SD card, which an
//                                      update of fpvOS does not touch; "goggles", with no card to write on: their own
//                                      memory, until there is a card again (it is moved there then)
//     mod.ID: VERSION MARK ok          or "bad" for one that cannot be played, with
//     why.ID: NOT FOR THIS RECEIVER
//     name.ID: NAME
//     by.ID: who made it
//     at.ID: card                      it is on the SD card (fpvos/mods there)
//     of.ID: ar-game                   its kind; one of a kind these goggles do not know is "bad", with its own word here
//     from.ID: github:OWNER/REPO@COMMIT TAG   where the Companion that put it on got it, as it said (none: a zip, or by hand)
//     own.ID: VERSION                  one that came with the goggles: it cannot be taken off
//     now: ID                          the one that is on, if it is one of the pilot's
//     last: ...                        why the last change was refused, whole (an answer has room for 63 characters)
// Changes, on the request's first line:
//     mods: begin SIZE CRC             a zip is on its way: so many bytes, and its CRC-32 as 8 hex digits
//     mods: part N                     its next part, base64, on the lines after: N from 1, in order
//     mods: from github:OWNER/REPO@COMMIT TAG   where that zip is from (a-z A-Z 0-9 . _ / @ : - and one space, 160 at
//                                      the most): kept beside the mod, for the list. After the parts, before "install".
//     mods: install                    all of it is here: checked whole, then put on - in the place of the one
//                                      of the same id, if there is one. A mod that would be stopped is not put on.
//     mods: delete ID MARK             MARK as the list had it
//     mods: choose ID                  the one that is on; "none": none of them
// A zip is checked as one from the SD card is (armod/unzip, armod/package): nothing in it can be written
// outside the mod's own place, and what is wrong with it is said in words. Nothing is changed while the
// aircraft is armed.
#include <cstdio>
#include <functional>
#include <memory>
#include <string>

#include "armod/devices.hpp"
#include "armod/library.hpp"
#include "ui/remote_config.hpp"

class ArModsPage : public kestrel_ui::remote_config::Files {
public:
    static constexpr size_t kMostZip = 32u << 20, kMostHere = 4u << 20;   // on the card; in the goggles' own memory
    explicit ArModsPage(std::string dir) : dir_(std::move(dir)) {}
    ~ArModsPage() override { drop(); }
    ArModsPage(const ArModsPage&) = delete;
    ArModsPage& operator=(const ArModsPage&) = delete;
    // The folder fpvos/mods on the SD card, if the card can be written now ("": it cannot, or unset: there is
    // none). A mod is put there; in dir, the goggles' own memory, only without it.
    std::function<std::string()> card;
    const armod::Device* device = &armod::this_device();                // which receiver this is (a test's: another)
    std::function<std::string()> busy;                                  // why nothing may be changed now ("": it may)
    std::function<std::shared_ptr<const armod::Library>()> mods;        // the ones there are
    std::function<std::string()> chosen;                                // the one of the pilot's that is on ("": none)
    std::function<void()> changed;                                      // one was put on or taken off: read them anew
    std::function<bool(const std::string& id)> choose;                  // put it on ("": none of them); false: it cannot be

    std::string id() const override { return "mods"; }
    bool text(const std::string& which, std::string* out) override;
    std::string change(const std::string& what, const std::string& body) override;

private:
    std::string refuse(const std::string& why);   // kept whole for the list; given back cut to an answer's length
    std::string install();
    bool ours(const std::string& path, const std::string& card_dir) const;   // in one of the two places a mod of the pilot's can be
    void drop();                   // no zip is on its way any more
    std::string dir_;
    std::string coming_;           // the file its parts are written to, where it is to stay: it is never whole in memory
    size_t have_ = 0;              // as much of it as has come,
    uint32_t sum_ = 0;             // and its CRC-32 so far
    std::string from_;             // where it is from, if that was said
    size_t size_ = 0;
    uint32_t crc_ = 0;
    int next_ = 0;                 // the part waited for; 0: no zip is on its way
    std::string last_;
};
