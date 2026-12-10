#include "Config.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <limits>
#include <sstream>
#include <type_traits>

namespace dovah::core
{
    namespace
    {
        [[nodiscard]] std::string Trim(std::string value)
        {
            const auto first = value.find_first_not_of(" \t\r\n");
            if (first == std::string::npos) return {};
            const auto last = value.find_last_not_of(" \t\r\n");
            return value.substr(first, last - first + 1);
        }

        [[nodiscard]] bool ParseBool(std::string value, bool fallback)
        {
            value = Trim(std::move(value));
            std::ranges::transform(value, value.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (value == "1" || value == "true" || value == "yes" || value == "on") return true;
            if (value == "0" || value == "false" || value == "no" || value == "off") return false;
            return fallback;
        }

        template <class T>
        [[nodiscard]] T ParseNumber(std::string value, T fallback)
        {
            value = Trim(std::move(value));
            std::istringstream stream(value);
            T result{};
            if (!(stream >> result && stream.eof())) return fallback;
            // DDA-34: "nan" and "inf" read as numbers; neither is a setting
            if constexpr (std::is_floating_point_v<T>) {
                if (!std::isfinite(result)) return fallback;
            }
            return result;
        }

        // DDA-34: keys match whatever their case, as the INI writer (SetIniValue) matches them
        [[nodiscard]] bool Is(std::string_view key, std::string_view name) noexcept
        {
            return key.size() == name.size() && std::equal(key.begin(), key.end(), name.begin(), [](unsigned char a, unsigned char b) {
                       return std::tolower(a) == std::tolower(b);
                   });
        }

        [[nodiscard]] AggregationMode ParseAggregation(std::string value, AggregationMode fallback)
        {
            value = Trim(std::move(value));
            if (value == "Off" || value == "0") return AggregationMode::Off;
            if (value == "Target" || value == "1") return AggregationMode::Target;
            if (value == "TargetAndType" || value == "2") return AggregationMode::TargetAndType;
            return fallback;
        }

        [[nodiscard]] AnimationPreset ParseAnimation(std::string value, AnimationPreset fallback)
        {
            value = Trim(std::move(value));
            if (value == "Float") return AnimationPreset::Float;
            if (value == "Arc") return AnimationPreset::Arc;
            if (value == "Pop") return AnimationPreset::Pop;
            if (value == "Fade") return AnimationPreset::Fade;
            if (value == "Minimal") return AnimationPreset::Minimal;
            return fallback;
        }

        [[nodiscard]] Colour ParseColour(std::string value, Colour fallback)
        {
            value = Trim(std::move(value));
            if (!value.empty() && value.front() == '#') value.erase(value.begin());
            if (value.size() != 6 && value.size() != 8) return fallback;
            // DDA-34: stoul stops at the first bad digit, so "1G2G3G" would read as a colour
            if (!std::ranges::all_of(value, [](unsigned char c) { return std::isxdigit(c) != 0; })) return fallback;
            try {
                const auto parse = [&](std::size_t offset) { return static_cast<std::uint8_t>(std::stoul(value.substr(offset, 2), nullptr, 16)); };
                return value.size() == 6 ? Colour{ parse(0), parse(2), parse(4), 255 } : Colour{ parse(2), parse(4), parse(6), parse(0) };
            } catch (...) {
                return fallback;
            }
        }

        void Set(std::string_view key, std::string value, Config& cfg)
        {
            const auto boolSet = [&](bool& target) { target = ParseBool(std::move(value), target); };
            if (Is(key, "bEnabled")) return boolSet(cfg.enabled);
            if (Is(key, "bShowPlayerDamage")) return boolSet(cfg.showPlayerDamage);
            if (Is(key, "bShowFollowerDamage")) return boolSet(cfg.showFollowerDamage);
            if (Is(key, "bShowNPCvsNPCDamage")) return boolSet(cfg.showNpcVsNpcDamage);
            if (Is(key, "bShowDamageTakenByPlayer")) return boolSet(cfg.showDamageTakenByPlayer);
            if (Is(key, "bShowHealing")) return boolSet(cfg.showHealing);
            if (Is(key, "bShowElementalDamage")) return boolSet(cfg.showElementalDamage);
            if (Is(key, "bShowCriticalLabels")) return boolSet(cfg.showCriticalLabels);
            if (Is(key, "bShowSneakLabels")) return boolSet(cfg.showSneakLabels);
            if (Is(key, "bShowBlockedLabels")) return boolSet(cfg.showBlockedLabels);
            if (Is(key, "bMarkPlayerDamage")) return boolSet(cfg.markPlayerDamage);
            if (Is(key, "bSeparateTargets")) return boolSet(cfg.separateTargets);
            if (Is(key, "bAlternateArc")) return boolSet(cfg.alternateArc);
            if (Is(key, "bShowFightReadout")) return boolSet(cfg.showFightReadout);
            if (Is(key, "fEmphasisScale")) return cfg.emphasisScale = ParseNumber(std::move(value), cfg.emphasisScale), void();
            if (Is(key, "bShowLocationLabels")) return boolSet(cfg.showLocationLabels);
            if (Is(key, "bShowHitMarker")) return boolSet(cfg.showHitMarker);
            if (Is(key, "fHitMarkerDuration")) return cfg.hitMarkerDurationSeconds = ParseNumber(std::move(value), cfg.hitMarkerDurationSeconds), void();
            if (Is(key, "fHitMarkerSize")) return cfg.hitMarkerSize = ParseNumber(std::move(value), cfg.hitMarkerSize), void();
            if (Is(key, "fHitMarkerStartScale")) return cfg.hitMarkerStartScale = ParseNumber(std::move(value), cfg.hitMarkerStartScale), void();
            if (Is(key, "sHitMarkerColour")) return cfg.hitMarker = ParseColour(std::move(value), cfg.hitMarker), void();
            if (Is(key, "sKillMarkerColour")) return cfg.killMarker = ParseColour(std::move(value), cfg.killMarker), void();
            if (Is(key, "bFollowActors")) return boolSet(cfg.followActors);
            if (Is(key, "bDebugLogging")) return boolSet(cfg.debugLogging);
            if (Is(key, "bArrowImpactProbe")) return boolSet(cfg.arrowImpactProbe);
            if (Is(key, "bSelfTest")) return boolSet(cfg.selfTest);
            if (Is(key, "bMagnitudeColours")) return boolSet(cfg.magnitudeColours);
            if (Is(key, "sLanguage")) return cfg.language = ParseLanguage(value), void();
            if (Is(key, "fFontSize")) return cfg.fontSize = ParseNumber(std::move(value), cfg.fontSize), void();
            if (Is(key, "fOpacity")) return cfg.opacity = ParseNumber(std::move(value), cfg.opacity), void();
            if (Is(key, "fFadeDuration")) return cfg.fadeDurationSeconds = ParseNumber(std::move(value), cfg.fadeDurationSeconds), void();
            if (Is(key, "fDisplayDuration")) return cfg.displayDurationSeconds = ParseNumber(std::move(value), cfg.displayDurationSeconds), void();
            if (Is(key, "fRenderDistance")) return cfg.renderDistance = ParseNumber(std::move(value), cfg.renderDistance), void();
            if (Is(key, "fOffsetX")) return cfg.offsetX = ParseNumber(std::move(value), cfg.offsetX), void();
            if (Is(key, "fOffsetY")) return cfg.offsetY = ParseNumber(std::move(value), cfg.offsetY), void();
            if (Is(key, "fOffsetZ")) return cfg.offsetZ = ParseNumber(std::move(value), cfg.offsetZ), void();
            if (Is(key, "fMinimumDamage")) return cfg.minimumDamage = ParseNumber(std::move(value), cfg.minimumDamage), void();
            if (Is(key, "fMinimumHealing")) return cfg.minimumHealing = ParseNumber(std::move(value), cfg.minimumHealing), void();
            if (Is(key, "bScaleWithDistance")) return boolSet(cfg.scaleWithDistance);
            if (Is(key, "fSmallDamageWindowMs")) return cfg.smallDamageWindowMs = ParseNumber(std::move(value), cfg.smallDamageWindowMs), void();
            if (Is(key, "fAggregationWindowMs")) return cfg.aggregationWindowMs = ParseNumber(std::move(value), cfg.aggregationWindowMs), void();
            if (Is(key, "fMediumDamageThreshold")) return cfg.mediumDamageThreshold = ParseNumber(std::move(value), cfg.mediumDamageThreshold), void();
            if (Is(key, "fHighDamageThreshold")) return cfg.highDamageThreshold = ParseNumber(std::move(value), cfg.highDamageThreshold), void();
            if (Is(key, "fMassiveDamageThreshold")) return cfg.massiveDamageThreshold = ParseNumber(std::move(value), cfg.massiveDamageThreshold), void();
            if (Is(key, "iMaxActiveNumbers")) return cfg.maxActiveNumbers = ParseNumber(std::move(value), cfg.maxActiveNumbers), void();
            if (Is(key, "iMaxQueuedEvents")) return cfg.maxQueuedEvents = ParseNumber(std::move(value), cfg.maxQueuedEvents), void();
            if (Is(key, "iMaxEventsPerFrame")) return cfg.maxEventsPerFrame = ParseNumber(std::move(value), cfg.maxEventsPerFrame), void();
            if (Is(key, "iMaxNumbersPerActor")) return cfg.maxNumbersPerActor = ParseNumber(std::move(value), cfg.maxNumbersPerActor), void();
            if (Is(key, "sAggregation")) return cfg.aggregation = ParseAggregation(std::move(value), cfg.aggregation), void();
            if (Is(key, "sAnimation")) return cfg.animation = ParseAnimation(std::move(value), cfg.animation), void();
            if (Is(key, "sPhysicalColour")) return cfg.physical = ParseColour(std::move(value), cfg.physical), void();
            if (Is(key, "sFireColour")) return cfg.fire = ParseColour(std::move(value), cfg.fire), void();
            if (Is(key, "sFrostColour")) return cfg.frost = ParseColour(std::move(value), cfg.frost), void();
            if (Is(key, "sShockColour")) return cfg.shock = ParseColour(std::move(value), cfg.shock), void();
            if (Is(key, "sPoisonColour")) return cfg.poison = ParseColour(std::move(value), cfg.poison), void();
            if (Is(key, "sHealingColour")) return cfg.healing = ParseColour(std::move(value), cfg.healing), void();
            if (Is(key, "sUnknownColour")) return cfg.unknown = ParseColour(std::move(value), cfg.unknown), void();
            if (Is(key, "sMediumDamageColour")) return cfg.mediumDamage = ParseColour(std::move(value), cfg.mediumDamage), void();
            if (Is(key, "sHighDamageColour")) return cfg.highDamage = ParseColour(std::move(value), cfg.highDamage), void();
            if (Is(key, "sMassiveDamageColour")) return cfg.massiveDamage = ParseColour(std::move(value), cfg.massiveDamage), void();
        }
    }

