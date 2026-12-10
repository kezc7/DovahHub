#pragma once

#include "Model.h"

#include <chrono>

namespace dovah::core
{
    struct HitMarkerFrame
    {
        bool visible{ false };
        bool kill{ false };
        float alpha{ 0.0F };
        float scale{ 1.0F };
    };

    // Starts big and shrinks onto the crosshair, then fades. A kill marker
    // stays red until it fades, even if more hits land.
    class HitMarker
    {
    public:
        // continuous damage (Flames, a burn) shows it at most this often
        static constexpr std::chrono::milliseconds kPulseInterval{ 1000 };

        void Trigger(bool kill, TimePoint now, float durationSeconds) noexcept;
        // a slice of continuous damage: shows it unless any marker went off within kPulseInterval
        bool Pulse(TimePoint now, float durationSeconds) noexcept;
        [[nodiscard]] HitMarkerFrame Evaluate(TimePoint now, float durationSeconds, float startScale = 1.8F) const noexcept;
        void Clear() noexcept
        {
            _active = false;
            _shown = false;
        }

    private:
        TimePoint _started{};
        bool _shown{ false };
        bool _kill{ false };
        bool _active{ false };
    };
}
