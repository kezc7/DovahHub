#pragma once

#include "Model.h"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>

namespace dovah::core
{
    // Spots damage that keeps landing on the same target from the same
    // attacker, like concentration spells, so it can be summed instead of
    // shown slice by slice. Not thread safe, the caller locks.
    class StreamDetector
    {
    public:
        static constexpr std::size_t kCapacity = 64;

        // true when this pair was last hit less than gap ago
        [[nodiscard]] bool Touch(std::uint32_t target, std::uint32_t source, TimePoint now,
                                 std::chrono::milliseconds gap) noexcept;
        void Clear() noexcept;

    private:
        struct Entry
        {
            std::uint32_t target{};
            std::uint32_t source{};
            TimePoint last{};
            bool valid{ false };
        };

        std::array<Entry, kCapacity> _entries{};
    };
}
