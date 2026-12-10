#include "pch.h"
#include "Hub.h"

#include "Api.h"
#include "CombatCapture.h"
#include "FightLog.h"
#include "GameThread.h"
#include "Renderer.h"
#include "SelfTest.h"
#include "core/HubSettings.h"
#include "core/IniFile.h"
#include "core/Localization.h"
#include "api/DovahHub_API.h"
#include "third_party/nlohmann/json.hpp"

#include "DefaultIni.h"

#include <optional>

// DHUB-213: DovahHub's own export (src/ModuleHost.cpp), called in-process instead of found by DLL name
extern "C" __declspec(dllexport) const void* DovahHub_RequestApi(std::uint32_t a_version);

#define DOVAH_STRINGIFY2(x) #x
#define DOVAH_STRINGIFY(x) DOVAH_STRINGIFY2(x)

namespace dovah::hub
{
    namespace
    {
        const DOVAHHUB_API::DovahHubApi1* g_hub = nullptr;
        DOVAHHUB_API::ModuleId g_module = 0;
        std::filesystem::path g_iniPath;
        std::uint32_t g_attempts = 0;
        // The host copies it before OnRequest returns. One per calling thread (DDA-28): a DovahHub before 0.97.2
        // may call from another thread while the game thread is in here too.
        thread_local std::string t_reply;
        // The settings as chosen: the running config, plus what only applies after a restart (the
        // queue keeps its startup size), so the page shows what the INI now says. Behind g_chosenLock (DDA-28):
        // OnRequest may come from another thread on an older DovahHub, and ClearSelfTestFlag runs on the game thread.
        std::mutex g_chosenLock;
        std::optional<core::Config> g_chosen;

        // g_chosenLock held
        [[nodiscard]] core::Config Chosen()
        {
            if (!g_chosen) g_chosen = CombatCapture::GetSingleton().GetConfig();
            return *g_chosen;
        }

        // DDA-28: DovahHub_API.h forbids calling the host from inside onRequest, so a new language's settings
        // words and the tab's nudge to ask again go out at the next frame
        void RelabelNextFrame()
        {
            game_thread::Next("DovahHub's settings in the new language", [] {
                if (!g_hub || !g_module) return;
                core::Config config;
                {
                    std::scoped_lock lock(g_chosenLock);
                    config = Chosen();
                }
                g_hub->AddSettings(g_module, core::HubSettingsSchema(config).c_str());
                // and the tab's: damage.js asks for a new snapshot
                const auto push = nlohmann::json{ { "language", std::string(core::LanguageCode(config.language)) } }.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
                g_hub->PushJson(g_module, push.c_str());
            });
        }

        [[nodiscard]] bool WriteSetting(const core::HubSettingChange& change)
        {
            std::string text;
            {
                std::ifstream file(g_iniPath, std::ios::binary);
                if (file) {
                    text.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
                } else {
                    text = kDefaultIni;
                }
            }
            const auto updated = core::SetIniValue(text, change.section, change.key, change.iniValue);
            std::ofstream file(g_iniPath, std::ios::binary | std::ios::trunc);
            return file && (file << updated) && file.flush();
        }

