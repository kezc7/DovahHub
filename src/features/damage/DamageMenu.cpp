#include "pch.h"
#include "DamageMenu.h"
#include "GameThread.h"
#include "Renderer.h"
#include "SelfTest.h"

#include <RE/B/BSScaleformManager.h>
#include <RE/U/UI.h>
#include <RE/U/UIMessageQueue.h>

namespace dovah
{
    namespace
    {
        // the overlay's updates by thread, counted where they arrive and logged by the game thread
        std::atomic<std::uint64_t> g_updatesOnGame{ 0 };
        std::atomic<std::uint64_t> g_updatesElsewhere{ 0 };
        std::atomic<std::uint32_t> g_elsewhereThread{ 0 };
        bool g_toldElsewhere = false;
    }

    DamageMenu::DamageMenu()
    {
        depthPriority = 3;
        menuFlags.set(RE::UI_MENU_FLAGS::kAlwaysOpen);
        menuFlags.set(RE::UI_MENU_FLAGS::kRequiresUpdate);
        menuFlags.set(RE::UI_MENU_FLAGS::kAllowSaving);
        inputContext = Context::kNone;

        auto* scaleform = RE::BSScaleformManager::GetSingleton();
        if (!scaleform || !scaleform->LoadMovie(this, uiMovie, MOVIE_PATH.data(), RE::GFxMovieView::ScaleModeType::kShowAll, 0.0F)) {
            SKSE::log::error("DovahDamage: could not load Interface/{}.swf", MOVIE_PATH);
            return;
        }

        uiMovie->SetMouseCursorCount(0);
        uiMovie->SetVisible(true);
        // a new movie shows nothing: the next draw creates every number again (DDA-31)
        Renderer::GetSingleton().MovieLoaded();
        SKSE::log::info("DovahDamage: loaded Interface/{}.swf", MOVIE_PATH);
    }

    RE::IMenu* DamageMenu::Create()
    {
        return new DamageMenu();
    }

    void DamageMenu::Register()
    {
        if (auto* ui = RE::UI::GetSingleton()) {
            ui->Register(MENU_NAME, Create);
            Show();
            SKSE::log::info("DovahDamage: Scaleform overlay menu registered");
        } else {
            SKSE::log::error("DovahDamage: UI singleton unavailable; Scaleform overlay not registered");
        }
    }

    void DamageMenu::Show()
    {
        // loading a save closes every menu, even always-open ones
        if (auto* ui = RE::UI::GetSingleton(); ui && ui->IsMenuOpen(MENU_NAME)) return;
        if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
            queue->AddMessage(RE::BSFixedString(MENU_NAME), RE::UI_MESSAGE_TYPE::kShow, nullptr);
        }
    }

    void DamageMenu::ReportThreads() noexcept
    {
        const auto elsewhere = g_updatesElsewhere.load(std::memory_order_relaxed);
        if (g_toldElsewhere || elsewhere == 0) return;
        g_toldElsewhere = true;
        SKSE::log::info("DovahDamage: the overlay's updates arrive on thread {} as well as the game thread {} ({} there, {} on the game thread so far); "
                        "each draws the game thread's latest snapshot, nothing is handed over",
                        g_elsewhereThread.load(std::memory_order_relaxed), game_thread::Id(), elsewhere,
                        g_updatesOnGame.load(std::memory_order_relaxed));
    }

    RE::UI_MESSAGE_RESULTS DamageMenu::ProcessMessage(RE::UIMessage& message)
    {
        switch (*message.type) {
        case RE::UI_MESSAGE_TYPE::kShow:
            return RE::UI_MESSAGE_RESULTS::kHandled;
        case RE::UI_MESSAGE_TYPE::kHide:
            return RE::UI_MESSAGE_RESULTS::kHandled;
        default:
            return RE::UI_MESSAGE_RESULTS::kPassOn;
        }
    }

    // Some load orders advance menus on another thread, at the main menu and, in some, for most frames
    // during play (DDA-13). Whichever thread this is, it only draws the latest snapshot the game thread
    // finished: no game object is touched here and nothing waits (DDA-15).
    void DamageMenu::AdvanceMovie(float interval, std::uint32_t currentTime)
    {
        // RENDER PATH BEGIN
        const bool onGameThread = game_thread::OnIt();
        const auto thread = game_thread::Current();
        if (onGameThread) {
            g_updatesOnGame.fetch_add(1, std::memory_order_relaxed);
        } else if (g_updatesElsewhere.fetch_add(1, std::memory_order_relaxed) == 0) {
            g_elsewhereThread.store(thread, std::memory_order_relaxed);
        }
        selftest::NoteOverlayUpdate(onGameThread, thread);
        Renderer::GetSingleton().Render(uiMovie.get());
        // RENDER PATH END
        RE::IMenu::AdvanceMovie(interval, currentTime);
    }
}
