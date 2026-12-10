#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "core/Json.h"
#include "core/Settings.h"

// The DovahHub module's requests that need no game: the settings schema and values, a changed setting, and noting
// DovahHub's language. The plugin answers the rest (lists, actions) with game data.
namespace keepsakes
{
    // AddSettings' schema in the language the settings show in
    std::string SettingsSchema(const Settings& a_settings);

    // the "settings" reply: {"language":"follow","posters":true,...}
    std::string SettingsValues(const Settings& a_settings);

    // "setting" {"key":...,"value":...}: the settings with that change applied, or nullopt for an unknown key or a
    // value of the wrong kind. The result is clamped.
    std::optional<Settings> ApplySetting(const Settings& a_settings, const json::Value& a_payload);

    // "settings" and "section" carry DovahHub's language (0.95.17+). True when lastHubLanguage changed.
    bool NoteHubLanguage(Settings& a_settings, const json::Value& a_payload);
}
