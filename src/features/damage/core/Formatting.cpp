#include "Formatting.h"

#include <cmath>
#include <format>

namespace dovah::core
{
    std::string FormatAmount(float amount)
    {
        const auto value = std::format("{:.0f}", std::abs(amount));
        return amount < 0.0F ? "+" + value : value;
    }

    std::string FormatLabels(bool critical, bool sneak, BodyPart part, bool showCritical, bool showSneak, bool showLocation,
                             Language language, bool blocked, bool showBlocked)
    {
        std::string result;
        const auto append = [&result](std::string_view label) {
            if (!result.empty()) result += "  ";
            result += label;
        };
        if (showLocation) {
            switch (part) {
            case BodyPart::Head: append(Text(language, "label.head")); break;
            case BodyPart::Torso: append(Text(language, "label.torso")); break;
            case BodyPart::Arm: append(Text(language, "label.arm")); break;
            case BodyPart::Leg: append(Text(language, "label.leg")); break;
            default: break;
            }
        }
        if (critical && showCritical) append(Text(language, "label.critical"));
        if (sneak && showSneak) append(Text(language, "label.sneak"));
        if (blocked && showBlocked) append(Text(language, "label.blocked"));
        return result;
    }

    std::string MarkTaken(std::string_view amount)
    {
        return "-" + std::string(amount);
    }

    Colour ColourFor(DamageType type, const Colour& physical, const Colour& fire, const Colour& frost,
                     const Colour& shock, const Colour& poison, const Colour& healing, const Colour& unknown) noexcept
    {
        switch (type) {
        case DamageType::Physical: return physical;
        case DamageType::Fire: return fire;
        case DamageType::Frost: return frost;
        case DamageType::Shock: return shock;
        case DamageType::Poison: return poison;
        case DamageType::Healing: return healing;
        default: return unknown;
        }
    }

    Colour ColourForMagnitude(float amount, const Colour& base, const Colour& medium, const Colour& high,
                              const Colour& massive, float mediumThreshold, float highThreshold,
                              float massiveThreshold) noexcept
    {
        const auto magnitude = std::abs(amount);
        if (magnitude >= massiveThreshold) return massive;
        if (magnitude >= highThreshold) return high;
        if (magnitude >= mediumThreshold) return medium;
        return base;
    }
}
