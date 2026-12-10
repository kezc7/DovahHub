#pragma once

#include "Model.h"

namespace dovah::core
{
    struct AnimationState
    {
        float x{};
        float y{};
        float alpha{ 1.0F };
        float scale{ 1.0F };
        bool alive{ true };
    };

    // fadeDuration: seconds at the end spent fading, < 0 fades the whole time. side: Arc bends right at 1, left at -1
    // (DDA-42). down: the number drifts down instead of up (DDA-41, damage the player takes with bMarkPlayerDamage).
    [[nodiscard]] AnimationState EvaluateAnimation(AnimationPreset preset, float elapsed, float duration,
                                                   float fadeDuration = -1.0F, float side = 1.0F, bool down = false) noexcept;

    // DDA-42: with bAlternateArc, every other number's Arc bends left
    [[nodiscard]] constexpr float ArcSide(bool alternate, std::uint32_t serial) noexcept
    {
        return alternate && (serial & 1U) == 0 ? -1.0F : 1.0F;
    }
}
