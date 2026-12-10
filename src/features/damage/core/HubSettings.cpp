#include "HubSettings.h"

#include "third_party/nlohmann/json.hpp"

#include <array>
#include <cctype>
#include <cmath>
#include <algorithm>
#include <format>
#include <variant>

namespace dovah::core
{
    namespace
    {
        using json = nlohmann::json;

        struct Range
        {
            float Config::*member;
            float min;
            float max;
            float step;
            const char* unit;  // a catalogue key
        };

        struct Count
        {
            std::size_t Config::*member;
            std::size_t min;
            std::size_t max;
            std::size_t step;
        };

        // the label is "setting.<key>" in locales/, and "setting.<key>.note" is shown under it when English has one
        struct Setting
        {
            const char* key;
            const char* section;
            std::variant<bool Config::*, Range, Count, AnimationPreset Config::*, AggregationMode Config::*, Colour Config::*,
                         Language Config::*>
                value;
            // on DovahHub's own Settings tab too, not only on the DovahDamage tab's settings page
            bool inHub{ false };
        };

        // the INI value, which is also the catalogue's "animation.<name>"
        constexpr std::array<std::pair<AnimationPreset, const char*>, 5> kAnimations{ {
            { AnimationPreset::Float, "Float" },
            { AnimationPreset::Arc, "Arc" },
            { AnimationPreset::Pop, "Pop" },
            { AnimationPreset::Fade, "Fade" },
            { AnimationPreset::Minimal, "Minimal" },
        } };
        // the INI value, which is also the catalogue's "aggregation.<name>"
        constexpr std::array<std::pair<AggregationMode, const char*>, 3> kAggregations{ {
            { AggregationMode::Off, "Off" },
            { AggregationMode::Target, "Target" },
            { AggregationMode::TargetAndType, "TargetAndType" },
        } };
        // the colours a colour setting offers, as #RRGGBB, and their catalogue name "colour.<name>"; the
        // shipped colours are all among them, and a value from the INI that isn't stays offered as it is
        constexpr std::array<std::pair<const char*, const char*>, 12> kColours{ {
            { "#FFFFFF", "white" },
            { "#A0A0A0", "grey" },
            { "#FF2D2D", "red" },
            { "#FF9628", "orange" },
            { "#FFE63C", "yellow" },
            { "#50DC50", "green" },
            { "#50FF64", "lightGreen" },
            { "#50DCFF", "cyan" },
            { "#5A8FE0", "blue" },
            { "#B464FF", "purple" },
            { "#FF6EC8", "pink" },
            { "#D8B46B", "gold" },
        } };

