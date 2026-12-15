#include "pch.h"
#include "Together.h"
#include "Biography.h"
#include "GameThread.h"
#include <atomic>
#include <mutex>

namespace DovahHub::Together
{
    namespace
    {
        Store store;
        Helpers helpers;
        std::mutex mutex;
        std::atomic<bool> ready{ false };
        std::atomic<std::uint64_t> epoch{ 1 };
        std::atomic<unsigned> pending{ 0 };
        bool loadedRecord = false;

        std::string Name(const char* value) { return value ? Clip(value) : std::string{}; }
        std::string Key(const RE::TESForm* form) { return form && helpers.key ? helpers.key(form) : std::string{}; }

        Now Here()
        {
            Now now;
            if (const auto* calendar = RE::Calendar::GetSingleton()) now.days = calendar->GetDaysPassed();
            if (helpers.date) now.date = Clip(helpers.date(), 128);
            if (auto* player = RE::PlayerCharacter::GetSingleton()) {
                if (auto* location = player->GetCurrentLocation()) now.place = Name(location->GetName());
            }
            return now;
        }

        // Your party, as the Companions tab lists it (DHUB-258: InPlayerParty, DHUB-130/162; the teammate flag alone
        // without the helper).
        std::map<std::string, std::string> Party()
        {
            std::map<std::string, std::string> party;
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* lists = RE::ProcessLists::GetSingleton();
            if (!player || !lists) return party;
            lists->ForAllActors([&](RE::Actor* actor) {
                if (actor && actor != player && (helpers.party ? helpers.party(actor) : actor->IsPlayerTeammate()) && !actor->IsDead() &&
                    !(helpers.summon && helpers.summon(actor))) {
                    const auto name = Name(PersonName(actor));
                    const auto key = Key(actor);
                    if (!name.empty() && !key.empty()) party.emplace(key, name);
                }
                return RE::BSContainer::ForEachResult::kContinue;
            });
            return party;
        }

        // Game thread. The party is read first, so every event counts for
        // whoever is with you at that moment.
        Now Tick()
        {
            const auto now = Here();
            const auto party = Party();
            const std::lock_guard lock{ mutex };
            store.Tick(now, party);
            return now;
        }

        void Queue(std::function<void()> action)
        {
            if (!ready.load()) return;
            if (pending.fetch_add(1) >= 256) { --pending; return; }
            const auto boundary = epoch.load();
            DovahHub::GameThread::Defer([boundary, action = std::move(action)]() {
                --pending;
                if (!ready.load() || epoch.load() != boundary) return;
                try { action(); } catch (const std::exception& e) { logger::warn("DovahHub: Together event skipped: {}", e.what()); }
            });
        }

        bool InParty(RE::FormID id)
        {
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
            if (!actor) return false;
            const auto key = Key(actor);
            const std::lock_guard lock{ mutex };
            return store.party.count(key) > 0;
        }

