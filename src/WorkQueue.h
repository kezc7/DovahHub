#pragma once

// DHUB-184: file reads the page (or a paired phone) asks for run here instead of on a new thread per call. A few
// workers take the jobs in order and end when there are none; past the waiting limit Post refuses, and the caller
// answers the page at once. Queues are made once and never destroyed (see Shared), so a worker that is still running
// while the game quits never touches a destroyed object.

#include "Boundary.h"

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <exception>
#include <functional>
#include <mutex>
#include <thread>
#include <utility>

namespace DovahHub
{
    // DHUB-193: picture and file writes (portraits, cards, Scrapbook shots) share two workers. When 64 are already
    // waiting the job is refused and a_full runs instead, on the caller's thread, to answer as a failed write would.
    struct DiskWrites;
    inline void PostDiskWork(std::function<void()> a_job, std::function<void()> a_full);

    class WorkQueue
    {
    public:
        WorkQueue(std::size_t a_workers, std::size_t a_maxWaiting) :
            _workers(a_workers ? a_workers : 1), _maxWaiting(a_maxWaiting)
        {}

        WorkQueue(const WorkQueue&) = delete;
        WorkQueue& operator=(const WorkQueue&) = delete;

        // False when the queue is full; the job isn't kept.
        bool Post(std::function<void()> a_job)
        {
            const std::lock_guard lock{ _mutex };
            if (!a_job || _jobs.size() >= _maxWaiting) {
                return false;
            }
            _jobs.push_back(std::move(a_job));
            if (_running < _workers) {
                ++_running;
                std::thread([this]() { Work(); }).detach();
            }
            return true;
        }

        // For tests: waits until every job has run and every worker has ended.
        void WaitIdle()
        {
            std::unique_lock lock{ _mutex };
            _idle.wait(lock, [this]() { return _jobs.empty() && _running == 0; });
        }

        std::size_t Waiting() const
        {
            const std::lock_guard lock{ _mutex };
            return _jobs.size();
        }

        std::size_t Running() const
        {
            const std::lock_guard lock{ _mutex };
            return _running;
        }

        // A queue for the whole game: made on first use and never destroyed.
        template <std::size_t Workers, std::size_t MaxWaiting, class Tag>
        static WorkQueue& Shared()
        {
            static auto* queue = new WorkQueue(Workers, MaxWaiting);
            return *queue;
        }

    private:
        void Work()
        {
            for (;;) {
                std::function<void()> job;
                {
                    const std::lock_guard lock{ _mutex };
                    if (_jobs.empty()) {
                        --_running;
                        _idle.notify_all();
                        return;
                    }
                    job = std::move(_jobs.front());
                    _jobs.pop_front();
                }
                // One bad job doesn't end the worker, and what it threw is logged (API review L5: it used to vanish).
                Boundary::Run("a worker job", job);
            }
        }

        const std::size_t _workers;
        const std::size_t _maxWaiting;
        mutable std::mutex _mutex;
        std::condition_variable _idle;
        std::deque<std::function<void()>> _jobs;
        std::size_t _running = 0;
    };

    inline void PostDiskWork(std::function<void()> a_job, std::function<void()> a_full)
    {
        if (!WorkQueue::Shared<2, 64, DiskWrites>().Post(std::move(a_job)) && a_full) a_full();
    }
}
