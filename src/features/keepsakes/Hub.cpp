#include "pch.h"
#include "Plugin.h"
#include "features/heraldry/core/PathText.h"

#include "Hub.h"
#include "GameThread.h"

#include <chrono>
#include <map>
#include <thread>

#include "core/HubLink.h"
#include "core/Json.h"
#include "core/Localization.h"
#include "core/Requests.h"
#include "Records.h"
#include "Saves.h"
#include "Util.h"

// DHUB-217: DovahHub's own table, in-process (ModuleHost.cpp)
extern "C" __declspec(dllexport) const void* DovahHub_RequestApi(std::uint32_t a_version);

namespace keepsakes::hub
{
    namespace
    {
        std::mutex g_lock;  // g_settings
        Settings   g_settings;

        const DOVAHHUB_API::DovahHubApi1* g_hub = nullptr;
        DOVAHHUB_API::ModuleId            g_module = 0;
        hublink::Link                     g_link;  // DKS-30: what Install found, for Available() and the log
        std::string                       g_reply;  // the last reply, alive until the host copies it (game thread)
        std::vector<std::function<void(const Settings&, const Settings&)>> g_settingsListeners;  // game thread
        std::map<std::string, std::function<json::Value()>, std::less<>>   g_items;              // a page's rows
        std::map<std::string, std::function<void(json::Value&)>, std::less<>> g_extras;          // DKS-55: and more of its data
        std::map<std::string, std::function<std::optional<std::string>(const json::Value&)>, std::less<>> g_requests;  // features' own
        struct Section
        {
            std::string                                     title;
            std::function<json::Value(const json::Value&)> rows;
        };
        std::map<std::string, Section, std::less<>> g_sections;  // tab -> our block on it

        // our blocks on DovahHub's tabs, titled in the shown language. "people" needs DovahHub 0.97
        void ShowSections(const Settings& a_settings)
        {
            if (!g_hub || !g_module || !DOVAHHUB_API::Has095(g_hub)) return;
            for (const auto& [tab, section] : g_sections) {
                if (tab == "people" && !DOVAHHUB_API::HasKeepsakes(g_hub)) continue;
                const auto result = g_hub->AddSection(g_module, tab.c_str(), std::string(Translate(section.title, a_settings.Effective())).c_str());
                if (result != DOVAHHUB_API::Result::Ok) logger::warn("DovahHub refused our section on {} ({})", tab, static_cast<int>(result));
            }
        }

        // DHUB-217: DovahHub-Keepsakes.ini beside DovahHub.ini (FeatureHost copies DovahHubKeepsakes.ini there once)
        std::filesystem::path g_iniPath;
        std::filesystem::path IniPath() { return g_iniPath; }

        bool WriteIni(const Settings& a_settings)
        {
            const auto path = IniPath();
            std::error_code ec;
            std::filesystem::create_directories(path.parent_path(), ec);
            std::ofstream out(path, std::ios::binary | std::ios::trunc);
            if (!out || !(out << a_settings.ToIni())) {
                logger::warn("Settings: could not write {}", ::dovah::PathText(path));
                return false;
            }
            return true;
        }

        void ShowSettings(const Settings& a_settings)
        {
            if (!g_hub || !g_module) return;
            const auto result = g_hub->AddSettings(g_module, SettingsSchema(a_settings).c_str());
            if (result != DOVAHHUB_API::Result::Ok) logger::warn("Settings: DovahHub refused the schema ({})", static_cast<int>(result));
        }

        void Store(const Settings& a_settings, bool a_schemaChanged)
        {
            {
                std::scoped_lock lock(g_lock);
                g_settings = a_settings;
            }
            WriteIni(a_settings);
            if (a_schemaChanged) {
                ShowSettings(a_settings);                         // the labels follow the language
                ShowSections(a_settings);
                records::ApplyNames(a_settings.Effective());      // and so do our forms' names
            }
            Refresh();
        }

        // {"language":"de","features":{"trophies":true,...},"trophies":{"items":[]},"posters":{...},"letters":{...}}
        std::string State()
        {
            const auto s = Current();
            auto       features = json::Value::Obj();
            features.Set("trophies", json::Value::Boolean(s.trophies));
            features.Set("posters", json::Value::Boolean(s.posters));
            features.Set("letters", json::Value::Boolean(s.letters));
            features.Set("walls", json::Value::Boolean(s.trophies || s.letters));  // DKS-62, DKS-63: portraits and charters
            auto v = json::Value::Obj();
            v.Set("language", json::Value::Str(s.Effective()));
            v.Set("features", std::move(features));
            for (const char* page : { "trophies", "posters", "letters", "walls" }) {
                auto       list = json::Value::Obj();
                const auto it = g_items.find(page);
                list.Set("items", it != g_items.end() ? it->second() : json::Value::Arr());
                if (const auto extra = g_extras.find(page); extra != g_extras.end()) extra->second(list);
                v.Set(page, std::move(list));
            }
            return v.Dump();
        }