        const std::array<Setting, 60> kSettings{ {
            { "bEnabled", "General", &Config::enabled, true },
            { "bShowPlayerDamage", "General", &Config::showPlayerDamage, true },
            { "bShowFollowerDamage", "General", &Config::showFollowerDamage, true },
            { "bShowDamageTakenByPlayer", "General", &Config::showDamageTakenByPlayer, true },
            { "bShowNPCvsNPCDamage", "General", &Config::showNpcVsNpcDamage, true },
            { "bShowSneakLabels", "General", &Config::showSneakLabels, true },
            { "bShowCriticalLabels", "General", &Config::showCriticalLabels, true },
            { "bShowBlockedLabels", "General", &Config::showBlockedLabels },
            { "bMarkPlayerDamage", "General", &Config::markPlayerDamage },
            { "bShowHealing", "General", &Config::showHealing, true },
            { "bShowElementalDamage", "General", &Config::showElementalDamage, true },
            { "bShowLocationLabels", "General", &Config::showLocationLabels, true },
            { "bFollowActors", "General", &Config::followActors },
            { "bMagnitudeColours", "General", &Config::magnitudeColours, true },
            { "sLanguage", "General", &Config::language, true },
            { "bDebugLogging", "General", &Config::debugLogging },
            { "fFontSize", "Display", Range{ &Config::fontSize, 12.0F, 40.0F, 1.0F, nullptr }, true },
            { "fOpacity", "Display", Range{ &Config::opacity, 0.2F, 1.0F, 0.1F, nullptr }, true },
            { "fDisplayDuration", "Display", Range{ &Config::displayDurationSeconds, 0.5F, 3.0F, 0.1F, "unit.seconds" }, true },
            { "fFadeDuration", "Display", Range{ &Config::fadeDurationSeconds, 0.0F, 3.0F, 0.1F, "unit.seconds" } },
            { "fRenderDistance", "Display", Range{ &Config::renderDistance, 1000.0F, 10000.0F, 500.0F, "unit.units" }, true },
            { "sAnimation", "Display", &Config::animation, true },
            { "fOffsetX", "Display", Range{ &Config::offsetX, -200.0F, 200.0F, 5.0F, nullptr } },
            { "fOffsetY", "Display", Range{ &Config::offsetY, -200.0F, 200.0F, 5.0F, nullptr } },
            { "fOffsetZ", "Display", Range{ &Config::offsetZ, 0.0F, 300.0F, 10.0F, "unit.units" } },
            { "sAggregation", "Display", &Config::aggregation },
            { "fAggregationWindowMs", "Display", Range{ &Config::aggregationWindowMs, 0.0F, 1000.0F, 50.0F, "unit.ms" } },
            { "fMinimumDamage", "Display", Range{ &Config::minimumDamage, 0.0F, 10.0F, 0.5F, nullptr } },
            { "fMinimumHealing", "Display", Range{ &Config::minimumHealing, 0.0F, 100.0F, 1.0F, nullptr } },
            { "bScaleWithDistance", "Display", &Config::scaleWithDistance },
            { "fEmphasisScale", "Display", Range{ &Config::emphasisScale, 1.0F, 2.0F, 0.05F, "unit.times" } },
            { "bSeparateTargets", "Display", &Config::separateTargets },
            { "bAlternateArc", "Display", &Config::alternateArc },
            { "bShowFightReadout", "Display", &Config::showFightReadout },
            { "fSmallDamageWindowMs", "Display", Range{ &Config::smallDamageWindowMs, 0.0F, 2000.0F, 50.0F, "unit.ms" } },
            { "fMediumDamageThreshold", "Display", Range{ &Config::mediumDamageThreshold, 5.0F, 200.0F, 5.0F, nullptr } },
            { "fHighDamageThreshold", "Display", Range{ &Config::highDamageThreshold, 10.0F, 500.0F, 5.0F, nullptr } },
            { "fMassiveDamageThreshold", "Display", Range{ &Config::massiveDamageThreshold, 20.0F, 1000.0F, 10.0F, nullptr } },
            { "bShowHitMarker", "HitMarker", &Config::showHitMarker, true },
            { "fHitMarkerSize", "HitMarker", Range{ &Config::hitMarkerSize, 0.5F, 3.0F, 0.1F, nullptr }, true },
            { "fHitMarkerStartScale", "HitMarker", Range{ &Config::hitMarkerStartScale, 1.0F, 3.0F, 0.1F, "unit.times" }, true },
            { "fHitMarkerDuration", "HitMarker", Range{ &Config::hitMarkerDurationSeconds, 0.1F, 1.0F, 0.05F, "unit.seconds" }, true },
            { "sHitMarkerColour", "HitMarker", &Config::hitMarker },
            { "sKillMarkerColour", "HitMarker", &Config::killMarker },
            { "sPhysicalColour", "Colours", &Config::physical },
            { "sFireColour", "Colours", &Config::fire },
            { "sFrostColour", "Colours", &Config::frost },
            { "sShockColour", "Colours", &Config::shock },
            { "sPoisonColour", "Colours", &Config::poison },
            { "sHealingColour", "Colours", &Config::healing },
            { "sUnknownColour", "Colours", &Config::unknown },
            { "sMediumDamageColour", "Colours", &Config::mediumDamage },
            { "sHighDamageColour", "Colours", &Config::highDamage },
            { "sMassiveDamageColour", "Colours", &Config::massiveDamage },
            // the overlay keeps 64 numbers at most, whatever the INI says
            { "iMaxActiveNumbers", "Limits", Count{ &Config::maxActiveNumbers, 1, 64, 1 } },
            { "iMaxQueuedEvents", "Limits", Count{ &Config::maxQueuedEvents, 16, 4096, 16 } },
            { "iMaxEventsPerFrame", "Limits", Count{ &Config::maxEventsPerFrame, 1, 64, 1 } },
            { "iMaxNumbersPerActor", "Limits", Count{ &Config::maxNumbersPerActor, 1, 16, 1 } },
            { "bArrowImpactProbe", "Debug", &Config::arrowImpactProbe },
            { "bSelfTest", "Debug", &Config::selfTest },
        } };

