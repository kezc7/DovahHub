#pragma once

#include "core/Elements.h"

namespace dovah::elements
{
    // kDataLoaded, on the game thread: every spell, enchantment, scroll, potion or poison and weapon in the
    // load order, classified from its effects (core::ElementOf). Weapons are physical, except staffs, which
    // take their enchantment's element.
    void Build();
    // any thread, read only once built
    [[nodiscard]] const core::ElementTable& Table() noexcept;
}
