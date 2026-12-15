#include "pch.h"
#include "ModuleHost.h"

#include "Biography.h"
#include "Family.h"
#include "ApiKey.h"
#include "GameThread.h"
#include "SelfTestHost.h"
#include "TabSwitches.h"
#include "UiText.h"
#include "api/DovahMenu_API.h"
#include "features/menu/Feature.h"
#include "features/heraldry/Feature.h"
#include "features/keepsakes/Feature.h"
#include "FeatureHost.h"
#include "plugin.h"
#include "third_party/nlohmann/json.hpp"
#include "JsonRead.h"
#include "SaveLifecycle.h"
#include "WorkQueue.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <thread>

namespace DovahHub::ModuleHost
{
    namespace
    {
        using Json = nlohmann::json;
        using DOVAHHUB_API::Result;
        using Modules::Module;

        constexpr std::string_view kModuleRoutePrefix = "module-";
        constexpr std::size_t kMaxFileBytes = 1024 * 1024;
        constexpr std::size_t kMaxPageBytes = 4 * 1024 * 1024;

        std::atomic<std::uint32_t> g_gameThread{ 0 };  // the thread SKSE loaded us on, until RE::Main has one

        // Work for the game thread (module requests, DovahMenu, the page): at the next frame, from the pump.
        void Later(std::function<void()> a_work)
        {
            GameThread::Defer(std::move(a_work), g_gameThread.load());
        }
        std::atomic<bool> g_open{ false };
        std::atomic<bool> g_viewReady{ false };
        std::string g_activeRoute;  // game thread

        std::string Dump(const Json& a_json)
        {
            return a_json.dump(-1, ' ', false, Json::error_handler_t::replace);
        }

        std::string Lower(std::string_view a_text)
        {
            std::string out(a_text);
            std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return out;
        }

        const char* ResultName(Result a_result)
        {
            switch (a_result) {
            case Result::Ok: return "Ok";
            case Result::InvalidArgument: return "InvalidArgument";
            case Result::Duplicate: return "Duplicate";
            case Result::InvalidModule: return "InvalidModule";
            case Result::NotReady: return "NotReady";
            case Result::Busy: return "Busy";
            case Result::NotFound: return "NotFound";
            case Result::NoSave: return "NoSave";
            case Result::Refused: return "Refused";
            default: return "?";
            }
        }

        bool GameThreadOnly(const char* a_call)
        {
            if (OnGameThread()) {
                return true;
            }
            logger::warn("DovahHub: module API {} was called off the game thread; refused (NotReady)", a_call);
            return false;
        }

        std::optional<Module> ModuleOfRoute(std::string_view a_route)
        {
            if (!a_route.starts_with(kModuleRoutePrefix)) {
                return std::nullopt;
            }
            return Modules::Modules().Find(a_route.substr(kModuleRoutePrefix.size()));
        }

        // Callbacks run outside the registry's lock (List() and Find() return copies), on the game thread:
        // from here when this is it, otherwise from a UI task on it.
        void Fire(const Module& a_module, const char* a_event)
        {
            if (!a_module.onEvent) {
                return;
            }
            // DHUB-159: only if it's still registered when the event runs, and held while it runs.
            GameThread::Run([handle = a_module.handle, onEvent = a_module.onEvent, user = a_module.user, event = std::string(a_event)]() {
                const Modules::Registry::Call call{ Modules::Modules(), handle };
                if (call) onEvent(event.c_str(), user);
            }, g_gameThread.load());
        }

        void FireAll(const char* a_event)
        {
            for (const auto& module : Modules::Modules().List()) {
                Fire(module, a_event);
            }
        }

        void FireRoute(std::string_view a_route, const char* a_event)
        {
            if (const auto module = ModuleOfRoute(a_route)) {
                Fire(*module, a_event);
            }
        }

        // ---- DovahMenu --------------------------------------------------------------------------
        struct MenuEntry
        {
            DOVAHMENU_API::EntryId entry = 0;
            std::string* id = nullptr;  // handed to onOpen; freed with the entry
        };
        struct MenuState
        {
            const DOVAHMENU_API::DovahMenuApi1* api = nullptr;
            bool looked = false;
            DOVAHMENU_API::EntryId hub = 0;
            std::map<Modules::ModuleId, MenuEntry> entries;
            // DovahHub's own tabs under its row (DovahHub.<route>), as the page names them.
            std::map<std::string, MenuEntry> links;
            std::vector<std::pair<std::string, std::string>> tabs;  // route, name; in the page's order
            // In DovahHub's language once the page sends them; English until then.
            std::string hubDescription = "The people you've met, your companions, your character and your story";
            std::string tabDescription = "DovahHub, on the {0} tab";
        };
        MenuState g_menu;  // game thread

        DOVAHMENU_API::Framework MenuFramework()
        {
            const std::string_view host = Core::HostName();
            return host == "Magelight" ? DOVAHMENU_API::Framework::Magelight :
                   host == "PrismaUI"  ? DOVAHMENU_API::Framework::PrismaUI :
                                         DOVAHMENU_API::Framework::Other;
        }

        // DHUB-191: DovahMenu calls these two; a throw is logged instead of leaving into DovahMenu.
        void OpenHubFromMenu(void*)
        {
            DovahHub::Boundary::Run("opening DovahHub from DovahMenu", []() { Core::OpenHub(); });
        }

        Result ApiOpenTab(const char* a_id);

        void OpenModuleFromMenu(void* a_user)
        {
            DovahHub::Boundary::Run("opening a DovahHub tab from DovahMenu", [a_user]() {
                const auto* id = static_cast<const std::string*>(a_user);
                const auto result = ApiOpenTab(id->c_str());
                logger::info("DovahHub: DovahMenu opened DovahHub on {} ({})", *id, ResultName(result));
            });
        }

        // Game thread: one DovahMenu entry per module tab, added and removed with the modules.
        void SyncMenu()
        {
            if (!g_menu.api) {
                return;
            }
            const auto modules = Modules::Modules().List();
            for (auto it = g_menu.entries.begin(); it != g_menu.entries.end();) {
                const bool kept = std::any_of(modules.begin(), modules.end(), [&](const Module& m) { return m.handle == it->first && !m.tab.empty() && m.menuRow; });
                if (kept) {
                    ++it;
                    continue;
                }
                g_menu.api->Unregister(it->second.entry);
                delete it->second.id;
                it = g_menu.entries.erase(it);
            }
            for (const auto& module : modules) {
                // A mod with its own DovahMenu entry would be listed twice.
                if (module.tab.empty() || !module.menuRow || g_menu.entries.contains(module.handle)) {
                    continue;
                }
                const std::string entryId = "DovahHub." + module.id;
                const std::string name = "DovahHub \xE2\x80\xBA " + module.tab;
                const std::string description = UiText::Fill(g_menu.tabDescription, { module.tab });
                auto* user = new std::string(module.id);
                DOVAHMENU_API::EntryDesc desc{};
                desc.size = sizeof(desc);
                desc.id = entryId.c_str();
                desc.name = name.c_str();
                desc.description = description.c_str();
                desc.version = module.version.empty() ? nullptr : module.version.c_str();
                desc.framework = MenuFramework();
                desc.onOpen = &OpenModuleFromMenu;
                desc.user = user;
                DOVAHMENU_API::EntryId entry = 0;
                const auto result = g_menu.api->Register(&desc, &entry);
                if (result == DOVAHMENU_API::Result::Ok) {
                    g_menu.entries[module.handle] = { entry, user };
                } else {
                    delete user;
                    logger::warn("DovahHub: DovahMenu entry {} not added ({})", entryId, static_cast<int>(result));
                }
            }
        }

        // Game thread: a child for each of DovahHub's own tabs the page shows, opened through OpenTab.
        // A module with the same id keeps its own child.
        void SyncLinks()
        {
            if (!g_menu.api) {
                return;
            }
            std::map<std::string, std::string> wanted;
            for (const auto& [route, name] : g_menu.tabs) {
                if (Core::CoreRouteAvailable(route) && !Modules::Modules().Find(route)) {
                    wanted.emplace(route, name);
                }
            }
            for (auto it = g_menu.links.begin(); it != g_menu.links.end();) {
                if (wanted.contains(it->first)) {
                    ++it;
                    continue;
                }
                g_menu.api->Unregister(it->second.entry);
                delete it->second.id;
                it = g_menu.links.erase(it);
            }
            unsigned added = 0;
            for (const auto& [route, tab] : g_menu.tabs) {
                if (!wanted.contains(route)) {
                    continue;
                }
                const std::string name = "DovahHub \xE2\x80\xBA " + tab;
                const std::string description = UiText::Fill(g_menu.tabDescription, { tab });
                if (const auto found = g_menu.links.find(route); found != g_menu.links.end()) {
                    g_menu.api->SetText(found->second.entry, name.c_str(), description.c_str(), nullptr);
                    continue;
                }
                const std::string entryId = "DovahHub." + route;
                auto* user = new std::string(route);
                DOVAHMENU_API::EntryDesc desc{};
                desc.size = sizeof(desc);
                desc.id = entryId.c_str();
                desc.name = name.c_str();
                desc.description = description.c_str();
                desc.framework = MenuFramework();
                desc.onOpen = &OpenModuleFromMenu;
                desc.user = user;
                DOVAHMENU_API::EntryId entry = 0;
                if (g_menu.api->Register(&desc, &entry) == DOVAHMENU_API::Result::Ok) {
                    g_menu.links[route] = { entry, user };
                    ++added;
                } else {
                    delete user;
                    logger::warn("DovahHub: DovahMenu link {} not added", entryId);
                }
            }
            logger::info("DovahHub: DovahMenu lists {} DovahHub tabs under DovahHub ({} new)", g_menu.links.size(), added);
        }