        const char* OnRequest(const char* request, const char* json, void*)
        {
            if (!request) return nullptr;
            // DovahHub 0.97.2 and later call on the game thread. Older ones may not: nothing here
            // touches a game object, and what it reads is behind a lock.
            if (!game_thread::OnIt()) game_thread::WarnOff("a DovahHub request");
            const std::string_view name(request);
            auto& capture = CombatCapture::GetSingleton();
            if (name == "snapshot") {
                t_reply = core::LocalizeSnapshot(fights::SnapshotJson(api::SessionTotals()), capture.GetConfig().language);
                return t_reply.c_str();
            }
            if (name == "settings") {
                std::scoped_lock lock(g_chosenLock);
                t_reply = core::HubSettingsValues(Chosen());
                return t_reply.c_str();
            }
            // DDA-43: the per-race records, most kills first, for the Foes page
            if (name == "races") {
                t_reply = nlohmann::json{ { "races", nlohmann::json::parse(fights::RacesJson(128), nullptr, false) } }.dump(
                    -1, ' ', false, nlohmann::json::error_handler_t::replace);
                return t_reply.c_str();
            }
            // DDA-43: Reset to defaults, after the page has asked; the language stays. DDA-47: a style preset.
            // Both set many settings at once, each checked and saved as a single change is.
            if (name == "reset" || name == "preset") {
                std::scoped_lock lock(g_chosenLock);
                auto config = Chosen();
                const auto before = config;
                std::string preset;
                if (name == "preset") {
                    const auto body = nlohmann::json::parse(json ? json : "{}", nullptr, false);
                    if (body.is_object() && body.contains("name") && body["name"].is_string()) preset = body["name"].get<std::string>();
                    if (std::ranges::find(core::PresetNames(), preset) == core::PresetNames().end()) {
                        t_reply = nlohmann::json{ { "error", "unknown preset" } }.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
                        return t_reply.c_str();
                    }
                }
                const auto changes = preset.empty() ? core::ResetToDefaults(config) : core::ApplyPreset(preset, config);
                const auto why = preset.empty() ? std::string("Reset to defaults") : "the " + preset + " style";
                g_chosen = config;
                capture.ApplyConfig(config);
                bool saved = true;
                for (const auto& change : changes) {
                    const bool written = WriteSetting(change);
                    saved = saved && written;
                    SKSE::log::info("DovahDamage: setting {} changed from {} to {} by {}, {}", change.key, core::OptionValue(before, change.key),
                                    change.iniValue, why, written ? "saved to DovahHub-Damage.ini" : "not saved");
                }
                SKSE::log::info("DovahDamage: {} from DovahHub changed {} settings", why, changes.size());
                t_reply = nlohmann::json{ { "ok", true }, { "changed", changes.size() }, { "saved", saved } }.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
                return t_reply.c_str();
            }
            // DDA-47: Preview numbers: a sample burst at the next frame, nothing counted
            if (name == "preview") {
                RequestPreview();
                t_reply = nlohmann::json{ { "ok", true } }.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
                return t_reply.c_str();
            }
            // the page's part of the self-test: it opened and closed the Settings page
            if (name == "selftest") {
                t_reply = selftest::OnPageReport(json);
                return t_reply.c_str();
            }
            // every INI option, for the settings page on the DovahDamage tab
            if (name == "options") {
                std::scoped_lock lock(g_chosenLock);
                t_reply = core::OptionsSchema(Chosen());
                return t_reply.c_str();
            }
            if (name == "setting") {
                // one change at a time, from reading the chosen settings to saving the INI
                std::scoped_lock lock(g_chosenLock);
                auto config = Chosen();
                const auto before = config;
                core::HubSettingChange change;
                const auto error = core::ApplyHubSetting(json ? json : "{}", config, change);
                if (!error.empty()) {
                    SKSE::log::warn("DovahDamage: DovahHub setting {} refused: {}", json ? json : "", error);
                    // DDA-44: the reason for the log, its kind for the page's words
                    t_reply = nlohmann::json{ { "error", error }, { "reason", core::RefusalKind(error) } }.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
                    return t_reply.c_str();
                }
                const bool relabel = config.language != capture.GetConfig().language;
                g_chosen = config;
                capture.ApplyConfig(config);
                // the settings' own words change with the language, at the next frame
                if (relabel && g_hub && g_module) RelabelNextFrame();
                const bool saved = WriteSetting(change);
                // DDA-26: one line per saved change, with the old value and the new (team rule, 17 Nov)
                const auto old = core::OptionValue(before, change.key);
                if (saved) {
                    SKSE::log::info("DovahDamage: setting {} changed from {} to {} from DovahHub, saved to DovahHub-Damage.ini", change.key, old,
                                    change.iniValue);
                } else {
                    SKSE::log::warn("DovahDamage: setting {} changed from {} to {} from DovahHub, applied but not saved to {}", change.key, old,
                                    change.iniValue, g_iniPath.string());
                }
                t_reply = nlohmann::json{ { "ok", true }, { "saved", saved }, { "value", nlohmann::json::parse(core::OptionValue(config, change.key), nullptr, false) } }.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
                return t_reply.c_str();
            }
            return nullptr;
        }

        // DovahHub's Diagnostics > Run self-test reached DovahDamage
        void StartSelfTest(const char* runJson, void*)
        {
            try {
                selftest::StartFromHub(runJson);
            } catch (...) {
                SKSE::log::error("DovahDamage: the self-test DovahHub asked for couldn't start");
                if (g_hub && g_module) g_hub->FinishSelfTest(g_module);
            }
        }

