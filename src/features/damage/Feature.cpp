#include "pch.h"
#include "Feature.h"
#include "features/heraldry/core/PathText.h"

#include "Api.h"
#include "ArrowImpactHook.h"
#include "CombatCapture.h"
#include "DamageMenu.h"
#include "Elements.h"
#include "FightLog.h"
#include "GameThread.h"
#include "Hub.h"
#include "Renderer.h"
#include "SelfTest.h"
#include "core/Config.h"
#include "core/IniFile.h"
#include "core/Localization.h"

#include "DefaultIni.h"

#include <atomic>
#include <fstream>

// DHUB-213: DovahDamage's main.cpp (161c5a4), less what DovahHub now does for it: the SKSE plugin declaration and
// query, its own log file, its pump and its co-save ID. DovahHub calls these from its own load and messages.
namespace dovah::feature
{
    namespace
    {
        dovah::HitEventSink g_hitSink;
        std::atomic<bool> g_initialised{ false };
        bool g_numbers = true;
        std::filesystem::path g_iniPath;

        // DovahHub has copied the old DovahDamage.ini here, or written this default, before Start (FeatureHost.cpp);
        // this is for a file deleted since
        void WriteDefaultIni(const std::filesystem::path& path)
        {
            std::error_code ec;
            if (std::filesystem::exists(path, ec)) return;
            std::filesystem::create_directories(path.parent_path(), ec);
            std::ofstream file(path, std::ios::binary);
            if (!file || !(file << dovah::kDefaultIni)) {
                SKSE::log::warn("DovahDamage: could not write default INI to {}", ::dovah::PathText(path));
                return;
            }
            SKSE::log::info("DovahDamage: wrote default INI to {}", ::dovah::PathText(path));
        }

        // older builds stored the language's English name; the suite stores codes
        void WriteBackLanguageCode(const std::filesystem::path& path)
        {
            std::string text;
            {
                std::ifstream file(path, std::ios::binary);
                if (!file) return;
                text.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
            }
            const auto stored = dovah::core::GetIniValue(text, "sLanguage");
            const auto code = stored ? dovah::core::LanguageCodeToWriteBack(*stored) : std::string_view{};
            if (code.empty()) return;
            std::ofstream file(path, std::ios::binary | std::ios::trunc);
            if (file && (file << dovah::core::SetIniValue(text, "General", "sLanguage", code)) && file.flush()) {
                SKSE::log::info("DovahDamage: sLanguage {} stored as {}", *stored, code);
            } else {
                SKSE::log::warn("DovahDamage: could not store sLanguage {} as {}", *stored, code);
            }
        }

        void LoadConfiguration()
        {
            std::string diagnostics;
            WriteDefaultIni(g_iniPath);
            WriteBackLanguageCode(g_iniPath);
            auto config = dovah::core::Config::Load(g_iniPath, &diagnostics);
            if (!diagnostics.empty()) {
                if (config.Validate()) {
                    SKSE::log::info("DovahDamage: {}", diagnostics);
                } else {
                    SKSE::log::warn("DovahDamage: {} (defaults used for those keys)", diagnostics);
                    config = config.Sanitised();
                }
            }
            dovah::CombatCapture::GetSingleton().Initialise(config);
            SKSE::log::info("DovahDamage: configuration loaded from {}", ::dovah::PathText(g_iniPath));
        }

        void ShowOverlay()
        {
            if (!g_numbers) return;
            dovah::game_thread::Run("showing the overlay", [] { dovah::DamageMenu::Show(); });
        }

        struct MenuResetSink final : RE::BSTEventSink<RE::MenuOpenCloseEvent>
        {
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* event,
                                                  RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
            {
                if (!event) return RE::BSEventNotifyControl::kContinue;
                if (event->opening && (event->menuName == RE::LoadingMenu::MENU_NAME ||
                                       event->menuName == RE::MainMenu::MENU_NAME)) {
                    dovah::CombatCapture::GetSingleton().Reset();
                    dovah::Renderer::GetSingleton().RequestClear();
                } else if (!event->opening && event->menuName == RE::LoadingMenu::MENU_NAME) {
                    ShowOverlay();
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        } g_menuResetSink;
    }