        // Game thread: the hub row's and the module children's text in DovahHub's language.
        void RetextMenu()
        {
            if (!g_menu.api) {
                return;
            }
            if (g_menu.hub) {
                g_menu.api->SetText(g_menu.hub, nullptr, g_menu.hubDescription.c_str(), nullptr);
            }
            for (const auto& module : Modules::Modules().List()) {
                if (const auto found = g_menu.entries.find(module.handle); found != g_menu.entries.end()) {
                    const std::string description = UiText::Fill(g_menu.tabDescription, { module.tab });
                    g_menu.api->SetText(found->second.entry, nullptr, description.c_str(), nullptr);
                }
            }
        }

        // ---- the API table ------------------------------------------------------------------------
        // DovahMenu is only called on the game thread: a change made elsewhere is synced from a task.
        void SyncMenuOnGameThread(bool a_gameThread, const std::string& a_id)
        {
            if (a_gameThread) {
                SyncMenu();
            } else {
                Later([a_id]() {
                    SyncMenu();
                    logger::info("DovahHub: DovahMenu entries synced on the game thread for module {}", a_id);
                });
            }
        }

        // Taken from any thread: some loaders send kDataLoaded off the game thread. The registry
        // has its own lock; the DovahMenu entry is then made on the game thread.
        Result ApiRegister(const DOVAHHUB_API::ModuleDesc* a_desc, Modules::ModuleId* a_out)
        {
            const bool gameThread = OnGameThread();
            const auto result = Modules::Modules().Register(a_desc, a_out);
            // DHUB-175: the id only when the desc's size covers it (a short desc was refused for that), and at most 40
            // characters of it.
            using Desc = DOVAHHUB_API::ModuleDesc;
            const bool idCovered = a_desc && a_desc->size >= offsetof(Desc, id) + sizeof(Desc::id) && a_desc->id;
            const std::string id = idCovered ? std::string(a_desc->id, strnlen(a_desc->id, 40)) : std::string("<none>");
            if (result == Result::Ok) {
                const auto module = Modules::Modules().Find(id);
                logger::info("DovahHub: module {} registered (tab {}, version {}){}", id,
                             module && !module->tab.empty() ? module->tab : std::string("none"),
                             module && !module->version.empty() ? module->version : std::string("?"),
                             gameThread ? "" : std::format("; called on thread {}, not the game thread, so its DovahMenu entry waits for the game thread", ::GetCurrentThreadId()));
                SyncMenuOnGameThread(gameThread, id);
                // DHUB-240: an API 1.1 module's captures from before are moved out of the page folder, once
                if (module && Modules::CapturesInPictures(module->id, &*module)) {
                    DovahHub::Boundary::Run("moving a module's captures", [&module]() { TabSwitches::MoveModuleCaptures(module->id); });
                }
            } else {
                logger::warn("DovahHub: module {} not registered ({})", id, ResultName(result));
            }
            return result;
        }

        Result ApiUnregister(Modules::ModuleId a_module)
        {
            const bool gameThread = OnGameThread();
            const auto module = Modules::Modules().Get(a_module);
            // DHUB-159: off the game thread, the add-on may free what its callbacks use as soon as this returns, so it
            // returns only once a call into it that is running has finished (up to 2 s).
            bool timedOut = false;
            const auto result = Modules::Modules().Unregister(a_module, gameThread ? std::chrono::milliseconds(0) : std::chrono::milliseconds(2000), &timedOut);
            if (timedOut) {
                logger::warn("DovahHub: module {} unregistered while a call into it was still running after 2 s", module ? module->id : std::string("?"));
            }
            if (result == Result::Ok) {
                SelfTestHost::Forget(a_module);
                const std::string id = module ? module->id : std::string("?");
                logger::info("DovahHub: module {} unregistered{}", id, gameThread ? "" : std::format(" (thread {}, not the game thread)", ::GetCurrentThreadId()));
                SyncMenuOnGameThread(gameThread, id);
            }
            return result;
        }

        Result ApiPushJson(Modules::ModuleId a_module, const char* a_json)
        {
            std::string script;
            const auto result = Modules::Modules().PreparePush(a_module, a_json, g_viewReady.load(), script);
            if (result != Result::Ok) {
                return result;
            }
            Later([script = std::move(script)]() {
                if (g_viewReady.load()) {
                    Core::RunScript(script);
                }
            });
            return Result::Ok;
        }

        Result ApiOpenTab(const char* a_id)
        {
            if (!GameThreadOnly("OpenTab")) {
                return Result::NotReady;
            }
            if (!a_id || !*a_id) {
                return Result::NotFound;
            }
            if (!g_viewReady.load()) {
                return Result::NotReady;
            }
            std::string route;
            if (const auto module = Modules::Modules().Find(a_id); module && !module->tab.empty()) {
                route = std::string(kModuleRoutePrefix) + module->id;
            } else if (const auto core = Lower(std::string_view(a_id).substr(0, 40)); Core::CoreRouteAvailable(core)) {
                route = core;
            } else {
                return Result::NotFound;
            }
            return Core::OpenRoute(route);
        }

        // Taken from any thread, like RegisterModule (a module often adds its settings right after
        // registering): the schema is static data kept under the registry's lock.
        Result ApiAddSettings(Modules::ModuleId a_module, const char* a_schema)
        {
            if (!a_schema) {
                return Result::InvalidArgument;
            }
            const auto result = Modules::Modules().SetSettings(a_module, std::string_view(a_schema, strnlen(a_schema, Modules::kMaxSettingsBytes + 1)));
            if (result != Result::Ok) {
                logger::warn("DovahHub: module settings not added ({})", ResultName(result));
                return result;
            }
            const auto module = Modules::Modules().Get(a_module);
            if (!OnGameThread()) {
                logger::info("DovahHub: module {} settings added on thread {}, not the game thread", module ? module->id : std::string("?"), ::GetCurrentThreadId());
            }
            // Sent again while the page is up (modules re-send theirs in a new language): the page redraws
            // that module's settings now, not on the next settings refresh.
            if (module && g_viewReady.load()) {
                const auto schema = Json::parse(module->settings, nullptr, false);
                if (!schema.is_discarded()) {
                    Later([id = module->id, script = "window.dovahhubModuleSettingsChanged && window.dovahhubModuleSettingsChanged(" + Dump(module->id) + "," + Dump(schema) + ");"]() {
                        if (g_viewReady.load()) {
                            Core::RunScript(script);
                            logger::info("DovahHub: module {} sent its settings again; the page redraws them", id);
                        }
                    });
                }
            }
            return result;
        }

        bool ApiIsOpen()
        {
            return g_open.load();
        }

        Result ApiClose()
        {
            if (!GameThreadOnly("Close")) {
                return Result::NotReady;
            }
            const bool closed = Core::CloseHub();
            logger::info("DovahHub: module API Close: {}", closed ? "closed" : "wasn't open (NotReady)");
            return closed ? Result::Ok : Result::NotReady;
        }

        // Checked here, told on the game thread.
        Result ApiAddStoryEvent(Modules::ModuleId a_module, const char* a_json)
        {
            const auto module = Modules::Modules().Get(a_module);
            if (!module) {
                return Result::InvalidModule;
            }
            std::string why;
            const auto moment = a_json ? Biography::ReadModuleMoment(module->id, std::string_view(a_json, strnlen(a_json, Biography::kMaxModuleEventBytes + 1)), &why) : std::nullopt;
            if (!moment) {
                logger::warn("DovahHub: module {} story event refused: {}", module->id, a_json ? why : std::string("nullptr"));
                return Result::InvalidArgument;
            }
            switch (Biography::Accept(*moment)) {
            case Biography::ModuleAnswer::NoSave:
                return Result::NoSave;
            case Biography::ModuleAnswer::Refused:
                logger::info("DovahHub: module {} story event {} not recorded: the story or its category is off", module->id, moment->kind);
                return Result::Refused;
            case Biography::ModuleAnswer::Duplicate:
                return Result::Duplicate;
            default:
                break;
            }
            logger::info("DovahHub: module {} story event {} ({}) queued", module->id, moment->kind, moment->event.key.substr(0, 80));
            Later([moment = *moment]() mutable { Biography::Tell(std::move(moment), &Core::GameDate); });
            return Result::Ok;
        }

        Result ApiAddSection(Modules::ModuleId a_module, const char* a_tab, const char* a_title)
        {
            if (!a_tab) {
                return Result::InvalidArgument;
            }
            const std::string_view title = a_title ? std::string_view(a_title, strnlen(a_title, Modules::kMaxTextLength + 1)) : std::string_view();
            const auto result = Modules::Modules().SetSection(a_module, std::string_view(a_tab, strnlen(a_tab, 32)), title);
            const auto module = Modules::Modules().Get(a_module);
            logger::info("DovahHub: module {} section on {}: {} ({})", module ? module->id : std::string("?"), std::string(a_tab, strnlen(a_tab, 32)),
                         title.empty() ? std::string("removed") : std::string(title), ResultName(result));
            return result;
        }

