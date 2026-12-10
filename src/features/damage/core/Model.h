#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <string_view>

namespace dovah::core
{
    using Clock = std::chrono::steady_clock;
    using TimePoint = Clock::time_point;
    using Duration = Clock::duration;

    enum class DamageType : std::uint8_t
    {
        Unknown,
        Physical,
        Fire,
        Frost,
        Shock,
        Poison,
        Healing
    };

    enum class BodyPart : std::uint8_t
    {
        Unknown,
        Head,
        Torso,
        Arm,
        Leg
    };

    [[nodiscard]] constexpr std::string_view BodyPartLabel(BodyPart part) noexcept
    {
        switch (part) {
        case BodyPart::Head: return "HEAD";
        case BodyPart::Torso: return "TORSO";
        case BodyPart::Arm: return "ARM";
        case BodyPart::Leg: return "LEG";
        default: return {};
        }
    }

    enum class AggregationMode : std::uint8_t
    {
        Off,
        Target,
        TargetAndType
    };

    enum class AnimationPreset : std::uint8_t
    {
        Float,
        Arc,
        Pop,
        Fade,
        Minimal
    };

    struct Colour
    {
        std::uint8_t r{ 255 };
        std::uint8_t g{ 255 };
        std::uint8_t b{ 255 };
        std::uint8_t a{ 255 };

        [[nodiscard]] constexpr std::uint32_t ToARGB() const noexcept
        {
            return (static_cast<std::uint32_t>(a) << 24) |
                   (static_cast<std::uint32_t>(r) << 16) |
                   (static_cast<std::uint32_t>(g) << 8) |
                   static_cast<std::uint32_t>(b);
        }
    };

    struct PresentationEvent
    {
        std::uint32_t targetHandle{};
        std::uint32_t sourceHandle{};
        float amount{};
        DamageType type{ DamageType::Unknown };
        Colour colour{};
        bool critical{ false };
        bool sneak{ false };
        bool blocked{ false };
        bool playerRelated{ false };
        BodyPart part{ BodyPart::Unknown };
        bool hasHitPosition{ false };
        float hitX{};
        float hitY{};
        float hitZ{};
        TimePoint timestamp{ Clock::now() };
    };

    [[nodiscard]] constexpr bool IsHealing(const PresentationEvent& event) noexcept
    {
        return event.type == DamageType::Healing || event.amount < 0.0F;
    }

    // DDA-30: what a hit joining another keeps, in every merge (the aggregator, the tick buckets and the overlay):
    // CRIT, SNEAK and BLOCKED (DDA-40) if either had them, and the newest body part anyone knew
    constexpr void MergeLabels(PresentationEvent& into, const PresentationEvent& from) noexcept
    {
        into.critical = into.critical || from.critical;
        into.sneak = into.sneak || from.sneak;
        into.blocked = into.blocked || from.blocked;
        if (from.part != BodyPart::Unknown) into.part = from.part;
    }

    [[nodiscard]] constexpr std::string_view DamageTypeName(DamageType type) noexcept
    {
        switch (type) {
        case DamageType::Physical: return "Physical";
        case DamageType::Fire: return "Fire";
        case DamageType::Frost: return "Frost";
        case DamageType::Shock: return "Shock";
        case DamageType::Poison: return "Poison";
        case DamageType::Healing: return "Healing";
        default: return "Unknown";
        }
    }
}
