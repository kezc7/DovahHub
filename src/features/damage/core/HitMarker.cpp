#include "HitMarker.h"

#include <algorithm>

namespace dovah::core
{
    void HitMarker::Trigger(bool kill, TimePoint now, float durationSeconds) noexcept
    {
        const bool killStillShowing = _active && _kill && Evaluate(now, durationSeconds).visible;
        _kill = kill || killStillShowing;
        _started = now;
        _active = true;
        _shown = true;
    }

    bool HitMarker::Pulse(TimePoint now, float durationSeconds) noexcept
    {
        if (_shown && now >= _started && now - _started < kPulseInterval) return false;
        Trigger(false, now, durationSeconds);
        return true;
    }

    HitMarkerFrame HitMarker::Evaluate(TimePoint now, float durationSeconds, float startScale) const noexcept
    {
        if (!_active || !(durationSeconds > 0.0F)) return {};
        const float elapsed = std::chrono::duration<float>(now - _started).count();
        if (elapsed < 0.0F || elapsed >= durationSeconds) return {};
        const float progress = elapsed / durationSeconds;
        HitMarkerFrame frame;
        frame.visible = true;
        frame.kill = _kill;
        // shrink in over the first 40%, hold, then fade out
        frame.alpha = progress < 0.5F ? 1.0F : std::clamp(1.0F - (progress - 0.5F) / 0.5F, 0.0F, 1.0F);
        const float remaining = 1.0F - (std::min)(progress / 0.4F, 1.0F);
        frame.scale = 1.0F + (std::max)(startScale - 1.0F, 0.0F) * remaining * remaining;
        return frame;
    }
}