    Config Config::Defaults() noexcept { return {}; }

    Config Config::Load(const std::filesystem::path& path, std::string* diagnostics)
    {
        Config result = Defaults();
        std::ifstream file(path);
        if (!file) {
            if (diagnostics) *diagnostics = "configuration file missing; defaults used";
            return result;
        }
        std::string line;
        while (std::getline(file, line)) {
            line = Trim(std::move(line));
            if (line.empty() || line.front() == ';' || line.front() == '#') continue;
            if (line.front() == '[') continue;
            const auto equals = line.find('=');
            if (equals == std::string::npos) continue;
            Set(Trim(line.substr(0, equals)), Trim(line.substr(equals + 1)), result);
        }
        if (diagnostics) (void)result.Validate(diagnostics);
        return result;
    }

    bool Config::Validate(std::string* diagnostics) const
    {
        std::ostringstream errors;
        bool valid = true;
        // DDA-34: every check is written so NaN and infinity fail it (a comparison with NaN is always false)
        const auto positive = [&](float value, std::string_view name) {
            if (!(value > 0.0F) || !std::isfinite(value)) { errors << name << " must be positive; "; valid = false; }
        };
        const auto within = [](float value, float low, float high) { return value >= low && value <= high; };
        const auto notNegative = [](float value) { return value >= 0.0F && std::isfinite(value); };
        positive(fontSize, "FontSize");
        positive(displayDurationSeconds, "DisplayDuration");
        positive(renderDistance, "RenderDistance");
        if (!within(opacity, 0.0F, 1.0F)) { errors << "Opacity must be in [0,1]; "; valid = false; }
        if (!within(aggregationWindowMs, 0.0F, 10000.0F)) { errors << "AggregationWindowMs must be 0..10000; "; valid = false; }
        if (!(hitMarkerDurationSeconds > 0.0F) || !(hitMarkerDurationSeconds <= 5.0F)) { errors << "HitMarkerDuration must be in (0,5]; "; valid = false; }
        if (!(hitMarkerSize > 0.0F) || !(hitMarkerSize <= 5.0F)) { errors << "HitMarkerSize must be in (0,5]; "; valid = false; }
        if (!within(hitMarkerStartScale, 1.0F, 5.0F)) { errors << "HitMarkerStartScale must be in [1,5]; "; valid = false; }
        if (!within(emphasisScale, 1.0F, 2.0F)) { errors << "EmphasisScale must be in [1,2]; "; valid = false; }
        if (!notNegative(fadeDurationSeconds)) { errors << "FadeDuration must not be negative; "; valid = false; }
        if (!notNegative(minimumDamage)) { errors << "MinimumDamage must not be negative; "; valid = false; }
        if (!within(minimumHealing, 0.0F, 1000.0F)) { errors << "MinimumHealing must be 0..1000; "; valid = false; }
        if (!within(smallDamageWindowMs, 0.0F, 10000.0F)) { errors << "SmallDamageWindowMs must be 0..10000; "; valid = false; }
        if (!std::isfinite(offsetX) || !std::isfinite(offsetY) || !std::isfinite(offsetZ)) { errors << "Offsets must be numbers; "; valid = false; }
        if (!(mediumDamageThreshold > 0.0F) || !(highDamageThreshold > mediumDamageThreshold) || !(massiveDamageThreshold > highDamageThreshold) ||
            !std::isfinite(massiveDamageThreshold)) {
            errors << "Damage thresholds must be positive and increasing; ";
            valid = false;
        }
        if (maxActiveNumbers == 0 || maxActiveNumbers > 512) { errors << "MaxActiveNumbers must be 1..512; "; valid = false; }
        if (maxQueuedEvents == 0 || maxQueuedEvents > 4096) { errors << "MaxQueuedEvents must be 1..4096; "; valid = false; }
        if (maxEventsPerFrame == 0 || maxEventsPerFrame > 256) { errors << "MaxEventsPerFrame must be 1..256; "; valid = false; }
        if (maxNumbersPerActor == 0 || maxNumbersPerActor > 32) { errors << "MaxNumbersPerActor must be 1..32; "; valid = false; }
        if (diagnostics) *diagnostics = errors.str();
        return valid;
    }

