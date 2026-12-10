#include "pch.h"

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

namespace
{
    constexpr std::string_view kName = "DovahDamage";
    constexpr REL::Version kVersion{ DOVAH_DAMAGE_VERSION_MAJOR,
                                     DOVAH_DAMAGE_VERSION_MINOR,
                                     DOVAH_DAMAGE_VERSION_PATCH,
                                     0 };
    constexpr REL::Version kSupportedRuntime{ 1, 6, 1170, 0 };

    dovah::HitEventSink g_hitSink;
    bool g_initialised = false;

    // under MO2 this lands in Overwrite, so updates never clobber it
    void WriteDefaultIni(const std::filesystem::path& path)
    {
        std::error_code ec;
        if (std::filesystem::exists(path, ec)) return;
        std::filesystem::create_directories(path.parent_path(), ec);
        std::ofstream file(path, std::ios::binary);
        if (!file || !(file << dovah::kDefaultIni)) {
            SKSE::log::warn("DovahDamage: could not write default INI to {}", path.string());
            return;
        }
        SKSE::log::info("DovahDamage: wrote default INI to {}", path.string());
    }

    [[nodiscard]] std::filesystem::path IniPath()
    {
        return std::filesystem::current_path() / "Data" / "SKSE" / "Plugins" / "DovahDamage.ini";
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
        const auto path = IniPath();
        WriteDefaultIni(path);
        WriteBackLanguageCode(path);
        auto config = dovah::core::Config::Load(path, &diagnostics);
        if (!diagnostics.empty()) {
            if (config.Validate()) {
                SKSE::log::info("DovahDamage: {}", diagnostics);
            } else {
                SKSE::log::warn("DovahDamage: {} (defaults used for those keys)", diagnostics);
                config = config.Sanitised();
            }
        }
        dovah::CombatCapture::GetSingleton().Initialise(config);
        SKSE::log::info("DovahDamage: configuration loaded from {}", path.string());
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
                dovah::game_thread::Run("showing the overlay", [] { dovah::DamageMenu::Show(); });
            }
            return RE::BSEventNotifyControl::kContinue;
        }
    } g_menuResetSink;

    void OnMessage(SKSE::MessagingInterface::Message* message)
    {
        if (!message) return;
        switch (message->type) {
        case SKSE::MessagingInterface::kPostLoad:
            // every plugin is loaded by now, DovahHub's pump included
            dovah::game_thread::Install();
            break;
        case SKSE::MessagingInterface::kDataLoaded:
            if (g_initialised) return;
            SKSE::log::info("DovahDamage: kDataLoaded on thread {}; game thread {} ({})", dovah::game_thread::Current(),
                            dovah::game_thread::Id(),
                            dovah::game_thread::Pumping() ? "the frame update's, 0 until the first frame" : "RE::Main's, no pump");
            LoadConfiguration();
            if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) {
                events->AddEventSink<RE::TESHitEvent>(&g_hitSink);
            }
            if (auto* ui = RE::UI::GetSingleton()) {
                ui->AddEventSink<RE::MenuOpenCloseEvent>(&g_menuResetSink);
            }
            // menus belong to the game thread, and some loaders send kDataLoaded from another one
            dovah::game_thread::Run("the overlay menu registration", [] { dovah::DamageMenu::Register(); });
            // every spell, enchantment, scroll, poison and weapon, classified once from the records
            dovah::game_thread::Run("building the element table", [] { dovah::elements::Build(); });
            dovah::ActorDamageHook::Install();
            {
                const auto& config = dovah::CombatCapture::GetSingleton().GetConfig();
                // DDA-33: whatever bEnabled says, so turning DovahDamage on later from DovahHub brings the locations
                // back; the hit path checks bEnabled itself
                dovah::ArrowImpactHook::Install(config.showLocationLabels, config.arrowImpactProbe);
            }
            dovah::hub::Register(IniPath());
            // the overlay's numbers are worked out on the game thread each frame from here on
            dovah::Renderer::GetSingleton().Start();
            g_initialised = true;
            {
                // one line to check a playthrough's set-up against
                const auto& config = dovah::CombatCapture::GetSingleton().GetConfig();
                const auto font = dovah::core::LabelFont(config.language);
                SKSE::log::info(
                    "DovahDamage: ready: damage hook {}, arrow locations {}, hit marker {}, language {} (labels in {}), translations {}, DovahHub {}",
                    dovah::ActorDamageHook::Installed ? "installed" : "not installed", dovah::ArrowImpactHook::Installed ? "on" : "off",
                    config.showHitMarker ? "on" : "off", dovah::core::LanguageCode(config.language), font.empty() ? "the game's font" : font,
                    dovah::core::CatalogueLoaded() ? "loaded" : "damaged", dovah::hub::State());
            }
            break;
        case SKSE::MessagingInterface::kPreLoadGame:
        case SKSE::MessagingInterface::kNewGame:
            dovah::CombatCapture::GetSingleton().Reset();
            dovah::Renderer::GetSingleton().RequestClear();
            dovah::api::Reset();
            if (message->type == SKSE::MessagingInterface::kNewGame) {
                dovah::hub::Retry("new game");
                dovah::selftest::OnGameLoaded();
            }
            break;
        case SKSE::MessagingInterface::kPostLoadGame:
            dovah::CombatCapture::GetSingleton().Reset();
            dovah::api::Reset();
            dovah::Renderer::GetSingleton().RequestClear();
            dovah::game_thread::Run("showing the overlay", [] { dovah::DamageMenu::Show(); });
            dovah::hub::Retry("save loaded");
            dovah::selftest::OnGameLoaded();
            break;
        default:
            break;
        }
    }

    // SKSE::Init in this CommonLib doesn't set up a log file
    void InitialiseLog()
    {
        const auto directory = SKSE::log::log_directory();
        if (!directory) return;
        const auto path = *directory / std::format("{}.log", kName);
        auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(path.string(), true);
        auto log = std::make_shared<spdlog::logger>("global", std::move(sink));
        log->set_level(spdlog::level::info);
        log->flush_on(spdlog::level::info);
        spdlog::set_default_logger(std::move(log));
        spdlog::set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%l] [tid %t] %v");
    }

    constexpr SKSE::PluginDeclaration MakePluginDeclaration()
    {
        return SKSE::PluginDeclaration({
            SKSE::PluginDeclaration::VersionNumber(kVersion),
            SKSE::PluginDeclaration::String<256>(kName),
            SKSE::PluginDeclaration::String<256>("KezC7"),
            SKSE::PluginDeclaration::String<252>(),
            SKSE::StructCompatibility::Independent,
            SKSE::PluginDeclaration::RuntimeCompatibility(kSupportedRuntime),
            SKSE::PluginDeclaration::VersionNumber(0)
        });
    }
}

