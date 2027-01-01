#pragma once
// AR's settings as the fpvOS Companion's AR page has them: ui/remote_config's page "ar".
//
// Each is described here, once - what it is called, what it does, what it takes, its default - and
// the page draws what it is told, so that one more here (ar_settings.cpp: kItems) is one more on the
// page, with nothing to change in the Companion. As lines, KEY being the setting's:
//
//   group.G: Games                  a heading, and those of its settings after it, in this order;
//   about.G: ...                    what is said under it,
//   facts.G: Camera tilt=25 degrees|GPS rate=...     what is only shown,
//   badge.G: Linked now             and a word beside the heading
//   item.KEY: G number              in group G: number, choice, switch (on, off) or action (a button)
//   KEY: 120                        as it is now ("default" sets it back; "go" does an action)
//   label.KEY, help.KEY             its name; what it does, in a sentence or two
//   default.KEY: 120
//   range.KEY: 60,300,10            a number's: lowest, highest, step
//   unit.KEY: m
//   choices.KEY: 0=Auto|1=Camera    a choice's values, and words for them
//   special.KEY: 0=Not set          a number's values that are words instead, chosen from a list whose
//   custom.KEY: 6=Set the size      last entry opens the number (starting there)
//   confirm.KEY: ...                an action asks this first
//   fold.KEY: Fine tuning           shown under this heading within its group, folded away
//   as.KEY: OTHER                   whatever is not said of it here is as said of OTHER
//   when.KEY: restart               it is taken when the goggles start next (not said: at once)
//   part.G: AR engine               the groups that say the same are shown together under that heading
//
// Two kinds of setting are here. AR's own, whatever the game (the parts "AR engine", "Quads" and
// "Advanced"): described in ar_settings.cpp. And each game's own options (the part "Each game"), a
// group for each game that has any, "game.<mod id>", its items "game.<mod id>.<option id>": these
// are not written here at all, but made from the mod's "settings" (armod/package.hpp), the same
// list AR's panel draws the game's page from on the goggles - so a mod the pilot put on has its
// options on this page too, and one more option in a mod is one more here. They are kept by
// hud/ar_game_options.hpp, and not changed while the aircraft is armed.
//
// Not here, on purpose: how much the tracker trusts each sensor (ekf_*, stand_*), and anything of
// where the quad flies - no latitude, no longitude, no course, no play area.
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "hud/ar_game_options.hpp"
#include "ui/remote_config.hpp"

class ArSettings : public kestrel_ui::remote_config::Page {
public:
    struct Quad { std::string id, model, sensor = {}; };   // its file's name (the air unit's address), and what it says it is and has
    // games: where the games' options are kept (the panel's own); none given, one of its own.
    explicit ArSettings(Settings& settings, ArGameOptions* games = nullptr) : settings_(settings), own_options_(settings), options_(games ? *games : own_options_) {}
    // The mods there are, for their options (unset: none are shown); the id of the one whose game is on ("": none);
    // and why nothing of a game's may be changed now ("": it may).
    std::function<std::shared_ptr<const armod::Library>()> mods;
    std::function<std::string()> game_on;
    std::function<std::string()> busy;
    // The quad linked now ({}: none); and: write what is still on its way to the quads' files.
    std::function<Quad()> linked;
    std::function<void()> settle;

    std::string id() const override { return "ar"; }
    std::string text() override;
    Check check(const std::string& key, const std::string& value, std::string& error) override;
    bool take(const std::string& key, const std::string& value) override;
    // A game's option this request changed is in the game's own file before the Companion is told it is done:
    // the goggles may be switched off as soon as it says so. Nothing of a game's is taken while armed (busy), so
    // this writes nothing in flight.
    std::string done() override;
    // What was changed since the last call: any setting, and which quads' own.
    bool changed(std::set<std::string>* quads);

    static constexpr size_t kMostQuads = 8;   // the ones flown last

private:
    std::string dir() const;
    std::vector<Quad> quads() const;
    void quad_text(const Quad& q, bool now, const std::string& first, std::string* out) const;
    // A game's option by its key "game.<mod id>.<option id>"; null: there is none. held: the mods it is one
    // of, to keep for as long as the option is used: the goggles may read their mods anew meanwhile, and
    // the list this one is in is then let go of by them.
    const armod::Manifest::Setting* game_option(const std::string& key, std::string* mod, std::shared_ptr<const armod::Library>* held) const;
    void games_text(std::string* out) const;
    Settings& settings_;
    ArGameOptions own_options_;
    ArGameOptions& options_;
    bool changed_ = false;
    bool games_changed_ = false;   // a game's option was taken since done()
    std::set<std::string> quads_changed_;
};