        Result ApiSetSettingStatus(Modules::ModuleId a_module, const char* a_key, const char* a_text)
        {
            if (!a_key) {
                return Result::InvalidArgument;
            }
            std::string id;
            const std::string_view text = a_text ? std::string_view(a_text, strnlen(a_text, Modules::kMaxStatusLength + 1)) : std::string_view();
            const std::string key(a_key, strnlen(a_key, 64));
            const auto result = Modules::Modules().SetStatus(a_module, key, text, &id);
            if (result != Result::Ok) {
                return result;
            }
            const auto stored = Modules::Modules().Get(a_module);
            const auto shown = stored && stored->statuses.contains(key) ? stored->statuses.at(key) : std::string();
            if (g_viewReady.load()) {
                Later([script = "window.dovahhubModuleStatus && window.dovahhubModuleStatus(" + Dump(id) + "," + Dump(key) + "," + Dump(shown) + ");"]() {
                    if (g_viewReady.load()) {
                        Core::RunScript(script);
                    }
                });
            }
            return Result::Ok;
        }

        Result ApiSaveOutfit(const char* a_actor, const char* a_name, std::uint32_t* a_out)
        {
            return GameThreadOnly("SaveOutfit") ? Core::SaveOutfit(a_actor, a_name, a_out) : Result::NotReady;
        }

        Result ApiEquipOutfit(const char* a_actor, std::uint32_t a_id)
        {
            return GameThreadOnly("EquipOutfit") ? Core::EquipOutfit(a_actor, a_id) : Result::NotReady;
        }

        Result ApiSetSituationOutfit(const char* a_actor, DOVAHHUB_API::Situation a_situation, std::uint32_t a_id)
        {
            return GameThreadOnly("SetSituationOutfit") ? Core::SetSituationOutfit(a_actor, a_situation, a_id) : Result::NotReady;
        }

        const char* ApiGetLanguage()
        {
            return Core::LanguageCode();
        }

        // The 0.97.0 reads: game thread only, as the other calls are; off it, "" (and the log says so).
        // The string lives until the next read on the same thread.
        const char* Answer(const char* a_call, const std::function<std::string()>& a_read)
        {
            thread_local std::string out;
            out = GameThreadOnly(a_call) ? a_read() : std::string();
            return out.c_str();
        }
        const char* ApiGetBestiaryJson(std::uint32_t a_limit, std::uint32_t a_offset)
        {
            return Answer("GetBestiaryJson", [&] { return Core::BestiaryJson(a_limit, a_offset); });
        }
        const char* ApiGetPeopleJson(std::uint32_t a_limit, std::uint32_t a_offset)
        {
            return Answer("GetPeopleJson", [&] { return Core::PeopleJson(a_limit, a_offset); });
        }
        const char* ApiGetPersonJson(const char* a_key, std::uint32_t a_lines)
        {
            return Answer("GetPersonJson", [&] { return Core::PersonJson(a_key, a_lines); });
        }
        const char* ApiGetHomesJson()
        {
            return Answer("GetHomesJson", [] { return Core::HomesJson(); });
        }
        const char* ApiGetPortraitJson(const char* a_key)
        {
            return Answer("GetPortraitJson", [&] { return Core::PortraitJson(a_key); });
        }
        // Any thread: kept on the game thread, as AddStoryEvent is. DHUB-273: off it, the answer is still the true one:
        // the length here, then the save, the JSON, the key and title, and room in the library (Core::CheckLibraryEntry,
        // read under the library's mutex) on the caller's thread; only the add waits for the game thread.
        Result ApiAddLibraryEntry(Modules::ModuleId a_module, const char* a_json)
        {
            const auto module = Modules::Modules().Get(a_module);
            if (!module) return Result::InvalidModule;
            if (!a_json || strnlen(a_json, 8193) > 8192) return Result::InvalidArgument;  // refused, never cut
            if (OnGameThread()) return Core::AddLibraryEntry(module->id, a_json);
            if (const auto check = Core::CheckLibraryEntry(module->id, a_json); check != Result::Ok) return check;
            Later([id = module->id, json = std::string(a_json)]() { Core::AddLibraryEntry(id, json.c_str()); });
            return Result::Ok;
        }
        Result ApiRemoveLibraryEntry(Modules::ModuleId a_module, const char* a_key)
        {
            const auto module = Modules::Modules().Get(a_module);
            if (!module) return Result::InvalidModule;
            if (!a_key || !*a_key || strnlen(a_key, 121) > 120) return Result::InvalidArgument;  // refused, never cut
            if (OnGameThread()) return Core::RemoveLibraryEntry(module->id, a_key);
            if (const auto check = Core::CheckLibraryRemove(module->id, a_key); check != Result::Ok) return check;
            Later([id = module->id, key = std::string(a_key)]() { Core::RemoveLibraryEntry(id, key.c_str()); });
            return Result::Ok;
        }

        const char* ApiGetOutfitsJson(const char* a_actor)
        {
            if (!GameThreadOnly("GetOutfitsJson")) {
                return R"({"error":"called off the game thread"})";
            }
            return Core::GetOutfitsJson(a_actor);
        }

        // The pump (api/DovahGameThread.h), for every mod: DovahHub's own hook on the frame update.
        Result ApiRunOnGameThread(void (*a_fn)(void*), void* a_ctx)
        {
            if (!a_fn) return Result::InvalidArgument;
            // Busy (DHUB-123): refused, not run, when thousands of jobs already wait for the game thread; ctx is
            // still the caller's.
            return DovahGameThread::detail::Send({ a_fn, a_ctx, nullptr }) ? Result::Ok : Result::Busy;
        }

        bool ApiIsGameThread() { return DovahGameThread::IsGameThread(); }

        std::uint32_t ApiGameThreadId() { return DovahGameThread::Id(); }

        // DHUB-51: creature previews. Game thread, as the rest of the table; the capture reads take any thread.
        Result ApiRequestPreview(Modules::ModuleId a_module, const char* a_json, DOVAHHUB_API::PreviewHandle* a_out)
        {
            if (a_out) *a_out = 0;
            const auto module = Modules::Modules().Get(a_module);
            if (!module) return Result::InvalidModule;
            if (!GameThreadOnly("RequestPreview")) return Result::NotReady;
            return Core::RequestPreview(module->id, a_json, a_out);
        }
        Result ApiShowPreview(DOVAHHUB_API::PreviewHandle a_handle, const char* a_element)
        {
            return GameThreadOnly("ShowPreview") ? Core::ShowPreview(a_handle, a_element) : Result::NotReady;
        }
        Result ApiHidePreview(DOVAHHUB_API::PreviewHandle a_handle)
        {
            return GameThreadOnly("HidePreview") ? Core::HidePreview(a_handle) : Result::NotReady;
        }
        Result ApiCapturePreview(DOVAHHUB_API::PreviewHandle a_handle, std::uint32_t a_width, std::uint32_t a_height, std::uint64_t* a_ticket)
        {
            if (a_ticket) *a_ticket = 0;
            return GameThreadOnly("CapturePreview") ? Core::CapturePreview(a_handle, a_width, a_height, a_ticket) : Result::NotReady;
        }
        DOVAHHUB_API::CaptureStatus ApiGetCaptureStatus(std::uint64_t a_ticket) { return Core::CaptureStatus(a_ticket); }
        const char* ApiGetCapturePath(std::uint64_t a_ticket) { return Core::CapturePath(a_ticket); }
        Result ApiReleasePreview(DOVAHHUB_API::PreviewHandle a_handle)
        {
            return GameThreadOnly("ReleasePreview") ? Core::ReleasePreview(a_handle) : Result::NotReady;
        }

        // DHUB-74: the suite self-test. Any thread.
        Result ApiRegisterSelfTest(Modules::ModuleId a_module, DOVAHHUB_API::SelfTestStartFn a_start, void* a_user)
        {
            const auto module = Modules::Modules().Get(a_module);
            if (!module) return Result::InvalidModule;
            return SelfTestHost::Register(a_module, module->id, a_start, a_user);
        }
        Result ApiReportSelfTestStep(Modules::ModuleId a_module, const char* a_json)
        {
            return SelfTestHost::Report(a_module, a_json);
        }
        Result ApiFinishSelfTest(Modules::ModuleId a_module)
        {
            return SelfTestHost::Finish(a_module);
        }

        // DHUB-79: the family, with GetOutfitsJson's rules. The string lives until the next call on the game thread.
        const char* ApiGetFamilyJson()
        {
            if (!GameThreadOnly("GetFamilyJson")) {
                return R"({"error":"called off the game thread"})";
            }
            thread_local std::string out;
            out = Family::ApiJson();
            return out.c_str();
        }

        // DHUB-102: what a phone may ask of a module. Any thread.
        Result ApiSetRemote(Modules::ModuleId a_module, const char* a_json)
        {
            if (!a_json) return Result::InvalidArgument;
            const std::string_view json(a_json, strnlen(a_json, 64 * 1024 + 1));
            const auto result = Modules::Modules().SetRemote(a_module, json);
            const auto module = Modules::Modules().Get(a_module);
            logger::info("DovahHub: module {} remote requests: {}", module ? module->id : std::string("?"), ResultName(result));
            return result;
        }

        // DHUB-97: a module's layer on the Map. Any thread.
        Result ApiAddMapLayer(Modules::ModuleId a_module, const char* a_layer, const char* a_title)
        {
            if (!a_layer) return Result::InvalidArgument;
            if (!Core::CoreRouteAvailable("map")) return Result::NotFound;  // DovahHub's Map isn't installed
            const std::string_view layer(a_layer, strnlen(a_layer, 33));
            const std::string_view title = a_title ? std::string_view(a_title, strnlen(a_title, Modules::kMaxTextLength + 1)) : std::string_view();
            const auto result = Modules::Modules().SetMapLayer(a_module, layer, title);
            const auto module = Modules::Modules().Get(a_module);
            logger::info("DovahHub: module {} map layer {}: {} ({})", module ? module->id : std::string("?"), std::string(layer), title.empty() ? std::string("removed") : std::string(title), ResultName(result));
            return result;
        }

