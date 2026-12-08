#pragma once
#include "ui/model.hpp"
#include "base/settings.hpp"

namespace kestrel_ui {
// The UI's preferences, in the settings file every receiver keeps
// (ui/settings.hpp). A key the file does not hold takes the default given
// here, so a receiver keeps its own defaults until the user picks.
UiPreferences load_preferences(Settings& settings, const UiPreferences& defaults = {});
// Writes what is already in the file or differs from the receiver's defaults
// (those it loads with).
void store_preferences(Settings& settings, const UiPreferences& preferences, const UiPreferences& defaults = {});

// The AR9311s' older file of their own (KESTREL_UI_SETTINGS=1): read whole,
// any unknown or invalid line refused (throws).
UiPreferences read_preferences_file(const std::string& path);
// Moves that file into the settings, once: read, stored, flushed, then
// checked in the settings file at settings_path, then renamed to
// <path>.migrated. False when there is none; throws, leaving it, when it
// cannot be read or its values did not reach the settings file.
bool migrate_preferences_file(const std::string& path, Settings& settings, const std::string& settings_path);
} // namespace kestrel_ui