        // the INI's sections in the page's order, each with its heading "group.<section>"
        constexpr std::array<const char*, 6> kSections{ "General", "Display", "HitMarker", "Colours", "Limits", "Debug" };

        template <class Pair, std::size_t N>
        [[nodiscard]] const char* NameOf(const std::array<Pair, N>& names, decltype(Pair::first) value)
        {
            for (const auto& [candidate, name] : names) {
                if (candidate == value) return name;
            }
            return names[0].second;
        }

        // 0.30000001 shows up as 0.3 on the page
        [[nodiscard]] double Rounded(float value) { return std::round(static_cast<double>(value) * 1000.0) / 1000.0; }

        [[nodiscard]] std::string Hex(const Colour& colour, bool withAlpha)
        {
            return withAlpha ? std::format("#{:02X}{:02X}{:02X}{:02X}", colour.a, colour.r, colour.g, colour.b)
                             : std::format("#{:02X}{:02X}{:02X}", colour.r, colour.g, colour.b);
        }

        // #RRGGBB or #AARRGGBB, the # optional
        [[nodiscard]] bool ParseHex(std::string text, Colour& out)
        {
            if (!text.empty() && text.front() == '#') text.erase(0, 1);
            if (text.size() != 6 && text.size() != 8) return false;
            for (const char c : text) {
                if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
            }
            const auto part = [&](std::size_t offset) { return static_cast<std::uint8_t>(std::stoul(text.substr(offset, 2), nullptr, 16)); };
            out = text.size() == 6 ? Colour{ part(0), part(2), part(4), 255 } : Colour{ part(2), part(4), part(6), part(0) };
            return true;
        }

        [[nodiscard]] json Value(const Setting& setting, const Config& config)
        {
            return std::visit(
                [&](const auto& value) -> json {
                    using T = std::decay_t<decltype(value)>;
                    if constexpr (std::is_same_v<T, Range>) return Rounded(config.*(value.member));
                    else if constexpr (std::is_same_v<T, Count>) return config.*(value.member);
                    else if constexpr (std::is_same_v<T, bool Config::*>) return config.*value;
                    else if constexpr (std::is_same_v<T, Language Config::*>) return std::string(LanguageCode(config.*value));
                    else if constexpr (std::is_same_v<T, AnimationPreset Config::*>) return NameOf(kAnimations, config.*value);
                    else if constexpr (std::is_same_v<T, AggregationMode Config::*>) return NameOf(kAggregations, config.*value);
                    else return Hex(config.*value, false);
                },
                setting.value);
        }

        // only takes effect after a restart: the queue is sized at startup, and the arrow hook is installed then
        [[nodiscard]] bool NeedsRestart(std::string_view key)
        {
            return key == "iMaxQueuedEvents" || key == "bShowLocationLabels" || key == "bArrowImpactProbe";
        }

