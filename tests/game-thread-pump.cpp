// The pump's queue (api/DovahGameThread.h): posting order, one snapshot per frame, work posted during a frame
// waits for the next, work posted before the first frame waits for it, and posts from many threads at once.
#define DOVAH_GAME_THREAD_QUEUE_ONLY
#include "api/DovahGameThread.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

namespace
{
    int g_failed = 0;

    void Check(bool a_ok, const char* a_what)
    {
        if (!a_ok) {
            std::printf("FAIL %s\n", a_what);
            ++g_failed;
        }
    }

    using DovahGameThread::detail::Job;
    using DovahGameThread::detail::Queue;

    struct Log
    {
        std::mutex mutex;
        std::vector<int> ran;
        void Add(int a_value)
        {
            const std::lock_guard lock{ mutex };
            ran.push_back(a_value);
        }
    };

    struct Item
    {
        Log* log;
        int value;
        Queue* repost = nullptr;  // posts value + 100 from inside the drain
    };

    void RunItem(void* a_item)
    {
        auto* item = static_cast<Item*>(a_item);
        item->log->Add(item->value);
        if (item->repost) {
            item->repost->Push({ &RunItem, new Item{ item->log, item->value + 100 }, "repost" });
        }
        delete item;
    }

    void Sleep3(void*) { std::this_thread::sleep_for(std::chrono::milliseconds(3)); }
    void Nothing(void*) {}
}

int main()
{
    {
        // Posting order, and nothing runs until a frame drains it (work before the first frame waits).
        Queue queue;
        Log log;
        for (int i = 1; i <= 5; ++i) queue.Push({ &RunItem, new Item{ &log, i }, "order" });
        Check(log.ran.empty() && queue.Size() == 5, "nothing runs before the first frame");
        const auto drained = queue.Drain();
        Check(drained.ran == 5, "the first frame runs all five");
        Check((log.ran == std::vector<int>{ 1, 2, 3, 4, 5 }), "in posting order");
        Check(queue.Size() == 0, "empty after the frame");
        Check(queue.Drain().ran == 0, "an empty frame runs nothing");
    }
    {
        // Work posted while a frame runs waits for the next frame: nothing chains within one.
        Queue queue;
        Log log;
        queue.Push({ &RunItem, new Item{ &log, 1, &queue }, "chain" });
        queue.Push({ &RunItem, new Item{ &log, 2 }, "chain" });
        Check(queue.Drain().ran == 2, "a frame runs only its snapshot");
        Check((log.ran == std::vector<int>{ 1, 2 }), "the repost didn't run in the same frame");
        Check(queue.Size() == 1, "the repost waits");
        Check(queue.Drain().ran == 1, "the next frame runs it");
        Check((log.ran == std::vector<int>{ 1, 2, 101 }), "after the frame's own work");
    }
    {
        // A job that reposts itself every time runs once per frame, not forever.
        struct Self
        {
            Queue* queue;
            int* count;
        };
        Queue queue;
        int count = 0;
        Self self{ &queue, &count };
        static void (*again)(void*) = nullptr;
        again = [](void* a_self) {
            auto* s = static_cast<Self*>(a_self);
            ++*s->count;
            s->queue->Push({ again, s, "self" });
        };
        queue.Push({ again, &self, "self" });
        for (int frame = 0; frame < 10; ++frame) queue.Drain();
        Check(count == 10, "a self-reposting job runs once a frame");
    }
    {
        // The slowest job is named, for the slow-frame line.
        Queue queue;
        queue.Push({ &Nothing, nullptr, "quick" });
        queue.Push({ &Sleep3, nullptr, "slow" });
        queue.Push({ &Nothing, nullptr, "quick" });
        const auto drained = queue.Drain();
        Check(drained.ran == 3, "three ran");
        Check(std::string(drained.slowest.where) == "slow", "the slowest is named");
        Check(drained.slowestMs >= 2.0 && drained.ms >= drained.slowestMs, "its time is measured");
    }
    {
        // Take hands queued work over in posting order (to DovahHub's pump, or to the fallback).
        Queue queue;
        Log log;
        for (int i = 1; i <= 3; ++i) queue.Push({ &RunItem, new Item{ &log, i }, "take" });
        const auto taken = queue.Take();
        Check(taken.size() == 3 && queue.Size() == 0, "all taken");
        for (const auto& job : taken) job.fn(job.ctx);
        Check((log.ran == std::vector<int>{ 1, 2, 3 }), "in order");
    }
    {
        // Many threads posting while frames run: everything runs once, each thread's work in its order.
        Queue queue;
        Log log;
        constexpr int kThreads = 8, kEach = 2000;
        std::atomic<bool> done{ false };
        std::thread frames([&]() {
            while (!done.load()) queue.Drain();
            queue.Drain();
        });
        std::vector<std::thread> posters;
        for (int t = 0; t < kThreads; ++t) {
            posters.emplace_back([&, t]() {
                for (int i = 0; i < kEach; ++i) queue.Push({ &RunItem, new Item{ &log, t * 100000 + i }, "thread" });
            });
        }
        for (auto& poster : posters) poster.join();
        done = true;
        frames.join();
        Check(static_cast<int>(log.ran.size()) == kThreads * kEach, "every post ran once");
        std::vector<int> last(kThreads, -1);
        bool ordered = true;
        for (const auto value : log.ran) {
            const int t = value / 100000, i = value % 100000;
            if (i <= last[t]) ordered = false;
            last[t] = i;
        }
        Check(ordered, "each thread's posts ran in its order");
    }
    if (g_failed) {
        std::printf("%d check(s) failed\n", g_failed);
        return EXIT_FAILURE;
    }
    std::printf("PASS game-thread pump queue: posting order, a snapshot per frame, posts during a frame wait for the next, a self-reposting job runs once a frame, the slowest job named, hand-over in order, 8 threads x 2000 posts\n");
    return EXIT_SUCCESS;
}
