#pragma once

#include "BoundedQueue.h"
#include "Model.h"

#include <array>
#include <cstddef>

namespace dovah::core
{
    struct AggregationResult
    {
        PresentationEvent event{};
        bool merged{ false };
    };

    class Aggregator
    {
    public:
        explicit Aggregator(std::size_t queueLimit = 256) noexcept;

        [[nodiscard]] bool Enqueue(const PresentationEvent& event) noexcept;
        std::size_t Flush(TimePoint now, AggregationMode mode, std::chrono::milliseconds window,
                          std::size_t maxEvents, AggregationResult* output, std::size_t outputCapacity) noexcept;
        void Clear() noexcept;
        [[nodiscard]] std::size_t QueueDepth() const noexcept { return _queue.size(); }
        [[nodiscard]] std::size_t Dropped() const noexcept { return _dropped; }

    private:
        static constexpr std::size_t kStorage = 4096;
        BoundedQueue<PresentationEvent, kStorage> _queue;
        std::size_t _queueLimit;
        std::size_t _dropped{};
    };
}
