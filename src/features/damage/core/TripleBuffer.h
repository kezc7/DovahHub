#pragma once

#include <array>
#include <atomic>
#include <cstdint>

namespace dovah::core
{
    // One writer hands whole values to one reader with no lock either can wait on. The writer fills Back()
    // and Publish()es it; the reader's Latest() is the newest published value, kept until a newer one is
    // published. Each side calls only its own two functions, from one thread at a time.
    template <class T>
    class TripleBuffer
    {
    public:
        // writer: the value being filled, overwritten whole each time
        [[nodiscard]] T& Back() noexcept { return _buffers[_back]; }

        // writer: Back() becomes the newest; the writer gets the spare buffer to fill next
        void Publish() noexcept
        {
            const auto old = _middle.exchange(static_cast<std::uint8_t>(_back | kFresh), std::memory_order_acq_rel);
            _back = static_cast<std::uint8_t>(old & kIndex);
            _published.fetch_add(1, std::memory_order_relaxed);
        }

        // reader: the newest published value (a default T before the first Publish)
        [[nodiscard]] const T& Latest() noexcept
        {
            if (_middle.load(std::memory_order_acquire) & kFresh) {
                const auto old = _middle.exchange(_front, std::memory_order_acq_rel);
                _front = static_cast<std::uint8_t>(old & kIndex);
            }
            return _buffers[_front];
        }

        [[nodiscard]] std::uint64_t Published() const noexcept { return _published.load(std::memory_order_relaxed); }

    private:
        static constexpr std::uint8_t kIndex = 0x3;
        static constexpr std::uint8_t kFresh = 0x4;

        std::array<T, 3> _buffers{};
        std::atomic<std::uint8_t> _middle{ 1 };
        std::atomic<std::uint64_t> _published{ 0 };
        std::uint8_t _back{ 0 };   // the writer's
        std::uint8_t _front{ 2 };  // the reader's
    };
}
