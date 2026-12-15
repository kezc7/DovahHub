#include "pch.h"
#include "LedgerImpl.h"
#include "GameThread.h"
#include "HubView.h"
#include "FormKeys.h"
#include "GameClock.h"
#include "JsonRead.h"
#include "JsEscape.h"
#include "ModuleHost.h"
#include "ModuleRegistry.h"
#include "Biography.h"
#include "SaveLifecycle.h"
#include "Homes.h"

// DHUB-195: moved from main.cpp's hub/Ledger.inc as it was, into a translation unit of its own.
namespace DovahHub
{
    // The names this section used in main.cpp.
    using DovahHub::HubView::g_saveReady;
    using DovahHub::HubView::g_viewApi;
    using DovahHub::HubView::g_view;
    using DovahHub::HubView::PageShowing;
    using DovahHub::FormKeys::FormKey;
    using DovahHub::FormKeys::FormFromKey;
    using DovahHub::JsEscape::EscapeJavaScriptString;

    // ---- DHUB-104/105/106: the Ledger, where the gold goes ------------------------------------------------
    // The rules are LedgerState.h's. Here: the gold watcher (an event sink that only records the change, the game time
    // and the open-menu flags into a lock-guarded ring), the drain on the game thread that finds the place and the
    // merchant and classifies, the co-save record, Your Story's moments, siblings' entries, and the page.
    namespace LedgerImpl
    {
        using namespace DovahHub::Ledger;
        using Json = nlohmann::json;

        constexpr std::uint32_t kRecord = 0x4C444752;  // LDGR
        constexpr std::uint32_t kMaxBytes = 4 * 1024 * 1024;
        constexpr std::size_t kRingSize = 512;
        constexpr std::uint64_t kQuestWindowMs = 3000;

        // What the sink records: nothing more.
        struct Raw
        {
            double days = 0;
            std::int64_t amount = 0;  // gold: + to the player, - from; 0 for an item record
            std::uint32_t flags = 0;
            std::uint64_t tick = 0;
            // An item that moved during barter (amount 0): its base form, count and direction.
            RE::FormID item = 0;
            std::int32_t count = 0;
            bool toPlayer = false;
        };

        std::mutex ringMutex;
        std::deque<Raw> ring;
        std::atomic<std::uint64_t> lastQuestTick{ 0 };
        std::atomic<std::uint64_t> dropped{ 0 };

        std::mutex mutex;  // the state: the drain and the page on the game thread, the co-save on its own
        State state;
        std::atomic<std::uint64_t> epoch{ 1 };
        // Game thread only.
        bool barterWasOpen = false;
        std::int64_t lastBounty = -1;

        std::uint32_t MenuFlags()
        {
            std::uint32_t flags = 0;
            auto* ui = RE::UI::GetSingleton();
            if (!ui) return flags;
            if (ui->IsMenuOpen(RE::BarterMenu::MENU_NAME)) flags |= kBarter;
            if (ui->IsMenuOpen(RE::TrainingMenu::MENU_NAME)) flags |= kTraining;
            if (ui->IsMenuOpen(RE::ContainerMenu::MENU_NAME) || ui->IsMenuOpen("LootMenu")) flags |= kContainer;  // LootMenu: QuickLoot
            if (ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME)) flags |= kDialogue;
            return flags;
        }

