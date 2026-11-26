#include "pch.h"
#include "AtlasImpl.h"
#include "GameThread.h"
#include "HubView.h"
#include "FormKeys.h"
#include "Worlds.h"
#include "JsonRead.h"
#include "JsEscape.h"
#include "ModuleHost.h"
#include "ModuleRegistry.h"
#include "ApiKey.h"
#include "Biography.h"
#include "Homes.h"
#include "MapLayers.h"

// DHUB-195: moved from main.cpp's hub/Atlas.inc as it was, into a translation unit of its own.
namespace DovahHub
{
    // The names this section used in main.cpp.
    using DovahHub::HubView::g_saveReady;
    using DovahHub::HubView::g_viewApi;
    using DovahHub::HubView::g_view;
    using DovahHub::HubView::PageShowing;
    using DovahHub::FormKeys::FormKey;
    using DovahHub::FormKeys::FormFromKey;
    using DovahHub::Worlds::RootWorld;

    // ---- DHUB-95/96 (and the layer host for DHUB-97/98): the Map's layers and the trail -------------------------
    // The rules are AtlasState.h's. Here: a sample of the player's position every 3 seconds outdoors (the wardrobe poll,
    // on the game thread), the session per load, the co-save record, and the page's layers: Your Story's moments and
    // Homes at their places' map markers, and the trail. Positions are world units; the page projects them.
    namespace AtlasImpl
    {
        using namespace DovahHub::Atlas;
        using Json = nlohmann::json;

        constexpr std::uint32_t kRecord = 0x41544C53;  // ATLS
        constexpr std::uint32_t kMaxBytes = 4 * 1024 * 1024;
        constexpr int kSampleTicks = 10;  // the wardrobe poll is 300 ms: a sample every 3 seconds

        std::mutex mutex;  // the game thread and the co-save
        State state;
        std::atomic<std::uint64_t> epoch{ 1 };
        int ticks = 0;  // game thread

        std::string RootWorldKey(RE::TESWorldSpace* a_world)
        {
            auto* root = RootWorld(a_world);
            return root ? FormKey(root) : std::string();
        }

        // A place's map marker: its position and root worldspace key, from the location or a parent of it.
        bool MarkerOf(std::string_view a_locationKey, RE::NiPoint3& a_at, std::string& a_world)
        {
            auto* location = FormFromKey(a_locationKey) ? FormFromKey(a_locationKey)->As<RE::BGSLocation>() : nullptr;
            for (int depth = 0; location && depth < 4; ++depth, location = location->parentLoc) {
                const auto marker = location->worldLocMarker.get();
                if (!marker) continue;
                auto* world = marker->GetWorldspace();
                if (!world) continue;
                a_at = marker->GetPosition();
                a_world = RootWorldKey(world);
                return !a_world.empty();
            }
            return false;
        }

        void Tick()
        {
            if (++ticks < kSampleTicks) return;
            ticks = 0;
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* ui = RE::UI::GetSingleton();
            if (!g_saveReady.load() || !player || !player->Is3DLoaded() || (ui && (ui->GameIsPaused() || ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME)))) return;
            auto* cell = player->GetParentCell();
            auto* world = player->GetWorldspace();
            if (!cell || !cell->IsExteriorCell() || !world) return;  // an interior counts as the door you came in by
            const auto key = RootWorldKey(world);
            const auto at = player->GetPosition();
            auto* calendar = RE::Calendar::GetSingleton();
            const std::lock_guard lock{ mutex };
            Sample(state, key, at.x, at.y, calendar ? calendar->GetDaysPassed() : 0.0);
        }

        Json LayerList()
        {
            Json list = Json::array();
            list.push_back({ { "id", "story" }, { "source", "hub" }, { "default", true } });
            list.push_back({ { "id", "homes" }, { "source", "hub" }, { "default", true } });
            list.push_back({ { "id", "trail" }, { "source", "hub" }, { "default", true } });
            list.push_back({ { "id", "session" }, { "source", "hub" }, { "default", false } });
            list.push_back({ { "id", "kills" }, { "source", "hub" }, { "default", true } });       // DHUB-98
            list.push_back({ { "id", "parchment" }, { "source", "hub" }, { "default", false } });  // DHUB-98: a style
            return list;
        }

        // Extra layers from siblings (DHUB-97) add themselves here.
        std::function<void(const std::string&, Json&)> g_moduleLayers;

        // DHUB-98: one provider answer, shared by the Map and by other mods (GetMapPinsJson, for DovahHUD's compass), so
        // a mod describes its positions once. Kept for 2 seconds per layer and world; a "mapLayerChanged" push or the
        // Map asking takes a fresh one. Game thread.
        struct Answer
        {
            Json clean;
            std::uint64_t when = 0;
        };
        std::map<std::string, Answer> answers;  // "<module>.<layer>|<world>"
        constexpr std::uint64_t kAnswerFreshMs = 2000;

