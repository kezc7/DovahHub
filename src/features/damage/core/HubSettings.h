#pragma once

#include "Config.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace dovah::core
{
    // The options DovahHub shows on its Settings tab, and every INI option for the DovahDamage tab's own
    // settings page. The keys are the INI keys.

    // AddSettings' schema, with the current values
    [[nodiscard]] std::string HubSettingsSchema(const Config& config);
    // the "settings" reply: {"<key>":value,...}
    [[nodiscard]] std::string HubSettingsValues(const Config& config);

    // Every INI option, for the settings page on the DovahDamage tab: {"language", "sections":[{"id",
    // "title", "rows":[...]}]}, in the INI's sections and order. A row is as in HubSettingsSchema, plus
    // "colour" rows (options of #RRGGBB values) and "restart": true for what applies after a restart.
    [[nodiscard]] std::string OptionsSchema(const Config& config);
    // how many options OptionsSchema lists: every key of the shipped INI
    [[nodiscard]] std::size_t OptionCount() noexcept;
    // one option's value as the page shows it, as JSON ("null" for an unknown key)
    [[nodiscard]] std::string OptionValue(const Config& config, std::string_view key);

    struct HubSettingChange
    {
        std::string section;
        std::string key;
        // as it goes in the INI
        std::string iniValue;
    };

    // The "setting" request's payload. Changes config and fills change on success,
    // otherwise returns why it was refused.
    [[nodiscard]] std::string ApplyHubSetting(std::string_view payload, Config& config, HubSettingChange& change);

    // DDA-44: what kind of refusal ApplyHubSetting's reason is, for the page: "order" when the damage thresholds
    // would no longer rise one above the other, otherwise "value"
    [[nodiscard]] std::string_view RefusalKind(std::string_view error) noexcept;

    // DDA-43: Reset to defaults on the DovahDamage tab's Settings page. Every option goes back to the shipped INI's
    // value except the language, which stays as the player chose it. Changes config, and returns one change for each
    // option that moved, to write to the INI.
    [[nodiscard]] std::vector<HubSettingChange> ResetToDefaults(Config& config);

    // DDA-47: the style presets, in the page's order: Default, Minimal, Arcade, HighContrast. A preset sets every look
    // setting any preset touches (the rest of a preset's are the shipped values), so switching from one to another
    // leaves nothing of the first behind.
    [[nodiscard]] const std::vector<std::string>& PresetNames();
    // Changes config to the preset and returns one change for each setting that moved, to write to the INI, as
    // ResetToDefaults does; empty for an unknown name.
    [[nodiscard]] std::vector<HubSettingChange> ApplyPreset(std::string_view name, Config& config);
    // the preset whose look settings all match config, or "Custom"
    [[nodiscard]] std::string MatchingPreset(const Config& config);
}
