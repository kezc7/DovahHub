#include "pch.h"
#include "GameThread.h"

// DovahHub's own pump (src/api/DovahGameThread.h). Inside DovahHub it is always installed, by DovahHub's
// SKSEPlugin_Load, so the feature neither installs a second one nor keeps a fallback thread (MERGE-DESIGN section 1).
#include "api/DovahGameThread.h"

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
        // DovahHub's SKSEPlugin_Load installed the pump before any feature was asked to start.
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
        return ::GetCurrentThreadId();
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
            // no frame hook: the same once-per-place line, against RE::Main's thread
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
        // The pump takes the whole queue before it runs any of it, so this runs at the next frame. Should DovahHub's
        // frame hook ever fail, the pump's own fallback holds and hands the work on (DovahGameThread.h), as it does for
        // DovahHub's own work.
        DovahGameThread::Post(place, std::move(work));
    }
}
