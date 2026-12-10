#include "StreamDetector.h"

namespace dovah::core
{
    bool StreamDetector::Touch(std::uint32_t target, std::uint32_t source, TimePoint now,
                               std::chrono::milliseconds gap) noexcept
    {
        Entry* oldest = nullptr;
        for (auto& entry : _entries) {
            if (entry.valid && entry.target == target && entry.source == source) {
                // another thread can stamp it a tick after now
                const bool streaming = now <= entry.last || now - entry.last <= gap;
                entry.last = now;
                return streaming;
            }
            if (!oldest || (oldest->valid && (!entry.valid || entry.last < oldest->last))) oldest = &entry;
        }
        *oldest = Entry{ target, source, now, true };
        return false;
    }

    void StreamDetector::Clear() noexcept
    {
        for (auto& entry : _entries) entry.valid = false;
    }
}
