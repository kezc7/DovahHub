#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace dovah::core
{
    struct ScreenPoint
    {
        float x{};
        float y{};
        bool clamped{ false };
    };

    // Point-blank melee in first person projects way off screen, so pull the
    // point back inside the frame.
    [[nodiscard]] constexpr ScreenPoint KeepInsideFrame(float x, float y, float left, float top, float right, float bottom,
                                                        float inset) noexcept
    {
        const float insetX = (right - left) * inset;
        const float insetY = (bottom - top) * inset;
        const float minX = left + insetX;
        const float maxX = right - insetX;
        const float minY = top + insetY;
        const float maxY = bottom - insetY;
        const float cx = std::clamp(x, minX, maxX);
        const float cy = std::clamp(y, minY, maxY);
        return { cx, cy, cx != x || cy != y };
    }

    // iMaxNumbersPerActor: when a new number for target arrives and it already has cap on screen, the index of its
    // oldest, which makes way; -1 when there's room. live, targetOf and born read a slot.
    template <class Numbers, class Live, class TargetOf, class Born>
    [[nodiscard]] std::ptrdiff_t MakeWayFor(const Numbers& numbers, std::uint32_t target, std::size_t cap, Live live,
                                            TargetOf targetOf, Born born)
    {
        std::size_t count = 0;
        std::ptrdiff_t oldest = -1;
        for (std::size_t i = 0; i < numbers.size(); ++i) {
            if (!live(numbers[i]) || targetOf(numbers[i]) != target) continue;
            ++count;
            if (oldest < 0 || born(numbers[i]) < born(numbers[static_cast<std::size_t>(oldest)])) oldest = static_cast<std::ptrdiff_t>(i);
        }
        return count >= cap ? oldest : -1;
    }
}
