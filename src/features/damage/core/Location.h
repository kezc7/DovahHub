#pragma once

#include "Model.h"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace dovah::core
{
    // Unknown unless the bone clearly belongs to one region.
    [[nodiscard]] BodyPart ClassifyBodyPart(std::string_view nodeName) noexcept;

    // Pairs arrow impacts with the damage that follows a few frames later,
    // usually on another thread. Not thread safe, the caller locks.
    class ImpactTable
    {
    public:
        static constexpr std::size_t kCapacity = 64;

        void Record(std::uint32_t target, std::uint32_t shooter, BodyPart part, TimePoint when) noexcept;

        // newest match inside the window; used up so it only labels one hit
        [[nodiscard]] BodyPart Take(std::uint32_t target, std::uint32_t attacker, TimePoint now,
                                    std::chrono::milliseconds window) noexcept;

        void Clear() noexcept;

    private:
        struct Record_
        {
            std::uint32_t target{};
            std::uint32_t shooter{};
            BodyPart part{ BodyPart::Unknown };
            TimePoint when{};
            bool valid{ false };
        };

        std::array<Record_, kCapacity> _records{};
        std::size_t _next{};
    };
}
