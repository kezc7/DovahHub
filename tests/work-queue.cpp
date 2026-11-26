// DHUB-184: src/WorkQueue.h runs the page's file reads on a few workers, refuses past its limit, and ends its workers
// when there is nothing left.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <condition_variable>
#include <stdexcept>
#include <thread>

// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)
#include "WorkQueue.h"

using DovahHub::WorkQueue;

namespace
{
    struct Gate
    {
        std::mutex mutex;
        std::condition_variable changed;
        bool open = false;
        void Wait()
        {
            std::unique_lock lock{ mutex };
            changed.wait(lock, [this]() { return open; });
        }
        void Open()
        {
            {
                const std::lock_guard lock{ mutex };
                open = true;
            }
            changed.notify_all();
        }
    };

    struct TagA {};
    struct TagB {};
}

int main()
{
    // Every posted job runs, once.
    {
        WorkQueue queue{ 2, 100 };
        std::atomic<int> ran{ 0 };
        for (int i = 0; i < 50; ++i) CHECK(queue.Post([&ran]() { ++ran; }));
        queue.WaitIdle();
        CHECK(ran.load() == 50);
        CHECK(queue.Running() == 0);
        CHECK(queue.Waiting() == 0);
    }
    // No more workers than asked for, however many jobs wait; past the limit Post refuses.
    {
        WorkQueue queue{ 2, 3 };
        Gate gate;
        std::atomic<int> inside{ 0 }, most{ 0 };
        const auto job = [&]() {
            const int now = ++inside;
            int seen = most.load();
            while (now > seen && !most.compare_exchange_weak(seen, now)) {}
            gate.Wait();
            --inside;
        };
        CHECK(queue.Post(job));
        CHECK(queue.Post(job));
        // Both workers hold a job; wait until they've taken them off the queue.
        for (int i = 0; i < 500 && queue.Waiting() != 0; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(2));
        CHECK(queue.Waiting() == 0);
        CHECK(queue.Running() == 2);
        CHECK(queue.Post(job));
        CHECK(queue.Post(job));
        CHECK(queue.Post(job));
        CHECK(!queue.Post(job));  // three waiting is the limit
        CHECK(queue.Running() == 2);
        gate.Open();
        queue.WaitIdle();
        CHECK(most.load() <= 2);
        // Once idle, it takes jobs again and starts a worker for them.
        std::atomic<bool> again{ false };
        CHECK(queue.Post([&again]() { again = true; }));
        queue.WaitIdle();
        CHECK(again.load());
    }
    // A job that throws doesn't end its worker or lose the jobs after it.
    {
        WorkQueue queue{ 1, 10 };
        std::atomic<int> ran{ 0 };
        // API review L5: and what it threw is logged, where it used to vanish.
        static std::atomic<int> logged{ 0 };
        DovahHub::Boundary::SetLog([](const char* a_where, const char* a_what) noexcept {
            if (a_where && std::string(a_where) == "a worker job" && a_what && std::string(a_what) == "bad file") ++logged;
        });
        CHECK(queue.Post([]() { throw std::runtime_error("bad file"); }));
        CHECK(queue.Post([&ran]() { ++ran; }));
        queue.WaitIdle();
        CHECK(ran.load() == 1 && logged.load() == 1);
        DovahHub::Boundary::SetLog(nullptr);
    }
    // An empty job is refused, and a queue of zero workers still has one.
    {
        WorkQueue queue{ 0, 10 };
        CHECK(!queue.Post({}));
        std::atomic<bool> ran{ false };
        CHECK(queue.Post([&ran]() { ran = true; }));
        queue.WaitIdle();
        CHECK(ran.load());
    }
    // Shared gives one queue per tag, the same one each time.
    {
        auto& a1 = WorkQueue::Shared<1, 4, TagA>();
        auto& a2 = WorkQueue::Shared<1, 4, TagA>();
        auto& b = WorkQueue::Shared<1, 4, TagB>();
        CHECK(&a1 == &a2);
        CHECK(&a1 != &b);
    }
    std::puts("PASS work queue: every job once, at most the workers asked for, refused past the limit, survives a throw");
    return 0;
}
