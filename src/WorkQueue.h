#pragma once

// Bounded worker queue for off-game-thread I/O (pictures, add-on page files).
// Heap-allocated singletons are deliberately never destroyed: SKSE never unloads
// plugins, and Windows terminates other threads before static destructors run.

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace DovahHub
{
    class WorkQueue
    {
    public:
        WorkQueue(std::size_t a_workers, std::size_t a_maxPending) :
            _maxPending(a_maxPending > 0 ? a_maxPending : 1)
        {
            const std::size_t count = a_workers > 0 ? a_workers : 1;
            _workers.reserve(count);
            for (std::size_t i = 0; i < count; ++i) {
                _workers.emplace_back([this]() { Run(); });
                _workers.back().detach();
            }
        }

        WorkQueue(const WorkQueue&) = delete;
        WorkQueue& operator=(const WorkQueue&) = delete;

        bool TryPost(std::function<void()> a_task)
        {
            if (!a_task) {
                return false;
            }
            {
                const std::lock_guard lock{ _mutex };
                if (_queue.size() >= _maxPending) {
                    return false;
                }
                _queue.push_back(std::move(a_task));
            }
            _cv.notify_one();
            return true;
        }

    private:
        void Run()
        {
            for (;;) {
                std::function<void()> task;
                {
                    std::unique_lock lock{ _mutex };
                    _cv.wait(lock, [this]() { return !_queue.empty(); });
                    task = std::move(_queue.front());
                    _queue.pop_front();
                }
                try {
                    task();
                } catch (...) {
                }
            }
        }

        std::size_t _maxPending;
        std::mutex _mutex;
        std::condition_variable _cv;
        std::deque<std::function<void()>> _queue;
        std::vector<std::thread> _workers;
    };
}
