#pragma once

#include "Model.h"
#include "Localization.h"

#include <cstddef>
#include <filesystem>
#include <string>

namespace dovah::core
{
    struct Config
    {
        bool enabled{ true };
        bool showPlayerDamage{ true };
        bool showFollowerDamage{ true };
        bool showNpcVsNpcDamage{ false };
        bool showDamageTakenByPlayer{ true };
        bool showHealing{ true };
        bool showElementalDamage{ true };
        bool showCriticalLabels{ true };
        bool showSneakLabels{ true };
        // DDA-40: BLOCKED under a hit the target blocked (off until the player has seen it)
        bool showBlockedLabels{ false };
        // also decides whether the AddImpact hook is installed
        bool showLocationLabels{ true };
        bool showHitMarker{ true };
        float hitMarkerDurationSeconds{ 0.25F };
        float hitMarkerSize{ 1.0F };
        // how much bigger it starts before shrinking onto the crosshair
        float hitMarkerStartScale{ 1.8F };
        bool followActors{ true };
        bool debugLogging{ false };
        // logs every arrow impact, for debugging
        bool arrowImpactProbe{ false };
        // runs the in-game self-test once after the next save loads, then turns itself off
        bool selfTest{ false };
        bool magnitudeColours{ true };
        Language language{ Language::English };
        float fontSize{ 22.0F };
        float opacity{ 1.0F };
        float displayDurationSeconds{ 1.2F };
        float fadeDurationSeconds{ 0.5F };
        float renderDistance{ 5000.0F };
        float offsetX{ 0.0F };
        float offsetY{ 0.0F };
        float offsetZ{ 100.0F };
        float aggregationWindowMs{ 150.0F };
        // DoT ticks below minimumDamage get summed per target
        float minimumDamage{ 1.0F };
        // healing is summed over smallDamageWindowMs and shown from this much, so regeneration stays quiet
        float minimumHealing{ 5.0F };
        // numbers over far-off targets are drawn smaller
        bool scaleWithDistance{ true };
        // DDA-41: standout hits (crit, sneak, head, massive) are drawn this many times bigger; 1 = off
        float emphasisScale{ 1.0F };
        // DDA-41: damage the player takes gets a minus sign and drifts down
        bool markPlayerDamage{ false };
        // DDA-42: numbers over different targets are moved apart when they overlap on screen
        bool separateTargets{ false };
        // DDA-42: every other number's Arc bends left
        bool alternateArc{ false };
        // DDA-45: the live fight readout in the top right corner
        bool showFightReadout{ false };
        float smallDamageWindowMs{ 500.0F };
        float mediumDamageThreshold{ 20.0F };
        float highDamageThreshold{ 50.0F };
        float massiveDamageThreshold{ 100.0F };
        std::size_t maxActiveNumbers{ 64 };
        std::size_t maxQueuedEvents{ 256 };
        std::size_t maxEventsPerFrame{ 16 };
        std::size_t maxNumbersPerActor{ 4 };
        AggregationMode aggregation{ AggregationMode::Off };
        AnimationPreset animation{ AnimationPreset::Float };
        Colour physical{ 255, 255, 255, 255 };
        Colour fire{ 255, 150, 40, 255 };
        Colour frost{ 80, 220, 255, 255 };
        Colour shock{ 255, 230, 60, 255 };
        Colour poison{ 80, 220, 80, 255 };
        Colour healing{ 80, 255, 100, 255 };
        Colour unknown{ 255, 255, 255, 255 };
        Colour mediumDamage{ 255, 230, 60, 255 };
        Colour highDamage{ 255, 150, 40, 255 };
        Colour massiveDamage{ 255, 45, 45, 255 };
        Colour hitMarker{ 255, 255, 255, 255 };
        Colour killMarker{ 255, 45, 45, 255 };

        [[nodiscard]] static Config Defaults() noexcept;
        [[nodiscard]] static Config Load(const std::filesystem::path& path, std::string* diagnostics = nullptr);
        [[nodiscard]] bool Validate(std::string* diagnostics = nullptr) const;
        // bad values fall back to the default for that key
        [[nodiscard]] Config Sanitised() const noexcept;
    };
}