        // DHUB-98: the provider answers, shared. Game thread.
        const char* ApiGetMapPinsJson(const char* a_world)
        {
            if (!GameThreadOnly("GetMapPinsJson")) return R"({"error":"called off the game thread"})";
            thread_local std::string out;
            out = Core::MapPinsJson(a_world ? std::string(a_world, strnlen(a_world, 120)) : std::string());
            return out.c_str();
        }

        // DHUB-106: a module's gold change for the Ledger. Any thread: copied and queued.
        Result ApiAddLedgerEntry(Modules::ModuleId a_module, const char* a_json)
        {
            const auto module = Modules::Modules().Get(a_module);
            if (!module) return Result::InvalidModule;
            const auto result = Core::LedgerEntry(module->id, a_json);
            if (result != Result::Ok) logger::info("DovahHub: module {} ledger entry refused ({})", module->id, ResultName(result));
            return result;
        }

        // DHUB-91: loadouts, with the outfit calls' rules.
        Result ApiSaveLoadout(const char* a_actor, const char* a_name, std::uint32_t* a_out)
        {
            if (a_out) *a_out = 0;
            return GameThreadOnly("SaveLoadout") ? Core::SaveLoadout(a_actor, a_name, a_out) : Result::NotReady;
        }
        Result ApiEquipLoadout(const char* a_actor, std::uint32_t a_id)
        {
            return GameThreadOnly("EquipLoadout") ? Core::EquipLoadout(a_actor, a_id) : Result::NotReady;
        }
        const char* ApiGetLoadoutsJson(const char* a_actor)
        {
            if (!GameThreadOnly("GetLoadoutsJson")) {
                return R"({"error":"called off the game thread"})";
            }
            thread_local std::string out;
            out = Core::LoadoutsJson(a_actor);
            return out.c_str();
        }

        std::string g_hostVersion;
        DOVAHHUB_API::DovahHubApi1 g_api{};

        // DHUB-148: every table entry is Guarded<&ApiX>::Call, with ApiX's own signature (the table and the add-ons'
        // side are unchanged). An exception (a JSON value of the wrong type, an allocation failure) is logged and the
        // call gets its failure value; it never unwinds into the calling add-on's DLL.
        template <class R>
        R ApiFailed()
        {
            if constexpr (std::is_void_v<R>) {
                return;
            } else if constexpr (std::is_same_v<R, Result>) {
                return Result::InvalidArgument;
            } else if constexpr (std::is_same_v<R, DOVAHHUB_API::CaptureStatus>) {
                return DOVAHHUB_API::CaptureStatus::Unknown;
            } else {
                return R{};
            }
        }

        template <auto F>
        struct Guarded;

        template <class R, class... A, R (*F)(A...)>
        struct Guarded<F>
        {
            static R Call(A... a_args) noexcept
            {
                try {
                    return F(a_args...);
                } catch (const std::exception& e) {
                    try {
                        logger::error("DovahHub: an add-on's API call failed and was refused: {}", e.what());
                    } catch (...) {
                    }
                } catch (...) {
                    try {
                        logger::error("DovahHub: an add-on's API call failed and was refused");
                    } catch (...) {
                    }
                }
                return ApiFailed<R>();
            }
        };

        const DOVAHHUB_API::DovahHubApi1* Table()
        {
            static std::once_flag once;
            std::call_once(once, []() {
                const auto& v = Plugin::VERSION;
                g_hostVersion = std::format("{}.{}.{}", v.major(), v.minor(), v.patch());
                g_api.apiVersion = DOVAHHUB_API::kApiVersion1;
                g_api.hostVersion = g_hostVersion.c_str();
                g_api.hostVersionNumber = DOVAHHUB_API::PackVersion(v.major(), v.minor(), v.patch());
                g_api.RegisterModule = &Guarded<&ApiRegister>::Call;
                g_api.UnregisterModule = &Guarded<&ApiUnregister>::Call;
                g_api.PushJson = &Guarded<&ApiPushJson>::Call;
                g_api.OpenTab = &Guarded<&ApiOpenTab>::Call;
                g_api.AddSettings = &Guarded<&ApiAddSettings>::Call;
                g_api.IsOpen = &Guarded<&ApiIsOpen>::Call;
                g_api.SaveOutfit = &Guarded<&ApiSaveOutfit>::Call;
                g_api.EquipOutfit = &Guarded<&ApiEquipOutfit>::Call;
                g_api.SetSituationOutfit = &Guarded<&ApiSetSituationOutfit>::Call;
                g_api.GetOutfitsJson = &Guarded<&ApiGetOutfitsJson>::Call;
                g_api.Close = &Guarded<&ApiClose>::Call;
                g_api.AddStoryEvent = &Guarded<&ApiAddStoryEvent>::Call;
                g_api.AddSection = &Guarded<&ApiAddSection>::Call;
                g_api.SetSettingStatus = &Guarded<&ApiSetSettingStatus>::Call;
                g_api.GetLanguage = &Guarded<&ApiGetLanguage>::Call;
                g_api.GetBestiaryJson = &Guarded<&ApiGetBestiaryJson>::Call;
                g_api.GetPeopleJson = &Guarded<&ApiGetPeopleJson>::Call;
                g_api.GetPersonJson = &Guarded<&ApiGetPersonJson>::Call;
                g_api.GetHomesJson = &Guarded<&ApiGetHomesJson>::Call;
                g_api.GetPortraitJson = &Guarded<&ApiGetPortraitJson>::Call;
                g_api.AddLibraryEntry = &Guarded<&ApiAddLibraryEntry>::Call;
                g_api.RemoveLibraryEntry = &Guarded<&ApiRemoveLibraryEntry>::Call;
                g_api.RunOnGameThread = &Guarded<&ApiRunOnGameThread>::Call;
                g_api.IsGameThread = &Guarded<&ApiIsGameThread>::Call;
                g_api.GameThreadId = &Guarded<&ApiGameThreadId>::Call;
                g_api.RequestPreview = &Guarded<&ApiRequestPreview>::Call;
                g_api.ShowPreview = &Guarded<&ApiShowPreview>::Call;
                g_api.HidePreview = &Guarded<&ApiHidePreview>::Call;
                g_api.CapturePreview = &Guarded<&ApiCapturePreview>::Call;
                g_api.GetCaptureStatus = &Guarded<&ApiGetCaptureStatus>::Call;
                g_api.GetCapturePath = &Guarded<&ApiGetCapturePath>::Call;
                g_api.ReleasePreview = &Guarded<&ApiReleasePreview>::Call;
                g_api.RegisterSelfTest = &Guarded<&ApiRegisterSelfTest>::Call;
                g_api.ReportSelfTestStep = &Guarded<&ApiReportSelfTestStep>::Call;
                g_api.FinishSelfTest = &Guarded<&ApiFinishSelfTest>::Call;
                g_api.GetFamilyJson = &Guarded<&ApiGetFamilyJson>::Call;
                g_api.SaveLoadout = &Guarded<&ApiSaveLoadout>::Call;
                g_api.EquipLoadout = &Guarded<&ApiEquipLoadout>::Call;
                g_api.GetLoadoutsJson = &Guarded<&ApiGetLoadoutsJson>::Call;
                g_api.SetRemote = &Guarded<&ApiSetRemote>::Call;
                g_api.AddMapLayer = &Guarded<&ApiAddMapLayer>::Call;
                g_api.AddLedgerEntry = &Guarded<&ApiAddLedgerEntry>::Call;
                g_api.GetMapPinsJson = &Guarded<&ApiGetMapPinsJson>::Call;
            });
            // The UI host is found at kInputLoaded, after some callers have asked: HostChosen sets it then. DHUB-175: one
            // atomic store, so a reader in another plugin never sees a half-written pointer.
            std::atomic_ref<const char*>(g_api.host).store(Core::HostName());
            return &g_api;
        }

        // ---- page-only modules (module.json) -----------------------------------------------------
        // A page with no DLL behind it. DovahHub answers its calls: "ping", "push" (a PushJson from a
        // worker thread a moment later) and the settings pair, kept in memory.
        struct ManifestModule
        {
            Modules::ModuleId handle = 0;
            std::map<std::string, Json> values;
        };
        std::mutex g_manifestMutex;
        std::map<std::string, ManifestModule> g_manifests;

        const char* ManifestRequest(const char* a_request, const char* a_json, void* a_user)
        {
            static std::string reply;  // game thread; copied by the relay before the next call
            const auto& id = *static_cast<const std::string*>(a_user);
            const std::string_view request = a_request ? a_request : "";
            if (request == "ping") {
                const auto* calendar = RE::Calendar::GetSingleton();
                reply = Dump(Json{ { "pong", true }, { "module", id }, { "gameDays", calendar ? calendar->GetDaysPassed() : 0.0 } });
            } else if (request == "push") {
                Modules::ModuleId handle = 0;
                {
                    const std::lock_guard lock{ g_manifestMutex };
                    handle = g_manifests[id].handle;
                }
                // DHUB-193: on the timer thread, still a worker thread as PushJson's test needs; the timer catches a throw.
                Timer::Shared().After(std::chrono::milliseconds(1500), [handle, id]() {
                    const auto json = Dump(Json{ { "pushed", true }, { "module", id }, { "from", "a worker thread, through PushJson" } });
                    const auto result = ApiPushJson(handle, json.c_str());
                    logger::info("DovahHub: page-only module {} pushed a test message ({})", id, ResultName(result));
                }, Timer::LogName("a page-only module's test push"));
                reply = R"({"queued":true})";
            } else if (request == "settings") {
                const std::lock_guard lock{ g_manifestMutex };
                Json values = Json::object();
                for (const auto& [key, value] : g_manifests[id].values) {
                    values[key] = value;
                }
                reply = Dump(values);
            } else if (request == "setting") {
                const auto change = Json::parse(a_json ? a_json : "", nullptr, false);
                if (!change.is_object() || !change.contains("key") || !change["key"].is_string() || !change.contains("value")) {
                    reply = R"({"ok":false})";
                } else {
                    const std::lock_guard lock{ g_manifestMutex };
                    g_manifests[id].values[change["key"].get<std::string>()] = change["value"];
                    logger::info("DovahHub: page-only module {} setting {} = {}", id, change["key"].get<std::string>(), Dump(change["value"]).substr(0, 80));
                    reply = R"({"ok":true})";
                }
            } else {
                return nullptr;
            }
            return reply.c_str();
        }