        class Sink final :
            public RE::BSTEventSink<RE::TESDeathEvent>,
            public RE::BSTEventSink<RE::TESQuestStartStopEvent>,
            public RE::BSTEventSink<RE::TESContainerChangedEvent>,
            public RE::BSTEventSink<RE::TESActorLocationChangeEvent>,
            public RE::BSTEventSink<RE::LocationDiscovery::Event>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::TESDeathEvent* e, RE::BSTEventSource<RE::TESDeathEvent>*) override
            {
                if (e && e->dead && e->actorDying && e->actorKiller) {
                    const auto victim = e->actorDying->GetFormID(), killer = e->actorKiller->GetFormID();
                    Queue([victim, killer]() {
                        auto* player = RE::PlayerCharacter::GetSingleton();
                        auto* actor = RE::TESForm::LookupByID<RE::Actor>(victim);
                        if (!player || !actor || actor == player) return;
                        // Only foes you or your party defeat (checked before the party scan).
                        if (killer != player->GetFormID() && !InParty(killer)) return;
                        const auto now = Tick();
                        if (InParty(victim)) return;
                        auto* race = actor->GetRace();
                        const bool dragon = race && race->HasKeywordString("ActorTypeDragon");
                        const std::lock_guard lock{ mutex };
                        store.Kill(now, Name(PersonName(actor)), race ? Name(race->GetName()) : std::string{}, dragon);
                    });
                }
                return RE::BSEventNotifyControl::kContinue;
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::TESQuestStartStopEvent* e, RE::BSTEventSource<RE::TESQuestStartStopEvent>*) override
            {
                if (e && !e->started) {
                    const auto id = e->formID;
                    Queue([id]() {
                        auto* quest = RE::TESForm::LookupByID<RE::TESQuest>(id);
                        // Real quests only, by Your Story's rule: scene and utility quests finish all the time.
                        if (!quest || !quest->IsCompleted() || !Biography::JournalVisible(quest)) return;
                        const auto name = Name(quest->GetFullName());
                        if (name.empty()) return;
                        const auto now = Tick();
                        const std::lock_guard lock{ mutex };
                        store.Quest(now, name);
                    });
                }
                return RE::BSEventNotifyControl::kContinue;
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::TESContainerChangedEvent* e, RE::BSTEventSource<RE::TESContainerChangedEvent>*) override
            {
                // From you to someone, not gold (0xF).
                if (e && e->oldContainer == 0x14 && e->newContainer && e->newContainer != 0x14 && e->baseObj != 0xF && e->itemCount > 0) {
                    const auto to = e->newContainer, item = e->baseObj;
                    const int count = e->itemCount;
                    Queue([to, item, count]() {
                        auto* actor = RE::TESForm::LookupByID<RE::Actor>(to);
                        auto* form = RE::TESForm::LookupByID(item);
                        if (!actor || !form) return;
                        const auto now = Tick();
                        const auto key = Key(actor);
                        const std::lock_guard lock{ mutex };
                        store.Gift(now, key, Name(form->GetName()), count);
                    });
                }
                return RE::BSEventNotifyControl::kContinue;
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::TESActorLocationChangeEvent* e, RE::BSTEventSource<RE::TESActorLocationChangeEvent>*) override
            {
                if (e && e->actor && e->actor->IsPlayerRef() && e->newLoc) {
                    const auto place = Name(e->newLoc->GetName());
                    if (!place.empty()) {
                        Queue([place]() {
                            Tick();
                            const std::lock_guard lock{ mutex };
                            store.Visit(place);
                        });
                    }
                }
                return RE::BSEventNotifyControl::kContinue;
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::LocationDiscovery::Event* e, RE::BSTEventSource<RE::LocationDiscovery::Event>*) override
            {
                if (e && e->mapMarkerData) {
                    // Copy what the event owns now; never keep the marker.
                    const auto name = Name(e->mapMarkerData->locationName.GetFullName());
                    const auto type = e->mapMarkerData->type.get();
                    const bool notable = type == RE::MARKER_TYPE::kCity || type == RE::MARKER_TYPE::kTown || type == RE::MARKER_TYPE::kSettlement ||
                        type == RE::MARKER_TYPE::kNordicRuin || type == RE::MARKER_TYPE::kDwemerRuin || type == RE::MARKER_TYPE::kLandmark ||
                        type == RE::MARKER_TYPE::kDragonLair || type == RE::MARKER_TYPE::kShrine || type == RE::MARKER_TYPE::kDoomstone ||
                        type == RE::MARKER_TYPE::kOrcStronghold;
                    if (!name.empty()) {
                        Queue([name, notable]() {
                            const auto now = Tick();
                            const std::lock_guard lock{ mutex };
                            store.Discover(now, name, notable);
                        });
                    }
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        } sink;

        // Quests that finished before only real ones counted: a recorded name that no journal-visible
        // quest carries is background, so its moments go. A name no quest carries now (a removed mod)
        // stays. Game thread.
        void DropBackgroundQuests()
        {
            std::set<std::string> names;
            {
                const std::lock_guard lock{ mutex };
                names = store.QuestNames();
            }
            std::set<std::string> found, real;
            if (auto* data = RE::TESDataHandler::GetSingleton(); data && !names.empty()) {
                for (auto* quest : data->GetFormArray<RE::TESQuest>()) {
                    if (!quest) continue;
                    const auto name = Name(quest->GetFullName());
                    if (!names.count(name)) continue;
                    found.insert(name);
                    if (Biography::JournalVisible(quest)) real.insert(name);
                }
            }
            std::set<std::string> background;
            for (const auto& name : found) if (!real.count(name)) background.insert(name);
            unsigned dropped = 0;
            if (!background.empty()) {
                const std::lock_guard lock{ mutex };
                dropped = store.DropQuests(background);
            }
            logger::info("DovahHub: Together checked {} finished quests: {} never in the journal, {} moments dropped",
                names.size(), background.size(), dropped);
            for (const auto& name : background) logger::info("DovahHub: Together no longer counts \"{}\"", name);
        }
    }

