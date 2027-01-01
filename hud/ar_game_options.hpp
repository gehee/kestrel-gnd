#pragma once
// What the pilot chose on each AR game's own page (AR's panel, and the Companion's AR page): one
// value for each option a game's mod declares ("settings" in its mod.json, armod/package.hpp),
// kept for each game by itself, so that it is there after a restart.
//
// Where: on the recordings partition, beside the mods, a file for each game - an update of fpvOS
// does not touch it, and nothing of one game is in another's:
//
//   fpvos/mod-settings/<mod id>.conf      <option id>: 2
//
// and in the goggles' own settings file too, for while that partition cannot be used, and to make
// the files again after a format. A game's own file, where there is one, is what counts.
//
//   mod_<mod id>_<option id>: 2
//
// An option of a game that came with the goggles and had a setting of its own before there were
// pages is still kept under that setting's key, so that what was chosen then is what is chosen now,
// and an older fpvOS put back on reads it as it left it: Air Race's level and distance, the
// canyon's number in Worlds, AR Gates' ghost, lines and rabbit.
//
// What is kept is only taken where it is one of the option's values: one that is not any more (the
// mod was changed, the file edited by hand) counts as not chosen, and the option is as it came.
// Nothing here is the engine's: the play area, the height limit and the room are AR's own settings,
// which a game reads and cannot change.
#include <map>
#include <memory>
#include <mutex>
#include <string>

#include "armod/library.hpp"
#include "base/settings.hpp"

class ArGameOptions {
public:
    using Option = armod::Manifest::Setting;
    explicit ArGameOptions(Settings& settings) : settings_(settings) {}

    // The folder of the games' own files ("": there is none to write in now). Called before anything is read or
    // changed: the files not read yet are, and a game that has none gets one with what the goggles remember for it.
    void keep_in(const std::string& dir, const armod::Library& mods);

    // As it is now: what was chosen, where that is one of its values; else as the game came.
    int get(const std::string& mod, const Option& o) const;
    // Chosen. False: not one of its values (or a row that only opens a page), and nothing is changed.
    bool set(const std::string& mod, const Option& o, int value);
    // All of a game's back as it came. How many were not.
    int defaults(const armod::Manifest& m);
    // What was chosen and is still on its way to the games' own files (written some 200 ms after, by a thread
    // of their own): written now. The caller waits for the card: not for a thread that draws in flight.
    void flush();

    // Every game's, by "<mod id>.<option id>": what the pictures are made from (ArChoice).
    using Values = std::map<std::string, int>;
    Values all(const armod::Library& mods) const;
    static int of(const Values& v, const armod::Library* mods, const char* mod, const char* option);

private:
    struct File {
        Settings kept;
        bool there = false;   // on the partition, or on its way
    };
    int remembered(const std::string& mod, const Option& o) const;      // what the goggles' settings file says
    void remember(const std::string& mod, const Option& o, int value);
    bool make_dir() const;
    Settings& settings_;
    mutable std::mutex mu_;   // (the panel's thread, and the Companion's page's)
    std::string dir_;
    std::map<std::string, std::unique_ptr<File>> files_;   // by the mod's id (null: one there that is not a game's file, left alone)
};