        // ---- the Dovah suite ---------------------------------------------------------------------
        struct SuiteMod
        {
            const char* name;
            const wchar_t* dll;
            const wchar_t* altDll;  // an older name, or nullptr
            const char* exportName;  // <Mod>_RequestApi when there's a header for it, else nullptr
            bool suite;  // a Dovah suite mod (else: a fix with no API, listed by DLL presence)
            const char* moduleId;  // the id it registers with DovahHub, or nullptr
        };
        // DHUB-218 (merge cut 5): DovahDamage and DovahMenu left this list; they're built in, listed by BuiltInRows.
        constexpr SuiteMod kSuite[] = {
            { "DovahWheel", L"DovahWheel.dll", nullptr, "DovahWheel_RequestApi", true, "wheel" },
            { "Chronicle", L"Chronicle.dll", nullptr, "Chronicle_RequestApi", true, "chronicle" },
            { "MiniPets", L"MiniPets.dll", L"DragonbornXP.dll", "MiniPets_RequestApi", true, "pets" },
            { "DovahStable", L"DovahStable.dll", nullptr, nullptr, true, "stable" },
            { "DovahWorks", L"DovahWorks.dll", nullptr, nullptr, true, "works" },
            { "Dovah Follower Control", L"DovahFollowerControl.dll", nullptr, nullptr, true, "dfc" },
            { "Combat Group Deadlock Fix", L"CombatGroupDeadlockFix.dll", nullptr, nullptr, false, nullptr },
            { "Interrupt Package Deadlock Fix", L"InterruptPackageDeadlockFix.dll", nullptr, nullptr, false, nullptr },
            { "FSMP", L"hdtSMP64.dll", nullptr, nullptr, false, nullptr },
            { "OverlayFix", L"OverlayFix.dll", nullptr, nullptr, false, nullptr },
        };

        // Every suite table starts like this (see the headers' "one table per major version").
        struct TablePrefix
        {
            std::uint32_t apiVersion;
            const char* hostVersion;
        };

        std::string Narrow(const wchar_t* a_text)
        {
            std::string out;
            for (const wchar_t* p = a_text; p && *p; ++p) {
                out.push_back(*p < 0x80 ? static_cast<char>(*p) : '?');
            }
            return out;
        }

        // The SKSE plugin's own version (SKSEPlugin_Version: dataVersion, then the packed version).
        std::string PluginVersion(HMODULE a_module)
        {
            const auto* data = reinterpret_cast<const std::uint32_t*>(::GetProcAddress(a_module, "SKSEPlugin_Version"));
            if (!data || !data[1]) {
                return {};
            }
            const auto v = data[1];
            return std::format("{}.{}.{}", (v >> 24) & 0xFF, (v >> 16) & 0xFF, (v >> 4) & 0xFFF);
        }

        // One row per mod: its name, version and one plain state. "Connected" when it registered
        // with DovahHub; "Installed" when its DLL is loaded; "Not installed" otherwise.
        Json SuiteRow(const SuiteMod& a_mod)
        {
            const wchar_t* dll = a_mod.dll;
            HMODULE module = ::GetModuleHandleW(dll);
            if (!module && a_mod.altDll) {
                dll = a_mod.altDll;
                module = ::GetModuleHandleW(dll);
            }
            Json row{ { "name", a_mod.name }, { "dll", Narrow(dll) }, { "suite", a_mod.suite }, { "version", "" } };
            const auto registered = a_mod.moduleId ? Modules::Modules().Find(a_mod.moduleId) : std::nullopt;
            if (!module && !registered) {
                row["state"] = "absent";
                row["status"] = "Not installed";
                return row;
            }
            if (module) {
                row["version"] = PluginVersion(module);
            }
            // The version its own API reports is the one it knows itself by.
            using RequestFn = const void* (*)(std::uint32_t);
            const auto request = module && a_mod.exportName ? reinterpret_cast<RequestFn>(::GetProcAddress(module, a_mod.exportName)) : nullptr;
            if (const auto* table = request ? static_cast<const TablePrefix*>(request(1)) : nullptr; table && table->hostVersion) {
                row["version"] = std::string(table->hostVersion, strnlen(table->hostVersion, 32));
            }
            if (registered && !registered->version.empty()) {
                row["version"] = registered->version;
            }
            row["state"] = registered ? "connected" : "installed";
            row["status"] = registered ? "Connected" : "Installed";
            return row;
        }

        // DHUB-218 (merge cut 5): the features built into DovahHub, each one row under its old mod's name: "Built in"
        // while it runs this session, else "Built in, turned off" (its switch, or its old DLL still loaded, which Settings >
        // Features explains). Keepsakes has no Features row (the player's decision 10), so it's listed only while it runs.
        struct BuiltInFeature
        {
            const char* name;
            const char* moduleId;  // the id its module registers with DovahHub
            bool running;
            bool listed;
            std::string version;
        };
        std::array<BuiltInFeature, 4> BuiltInFeatures()
        {
            const auto host = std::format("{}.{}.{}", Plugin::VERSION.major(), Plugin::VERSION.minor(), Plugin::VERSION.patch());
            const bool damage = DovahHub::FeatureHost::DamageRunning();
            const auto damageModule = damage ? Modules::Modules().Find("damage") : std::nullopt;
            const bool keepsakesOn = ::keepsakes::feature::Started();
            return { {
                { "DovahDamage", "damage", damage, true, damageModule && !damageModule->version.empty() ? damageModule->version : host },
                { "DovahMenu", "dovahmenu", DovahMenu::Feature::Started(), true, std::string(DOVAHMENU_VERSION_STRING) },
                { "DovahHeraldry", "heraldry", dovah::Herald::Feature::Started(), true, host },
                { "DovahHub Keepsakes", "keepsakes", keepsakesOn, keepsakesOn, host },
            } };
        }
    }

    void MarkGameThread()
    {
        g_gameThread = ::GetCurrentThreadId();
    }

    bool OnGameThread()
    {
        return GameThread::Here(g_gameThread.load());
    }

    // API review L4/L5: a path as UTF-8, and back. path::string() throws for a name outside the ANSI code page (a CJK
    // folder on a Western Windows), and a std::string path is read as ANSI; these never throw and keep every name.
    static std::string PathUtf8(const std::filesystem::path& a_path)
    {
        const auto text = a_path.u8string();
        return std::string(text.begin(), text.end());
    }
    static std::filesystem::path Utf8Path(std::string_view a_text)
    {
        return std::filesystem::path(std::u8string(a_text.begin(), a_text.end()));
    }
    // The entries of a folder, without throwing: a failed step ends the list (and is logged) instead of the caller.
    template <class F>
    static void EachEntry(const std::filesystem::path& a_dir, F&& a_each)
    {
        namespace fs = std::filesystem;
        std::error_code error;
        fs::directory_iterator it(a_dir, fs::directory_options::skip_permission_denied, error);
        for (; !error && it != fs::directory_iterator(); it.increment(error)) {
            a_each(*it);
        }
        if (error) logger::warn("DovahHub: couldn't read the whole of {}: {}", PathUtf8(a_dir), error.message());
    }

