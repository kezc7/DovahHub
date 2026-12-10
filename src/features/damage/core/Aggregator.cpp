#include "Aggregator.h"

#include <algorithm>

namespace dovah::core
{
    Aggregator::Aggregator(std::size_t queueLimit) noexcept : _queueLimit(std::clamp(queueLimit, std::size_t{ 1 }, kStorage)) {}

    bool Aggregator::Enqueue(const PresentationEvent& event) noexcept
    {
        if (_queue.size() >= _queueLimit || !_queue.push(event)) {
            ++_dropped;
            return false;
        }
        return true;
    }

    // now: kept for callers; since DDA-30 a hit's age is measured between the two hits, not against now
    std::size_t Aggregator::Flush([[maybe_unused]] TimePoint now, AggregationMode mode, std::chrono::milliseconds window,
                                  std::size_t maxEvents, AggregationResult* output, std::size_t outputCapacity) noexcept
    {
        if (!output || outputCapacity == 0) return 0;
        const auto limit = (std::min)({ maxEvents, outputCapacity, std::size_t{ 256 } });
        std::array<AggregationResult, 256> pending{};
        std::size_t pendingCount = 0;
        PresentationEvent event;
        while (pendingCount < limit && _queue.pop(event)) {
            bool merged = false;
            if (mode != AggregationMode::Off) {
                for (std::size_t i = 0; i < pendingCount; ++i) {
                    auto& candidate = pending[i].event;
                    // the gap between the two hits, whichever came first (two threads can queue them out of order)
                    const bool newer = event.timestamp >= candidate.timestamp;
                    const auto age = newer ? event.timestamp - candidate.timestamp : candidate.timestamp - event.timestamp;
                    const bool sameKey = candidate.targetHandle == event.targetHandle &&
                                         (mode == AggregationMode::Target || candidate.type == event.type) &&
                                         candidate.playerRelated == event.playerRelated &&
                                         !IsHealing(candidate) && !IsHealing(event) &&
                                         !candidate.critical && !event.critical;
                    if (sameKey && age <= window) {
                        candidate.amount += event.amount;
                        MergeLabels(candidate, event);
                        // the newer hit's time and place
                        if (newer) {
                            candidate.timestamp = event.timestamp;
                            candidate.hasHitPosition = event.hasHitPosition;
                            candidate.hitX = event.hitX;
                            candidate.hitY = event.hitY;
                            candidate.hitZ = event.hitZ;
                        }
                        pending[i].merged = true;
                        merged = true;
                        break;
                    }
                }
            }
            if (!merged && pendingCount < limit) {
                pending[pendingCount++] = AggregationResult{ event, false };
            }
        }
        std::copy_n(pending.begin(), pendingCount, output);
        return pendingCount;
    }

    void Aggregator::Clear() noexcept
    {
        _queue.clear();
    }
}
