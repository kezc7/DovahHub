#include "GameThread.h"
#include <Windows.h>

// DHUB-214: DovahHub's own pump (src/api/DovahGameThread.h), installed by DovahHub.
#include "api/DovahGameThread.h"

namespace DovahMenu::GameThread
{
    void Install()
    {
        // DHUB-214: inside DovahHub there is one pump, DovahHub's, installed at its own load; nothing to install here
    }

    bool On()
    {
        return DovahGameThread::IsGameThread();
    }

    void Queue(const char* a_where, std::function<void()> a_work)
    {
        DovahGameThread::Post(a_where, std::move(a_work));
    }

    void LogThreads()
    {
        const auto* main = RE::Main::GetSingleton();
        logger::info("DovahMenu: game-thread work goes {}; data loaded on thread {} (RE::Main's threadID {})",
                     DovahGameThread::Pumping() ? "through the frame pump" : "through SKSE's UI tasks (no pump)", GetCurrentThreadId(),
                     main ? main->threadID : 0);
        Queue("the first queued job", [] {
            logger::info("DovahMenu: the first queued job ran on thread {}; the game thread is {} ({})", GetCurrentThreadId(),
                         DovahGameThread::Id(), On() ? "the same" : "NOT the same");
        });
    }

    bool Check(const char* a_where)
    {
        if (On()) {
            return true;
        }
        DovahGameThread::Note(a_where);
        return false;
    }

    void Run(const char* a_where, std::function<void()> a_work)
    {
        DovahGameThread::Run(a_where, std::move(a_work));
    }
}
