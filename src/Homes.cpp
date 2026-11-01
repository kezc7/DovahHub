#include "pch.h"
#include "Homes.h"
#include <atomic>
#include <mutex>
#include <set>
#include <string_view>

#ifdef GetObject
#    undef GetObject
#endif

namespace DovahHub::Homes
{
    namespace
    {
        using Json = nlohmann::json;
        Helpers helpers;
        std::mutex mutex;
        std::atomic<bool> ready{ false };
        std::atomic<std::uint64_t> epoch{ 1 };
        std::map<std::string, Storage::Visit> visits;  // home location key -> your last visit
        std::map<std::string, Storage::HiddenHome> hidden; // homes the player chose to hide
        bool loadedRecord = false;
        std::vector<RE::FormID> actorIds;     // every actor reference, found once per game start

        std::string Name(const RE::TESForm* form)
        {
            const char* name = form ? form->GetName() : nullptr;
            return name ? std::string(name) : std::string{};
        }

        std::string Name(RE::Actor* actor)
        {
            const char* name = actor ? actor->GetDisplayFullName() : nullptr;
            if (!name || !*name) name = actor ? actor->GetName() : nullptr;
            return name ? std::string(name) : std::string("Unknown NPC");
        }

        bool IsHouse(const RE::BGSLocation* location)
        {
            return location && location->HasKeywordString("LocTypePlayerHouse");
        }

        // The player-house location this location is, or is inside.
        const RE::BGSLocation* HouseOf(const RE::BGSLocation* location)
        {
            for (int depth = 0; location && depth < 8; ++depth, location = location->parentLoc) {
                if (IsHouse(location)) return location;
            }
            return nullptr;
        }

        std::string HoldOf(const RE::BGSLocation* location)
        {
            for (int depth = 0; location && depth < 8; ++depth, location = location->parentLoc) {
                if (location->HasKeywordString("LocTypeHold")) return Name(location);
            }
            return {};
        }

        class Sink final : public RE::BSTEventSink<RE::TESActorLocationChangeEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::TESActorLocationChangeEvent* e, RE::BSTEventSource<RE::TESActorLocationChangeEvent>*) override
            {
                if (e && e->actor && e->actor->IsPlayerRef() && ready.load()) {
                    const auto id = e->newLoc ? e->newLoc->GetFormID() : 0;
                    const auto boundary = epoch.load();
                    SKSE::GetTaskInterface()->AddTask([id, boundary]() {
                        if (!ready.load() || boundary != epoch.load()) return;
                        const auto* house = HouseOf(RE::TESForm::LookupByID<RE::BGSLocation>(id));
                        if (!house || !helpers.key) return;
                        double days = 0;
                        if (const auto* calendar = RE::Calendar::GetSingleton()) days = calendar->GetDaysPassed();
                        const std::lock_guard lock{ mutex };
                        if (visits.size() < 64 || visits.count(helpers.key(house))) visits[helpers.key(house)] = { days, helpers.date ? helpers.date() : std::string{} };
                    });
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        } sink;

        const std::vector<RE::FormID>& ActorIds()
        {
            if (actorIds.empty()) {
                const auto& [map, mapLock] = RE::TESForm::GetAllForms();
                const RE::BSReadLockGuard guard{ mapLock };
                if (map) {
                    for (const auto& entry : *map) {
                        if (entry.second && entry.second->GetFormType() == RE::FormType::ActorCharacter) actorIds.push_back(entry.first);
                    }
                }
            }
            return actorIds;
        }
    }

    void Configure(Helpers value)
    {
        helpers = std::move(value);
        if (auto* source = RE::ScriptEventSourceHolder::GetSingleton()) {
            source->AddEventSink<RE::TESActorLocationChangeEvent>(&sink);
        }
    }

    void SetReady(bool value) { ready = value; }

    namespace
    {
        RE::TESQuest* QuestNamed(std::string_view editor)
        {
            if (auto* quest = RE::TESForm::LookupByEditorID<RE::TESQuest>(editor)) return quest;
            if (auto* data = RE::TESDataHandler::GetSingleton()) {
                for (auto* quest : data->GetFormArray<RE::TESQuest>()) {
                    if (quest && quest->GetFormEditorID() && editor == quest->GetFormEditorID()) return quest;
                }
            }
            return nullptr;
        }

        // Hearthfire records bought plots in BYOHHouseBuildingScript.houseOwned (indexed like
        // HouseLocations) and never sets a cell owner. Read-only.
        std::set<const RE::BGSLocation*> HearthfirePlots()
        {
            std::set<const RE::BGSLocation*> plots;
            auto* quest = QuestNamed("BYOHHouseBuilding");
            auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
            if (!quest || !policy) return plots;
            const auto handle = policy->GetHandleForObject(RE::TESQuest::FORMTYPE, quest);
            RE::BSTSmartPointer<RE::BSScript::Object> script;
            if (handle == policy->EmptyHandle() || !vm->FindBoundObject(handle, "BYOHHouseBuildingScript", script) || !script) return plots;
            const auto* owned = script->GetProperty("houseOwned");
            const auto* places = script->GetProperty("HouseLocations");
            if (!owned || !places || !owned->IsArray() || !places->IsArray()) return plots;
            const auto flags = owned->GetArray();
            const auto locations = places->GetArray();
            if (!flags || !locations) return plots;
            const auto count = (std::min)(flags->size(), locations->size());
            for (std::uint32_t i = 0; i < count; ++i) {
                const auto& flag = (*flags)[i];
                if (!flag.IsBool() || !flag.GetBool()) continue;
                if (auto* location = (*locations)[i].Unpack<RE::BGSLocation*>()) plots.insert(location);
            }
            return plots;
        }