        class Sink final : public RE::BSTEventSink<RE::TESContainerChangedEvent>, public RE::BSTEventSink<RE::TESQuestStageEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::TESContainerChangedEvent* a_event, RE::BSTEventSource<RE::TESContainerChangedEvent>*) override
            {
                if (!a_event || a_event->itemCount <= 0 || a_event->oldContainer == a_event->newContainer) return RE::BSEventNotifyControl::kContinue;
                // DHUB-278: the event's plain fields here; the player, the item, the open menus and the calendar are read
                // in GameThread::Run: now on the game thread (where the event comes from), else at the next frame.
                const RE::FormID oldContainer = a_event->oldContainer, newContainer = a_event->newContainer, baseObj = a_event->baseObj;
                const std::int32_t itemCount = a_event->itemCount;
                const bool fromWorld = static_cast<bool>(a_event->reference);
                const auto tick = GetTickCount64();
                DovahHub::GameThread::Run([=]() {
                    auto* player = RE::PlayerCharacter::GetSingleton();
                    if (!player) return;
                    const auto me = player->GetFormID();
                    const bool in = newContainer == me, out = oldContainer == me;
                    if (!in && !out) return;
                    auto* object = RE::TESForm::LookupByID<RE::TESBoundObject>(baseObj);
                    if (!object) return;
                    Raw raw;
                    raw.flags = MenuFlags();
                    raw.tick = tick;
                    if (auto* calendar = RE::Calendar::GetSingleton()) raw.days = calendar->GetDaysPassed();
                    if (object->IsGold()) {
                        raw.amount = in ? itemCount : -static_cast<std::int64_t>(itemCount);
                        if (in && !oldContainer && fromWorld) raw.flags |= kWorld;
                    } else if (raw.flags & kBarter) {
                        raw.item = baseObj;
                        raw.count = itemCount;
                        raw.toPlayer = in;
                    } else {
                        return;
                    }
                    const std::lock_guard lock{ ringMutex };
                    if (ring.size() >= kRingSize) {
                        ring.pop_front();
                        ++dropped;
                    }
                    ring.push_back(raw);
                });
                return RE::BSEventNotifyControl::kContinue;
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::TESQuestStageEvent*, RE::BSTEventSource<RE::TESQuestStageEvent>*) override
            {
                lastQuestTick = GetTickCount64();
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        void Register()
        {
            static Sink sink;
            if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) {
                events->AddEventSink<RE::TESContainerChangedEvent>(&sink);
                events->AddEventSink<RE::TESQuestStageEvent>(&sink);
                logger::info("DovahHub: ledger (gold) sink registered");
            }
        }

        std::string PlaceName(RE::PlayerCharacter* a_player)
        {
            if (auto* location = a_player->GetCurrentLocation(); location && location->GetName() && *location->GetName()) return location->GetName();
            if (auto* cell = a_player->GetParentCell(); cell && cell->GetName() && *cell->GetName()) return cell->GetName();
            return {};
        }

        std::string SpeakerName()
        {
            auto* topics = RE::MenuTopicManager::GetSingleton();
            if (!topics) return {};
            const auto speaker = topics->speaker.get();
            const char* name = speaker ? speaker->GetDisplayFullName() : nullptr;
            return name && *name ? name : "";
        }

        std::int64_t Bounty(RE::PlayerCharacter* a_player)
        {
            std::int64_t total = 0;
            for (const auto& [faction, gold] : a_player->GetPlayerRuntimeData().crimeGoldMap) {
                (void)faction;
                total += static_cast<std::int64_t>(gold.violentCur + gold.nonViolentCur);
            }
            return total;
        }

        std::int64_t GoldCarried(RE::PlayerCharacter* a_player)
        {
            std::int64_t gold = 0;
            for (const auto& [object, entry] : a_player->GetInventory([](RE::TESBoundObject& o) { return o.IsGold(); })) {
                if (object && entry.first > 0) gold += entry.first;
            }
            return gold;
        }

        void TellStory(const std::vector<Moment>& a_moments)
        {
            for (const auto& moment : a_moments) {
                const Json json{ { "kind", moment.kind }, { "key", moment.key }, { "subject", moment.subject }, { "value", (std::min<std::int64_t>)(moment.value, 1000000) } };
                std::string why;
                auto read = DovahHub::Biography::ReadModuleMoment("ledger", json.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace), &why);
                if (!read) {
                    logger::info("DovahHub: ledger story moment not told: {}", why);
                    continue;
                }
                if (DovahHub::Biography::Accept(*read) == DovahHub::Biography::ModuleAnswer::Ok) {
                    DovahHub::Biography::Tell(std::move(*read), &DovahHub::Core::GameDate);
                }
            }
        }

        void SendState();

        // Game thread: the ring's records become entries.
        void Drain()
        {
            std::deque<Raw> taken;
            {
                const std::lock_guard lock{ ringMutex };
                taken.swap(ring);
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* ui = RE::UI::GetSingleton();
            if (!g_saveReady.load() || !player || !player->Is3DLoaded()) return;
            const bool barterOpen = ui && ui->IsMenuOpen(RE::BarterMenu::MENU_NAME);
            std::vector<Moment> moments;
            const auto bounty = Bounty(player);
            const bool bountyDropped = lastBounty >= 0 && bounty < lastBounty;
            lastBounty = bounty;
            if (!taken.empty()) {
                const auto place = PlaceName(player);
                const auto who = SpeakerName();
                const auto quest = lastQuestTick.load();
                std::int64_t balance = GoldCarried(player);
                // The balance after each change, counted back from now.
                std::int64_t after = balance;
                std::vector<std::int64_t> balances(taken.size(), 0);
                for (std::size_t i = taken.size(); i-- > 0;) {
                    balances[i] = after;
                    after -= taken[i].amount;
                }
                std::vector<ItemMove> items;
                const std::lock_guard lock{ mutex };
                for (std::size_t i = 0; i < taken.size(); ++i) {
                    const auto& raw = taken[i];
                    if (raw.amount == 0) {
                        auto* object = RE::TESForm::LookupByID<RE::TESBoundObject>(raw.item);
                        if (!object) continue;
                        const char* name = object->GetName();
                        items.push_back({ name && *name ? name : "Item", raw.count, static_cast<std::int64_t>(object->GetGoldValue()) * raw.count, raw.toPlayer });
                        continue;
                    }
                    Change change;
                    change.days = raw.days;
                    change.amount = raw.amount;
                    change.balance = balances[i];
                    change.flags = raw.flags;
                    if (quest && raw.tick >= quest && raw.tick - quest <= kQuestWindowMs) change.flags |= kQuest;
                    if (quest && quest > raw.tick && quest - raw.tick <= kQuestWindowMs) change.flags |= kQuest;
                    if (bountyDropped && raw.amount < 0) change.flags |= kBounty;
                    change.place = place;
                    change.who = (raw.flags & (kBarter | kTraining | kDialogue)) ? who : "";
                    change.items = std::move(items);
                    items.clear();
                    auto earned = Add(state, change);
                    moments.insert(moments.end(), earned.begin(), earned.end());
                }
            }
            if (barterWasOpen && !barterOpen) {
                const std::lock_guard lock{ mutex };
                auto closed = CloseOpen(state);
                moments.insert(moments.end(), closed.begin(), closed.end());
            }
            barterWasOpen = barterOpen;
            if (!moments.empty()) TellStory(moments);
            if (!taken.empty() || !moments.empty()) SendState();
        }

        // ---- DHUB-106: siblings' entries ---------------------------------------------------------------------------
        struct Pending
        {
            std::string module, json;
        };
        std::mutex pendingMutex;
        std::deque<Pending> pending;

        // Game thread: a sibling's entry, a moment after its gold change (so the change is in the ledger first).
        void Match(const Pending& a_entry)
        {
            const auto json = Json::parse(a_entry.json, nullptr, false);
            if (!json.is_object()) return;
            const auto amount = DovahHub::JsonRead::Value(json, "amount", static_cast<std::int64_t>(0));
            const auto category = DovahHub::JsonRead::Value(json, "category", std::string("other"));
            const auto note = DovahHub::JsonRead::Value(json, "note", std::string());
            const auto key = DovahHub::JsonRead::Value(json, "key", std::string());
            auto* calendar = RE::Calendar::GetSingleton();
            const double now = calendar ? calendar->GetDaysPassed() : 0;
            Drain();  // the gold change it names may still be in the ring
            bool labelled = false;
            {
                const std::lock_guard lock{ mutex };
                labelled = Label(state, a_entry.module, category, note, key, amount, now);
            }
            logger::info("DovahHub: ledger entry from {} ({} {}): {}", a_entry.module, category, amount, labelled ? "labelled a gold change" : "kept for Assets");
            SendState();
        }

        // Any thread. The JSON is copied and queued; matched on the game thread.
        DOVAHHUB_API::Result Accept(const std::string& a_module, const char* a_json)
        {
            if (!a_json) return DOVAHHUB_API::Result::InvalidArgument;
            const std::string text(a_json, strnlen(a_json, 4096 + 1));
            if (text.size() > 4096) return DOVAHHUB_API::Result::InvalidArgument;
            const auto json = Json::parse(text, nullptr, false);
            if (!json.is_object()) return DOVAHHUB_API::Result::InvalidArgument;
            const auto category = DovahHub::JsonRead::Value(json, "category", std::string());
            if (category.empty() || category.size() > 32 || category.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-_") != std::string::npos) return DOVAHHUB_API::Result::InvalidArgument;
            if (json.contains("amount") && !json["amount"].is_number_integer()) return DOVAHHUB_API::Result::InvalidArgument;
            if (json.contains("note") && (!json["note"].is_string() || json["note"].get<std::string>().size() > 120)) return DOVAHHUB_API::Result::InvalidArgument;
            if (json.contains("key") && (!json["key"].is_string() || json["key"].get<std::string>().size() > 120)) return DOVAHHUB_API::Result::InvalidArgument;
            if (!g_saveReady.load()) return DOVAHHUB_API::Result::NoSave;
            std::uint64_t sentIn = 0;
            {
                const std::lock_guard lock{ pendingMutex };
                if (pending.size() >= 64) return DOVAHHUB_API::Result::Busy;
                sentIn = epoch.load();
                pending.push_back({ a_module, text });
            }
            // DHUB-178: for the save it was sent in: a load or a new game since (Revert moves the epoch on and empties
            // the queue) drops it without touching anything queued for the new save.
            DovahHub::GameThread::After(std::chrono::milliseconds(150), [sentIn]() {
                std::deque<Pending> taken;
                {
                    const std::lock_guard lock{ pendingMutex };
                    if (!g_saveReady.load() || sentIn != epoch.load()) return;
                    taken.swap(pending);
                }
                for (const auto& entry : taken) {
                    if (!g_saveReady.load() || sentIn != epoch.load()) return;
                    Match(entry);
                }
            });
            return DOVAHHUB_API::Result::Ok;
        }

        // ---- DHUB-107: runs and Assets --------------------------------------------------------------------------------
        RE::TESObjectCELL* lastCell = nullptr;     // game thread
        RE::BGSLocation* runLocation = nullptr;

        // The sale value of what the player carries (gold aside), at the game's own values.
        std::int64_t CarriedValue(RE::PlayerCharacter* a_player)
        {
            std::int64_t value = 0;
            for (const auto& [object, entry] : a_player->GetInventory()) {
                if (!object || entry.first <= 0 || object->IsGold()) continue;
                value += static_cast<std::int64_t>((std::max)(0, object->GetGoldValue())) * entry.first;
            }
            return value;
        }

        bool IsDungeon(const RE::BGSLocation* a_location)
        {
            for (int depth = 0; a_location && depth < 4; ++depth, a_location = a_location->parentLoc) {
                if (a_location->HasKeywordString("LocTypeDungeon") || a_location->HasKeywordString("LocTypeClearable")) return true;
            }
            return false;
        }

        // Each wardrobe poll: going into a dungeon's interior starts a run; coming out to any exterior ends it. A run under
        // way is in the co-save (DHUB-111), so loading a save made inside the dungeon carries on with it.
        void WatchRuns(RE::PlayerCharacter* a_player)
        {
            auto* cell = a_player->GetParentCell();
            if (!cell || cell == lastCell) return;
            lastCell = cell;
            auto* calendar = RE::Calendar::GetSingleton();
            const double now = calendar ? calendar->GetDaysPassed() : 0.0;
            auto* location = a_player->GetCurrentLocation();
            const std::lock_guard lock{ mutex };
            if (!cell->IsExteriorCell() && IsDungeon(location) && !state.inRun) {
                runLocation = location;
                const char* name = location && location->GetName() ? location->GetName() : "";
                BeginRun(state, name, now, GoldCarried(a_player), CarriedValue(a_player));
                state.open.locationKey = location ? FormKey(location) : std::string();
                logger::info("DovahHub: ledger run began in {}", name);
            } else if (cell->IsExteriorCell() && state.inRun) {
                // After a load the location comes from the run's saved key.
                if (!runLocation && !state.open.locationKey.empty()) {
                    auto* form = FormFromKey(state.open.locationKey);
                    runLocation = form ? form->As<RE::BGSLocation>() : nullptr;
                }
                const bool cleared = runLocation && runLocation->IsCleared();
                const bool kept = EndRun(state, now, GoldCarried(a_player), CarriedValue(a_player), cleared);
                logger::info("DovahHub: ledger run in {} ended{}", state.runs.empty() ? std::string() : state.runs.back().place, kept ? "" : " (nothing to show)");
                runLocation = nullptr;
            }
        }

        // What a vanilla home cost to buy, by its name (Hearthfire's are the land). Others show without a price.
        std::optional<std::int64_t> HomePrice(std::string_view a_name)
        {
            static const std::map<std::string, std::int64_t, std::less<>> prices = {
                { "Breezehome", 5000 }, { "Honeyside", 8000 }, { "Vlindrel Hall", 8000 }, { "Hjerim", 12000 }, { "Proudspire Manor", 25000 },
                { "Lakeview Manor", 5000 }, { "Windstad Manor", 5000 }, { "Heljarchen Hall", 5000 }, { "Severin Manor", 0 },
            };
            const auto it = prices.find(a_name);
            return it == prices.end() ? std::nullopt : std::optional<std::int64_t>(it->second);
        }

        // Gold, homes, and what other mods say they hold (AddSection(module, "ledger", title): rows of label and value).
        Json Assets(RE::PlayerCharacter* a_player)
        {
            Json out = { { "gold", GoldCarried(a_player) }, { "homes", Json::array() }, { "modules", Json::array() } };
            std::int64_t worth = out["gold"].get<std::int64_t>();
            for (const auto& home : DovahHub::Homes::OwnedDetails()) {
                const auto name = DovahHub::JsonRead::Value(home, "name", std::string());
                const auto price = HomePrice(name);
                out["homes"].push_back({ { "name", name }, { "value", price ? Json(*price) : Json(nullptr) } });
                if (price) worth += *price;
            }
            for (const auto& module : DovahHub::Modules::Modules().List()) {
                const auto section = module.sections.find("ledger");
                if (section == module.sections.end() || !module.onRequest) continue;
                const Json ask{ { "tab", "ledger" }, { "language", DovahHub::Core::LanguageCode() } };
                const auto payload = ask.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
                const DovahHub::Modules::Registry::Call call{ DovahHub::Modules::Modules(), module.handle };  // DHUB-159
                const char* raw = !call ? nullptr : module.onRequest("section", payload.c_str(), module.user);
                const auto reply = raw ? Json::parse(std::string_view(raw, strnlen(raw, DovahHub::Modules::kMaxSettingsBytes)), nullptr, false) : Json();
                if (!reply.is_array()) continue;
                Json rows = Json::array();
                for (const auto& row : reply) {
                    if (rows.size() >= 16 || !row.is_object()) continue;
                    const auto label = DovahHub::JsonRead::Value(row, "label", std::string()).substr(0, 40);
                    if (label.empty() || !row.contains("value") || !row["value"].is_number_integer()) continue;
                    const auto value = row["value"].get<std::int64_t>();
                    if (value < 0 || value > 100000000) continue;
                    rows.push_back({ { "label", label }, { "value", value } });
                    worth += value;
                }
                if (!rows.empty()) out["modules"].push_back({ { "module", module.id }, { "title", section->second }, { "rows", std::move(rows) } });
            }
            out["netWorth"] = worth;
            return out;
        }

        // ---- the page ---------------------------------------------------------------------------------------------
        std::string pageRange = "week", pageCategory = "all";

        void SendState()
        {
            if (!g_viewApi || !PageShowing()) return;
            auto* calendar = RE::Calendar::GetSingleton();
            const double now = calendar ? calendar->GetDaysPassed() : 0;
            Json view;
            {
                const std::lock_guard lock{ mutex };
                view = Query(state, pageRange, pageCategory, now, 200, 0);
            }
            view["epoch"] = epoch.load();
            view["now"] = now;
            if (auto* player = RE::PlayerCharacter::GetSingleton(); player && player->Is3DLoaded() && g_saveReady.load()) view["assets"] = Assets(player);
            view["available"] = g_saveReady.load();
            // Dates in the game's calendar, for the rows and the days the chart spans.
            for (auto& row : view["rows"]) row["date"] = DovahHub::Core::GameDate(DovahHub::JsonRead::Value(row, "days", 0.0));
            if (!view["balance"].empty()) {
                view["firstDate"] = DovahHub::Core::GameDate(view["balance"].front()[0].get<double>());
            }
            DovahHub::Core::RunScript("window.dovahhubSetLedger && window.dovahhubSetLedger(" + view.dump(-1, ' ', false, Json::error_handler_t::replace) + ");");
        }

        void Change(const std::string& a_payload)
        {
            const auto request = Json::parse(a_payload, nullptr, false);
            if (!request.is_object()) return;
            const auto action = DovahHub::JsonRead::Value(request, "action", std::string());
            if (action == "view") {
                const auto range = DovahHub::JsonRead::Value(request, "range", std::string("week"));
                if (range == "session" || range == "week" || range == "all") pageRange = range;
                const auto category = DovahHub::JsonRead::Value(request, "category", std::string("all"));
                if (category.size() <= 32) pageCategory = category;
            } else if (action == "settings") {
                const std::lock_guard lock{ mutex };
                if (request.contains("enabled") && request["enabled"].is_boolean()) state.settings.enabled = request["enabled"].get<bool>();
                if (request.contains("keepDays") && request["keepDays"].is_number_unsigned()) state.settings.keepDays = (std::min)(request["keepDays"].get<std::uint32_t>(), 100000u);
            }
            Drain();
            SendState();
        }

        // ---- co-save ----------------------------------------------------------------------------------------------
        void Save(SKSE::SerializationInterface* a_intfc)
        {
            const std::lock_guard lock{ mutex };
            if (auto* calendar = RE::Calendar::GetSingleton()) RollUp(state, calendar->GetDaysPassed());
            const auto text = Encode(state);
            if (text.size() > kMaxBytes || !a_intfc->OpenRecord(kRecord, 1) || !a_intfc->WriteRecordData(text.data(), static_cast<std::uint32_t>(text.size()))) {
                logger::error("DovahHub: ledger co-save write failed");
            }
        }

        void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version, std::uint32_t a_length)
        {
            if (a_version != 1 || a_length > kMaxBytes) return;
            std::string text(a_length, '\0');
            State loaded;
            if (a_intfc->ReadRecordData(text.data(), a_length) != a_length || !Decode(text, loaded)) {
                logger::warn("DovahHub: invalid ledger co-save record ignored");
                return;
            }
            const std::lock_guard lock{ mutex };
            state = std::move(loaded);
            logger::info("DovahHub: ledger loaded: {} entries, {} daily totals{}", state.entries.size(), state.daily.size(),
                         state.inRun ? ", a run in " + state.open.place + " under way" : std::string());
        }

        void Revert()
        {
            {
                const std::lock_guard lock{ ringMutex };
                ring.clear();
            }
            {
                const std::lock_guard lock{ pendingMutex };  // DHUB-178: nothing sent before the load lands after it
                epoch.fetch_add(1);
                pending.clear();
            }
            {
                const std::lock_guard lock{ mutex };
                state = {};
            }
            DovahHub::GameThread::Defer([]() {
                barterWasOpen = false;
                lastBounty = -1;
                lastCell = nullptr;
                runLocation = nullptr;
            });
        }

        // A save loaded or a new game began: a new session.
        void AfterLoad()
        {
            {
                const std::lock_guard lock{ mutex };
                ++state.session;
            }
            DovahHub::GameThread::Defer([]() {
                if (auto* player = RE::PlayerCharacter::GetSingleton()) lastBounty = Bounty(player);
                const std::lock_guard lock{ ringMutex };
                ring.clear();  // loading moves gold about; none of it is spending
            });
        }

        void Tick()
        {
            bool any = false;
            {
                const std::lock_guard lock{ ringMutex };
                any = !ring.empty();
            }
            auto* ui = RE::UI::GetSingleton();
            const bool barterOpen = ui && ui->IsMenuOpen(RE::BarterMenu::MENU_NAME);
            if (any || barterOpen != barterWasOpen) Drain();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (g_saveReady.load() && player && player->Is3DLoaded() && !(ui && ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME))) WatchRuns(player);
        }
    }

    void OnWebLedgerGet(const char* a_payload)
    {
        const std::string payload = a_payload && *a_payload ? a_payload : "{}";
        DovahHub::GameThread::Defer([payload]() {
            auto request = nlohmann::json::parse(payload, nullptr, false);
            if (!request.is_object()) request = nlohmann::json::object();
            request["action"] = "view";
            LedgerImpl::Change(request.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
        });
    }

    void OnWebLedgerChange(const char* a_payload)
    {
        const std::string payload = a_payload ? a_payload : "";
        DovahHub::GameThread::Defer([payload]() { LedgerImpl::Change(payload); });
    }
}