    void LoadManifests()
    {
        namespace fs = std::filesystem;
        const auto root = Core::ViewDirectory() / "modules";
        std::error_code error;
        if (!fs::is_directory(root, error)) {
            return;
        }
        std::vector<fs::path> folders;
        EachEntry(root, [&](const fs::directory_entry& entry) {
            std::error_code entryError;
            if (entry.is_directory(entryError) && fs::exists(entry.path() / "module.json", entryError)) {
                folders.push_back(entry.path());
            }
        });
        std::sort(folders.begin(), folders.end());
        for (const auto& folder : folders) {
            // One add-on's folder that can't be read is logged and skipped; the rest still load.
            DovahHub::Boundary::Run("an add-on's module.json", [&]() {
            const auto file = folder / "module.json";
            if (fs::file_size(file, error) > Modules::kMaxSettingsBytes) {
                logger::warn("DovahHub: {} is too big; skipped", PathUtf8(file));
                return;
            }
            std::ifstream in(file, std::ios::binary);
            const std::string text{ std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
            const auto manifest = Json::parse(text, nullptr, false, true);
            const auto folderName = PathUtf8(folder.filename());
            if (!manifest.is_object()) {
                logger::warn("DovahHub: modules/{}/module.json isn't JSON; skipped", folderName);
                return;
            }
            const auto field = [&](const char* a_key) { return manifest.contains(a_key) && manifest[a_key].is_string() ? manifest[a_key].get<std::string>() : std::string(); };
            const auto id = field("id").empty() ? folderName : field("id");
            const auto tab = field("tab");
            const auto version = field("version");
            const auto pageDir = "modules/" + folderName + "/";
            auto* user = new std::string(Lower(id));
            DOVAHHUB_API::ModuleDesc desc{};
            desc.size = sizeof(desc);
            desc.id = id.c_str();
            desc.tab = tab.empty() ? nullptr : tab.c_str();
            desc.pageDir = pageDir.c_str();
            desc.version = version.empty() ? nullptr : version.c_str();
            desc.onRequest = &ManifestRequest;
            desc.user = user;
            // DHUB-240: a page-only module's page has no header to be built with; "apiMinor": 1 asks for API 1.1's captures.
            desc.apiMinor = manifest.contains("apiMinor") && manifest["apiMinor"].is_number_unsigned() ? manifest["apiMinor"].get<std::uint64_t>() : 0;
            Modules::ModuleId handle = 0;
            const auto result = Modules::Modules().Register(&desc, &handle, true);
            if (result != Result::Ok) {
                delete user;
                logger::warn("DovahHub: page-only module {} not registered ({})", id, ResultName(result));
                return;
            }
            ManifestModule state;
            state.handle = handle;
            if (manifest.contains("remote") && Modules::Modules().SetRemote(handle, Dump(manifest["remote"])) != Result::Ok) {
                logger::warn("DovahHub: modules/{}/module.json: \"remote\" isn't what DovahHub_API.h describes; nothing is allowed from phones", folderName);
            }
            if (manifest.contains("settings") && manifest["settings"].is_object()) {
                const auto& schema = manifest["settings"];
                if (Modules::Modules().SetSettings(handle, Dump(schema)) == Result::Ok) {
                    for (const auto& setting : schema["settings"]) {
                        if (setting.is_object() && setting.contains("key") && setting["key"].is_string() && setting.contains("value")) {
                            state.values[setting["key"].get<std::string>()] = setting["value"];
                        }
                    }
                }
            }
            {
                const std::lock_guard lock{ g_manifestMutex };
                g_manifests[*user] = std::move(state);
            }
            logger::info("DovahHub: page-only module {} registered from modules/{}/module.json (tab {})", *user, folderName, tab.empty() ? "none" : tab);
            if (desc.apiMinor >= 1) {
                TabSwitches::MoveModuleCaptures(*user);  // DHUB-240
            }
            });
        }
        SyncMenu();
    }

    void ConnectDovahMenu()
    {
        if (!g_menu.api) {
            g_menu.api = DOVAHMENU_API::RequestApi();
            if (!g_menu.api) {
                if (!g_menu.looked) {
                    logger::info("DovahHub: DovahMenu didn't answer; no entries added there");
                }
                g_menu.looked = true;
                return;
            }
        }
        if (!g_menu.hub) {
            const auto key = Core::OpenKeyName();
            const auto& v = Plugin::VERSION;
            const auto version = std::format("{}.{}.{}", v.major(), v.minor(), v.patch());
            DOVAHMENU_API::EntryDesc desc{};
            desc.size = sizeof(desc);
            desc.id = "DovahHub";
            desc.name = "DovahHub";
            desc.description = g_menu.hubDescription.c_str();
            desc.version = version.c_str();
            desc.hotkey = key.c_str();
            desc.framework = MenuFramework();
            desc.onOpen = &OpenHubFromMenu;
            const auto result = g_menu.api->Register(&desc, &g_menu.hub);
            logger::info("DovahHub: added to DovahMenu ({})", static_cast<int>(result));
        }
        SyncMenu();
        SyncLinks();
    }

    void OnMenuText(const char* a_payload)
    {
        const auto request = Json::parse(a_payload ? a_payload : "", nullptr, false);
        if (!request.is_object() || !request.contains("tabs") || !request["tabs"].is_array()) {
            return;
        }
        const auto text = [&](const char* a_key, std::size_t a_max) {
            return request.contains(a_key) && request[a_key].is_string() ? request[a_key].get<std::string>().substr(0, a_max) : std::string();
        };
        std::vector<std::pair<std::string, std::string>> tabs;
        for (const auto& tab : request["tabs"]) {
            if (tabs.size() >= 48 || !tab.is_object() || !tab.contains("route") || !tab["route"].is_string() || !tab.contains("name") || !tab["name"].is_string()) {
                continue;
            }
            const auto route = Lower(tab["route"].get<std::string>().substr(0, 40));
            const auto name = tab["name"].get<std::string>().substr(0, 60);
            if (!route.empty() && !name.empty() && !route.starts_with(kModuleRoutePrefix)) {
                tabs.emplace_back(route, name);
            }
        }
        auto hub = text("description", 200);
        auto tabDescription = text("tabDescription", 120);
        const auto language = text("language", 8);
        Later([tabs = std::move(tabs), hub = std::move(hub), tabDescription = std::move(tabDescription), language]() {
            if (!hub.empty()) g_menu.hubDescription = hub;
            if (tabDescription.find("{0}") != std::string::npos) g_menu.tabDescription = tabDescription;
            g_menu.tabs = tabs;
            logger::info("DovahHub: DovahMenu text from the page ({}, {} tabs)", language, tabs.size());
            RetextMenu();
            SyncLinks();
        });
    }

    void HostChosen()
    {
        std::atomic_ref<const char*>(g_api.host).store(Core::HostName());
        logger::info("DovahHub: API host is {}", Core::HostName());
    }

    void SetMenuHotkey(const std::string& a_key)
    {
        if (g_menu.api && g_menu.hub) {
            g_menu.api->SetHotkey(g_menu.hub, a_key.c_str());
        }
    }

    void SetOpen(bool a_open)
    {
        if (g_open.exchange(a_open) == a_open) {
            return;
        }
        if (a_open) {
            Dispatch(DOVAHHUB_API::kMsgOpened, "{}");
            FireAll("opened");
            FireRoute(g_activeRoute, "tabShown");
        } else {
            FireRoute(g_activeRoute, "tabHidden");
            FireAll("closed");
            Dispatch(DOVAHHUB_API::kMsgClosed, "{}");
        }
    }

    bool IsOpen()
    {
        return g_open.load();
    }

    void OnActiveRoute(const std::string& a_route)
    {
        if (a_route.empty() || a_route == g_activeRoute) {
            return;
        }
        const auto previous = std::exchange(g_activeRoute, a_route);
        if (g_open.load()) {
            FireRoute(previous, "tabHidden");
            FireRoute(a_route, "tabShown");
        }
    }

    void SetViewReady(bool a_ready)
    {
        g_viewReady = a_ready;
    }

    std::string PageJson()
    {
        Json out = Json::array();
        for (const auto& module : Modules::Modules().List()) {
            Json row{ { "id", module.id }, { "tab", module.tab }, { "pageDir", module.pageDir }, { "version", module.version }, { "registered", true }, { "pageOnly", module.fromManifest } };
            row["settings"] = module.settings.empty() ? Json(nullptr) : Json::parse(module.settings, nullptr, false);
            row["sections"] = Json::object();
            for (const auto& [tab, title] : module.sections) {
                row["sections"][tab] = title;
            }
            row["statuses"] = Json::object();
            for (const auto& [key, text] : module.statuses) {
                row["statuses"][key] = text;
            }
            out.push_back(std::move(row));
        }
        return Dump(out);
    }

    std::vector<std::string> RegisteredIds()
    {
        std::vector<std::string> ids;
        for (const auto& module : Modules::Modules().List()) {
            ids.push_back(module.id);
        }
        return ids;
    }

    std::uint64_t Generation()
    {
        return Modules::Modules().Generation();
    }

    std::string SuiteJson()
    {
        Json rows = Json::array();
        for (const auto& mod : kSuite) {
            rows.push_back(SuiteRow(mod));
        }
        const auto builtIn = BuiltInFeatures();
        for (const auto& feature : builtIn) {
            if (feature.listed) {
                rows.push_back({ { "name", feature.name }, { "dll", "DovahHub.dll" }, { "suite", true }, { "version", feature.version },
                                 { "state", "builtin" }, { "status", feature.running ? "Built in" : "Built in, turned off" } });
            }
        }
        // Any other mod that registered gets one row of its own, by its tab's name (or its id). A built-in feature's
        // module is its row above while it runs here; one an old DLL registered (the feature off here) is that DLL's own.
        for (const auto& module : Modules::Modules().List()) {
            const bool known = std::any_of(std::begin(kSuite), std::end(kSuite), [&](const SuiteMod& a_mod) {
                return (a_mod.moduleId && module.id == a_mod.moduleId) || (!module.tab.empty() && _stricmp(a_mod.name, module.tab.c_str()) == 0);
            }) || std::any_of(builtIn.begin(), builtIn.end(), [&](const BuiltInFeature& a_feature) { return a_feature.running && module.id == a_feature.moduleId; });
            if (!known) {
                rows.push_back({ { "name", module.tab.empty() ? module.id : module.tab }, { "dll", "" }, { "suite", true }, { "module", true },
                                 { "version", module.version }, { "state", "connected" }, { "status", "Connected" } });
            }
        }
        return Dump(rows);
    }

    void LogSuite()
    {
        const auto rows = Json::parse(SuiteJson(), nullptr, false);
        logger::info("DovahHub: Dovah suite:");
        for (const auto& row : rows) {
            logger::info("DovahHub:   {:<32} {:<10} {}", DovahHub::JsonRead::Value(row, "name", std::string()), DovahHub::JsonRead::Value(row, "version", std::string()), DovahHub::JsonRead::Value(row, "status", std::string()));
        }
    }

    static void ModuleCall(const char* a_payload, bool a_stale)
    {
        const auto call = Json::parse(a_payload ? a_payload : "", nullptr, false);
        if (!call.is_object()) {
            return;
        }
        const auto text = [&](const char* a_key) { return call.contains(a_key) && call[a_key].is_string() ? call[a_key].get<std::string>() : std::string(); };
        std::string token = call.contains("token") && call["token"].is_number_unsigned() ? std::to_string(call["token"].get<std::uint64_t>()) : text("token");
        if (token.empty() || token.size() > 64 ||
            !std::all_of(token.begin(), token.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_'; })) {
            return;
        }
        if (a_stale) {
            Later([token]() {
                Core::RunScript("window.dovahhubModuleReply && window.dovahhubModuleReply(" + Dump(token) + "," +
                                Dump(Json{ { "error", "the save changed" }, { "refused", true } }) + ");");
            });
            return;
        }
        const auto module = text("module").substr(0, 40);
        const auto request = text("request").substr(0, 64);
        auto sent = call.contains("payload") ? Dump(call["payload"]) : std::string("{}");
        // DHUB-102: a phone or tablet (web access sets these; a page can't). Only the module's listed reads and actions.
        if (text("origin") == "remote") {
            const auto found = Modules::Modules().Find(module);
            const auto verdict = found ? Modules::JudgeRemote(found->remote, request) : Modules::RemoteVerdict::Refused;
            const bool mayAct = DovahHub::JsonRead::Value(call, "actions", false);
            const auto refuse = [&](const std::string& a_why) {
                Later([token, a_why]() { Core::RunScript("window.dovahhubModuleReply && window.dovahhubModuleReply(" + Dump(token) + "," + Dump(Json{ { "error", a_why }, { "refused", true } }) + ");"); });
            };
            if (verdict == Modules::RemoteVerdict::Refused) {
                logger::info("DovahHub: module {} request {} from a phone refused: not listed", module, request);
                return refuse(UiText::Ui("Not allowed from a phone or tablet."));
            }
            auto values = Json::parse(sent, nullptr, false);
            if (!values.is_object()) values = Json::object();
            values["origin"] = "remote";
            values["language"] = Core::LanguageCode();  // DHUB-187: as the page's own settings requests have it
            sent = Dump(values);
            if (verdict == Modules::RemoteVerdict::Action) {
                if (!mayAct) return refuse(UiText::Ui("This device can only look. Turn on its Actions in DovahHub's Settings in the game."));
                const auto listed = std::find_if(found->remote.actions.begin(), found->remote.actions.end(), [&](const auto& a) { return a.request == request; });
                if (listed->confirm && !DovahHub::JsonRead::Value(values, "confirmed", false)) return refuse(UiText::Ui("{0} needs a confirm tap.", listed->title));
                const auto title = listed->title;
                const auto device = text("device").substr(0, 40);
                // DHUB-187: the page waits on its token, so every way this ends answers it: run, module gone, dropped.
                const auto answer = [token](const Json& a_reply) {
                    Core::RunScript("window.dovahhubModuleReply && window.dovahhubModuleReply(" + Dump(token) + "," + Dump(a_reply) + ");");
                };
                const auto generation = DovahHub::JsonRead::Value(call, "saveGeneration", std::uint64_t{ 0 });
                const bool queued = Core::RemoteEnqueue(generation, title, device, [token, module, request, sent, answer]() {
                    const auto again = Modules::Modules().Find(module);
                    if (!again || !again->onRequest) {
                        answer(Json{ { "error", "no such module" } });
                        return;
                    }
                    const Modules::Registry::Call call{ Modules::Modules(), again->handle };  // DHUB-159
                    const char* raw = !call ? nullptr : again->onRequest(request.c_str(), sent.c_str(), again->user);
                    auto reply = raw ? Json::parse(std::string_view(raw, strnlen(raw, Modules::kMaxPushBytes + 1)), nullptr, false) : Json{ { "error", "unknown request" } };
                    if (reply.is_discarded()) reply = { { "error", "bad reply" } };
                    answer(reply);
                }, [answer](const std::string& a_why) { answer(Json{ { "error", a_why }, { "refused", true } }); });
                if (!queued) refuse(UiText::Ui("{0} didn't run: too many actions are waiting.", title));
                return;
            }
        }
        // DHUB-206: for the save that was in when the call arrived. The UI host keeps delivering page calls while a load
        // holds the game thread, so one queued just before the load could run after it, in the new save; it is refused
        // instead (the page's token is answered). No save loaded is fine: settings and sectionAction work at the menu.
        Later(DovahHub::SaveLifecycle::Lifecycle().ForSaveOr([token, module, request, sent]() {
            // DovahHub's language goes with every "settings" request, so a module can follow it. Read here
            // on the game thread, after a language change the page sent before this call.
            auto payload = sent;
            if (request == "settings" || request == "sectionAction") {
                auto values = Json::parse(sent, nullptr, false);
                if (!values.is_object()) values = Json::object();
                values["language"] = Core::LanguageCode();
                payload = Dump(values);
                if (request == "settings") {
                    logger::info("DovahHub: module {} asked for its settings, in language {}", module, Core::LanguageCode());
                } else {
                    const auto said = [&](const char* a_key) { return values.contains(a_key) && values[a_key].is_string() ? values[a_key].get<std::string>().substr(0, 32) : std::string(); };
                    logger::info("DovahHub: module {} section action {} on {}", module, said("action"), said("tab"));
                }
            }
            Json reply;
            const auto found = Modules::Modules().Find(module);
            if (!found) {
                reply = { { "error", "no such module" } };
            } else if (request.empty()) {
                reply = { { "error", "unknown request" } };
            } else {
                const Modules::Registry::Call call{ Modules::Modules(), found->handle };  // DHUB-159
                const char* raw = !call ? nullptr : found->onRequest(request.c_str(), payload.c_str(), found->user);
                if (!raw) {
                    reply = { { "error", "unknown request" } };
                } else {
                    reply = Json::parse(std::string_view(raw, strnlen(raw, Modules::kMaxPushBytes + 1)), nullptr, false);
                    if (reply.is_discarded()) {
                        logger::warn("DovahHub: module {} answered {} with something that isn't JSON", module, request);
                        reply = { { "error", "bad reply" } };
                    }
                }
            }
            Core::RunScript("window.dovahhubModuleReply && window.dovahhubModuleReply(" + Dump(token) + "," + Dump(reply) + ");");
        }, [token, module, request]() {
            logger::info("DovahHub: module {} request {} refused: the save changed before it ran", module, request);
            Core::RunScript("window.dovahhubModuleReply && window.dovahhubModuleReply(" + Dump(token) + "," +
                            Dump(Json{ { "error", "the save changed" }, { "refused", true } }) + ");");
        }));
    }

    void OnModuleCall(const char* a_payload) { ModuleCall(a_payload, false); }
    void RejectPageCall(const char* a_payload) { ModuleCall(a_payload, true); }

    void OnKeyOwner(const char* a_payload)
    {
        const auto request = Json::parse(a_payload ? a_payload : "", nullptr, false);
        if (!request.is_object() || !request.contains("chord") || !request["chord"].is_string() || !request.contains("token") || !request["token"].is_string()) {
            return;
        }
        const auto chord = request["chord"].get<std::string>().substr(0, 40);
        const auto token = request["token"].get<std::string>().substr(0, 64);
        Later([chord, token]() {
            // DovahMenu 0.2.3 added FindKeyOwner and GetHotkey at the end of its table. An empty chord
            // only asks for DovahMenu's own key.
            const auto* menu = DOVAHMENU_API::RequestApi();  // the built-in list may have been disabled after registration
            const bool available = menu && menu->hostVersionNumber >= 203 && menu->FindKeyOwner;
            const char* owner = available && !chord.empty() ? menu->FindKeyOwner(chord.c_str()) : nullptr;
            const char* hubKey = available && menu->GetHotkey ? menu->GetHotkey() : nullptr;
            const Json reply{ { "available", available }, { "owner", owner ? std::string(owner, strnlen(owner, 128)) : std::string() },
                { "hubKey", hubKey ? std::string(hubKey, strnlen(hubKey, 40)) : std::string() } };
            Core::RunScript("window.dovahhubKeyOwnerReply && window.dovahhubKeyOwnerReply(" + Dump(token) + "," + Dump(reply) + ");");
        });
    }

    bool HasModule(std::string_view a_id)
    {
        return Modules::Modules().Find(a_id).has_value();
    }

    bool CapturesInPictures(std::string_view a_id)
    {
        const auto module = Modules::Modules().Find(a_id);
        return Modules::CapturesInPictures(a_id, module ? &*module : nullptr);
    }

    bool HasModuleTab(std::string_view a_id)
    {
        const auto module = Modules::Modules().Find(a_id);
        return module && !module->tab.empty();
    }

    void OnModuleSections(const char* a_payload)
    {
        const auto request = Json::parse(a_payload ? a_payload : "", nullptr, false);
        if (!request.is_object()) {
            return;
        }
        const auto text = [&](const char* a_key, std::size_t a_max) { return request.contains(a_key) && request[a_key].is_string() ? request[a_key].get<std::string>().substr(0, a_max) : std::string(); };
        const auto tab = text("tab", 16);
        const auto token = text("token", 64);
        if (std::find(std::begin(Modules::kSectionTabs), std::end(Modules::kSectionTabs), tab) == std::end(Modules::kSectionTabs) ||
            !std::all_of(token.begin(), token.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_'; })) {
            return;
        }
        const auto refId = request.contains("refId") && request["refId"].is_number_unsigned() ? request["refId"].get<std::uint32_t>() : 0u;
        const auto name = text("name", 120);
        const auto race = text("race", 120);
        const auto raceKey = text("raceKey", 120);  // DHUB-108: which entry, when two share a name and race
        // The Family page: who the person is to the player (DHR family gallery).
        auto role = text("role", 8);
        if (role != "spouse" && role != "child" && role != "parent") role.clear();
        Later([tab, token, refId, name, race, raceKey, role]() {
            Json ask{ { "tab", tab }, { "language", Core::LanguageCode() } };
            if (tab == "character") {
                ask["actor"] = "player";
            } else if (tab == "companions") {
                ask["actor"] = Core::ActorKey(refId);
            } else if (tab == "people" || tab == "family") {
                // The API's key form, as the reads (and GetFamilyJson) give it.
                const auto key = Core::ActorKey(refId);
                ask["actor"] = key.empty() ? key : ApiKey(key);
                if (tab == "family") ask["role"] = role.empty() ? std::string("parent") : role;
            } else if (tab == "familyGallery") {
                // DHUB-110: a block about nobody in particular, so no "actor".
            } else {
                ask["actor"] = name;
                ask["race"] = race;
                // DHUB-108: stable keys beside the names, so a module can match what it computes from an actor in a fight.
                const auto keys = Core::BestiaryKeys(name, race, raceKey);
                if (!keys.first.empty()) ask["raceKey"] = keys.first;
                if (!keys.second.empty()) ask["baseKey"] = keys.second;
            }
            const auto payload = Dump(ask);
            Json blocks = Json::array();
            const bool gallery = tab == "familyGallery";
            if (gallery || !DovahHub::JsonRead::Value(ask, "actor", std::string()).empty()) {
                for (const auto& module : Modules::Modules().List()) {
                    const auto section = module.sections.find(tab);
                    if (section == module.sections.end()) {
                        continue;
                    }
                    const Modules::Registry::Call call{ Modules::Modules(), module.handle };  // DHUB-159
                    const char* raw = !call ? nullptr : module.onRequest("section", payload.c_str(), module.user);
                    if (gallery) {
                        // DHUB-110: shields, cleaned; DovahHub draws each one with GetArmsSvg itself.
                        const auto clean = raw ? Modules::CleanGallery(std::string_view(raw, strnlen(raw, Modules::kMaxSettingsBytes + 1))) : std::nullopt;
                        if (!clean) {
                            if (raw) logger::warn("DovahHub: module {} answered familyGallery with something that isn't a list of shields", module.id);
                            continue;
                        }
                        auto shields = Json::parse(*clean, nullptr, false);
                        if (shields.is_array() && !shields.empty()) blocks.push_back({ { "module", module.id }, { "title", section->second }, { "shields", std::move(shields) } });
                        continue;
                    }
                    const auto reply = raw ? Json::parse(std::string_view(raw, strnlen(raw, Modules::kMaxSettingsBytes + 1)), nullptr, false) : Json();
                    if (!reply.is_array()) {
                        if (raw) {
                            logger::warn("DovahHub: module {} answered section {} with something that isn't a list of rows", module.id, tab);
                        }
                        continue;
                    }
                    Json rows = Json::array();
                    const auto field = [](const Json& a_row, const char* a_key, std::size_t a_max) {
                        if (!a_row.contains(a_key)) return std::string();
                        const auto& value = a_row[a_key];
                        return (value.is_string() ? value.get<std::string>() : value.is_number() || value.is_boolean() ? value.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) : std::string()).substr(0, a_max);
                    };
                    for (const auto& row : reply) {
                        if (rows.size() >= 16 || !row.is_object()) {
                            continue;
                        }
                        auto label = field(row, "label", 40);
                        if (!label.empty()) {
                            Json out{ { "label", std::move(label) }, { "value", field(row, "value", 120) } };
                            // A row may be a button: the page sends "sectionAction" with this slug through the module relay.
                            const auto action = field(row, "action", 33);
                            if (!action.empty() && action.size() <= 32 &&
                                std::all_of(action.begin(), action.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_'; })) {
                                out["action"] = action;
                            }
                            rows.push_back(std::move(out));
                        }
                    }
                    if (!rows.empty()) {
                        blocks.push_back({ { "module", module.id }, { "title", section->second }, { "actor", ask["actor"] }, { "rows", std::move(rows) } });
                    }
                }
            }
            Core::RunScript("window.dovahhubModuleSectionsReply && window.dovahhubModuleSectionsReply(" + Dump(token) + "," + Dump(tab) + "," + Dump(blocks) + ");");
        });
    }

    void OnModuleFiles(const char* a_payload)
    {
        const auto request = Json::parse(a_payload ? a_payload : "", nullptr, false);
        if (!request.is_object() || !request.contains("module") || !request["module"].is_string()) {
            return;
        }
        const auto id = request["module"].get<std::string>().substr(0, 40);
        // Read off the game thread; the script goes back through the task queue. DHUB-184: on one shared worker, not a
        // thread per call; past 16 waiting the page is told at once instead.
        struct ModuleFileReads {};
        const bool queued = DovahHub::WorkQueue::Shared<1, 16, ModuleFileReads>().Post([id]() {
            namespace fs = std::filesystem;
            Json files{ { "html", "" }, { "css", Json::array() }, { "js", Json::array() } };
            // API review L5: whatever goes wrong reading the files, the page still gets an answer (with an error) and
            // the log says why, rather than the tab waiting on "Loading..." forever.
            const bool answered = DovahHub::Boundary::Run("reading an add-on's page files", [&]() {
            const auto module = Modules::Modules().Find(id);
            if (!module || module->tab.empty()) {
                files["error"] = "no such module";
            } else {
                const auto dir = Core::ViewDirectory() / Utf8Path(module->pageDir).make_preferred();
                std::size_t total = 0;
                const auto read = [&](const fs::path& a_file, std::string& a_out) {
                    std::error_code error;
                    const auto size = fs::file_size(a_file, error);
                    if (error || size > kMaxFileBytes || total + size > kMaxPageBytes) {
                        if (!error) {
                            logger::warn("DovahHub: module {}: {} is too big; left out", id, PathUtf8(a_file.filename()));
                        }
                        return false;
                    }
                    std::ifstream in(a_file, std::ios::binary);
                    if (!in) {  // DHUB-282: there but not readable: left out, with a line, not sent as empty
                        logger::warn("DovahHub: module {}: {} couldn't be opened; left out", id, PathUtf8(a_file.filename()));
                        return false;
                    }
                    a_out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
                    total += a_out.size();
                    return true;
                };
                std::string html;
                if (!read(dir / "index.html", html)) {
                    files["error"] = "no index.html in " + module->pageDir;
                }
                files["html"] = html;
                std::vector<fs::path> styles, scripts;
                EachEntry(dir, [&](const fs::directory_entry& entry) {
                    std::error_code entryError;
                    if (!entry.is_regular_file(entryError)) {
                        return;
                    }
                    const auto extension = Lower(PathUtf8(entry.path().extension()));
                    if (extension == ".css") {
                        styles.push_back(entry.path());
                    } else if (extension == ".js") {
                        scripts.push_back(entry.path());
                    }
                });
                std::sort(styles.begin(), styles.end());
                std::sort(scripts.begin(), scripts.end());
                for (const auto& file : styles) {
                    if (std::string text; read(file, text)) {
                        files["css"].push_back({ { "name", PathUtf8(file.filename()) }, { "text", text } });
                    }
                }
                for (const auto& file : scripts) {
                    if (std::string text; read(file, text)) {
                        files["js"].push_back({ { "name", PathUtf8(file.filename()) }, { "text", text } });
                    }
                }
                logger::info("DovahHub: module {} page: {} bytes of html, {} css, {} js from {}", id, html.size(), files["css"].size(), files["js"].size(), module->pageDir);
            }
            });
            if (!answered) {
                files = Json{ { "html", "" }, { "css", Json::array() }, { "js", Json::array() }, { "error", "its page files couldn't be read (see DovahHub.log)" } };
            }
            auto script = "window.dovahhubModuleFilesLoaded && window.dovahhubModuleFilesLoaded(" + Dump(id) + "," + Dump(files) + ");";
            Later([script = std::move(script)]() { Core::RunScript(script); });
        });
        if (!queued) {
            logger::warn("DovahHub: module {} page not read: too many page reads are waiting", id);
            const Json files{ { "html", "" }, { "css", Json::array() }, { "js", Json::array() }, { "error", "busy" } };
            auto script = "window.dovahhubModuleFilesLoaded && window.dovahhubModuleFilesLoaded(" + Dump(id) + "," + Dump(files) + ");";
            Later([script = std::move(script)]() { Core::RunScript(script); });
        }
    }

    // Listeners are told on the game thread, as DovahHub_API.h promises: from here when this is it, otherwise
    // from a UI task on it.
    void Dispatch(std::uint32_t a_type, const std::string& a_json)
    {
        GameThread::Run([a_type, json = a_json]() {
            // DHUB-215: Heraldry listened to "DovahHub" for its family; it is inside DovahHub now, so it is told in-process
            if (a_type == DOVAHHUB_API::kMsgFamilyChanged) dovah::Herald::Feature::FamilyChanged();
            // DHUB-217: and Keepsakes' letters listened to it for its story messages
            if (a_type == DOVAHHUB_API::kMsgStoryEvent) keepsakes::feature::StoryEvent(json);
            if (auto* messaging = SKSE::GetMessagingInterface()) {
                messaging->Dispatch(a_type, const_cast<char*>(json.c_str()), static_cast<std::uint32_t>(json.size() + 1), nullptr);
            }
        }, g_gameThread.load());
    }
}

extern "C" __declspec(dllexport) const void* DovahHub_RequestApi(std::uint32_t a_version)
{
    return a_version == DOVAHHUB_API::kApiVersion1 ? DovahHub::ModuleHost::Table() : nullptr;
}