        Json Provider(const DovahHub::Modules::Module& a_module, const std::string& a_layer, const std::string& a_world, bool a_fresh)
        {
            const auto id = a_module.id + "." + a_layer;
            const auto key = id + "|" + a_world;
            const auto now = GetTickCount64();
            if (!a_fresh) {
                if (const auto it = answers.find(key); it != answers.end() && now - it->second.when < kAnswerFreshMs) return it->second.clean;
            }
            Json clean = DovahHub::MapLayers::Clean(Json());
            if (a_module.onRequest) {
                const Json ask{ { "layer", a_layer }, { "worldspace", DovahHub::ApiKey(a_world) }, { "language", DovahHub::Core::LanguageCode() } };
                const auto payload = ask.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
                const DovahHub::Modules::Registry::Call call{ DovahHub::Modules::Modules(), a_module.handle };  // DHUB-159
                const char* raw = !call ? nullptr : a_module.onRequest("mapLayer", payload.c_str(), a_module.user);
                const auto reply = raw ? Json::parse(std::string_view(raw, strnlen(raw, DovahHub::Modules::kMaxPushBytes)), nullptr, false) : Json();
                clean = DovahHub::MapLayers::Clean(reply);
            }
            clean["id"] = id;
            if (answers.size() > 256) answers.clear();
            answers[key] = { clean, now };
            return clean;
        }

        // DHUB-98: GetMapPinsJson. The player's root worldspace when a_world is empty. Game thread.
        std::string PinsJson(std::string a_world)
        {
            if (a_world.empty()) {
                auto* player = RE::PlayerCharacter::GetSingleton();
                a_world = player ? RootWorldKey(player->GetWorldspace()) : std::string();
            } else if (auto* form = FormFromKey(a_world)) {
                a_world = RootWorldKey(form->As<RE::TESWorldSpace>());  // Core::MapPinsJson made it DovahHub's key form
            }
            Json out = { { "worldspace", a_world.empty() ? std::string() : DovahHub::ApiKey(a_world) }, { "layers", Json::array() } };
            if (a_world.empty()) return out.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
            for (const auto& module : DovahHub::Modules::Modules().List()) {
                for (const auto& [layer, title] : module.mapLayers) {
                    auto clean = Provider(module, layer, a_world, false);
                    clean["module"] = module.id;
                    clean["layer"] = layer;
                    clean["title"] = title;
                    out["layers"].push_back(std::move(clean));
                }
            }
            return out.dump(-1, ' ', false, Json::error_handler_t::replace);
        }

        // DHUB-98: a kill, for the "Where you fight" heat map (from the Kill Log's own record of kills).
        void NoteKill(RE::Actor* a_victim)
        {
            auto* world = a_victim ? a_victim->GetWorldspace() : nullptr;
            if (!world) return;  // interiors have no map
            const auto key = RootWorldKey(world);
            const auto at = a_victim->GetPosition();
            const std::lock_guard lock{ mutex };
            Kill(state, key, at.x, at.y);
        }

