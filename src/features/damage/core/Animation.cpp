#include "Animation.h"

#include <algorithm>
#include <cmath>

namespace dovah::core
{
    AnimationState EvaluateAnimation(AnimationPreset preset, float elapsed, float duration, float fadeDuration, float side, bool down) noexcept
    {
        const float t = duration > 0.0F ? std::clamp(elapsed / duration, 0.0F, 1.0F) : 1.0F;
        AnimationState result;
        result.alive = t < 1.0F;
        const float fade = fadeDuration < 0.0F ? duration : (std::min)(fadeDuration, duration);
        const float remaining = (std::max)(duration - elapsed, 0.0F);
        result.alpha = !result.alive ? 0.0F : fade > 0.0F ? std::clamp(remaining / fade, 0.0F, 1.0F) : 1.0F;
        switch (preset) {
        case AnimationPreset::Arc:
            result.x = std::sin(t * 3.14159265F) * 30.0F * (side < 0.0F ? -1.0F : 1.0F);
            result.y = -110.0F * t;
            break;
        case AnimationPreset::Pop:
            result.x = 0.0F;
            result.y = -75.0F * t;
            result.scale = t < 0.15F ? 1.0F + (t / 0.15F) * 0.25F : 1.25F - ((t - 0.15F) / 0.85F) * 0.25F;
            break;
        case AnimationPreset::Fade:
            result.x = 0.0F;
            result.y = 0.0F;
            break;
        case AnimationPreset::Minimal:
            result.x = 0.0F;
            result.y = -18.0F * t;
            result.alpha = 1.0F;
            break;
        case AnimationPreset::Float:
        default:
            result.x = 0.0F;
            result.y = -90.0F * t;
            break;
        }
        // DDA-41: the same path, mirrored downwards
        if (down) result.y = -result.y;
        return result;
    }
}
