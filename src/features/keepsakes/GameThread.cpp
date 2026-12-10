#include "pch.h"
#include "Plugin.h"

#include "Timer.h"  // DHUB-217: DovahHub's one timer thread (src/Timer.h)

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>

#include "GameThread.h"

#include <set>
#include <thread>

#include "api/DovahGameThread.h"

// The suite's game-thread pump (PUMP-RULE.md, 8 Nov 2026). SKSE's AddTask and AddUITask can't be trusted to reach the
// game's main thread: in some load orders either one runs its tasks on worker threads. DovahGameThread.h (copied
// unchanged from DovahHub) runs posted work from a hook on the main loop's call to the game's frame update: DovahHub's
// pump when DovahHub 0.97.4+ is installed, else its own hook on the same call. Each frame runs what was queued when it
// started, so nothing can chain within a frame. Keepsakes adds the save's generation (a load drops the last save's
// work) and its once-per-kind log of work handed in off the game thread.
namespace keepsakes::gamethread
{
    namespace
    {
        std::atomic<std::uint32_t> g_generation{ 0 };  // one per save loaded or new game: work of an older one never runs
        std::atomic<std::uint32_t> g_dropped{ 0 };     // work dropped since the last load, for the log

        // the pump keeps a pointer to where: the labels live for the session
        const char* Label(const std::string& a_what)
        {
            static std::mutex            lock;
            static std::set<std::string> labels;
            std::scoped_lock             guard(lock);
            return labels.insert(a_what).first->c_str();
        }

        // where game work was handed in off the game thread, once each, for the log
        void NoteOffThread(const std::string& a_what)
        {
            static std::mutex            lock;
            static std::set<std::string> seen;
            std::scoped_lock             guard(lock);
            if (seen.insert(a_what).second)
                logger::info("Game thread: \"{}\" came on thread {}; posted to the game-thread pump (this is said once)", a_what, REX::W32::GetCurrentThreadId());
        }

        // a_run, unless another save started loading since it was handed in
        std::function<void()> ThisSave(std::function<void()> a_run)
        {
            return [run = std::move(a_run), generation = SaveGeneration()] {
                if (generation == SaveGeneration()) run();
                else ++g_dropped;
            };
        }
    }

    // DHUB-217: inside DovahHub the pump is DovahHub's own, installed by its SKSEPlugin_Load; Keepsakes adds none
    void Install() {}

    bool On() { return DovahGameThread::IsGameThread(); }

    std::uint32_t SaveGeneration() { return g_generation.load(); }

    void Run(std::string a_what, std::function<void()> a_run)
    {
        if (On()) {
            a_run();
            return;
        }
        NoteOffThread(a_what);
        DovahGameThread::Post(Label(a_what), ThisSave(std::move(a_run)));
    }

    std::string_view Read(std::string_view a_call, const char* a_answer)
    {
        if (a_answer && *a_answer) return a_answer;
        logger::warn("DovahHub: {} answered nothing on thread {} (the game thread is {}){}", a_call, REX::W32::GetCurrentThreadId(), DovahGameThread::Id(),
            On() ? "" : ": called off the game thread, which DovahHub refuses");
        return {};
    }

    void Later(std::string a_what, std::function<void()> a_run)
    {
        // posted, and posted again from the game thread: work posted while a frame drains waits for the next frame,
        // so this runs two frames on, and can't chain within one
        const auto* where = Label(a_what);
        DovahGameThread::Post(where, ThisSave([where, run = std::move(a_run)]() mutable { DovahGameThread::Post(where, ThisSave(std::move(run))); }));
    }

    void After(std::chrono::milliseconds a_delay, std::string a_what, std::function<void()> a_run)
    {
        // the save's generation is taken now, before the wait, not when it ends. DHUB-217: the wait is on DovahHub's shared
        // timer (src/Timer.h), not a sleeping thread of its own
        DovahHub::Timer::Shared().After(a_delay, [where = Label(a_what), run = ThisSave(std::move(a_run))]() mutable { DovahGameThread::Post(where, std::move(run)); },
                                        DovahHub::Timer::LogName("Keepsakes: a wait"));
    }

    void Forget()
    {
        ++g_generation;
        if (const auto dropped = g_dropped.exchange(0)) logger::info("Game thread: {} job{} of an earlier save dropped", dropped, dropped == 1 ? "" : "s");
    }

    void AtLoad()
    {
        static std::atomic<bool> logged{ false };
        if (logged.exchange(true)) return;
        const auto* main = RE::Main::GetSingleton();
        logger::info("Game thread: {} by the pump ({}); RE::Main says {}; this message came on {}", DovahGameThread::Id(),
            DovahGameThread::Pumping() ? "pumping" : "not pumping: SKSE's UI tasks", main ? main->threadID : 0u, REX::W32::GetCurrentThreadId());
    }
}
