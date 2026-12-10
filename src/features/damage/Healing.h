#pragma once

#include "core/Config.h"

namespace dovah::healing
{
    // Game thread, once a prepared frame: samples the health of the player, the player's followers and whoever
    // the player hit in the last 30 seconds, and queues a healing number for a rise that isn't a raise in
    // maximum health (core::HealingTracker). The heal's source isn't known and isn't shown.
    void Update(const core::Config& config, core::TimePoint now) noexcept;
    // a load or a clear
    void Clear() noexcept;
}