        bool Within(const RE::BGSLocation* location, const std::set<const RE::BGSLocation*>& places, int maxDepth = 8)
        {
            for (int depth = 0; location && depth < maxDepth; ++depth, location = location->parentLoc) {
                if (places.count(location)) return true;
            }
            return false;
        }

        bool HasSleepFurniture(const RE::TESObjectCELL* cell)
        {
            if (!cell) return false;
            bool found = false;
            cell->ForEachReference([&found](RE::TESObjectREFR* reference) {
                const auto* base = reference ? reference->GetBaseObject() : nullptr;
                const auto* furniture = base ? base->As<RE::TESFurniture>() : nullptr;
                if (furniture && furniture->furnFlags.any(RE::TESFurniture::ActiveMarker::kCanSleep)) {
                    found = true;
                    return RE::BSContainer::ForEachResult::kStop;
                }
                return RE::BSContainer::ForEachResult::kContinue;
            });
            return found;
        }

        RE::TESFaction* PlayerFaction()
        {
            if (auto* defaults = RE::BGSDefaultObjectManager::GetSingleton()) {
                return defaults->GetObject<RE::TESFaction>(RE::DEFAULT_OBJECT::kPlayerFaction);
            }
            return nullptr;
        }

        // A home is yours when a room belongs to you, PlayerFaction or a Hearthfire plot you bought.
        // A room owned by one of your factions is only a possible home, and only with a bed in it,
        // so guild halls don't turn up.
        std::map<const RE::BGSLocation*, std::string> OwnedHouses(RE::TESDataHandler* data, RE::PlayerCharacter* player,
                                                                   const RE::TESNPC* base, bool log = false)
        {
            std::map<const RE::BGSLocation*, std::string> owned;
            std::set<const RE::BGSLocation*> houses;
            const auto plots = HearthfirePlots();
            const auto* playerFaction = PlayerFaction();
            unsigned byYou = 0, byPlayerFaction = 0, byMemberFaction = 0, byPlot = 0;
            for (auto* cell : data->interiorCells) {
                if (!cell || !cell->IsInteriorCell()) continue;
                const auto* house = HouseOf(cell->GetLocation());
                if (!house) continue;
                houses.insert(house);
                auto* owner = cell->GetOwner();
                auto* faction = owner ? owner->As<RE::TESFaction>() : nullptr;
                if (owner && owner == base) {
                    owned[house] = "confirmed";
                    ++byYou;
                } else if (faction && faction == playerFaction) {
                    owned[house] = "confirmed";
                    ++byPlayerFaction;
                // The plot and the house straight inside it, not every house location under it.
                } else if (Within(house, plots, 2)) {
                    owned[house] = "confirmed";
                    ++byPlot;
                } else if (faction && faction != playerFaction && player->IsInFaction(faction) && HasSleepFurniture(cell)) {
                    if (!owned.contains(house)) owned[house] = "possible";
                    ++byMemberFaction;
                }
            }
            if (log) {
                logger::info("DovahHub: homes: {} player-house location(s), {} matches (player rooms {}, PlayerFaction rooms {}, member-faction beds {}, Hearthfire plots {} of {} bought)",
                    houses.size(), owned.size(), byYou, byPlayerFaction, byMemberFaction, byPlot, plots.size());
            }
            return owned;
        }
    }

    std::vector<std::pair<std::string, std::string>> Owned()
    {
        std::vector<std::pair<std::string, std::string>> list;
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* data = RE::TESDataHandler::GetSingleton();
        auto* base = player ? player->GetActorBase() : nullptr;
        if (!ready.load() || !data || !base || !helpers.key) return list;
        const auto owned = OwnedHouses(data, player, base);
        const std::lock_guard lock{ mutex };
        for (const auto& entry : owned) {
            const auto* house = entry.first;
            const auto key = helpers.key(house);
            // Your Story takes these as facts, so possible homes are left out.
            if (entry.second == "confirmed" && !hidden.contains(key)) list.emplace_back(key, Name(house));
        }
        return list;
    }