    std::string_view DefaultIni() noexcept
    {
        return dovah::kDefaultIni;
    }

    bool Started() noexcept
    {
        return g_initialised.load();
    }

    void Start(const Options& options)
    {
        if (g_initialised) return;
        g_iniPath = options.iniPath;
        g_numbers = options.numbers;
        SKSE::log::info("DovahDamage: starting inside DovahHub on thread {}; game thread {} ({})", dovah::game_thread::Current(),
                        dovah::game_thread::Id(),
                        dovah::game_thread::Pumping() ? "the frame update's, 0 until the first frame" : "RE::Main's, no pump");
        LoadConfiguration();
        if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) {
            events->AddEventSink<RE::TESHitEvent>(&g_hitSink);
        }
        if (auto* ui = RE::UI::GetSingleton()) {
            ui->AddEventSink<RE::MenuOpenCloseEvent>(&g_menuResetSink);
        }
        if (g_numbers) {
            // menus belong to the game thread, and some loaders send kDataLoaded from another one
            dovah::game_thread::Run("the overlay menu registration", [] { dovah::DamageMenu::Register(); });
        }
        // every spell, enchantment, scroll, poison and weapon, classified once from the records
        dovah::game_thread::Run("building the element table", [] { dovah::elements::Build(); });
        dovah::ActorDamageHook::Install();
        if (g_numbers) {
            const auto& config = dovah::CombatCapture::GetSingleton().GetConfig();
            // DDA-33: whatever bEnabled says, so turning the numbers on later from the tab brings the locations back;
            // the hit path checks bEnabled itself
            dovah::ArrowImpactHook::Install(config.showLocationLabels, config.arrowImpactProbe);
        }
        dovah::hub::Register(g_iniPath);
        // each frame moves the hits into the stats and the fight record; with numbers, it also works out the overlay
        dovah::Renderer::GetSingleton().SetNumbers(g_numbers);
        dovah::Renderer::GetSingleton().Start();
        dovah::api::SetStarted();  // DHUB-220: serving was decided at kPostLoad; now the calls do their work
        g_initialised = true;
        {
            // one line to check a playthrough's set-up against
            const auto& config = dovah::CombatCapture::GetSingleton().GetConfig();
            const auto font = dovah::core::LabelFont(config.language);
            SKSE::log::info(
                "DovahDamage: ready: damage hook {}, numbers {}, arrow locations {}, hit marker {}, language {} (labels in {}), translations {}, tab {}",
                dovah::ActorDamageHook::Installed ? "installed" : "not installed", g_numbers ? "shown" : "off (DamageNumbers=false)",
                dovah::ArrowImpactHook::Installed ? "on" : "off", config.showHitMarker ? "on" : "off", dovah::core::LanguageCode(config.language),
                font.empty() ? "the game's font" : font, dovah::core::CatalogueLoaded() ? "loaded" : "damaged", dovah::hub::State());
        }
    }

    void OnPreLoadGame()
    {
        if (!g_initialised) return;
        dovah::CombatCapture::GetSingleton().Reset();
        dovah::Renderer::GetSingleton().RequestClear();
        dovah::api::Reset();
    }

    void OnNewGame()
    {
        if (!g_initialised) return;
        OnPreLoadGame();
        dovah::hub::Retry("new game");
        dovah::selftest::OnGameLoaded();
    }

    void OnPostLoadGame()
    {
        if (!g_initialised) return;
        dovah::CombatCapture::GetSingleton().Reset();
        dovah::api::Reset();
        dovah::Renderer::GetSingleton().RequestClear();
        ShowOverlay();
        dovah::hub::Retry("save loaded");
        dovah::selftest::OnGameLoaded();
    }
}