        [[nodiscard]] json Row(const Setting& setting, const Config& config)
        {
            const auto language = config.language;
            const auto label = std::format("setting.{}", setting.key);
            const auto note = label + ".note";
            json row{ { "key", setting.key }, { "label", std::string(Text(language, label)) }, { "value", Value(setting, config) } };
            if (Text(Language::English, note) != note) row["note"] = std::string(Text(language, note));
            if (NeedsRestart(setting.key)) row["restart"] = true;
            const auto choices = [&](const auto& names, std::string_view prefix) {
                json options = json::array();
                for (const auto& [unused, name] : names) {
                    options.push_back({ { "value", name }, { "label", std::string(Text(language, std::format("{}.{}", prefix, name))) } });
                }
                return options;
            };
            std::visit(
                [&](const auto& value) {
                    using T = std::decay_t<decltype(value)>;
                    if constexpr (std::is_same_v<T, Range>) {
                        row["type"] = "range";
                        row["min"] = Rounded(value.min);
                        row["max"] = Rounded(value.max);
                        row["step"] = Rounded(value.step);
                        if (value.unit) row["unit"] = std::string(Text(language, value.unit));
                    } else if constexpr (std::is_same_v<T, Count>) {
                        row["type"] = "range";
                        row["min"] = value.min;
                        row["max"] = value.max;
                        row["step"] = value.step;
                    } else if constexpr (std::is_same_v<T, bool Config::*>) {
                        row["type"] = "toggle";
                    } else if constexpr (std::is_same_v<T, Language Config::*>) {
                        row["type"] = "choice";
                        json options = json::array();
                        for (const auto choice : kLanguages) {
                            options.push_back({ { "value", LanguageCode(choice) }, { "label", NativeName(choice) } });
                        }
                        row["options"] = std::move(options);
                    } else if constexpr (std::is_same_v<T, AnimationPreset Config::*>) {
                        row["type"] = "choice";
                        row["options"] = choices(kAnimations, "animation");
                    } else if constexpr (std::is_same_v<T, AggregationMode Config::*>) {
                        row["type"] = "choice";
                        row["options"] = choices(kAggregations, "aggregation");
                    } else {
                        row["type"] = "colour";
                        json options = json::array();
                        const auto current = Hex(config.*value, false);
                        bool listed = false;
                        for (const auto& [hex, name] : kColours) {
                            options.push_back({ { "value", hex }, { "label", std::string(Text(language, std::format("colour.{}", name))) } });
                            listed = listed || current == hex;
                        }
                        // one the INI set by hand
                        if (!listed) options.push_back({ { "value", current }, { "label", Fill(Text(language, "colour.custom"), { current }) } });
                        row["options"] = std::move(options);
                    }
                },
                setting.value);
            return row;
        }
    }

    std::string HubSettingsSchema(const Config& config)
    {
        json settings = json::array();
        for (const auto& setting : kSettings) {
            if (setting.inHub) settings.push_back(Row(setting, config));
        }
        return json{ { "title", "Damage" }, { "settings", std::move(settings) } }.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    }

    std::string OptionsSchema(const Config& config)
    {
        json sections = json::array();
        for (const auto* section : kSections) {
            json rows = json::array();
            for (const auto& setting : kSettings) {
                if (std::string_view(setting.section) == section) rows.push_back(Row(setting, config));
            }
            sections.push_back({ { "id", section }, { "title", std::string(Text(config.language, std::format("group.{}", section))) },
                                 { "rows", std::move(rows) } });
        }
        // DDA-47: the style presets for the page's Style row, and which one the settings match now
        json presets = json::array();
        for (const auto& name : PresetNames()) {
            presets.push_back({ { "value", name }, { "label", std::string(Text(config.language, std::format("style.{}", name))) } });
        }
        return json{ { "language", std::string(LanguageCode(config.language)) }, { "sections", std::move(sections) },
                     { "style", MatchingPreset(config) }, { "presets", std::move(presets) },
                     { "custom", std::string(Text(config.language, "style.Custom")) } }
            .dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    }

    std::string HubSettingsValues(const Config& config)
    {
        json values = json::object();
        for (const auto& setting : kSettings) {
            if (setting.inHub) values[setting.key] = Value(setting, config);
        }
        return values.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    }

    std::size_t OptionCount() noexcept
    {
        return kSettings.size();
    }

    std::string OptionValue(const Config& config, std::string_view key)
    {
        for (const auto& setting : kSettings) {
            if (key == setting.key) return Value(setting, config).dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
        }
        return "null";
    }