    Json Snapshot()
    {
        Json result{ { "available", false }, { "homes", Json::array() }, { "hidden", Json::array() }, { "epoch", epoch.load() } };
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* data = RE::TESDataHandler::GetSingleton();
        auto* base = player ? player->GetActorBase() : nullptr;
        if (!ready.load() || !player || !player->Is3DLoaded() || !data || !base || !helpers.key) return result;
        result["available"] = true;

        const auto owned = OwnedHouses(data, player, base, true);
        {
            const std::lock_guard lock{ mutex };
            for (const auto& [key, excluded] : hidden) {
                result["hidden"].push_back({ { "key", key }, { "name", excluded.name }, { "hold", excluded.hold } });
            }
        }

        // Who is in each of them now, among the people you know.
        std::map<const RE::BGSLocation*, Json> residents;
        const auto family = helpers.family ? helpers.family() : std::map<std::uint32_t, std::string>{};
        for (const auto id : ActorIds()) {
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
            if (!actor || actor == player || actor->IsDead() || actor->IsDisabled() || actor->IsDeleted()) continue;
            const auto* house = HouseOf(actor->GetCurrentLocation());
            if (!house || !owned.contains(house)) continue;
            const auto role = family.find(actor->GetFormID());
            const bool following = actor->IsPlayerTeammate();
            if (role == family.end() && !following && !(helpers.known && helpers.known(actor))) continue;
            auto& list = residents[house];
            if (!list.is_array()) list = Json::array();
            if (list.size() >= 24) continue;
            list.push_back({ { "id", helpers.key(actor) }, { "refId", actor->GetFormID() }, { "name", Name(actor) },
                { "role", role != family.end() ? role->second : std::string(following ? "following" : "here") } });
        }

        const auto* here = HouseOf(player->GetCurrentLocation());
        const std::lock_guard lock{ mutex };
        for (const auto& [house, confidence] : owned) {
            const auto key = helpers.key(house);
            if (hidden.contains(key)) continue;
            const auto visit = visits.find(key);
            // A possible home (a bed owned by a faction you're in) only once you've been inside: listing
            // houses you haven't found gave them away.
            if (confidence != "confirmed" && visit == visits.end() && house != here) continue;
            Json people = residents.count(house) ? residents[house] : Json::array();
            result["homes"].push_back({ { "key", key }, { "name", Name(house) }, { "hold", HoldOf(house) }, { "here", house == here },
                { "confidence", confidence },
                { "lastVisit", visit != visits.end() ? Json{ { "days", visit->second.days }, { "date", visit->second.date } } : Json(nullptr) },
                { "people", std::move(people) } });
        }
        std::sort(result["homes"].begin(), result["homes"].end(), [](const Json& a, const Json& b) { return a["name"].get<std::string>() < b["name"].get<std::string>(); });
        return result;
    }

    std::string Change(std::string_view payload)
    {
        if (payload.size() > 4096) return "Homes request is too large.";
        try {
            const auto data = Json::parse(payload);
            if (!data.is_object() || data.value("epoch", 0ull) != epoch.load()) return "The loaded save changed. Refresh Homes before editing.";
            const auto action = data.value("action", std::string{});
            const auto key = data.value("key", std::string{});
            if (key.empty() || key.size() > 160 || (action != "hide" && action != "restore")) return "That home action is not available.";
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* handler = RE::TESDataHandler::GetSingleton();
            auto* base = player ? player->GetActorBase() : nullptr;
            if (!ready.load() || !player || !handler || !base || !helpers.key) return "Load a save before editing Homes.";
            const auto owned = OwnedHouses(handler, player, base);
            const auto found = std::ranges::find_if(owned, [&](const auto& entry) { return helpers.key(entry.first) == key; });
            std::lock_guard lock{ mutex };
            if (action == "hide") {
                if (found == owned.end()) return "That home is no longer owned by this character.";
                if (!hidden.contains(key) && hidden.size() >= Storage::kMaxHiddenHomes) return "That's as many hidden homes as DovahHub can keep. Restore one first.";
                hidden[key] = { Name(found->first), HoldOf(found->first) };
                return {};
            }
            hidden.erase(key);
            return {};
        } catch (const std::exception&) {
            return "Invalid Homes request.";
        }
    }

    void Save(SKSE::SerializationInterface* intfc)
    {
        Storage::State state;
        {
            const std::lock_guard lock{ mutex };
            state.visits = visits;
            state.hidden = hidden;
        }
        std::string text;
        if (!Storage::Encode(state, kVersion, text) || !intfc->OpenRecord(kRecord, kVersion) ||
            !intfc->WriteRecordData(text.data(), static_cast<std::uint32_t>(text.size()))) {
            logger::error("DovahHub: Homes co-save write failed");
        }
    }

    void Load(SKSE::SerializationInterface* intfc, std::uint32_t version, std::uint32_t length)
    {
        if ((version != 1 && version != kVersion) || length > Storage::kMaxCoSaveBytes) return;
        std::string text(length, '\0');
        if (intfc->ReadRecordData(text.data(), length) != length) return;
        Storage::State parsed;
        if (!Storage::Decode(text, version, parsed)) {
            logger::warn("DovahHub: Homes co-save record rejected; existing state was preserved");
            return;
        }
        const std::lock_guard lock{ mutex };
        if (loadedRecord) return;
        visits = std::move(parsed.visits);
        hidden = std::move(parsed.hidden);
        loadedRecord = true;
    }

    void Revert()
    {
        ready = false;
        ++epoch;
        actorIds.clear();  // runtime-created actors differ per save
        const std::lock_guard lock{ mutex };
        visits.clear();
        hidden.clear();
        loadedRecord = false;
    }
}
