#include "pch.h"
#include "GameThread.h"
#include "core/NextFrameFallback.h"

#ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#    define NOMINMAX
#endif
#include <windows.h>

// DovahHub's shared header, copied unchanged (it builds on this older CommonLibSSE-NG by itself)
#include "third_party/DovahGameThread.h"

#include <atomic>

namespace dovah::game_thread
{
    namespace
    {
        std::atomic<bool> g_loggedFirstPost{ false };

        // releases the gate however the work ends
        struct GateRelease
        {
            core::TaskGate* gate;
            ~GateRelease()
            {
                if (gate) gate->Ran();
            }
        };
    }

    void Install()
    {
        DovahGameThread::Install("DovahDamage");
    }

    bool Pumping() noexcept
    {
        return DovahGameThread::Pumping();
    }

    std::uint32_t Id() noexcept
    {
        if (Pumping()) return DovahGameThread::Id();
        auto* main = RE::Main::GetSingleton();
        return main ? main->threadID : 0;
    }

    std::uint32_t Current() noexcept
    {
        return REX::W32::GetCurrentThreadId();
    }

    bool OnIt() noexcept
    {
        const auto id = Id();
        return id != 0 && id == Current();
    }

    void WarnOff(const char* place) noexcept
    {
        try {
            if (Pumping()) {
                DovahGameThread::Note(place);
                return;
            }
            // no pump: the same once-per-place line, against RE::Main's thread
            static std::mutex lock;
            static std::array<const char*, 16> told{};
            static std::size_t count = 0;
            const auto id = Id();
            if (id == 0 || OnIt()) return;
            {
                std::scoped_lock guard(lock);
                const auto end = told.begin() + static_cast<std::ptrdiff_t>(count);
                if (count == told.size() || std::find_if(told.begin(), end, [&](const char* t) { return std::string_view(t) == place; }) != end) return;
                told[count++] = place;
            }
            SKSE::log::warn("DovahDamage: {} ran on thread {}, not the game thread {}", place, Current(), id);
        } catch (...) {
        }
    }

    void Run(const char* place, std::function<void()> work, core::TaskGate* gate)
    {
        if (!work) return;
        if (OnIt()) {
            work();
            return;
        }
        if (gate && !gate->TryQueue()) return;
        DovahGameThread::Post(place, [place, work = std::move(work), gate] {
            const GateRelease release{ gate };
            if (!g_loggedFirstPost.exchange(true)) {
                SKSE::log::info("DovahDamage: first work posted to the game thread ({}) ran on thread {}, game thread {}", place,
                                Current(), Id());
            }
            work();
        });
    }

    void Next(const char* place, std::function<void()> work)
    {
        if (!work) return;
        if (DovahGameThread::Pumping()) {
            // the pump takes the whole queue before it runs any of it, so this runs at the next frame
            DovahGameThread::Post(place, std::move(work));
            return;
        }
        // No frame hook: the work goes to SKSE's UI tasks, which may run a task added during their own pass in that
        // same pass. Work that posts itself again every frame would never let the pass end, so it is handed over from
        // another thread a frame later: one worker for all of it (DDA-32), made once and never destroyed, so it can't
        // wake into freed memory at exit.
        static auto* const fallback = new core::NextFrameFallback(DovahGameThread::Post);
        if (fallback->Push(place, work)) return;
        // DDA-49: its queue is full. Nothing is dropped: the overlay's frame posts itself, and one lost post would stop
        // it for good. This one goes straight to the pinned queue, as before DDA-32.
        static std::atomic_flag toldFull{};
        if (!toldFull.test_and_set()) SKSE::log::warn("DovahDamage: the next-frame fallback queue was full; work went straight to the game thread's queue (logged once)");
        DovahGameThread::Post(place, std::move(work));
    }
}