    std::string ApplyHubSetting(std::string_view payload, Config& config, HubSettingChange& change)
    {
        const auto body = json::parse(payload, nullptr, false);
        if (!body.is_object() || !body.contains("key") || !body["key"].is_string() || !body.contains("value")) return "bad payload";
        const auto key = body["key"].get<std::string>();
        const auto& value = body["value"];
        const Setting* setting = nullptr;
        for (const auto& candidate : kSettings) {
            if (key == candidate.key) setting = &candidate;
        }
        if (!setting) return "unknown setting";

        Config updated = config;
        std::string iniValue;
        const auto byName = [&](const auto& names, auto& target, const char* refusal) -> std::string {
            if (!value.is_string()) return "not a name";
            const auto name = value.get<std::string>();
            for (const auto& [preset, presetName] : names) {
                if (name == presetName) {
                    target = preset;
                    iniValue = presetName;
                    return {};
                }
            }
            return refusal;
        };
        const auto error = std::visit(
            [&](const auto& target) -> std::string {
                using T = std::decay_t<decltype(target)>;
                if constexpr (std::is_same_v<T, Range>) {
                    if (!value.is_number()) return "not a number";
                    const auto number = value.get<double>();
                    // a little slack for the page's rounding
                    if (!std::isfinite(number) || number < target.min - 1e-3 || number > target.max + 1e-3) return "out of range";
                    // DDA-33: and back inside the range, or 1.0005 for fOpacity would pass here and fail Validate
                    updated.*(target.member) = std::clamp(static_cast<float>(number), target.min, target.max);
                    iniValue = std::format("{}", Rounded(updated.*(target.member)));
                } else if constexpr (std::is_same_v<T, Count>) {
                    if (!value.is_number()) return "not a number";
                    const auto number = value.get<double>();
                    if (!std::isfinite(number) || number != std::floor(number) || number < static_cast<double>(target.min) ||
                        number > static_cast<double>(target.max)) {
                        return "out of range";
                    }
                    updated.*(target.member) = static_cast<std::size_t>(number);
                    iniValue = std::format("{}", updated.*(target.member));
                } else if constexpr (std::is_same_v<T, bool Config::*>) {
                    if (!value.is_boolean()) return "not true or false";
                    updated.*target = value.get<bool>();
                    iniValue = updated.*target ? "true" : "false";
                } else if constexpr (std::is_same_v<T, Language Config::*>) {
                    if (!value.is_string()) return "not a language";
                    // the code, or the name an older page sent
                    const auto name = value.get<std::string>();
                    for (const auto language : kLanguages) {
                        if (name == LanguageCode(language) || name == LanguageName(language) || name == NativeName(language)) {
                            updated.*target = language;
                            iniValue = LanguageCode(language);
                            return {};
                        }
                    }
                    return "unknown language";
                } else if constexpr (std::is_same_v<T, AnimationPreset Config::*>) {
                    return byName(kAnimations, updated.*target, "unknown animation");
                } else if constexpr (std::is_same_v<T, AggregationMode Config::*>) {
                    return byName(kAggregations, updated.*target, "unknown aggregation");
                } else {
                    if (!value.is_string()) return "not a colour";
                    if (!ParseHex(value.get<std::string>(), updated.*target)) return "not a colour";
                    iniValue = Hex(updated.*target, true);
                }
                return {};
            },
            setting->value);
        if (!error.empty()) return error;
        // DDA-44: Validate's own reason, so the log says which rule refused it and the page can tell the order apart
        if (std::string why; !updated.Validate(&why)) {
            while (!why.empty() && (why.back() == ' ' || why.back() == ';')) why.pop_back();
            return why.empty() ? std::string("not a valid value") : why;
        }

        config = updated;
        change = { setting->section, setting->key, std::move(iniValue) };
        return {};
    }

    std::string_view RefusalKind(std::string_view error) noexcept
    {
        return error.find("Damage thresholds") != std::string_view::npos ? "order" : "value";
    }

    namespace
    {
        // DDA-47: each preset's look settings as the page would send them. The Okabe-Ito colours (Okabe and Ito, Color
        // Universal Design, 2008) stay apart for the common kinds of colour blindness.
        struct Preset
        {
            const char* name;
            std::vector<std::pair<const char*, json>> values;
        };

        const std::vector<Preset>& Presets()
        {
            static const std::vector<Preset> presets{
                { "Default", {} },
                { "Minimal",
                  { { "fFontSize", 18.0 }, { "sAnimation", "Minimal" }, { "bShowSneakLabels", false }, { "bShowLocationLabels", false },
                    { "fHitMarkerSize", 0.8 } } },
                { "Arcade",
                  { { "fFontSize", 26.0 }, { "sAnimation", "Pop" }, { "fEmphasisScale", 1.4 }, { "bSeparateTargets", true },
                    { "bShowBlockedLabels", true } } },
                { "HighContrast",
                  { { "sFireColour", "#E69F00" }, { "sFrostColour", "#56B4E9" }, { "sShockColour", "#F0E442" }, { "sPoisonColour", "#009E73" },
                    { "sHealingColour", "#CC79A7" }, { "sMediumDamageColour", "#F0E442" }, { "sHighDamageColour", "#E69F00" },
                    { "sMassiveDamageColour", "#D55E00" }, { "sKillMarkerColour", "#D55E00" }, { "fEmphasisScale", 1.3 } } },
            };
            return presets;
        }

