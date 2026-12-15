#include "HubLink.h"

#include "GameThread.h"
#include "Hub.h"
#include "SelfTest.h"
#include "Settings.h"
#include "features/menu/core/Json.h"
#include "features/menu/core/Keys.h"
#include "MenuVersion.h"

#include "api/DovahHub_API.h"

namespace DovahMenu::HubLink
{
    namespace
    {
        namespace DH = DOVAHHUB_API;
        using DovahMenu::Core::Json;
        namespace Keys = DovahMenu::Core::Keys;

        const DH::DovahHubApi1* g_hub = nullptr;
        bool g_selfTest = false;      // DovahHub 0.98.0+ runs DovahMenu's self-test from its Diagnostics
        bool g_reopenHub = false;     // a hosted run closed DovahHub: open its Settings tab again at the end
        DH::ModuleId g_module = 0;
        std::string g_reply;  // the host copies a reply before onRequest returns

        // Keys offered for DovahMenu. PageUp (Magelight's own toggle) and Escape are never offered.
        constexpr const char* kHubKeys[] = {
            "Home", "End", "Insert", "Delete", "PageDown", "Grave",
            "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12",
            "Numpad0", "NumpadPeriod", "NumpadEnter",
        };

        std::string SchemaJson()
        {
            const auto& values = Settings::Get();
            const std::string current = Keys::ToName(values.hotkey);
            Json::Array keys;
            bool listed = false;
            for (const char* name : kHubKeys) {
                const auto code = Keys::FromName(name);
                if (!code || *code == Keys::kPageUp || *code == Keys::kEscape) {
                    continue;
                }
                listed = listed || *code == values.hotkey;
                keys.emplace_back(Json::Object{ { "value", Keys::ToName(*code) }, { "label", Keys::ToName(*code) } });
            }
            if (!listed) {
                keys.insert(keys.begin(), Json(Json::Object{ { "value", current }, { "label", current } }));  // set by hand in the INI
            }
            Json::Array combos;
            combos.emplace_back(Json::Object{ { "value", "LB+X" }, { "label", "LB + X" } });  // DHUB-253: the default
            combos.emplace_back(Json::Object{ { "value", "Back+Start" }, { "label", "Back + Start" } });
            combos.emplace_back(Json::Object{ { "value", "Back+Y" }, { "label", "Back + Y" } });
            combos.emplace_back(Json::Object{ { "value", "Off" }, { "label", Settings::Text("off") } });

            // DHUB-253: Chronicle's pad opener can be LB+X too; DovahHub doesn't refuse it (it is Chronicle's setting) but says so.
            std::string comboNote = Settings::Text("settings.controllerNote");
            if (values.chronicleLbX && values.controllerCombo == "LB+X") {
                comboNote += " " + Settings::Text("settings.chronicleClash");
            }

            Json::Array settings;
            settings.emplace_back(Json::Object{ { "key", "hotkey" }, { "label", Settings::Text("settings.hotkey") }, { "type", "choice" },
                                                { "options", std::move(keys) }, { "value", current }, { "note", Settings::Text("settings.keyNote") } });
            settings.emplace_back(Json::Object{ { "key", "controllerCombo" }, { "label", Settings::Text("settings.controller") }, { "type", "choice" },
                                                { "options", std::move(combos) }, { "value", values.controllerCombo },
                                                { "note", std::move(comboNote) } });
            return Json(Json::Object{ { "title", "DovahMenu" }, { "settings", std::move(settings) } }).dump();
        }

        // The "settings" request carries DovahHub's language (0.95.17+) and comes again when it changes.
        void FollowLanguage(const char* a_json)
        {
            const auto request = Json::Parse(a_json ? a_json : "");
            if (!request || !request->isObject() || request->text("language").empty()) {
                return;
            }
            if (Settings::SetLanguage(request->text("language"))) {
                // Not from inside DovahHub's request: at the next frame.
                GameThread::Queue("following DovahHub's language", [] {
                    Hub::Refresh();
                    Refresh();
                });
            }
        }

        // DovahHub's Diagnostics > Run self-test, on the game thread. runJson: {"runId", "lang", "host", "hubOpen"}.
        // DovahMenu needs Magelight's UI mode for itself and the mods it opens, so it closes DovahHub for its turn
        // and opens DovahHub's Settings tab again at the end (DHUB-74).
        void OnSelfTest(const char* a_runJson, void*)
        {
            const auto run = Json::Parse(a_runJson ? a_runJson : "");
            const bool object = run && run->isObject();
            const std::string runId = object ? run->text("runId") : std::string();
            const bool hubOpen = object && run->has("hubOpen") ? (*run)["hubOpen"].asBool(true) : true;
            GameThread::Run("DovahHub's self-test", [runId, hubOpen] {
                if (!SelfTest::Start(runId.empty() ? "DovahHub's Diagnostics" : "DovahHub's Diagnostics, run " + runId, true)) {
                    // Already running (from the INI): say so and end DovahHub's wait for this module.
                    ReportSelfTestStep(R"({"step":"start","result":"fail","detail":"a DovahMenu self-test was already running"})");
                    FinishSelfTest();
                    return;
                }
                g_reopenHub = false;
                if (hubOpen && g_hub && DH::Has095(g_hub) && g_hub->Close) {
                    const auto result = g_hub->Close();
                    g_reopenHub = result == DH::Result::Ok;
                    logger::info("DovahMenu: self-test: closing DovahHub for DovahMenu's turn ({})", static_cast<int>(result));
                }
            });
        }

