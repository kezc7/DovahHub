#pragma once

#include "Model.h"
#include "Localization.h"

#include <string>

namespace dovah::core
{
    [[nodiscard]] std::string FormatAmount(float amount);
    // second line under the number, e.g. "HEAD  SNEAK"; BLOCKED (DDA-40) comes last, when the target blocked the hit
    [[nodiscard]] std::string FormatLabels(bool critical, bool sneak, BodyPart part, bool showCritical, bool showSneak,
                                           bool showLocation, Language language = Language::English, bool blocked = false,
                                           bool showBlocked = false);
    // DDA-41: the number for damage the player took, with bMarkPlayerDamage: a minus sign before it
    [[nodiscard]] std::string MarkTaken(std::string_view amount);
    [[nodiscard]] Colour ColourFor(DamageType type, const Colour& physical, const Colour& fire, const Colour& frost,
                                    const Colour& shock, const Colour& poison, const Colour& healing, const Colour& unknown) noexcept;
    [[nodiscard]] Colour ColourForMagnitude(float amount, const Colour& base, const Colour& medium, const Colour& high,
                                             const Colour& massive, float mediumThreshold, float highThreshold,
                                             float massiveThreshold) noexcept;
}