    Config Config::Sanitised() const noexcept
    {
        Config result = *this;
        const Config defaults;
        // DDA-34: written so NaN fails every range and infinity every bound
        const auto positive = [](float& value, float fallback) { if (!(value > 0.0F) || !std::isfinite(value)) value = fallback; };
        const auto range = [](auto& value, auto low, auto high, auto fallback) { if (!(value >= low && value <= high)) value = fallback; };
        const auto finite = [](float& value, float fallback) { if (!std::isfinite(value)) value = fallback; };
        positive(result.fontSize, defaults.fontSize);
        positive(result.displayDurationSeconds, defaults.displayDurationSeconds);
        positive(result.renderDistance, defaults.renderDistance);
        range(result.opacity, 0.0F, 1.0F, defaults.opacity);
        range(result.aggregationWindowMs, 0.0F, 10000.0F, defaults.aggregationWindowMs);
        range(result.hitMarkerDurationSeconds, 0.0F, 5.0F, defaults.hitMarkerDurationSeconds);
        if (!(result.hitMarkerDurationSeconds > 0.0F)) result.hitMarkerDurationSeconds = defaults.hitMarkerDurationSeconds;
        range(result.hitMarkerSize, 0.0F, 5.0F, defaults.hitMarkerSize);
        if (!(result.hitMarkerSize > 0.0F)) result.hitMarkerSize = defaults.hitMarkerSize;
        range(result.hitMarkerStartScale, 1.0F, 5.0F, defaults.hitMarkerStartScale);
        range(result.emphasisScale, 1.0F, 2.0F, defaults.emphasisScale);
        range(result.fadeDurationSeconds, 0.0F, (std::numeric_limits<float>::max)(), defaults.fadeDurationSeconds);
        range(result.minimumDamage, 0.0F, (std::numeric_limits<float>::max)(), defaults.minimumDamage);
        range(result.minimumHealing, 0.0F, 1000.0F, defaults.minimumHealing);
        range(result.smallDamageWindowMs, 0.0F, 10000.0F, defaults.smallDamageWindowMs);
        finite(result.offsetX, defaults.offsetX);
        finite(result.offsetY, defaults.offsetY);
        finite(result.offsetZ, defaults.offsetZ);
        if (!(result.mediumDamageThreshold > 0.0F) || !(result.highDamageThreshold > result.mediumDamageThreshold) ||
            !(result.massiveDamageThreshold > result.highDamageThreshold) || !std::isfinite(result.massiveDamageThreshold)) {
            result.mediumDamageThreshold = defaults.mediumDamageThreshold;
            result.highDamageThreshold = defaults.highDamageThreshold;
            result.massiveDamageThreshold = defaults.massiveDamageThreshold;
        }
        range(result.maxActiveNumbers, std::size_t{ 1 }, std::size_t{ 512 }, defaults.maxActiveNumbers);
        range(result.maxQueuedEvents, std::size_t{ 1 }, std::size_t{ 4096 }, defaults.maxQueuedEvents);
        range(result.maxEventsPerFrame, std::size_t{ 1 }, std::size_t{ 256 }, defaults.maxEventsPerFrame);
        range(result.maxNumbersPerActor, std::size_t{ 1 }, std::size_t{ 32 }, defaults.maxNumbersPerActor);
        return result;
    }
}
