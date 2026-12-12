#include "pch.h"
#include "GameThread.h"
#include "Homes.h"
#include "Biography.h"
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
        std::map<std::string, Storage::HiddenHome> confirmed;
        bool loadedRecord = false;
        std::map<std::string, std::string> verdicts;  // home location key -> the last reason logged for it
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

        void RememberHere(RE::PlayerCharacter* a_player);  // below, with the ownership rules

        class Sink final : public RE::BSTEventSink<RE::TESActorLocationChangeEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::TESActorLocationChangeEvent* e, RE::BSTEventSource<RE::TESActorLocationChangeEvent>*) override
            {
                if (e && e->actor && e->actor->IsPlayerRef() && ready.load()) {
                    const auto id = e->newLoc ? e->newLoc->GetFormID() : 0;
                    const auto boundary = epoch.load();
                    DovahHub::GameThread::Defer([id, boundary]() {
                        if (!ready.load() || boundary != epoch.load()) return;
                        const auto* house = HouseOf(RE::TESForm::LookupByID<RE::BGSLocation>(id));
                        if (!house || !helpers.key) return;
                        double days = 0;
                        if (const auto* calendar = RE::Calendar::GetSingleton()) days = calendar->GetDaysPassed();
                        {
                            const std::lock_guard lock{ mutex };
                            if (visits.size() < 64 || visits.count(helpers.key(house))) visits[helpers.key(house)] = { days, helpers.date ? helpers.date() : std::string{} };
                        }
                        RememberHere(RE::PlayerCharacter::GetSingleton());
                    });
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        } sink;

        std::vector<RE::FormID> ActorIds()
        {
            {
                const std::lock_guard lock{ mutex };
                if (!actorIds.empty()) return actorIds;
            }
            std::vector<RE::FormID> scanned;
            const auto& [map, mapLock] = RE::TESForm::GetAllForms();
            {
                const RE::BSReadLockGuard guard{ mapLock };
                if (map) {
                    for (const auto& entry : *map) {
                        if (entry.second && entry.second->GetFormType() == RE::FormType::ActorCharacter) scanned.push_back(entry.first);
                    }
                }
            }
            const std::lock_guard lock{ mutex };
            if (actorIds.empty()) actorIds = std::move(scanned);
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

        RE::TESFaction* PlayerFaction()
        {
            if (auto* defaults = RE::BGSDefaultObjectManager::GetSingleton()) {
                return defaults->GetObject<RE::TESFaction>(RE::DEFAULT_OBJECT::kPlayerFaction);
            }
            return nullptr;
        }

        // The names of the keys the player carries, lower case.
        std::vector<std::string> CarriedKeys(RE::PlayerCharacter* a_player)
        {
            std::vector<std::string> keys;
            if (!a_player) return keys;
            for (const auto& [object, entry] : a_player->GetInventory([](RE::TESBoundObject& a_object) { return a_object.Is(RE::FormType::KeyMaster); })) {
                if (object && entry.first > 0) keys.push_back(Storage::Lower(Name(object)));
            }
            return keys;
        }

        // The names of quests the player finished that the journal shows, lower case: a mod home acquired
        // through its own quest ("Myrwatch") shares its name.
        std::set<std::string> FinishedQuests(RE::TESDataHandler* a_data)
        {
            std::set<std::string> names;
            for (auto* quest : a_data->GetFormArray<RE::TESQuest>()) {
                if (quest && quest->IsCompleted() && Biography::JournalVisible(quest)) {
                    if (const auto name = Name(quest); !name.empty()) names.insert(Storage::Lower(name));
                }
            }
            return names;
        }

        // Acquired official houses (base game, DLC, Creation Club), bought Hearthfire plots, homes whose key
        // the player holds or whose own quest is done, and explicit mod-home confirmations. Default room
        // ownership in a mod and visits never establish acquisition. A purchase changes the room's owner in
        // the save, and the game applies that to a room only once it's loaded, so a room seen as the
        // player's while loaded is remembered (with the confirmations) for when it isn't.
        // a_why and a_cells, when given, get each owned home's reason code and every interior cell of each home.
        std::map<const RE::BGSLocation*, std::string> OwnedHouses(RE::TESDataHandler* data, RE::PlayerCharacter* player,
                                                                   const RE::TESNPC* base, bool log = false,
                                                                   std::map<const RE::BGSLocation*, std::string>* a_why = nullptr,
                                                                   std::map<const RE::BGSLocation*, std::vector<std::string>>* a_cells = nullptr)
        {
            struct Rooms
            {
                bool official = false, yours = false, yoursLoaded = false;
                std::string owner;  // another owner of its rooms, for the log
            };
            std::map<const RE::BGSLocation*, Rooms> houses;
            const auto plots = HearthfirePlots();
            const auto* playerFaction = PlayerFaction();
            for (auto* cell : data->interiorCells) {
                if (!cell || !cell->IsInteriorCell()) continue;
                const auto* house = HouseOf(cell->GetLocation());
                if (!house) continue;
                auto& rooms = houses[house];
                if (a_cells && helpers.key) (*a_cells)[house].push_back(helpers.key(cell));
                const auto* origin = cell->GetFile(0);
                // The base game, DLC and Creation Club (Severin Manor, Bloodchill Manor), not only Skyrim.esm.
                rooms.official = rooms.official || (origin && Storage::IsOfficialPlugin(origin->fileName));
                auto* owner = cell->GetOwner();
                auto* faction = owner ? owner->As<RE::TESFaction>() : nullptr;
                if (owner == base || (faction && faction == playerFaction)) {
                    rooms.yours = true;
                    rooms.yoursLoaded = rooms.yoursLoaded || cell->IsAttached();
                } else if (owner && rooms.owner.empty() && helpers.key) {
                    rooms.owner = helpers.key(owner);
                }
            }
            const auto keys = CarriedKeys(player);
            const auto quests = FinishedQuests(data);
            std::map<const RE::BGSLocation*, std::string> owned;
            unsigned counted = 0;
            for (const auto& [house, rooms] : houses) {
                const auto key = helpers.key ? helpers.key(house) : std::string{};
                const auto name = Name(house);
                Storage::Evidence evidence;
                evidence.official = rooms.official;
                evidence.playerOwnsRoom = rooms.yours;
                evidence.boughtPlot = Within(house, plots, 2);
                evidence.holdsKey = std::ranges::any_of(keys, [&](const std::string& k) { return Storage::KeyFor(k, name); });
                evidence.questDone = quests.contains(Storage::Lower(name));
                std::string verdict;
                {
                    const std::lock_guard lock{ mutex };
                    // An official room seen as the player's while loaded: kept for when it isn't loaded.
                    if (rooms.official && rooms.yoursLoaded && !key.empty() && !confirmed.contains(key) && confirmed.size() < Storage::kMaxHiddenHomes) {
                        confirmed[key] = { name, HoldOf(house) };
                        logger::info("DovahHub: homes: {} remembered as yours (its rooms were yours while loaded)", name);
                    }
                    evidence.confirmed = confirmed.contains(key);
                    const auto reason = Storage::OwnershipReason(evidence);
                    if (!reason.empty()) {
                        owned[house] = "confirmed";
                        if (a_why) (*a_why)[house] = std::string(Storage::OwnershipCode(evidence));
                        ++counted;
                    }
                    verdict = reason.empty()
                        ? std::format("doesn't count: rooms owned by {}, no key, no finished quest of that name", rooms.yours ? (rooms.official ? "you" : "you by default (a mod home)") : rooms.owner.empty() ? "no one" : rooms.owner)
                        : std::format("counts: {}", reason);
                    // One line per home, each time its verdict changes.
                    if (!key.empty() && verdicts[key] != verdict) {
                        verdicts[key] = verdict;
                        logger::info("DovahHub: homes: {} ({}, {}) {}", name.empty() ? key : name, rooms.official ? "official" : "mod", key, verdict);
                    }
                }
            }
            if (log) {
                logger::info("DovahHub: homes: {} player-house locations, {} owned ({} Hearthfire plots bought, {} keys carried)",
                    houses.size(), counted, plots.size(), keys.size());
            }
            return owned;
        }

        // On entering a home: once its room is loaded, an official home that is the player's is remembered.
        void RememberHere(RE::PlayerCharacter* a_player)
        {
            auto* cell = a_player ? a_player->GetParentCell() : nullptr;
            auto* data = RE::TESDataHandler::GetSingleton();
            const auto* base = a_player ? a_player->GetActorBase() : nullptr;
            if (!cell || !cell->IsInteriorCell() || !HouseOf(cell->GetLocation()) || !data || !base) return;
            OwnedHouses(data, a_player, base);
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

    Json OwnedDetails()
    {
        Json items = Json::array();
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* data = RE::TESDataHandler::GetSingleton();
        auto* base = player ? player->GetActorBase() : nullptr;
        if (!ready.load() || !data || !base || !helpers.key) return items;
        std::map<const RE::BGSLocation*, std::string> why;
        std::map<const RE::BGSLocation*, std::vector<std::string>> cells;
        const auto owned = OwnedHouses(data, player, base, false, &why, &cells);
        const std::lock_guard lock{ mutex };
        for (const auto& [house, state] : owned) {
            const auto key = helpers.key(house);
            if (state != "confirmed" || hidden.contains(key)) continue;
            const RE::BGSLocation* hold = house;
            for (int depth = 0; hold && depth < 8 && !hold->HasKeywordString("LocTypeHold"); ++depth) hold = hold->parentLoc;
            items.push_back({ { "key", key }, { "name", Name(house) }, { "hold", HoldOf(house) },
                { "holdKey", hold && hold->HasKeywordString("LocTypeHold") ? helpers.key(hold) : std::string() },
                { "cells", cells[house] }, { "why", why[house] } });
        }
        return items;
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
        if (here && !owned.contains(here)) {
            result["currentCandidate"] = {{"key", helpers.key(here)}, {"name", Name(here)}};
        }
        const std::lock_guard lock{ mutex };
        for (const auto& [house, confidence] : owned) {
            const auto key = helpers.key(house);
            if (hidden.contains(key)) continue;
            const auto visit = visits.find(key);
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
            if (key.empty() || key.size() > 160 || (action != "hide" && action != "restore" && action != "confirm")) return "That home action is not available.";
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* handler = RE::TESDataHandler::GetSingleton();
            auto* base = player ? player->GetActorBase() : nullptr;
            if (!ready.load() || !player || !handler || !base || !helpers.key) return "Load a save before editing Homes.";
            if (action == "confirm") {
                const auto* here = HouseOf(player->GetCurrentLocation());
                if (!here || helpers.key(here) != key) return "Visit that home before confirming it.";
                std::lock_guard lock{ mutex };
                if (!confirmed.contains(key) && confirmed.size() >= Storage::kMaxHiddenHomes) return "Home confirmation limit reached.";
                confirmed[key] = {Name(here), HoldOf(here)};
                hidden.erase(key);
                return {};
            }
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
            state.confirmed = confirmed;
        }
        std::string text;
        try {
            if (!Storage::Encode(state, kVersion, text)) {
                logger::error("DovahHub: Homes co-save write failed");
                return;
            }
        } catch (const std::exception& e) {
            logger::error("DovahHub: Homes co-save encode failed: {}", e.what());
            return;
        }
        if (!intfc->OpenRecord(kRecord, kVersion) ||
            !intfc->WriteRecordData(text.data(), static_cast<std::uint32_t>(text.size()))) {
            logger::error("DovahHub: Homes co-save write failed");
        }
    }

    void Load(SKSE::SerializationInterface* intfc, std::uint32_t version, std::uint32_t length)
    {
        if ((version != 1 && version != 2 && version != kVersion) || length > Storage::kMaxCoSaveBytes) return;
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
        confirmed = std::move(parsed.confirmed);
        loadedRecord = true;
    }

    void Revert()
    {
        ready = false;
        ++epoch;
        const std::lock_guard lock{ mutex };
        actorIds.clear();  // runtime-created actors differ per save
        visits.clear();
        hidden.clear();
        confirmed.clear();
        verdicts.clear();
        loadedRecord = false;
    }
}
