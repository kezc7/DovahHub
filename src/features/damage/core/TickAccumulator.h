#pragma once

#include "Model.h"

#include <array>
#include <chrono>
#include <cstddef>

namespace dovah::core
{
    // Sums tiny DoT ticks per target so they don't show up as a stream of 0s.
    class TickAccumulator
    {
    public:
        static constexpr std::size_t kCapacity = 64;

        // false when full
        [[nodiscard]] bool Add(const PresentationEvent& event) noexcept;

        // Buckets that never reach minimumShown are dropped after staleAfter.
        std::size_t Collect(TimePoint now, std::chrono::milliseconds window, float minimumShown,
                            std::chrono::milliseconds staleAfter, PresentationEvent* output, std::size_t capacity) noexcept;

        void Clear() noexcept;
        [[nodiscard]] std::size_t ActiveBuckets() const noexcept;

    private:
        struct Bucket
        {
            PresentationEvent event{};
            TimePoint started{};
            bool active{ false };
        };

        std::array<Bucket, kCapacity> _buckets{};
    };
}