extern "C" [[maybe_unused]] __declspec(dllexport) constinit SKSE::PluginDeclaration SKSEPlugin_Version = MakePluginDeclaration();

extern "C" __declspec(dllexport) bool SKSEAPI SKSEPlugin_Query(const SKSE::QueryInterface* skse, SKSE::PluginInfo* info)
{
    if (!skse || !info || skse->IsEditor()) return false;
    info->infoVersion = SKSE::PluginInfo::kVersion;
    info->name = kName.data();
    info->version = kVersion.pack();
    return skse->RuntimeVersion() == kSupportedRuntime;
}

extern "C" __declspec(dllexport) bool SKSEAPI SKSEPlugin_Load(const SKSE::LoadInterface* skse)
{
    if (!skse || skse->IsEditor() || skse->RuntimeVersion() != kSupportedRuntime) return false;
    SKSE::Init(skse);
    InitialiseLog();
    SKSE::log::info("DovahDamage {} loading on Skyrim {}", kVersion.string(), skse->RuntimeVersion().string());
    const auto* messaging = SKSE::GetMessagingInterface();
    if (!messaging || !messaging->RegisterListener(OnMessage)) {
        SKSE::log::error("DovahDamage: SKSE messaging registration failed");
        return false;
    }
    dovah::fights::InstallSerialization();
    return true;
}
