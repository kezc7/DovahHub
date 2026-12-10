#include "GameThread.h"
#include "Hub.h"
#include "HubLink.h"
#include "SelfTest.h"
#include "Settings.h"
#include "Input.h"
#include "plugin.h"
#include "core/Catalog.h"

namespace
{
    void OnSKSEMessage(SKSE::MessagingInterface::Message* a_message)
    {
        if (!a_message) {
            return;
        }
        // A load or a new game: no controller state may survive it (DMN-18).
        switch (a_message->type) {
        case SKSE::MessagingInterface::kPreLoadGame:
            DovahMenu::Input::GameLoading("a save starting to load", false);
            DovahMenu::SelfTest::Abort("a save started to load");
            return;
        case SKSE::MessagingInterface::kPostLoadGame:
            DovahMenu::Input::GameLoading("a save load", true);
            DovahMenu::Hub::GameLoaded("a save load");
            DovahMenu::SelfTest::GameLoaded("a save loaded");
            return;
        case SKSE::MessagingInterface::kNewGame:
            DovahMenu::Input::GameLoading("a new game", true);
            DovahMenu::Hub::GameLoaded("a new game");
            DovahMenu::SelfTest::GameLoaded("a new game began");
            return;
        case SKSE::MessagingInterface::kPostLoad:
            // Every plugin DLL is loaded, so DovahHub's frame pump can be found (or DovahMenu hooks the frame).
            DovahMenu::GameThread::Install();
            return;
        default: break;
        }
        if (a_message->type != SKSE::MessagingInterface::kDataLoaded) {
            return;
        }
        // Every SKSE plugin DLL is loaded by now, so Magelight can be reached and other plugins may
        // already have registered with us.
        DovahMenu::GameThread::LogThreads();
        DovahMenu::Settings::Load();
        {
            // DMN-57: routes files, before anything looks a route up.
            const auto folder = DovahMenu::Settings::DataPath() / L"SKSE" / L"Plugins" / L"DovahMenu" / L"routes";
            std::vector<std::string> problems, loaded;
            DovahMenu::Core::LoadRoutes(folder, &problems, &loaded);
            for (const auto& line : problems) {
                logger::warn("DovahMenu: {} (left out)", line);
            }
            for (const auto& line : loaded) {
                logger::info("DovahMenu: {}", line);
            }
            if (problems.empty() && loaded.empty()) {
                logger::info("DovahMenu: direct routes: the built-in ones (no files in Data\\SKSE\\Plugins\\DovahMenu\\routes)");
            }
        }
        DovahMenu::Hub::Rebuild("data loaded");
        DovahMenu::Hub::Init();
        DovahMenu::HubLink::Connect();  // DovahHub's Settings tab, when DovahHub is installed
        DovahMenu::Input::Init();
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
    // SKSE::Init starts DovahMenu.log afresh, so keep the last session's log beside it first.
    if (const auto directory = SKSE::log::log_directory()) {
        std::error_code error;
        const auto current = *directory / "DovahMenu.log";
        if (std::filesystem::exists(current, error)) {
            std::filesystem::copy_file(current, *directory / "DovahMenu.previous.log", std::filesystem::copy_options::overwrite_existing, error);
        }
    }

    SKSE::Init(a_skse);
    logger::info("DovahMenu {} loading", Plugin::VERSION_STRING);

    const auto* messaging = SKSE::GetMessagingInterface();
    if (!messaging || !messaging->RegisterListener("SKSE", OnSKSEMessage)) {
        logger::critical("DovahMenu: could not listen for SKSE messages");
        return false;
    }
    return true;
}
