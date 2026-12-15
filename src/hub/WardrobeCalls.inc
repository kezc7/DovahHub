    // --- DHUB-116 to DHUB-120: the Wardrobe's newer page calls. Random outfits and the reroll, the settings (what
    // dressed people may wear in empty slots, who can be dressed, favourites), saving what someone wears, moving the
    // player's own pieces to a follower, and putting someone back in their own clothes. Game thread, through the
    // pump. ---

    // Re-dresses them now if what they should wear differs from what they wear. a_reroll: pick another Random
    // outfit for the situation that decides now, and wear it.
    bool WardrobeRedressIfChanged(RE::Actor* a_actor, bool a_reroll)
    {
        if (!a_actor->Is3DLoaded() || g_wardrobePreviewing.contains(a_actor->GetFormID())) {
            return true;
        }
        const bool fighting = a_actor->IsInCombat();
        const int now = fighting ? kWardrobeCombat : WardrobeSituationOf(a_actor);
        const auto worn = g_wardrobeWorn.find(a_actor->GetFormID());
        const int target = WardrobeResolve(FormKey(a_actor), fighting ? kWardrobeAdventuring : now, fighting, a_actor->GetFormID(), a_reroll);
        if (worn != g_wardrobeWorn.end() && worn->second.first == now && worn->second.second == target) {
            return true;
        }
        const bool ok = WardrobeApplyAssigned(a_actor, true);
        NotifyWhenDressed(a_actor->GetHandle());
        return ok;
    }

    int WardrobeSlotNamed(const std::string& a_name)
    {
        for (int i = 0; i < kWardrobeSlots; ++i) {
            if (a_name == kWardrobeSituationNames[i]) return i;
        }
        // The page calls the adventuring slot "everyday".
        return a_name == "everyday" ? kWardrobeAdventuring : -1;
    }

    nlohmann::json WardrobePayload(const char* a_payload)
    {
        auto json = nlohmann::json::parse(a_payload ? a_payload : "{}", nullptr, false);
        return json.is_object() ? json : nlohmann::json::object();
    }

    // Page: {refId, situation, ids: [outfit ids]}. Random on for that situation, picking from these outfits; an
    // empty list turns it off. Saved; they're re-dressed now if it changes what they wear.
    void OnWebWardrobeRandom(const char* a_payload)
    {
        const auto json = WardrobePayload(a_payload);
        const double refId = DovahHub::JsonRead::Value(json, "refId", 0.0);
        const int slot = WardrobeSlotNamed(DovahHub::JsonRead::Value(json, "situation", std::string()));
        // DHUB-161: only the numbers here (the page's thread); they're checked against the wardrobe on the game thread,
        // once it's loaded, so a pick is never dropped for a wardrobe that wasn't read yet.
        std::vector<int> asked;
        if (const auto it = json.find("ids"); it != json.end() && it->is_array()) {
            for (const auto& id : *it) {
                if (id.is_number_integer() && asked.size() < 64) {
                    const auto value = id.get<std::int64_t>();
                    if (value > 0 && value <= (std::numeric_limits<int>::max)()) asked.push_back(static_cast<int>(value));
                }
            }
        }
        const auto generation = DovahHub::SaveLifecycle::Lifecycle().OriginEpoch();  // DHUB-154
        DovahHub::GameThread::Defer([generation, refId, slot, asked]() {
            if (WardrobeCallStale(generation)) return;
            std::string why;
            auto* actor = WardrobeTarget(refId, &why);
            if (!actor || slot < 0) {
                SendWardrobeResult(false, actor ? "Unknown situation." : why);
                return;
            }
            std::vector<int> ids;
            for (const int id : asked) {
                if (id > 0 && WardrobeOutfitById(id) && ids.size() < 16 && std::find(ids.begin(), ids.end(), id) == ids.end()) {
                    ids.push_back(id);
                }
            }
            const auto person = FormKey(actor);
            auto pools = g_wardrobe.random[person];
            pools[slot] = ids;
            if (std::all_of(pools.begin(), pools.end(), [](const std::vector<int>& a_pool) { return a_pool.empty(); })) {
                g_wardrobe.random.erase(person);
            } else {
                g_wardrobe.random[person] = pools;
            }
            g_wardrobeRolls.erase(actor->GetFormID());
            SaveWardrobe();
            logger::info("DovahHub: wardrobe: {} {} Random {} ({} outfit(s))", person, kWardrobeSituationNames[slot], ids.empty() ? "off" : "on", ids.size());
            SendWardrobeState();
            SendWardrobeResult(WardrobeRedressIfChanged(actor), ids.empty() ? Ui("Random is off.") : Ui("Random picks from {0} outfits.", ids.size()));
        });
    }

    // Page: {refId}. Another Random outfit for the situation they're in now, on at once.
    void OnWebWardrobeReroll(const char* a_payload)
    {
        const double refId = ExtractJsonNumberField(a_payload, "refId").value_or(0.0);
        const auto generation = DovahHub::SaveLifecycle::Lifecycle().OriginEpoch();  // DHUB-154
        DovahHub::GameThread::Defer([generation, refId]() {
            if (WardrobeCallStale(generation)) return;
            std::string why;
            auto* actor = WardrobeTarget(refId, &why);
            if (!actor) {
                SendWardrobeResult(false, why);
                return;
            }
            const auto person = FormKey(actor);
            const int now = WardrobeSituationOf(actor);
            if (actor->IsInCombat() || DovahHub::WardrobeRules::RollSlot(WardrobePlanOf(person), now) < 0) {
                SendWardrobeResult(false, actor->IsInCombat() ? Ui("In a fight they wear their usual outfit.") : Ui("Random isn't on where they are now."));
                return;
            }
            const bool ok = WardrobeRedressIfChanged(actor, true);
            const auto worn = g_wardrobeWorn.find(actor->GetFormID());
            const auto* outfit = worn != g_wardrobeWorn.end() ? WardrobeOutfitById(worn->second.second) : nullptr;
            logger::info("DovahHub: wardrobe: {} rerolled for {}: {}", person, kWardrobeSituationNames[now], outfit ? outfit->name : std::string("their own outfit"));
            SendWardrobeState();
            SendWardrobeResult(ok, outfit ? Ui("Now {0}.", outfit->name) : Ui("No other outfit to pick."));
        });
    }

    // Page: {emptySlots, followers, friends, others, keepFavourites}. The Wardrobe's settings, saved with the game.
    void OnWebWardrobeSettings(const char* a_payload)
    {
        const auto json = WardrobePayload(a_payload);
        const auto generation = DovahHub::SaveLifecycle::Lifecycle().OriginEpoch();  // DHUB-154
        DovahHub::GameThread::Defer([generation, json]() {
            if (WardrobeCallStale(generation)) return;
            using namespace DovahHub::WardrobeRules;
            if (!g_wardrobeLoaded) {
                LoadWardrobe();
            }
            const auto before = g_wardrobe.emptySlots;
            if (json.contains("emptySlots")) g_wardrobe.emptySlots = EmptySlotsFrom(DovahHub::JsonRead::Value(json, "emptySlots", std::string()));
            if (json.contains("followers")) g_wardrobe.who.followers = AccessFrom(DovahHub::JsonRead::Value(json, "followers", std::string()), g_wardrobe.who.followers);
            if (json.contains("friends")) g_wardrobe.who.friends = AccessFrom(DovahHub::JsonRead::Value(json, "friends", std::string()), g_wardrobe.who.friends);
            if (json.contains("others")) g_wardrobe.who.others = AccessFrom(DovahHub::JsonRead::Value(json, "others", std::string()), g_wardrobe.who.others);
            if (json.contains("keepFavourites")) g_wardrobe.keepFavourites = DovahHub::JsonRead::Value(json, "keepFavourites", true);
            SaveWardrobe();
            logger::info("DovahHub: wardrobe settings: empty slots {}, followers and spouse {}, friends {}, everyone else {}, favourites {}",
                         EmptySlotsName(g_wardrobe.emptySlots), AccessName(g_wardrobe.who.followers), AccessName(g_wardrobe.who.friends),
                         AccessName(g_wardrobe.who.others), g_wardrobe.keepFavourites ? "kept" : "may move");
            // A stricter empty-slot rule takes effect on everyone dressed nearby now.
            if (g_wardrobe.emptySlots != before) {
                for (const auto& person : WardrobePeople()) {
                    auto* form = FormFromKey(person);
                    auto* actor = form ? form->As<RE::Actor>() : nullptr;
                    if (actor && actor->Is3DLoaded()) QueueWardrobeReapply(actor, NextWardrobeStagger(), "settings");
                }
            }
            SendWardrobeState();
            SendWardrobeResult(true, Ui("Saved."));
        });
    }

    // Page: {refId}. A new outfit in the library from the armour and clothing they wear now. Save only allows it.
    void OnWebWardrobeSaveWorn(const char* a_payload)
    {
        const double refId = ExtractJsonNumberField(a_payload, "refId").value_or(0.0);
        const auto generation = DovahHub::SaveLifecycle::Lifecycle().OriginEpoch();  // DHUB-154
        DovahHub::GameThread::Defer([generation, refId]() {
            if (WardrobeCallStale(generation)) return;
            std::string why;
            auto* actor = WardrobeTarget(refId, &why, true);
            if (!actor) {
                SendWardrobeResult(false, why);
                return;
            }
            WardrobeOutfit outfit;
            const char* name = actor->GetDisplayFullName();
            outfit.name = name && *name ? Ui("{0}'s clothes", name) : Ui("Their clothes");
            std::set<std::string> keys;
            for (const auto& [object, data] : actor->GetInventory([](RE::TESBoundObject& a_object) { return a_object.Is(RE::FormType::Armor); })) {
                if (!data.second || !data.second->IsWorn()) continue;
                const auto key = FormKey(object);
                if (key.empty() || !keys.insert(key).second) continue;
                outfit.items.push_back({ key, object->GetName() });
            }
            if (outfit.items.empty()) {
                SendWardrobeResult(false, Ui("They aren't wearing any armour or clothing."));
                return;
            }
            outfit.id = g_wardrobe.nextId++;
            g_wardrobe.outfits.push_back(outfit);
            SaveWardrobe();
            logger::info("DovahHub: wardrobe outfit {} '{}' saved from what {:08X} wears ({} item(s))", outfit.id, outfit.name, actor->GetFormID(), outfit.items.size());
            SendWardrobeState();
            SendWardrobeResult(true, Ui("Saved {0}.", outfit.name));
        });
    }

    // --- DHUB-120: the player's own pieces ---
    // Every armour record in any outfit this person wears (their usual, their situations, their Random pools).
    std::set<std::string> WardrobeRecordsFor(const std::string& a_person)
    {
        std::set<std::string> out;
        const auto plan = WardrobePlanOf(a_person);
        std::set<int> ids{ plan.usual };
        for (const int id : plan.slots) ids.insert(id);
        for (const auto& pool : plan.random) ids.insert(pool.begin(), pool.end());
        for (const int id : ids) {
            if (const auto* outfit = id > 0 ? WardrobeOutfitById(id) : nullptr) {
                for (const auto& item : outfit->items) out.insert(item.key);
            }
        }
        return out;
    }

    // May the player's pieces go to them? Followers and the spouse, with the Wardrobe allowed to dress them.
    RE::Actor* WardrobeMoveTarget(double a_refId, std::string* a_why)
    {
        auto* actor = WardrobeTarget(a_refId, a_why);
        if (actor && DovahHub::WardrobeRules::GroupOf(WardrobePersonOf(actor, WardrobeSpouses())) != DovahHub::WardrobeRules::Group::FollowersAndSpouse) {
            if (a_why) *a_why = "Only followers and your spouse can be given your own pieces.";  // DHUB-282
            return nullptr;
        }
        return actor;
    }

    // Page: {refId}. The player's pieces that could go to them: copies of their outfits' records. Quest items are
    // never listed; favourites (while the guard is on) and what the player wears are listed, but can't be picked.
    void OnWebWardrobeMovable(const char* a_payload)
    {
        const double refId = ExtractJsonNumberField(a_payload, "refId").value_or(0.0);
        const auto generation = DovahHub::SaveLifecycle::Lifecycle().OriginEpoch();  // DHUB-154
        DovahHub::GameThread::Defer([generation, refId]() {
            if (WardrobeCallStale(generation)) return;
            std::string why;
            auto* actor = WardrobeMoveTarget(refId, &why);
            auto* player = RE::PlayerCharacter::GetSingleton();
            nlohmann::json reply{ { "refId", refId }, { "pieces", nlohmann::json::array() }, { "why", why } };
            if (actor && player) {
                const auto person = FormKey(actor);
                for (const auto& key : WardrobeRecordsFor(person)) {
                    auto* form = FormFromKey(key);
                    auto* object = form ? form->As<RE::TESBoundObject>() : nullptr;
                    for (const auto& copy : WardrobeCopiesOf(player, object)) {
                        if (copy.quest || copy.outfitItem) continue;
                        const auto piece = WardrobeMovedOf(copy, key);
                        const bool offer = DovahHub::WardrobeRules::CanOffer(copy.quest, copy.favourite, copy.worn, g_wardrobe.keepFavourites);
                        reply["pieces"].push_back({ { "key", key }, { "enchant", piece.enchant }, { "temper", piece.temper }, { "name", piece.name },
                                                    { "enchanted", copy.enchanted }, { "favourite", copy.favourite }, { "worn", copy.worn },
                                                    { "offer", offer },
                                                    { "why", offer ? std::string() : copy.worn ? Ui("You're wearing it.") : Ui("A favourite: favourites stay with you.") } });
                    }
                }
            }
            const std::string script = "window.dovahhubWardrobeMovableList && window.dovahhubWardrobeMovableList(" +
                                       reply.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + ");";
            if (g_viewApi && g_viewApi->IsValid(g_view)) g_viewApi->ExecuteJavaScript(g_view, script.c_str());
        });
    }

    // Page: {refId, pieces: [{key, enchant, temper}]}. Moves those pieces of the player's to them, with their
    // enchantments and tempering, books them as the player's, and dresses them in them where their outfit has them.
    void OnWebWardrobeMove(const char* a_payload)
    {
        const auto json = WardrobePayload(a_payload);
        const double refId = DovahHub::JsonRead::Value(json, "refId", 0.0);
        std::vector<DovahHub::WardrobeRules::Moved> wanted;
        if (const auto it = json.find("pieces"); it != json.end() && it->is_array()) {
            for (const auto& piece : *it) {
                if (piece.is_object() && wanted.size() < 32) {
                    wanted.push_back({ DovahHub::JsonRead::Value(piece, "key", std::string()), DovahHub::JsonRead::Value(piece, "enchant", std::string()), DovahHub::JsonRead::Value(piece, "temper", 0), "" });
                }
            }
        }
        const auto generation = DovahHub::SaveLifecycle::Lifecycle().OriginEpoch();  // DHUB-154
        DovahHub::GameThread::Defer([generation, refId, wanted]() {
            if (WardrobeCallStale(generation)) return;
            std::string why;
            auto* actor = WardrobeMoveTarget(refId, &why);
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!actor || !player) {
                SendWardrobeResult(false, why);
                return;
            }
            const auto person = FormKey(actor);
            const auto records = WardrobeRecordsFor(person);
            int moved = 0;
            for (const auto& want : wanted) {
                if (!records.contains(want.key)) continue;
                auto* form = FormFromKey(want.key);
                auto* object = form ? form->As<RE::TESBoundObject>() : nullptr;
                for (const auto& copy : WardrobeCopiesOf(player, object)) {
                    if (copy.outfitItem || !DovahHub::WardrobeRules::CanOffer(copy.quest, copy.favourite, copy.worn, g_wardrobe.keepFavourites)) continue;
                    auto piece = WardrobeMovedOf(copy, want.key);
                    if (!piece.Same(want)) continue;
                    // DHUB-176: the books keep one of each piece; a second copy moved to them was taken and never
                    // written down, so Restore couldn't give it back. One already moved isn't moved again.
                    auto& books = g_wardrobe.moved[person];
                    if (std::any_of(books.begin(), books.end(), [&](const DovahHub::WardrobeRules::Moved& a_had) { return a_had.Same(piece); })) break;
                    // DHUB-209: booked only once it is with them; a move that didn't land leaves the books as they were.
                    const auto before = WardrobeCountOf(actor, copy.object);
                    player->RemoveItem(copy.object, 1, RE::ITEM_REMOVE_REASON::kStoreInContainer, copy.extra, actor);
                    const bool landed = DovahHub::WardrobeRules::Landed(before, WardrobeCountOf(actor, copy.object)) && WardrobeFindMoved(actor, piece);
                    if (!DovahHub::WardrobeRules::BookIfLanded(books, piece, landed)) {
                        logger::warn("DovahHub: wardrobe: the player's {} didn't reach {}; not booked", piece.name, person);
                        break;
                    }
                    logger::info("DovahHub: wardrobe: the player's {} moved to {} ({})", piece.name, person, piece.enchant.empty() ? "not enchanted" : piece.enchant);
                    ++moved;
                    break;
                }
            }
            SaveWardrobe();
            const bool ok = moved > 0 && actor->Is3DLoaded() ? WardrobeApplyAssigned(actor, true) : moved > 0;
            if (actor->Is3DLoaded()) NotifyWhenDressed(actor->GetHandle());
            const char* name = actor->GetDisplayFullName();
            SendWardrobeState();
            SendWardrobeResult(ok, moved > 0 ? Ui("Moved {0} of your pieces to {1}.", moved, name ? name : "them") : Ui("Nothing was moved."));
        });
    }

    // Page: {refId, giveBack}. Their own clothes again: no usual outfit, no situations, no Random. The player's
    // moved pieces come back to the player (giveBack), or stay theirs.
    void OnWebWardrobeRestore(const char* a_payload)
    {
        const auto json = WardrobePayload(a_payload);
        const double refId = DovahHub::JsonRead::Value(json, "refId", 0.0);
        const bool giveBack = DovahHub::JsonRead::Value(json, "giveBack", true);
        const auto generation = DovahHub::SaveLifecycle::Lifecycle().OriginEpoch();  // DHUB-154
        DovahHub::GameThread::Defer([generation, refId, giveBack]() {
            if (WardrobeCallStale(generation)) return;
            std::string why;
            auto* actor = WardrobeTarget(refId, &why);
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!actor || !player) {
                SendWardrobeResult(false, why);
                return;
            }
            const auto person = FormKey(actor);
            g_wardrobe.assignments.erase(person);
            g_wardrobe.situations.erase(person);
            g_wardrobe.random.erase(person);
            g_wardrobeRolls.erase(actor->GetFormID());
            int back = 0, left = 0, stuck = 0;
            if (const auto books = g_wardrobe.moved.find(person); books != g_wardrobe.moved.end()) {
                using DovahHub::WardrobeRules::GiveBack;
                // DHUB-209: an entry whose return didn't land stays on the books (they still have the piece); the rest go.
                // Without giveBack the pieces are theirs now, and the books empty.
                DovahHub::WardrobeRules::GiveBackMoved(books->second, [&](const DovahHub::WardrobeRules::Moved& a_piece) {
                    const auto copy = giveBack ? WardrobeFindMoved(actor, a_piece) : std::nullopt;
                    if (!copy) {
                        ++left;
                        return GiveBack::Gone;
                    }
                    const auto before = WardrobeCountOf(player, copy->object);
                    actor->RemoveItem(copy->object, 1, RE::ITEM_REMOVE_REASON::kStoreInContainer, copy->extra, player);
                    if (!DovahHub::WardrobeRules::Landed(before, WardrobeCountOf(player, copy->object))) {
                        logger::warn("DovahHub: wardrobe: the player's {} didn't come back from {}; kept on the books", a_piece.name, person);
                        ++stuck;
                        return GiveBack::Failed;
                    }
                    ++back;
                    return GiveBack::Returned;
                });
                if (books->second.empty()) g_wardrobe.moved.erase(books);
            }
            SaveWardrobe();
            const bool ok = WardrobeApplyAssigned(actor, true);
            NotifyWhenDressed(actor->GetHandle());
            const char* name = actor->GetDisplayFullName();
            logger::info("DovahHub: wardrobe: {} back in their own clothes; {} moved piece(s) given back, {} left with them, {} didn't come back", person, back, left, stuck);
            SendWardrobeState();
            SendWardrobeResult(ok, back > 0 ? Ui("{0} is back in their own clothes, and you have your {1} pieces back.", name ? name : "They", back)
                                   : left > 0 ? Ui("{0} is back in their own clothes and keeps your {1} pieces.", name ? name : "They", left)
                                              : Ui("{0} is back in their own clothes.", name ? name : "They"));
        });
    }

    // DHUB-119: people nearby, with what the Wardrobe may do for each, for its person list. The party first.
    nlohmann::json WardrobePeopleNearby()
    {
        nlohmann::json out = nlohmann::json::array();
        auto* lists = RE::ProcessLists::GetSingleton();
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!lists || !player) {
            return out;
        }
        const auto spouses = WardrobeSpouses();
        struct Row
        {
            int group;
            std::string name;
            nlohmann::json json;
        };
        std::vector<Row> rows;
        lists->ForAllActors([&](RE::Actor* a_actor) {
            auto* base = a_actor ? a_actor->GetActorBase() : nullptr;
            if (!a_actor || a_actor == player || !base || a_actor->IsDead() || !a_actor->Is3DLoaded() || a_actor->IsDisabled() ||
                IsSummonActor(a_actor, base) || rows.size() >= 80) {
                return RE::BSContainer::ForEachResult::kContinue;
            }
            auto* race = a_actor->GetRace();
            const char* name = PersonName(a_actor);
            if (!race || !race->data.flags.any(RE::RACE_DATA::Flag::kFaceGenHead) || !name || !*name) {
                return RE::BSContainer::ForEachResult::kContinue;
            }
            const auto verdict = DovahHub::WardrobeRules::AccessFor(g_wardrobe.who, WardrobePersonOf(a_actor, spouses));
            rows.push_back({ static_cast<int>(verdict.group), name,
                             { { "id", FormKey(a_actor) }, { "refId", a_actor->GetFormID() }, { "name", name },
                               { "group", verdict.group == DovahHub::WardrobeRules::Group::FollowersAndSpouse ? "followers" :
                                          verdict.group == DovahHub::WardrobeRules::Group::Friends ? "friends" : "others" },
                               { "access", DovahHub::WardrobeRules::AccessName(verdict.access) }, { "why", verdict.why },
                               { "following", InPlayerParty(a_actor) } } });  // DHUB-162
            return RE::BSContainer::ForEachResult::kContinue;
        });
        std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.group != b.group ? a.group < b.group : a.name < b.name; });
        for (auto& row : rows) out.push_back(std::move(row.json));
        return out;
    }

    // --- DHUB-117, DHUB-118: when a trade or gift with someone dressed closes, they're re-dressed: a better copy
    // the player gave them goes on, and gear in empty slots follows the Wardrobe setting. ---
    class WardrobeTradeSink final : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
    {
    public:
        RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
        {
            if (!a_event) {
                return RE::BSEventNotifyControl::kContinue;
            }
            const bool container = a_event->menuName == RE::ContainerMenu::MENU_NAME;
            const bool gift = a_event->menuName == RE::GiftMenu::MENU_NAME;
            if (!container && !gift) {
                return RE::BSEventNotifyControl::kContinue;
            }
            // DHUB-278: who the menu is with is read in GameThread::Run (now on the game thread, else at the next frame);
            // the close side goes the same way, so it comes after its open.
            const bool opening = a_event->opening;
            DovahHub::GameThread::Run([this, opening, container]() {
                if (opening) {
                    RE::NiPointer<RE::TESObjectREFR> target;
                    if (container) {
                        RE::LookupReferenceByHandle(RE::ContainerMenu::GetTargetRefHandle(), target);
                    } else if (auto* topics = RE::MenuTopicManager::GetSingleton()) {
                        target = topics->speaker.get();
                    }
                    auto* actor = target ? target->As<RE::Actor>() : nullptr;
                    _target = actor ? actor->GetFormID() : 0;
                    return;
                }
                const auto id = _target.exchange(0);
                bool assigned = false;
                {
                    const std::lock_guard lock{ g_wardrobeAssignedMutex };
                    assigned = id != 0 && g_wardrobeAssigned.contains(id);
                }
                if (assigned) {
                    DovahHub::GameThread::Defer([id]() {
                        if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(id); actor && actor->Is3DLoaded()) {
                            logger::info("DovahHub: wardrobe: a trade with {:08X} closed; re-dressing them", id);
                            QueueWardrobeReapply(actor, std::chrono::milliseconds(300), "trade");
                        }
                    });
                }
            });
            return RE::BSEventNotifyControl::kContinue;
        }

    private:
        std::atomic<RE::FormID> _target{ 0 };  // DHUB-278: one sink, events from whatever thread sends them
    };

    void WardrobeRegisterTradeSink()
    {
        static WardrobeTradeSink sink;
        if (auto* ui = RE::UI::GetSingleton()) {
            ui->AddEventSink<RE::MenuOpenCloseEvent>(&sink);
            logger::info("DovahHub: wardrobe trade sink registered");
        }
    }

    // --- The self-test's Wardrobe steps (SelfTestChecks.cpp), in stages a little apart so equips settle. It uses the
    // first follower nearby that the Wardrobe may dress, puts them in a test outfit of Skyrim.esm iron armour and
    // gauntlets, and leaves them as they were. Stage 0: the situation rules (DHUB-116), and dress the follower and
    // give them an iron helmet. Stage 1: the helmet follows the empty-slot setting (DHUB-117); move a pair of iron
    // gauntlets from the player to them. Stage 2: the gauntlets are theirs and on, and still there after a re-dress
    // (as after a load); give them back. Stage 3: put everything back. ---
    struct WardrobeSelfTestState
    {
        RE::FormID actor = 0;
        int outfit = 0;
        std::string person;
        std::optional<int> usual;
        std::optional<DovahHub::WardrobeRules::Slots> slots;
        std::optional<std::array<std::vector<int>, kWardrobeSlots>> random;
        std::optional<std::vector<DovahHub::WardrobeRules::Moved>> moved;
        bool helmetAdded = false;
        bool gauntletsAdded = false;
    };
    WardrobeSelfTestState g_wardrobeSelfTest;

    RE::TESObjectARMO* WardrobeTestArmor(RE::FormID a_local)
    {
        auto* data = RE::TESDataHandler::GetSingleton();
        return data ? data->LookupForm<RE::TESObjectARMO>(a_local, "Skyrim.esm") : nullptr;
    }

    // The situation rules, run here in the game: every Place, and the fallbacks the help text gives.
    std::string WardrobeSituationRulesCheck()
    {
        using namespace DovahHub::WardrobeRules;
        for (int bits = 0; bits < 128; ++bits) {
            Place p;
            p.sleeping = bits & 1; p.castle = bits & 2; p.home = bits & 4; p.town = bits & 8;
            p.outdoors = bits & 16; p.precipitation = bits & 32; p.snowyRegion = bits & 64;
            const int expect = p.sleeping ? kSleep : p.castle ? kCastle : p.home ? kHome : p.town ? kTown
                             : p.outdoors && (p.precipitation || p.snowyRegion) ? kCold : kAdventuring;
            if (SituationOf(p) != expect) return std::format("case {} gave {}, not {}", bits, kNames[SituationOf(p)], kNames[expect]);
        }
        Plan plan;
        plan.usual = 1;
        plan.slots[kTown] = 2;
        const auto exists = [](int a_id) { return a_id >= 1 && a_id <= 3; };
        int noRoll = 0;  // no Random here (a variable, so the compiler doesn't fold the check away)
        const auto none = [&noRoll](int) { return noRoll; };
        if (Resolve(plan, kCastle, false, exists, none) != 2 || Resolve(plan, kCold, false, exists, none) != 1 || Resolve(plan, kTown, true, exists, none) != 1) {
            return "Castle doesn't fall back to Town, Cold to Everyday, or a fight to the usual";
        }
        return {};
    }

    std::string WardrobeSelfTestJson(int a_stage)
    {
        using Json = nlohmann::json;
        using namespace DovahHub::WardrobeRules;
        Json steps = Json::array();
        const auto add = [&steps](const char* a_step, const char* a_result, std::string a_detail) {
            steps.push_back({ { "step", a_step }, { "result", a_result }, { "detail", std::move(a_detail) } });
        };
        const auto reply = [&steps](bool a_more) { return Json{ { "steps", steps }, { "more", a_more } }.dump(-1, ' ', false, Json::error_handler_t::replace); };
        auto& t = g_wardrobeSelfTest;
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* armor = WardrobeTestArmor(0x12E49);
        auto* gauntlets = WardrobeTestArmor(0x12E46);
        auto* helmet = WardrobeTestArmor(0x12E4D);
        auto* actor = t.actor ? RE::TESForm::LookupByID<RE::Actor>(t.actor) : nullptr;
        if (!g_wardrobeLoaded) LoadWardrobe();
        // DHUB-263: put everything back: the test outfit and the follower's books whatever is left, and the items and
        // the re-dress where the player and the follower still are. Stage 3, and any stage that stops early.
        const auto rollback = [&]() {
            if (player && gauntlets && t.gauntletsAdded) player->RemoveItem(gauntlets, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
            if (actor && helmet && t.helmetAdded) actor->RemoveItem(helmet, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
            std::erase_if(g_wardrobe.outfits, [&](const WardrobeOutfit& a_outfit) { return a_outfit.id == t.outfit; });
            if (t.usual) g_wardrobe.assignments[t.person] = *t.usual; else g_wardrobe.assignments.erase(t.person);
            if (t.slots) g_wardrobe.situations[t.person] = *t.slots;
            if (t.random) g_wardrobe.random[t.person] = *t.random;
            if (t.moved) g_wardrobe.moved[t.person] = *t.moved; else g_wardrobe.moved.erase(t.person);
            SaveWardrobe();
            if (actor) WardrobeApplyAssigned(actor, true, "selftest");
            logger::info("DovahHub: self-test: {} put back as they were{}", t.person, actor ? "" : " (in the books; they weren't there)");
            t = {};
        };

        if (a_stage == 0) {
            t = {};
            const auto wrong = WardrobeSituationRulesCheck();
            add("wardrobe.situations", wrong.empty() ? "pass" : "fail",
                wrong.empty() ? std::format("Sleep > Castle > Home > Town > Cold > Adventuring holds for 128 places; you are {} ({})",
                                            player ? kNames[WardrobeSituationOf(player)] : "nowhere", g_kwCastle ? "castles known" : "LocTypeCastle missing")
                              : wrong);
            if (!player || !armor || !gauntlets || !helmet) {
                add("wardrobe.emptyslots", "skip", "Skyrim.esm's iron armour, gauntlets or helmet isn't loaded");
                add("wardrobe.move", "skip", "Skyrim.esm's iron armour, gauntlets or helmet isn't loaded");
                return reply(false);
            }
            const auto spouses = WardrobeSpouses();
            RE::Actor* found = nullptr;
            if (auto* lists = RE::ProcessLists::GetSingleton()) {
                lists->ForAllActors([&](RE::Actor* a_actor) {
                    if (!found && a_actor && a_actor != player && InPlayerParty(a_actor) && a_actor->Is3DLoaded() && !a_actor->IsDead() &&  // DHUB-162
                        !a_actor->IsInCombat() && !a_actor->IsDisabled() && !g_wardrobePreviewing.contains(a_actor->GetFormID()) &&
                        AccessFor(g_wardrobe.who, WardrobePersonOf(a_actor, spouses)).access == Access::Full) {
                        found = a_actor;
                    }
                    return RE::BSContainer::ForEachResult::kContinue;
                });
            }
            if (!found) {
                add("wardrobe.emptyslots", "skip", "no follower the Wardrobe may dress is nearby and out of combat");
                add("wardrobe.move", "skip", "no follower the Wardrobe may dress is nearby and out of combat");
                return reply(false);
            }
            t.actor = found->GetFormID();
            t.person = FormKey(found);
            if (const auto it = g_wardrobe.assignments.find(t.person); it != g_wardrobe.assignments.end()) t.usual = it->second;
            if (const auto it = g_wardrobe.situations.find(t.person); it != g_wardrobe.situations.end()) t.slots = it->second;
            if (const auto it = g_wardrobe.random.find(t.person); it != g_wardrobe.random.end()) t.random = it->second;
            if (const auto it = g_wardrobe.moved.find(t.person); it != g_wardrobe.moved.end()) t.moved = it->second;
            WardrobeOutfit outfit{ g_wardrobe.nextId++, "Self-test iron", { { FormKey(armor), armor->GetName() }, { FormKey(gauntlets), gauntlets->GetName() } } };
            t.outfit = outfit.id;
            g_wardrobe.outfits.push_back(outfit);
            g_wardrobe.assignments[t.person] = t.outfit;
            g_wardrobe.situations.erase(t.person);
            g_wardrobe.random.erase(t.person);
            g_wardrobe.moved.erase(t.person);
            SaveWardrobe();
            found->AddObjectToContainer(helmet, nullptr, 1, nullptr);
            t.helmetAdded = true;
            if (auto* equip = RE::ActorEquipManager::GetSingleton()) equip->EquipObject(found, helmet, nullptr, 1, nullptr, false, true, false, true);
            WardrobeApplyAssigned(found, true, "selftest");
            return reply(true);
        }
        if (!actor || !player || !armor || !gauntlets || !helmet) {
            if (a_stage < 3) add(a_stage == 1 ? "wardrobe.emptyslots" : "wardrobe.move", "fail", "the test follower or the iron armour went away");
            if (t.outfit) rollback();
            return reply(false);
        }
        if (a_stage == 1) {
            bool helmetOn = false;
            for (const auto& copy : WardrobeCopiesOf(actor, helmet)) helmetOn = helmetOn || copy.worn;
            const bool keep = KeepExtra(g_wardrobe.emptySlots, WardrobeSlotsOf(helmet), WardrobeSlotsOf(armor) | WardrobeSlotsOf(gauntlets));
            add("wardrobe.emptyslots", helmetOn == keep ? "pass" : "fail",
                std::format("empty slots: {}; their helmet is {} ({})", EmptySlotsName(g_wardrobe.emptySlots), helmetOn ? "on" : "off",
                            keep ? "it may stay" : "it must come off"));
            player->AddObjectToContainer(gauntlets, nullptr, 1, nullptr);
            t.gauntletsAdded = true;
            const Moved want{ FormKey(gauntlets), "", 0, "" };
            for (const auto& copy : WardrobeCopiesOf(player, gauntlets)) {
                if (copy.outfitItem || !CanOffer(copy.quest, copy.favourite, copy.worn, g_wardrobe.keepFavourites) || !WardrobeMovedOf(copy, want.key).Same(want)) continue;
                player->RemoveItem(copy.object, 1, RE::ITEM_REMOVE_REASON::kStoreInContainer, copy.extra, actor);
                AddMoved(g_wardrobe.moved[t.person], WardrobeMovedOf(copy, want.key));
                break;
            }
            SaveWardrobe();
            WardrobeApplyAssigned(actor, true, "selftest");
            return reply(true);
        }
        if (a_stage == 2) {
            // DHUB-263: the book is copied first: the re-dress below can erase the follower's books.
            std::optional<Moved> book;
            if (const auto books = g_wardrobe.moved.find(t.person); books != g_wardrobe.moved.end() && books->second.size() == 1) book = books->second.front();
            const bool booked = book.has_value();
            const auto mine = booked ? WardrobeFindMoved(actor, *book) : std::nullopt;
            // As after a load: dressed again from the books.
            WardrobeApplyAssigned(actor, true, "selftest");
            const auto still = booked ? WardrobeFindMoved(actor, *book) : std::nullopt;
            int made = 0;
            for (const auto& copy : WardrobeCopiesOf(actor, gauntlets)) made += copy.outfitItem ? 1 : 0;
            const bool ok = booked && mine && still && made == 0;
            if (booked && still) {
                actor->RemoveItem(still->object, 1, RE::ITEM_REMOVE_REASON::kStoreInContainer, still->extra, player);
                g_wardrobe.moved.erase(t.person);
                SaveWardrobe();
            }
            add("wardrobe.move", ok ? "pass" : "fail",
                ok ? "a pair of your iron gauntlets went to them, stayed through a re-dress with no copy made, and came back"
                   : std::format("books {}, with them {}, after a re-dress {}, outfit copies made {}", booked ? "yes" : "no", mine ? "yes" : "no",
                                 still ? "yes" : "no", made));
            return reply(true);
        }
        // Stage 3: put everything back.
        rollback();
        return reply(false);
    }
