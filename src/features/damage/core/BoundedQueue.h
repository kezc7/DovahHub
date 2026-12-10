#pragma once

#include <array>
#include <cstddef>

namespace dovah::core
{
    template <class T, std::size_t Capacity>
    class BoundedQueue
    {
    public:
        [[nodiscard]] bool push(const T& value) noexcept
        {
            if (_size == Capacity) return false;
            _items[_tail] = value;
            _tail = (_tail + 1) % Capacity;
            ++_size;
            return true;
        }

        [[nodiscard]] bool pop(T& value) noexcept
        {
            if (_size == 0) return false;
            value = _items[_head];
            _head = (_head + 1) % Capacity;
            --_size;
            return true;
        }

        void clear() noexcept { _head = _tail = _size = 0; }
        [[nodiscard]] std::size_t size() const noexcept { return _size; }
        [[nodiscard]] constexpr std::size_t capacity() const noexcept { return Capacity; }

    private:
        std::array<T, Capacity> _items{};
        std::size_t _head{};
        std::size_t _tail{};
        std::size_t _size{};
    };
}