        void Send(const std::string& a_world)
        {
            if (!g_viewApi || !PageShowing()) return;
            Json out = { { "epoch", epoch.load() }, { "world", a_world }, { "list", LayerList() }, { "layers", Json::object() },
                         { "story", Json::array() }, { "homes", Json::array() } };
            {
                const std::lock_guard lock{ mutex };
                for (const auto& layer : out["list"]) {
                    const auto id = layer["id"].get<std::string>();
                    out["layers"][id] = LayerOn(state, id, layer["default"].get<bool>());
                }
                out["trail"] = TrailJson(state, a_world);
                out["kills"] = KillsJson(state, a_world);
                out["sessions"] = SessionsJson(state);
            }
            for (auto& session : out["sessions"]) {
                session["startDate"] = DovahHub::Core::GameDate(DovahHub::JsonRead::Value(session, "start", 0.0));
                session["endDate"] = DovahHub::Core::GameDate(DovahHub::JsonRead::Value(session, "end", 0.0));
            }
            // Your Story: one pin per moment whose place has a map marker in this world.
            for (const auto& event : DovahHub::Biography::Located(400)) {
                RE::NiPoint3 at;
                std::string world;
                if (!MarkerOf(DovahHub::JsonRead::Value(event, "locationId", std::string()), at, world) || world != a_world) continue;
                out["story"].push_back({ { "x", at.x }, { "y", at.y }, { "id", event["id"] }, { "kind", event["kind"] }, { "subject", event["subject"] },
                                         { "detail", event["detail"] }, { "location", event["location"] }, { "date", event["date"] } });
            }
            // Homes, with who is there now.
            const auto homes = DovahHub::Homes::Snapshot();
            for (const auto& home : DovahHub::JsonRead::Value(homes, "homes", Json::array())) {
                RE::NiPoint3 at;
                std::string world;
                if (!MarkerOf(DovahHub::JsonRead::Value(home, "key", std::string()), at, world) || world != a_world) continue;
                Json people = Json::array();
                for (const auto& person : DovahHub::JsonRead::Value(home, "people", Json::array())) people.push_back(DovahHub::JsonRead::Value(person, "name", std::string()));
                out["homes"].push_back({ { "x", at.x }, { "y", at.y }, { "name", home["name"] }, { "people", std::move(people) }, { "here", DovahHub::JsonRead::Value(home, "here", false) } });
            }
            // DHUB-97: other mods' layers, asked on the game thread while on; they answer from positions they keep.
            out["modules"] = Json::array();
            for (const auto& module : DovahHub::Modules::Modules().List()) {
                for (const auto& [layer, title] : module.mapLayers) {
                    const auto id = module.id + "." + layer;
                    bool on = true;
                    {
                        const std::lock_guard lock{ mutex };
                        on = LayerOn(state, id, true);
                    }
                    out["list"].push_back({ { "id", id }, { "source", module.id }, { "title", title }, { "moduleTitle", module.tab.empty() ? module.id : module.tab }, { "default", true } });
                    out["layers"][id] = on;
                    if (!on || a_world.empty()) continue;
                    auto clean = Provider(module, layer, a_world, true);
                    clean["title"] = title;
                    out["modules"].push_back(std::move(clean));
                }
            }
            if (g_moduleLayers) g_moduleLayers(a_world, out);
            DovahHub::Core::RunScript("window.dovahhubSetAtlas && window.dovahhubSetAtlas(" + out.dump(-1, ' ', false, Json::error_handler_t::replace) + ");");
        }

        void Change(const std::string& a_payload)
        {
            const auto request = Json::parse(a_payload, nullptr, false);
            if (!request.is_object()) return;
            const auto world = DovahHub::JsonRead::Value(request, "world", std::string());
            if (DovahHub::JsonRead::Value(request, "action", std::string()) == "layer") {
                const auto id = DovahHub::JsonRead::Value(request, "id", std::string());
                const std::lock_guard lock{ mutex };
                SetLayer(state, id, DovahHub::JsonRead::Value(request, "on", false));
            }
            if (world.size() <= 120) Send(world);  // an empty world still gets the session list (Journey > Sessions)
        }

        // ---- co-save ----------------------------------------------------------------------------------------------
        void Save(SKSE::SerializationInterface* a_intfc)
        {
            const std::lock_guard lock{ mutex };
            Settle(state);
            Cap(state);
            const auto text = Encode(state);
            if (text.size() > kMaxBytes || !a_intfc->OpenRecord(kRecord, 1) || !a_intfc->WriteRecordData(text.data(), static_cast<std::uint32_t>(text.size()))) {
                logger::error("DovahHub: atlas co-save write failed");
            }
        }

        void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version, std::uint32_t a_length)
        {
            if (a_version != 1 || a_length > kMaxBytes) return;
            std::string text(a_length, '\0');
            State loaded;
            if (a_intfc->ReadRecordData(text.data(), a_length) != a_length || !Decode(text, loaded)) {
                logger::warn("DovahHub: invalid atlas co-save record ignored");
                return;
            }
            const std::lock_guard lock{ mutex };
            state = std::move(loaded);
            logger::info("DovahHub: atlas loaded: {} sessions, {} trail points, {} grid cells", state.sessions.size(), PointCount(state), state.grid.size());
        }

        void Revert()
        {
            const std::lock_guard lock{ mutex };
            state = {};
            epoch.fetch_add(1);
        }

        void AfterLoad()
        {
            auto* calendar = RE::Calendar::GetSingleton();
            const std::lock_guard lock{ mutex };
            BeginSession(state, calendar ? calendar->GetDaysPassed() : 0.0);
            ticks = 0;
            answers.clear();
        }
    }

    void OnWebAtlasGet(const char* a_payload)
    {
        const std::string payload = a_payload ? a_payload : "";
        DovahHub::GameThread::Defer([payload]() { AtlasImpl::Change(payload); });
    }

    void OnWebAtlasChange(const char* a_payload)
    {
        const std::string payload = a_payload ? a_payload : "";
        DovahHub::GameThread::Defer([payload]() { AtlasImpl::Change(payload); });
    }
}
