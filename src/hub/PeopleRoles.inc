    // ---- DHUB-125: People's roles, quest people, merchant stock, Find Item and Track on map. Everything here only
    // reads, except Track on map, which fills DovahHub.esp's one quest alias and hides other quests' markers until
    // tracking stops. Nothing is ever taken, moved or bought. ----

    struct PersonRoles
    {
        bool trainer = false;
        std::string trainSkill;  // the game's own name for the skill
        int trainMax = 0;        // up to which skill level, 0 when the class says nothing
        bool merchant = false;
        int vendorStart = -1, vendorEnd = -1;  // trading hours, from the merchant's faction
        bool fence = false;
        bool innkeeper = false;
        bool marry = false;
        std::vector<std::string> quests;  // the active quests that target them
    };

    struct RoleFactionSet
    {
        RE::TESFaction* trainer = nullptr;
        std::vector<RE::TESFaction*> trainerSkills;
        RE::TESFaction* innkeeper = nullptr;
        RE::TESFaction* fence = nullptr;
        RE::TESFaction* marriage = nullptr;
        RE::TESFaction* currentFollower = nullptr;
        bool done = false;
    };

    const RoleFactionSet& RoleFactions()
    {
        using namespace DovahHub::PeopleRoles;
        static RoleFactionSet set;
        if (set.done) return set;
        auto* data = RE::TESDataHandler::GetSingleton();
        if (!data) return set;
        const auto faction = [data](std::uint32_t a_id) { return data->LookupForm<RE::TESFaction>(a_id, "Skyrim.esm"); };
        set.trainer = faction(kJobTrainerFaction);
        for (auto id = kJobTrainerSkillFirst; id <= kJobTrainerSkillLast; ++id) {
            if (auto* skill = faction(id)) set.trainerSkills.push_back(skill);
        }
        set.innkeeper = faction(kJobInnkeeperFaction);
        set.fence = faction(kJobFenceFaction);
        set.marriage = faction(kPotentialMarriageFaction);
        set.currentFollower = faction(kCurrentFollowerFaction);
        set.done = true;
        logger::info("DovahHub: people roles: trainer {}, {} skill trainer factions, innkeeper {}, fence {}, marriage {}",
                     set.trainer ? "found" : "missing", set.trainerSkills.size(), set.innkeeper ? "found" : "missing",
                     set.fence ? "found" : "missing", set.marriage ? "found" : "missing");
        return set;
    }

    // The merchant faction an actor trades through: a vendor faction they're in, other than the follower's own trade.
    RE::TESFaction* MerchantFactionOf(RE::Actor* a_actor)
    {
        if (!a_actor) return nullptr;
        const auto& set = RoleFactions();
        RE::TESFaction* found = nullptr;
        RE::TESFaction* withContainer = nullptr;
        a_actor->VisitFactions([&](RE::TESFaction* a_faction, std::int8_t a_rank) {
            if (!a_faction || a_rank < 0 || !a_faction->IsVendor() || a_faction == set.currentFollower) return false;
            if (!found) found = a_faction;
            if (!withContainer && a_faction->vendorData.merchantContainer) withContainer = a_faction;
            return false;
        });
        return withContainer ? withContainer : found;
    }

    // Roles from the factions an actor is in (rank 0 or more) and their class.
    void FillRoles(RE::Actor* a_actor, RE::TESNPC* a_base, const std::vector<std::pair<RE::TESFaction*, std::int32_t>>& a_factions, PersonRoles& a_roles)
    {
        const auto& set = RoleFactions();
        for (const auto& [faction, rank] : a_factions) {
            if (!faction || rank < 0) continue;
            if (faction == set.trainer || std::ranges::find(set.trainerSkills, faction) != set.trainerSkills.end()) a_roles.trainer = true;
            if (faction == set.innkeeper) a_roles.innkeeper = true;
            if (faction == set.fence) a_roles.fence = true;
            if (faction == set.marriage) a_roles.marry = true;
            if (faction->IsVendor() && faction != set.currentFollower) {
                a_roles.merchant = true;
                if (faction->vendorData.vendorValues.buysStolen) a_roles.fence = true;
            }
        }
        if (a_roles.merchant) {
            if (auto* merchant = MerchantFactionOf(a_actor)) {
                a_roles.vendorStart = merchant->vendorData.vendorValues.startHour;
                a_roles.vendorEnd = merchant->vendorData.vendorValues.endHour;
            }
        }
        // What a trainer teaches is their class's: the skill, and the level training stops at.
        if (a_roles.trainer && a_base && a_base->npcClass && a_base->npcClass->data.maximumTrainingLevel > 0) {
            const auto skill = static_cast<int>(a_base->npcClass->data.teaches.get());
            if (skill >= 0 && skill <= 17) {
                if (auto* info = RE::ActorValueList::GetActorValueInfo(static_cast<RE::ActorValue>(static_cast<int>(RE::ActorValue::kOneHanded) + skill))) {
                    if (const char* name = info->GetFullName(); name && name[0]) a_roles.trainSkill = name;
                }
                a_roles.trainMax = a_base->npcClass->data.maximumTrainingLevel;
            }
        }
    }

    // DHUB-127: the player's spouses, from DovahHub's family record (the game's marriage).
    std::set<RE::FormID> PeopleSpouses()
    {
        std::set<RE::FormID> out;
        const auto family = DovahHub::Family::Snapshot(true);
        if (const auto it = family.find("members"); it != family.end() && it->is_array()) {
            for (const auto& member : *it) {
                if (member.is_object() && DovahHub::JsonRead::Value(member, "role", std::string()) == "spouse" && DovahHub::JsonRead::Value(member, "actor", 0u) != 0) {
                    out.insert(DovahHub::JsonRead::Value(member, "actor", 0u));
                }
            }
        }
        return out;
    }

    // DHUB-130: an older DFC's (API 1 to 3) followers it lists but doesn't hold: GetPartyJson's "members" with
    // "imported":false, read at most every quarter second (one Companions or People refresh asks for many people).
    // Game thread only.
    const std::set<RE::FormID>& DfcNotImported(const DFC_API::DFCApi1* a_dfc)
    {
        static std::set<RE::FormID> ids;
        static std::chrono::steady_clock::time_point read{};
        const auto now = std::chrono::steady_clock::now();
        if (now - read < std::chrono::milliseconds(250)) return ids;
        read = now;
        ids.clear();
        const char* text = a_dfc && a_dfc->GetPartyJson ? a_dfc->GetPartyJson() : nullptr;
        const auto party = nlohmann::json::parse(text ? text : "", nullptr, false);
        if (party.is_object() && party.contains("members") && party["members"].is_array()) {
            for (const auto& member : party["members"]) {
                if (!member.is_object() || DovahHub::JsonRead::Value(member, "imported", true)) continue;
                const auto id = DovahHub::JsonRead::Value(member, "id", std::string());
                if (id.size() == 8 && id.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos) ids.insert(static_cast<RE::FormID>(std::stoul(id, nullptr, 16)));
            }
        }
        return ids;
    }

    // DHUB-130: following the player, for Companions and People's Following tag: DFC's own verdict (API 4,
    // IsFollowingPlayer), an older DFC's party and the followers it lists but doesn't hold, or without DFC
    // CurrentFollowerFaction (rank 0 or above) and a player teammate. Game thread.
    // DHUB-138: the verdict with everything it rested on, for the Companions log line.
    struct FollowCheck
    {
        DovahHub::PeopleRoles::DfcFollow dfc;
        bool teammate = false;
        int rank = -1;
        bool following = false;
    };
    FollowCheck CheckFollowing(RE::Actor* a_actor)
    {
        FollowCheck out;
        if (!a_actor) return out;
        const auto id = a_actor->GetFormID();
        if (const auto* v4 = DFC_API::RequestApi4(); v4 && v4->IsFollowingPlayer) {
            out.dfc.api = 4;
            out.dfc.verdict = v4->IsFollowingPlayer(id);
        } else if (const auto* v1 = DFC_API::RequestApi(); v1 && v1->IsInParty) {
            out.dfc.api = 1;
            out.dfc.inParty = v1->IsInParty(id);
            out.dfc.notImported = !out.dfc.inParty && DfcNotImported(v1).contains(id);
        }
        const auto& set = RoleFactions();
        out.rank = set.currentFollower ? a_actor->GetFactionRank(set.currentFollower, false) : -1;
        out.teammate = a_actor->IsPlayerTeammate();
        out.following = DovahHub::PeopleRoles::Following(out.dfc, out.teammate, out.rank);
        return out;
    }

    bool InPlayerParty(RE::Actor* a_actor)
    {
        return a_actor && CheckFollowing(a_actor).following;
    }

    // DHUB-138: everyone on DFC's roster (GetPartyJson "members", held or not), by form ID: empty without DFC.
    std::set<RE::FormID> DfcRoster()
    {
        std::set<RE::FormID> ids;
        const auto* dfc = DFC_API::RequestApi();
        const char* text = dfc && dfc->GetPartyJson ? dfc->GetPartyJson() : nullptr;
        const auto party = nlohmann::json::parse(text ? text : "", nullptr, false);
        if (party.is_object() && party.contains("members") && party["members"].is_array()) {
            for (const auto& member : party["members"]) {
                const auto id = member.is_object() ? DovahHub::JsonRead::Value(member, "id", std::string()) : std::string();
                if (id.size() == 8 && id.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos) ids.insert(static_cast<RE::FormID>(std::stoul(id, nullptr, 16)));
            }
        }
        return ids;
    }

    // DHUB-138: the Companions log line for one person.
    void LogFollowCheck(RE::Actor* a_actor, bool a_near, const FollowCheck& a_check)
    {
        const char* name = a_actor ? PersonName(a_actor) : nullptr;
        logger::info("{}", DovahHub::PeopleRoles::FollowLine(name ? name : "", a_actor ? a_actor->GetFormID() : 0, a_near, a_check.dfc, a_check.teammate, a_check.rank));
    }

    // DHUB-138: at each Companions snapshot, one line for everyone who could be a companion: anyone loaded near the
    // player who is following, a teammate, in the follower faction or on DFC's roster; then everyone else on DFC's
    // roster, who isn't loaded near the player and so isn't asked about or listed. Game thread.
    void LogCompanionVerdicts()
    {
        const auto roster = DfcRoster();
        std::set<RE::FormID> logged;
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (auto* processLists = RE::ProcessLists::GetSingleton()) {
            processLists->ForAllActors([&](RE::Actor* actor) {
                if (!actor || actor == player) return RE::BSContainer::ForEachResult::kContinue;
                const auto check = CheckFollowing(actor);
                if (check.following || check.teammate || check.rank >= 0 || roster.contains(actor->GetFormID())) {
                    LogFollowCheck(actor, true, check);
                    logged.insert(actor->GetFormID());
                }
                return RE::BSContainer::ForEachResult::kContinue;
            });
        }
        for (const auto id : roster) {
            if (logged.contains(id)) continue;
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
            if (!actor) {
                logger::info("DovahHub: companions: {:08X}: on DFC's roster, but no such actor", id);
                continue;
            }
            LogFollowCheck(actor, false, CheckFollowing(actor));
        }
    }

    RE::TESQuest* TrackQuest()
    {
        auto* data = RE::TESDataHandler::GetSingleton();
        return data ? data->LookupForm<RE::TESQuest>(DovahHub::PeopleRoles::kTrackQuest, DovahHub::PeopleRoles::kPlugin) : nullptr;
    }

    // Everyone the journal's active quests point at: the targets of each objective shown (not completed), by quest name.
    std::unordered_map<RE::FormID, std::vector<std::string>> QuestTargets()
    {
        std::unordered_map<RE::FormID, std::vector<std::string>> out;
        auto* data = RE::TESDataHandler::GetSingleton();
        if (!data) return out;
        auto* ours = TrackQuest();
        for (auto* quest : data->GetFormArray<RE::TESQuest>()) {
            if (!quest || quest == ours || !quest->IsRunning() || quest->IsCompleted()) continue;
            const char* name = quest->GetName();
            if (!name || !name[0]) continue;
            for (auto* objective : quest->objectives) {
                if (!objective || objective->state.get() != RE::QUEST_OBJECTIVE_STATE::kDisplayed || !objective->targets) continue;
                for (std::uint32_t i = 0; i < objective->numTargets; ++i) {
                    const auto* target = objective->targets[i];
                    if (!target) continue;
                    const auto ref = quest->GetAliasedRef(target->alias).get();
                    auto* actor = ref ? ref->As<RE::Actor>() : nullptr;
                    if (!actor) continue;
                    auto& names = out[actor->GetFormID()];
                    if (std::ranges::find(names, name) == names.end() && names.size() < 8) names.emplace_back(name);
                }
            }
        }
        return out;
    }

    // The People list's last snapshot, for Find Item: who is known, where, and what they do. Game thread only.
    struct KnownPerson
    {
        RE::FormID refId = 0;
        std::string id, name, where;
        bool merchant = false, dead = false;
    };
    std::vector<KnownPerson> g_knownPeople;

    // ---- What someone has: a merchant's stock (their faction's chest) or a person's own inventory, look only. ----

    const char* ItemKind(RE::TESBoundObject* a_object)
    {
        if (!a_object) return "other";
        switch (a_object->GetFormType()) {
        case RE::FormType::Weapon: return "weapons";
        case RE::FormType::Armor: return "apparel";
        case RE::FormType::AlchemyItem: {
            auto* potion = a_object->As<RE::AlchemyItem>();
            return potion && potion->IsFood() ? "food" : "potions";
        }
        case RE::FormType::Ingredient: return "ingredients";
        case RE::FormType::Book: return "books";
        case RE::FormType::Scroll: return "scrolls";
        case RE::FormType::SoulGem: return "soulgems";
        case RE::FormType::Ammo: return "ammo";
        case RE::FormType::KeyMaster: return "keys";
        default: return "other";
        }
    }

    // The effects shown for an item: its enchantment's, or a potion's or scroll's. Never an ingredient's (the player
    // finds those out by eating them) and nothing for books or anything else.
    std::vector<std::string> ItemEffects(RE::TESBoundObject* a_object, const RE::InventoryEntryData* a_entry, std::vector<std::string>* a_names = nullptr)
    {
        std::vector<std::string> out;
        if (!a_object || a_object->GetFormType() == RE::FormType::Ingredient) return out;
        RE::MagicItem* magic = nullptr;
        if (auto* potion = a_object->As<RE::AlchemyItem>()) magic = potion;
        else if (auto* scroll = a_object->As<RE::ScrollItem>()) magic = scroll;
        else if (a_entry && a_entry->GetEnchantment()) magic = a_entry->GetEnchantment();
        else if (auto* enchantable = a_object->As<RE::TESEnchantableForm>(); enchantable && enchantable->formEnchanting) magic = enchantable->formEnchanting;
        if (!magic) return out;
        for (auto* effect : magic->effects) {
            if (!effect || !effect->baseEffect) continue;
            if (effect->baseEffect->data.flags.any(RE::EffectSetting::EffectSettingData::Flag::kHideInUI)) continue;
            const char* effectName = effect->baseEffect->GetFullName();
            std::string text = DovahHub::PeopleRoles::EffectText(effect->baseEffect->magicItemDescription.c_str(), effect->GetMagnitude(), effect->GetDuration());
            if (text.empty() && effectName) text = effectName;
            if (!text.empty() && out.size() < 6) out.push_back(std::move(text));
            if (a_names && effectName && effectName[0]) a_names->emplace_back(effectName);
        }
        return out;
    }

    struct HeldItem
    {
        std::string name;
        const char* kind = "other";
        std::vector<std::string> effects;
        std::vector<std::string> effectNames;
        std::int32_t count = 0;
        std::int32_t value = 0;
    };

    // What a container or person holds, without making anything (an inventory the game hasn't filled yet stays
    // unfilled: listing it must not roll a merchant's stock early). Gold is counted apart.
    std::vector<HeldItem> HeldItems(RE::TESObjectREFR* a_ref, std::int32_t& a_gold)
    {
        std::vector<HeldItem> out;
        a_gold = 0;
        if (!a_ref) return out;
        // DHUB-129: real items only. A leveled list the game hasn't rolled yet is never an item, nor is a form with no name.
        auto inventory = a_ref->GetInventory([](RE::TESBoundObject& a_object) { return a_object.GetFormType() != RE::FormType::LeveledItem; }, true);
        static const std::string missingName = GameSettingString("sMissingName", "Missing Name");
        for (auto& [object, data] : inventory) {
            const auto count = data.first;
            auto* entry = data.second.get();
            if (!object || count <= 0 || object->GetFormType() == RE::FormType::LeveledItem) continue;
            if (object->IsGold()) {
                a_gold += count;
                continue;
            }
            if (entry && entry->IsQuestObject()) continue;
            const char* name = entry ? entry->GetDisplayName() : object->GetName();
            if (!name || !DovahHub::PeopleRoles::ShowsAsItem(name, missingName)) continue;
            HeldItem item;
            item.name = name;
            item.kind = ItemKind(object);
            item.effects = ItemEffects(object, entry, &item.effectNames);
            item.count = count;
            item.value = DovahHub::PeopleRoles::ShownPrice(entry ? entry->GetValue() : object->GetGoldValue());
            out.push_back(std::move(item));
            if (out.size() >= 600) break;
        }
        std::ranges::sort(out, [](const HeldItem& a, const HeldItem& b) {
            return std::string_view(a.kind) != b.kind ? std::string_view(a.kind) < b.kind : DovahHub::PeopleRoles::Folded(a.name) < DovahHub::PeopleRoles::Folded(b.name);
        });
        return out;
    }

    // The [People] ShowInventories setting: people's own inventories on their page and in Find Item.
    std::atomic_bool g_peopleInventories{ false };

    nlohmann::json HeldJson(const std::vector<HeldItem>& a_items)
    {
        auto list = nlohmann::json::array();
        for (const auto& item : a_items) {
            // "value": null when the game gives no price (DHUB-129): the page shows none, never -1.
            list.push_back({ { "name", item.name }, { "kind", item.kind }, { "effects", item.effects }, { "count", item.count },
                             { "value", item.value >= 0 ? nlohmann::json(item.value) : nlohmann::json(nullptr) } });
        }
        return list;
    }

    void SendPeopleReply(const char* a_function, const nlohmann::json& a_reply)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) return;
        const auto script = std::format("window.{0} && window.{0}({1});", a_function, a_reply.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
    }

    // {"refId", "what": "stock" | "inventory", "token"} -> window.dovahhubPersonGoods({...}).
    void OnWebGetPersonGoods(const char* a_payload)
    {
        const auto ref = ExtractJsonNumberField(a_payload, "refId").value_or(0.0);
        const auto token = ExtractJsonNumberField(a_payload, "token").value_or(0.0);
        const auto what = ExtractJsonStringField(a_payload, "what");
        if (!std::isfinite(ref) || ref < 1 || ref > 4294967295.0 || ref != std::floor(ref) || (what != "stock" && what != "inventory")) return;
        DovahHub::GameThread::Defer([refId = static_cast<RE::FormID>(ref), token, what]() {
            nlohmann::json reply{ { "refId", refId }, { "token", token }, { "what", what } };
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(refId);
            if (!actor) {
                reply["error"] = "gone";
                SendPeopleReply("dovahhubPersonGoods", reply);
                return;
            }
            std::int32_t gold = 0;
            if (what == "inventory") {
                if (!g_peopleInventories.load()) {
                    reply["error"] = "off";
                } else {
                    reply["items"] = HeldJson(HeldItems(actor, gold));
                    reply["gold"] = gold;
                }
            } else {
                auto* faction = MerchantFactionOf(actor);
                auto* chest = faction ? faction->vendorData.merchantContainer : nullptr;
                if (!faction) {
                    reply["error"] = "notMerchant";
                } else if (!chest) {
                    reply["error"] = "noStock";
                } else {
                    reply["items"] = HeldJson(HeldItems(chest, gold));
                    reply["gold"] = gold;
                    reply["start"] = faction->vendorData.vendorValues.startHour;
                    reply["end"] = faction->vendorData.vendorValues.endHour;
                }
            }
            logger::info("DovahHub: people: {} of {:08X} read ({} items)", what, refId, reply.contains("items") ? reply["items"].size() : 0);
            SendPeopleReply("dovahhubPersonGoods", reply);
        });
    }

    // Find Item, game thread: every known merchant's stock (and, with ShowInventories on and asked for, every known
    // person's own inventory) searched by name and effect. Results by item, each with who has it.
    nlohmann::json FindItems(const std::string& a_query, bool a_inventories)
    {
        using DovahHub::PeopleRoles::Matches;
        nlohmann::json reply{ { "query", a_query } };
        std::vector<std::pair<std::string, nlohmann::json>> found;  // key: name and effects
        std::size_t merchants = 0, people = 0, holders = 0;
        const bool inventories = a_inventories && g_peopleInventories.load();
        for (const auto& person : g_knownPeople) {
            if (person.dead) continue;
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(person.refId);
            if (!actor) continue;
            const auto search = [&](RE::TESObjectREFR* a_from, const char* a_source) {
                std::int32_t gold = 0;
                bool any = false;
                for (const auto& item : HeldItems(a_from, gold)) {
                    if (!Matches(a_query, item.name, item.effectNames) && !Matches(a_query, item.name, item.effects)) continue;
                    any = true;
                    std::string key = item.name;
                    for (const auto& effect : item.effects) key += "\n" + effect;
                    auto it = std::ranges::find_if(found, [&key](const auto& f) { return f.first == key; });
                    if (it == found.end()) {
                        if (found.size() >= 120) continue;
                        found.emplace_back(key, nlohmann::json{ { "name", item.name }, { "kind", item.kind }, { "effects", item.effects }, { "who", nlohmann::json::array() } });
                        it = std::prev(found.end());
                    }
                    if (it->second["who"].size() < 12) {
                        it->second["who"].push_back({ { "id", person.id }, { "refId", person.refId }, { "name", person.name }, { "where", person.where },
                                                      { "count", item.count }, { "value", item.value >= 0 ? nlohmann::json(item.value) : nlohmann::json(nullptr) },
                                                      { "source", a_source } });
                    }
                }
                if (any) ++holders;
            };
            if (person.merchant) {
                auto* faction = MerchantFactionOf(actor);
                if (faction && faction->vendorData.merchantContainer) {
                    ++merchants;
                    search(faction->vendorData.merchantContainer, "stock");
                }
            }
            if (inventories) {
                ++people;
                search(actor, "inventory");
            }
        }
        auto items = nlohmann::json::array();
        for (auto& [key, item] : found) items.push_back(std::move(item));
        reply["items"] = std::move(items);
        reply["merchants"] = merchants;
        reply["people"] = people;
        reply["holders"] = holders;
        reply["inventories"] = inventories;
        return reply;
    }

    // {"query", "inventories", "token"} -> window.dovahhubFoundItems({...}).
    void OnWebFindItem(const char* a_payload)
    {
        auto query = ExtractJsonStringField(a_payload, "query");
        const bool inventories = ExtractJsonBoolField(a_payload, "inventories", false);
        const auto token = ExtractJsonNumberField(a_payload, "token").value_or(0.0);
        if (query.size() > 80) query.resize(80);
        DovahHub::GameThread::Defer([query, inventories, token]() {
            auto reply = FindItems(query, inventories);
            reply["token"] = token;
            logger::info("DovahHub: people: Find Item \"{}\": {} items across {} merchants{}", query, reply["items"].size(), reply["merchants"].get<std::size_t>(),
                         reply["inventories"].get<bool>() ? std::format(" and {} people", reply["people"].get<std::size_t>()) : "");
            SendPeopleReply("dovahhubFoundItems", reply);
        });
    }

    // ---- Track on map. The game saves the quest, its alias and the quests' journal flags with the save; DovahHub's
    // co-save keeps which quests it hid, so Stop tracking shows them again after a load too. ----

    constexpr std::uint32_t kTrackRecord = 'TRAK';
    constexpr std::uint32_t kTrackVersion = 1;
    struct TrackState
    {
        RE::FormID tracked = 0;
        std::vector<RE::FormID> hidden;
    };
    // DHUB-153: the game thread and the co-save callbacks (which SKSE may run on another thread) both use it.
    std::mutex g_trackMutex;
    TrackState g_track;  // under g_trackMutex

    // A Papyrus Quest function on any quest, through the script engine's own object for it (as a script handed the
    // quest would call it): the game's own SetObjectiveDisplayed and SetActive, which update the compass and map.
    template <class... Args>
    bool CallQuestFunction(RE::TESQuest* a_quest, const char* a_function, Args... a_args)
    {
        auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        if (!vm || !a_quest) return false;
        RE::BSScript::Variable variable;
        variable.Pack(a_quest);
        if (!variable.IsObject()) return false;
        std::unique_ptr<RE::BSScript::IFunctionArguments> arguments{ RE::MakeFunctionArguments(std::move(a_args)...) };
        RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
        RE::BSTSmartPointer<RE::BSScript::Object> object = variable.GetObject();
        const bool started = vm->DispatchMethodCall(object, a_function, arguments.get(), none);
        if (!started) logger::warn("DovahHub: track: {} on quest {:08X} could not be started", a_function, a_quest->GetFormID());
        return started;
    }

    std::vector<DovahHub::PeopleRoles::QuestFlag> QuestFlagsNow()
    {
        std::vector<DovahHub::PeopleRoles::QuestFlag> out;
        if (auto* data = RE::TESDataHandler::GetSingleton()) {
            for (auto* quest : data->GetFormArray<RE::TESQuest>()) {
                if (quest) out.push_back({ quest->GetFormID(), quest->IsRunning(), quest->IsActive() });
            }
        }
        return out;
    }

    nlohmann::json TrackStateJson(const char* a_outcome = nullptr)
    {
        const std::lock_guard lock{ g_trackMutex };
        nlohmann::json state{ { "plugin", TrackQuest() != nullptr }, { "tracking", g_track.tracked }, { "hidden", g_track.hidden.size() } };
        if (auto* actor = g_track.tracked ? RE::TESForm::LookupByID<RE::Actor>(g_track.tracked) : nullptr) {
            state["id"] = FormKey(actor);
            if (const char* name = PersonName(actor)) state["name"] = name;
        }
        if (a_outcome) state["outcome"] = a_outcome;
        return state;
    }

    // Starts (or moves) tracking to a_actor. Returns "" or why not.
    std::string TrackPerson(RE::Actor* a_actor, const std::string& a_objectiveText)
    {
        using namespace DovahHub::PeopleRoles;
        const std::lock_guard lock{ g_trackMutex };
        auto* quest = TrackQuest();
        if (!quest) return "plugin";
        if (!a_actor || a_actor->IsDead()) return "gone";
        if (!quest->IsRunning() && !quest->Start()) return "start";
        quest->ForceRefIntoAlias(kTrackAlias, a_actor);
        if (quest->GetAliasedRef(kTrackAlias).get().get() != a_actor) return "alias";
        for (auto* objective : quest->objectives) {
            if (objective && objective->index == kTrackObjective && !a_objectiveText.empty()) objective->displayText = a_objectiveText.c_str();
        }
        for (const auto id : ToHide(QuestFlagsNow(), quest->GetFormID(), g_track.hidden)) {
            if (auto* other = RE::TESForm::LookupByID<RE::TESQuest>(id); other && CallQuestFunction(other, "SetActive", false)) g_track.hidden.push_back(id);
        }
        CallQuestFunction(quest, "SetObjectiveDisplayed", static_cast<std::int32_t>(kTrackObjective), true, true);
        CallQuestFunction(quest, "SetActive", true);
        g_track.tracked = a_actor->GetFormID();
        logger::info("DovahHub: track: {} ({:08X}) tracked; {} other quests' markers hidden", PersonName(a_actor) ? PersonName(a_actor) : "?", g_track.tracked,
                     g_track.hidden.size());
        return {};
    }

    void StopTracking()
    {
        using namespace DovahHub::PeopleRoles;
        const std::lock_guard lock{ g_trackMutex };
        const auto shown = ToShow(g_track.hidden, QuestFlagsNow());
        for (const auto id : shown) {
            if (auto* other = RE::TESForm::LookupByID<RE::TESQuest>(id)) CallQuestFunction(other, "SetActive", true);
        }
        if (auto* quest = TrackQuest(); quest && quest->IsRunning()) {
            CallQuestFunction(quest, "SetObjectiveDisplayed", static_cast<std::int32_t>(kTrackObjective), false, false);
            CallQuestFunction(quest, "Stop");
        }
        logger::info("DovahHub: track: stopped; {} quests' markers shown again ({} had ended)", shown.size(), g_track.hidden.size() - shown.size());
        g_track = {};
    }

    // {"refId", "text"} tracks; {"stop":true} stops; {} asks how it stands -> window.dovahhubTrackState({...}).
    void OnWebTrackPerson(const char* a_payload)
    {
        const bool stop = ExtractJsonBoolField(a_payload, "stop", false);
        const auto ref = ExtractJsonNumberField(a_payload, "refId").value_or(0.0);
        auto text = ExtractJsonStringField(a_payload, "text");
        if (text.size() > 200) text.resize(200);
        const bool valid = std::isfinite(ref) && ref >= 1 && ref <= 4294967295.0 && ref == std::floor(ref);
        const auto generation = DovahHub::SaveLifecycle::Lifecycle().OriginEpoch();
        if (!g_saveReady.load()) return;
        DovahHub::GameThread::Defer([generation, stop, valid, refId = valid ? static_cast<RE::FormID>(ref) : 0, text]() {
            if (!g_saveReady.load() || generation != g_characterGeneration.load()) return;
            if (stop) {
                StopTracking();
                SendPeopleReply("dovahhubTrackState", TrackStateJson("stopped"));
                return;
            }
            if (!valid) {
                SendPeopleReply("dovahhubTrackState", TrackStateJson());
                return;
            }
            const auto why = TrackPerson(RE::TESForm::LookupByID<RE::Actor>(refId), text);
            if (!why.empty()) logger::warn("DovahHub: track: {:08X} not tracked ({})", refId, why);
            SendPeopleReply("dovahhubTrackState", TrackStateJson(why.empty() ? "tracking" : why.c_str()));
        });
    }

    void SaveTrack(SKSE::SerializationInterface* a_intfc)
    {
        const std::lock_guard lock{ g_trackMutex };
        if (!g_track.tracked && g_track.hidden.empty()) return;
        if (!a_intfc->OpenRecord(kTrackRecord, kTrackVersion)) return;
        const auto count = static_cast<std::uint32_t>(g_track.hidden.size());
        bool ok = a_intfc->WriteRecordData(g_track.tracked) && a_intfc->WriteRecordData(count);
        for (const auto id : g_track.hidden) ok = ok && a_intfc->WriteRecordData(id);
        if (!ok) logger::error("DovahHub: track: the tracking record could not be written to the co-save");
    }

    void LoadTrack(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version)
    {
        const std::lock_guard lock{ g_trackMutex };
        g_track = {};
        if (a_version != kTrackVersion) return;
        // DHUB-169: each value only when it was read whole (TrackRecord.h).
        const auto raw = DovahHub::TrackRecord::Decode([a_intfc](void* a_into, std::uint32_t a_bytes) { return a_intfc->ReadRecordData(a_into, a_bytes); });
        if (!raw) {
            logger::warn("DovahHub: track: the tracking record was cut short; nothing tracked");
            return;
        }
        RE::FormID resolved = 0;
        if (raw->tracked && a_intfc->ResolveFormID(raw->tracked, resolved)) g_track.tracked = resolved;
        for (const auto id : raw->hidden) {
            if (a_intfc->ResolveFormID(id, resolved)) g_track.hidden.push_back(resolved);
        }
    }

    void RevertTrack()
    {
        const std::lock_guard lock{ g_trackMutex };
        g_track = {};
    }

    // ---- The self-test (DHUB-125): role detection, quest people, Find Item, and tracking that hides and restores other
    // quests' markers. Each stage reports; the next runs 1.5 s later so the script engine has run the quest calls. ----
    struct PeopleSelfTest
    {
        RE::FormID person = 0;
        std::vector<RE::FormID> active;  // journal-active quests before tracking
        bool wasTracking = false;
    } g_peopleSelfTest;

    std::string PeopleSelfTestJson(int a_stage)
    {
        using Json = nlohmann::json;
        Json steps = Json::array();
        const auto add = [&steps](const char* a_step, const char* a_result, std::string a_detail) {
            steps.push_back({ { "step", a_step }, { "result", a_result }, { "detail", std::move(a_detail) } });
        };
        const auto reply = [&steps](bool a_more) { return Json{ { "steps", steps }, { "more", a_more } }.dump(-1, ' ', false, Json::error_handler_t::replace); };
        auto& t = g_peopleSelfTest;
        auto* quest = TrackQuest();

        if (a_stage == 0) {
            t = {};
            const auto& set = RoleFactions();
            const bool factions = set.trainer && set.innkeeper && set.fence && set.marriage && set.trainerSkills.size() == 18;
            std::size_t counts[6]{};
            for (const auto& person : g_knownPeople) counts[0] += person.merchant ? 1 : 0;
            add("people.roles", factions ? "pass" : "fail",
                factions ? std::format("Skyrim.esm's trainer (and 18 skill trainer), innkeeper, fence and marriage factions found; {} known merchants", counts[0])
                         : "a role faction is missing from Skyrim.esm by its form ID");
            const auto targets = QuestTargets();
            std::size_t named = 0;
            for (const auto& [id, quests] : targets) named += quests.size();
            add("people.quests", "pass", std::format("{} people are targets of the journal's active quests ({} quest links)", targets.size(), named));
            const auto found = FindItems("a", false);
            add("people.find", "pass", std::format("searching \"a\" read {} merchants' stock and found {} items, nothing moved", found["merchants"].get<std::size_t>(),
                                                   found["items"].size()));
            if (!quest) {
                add("people.track", "skip", "DovahHub.esp isn't active, so there's no quest to track with");
                return reply(false);
            }
            RE::Actor* person = nullptr;
            for (const auto& known : g_knownPeople) {
                auto* actor = known.dead ? nullptr : RE::TESForm::LookupByID<RE::Actor>(known.refId);
                if (actor && !actor->IsDead()) {
                    person = actor;
                    break;
                }
            }
            if (!person) {
                add("people.track", "skip", "no one alive on People to track; open People once and run it again");
                return reply(false);
            }
            t.wasTracking = [] { const std::lock_guard lock{ g_trackMutex }; return g_track.tracked != 0; }();
            if (t.wasTracking) StopTracking();
            for (const auto& flag : QuestFlagsNow()) {
                if (flag.running && flag.active && flag.id != quest->GetFormID()) t.active.push_back(flag.id);
            }
            t.person = person->GetFormID();
            const auto why = TrackPerson(person, "Self-test");
            if (!why.empty()) {
                add("people.track", "fail", "tracking didn't start: " + why);
                return reply(false);
            }
            return reply(true);
        }
        if (a_stage == 1) {
            auto* held = quest ? quest->GetAliasedRef(DovahHub::PeopleRoles::kTrackAlias).get().get() : nullptr;
            bool shown = false;
            if (quest) {
                for (auto* objective : quest->objectives) {
                    if (objective && objective->index == DovahHub::PeopleRoles::kTrackObjective) shown = objective->state.get() == RE::QUEST_OBJECTIVE_STATE::kDisplayed;
                }
            }
            std::size_t stillActive = 0;
            for (const auto id : t.active) {
                if (auto* other = RE::TESForm::LookupByID<RE::TESQuest>(id); other && other->IsActive()) ++stillActive;
            }
            const bool ok = quest && quest->IsRunning() && held && held->GetFormID() == t.person && shown && stillActive == 0;
            add("people.track", ok ? "pass" : "fail",
                std::format("quest {}, alias holds {}, objective {}, {} of {} other active quests hidden", quest && quest->IsRunning() ? "running" : "not running",
                            held && held->GetFormID() == t.person ? "the person" : "someone else", shown ? "shown" : "not shown", t.active.size() - stillActive, t.active.size()));
            StopTracking();
            return reply(true);
        }
        std::size_t back = 0;
        for (const auto id : t.active) {
            if (auto* other = RE::TESForm::LookupByID<RE::TESQuest>(id); other && (other->IsActive() || !other->IsRunning())) ++back;
        }
        const bool stopped = !quest || !quest->IsRunning();
        add("people.untrack", back == t.active.size() && stopped ? "pass" : "fail",
            std::format("tracking quest {}; {} of {} quests' markers shown again", stopped ? "stopped" : "still running", back, t.active.size()));
        if (t.wasTracking) add("people.untrack.note", "pass", "you were tracking someone before the test; track them again from People");
        return reply(false);
    }
