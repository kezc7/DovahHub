#pragma once

#include "Model.h"

#include <array>
#include <cstdint>

// Healing numbers (DDA-16) without a hook: the game thread samples the health of the actors worth watching
// each frame, and a rise that isn't a rise in maximum health is healing. Small rises (regeneration) are
// summed over a window and only shown from a minimum, so a heal shows as one number.
namespace dovah::core
{
    // health gained between two samples that isn't explained by the maximum going up (a Fortify Health)
    [[nodiscard]] float HealthGain(float healthBefore, float maxBefore, float healthNow, float maxNow) noexcept;

    class HealingTracker
    {
    public:
        static constexpr std::size_t kActors = 48;

        // One actor's sample this frame. Returns the healing to show now (the window's sum, once the window has
        // run and the sum reaches minimum), or 0. The first sample of an actor only sets where it starts.
        float Sample(std::uint32_t handle, float health, float maxHealth, bool alive, TimePoint now, Duration window, float minimum) noexcept;
        // a load or a clear: every actor starts again
        void Clear() noexcept { _entries = {}; }

    private:
        struct Entry
        {
            std::uint32_t handle{};
            float health{};
            float maxHealth{};
            float pending{};
            TimePoint since{};
            TimePoint seen{};
        };
        std::array<Entry, kActors> _entries{};
    };
}