        const char* Reply(std::string a_text)
        {
            g_reply = std::move(a_text);
            return g_reply.c_str();
        }

        const char* OnRequest(const char* a_request, const char* a_json, void*)
        {
            const std::string_view request = a_request ? a_request : "";
            const auto             payload = json::Parse(a_json ? a_json : "{}").value_or(json::Value::Obj());
            if (request == "settings" || request == "section" || request == "setting" || request == "action") {
                auto s = Current();
                if (NoteHubLanguage(s, payload)) {
                    logger::info("Language: DovahHub's is {} (showing {})", s.lastHubLanguage, s.Effective());
                    Store(s, true);
                }
            }
            if (request == "settings") return Reply(SettingsValues(Current()));
            if (request == "setting") {
                const auto before = Current();
                const auto after = ApplySetting(before, payload);
                if (!after) {
                    logger::warn("Settings: ignored {}", a_json ? a_json : "");
                    return Reply("{}");
                }
                logger::info("Settings: {} set; posters {}, trophies {}, letters {}, language {}", payload["key"].AsString(), after->posters ? "on" : "off",
                    after->trophies ? "on" : "off", after->letters ? "on" : "off", after->language);
                Store(*after, after->Effective() != before.Effective());
                for (const auto& listener : g_settingsListeners) listener(before, *after);
                return Reply("{}");
            }
            if (request == "state") return Reply(State());
            if (request == "section") {
                const auto tab = payload["tab"].IsString() ? payload["tab"].AsString() : "";
                const auto it = g_sections.find(tab);
                return Reply(it != g_sections.end() ? it->second.rows(payload).Dump() : "[]");
            }
            if (const auto it = g_requests.find(request); it != g_requests.end()) {
                if (auto reply = it->second(payload)) return Reply(std::move(*reply));
                return Reply("{}");
            }
            return nullptr;
        }

        void OnEvent(const char* a_event, void*)
        {
            if (a_event && std::string_view(a_event) == "tabShown") logger::info("Tab shown");
        }
    }

    void SetIniPath(const std::filesystem::path& a_path) { g_iniPath = a_path; }

    void LoadSettings()
    {
        const auto  path = IniPath();
        std::string text;
        if (std::ifstream in(path, std::ios::binary); in) text.assign(std::istreambuf_iterator<char>(in), {});
        const bool first = text.empty();
        auto       settings = Settings::FromIni(text);
        if (settings.ToIni() != text && WriteIni(settings)) logger::info("Settings: {} {}", first ? "wrote a new" : "brought up to date", ::dovah::PathText(path));
        logger::info("Settings: posters {}, trophies {}, letters {}; language {}", settings.posters ? "on" : "off", settings.trophies ? "on" : "off",
            settings.letters ? "on" : "off", settings.language);
        std::scoped_lock lock(g_lock);
        g_settings = std::move(settings);
    }