        const char* OnRequest(const char* a_request, const char* a_json, void*)
        {
            const std::string_view request = a_request ? a_request : "";
            GameThread::Check("a DovahHub settings request");  // DovahHub 0.97.2+ calls on the game thread
            if (request == "settings") {
                FollowLanguage(a_json);
                g_reply = Settings::Snapshot().dump();
            } else if (request == "setting") {
                const auto parsed = Json::Parse(a_json ? a_json : "{}");
                g_reply = parsed && parsed->isObject() ? Settings::Apply(parsed->text("key"), (*parsed)["value"]).dump() :
                                                         Json(Json::Object{ { "ok", false }, { "error", Settings::Text("error.value") } }).dump();
            } else {
                return nullptr;
            }
            return g_reply.c_str();
        }
    }

    void Connect()
    {
        const auto* hub = DH::RequestApi();
        if (!hub) {
            logger::info("DovahMenu: DovahHub is not installed; settings stay in DovahHub-Menu.ini and the language follows the game");
            return;
        }
        if (DH::HasLanguage(hub) && hub->GetLanguage) {
            if (const char* language = hub->GetLanguage(); language && Settings::SetLanguage(language)) {
                Hub::Refresh();
            }
        }
        DH::ModuleDesc desc{};
        desc.size = sizeof(desc);
        desc.id = "dovahmenu";
        desc.tab = nullptr;
        desc.group = nullptr;
        desc.pageDir = nullptr;
        desc.version = DOVAHMENU_VERSION_STRING;
        desc.onRequest = &OnRequest;
        desc.onEvent = nullptr;
        desc.user = nullptr;
        desc.menuRow = false;  // DovahMenu must not list itself
        DH::ModuleId module = 0;
        if (const auto result = hub->RegisterModule(&desc, &module); result != DH::Result::Ok || !module) {
            logger::warn("DovahMenu: DovahHub {} refused the dovahmenu module ({})", hub->hostVersion ? hub->hostVersion : "?", static_cast<int>(result));
            return;
        }
        g_hub = hub;
        g_module = module;
        if (DH::HasSelfTest(hub)) {
            if (const auto result = hub->RegisterSelfTest(module, &OnSelfTest, nullptr); result == DH::Result::Ok) {
                g_selfTest = true;
                logger::info("DovahMenu: the self-test is in DovahHub's Diagnostics (Run self-test)");
            } else {
                logger::warn("DovahMenu: DovahHub refused the self-test ({})", static_cast<int>(result));
            }
        } else {
            logger::info("DovahMenu: DovahHub {} has no self-test runner (0.98.0+); [Debug] SelfTest in DovahHub-Menu.ini still runs it",
                         hub->hostVersion ? hub->hostVersion : "?");
        }
        const std::string schema = SchemaJson();
        if (const auto result = hub->AddSettings(module, schema.c_str()); result != DH::Result::Ok) {
            logger::warn("DovahMenu: DovahHub refused DovahMenu's settings ({})", static_cast<int>(result));
            return;
        }
        logger::info("DovahMenu: settings are on DovahHub {}'s Settings tab; the language follows DovahHub", hub->hostVersion ? hub->hostVersion : "?");
    }

    void ReportSelfTestStep(const std::string& a_stepJson)
    {
        if (g_selfTest && g_module && g_hub->ReportSelfTestStep(g_module, a_stepJson.c_str()) != DH::Result::Ok) {
            logger::warn("DovahMenu: DovahHub refused a self-test step");
        }
    }

    void FinishSelfTest()
    {
        if (g_reopenHub && g_hub && g_hub->OpenTab) {
            // Back to DovahHub's Settings tab, where Diagnostics shows the run.
            g_reopenHub = false;
            const auto result = g_hub->OpenTab("settings");
            logger::info("DovahMenu: self-test: opening DovahHub's Settings tab again ({})", static_cast<int>(result));
        }
        if (g_selfTest && g_module && g_hub->FinishSelfTest(g_module) != DH::Result::Ok) {
            logger::warn("DovahMenu: DovahHub refused the end of the self-test");
        }
    }

    void Refresh()
    {
        if (g_hub && g_module) {
            const auto schema = SchemaJson();
            if (g_hub->AddSettings(g_module, schema.c_str()) != DH::Result::Ok) {
                logger::warn("DovahMenu: could not refresh DovahHub settings labels");
            }
        }
    }
}