        // every setting any preset sets
        const std::vector<std::string>& LookKeys()
        {
            static const std::vector<std::string> keys = [] {
                std::vector<std::string> all;
                for (const auto& preset : Presets()) {
                    for (const auto& [key, value] : preset.values) {
                        if (std::ranges::find(all, key) == all.end()) all.emplace_back(key);
                    }
                }
                return all;
            }();
            return keys;
        }

        // a preset's value for each look key: its own, or the shipped one
        [[nodiscard]] std::vector<std::pair<std::string, json>> Wanted(const Preset& preset)
        {
            const auto defaults = Config::Defaults();
            std::vector<std::pair<std::string, json>> wanted;
            for (const auto& key : LookKeys()) {
                const auto own = std::ranges::find_if(preset.values, [&](const auto& pair) { return key == pair.first; });
                wanted.emplace_back(key, own != preset.values.end() ? own->second : json::parse(OptionValue(defaults, key)));
            }
            return wanted;
        }

        // the same value as the page shows it: numbers by their rounding, colours whatever their case or alpha
        [[nodiscard]] bool Same(const json& a, const json& b)
        {
            if (a.is_number() && b.is_number()) return std::abs(a.get<double>() - b.get<double>()) < 0.001;
            if (a.is_string() && b.is_string()) {
                auto x = a.get<std::string>(), y = b.get<std::string>();
                for (auto* s : { &x, &y }) {
                    std::ranges::transform(*s, s->begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
                    if (s->size() == 9 && s->front() == '#') s->erase(1, 2);
                }
                return x == y;
            }
            return a == b;
        }
    }

    const std::vector<std::string>& PresetNames()
    {
        static const std::vector<std::string> names = [] {
            std::vector<std::string> all;
            for (const auto& preset : Presets()) all.emplace_back(preset.name);
            return all;
        }();
        return names;
    }

    std::vector<HubSettingChange> ApplyPreset(std::string_view name, Config& config)
    {
        std::vector<HubSettingChange> changes;
        const auto preset = std::ranges::find_if(Presets(), [&](const Preset& p) { return name == p.name; });
        if (preset == Presets().end()) return changes;
        for (const auto& [key, value] : Wanted(*preset)) {
            if (Same(json::parse(OptionValue(config, key)), value)) continue;
            HubSettingChange change;
            if (ApplyHubSetting(json{ { "key", key }, { "value", value } }.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace), config, change).empty()) changes.push_back(std::move(change));
        }
        return changes;
    }

    std::string MatchingPreset(const Config& config)
    {
        for (const auto& preset : Presets()) {
            const auto wanted = Wanted(preset);
            if (std::ranges::all_of(wanted, [&](const auto& pair) { return Same(json::parse(OptionValue(config, pair.first)), pair.second); })) {
                return preset.name;
            }
        }
        return "Custom";
    }

    std::vector<HubSettingChange> ResetToDefaults(Config& config)
    {
        std::vector<HubSettingChange> changes;
        const auto defaults = Config::Defaults();
        // one at a time through ApplyHubSetting, so each is checked as a page change is. Putting the damage thresholds
        // back can be refused for their order until the others are back too, so it goes round again, three times at most.
        for (int pass = 0; pass < 3; ++pass) {
            bool refused = false;
            for (const auto& setting : kSettings) {
                // the language stays: a reset shouldn't leave the page in a language the player didn't choose
                if (std::holds_alternative<Language Config::*>(setting.value)) continue;
                const auto wanted = Value(setting, defaults);
                if (Value(setting, config) == wanted) continue;
                HubSettingChange change;
                const auto payload = json{ { "key", setting.key }, { "value", wanted } }.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
                if (ApplyHubSetting(payload, config, change).empty()) {
                    std::erase_if(changes, [&](const HubSettingChange& earlier) { return earlier.key == change.key; });
                    changes.push_back(std::move(change));
                } else {
                    refused = true;
                }
            }
            if (!refused) break;
        }
        return changes;
    }
}