    void Install()
    {
        saves::OnLoaded(Refresh);  // after every feature's own: the page asks for this save's rows
        // DKS-30: without DovahHub (or with one that refused the module) Keepsakes still loads and keeps what needs no
        // screen, says so in the log now, and once in the game, a few seconds after the first save of the session loads
        saves::OnLoaded([] {
            // DKS-52: once told, no more waits; a load during the wait drops it (After keeps to the save it was handed in
            // for), and the next load's tries
            static std::atomic<bool> shown{ false };
            if (Available() || shown) return;
            gamethread::After(std::chrono::seconds(5), "DovahHub absent notice", [] {
                static hublink::Once told;
                if (Available() || !told.Take()) return;
                shown = true;
                util::Notify(hublink::kAbsentNotice);
                logger::info("DovahHub: told the player once that the Keepsakes tab, writing letters and mounting trophies need DovahHub");
            });
        });
        g_hub = static_cast<const DOVAHHUB_API::DovahHubApi1*>(DovahHub_RequestApi(DOVAHHUB_API::kApiVersion1));
        if (!g_hub) {
            g_link = {};
            logger::warn("{}", hublink::AbsentLog(g_link));
            return;
        }
        DOVAHHUB_API::ModuleDesc desc{};
        desc.size = sizeof(desc);
        desc.id = "keepsakes";
        desc.tab = "DovahHub Keepsakes";  // DovahHub lists module tabs under Integrations by mod name
        desc.pageDir = "modules/keepsakes/";
        static const std::string version = std::format("{}.{}.{}", DOVAH_KEEPSAKES_VERSION_MAJOR, DOVAH_KEEPSAKES_VERSION_MINOR, DOVAH_KEEPSAKES_VERSION_PATCH);
        desc.version = version.c_str();
        desc.onRequest = &OnRequest;
        desc.onEvent = &OnEvent;
        desc.menuRow = true;  // no DovahMenu entry of our own
        const auto result = g_hub->RegisterModule(&desc, &g_module);
        if (result != DOVAHHUB_API::Result::Ok) g_module = 0;
        g_link = { true, g_module != 0, g_hub->hostVersionNumber };
        logger::info("DovahHub {} ({}): Keepsakes tab {}", g_hub->hostVersion, g_hub->host, g_module ? "registered" : "refused");
        if (!g_module) logger::warn("{} ({})", hublink::AbsentLog(g_link), static_cast<int>(result));
        ShowSettings(Current());
        ShowSections(Current());
        logger::info("DovahHub: keepsakes API calls {}", g_hub->hostVersionNumber >= 9700 ? "available" : "not served (DovahHub before 0.97.0)");
    }

    void ClearSelfTestFlag()
    {
        auto s = Current();
        if (!s.selfTest) return;
        s.selfTest = false;
        Store(s, false);
        logger::info("Settings: [Debug] bSelfTest set back to 0 after its run");
    }

    Settings Current()
    {
        std::scoped_lock lock(g_lock);
        return g_settings;
    }

    void OnSection(std::string_view a_tab, std::string_view a_title, std::function<json::Value(const json::Value&)> a_rows)
    {
        g_sections[std::string(a_tab)] = { std::string(a_title), std::move(a_rows) };
    }

    void SetItems(std::string_view a_page, std::function<json::Value()> a_items) { g_items[std::string(a_page)] = std::move(a_items); }
    void SetPageExtras(std::string_view a_page, std::function<void(json::Value&)> a_add) { g_extras[std::string(a_page)] = std::move(a_add); }

    void OnRequest(std::string_view a_request, std::function<std::optional<std::string>(const json::Value&)> a_handler)
    {
        g_requests[std::string(a_request)] = std::move(a_handler);
    }

    bool Available() { return hublink::Available(g_link); }

    void Open(std::string_view a_page, std::string_view a_item)
    {
        if (!g_hub || !g_module) {
            // DKS-30: the player read a poster keepsake or activated a trophy: say why nothing opens
            logger::info("Tab: {} {} would open in DovahHub, which isn't running for Keepsakes", a_page, a_item);
            if (gamethread::On()) util::Notify(hublink::kOpensInHub);
            else gamethread::Run("needs DovahHub", [] { util::Notify(hublink::kOpensInHub); });
            return;
        }
        // OpenTab is game thread only (DKS-16)
        if (!gamethread::On()) {
            gamethread::Run("open tab", [page = std::string(a_page), item = std::string(a_item)] { Open(page, item); });
            return;
        }
        const auto result = g_hub->OpenTab("keepsakes");
        auto       open = json::Value::Obj();
        open.Set("page", json::Value::Str(std::string(a_page)));
        open.Set("item", json::Value::Str(std::string(a_item)));
        auto message = json::Value::Obj();
        message.Set("open", std::move(open));
        message.Set("refresh", json::Value::Boolean(true));
        g_hub->PushJson(g_module, message.Dump().c_str());
        logger::info("Tab: opened on {} {} ({})", a_page, a_item, static_cast<int>(result));
    }

    void OnSettingsChanged(std::function<void(const Settings&, const Settings&)> a_listener) { g_settingsListeners.push_back(std::move(a_listener)); }

    const DOVAHHUB_API::DovahHubApi1* Api() { return g_hub; }
    DOVAHHUB_API::ModuleId            Module() { return g_module; }

    void Refresh()
    {
        if (g_hub && g_module) g_hub->PushJson(g_module, R"({"refresh":true})");
    }

    void ForgetSave()
    {
        if (g_hub && g_module) g_hub->PushJson(g_module, R"({"reset":true})");
    }
}