    void Configure(Helpers value)
    {
        helpers = std::move(value);
        if (auto* source = RE::ScriptEventSourceHolder::GetSingleton()) {
            source->AddEventSink<RE::TESDeathEvent>(&sink);
            source->AddEventSink<RE::TESQuestStartStopEvent>(&sink);
            source->AddEventSink<RE::TESContainerChangedEvent>(&sink);
            source->AddEventSink<RE::TESActorLocationChangeEvent>(&sink);
        }
        if (auto* discoveries = RE::LocationDiscovery::GetEventSource()) {
            discoveries->AddEventSink(&sink);
        }
        logger::info("DovahHub: Together listening");
    }

    void SetReady(bool value)
    {
        ready = value;
        if (value) DovahHub::GameThread::Defer([]() { GameThread::Note("Together's load check"); if (ready.load()) { DropBackgroundQuests(); Tick(); } });
    }

    void Checkpoint()
    {
        if (ready.load()) Tick();
    }

    Json Joined()
    {
        if (!ready.load()) return Json::array();
        const std::lock_guard lock{ mutex };
        return store.Joined();
    }

    Json Snapshot(const std::string& key)
    {
        if (!ready.load()) return { { "available", false }, { "key", key } };
        Tick();
        const std::lock_guard lock{ mutex };
        return { { "available", true }, { "key", key }, { "epoch", epoch.load() }, { "companion", store.View(key) }, { "everyone", store.Summary() } };
    }

    void Save(SKSE::SerializationInterface* intfc)
    {
        const std::lock_guard lock{ mutex };
        auto text = store.Encode();
        // A record over the cap isn't written, and the next load would have no history at all: the oldest moments go
        // instead, until it fits.
        if (text.size() > kMaxBytes) {
            const auto before = text.size();
            const auto gone = store.TrimToFit(kMaxBytes - 32 * 1024);
            text = store.Encode();
            logger::warn("DovahHub: Together was {} bytes, over the co-save cap; let {} oldest entries go ({} bytes now)", before, gone, text.size());
        }
        if (text.size() > kMaxBytes || !intfc->OpenRecord(kRecord, kVersion) ||
            !intfc->WriteRecordData(text.data(), static_cast<std::uint32_t>(text.size()))) {
            logger::error("DovahHub: Together co-save write failed ({} bytes)", text.size());
        }
    }

    void Load(SKSE::SerializationInterface* intfc, std::uint32_t version, std::uint32_t length)
    {
        if (version != kVersion || length > kMaxBytes) {
            logger::warn("DovahHub: Together co-save record skipped (version {}, {} bytes)", version, length);
            return;
        }
        std::string text(length, '\0');
        if (intfc->ReadRecordData(text.data(), length) != length) return;
        const std::lock_guard lock{ mutex };
        if (loadedRecord) {
            logger::warn("DovahHub: duplicate Together co-save record ignored");
            return;
        }
        if (!store.Decode(text)) {
            logger::warn("DovahHub: invalid Together co-save record ignored");
            return;
        }
        loadedRecord = true;
        logger::info("DovahHub: Together loaded ({} companions)", store.companions.size());
    }

    void Revert()
    {
        ready = false;
        ++epoch;
        const std::lock_guard lock{ mutex };
        store.Clear();
        loadedRecord = false;
    }
}
