#pragma once

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <functional>
#include <mutex>
#include <stop_token>
#include <thread>
#include <utility>
#include <vector>

namespace dovah::core
{
    // One worker hands delayed work to the frame pump. The supplied post function only queues the work.
    class NextFrameFallback
    {
    public:
        using Work = std::function<void()>;
        using Post = std::function<void(const char*, Work)>;
        static constexpr std::size_t kCapacity = 64;

        explicit NextFrameFallback(Post post) :
            _post(std::move(post)), _worker([this](std::stop_token stop) { Forward(stop); })
        {}

        [[nodiscard]] bool Push(const char* place, Work work)
        {
            {
                std::scoped_lock guard(_lock);
                if (_queue.size() == kCapacity) return false;
                _queue.emplace_back(place, std::move(work));
            }
            _wake.notify_one();
            return true;
        }

    private:
        using Entry = std::pair<const char*, Work>;

        void Forward(std::stop_token stop)
        {
            std::vector<Entry> batch;
            while (!stop.stop_requested()) {
                {
                    std::unique_lock guard(_lock);
                    if (!_wake.wait(guard, stop, [this] { return !_queue.empty(); })) break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(16));
                if (stop.stop_requested()) break;
                {
                    std::scoped_lock guard(_lock);
                    batch.swap(_queue);
                }
                for (auto& [place, work] : batch) _post(place, std::move(work));
                batch.clear();
            }
        }

        Post _post;
        std::mutex _lock;
        std::condition_variable_any _wake;
        std::vector<Entry> _queue;
        std::jthread _worker;
    };
}
