// DHUB-214: what DovahMenu's own SKSE plugin did (its main.cpp at 9c65377), started by DovahHub's FeatureHost.
#include "Feature.h"

#include "GameThread.h"
#include "Hub.h"
#include "HubLink.h"
#include "Input.h"
#include "SelfTest.h"
#include "Settings.h"
#include "features/menu/core/Catalog.h"

#include <atomic>

namespace DovahMenu::Feature
{
    namespace
    {
        std::atomic<bool> g_decided{ false };
        std::atomic<bool> g_on{ false };
        std::atomic<bool> g_attempted{ false };
        std::atomic<bool> g_started{ false };
        Host g_host;
    }

    void Decide(bool a_on)
    {
        g_on = a_on;
        g_decided = true;
    }

    bool Decided() { return g_decided.load(); }
    bool On() { return g_on.load(); }
    bool Started() { return g_started.load(); }
    const Host& Hooks() { return g_host; }

    void Start(const std::filesystem::path& a_ini, Host a_host)
    {
        if (!g_on.load() || g_attempted.exchange(true)) {
            return;
        }
        g_host = std::move(a_host);
        GameThread::LogThreads();
        Settings::SetIniPath(a_ini);
        Settings::Load();
        {
            // DMN-57: the routes files, before anything looks a route up. The folder keeps DovahMenu's path: other mods
            // ship files there (MERGE-DESIGN P2-M1).
            const auto folder = Settings::DataPath() / L"SKSE" / L"Plugins" / L"DovahMenu" / L"routes";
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
        Hub::Rebuild("data loaded");
        Hub::Init();
        if (!Hub::Available()) return;
        HubLink::Connect();  // DovahHub's Settings tab: DovahMenu's settings, its self-test and the language
        Input::Init();
        g_started = true;
    }

    // A load or a new game: no controller state may survive it (DMN-18).
    void OnPreLoadGame()
    {
        if (!g_started.load()) {
            return;
        }
        Input::GameLoading("a save starting to load", false);
        SelfTest::Abort("a save started to load");
    }

    void OnPostLoadGame()
    {
        if (!g_started.load()) {
            return;
        }
        Input::GameLoading("a save load", true);
        Hub::GameLoaded("a save load");
        SelfTest::GameLoaded("a save loaded");
    }

    void OnNewGame()
    {
        if (!g_started.load()) {
            return;
        }
        Input::GameLoading("a new game", true);
        Hub::GameLoaded("a new game");
        SelfTest::GameLoaded("a new game began");
    }

    void McmNamesChanged()
    {
        if (g_started.load()) {
            Hub::CatalogChanged();
        }
    }
}
