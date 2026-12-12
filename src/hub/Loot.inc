    // --- Loot. A session-only history of what entered the player's inventory, from
    // TESContainerChangedEvent (newContainer == player). The source is only what the event
    // reports: the container/actor it came from, or a world reference picked up. Anything else
    // (rewards, crafting, script AddItem) is "source not reported". Cleared on every load. ---
    struct LootEvent
    {
        std::uint64_t sequence;
        RE::FormID baseId;
        std::string name;
        std::int32_t count;
        int categoryRank;
        const char* sourceKind; // picked | harvested | container | looted | actor | unknown
        std::string sourceName;
        std::string location;
        std::string day;        // in-game date, e.g. "Morndas, 17th of Last Seed"
        std::string time;       // in-game clock, e.g. "10:42 PM"
        std::int32_t dayIndex;  // whole in-game days passed, for grouping
        std::chrono::steady_clock::time_point recordedAt;
    };

    constexpr std::size_t kMaxLootEvents = 1000;
    std::mutex g_lootMutex;
    std::deque<LootEvent> g_lootEvents;
    std::uint64_t g_lootSequence = 0;
    std::uint64_t g_lootDropped = 0;

    // World pickups: the container-changed event carries no source (oldContainer 0, no reference),
    // but the activation event names the player and object, so the two are paired by base object
    // within a few seconds, in either order. Guarded by g_lootMutex.
    struct RecentActivation
    {
        RE::FormID baseId;
        std::chrono::steady_clock::time_point at;
    };
    constexpr auto kPickupMatchWindow = std::chrono::seconds(3);
    std::deque<RecentActivation> g_recentActivations;

    // Harvesting a plant also gives an item with no source, and the activated object isn't the
    // item. Keep the plant's name for the same window; one harvest can give several items.
    struct RecentHarvest
    {
        std::string name;
        std::chrono::steady_clock::time_point at;
    };
    std::deque<RecentHarvest> g_recentHarvests;

    std::optional<std::string> RecentHarvestName()
    {
        const auto now = std::chrono::steady_clock::now();
        const std::lock_guard lock{ g_lootMutex };
        while (!g_recentHarvests.empty() && now - g_recentHarvests.front().at > kPickupMatchWindow) {
            g_recentHarvests.pop_front();
        }
        if (g_recentHarvests.empty()) {
            return std::nullopt;
        }
        return g_recentHarvests.back().name;
    }

    // Consumes a matching recent activation, if any.
    bool TakeRecentActivation(RE::FormID baseId)
    {
        const auto now = std::chrono::steady_clock::now();
        const std::lock_guard lock{ g_lootMutex };
        while (!g_recentActivations.empty() && now - g_recentActivations.front().at > kPickupMatchWindow) {
            g_recentActivations.pop_front();
        }
        for (auto it = g_recentActivations.begin(); it != g_recentActivations.end(); ++it) {
            if (it->baseId == baseId) {
                g_recentActivations.erase(it);
                return true;
            }
        }
        return false;
    }

    void ResetLootHistory(const char* reason)
    {
        const std::lock_guard lock{ g_lootMutex };
        g_lootEvents.clear();
        g_recentActivations.clear();
        g_recentHarvests.clear();
        g_lootSequence = 0;
        g_lootDropped = 0;
        logger::info("DovahHub: loot history cleared ({})", reason);
    }

    void RecordLoot(const RE::TESContainerChangedEvent& a_event, RE::PlayerCharacter* player)
    {
        auto* object = RE::TESForm::LookupByID<RE::TESBoundObject>(a_event.baseObj);
        if (!object) {
            return;
        }
        // Unnamed objects are script tokens/markers the game never shows as
        // items, not loot.
        const char* name = object->GetName();
        if (!name || name[0] == '\0') {
            return;
        }
        // Nor is a body's own armour a body mod puts in the inventory (a genital cover, a skin).
        if (const auto* armor = object->As<RE::TESObjectARMO>(); armor && IsBodyArmor(armor)) {
            return;
        }

        LootEvent entry{};
        entry.baseId = object->GetFormID();
        entry.name = name;
        entry.count = a_event.itemCount;
        entry.categoryRank = InventoryCategoryRank(object);
        entry.sourceKind = "unknown";

        if (a_event.oldContainer != 0) {
            if (auto* source = RE::TESForm::LookupByID<RE::TESObjectREFR>(a_event.oldContainer)) {
                if (const char* sourceName = source->GetDisplayFullName(); sourceName && sourceName[0] != '\0') {
                    entry.sourceName = sourceName;
                }
                if (auto* actor = source->As<RE::Actor>()) {
                    entry.sourceKind = actor->IsDead() ? "looted" : "actor";
                } else {
                    entry.sourceKind = "container";
                }
            }
        } else if (a_event.reference || TakeRecentActivation(entry.baseId)) {
            entry.sourceKind = "picked";
        } else if (auto harvested = RecentHarvestName()) {
            entry.sourceKind = "harvested";
            entry.sourceName = std::move(*harvested);
        }

        if (auto* location = player->GetCurrentLocation()) {
            if (const char* locationName = location->GetName(); locationName && locationName[0] != '\0') {
                entry.location = locationName;
            }
        }

        if (auto* calendar = RE::Calendar::GetSingleton()) {
            entry.day = FormatGameDate(*calendar);
            entry.time = FormatGameClock(calendar->GetHour());
            entry.dayIndex = static_cast<std::int32_t>(calendar->GetDaysPassed());
        }

        entry.recordedAt = std::chrono::steady_clock::now();
        const std::lock_guard lock{ g_lootMutex };
        entry.sequence = ++g_lootSequence;
        g_lootEvents.push_back(std::move(entry));
        if (g_lootEvents.size() > kMaxLootEvents) {
            g_lootEvents.pop_front();
            ++g_lootDropped;
        }
    }

    class LootSink final : public RE::BSTEventSink<RE::TESContainerChangedEvent>
    {
    public:
        RE::BSEventNotifyControl ProcessEvent(
            const RE::TESContainerChangedEvent* a_event,
            RE::BSTEventSource<RE::TESContainerChangedEvent>*) override
        {
            if (!a_event || a_event->itemCount <= 0 || a_event->oldContainer == a_event->newContainer || !g_saveReady.load()) {
                return RE::BSEventNotifyControl::kContinue;
            }
            const auto eventCopy = *a_event;
            const auto generation = g_characterGeneration.load();
            DovahHub::GameThread::Defer([eventCopy, generation]() {
                if (!g_saveReady.load() || generation != g_characterGeneration.load()) {
                    return;
                }
                auto* player = RE::PlayerCharacter::GetSingleton();
                if (!player || eventCopy.newContainer != player->GetFormID() ||
                    eventCopy.oldContainer == eventCopy.newContainer) {
                    return;
                }
                RecordLoot(eventCopy, player);
                LogPlayerExtraLock("loot record", true);
            });
            return RE::BSEventNotifyControl::kContinue;
        }
    };

    class ActivateSink final : public RE::BSTEventSink<RE::TESActivateEvent>
    {
    public:
        RE::BSEventNotifyControl ProcessEvent(
            const RE::TESActivateEvent* a_event,
            RE::BSTEventSource<RE::TESActivateEvent>*) override
        {
            if (!a_event || !a_event->objectActivated || !a_event->actionRef || !g_saveReady.load()) {
                return RE::BSEventNotifyControl::kContinue;
            }
            auto activated = a_event->objectActivated;
            auto actionRef = a_event->actionRef;
            const auto now = std::chrono::steady_clock::now();
            const auto generation = g_characterGeneration.load();
            DovahHub::GameThread::Defer([activated, actionRef, now, generation]() {
                if (!g_saveReady.load() || generation != g_characterGeneration.load()) {
                    return;
                }
                auto* player = RE::PlayerCharacter::GetSingleton();
                if (!player || actionRef.get() != player || !activated) {
                    return;
                }
                auto* base = activated->GetBaseObject();
                if (base && (base->Is(RE::FormType::Flora) || base->Is(RE::FormType::Tree))) {
                    const char* plant = activated->GetDisplayFullName();
                    std::string plantName = plant && *plant ? plant : (base->GetName() ? base->GetName() : "");
                    const std::lock_guard lock{ g_lootMutex };
                    // The harvest may already be recorded (either order).
                    for (auto it = g_lootEvents.rbegin(); it != g_lootEvents.rend() && now - it->recordedAt <= kPickupMatchWindow; ++it) {
                        if (std::string_view(it->sourceKind) == "unknown") {
                            it->sourceKind = "harvested";
                            it->sourceName = plantName;
                        }
                    }
                    g_recentHarvests.push_back({ std::move(plantName), now });
                    while (g_recentHarvests.size() > 16) {
                        g_recentHarvests.pop_front();
                    }
                    return;
                }
                // Loose items only -- chests, bodies and people already name
                // themselves as the container-changed event's oldContainer.
                if (!base || !base->IsInventoryObject()) {
                    return;
                }
                const auto baseId = base->GetFormID();
                const std::lock_guard lock{ g_lootMutex };
                // The pickup may already have been recorded (event order isn't
                // guaranteed): upgrade it rather than wait for another one.
                if (!g_lootEvents.empty()) {
                    auto& last = g_lootEvents.back();
                    if (last.baseId == baseId && std::string_view(last.sourceKind) == "unknown" && now - last.recordedAt <= kPickupMatchWindow) {
                        last.sourceKind = "picked";
                        return;
                    }
                }
                g_recentActivations.push_back({ baseId, now });
                while (g_recentActivations.size() > 16) {
                    g_recentActivations.pop_front();
                }
            });
            return RE::BSEventNotifyControl::kContinue;
        }
    };

    // "Best currently held": the damage and armour rating the game shows for each carried item
    // (PlayerCharacter::GetDamage / GetArmorValue, with smithing, perks and skill), compared within
    // one class/slot. Base record values ranked badly (a modded dagger beat Dawnbreaker).
    struct BestHeld
    {
        std::string name;
        std::string kind;
        float value = -1.0f;
        std::int32_t count = 0;
        bool equipped = false;
    };

    void ConsiderBest(BestHeld& best, const std::string& name, const char* kind, float value, std::int32_t count, bool equipped)
    {
        bool better = best.name.empty() || value > best.value;
        if (!better && value == best.value) {
            // Ties: the one being worn, then alphabetical, so the pick is stable.
            better = (equipped && !best.equipped) || (equipped == best.equipped && name < best.name);
        }
        if (better) {
            best = BestHeld{ name, kind, value, count, equipped };
        }
    }

    const char* WeaponKindName(const RE::TESObjectWEAP* weapon)
    {
        switch (weapon->GetWeaponType()) {
        case RE::WEAPON_TYPE::kOneHandSword:
            return "Sword";
        case RE::WEAPON_TYPE::kOneHandDagger:
            return "Dagger";
        case RE::WEAPON_TYPE::kOneHandAxe:
            return "War Axe";
        case RE::WEAPON_TYPE::kOneHandMace:
            return "Mace";
        case RE::WEAPON_TYPE::kTwoHandSword:
            return "Greatsword";
        case RE::WEAPON_TYPE::kTwoHandAxe:
            // Battleaxes and warhammers share one animation type; the
            // vanilla weapon-type keyword tells them apart.
            return weapon->HasKeywordString("WeapTypeWarhammer") ? "Warhammer" : "Battleaxe";
        case RE::WEAPON_TYPE::kBow:
            return "Bow";
        case RE::WEAPON_TYPE::kCrossbow:
            return "Crossbow";
        default:
            return "";
        }
    }

    void RefreshLoot(Host::View::ViewHandle view, const InventoryMap* sharedInventory = nullptr)
    {
        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            logger::error("DovahHub: loot send failed because the Meridian view is invalid");
            return;
        }

        const auto museum = BuildMuseumStates();
        std::vector<LootEvent> events;
        std::uint64_t dropped = 0;
        {
            const std::lock_guard lock{ g_lootMutex };
            events.assign(g_lootEvents.begin(), g_lootEvents.end());
            dropped = g_lootDropped;
        }

        // Fixed slot order, matching the page: one-handed, two-handed,
        // ranged, shield, head, body, hands, feet.
        BestHeld best[8];
        if (auto* player = RE::PlayerCharacter::GetSingleton()) {
            std::optional<InventoryMap> ownInventory;
            for (const auto& [object, entry] : InventoryOf(player, sharedInventory, ownInventory)) {
                if (!object || entry.first <= 0 || !entry.second) {
                    continue;
                }
                const char* displayName = entry.second->GetDisplayName();
                if (!displayName || displayName[0] == '\0') {
                    continue;
                }
                const std::string name = displayName;
                const bool equipped = entry.second->IsWorn();

                if (const auto* weapon = object->As<RE::TESObjectWEAP>()) {
                    if (weapon->weaponData.flags.any(RE::TESObjectWEAP::Data::Flag::kNonPlayable) || weapon->IsBound()) {
                        continue;
                    }
                    int slot = -1;
                    switch (weapon->GetWeaponType()) {
                    case RE::WEAPON_TYPE::kOneHandSword:
                    case RE::WEAPON_TYPE::kOneHandDagger:
                    case RE::WEAPON_TYPE::kOneHandAxe:
                    case RE::WEAPON_TYPE::kOneHandMace:
                        slot = 0;
                        break;
                    case RE::WEAPON_TYPE::kTwoHandSword:
                    case RE::WEAPON_TYPE::kTwoHandAxe:
                        slot = 1;
                        break;
                    case RE::WEAPON_TYPE::kBow:
                    case RE::WEAPON_TYPE::kCrossbow:
                        slot = 2;
                        break;
                    default:
                        break; // unarmed, staffs: no base-damage class here
                    }
                    if (slot >= 0) {
                        ConsiderBest(best[slot], name, WeaponKindName(weapon), player->GetDamage(entry.second.get()), entry.first, equipped);
                    }
                    continue;
                }

                if (auto* armor = object->As<RE::TESObjectARMO>()) {
                    if (IsBodyArmor(armor)) {
                        continue;
                    }
                    // Clothing and jewellery have no armour rating, so they never count as "best".
                    if (!(armor->GetArmorRating() > 0.0f)) {
                        continue;
                    }
                    const float rating = player->GetArmorValue(entry.second.get());
                    if (armor->IsShield()) {
                        ConsiderBest(best[3], name, "Shield", rating, entry.first, equipped);
                        continue;
                    }
                    using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
                    if (armor->HasPartOf(Slot::kHead) || armor->HasPartOf(Slot::kHair)) {
                        ConsiderBest(best[4], name, "Head", rating, entry.first, equipped);
                    }
                    if (armor->HasPartOf(Slot::kBody)) {
                        ConsiderBest(best[5], name, "Body", rating, entry.first, equipped);
                    }
                    if (armor->HasPartOf(Slot::kHands)) {
                        ConsiderBest(best[6], name, "Hands", rating, entry.first, equipped);
                    }
                    if (armor->HasPartOf(Slot::kFeet)) {
                        ConsiderBest(best[7], name, "Feet", rating, entry.first, equipped);
                    }
                }
            }
        } else {
            logger::warn("DovahHub: best-held unavailable because the player reference is unavailable");
        }

        std::string script = "window.dovahhubSetLoot({\"events\":[";
        for (std::size_t i = 0; i < events.size(); ++i) {
            const auto& event = events[i];
            if (i) {
                script.push_back(',');
            }
            script += "{\"seq\":";
            script += std::to_string(event.sequence);
            script += ",\"formId\":";
            script += EscapeJavaScriptString(HexFormId(event.baseId));
            script += ",\"museum\":";
            script += MuseumStateJson(museum, event.baseId);
            script += ",\"name\":";
            script += EscapeJavaScriptString(event.name);
            script += ",\"count\":";
            script += std::to_string(event.count);
            script += ",\"category\":";
            script += EscapeJavaScriptString(InventoryCategoryLabel(event.categoryRank));
            script += ",\"source\":";
            script += EscapeJavaScriptString(event.sourceKind);
            script += ",\"sourceName\":";
            script += EscapeJavaScriptString(event.sourceName);
            script += ",\"location\":";
            script += EscapeJavaScriptString(event.location);
            script += ",\"day\":";
            script += EscapeJavaScriptString(event.day);
            script += ",\"time\":";
            script += EscapeJavaScriptString(event.time);
            script += ",\"dayIndex\":";
            script += std::to_string(event.dayIndex);
            script += '}';
        }
        script += "],\"dropped\":";
        script += std::to_string(dropped);
        script += ",\"best\":[";
        for (std::size_t i = 0; i < std::size(best); ++i) {
            if (i) {
                script.push_back(',');
            }
            if (best[i].name.empty()) {
                script += "null";
                continue;
            }
            script += "{\"name\":";
            script += EscapeJavaScriptString(best[i].name);
            script += ",\"kind\":";
            script += EscapeJavaScriptString(best[i].kind);
            script += ",\"value\":";
            script += FormatRecordValue(best[i].value);
            script += ",\"count\":";
            script += std::to_string(best[i].count);
            script += ",\"equipped\":";
            script += best[i].equipped ? "true" : "false";
            script += '}';
        }
        script += "]});";

        logger::info("DovahHub: loot snapshot resolved with {} events ({} dropped)", events.size(), dropped);
        if (g_viewApi->ExecuteJavaScript(view, script.c_str())) {
            logger::info("DovahHub: loot snapshot sent");
        } else {
            logger::error("DovahHub: loot send failed because Meridian rejected the dispatch");
        }
    }

