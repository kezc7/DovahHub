#include "core/Healing.h"

#include <algorithm>
#include <cmath>

namespace dovah::core
{
    float HealthGain(float healthBefore, float maxBefore, float healthNow, float maxNow) noexcept
    {
        if (!std::isfinite(healthBefore) || !std::isfinite(healthNow) || !std::isfinite(maxBefore) || !std::isfinite(maxNow)) return 0.0F;
        const float rise = healthNow - healthBefore;
        const float maxRise = (std::max)(maxNow - maxBefore, 0.0F);
        const float gain = rise - maxRise;
        return gain > 0.01F ? gain : 0.0F;
    }

    float HealingTracker::Sample(std::uint32_t handle, float health, float maxHealth, bool alive, TimePoint now, Duration window,
                                 float minimum) noexcept
    {
        if (handle == 0) return 0.0F;
        auto it = std::find_if(_entries.begin(), _entries.end(), [handle](const Entry& entry) { return entry.handle == handle; });
        if (it == _entries.end()) {
            // a free entry, or the one seen longest ago
            it = std::min_element(_entries.begin(), _entries.end(), [](const Entry& a, const Entry& b) {
                if ((a.handle == 0) != (b.handle == 0)) return a.handle == 0;
                return a.seen < b.seen;
            });
            *it = { handle, health, maxHealth, 0.0F, now, now };
            return 0.0F;
        }
        const float gain = alive ? HealthGain(it->health, it->maxHealth, health, maxHealth) : 0.0F;
        it->health = health;
        it->maxHealth = maxHealth;
        it->seen = now;
        if (!alive) {
            it->pending = 0.0F;
            return 0.0F;
        }
        if (gain > 0.0F) {
            if (it->pending <= 0.0F) it->since = now;
            it->pending += gain;
        }
        if (it->pending > 0.0F && now - it->since >= window) {
            const float total = it->pending;
            it->pending = 0.0F;
            return total >= minimum ? total : 0.0F;
        }
        return 0.0F;
    }
}
