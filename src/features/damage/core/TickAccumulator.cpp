#include "TickAccumulator.h"

#include <algorithm>

namespace dovah::core
{
    bool TickAccumulator::Add(const PresentationEvent& event) noexcept
    {
        Bucket* free = nullptr;
        for (auto& bucket : _buckets) {
            if (!bucket.active) {
                if (!free) free = &bucket;
                continue;
            }
            if (bucket.event.targetHandle == event.targetHandle && bucket.event.type == event.type &&
                bucket.event.playerRelated == event.playerRelated) {
                bucket.event.amount += event.amount;
                MergeLabels(bucket.event, event);
                bucket.event.timestamp = event.timestamp;
                return true;
            }
        }
        if (!free) return false;
        free->event = event;
        free->started = event.timestamp;
        free->active = true;
        return true;
    }

    std::size_t TickAccumulator::Collect(TimePoint now, std::chrono::milliseconds window, float minimumShown,
                                         std::chrono::milliseconds staleAfter, PresentationEvent* output,
                                         std::size_t capacity) noexcept
    {
        std::size_t count = 0;
        for (auto& bucket : _buckets) {
            if (!bucket.active || now - bucket.started < window) continue;
            if (bucket.event.amount >= minimumShown) {
                if (!output || count >= capacity) break;
                output[count++] = bucket.event;
                bucket.active = false;
            } else if (now - bucket.started >= (std::max)(staleAfter, window)) {
                bucket.active = false;
            }
        }
        return count;
    }

    void TickAccumulator::Clear() noexcept
    {
        for (auto& bucket : _buckets) bucket.active = false;
    }

    std::size_t TickAccumulator::ActiveBuckets() const noexcept
    {
        return static_cast<std::size_t>(std::ranges::count_if(_buckets, [](const Bucket& b) { return b.active; }));
    }
}
