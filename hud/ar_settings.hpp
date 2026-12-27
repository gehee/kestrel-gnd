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
//
// Not here, on purpose: how much the tracker trusts each sensor (ekf_*, stand_*), and anything of
// where the quad flies - no latitude, no longitude, no course, no play area.
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "ui/remote_config.hpp"

class ArSettings : public kestrel_ui::remote_config::Page {
public:
    struct Quad { std::string id, model; };   // its file's name (the air unit's address), and what it says it is
    explicit ArSettings(Settings& settings) : settings_(settings) {}
    // The quad linked now ({}: none); and: write what is still on its way to the quads' files.
    std::function<Quad()> linked;
    std::function<void()> settle;

    std::string id() const override { return "ar"; }
    std::string text() override;
    Check check(const std::string& key, const std::string& value, std::string& error) override;
    bool take(const std::string& key, const std::string& value) override;
    // What was changed since the last call: any setting, and which quads' own.
    bool changed(std::set<std::string>* quads);

    static constexpr size_t kMostQuads = 8;   // the ones flown last

private:
    std::string dir() const;
    std::vector<Quad> quads() const;
    void quad_text(const Quad& q, bool now, const std::string& first, std::string* out) const;
    Settings& settings_;
    bool changed_ = false;
    std::set<std::string> quads_changed_;
};
