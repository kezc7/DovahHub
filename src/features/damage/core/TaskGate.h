#pragma once

#include <atomic>

namespace dovah::core
{
    // One piece of work handed to another thread at a time. A caller that asks every frame gets one
    // task queued; asking again while it's still waiting or running does nothing, so tasks can't pile
    // up or queue each other in one pass.
    class TaskGate
    {
    public:
        // true: queue it now. false: one is already on its way
        [[nodiscard]] bool TryQueue() noexcept { return !_queued.exchange(true, std::memory_order_acq_rel); }
        // at the end of the queued work
        void Ran() noexcept { _queued.store(false, std::memory_order_release); }
        [[nodiscard]] bool Queued() const noexcept { return _queued.load(std::memory_order_acquire); }

    private:
        std::atomic<bool> _queued{ false };
    };
}