        void TryRegister(std::string_view when)
        {
            if (!g_hub || g_module) return;
            ++g_attempts;
            DOVAHHUB_API::ModuleDesc desc{};
            desc.size = sizeof(desc);
            desc.id = "damage";
            // DHUB-213: built in, so the tab is "Damage", placed at the end of the Journey group (web/modules.js)
            desc.tab = "Damage";
            desc.pageDir = "modules/damage/";
            desc.version = DOVAH_STRINGIFY(DOVAH_DAMAGE_VERSION_MAJOR) "." DOVAH_STRINGIFY(DOVAH_DAMAGE_VERSION_MINOR) "." DOVAH_STRINGIFY(
                DOVAH_DAMAGE_VERSION_PATCH);
            desc.onRequest = &OnRequest;
            desc.onEvent = nullptr;
            // DovahDamage has no DovahMenu entry of its own
            desc.menuRow = true;
            DOVAHHUB_API::ModuleId module = 0;
            const auto result = g_hub->RegisterModule(&desc, &module);
            g_module = result == DOVAHHUB_API::Result::Ok ? module : 0;
            if (g_module) {
                const auto schema = core::HubSettingsSchema(CombatCapture::GetSingleton().GetConfig());
                const auto added = g_hub->AddSettings(g_module, schema.c_str());
                if (added != DOVAHHUB_API::Result::Ok) SKSE::log::warn("DovahDamage: DovahHub AddSettings returned {}", static_cast<int>(added));
                if (DOVAHHUB_API::HasSelfTest(g_hub)) {
                    const auto selfTest = g_hub->RegisterSelfTest(g_module, &StartSelfTest, nullptr);
                    SKSE::log::info("DovahDamage: self-test registered with DovahHub's Diagnostics (result {})", static_cast<int>(selfTest));
                }
            }
            SKSE::log::info("DovahDamage: DovahHub {} on {}, attempt {} ({}): {} (result {})", g_hub->hostVersion ? g_hub->hostVersion : "?",
                            g_hub->host ? g_hub->host : "?", g_attempts, when, g_module ? "tab and settings registered" : "not registered, trying again on the next load",
                            static_cast<int>(result));
        }
    }

    void Register(const std::filesystem::path& iniPath)
    {
        g_iniPath = iniPath;
        g_hub = static_cast<const DOVAHHUB_API::DovahHubApi1*>(DovahHub_RequestApi(DOVAHHUB_API::kApiVersion1));
        if (!g_hub) {
            SKSE::log::warn("DovahDamage: DovahHub's own API table did not answer; the tab is not registered");
            return;
        }
        TryRegister("data loaded");
    }

    void Retry(std::string_view when)
    {
        TryRegister(when);
    }

    std::string_view State()
    {
        if (!g_hub) return "not found";
        return g_module ? "registered" : "not registered yet";
    }

    bool Found() { return g_hub != nullptr; }

    bool Registered() { return g_hub && g_module; }

    bool IsOpen() { return g_hub && g_hub->IsOpen && g_hub->IsOpen(); }

    bool CanClose() { return DOVAHHUB_API::Has095(g_hub) && g_hub->Close; }

    void Close()
    {
        if (CanClose()) g_hub->Close();
    }

    int OpenTab(const char* id)
    {
        if (!g_hub || !g_hub->OpenTab) return static_cast<int>(DOVAHHUB_API::Result::HostAbsent);
        return static_cast<int>(g_hub->OpenTab(id));
    }

    void Push(const char* json)
    {
        if (g_hub && g_module) g_hub->PushJson(g_module, json);
    }

    void ReportSelfTestStep(const std::string& stepJson)
    {
        if (!DOVAHHUB_API::HasSelfTest(g_hub) || !g_module) return;
        const auto result = g_hub->ReportSelfTestStep(g_module, stepJson.c_str());
        if (result != DOVAHHUB_API::Result::Ok) SKSE::log::warn("DovahDamage: DovahHub ReportSelfTestStep returned {}", static_cast<int>(result));
    }

    void FinishSelfTest()
    {
        if (DOVAHHUB_API::HasSelfTest(g_hub) && g_module) g_hub->FinishSelfTest(g_module);
    }

    bool ClearSelfTestFlag()
    {
        std::scoped_lock lock(g_chosenLock);
        auto& capture = CombatCapture::GetSingleton();
        auto config = capture.GetConfig();
        // a DovahHub run with the flag already off leaves the INI alone
        if (!config.selfTest && !(g_chosen && g_chosen->selfTest)) return true;
        config.selfTest = false;
        capture.ApplyConfig(config);
        if (g_chosen) g_chosen->selfTest = false;
        if (g_iniPath.empty()) return false;
        return WriteSetting({ "Debug", "bSelfTest", "false" });
    }
}
