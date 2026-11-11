    // --- Magic actions. Favourites are the game's own MagicFavorites list; allowed actions
    // depend on the spell type. ---
    bool IsMagicFavorite(const RE::TESForm* form)
    {
        auto* favorites = RE::MagicFavorites::GetSingleton();
        if (!favorites || !form) {
            return false;
        }
        for (const auto* favorite : favorites->spells) {
            if (favorite == form) {
                return true;
            }
        }
        return false;
    }

    std::vector<std::string> AllowedSpellActions(RE::SpellItem* spell, bool right, bool left, bool voice, bool favorite)
    {
        std::vector<std::string> actions;
        switch (spell->GetSpellType()) {
        case RE::MagicSystem::SpellType::kSpell:
            if (spell->IsTwoHanded()) {
                if (!(right && left)) {
                    actions.emplace_back("equipBoth");
                }
            } else {
                if (g_rightHandSlot && !right) {
                    actions.emplace_back("equipRight");
                }
                if (g_leftHandSlot && !left) {
                    actions.emplace_back("equipLeft");
                }
            }
            actions.emplace_back(favorite ? "unfavorite" : "favorite");
            break;
        case RE::MagicSystem::SpellType::kPower:
        case RE::MagicSystem::SpellType::kLesserPower:
            if (!voice) {
                actions.emplace_back("equipPower");
            }
            actions.emplace_back(favorite ? "unfavorite" : "favorite");
            break;
        default:
            // Abilities are always on; voice powers are shout internals.
            break;
        }
        return actions;
    }

    // GetDescription re-reads the plugin/strings file every call, which made a spell refresh take
    // 60-100 ms with hundreds of spells. Descriptions don't change in play, so cache them per form
    // until a save loads. Created (0xFF) forms aren't cached since their IDs get reused.
    std::mutex g_descriptionMutex;
    std::unordered_map<RE::FormID, std::string> g_descriptionCache;

    // The game tags numbers in composed descriptions; with "<" and ">" as tags that reads "<25>%".
    // Keep the number, drop the brackets. Only a bracketed plain number is touched.
    std::string StripNumberTags(const std::string& text)
    {
        std::string out;
        out.reserve(text.size());
        for (std::size_t i = 0; i < text.size();) {
            if (text[i] == '<') {
                std::size_t j = i + 1;
                bool digit = false;
                while (j < text.size() && (std::isdigit(static_cast<unsigned char>(text[j])) || text[j] == '.' || text[j] == '-')) {
                    digit = digit || std::isdigit(static_cast<unsigned char>(text[j]));
                    ++j;
                }
                if (digit && j < text.size() && text[j] == '>') {
                    out.append(text, i + 1, j - i - 1);
                    i = j + 1;
                    continue;
                }
            }
            out.push_back(text[i++]);
        }
        return out;
    }

    std::string DescriptionOf(RE::TESDescription* description, RE::TESForm* form)
    {
        const RE::FormID id = form ? form->GetFormID() : 0;
        const bool cacheable = id != 0 && (id >> 24) != 0xFF;
        if (cacheable) {
            const std::lock_guard lock{ g_descriptionMutex };
            if (const auto it = g_descriptionCache.find(id); it != g_descriptionCache.end()) {
                return it->second;
            }
        }
        RE::BSString text;
        description->GetDescription(text, form);
        std::string result = text.data() ? text.data() : "";
        // Many mod spells have no description; the Magic menu builds one from the effects. Ask the
        // game for the same text, without number tags (engine call 11299/11427).
        if (result.empty() && form) {
            if (auto* magic = form->As<RE::MagicItem>()) {
                RE::BSString built;
                RE::MagicSystem::GetMagicItemDescription(built, magic, "", "");
                result = built.data() ? built.data() : "";
            }
        }
        result = StripNumberTags(result);
        if (cacheable) {
            const std::lock_guard lock{ g_descriptionMutex };
            g_descriptionCache.emplace(id, result);
        }
        return result;
    }

    void ClearDescriptionCache()
    {
        const std::lock_guard lock{ g_descriptionMutex };
        g_descriptionCache.clear();
    }

    class SpellVisitor final : public RE::Actor::ForEachSpellVisitor
    {
    public:
        SpellVisitor(RE::Actor* actor, std::vector<SpellRow>& rows) :
            actor_(actor), rows_(rows)
        {}

        RE::BSContainer::ForEachResult Visit(RE::SpellItem* spell) override
        {
            if (!spell) {
                return RE::BSContainer::ForEachResult::kContinue;
            }
            // Race, base-NPC and added spell lists can overlap; list each once.
            if (!seen_.insert(spell->GetFormID()).second) {
                ++duplicates;
                return RE::BSContainer::ForEachResult::kContinue;
            }

            const char* name = spell->GetName();
            if (!name || name[0] == '\0') {
                return RE::BSContainer::ForEachResult::kContinue;
            }

            SpellRow row;
            row.name = name;
            row.cost = static_cast<std::int32_t>(spell->CalculateMagickaCost(actor_));
            row.description = DescriptionOf(spell, spell);

            switch (spell->GetSpellType()) {
            case RE::MagicSystem::SpellType::kSpell:
                row.type = "Spell";
                row.category = SchoolCategory(spell->GetAssociatedSkill());
                for (const auto* effect : spell->effects) {
                    if (effect && effect->baseEffect) {
                        row.skillLevel = (std::max)(row.skillLevel, effect->baseEffect->GetMinimumSkillLevel());
                    }
                }
                break;
            case RE::MagicSystem::SpellType::kPower:
                row.type = "Power";
                row.category = "Powers";
                break;
            case RE::MagicSystem::SpellType::kLesserPower:
                row.type = "Lesser Power";
                row.category = "Powers";
                break;
            case RE::MagicSystem::SpellType::kVoicePower:
                // A shout's internals -- the game lists the shout, not these.
                ++voicePowers;
                return RE::BSContainer::ForEachResult::kContinue;
            case RE::MagicSystem::SpellType::kAbility:
                // Always-on abilities (race, perks, mods) aren't in the game's Magic menu; their visible
                // effects show under Active Effects instead.
                ++abilities;
                return RE::BSContainer::ForEachResult::kContinue;
            default:
                // Diseases/poisons/enchantments etc. surfaced via VisitSpells
                // are not meaningful in a spell list; skip them.
                return RE::BSContainer::ForEachResult::kContinue;
            }

            const bool right = actor_->GetEquippedObject(false) == spell;
            const bool left = actor_->GetEquippedObject(true) == spell;
            const bool voice = actor_->GetActorRuntimeData().selectedPower == spell;
            row.equipped = right || left || voice;
            row.slot = right && left ? "both" : right ? "right" : left ? "left" : voice ? "voice" : "";
            row.formId = std::to_string(spell->GetFormID());
            row.favorite = IsMagicFavorite(spell);
            row.actions = AllowedSpellActions(spell, right, left, voice, row.favorite);

            rows_.push_back(std::move(row));
            return RE::BSContainer::ForEachResult::kContinue;
        }

        std::size_t abilities = 0;
        std::size_t voicePowers = 0;
        std::size_t duplicates = 0;

    private:
        RE::Actor* actor_;
        std::vector<SpellRow>& rows_;
        std::unordered_set<RE::FormID> seen_;
    };

    void RefreshSpells(Host::View::ViewHandle view)
    {
        logger::info("DovahHub: spell refresh requested");

        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            logger::error("DovahHub: spell send failed because the Meridian view is invalid");
            return;
        }

        std::vector<SpellRow> rows;

        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            logger::warn("DovahHub: spells unavailable because the player reference is unavailable");
        } else {
            SpellVisitor visitor{ player, rows };
            player->VisitSpells(visitor);
            std::size_t powers = 0;
            for (const auto& row : rows) {
                if (row.category == "Powers") {
                    ++powers;
                }
            }
            logger::info("DovahHub: spells listed {} (powers {}); left out {} abilities, {} voice powers, {} repeats",
                rows.size(), powers, visitor.abilities, visitor.voicePowers, visitor.duplicates);

            if (auto* dataHandler = RE::TESDataHandler::GetSingleton()) {
                // What's equipped is the voice slot (Actor::selectedPower: a power or a shout).
                // GetCurrentShout() reads the shout being performed, not the equipped one.
                const auto* voiceForm = player->GetActorRuntimeData().selectedPower;
                for (auto* shout : dataHandler->GetFormArray<RE::TESShout>()) {
                    if (!shout || !shout->GetKnown()) {
                        continue;
                    }

                    const char* name = shout->GetName();
                    if (!name || name[0] == '\0') {
                        continue;
                    }

                    SpellRow row;
                    row.name = name;
                    row.category = "Shouts";
                    row.type = "Shout";
                    row.cost = 0;
                    row.equipped = (shout == voiceForm);
                    row.description = DescriptionOf(shout, shout);
                    row.formId = std::to_string(shout->GetFormID());
                    row.slot = row.equipped ? "voice" : "";
                    row.favorite = IsMagicFavorite(shout);
                    if (!row.equipped) {
                        row.actions.emplace_back("equipShout");
                    }
                    row.actions.emplace_back(row.favorite ? "unfavorite" : "favorite");
                    rows.push_back(std::move(row));
                }
            }

            if (auto* magicTarget = player->AsMagicTarget()) {
                if (auto* activeEffects = magicTarget->GetActiveEffectList()) {
                    // Match the game's Active Effects menu: hide "Hide in UI" effects (perk/mod bookkeeping),
                    // effects whose conditions aren't met, and dispelled ones. Exact repeats from the same
                    // source are listed once.
                    std::unordered_set<std::string> seenEffects;
                    for (auto* activeEffect : *activeEffects) {
                        if (!activeEffect || !activeEffect->effect || !activeEffect->effect->baseEffect) {
                            continue;
                        }

                        auto* baseEffect = activeEffect->effect->baseEffect;
                        if (baseEffect->data.flags.any(RE::EffectSetting::EffectSettingData::Flag::kHideInUI) ||
                            activeEffect->flags.any(RE::ActiveEffect::Flag::kInactive, RE::ActiveEffect::Flag::kDispelled) ||
                            activeEffect->conditionStatus.get() == RE::ActiveEffect::ConditionStatus::kFalse) {
                            continue;
                        }

                        const char* name = baseEffect->GetName();
                        if (!name || name[0] == '\0') {
                            continue;
                        }
                        const auto dedupeKey = std::to_string(baseEffect->GetFormID()) + "|" +
                                               std::to_string(activeEffect->spell ? activeEffect->spell->GetFormID() : 0);
                        if (!seenEffects.insert(dedupeKey).second) {
                            continue;
                        }

                        SpellRow row;
                        row.name = name;
                        row.category = "Active Effects";
                        row.type = "Effect";
                        row.cost = 0;
                        row.equipped = false;
                        if (auto* sourceSpell = activeEffect->spell ? activeEffect->spell->As<RE::SpellItem>() : nullptr) {
                            row.description = DescriptionOf(sourceSpell, sourceSpell);
                        }
                        rows.push_back(std::move(row));
                    }
                }
            }
        }

        std::string script = "window.dovahhubSetSpells([";
        bool firstSpell = true;
        for (const auto& row : rows) {
            if (!firstSpell) {
                script.push_back(',');
            }
            script += "{\"name\":";
            script += EscapeJavaScriptString(row.name);
            script += ",\"category\":";
            script += EscapeJavaScriptString(row.category);
            script += ",\"type\":";
            script += EscapeJavaScriptString(row.type);
            script += ",\"cost\":";
            script += std::to_string(row.cost);
            script += ",\"equipped\":";
            script += (row.equipped ? "true" : "false");
            script += ",\"description\":";
            script += EscapeJavaScriptString(row.description);
            script += ",\"formId\":";
            script += EscapeJavaScriptString(row.formId);
            script += ",\"slot\":";
            script += EscapeJavaScriptString(row.slot);
            script += ",\"favorite\":";
            script += row.favorite ? "true" : "false";
            if (row.skillLevel >= 0) {
                script += ",\"level\":";
                script += std::to_string(row.skillLevel);
            }
            script += ",\"actions\":[";
            for (std::size_t i = 0; i < row.actions.size(); ++i) {
                if (i) {
                    script.push_back(',');
                }
                script += EscapeJavaScriptString(row.actions[i]);
            }
            script += "]}";
            firstSpell = false;
        }
        script += "]);";

        logger::info("DovahHub: spell snapshot resolved with entry count {}", rows.size());
        if (rows.empty()) {
            logger::info("DovahHub: spell snapshot is empty");
        }

        if (g_viewApi->ExecuteJavaScript(view, script.c_str())) {
            logger::info("DovahHub: spells sent to page");
        } else {
            logger::error("DovahHub: spell send failed because Meridian rejected the dispatch");
        }
    }

    // Best-effort mapping from vanilla LocType keywords to location buckets.
    std::string LocationCategory(RE::BGSLocation* location)
    {
        if (location->HasKeywordByEditorID("LocTypeCity")) {
            return "Cities";
        }
        if (location->HasKeywordByEditorID("LocTypeTown")) {
            return "Towns";
        }
        if (location->HasKeywordByEditorID("LocTypeSettlement")) {
            return "Settlements";
        }
        if (location->HasAnyKeywordByEditorID(
                { "LocTypeCamp", "LocTypeGiantCamp", "LocTypeOrcStronghold", "LocTypeBanditCamp" })) {
            return "Camps";
        }
        if (location->HasAnyKeywordByEditorID({ "LocTypeMilitaryFort", "LocTypeFort", "LocTypeCastle" })) {
            return "Fortresses";
        }
        if (location->HasAnyKeywordByEditorID({ "LocTypeDungeon", "LocTypeCave", "LocTypeDraugrCrypt",
                "LocTypeMine", "LocTypeShipwreck", "LocTypeWarZone", "LocTypeCombatHideout",
                "LocTypeClearable" })) {
            return "Dungeons";
        }
        return "Other";
    }

    // The game's quest type, one category each, grouped as the vanilla journal does.
    // Quests without a type go under "Other".
    std::string QuestCategory(RE::QUEST_DATA::Type type)
    {
        using Type = RE::QUEST_DATA::Type;
        switch (type) {
        case Type::kMainQuest: return "Main Quest";
        case Type::kMagesGuild: return "College of Winterhold";
        case Type::kThievesGuild: return "Thieves Guild";
        case Type::kDarkBrotherhood: return "Dark Brotherhood";
        case Type::kCompanionsQuest: return "Companions";
        case Type::kMiscellaneous: return "Miscellaneous";
        case Type::kDaedric: return "Daedric";
        case Type::kSideQuest: return "Side Quest";
        case Type::kCivilWar: return "Civil War";
        case Type::kDLC01_Vampire: return "Dawnguard";
        case Type::kDLC02_Dragonborn: return "Dragonborn";
        default: return "Other";
        }
    }

    struct QuestObjectiveRow
    {
        std::string text;
        bool completed;
    };

    struct QuestRow
    {
        std::string id;
        std::string name;
        std::string category;
        bool completed;
        bool tracked = false;  // the journal's "active" tick
        std::string journal;
        std::vector<QuestObjectiveRow> objectives;
        std::string noteId;
        std::string note;
    };

    // Quest text carries substitution tokens ("<Alias=Target>", "<Alias.ShortName=Target>",
    // "<Global=Count>" ...) that the game fills in at display time. Resolve reference aliases
    // through the quest's alias map and globals by editor ID. Anything else (location aliases,
    // empty aliases) falls back to the alias name, spaced out, so a raw token never shows.
    bool EqualsIgnoreCase(std::string_view a, std::string_view b)
    {
        return a.size() == b.size() &&
               std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
                   return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
               });
    }

    // "BanditLeader" -> "Bandit Leader", "Mine_Boss" -> "Mine Boss".
    std::string HumanizeAliasName(std::string_view name)
    {
        std::string out;
        for (std::size_t i = 0; i < name.size(); ++i) {
            const char c = name[i];
            if (c == '_') {
                out.push_back(' ');
                continue;
            }
            if (i > 0 && std::isupper(static_cast<unsigned char>(c)) && std::islower(static_cast<unsigned char>(name[i - 1]))) {
                out.push_back(' ');
            }
            out.push_back(c);
        }
        return out;
    }

    std::string ResolveAliasToken(RE::TESQuest* quest, std::string_view aliasName, std::string_view modifier)
    {
        RE::TESObjectREFR* ref = nullptr;
        if (quest) {
            for (auto* alias : quest->aliases) {
                if (!alias || !EqualsIgnoreCase(alias->aliasName.c_str(), aliasName)) {
                    continue;
                }
                if (std::string_view(alias->GetTypeString().c_str()) == std::string_view("Ref")) {
                    ref = static_cast<RE::BGSRefAlias*>(alias)->GetReference();
                }
                break;
            }
        }

        const bool pronoun = modifier.starts_with("Pronoun");
        if (ref) {
            auto* actor = ref->As<RE::Actor>();
            auto* npc = actor ? actor->GetActorBase() : nullptr;
            if (pronoun && npc) {
                const bool female = npc->IsFemale();
                std::string word = "they";
                if (modifier.find("PosObj") != std::string_view::npos) {
                    word = female ? "hers" : "his";
                } else if (modifier.find("Pos") != std::string_view::npos) {
                    word = female ? "her" : "his";
                } else if (modifier.find("Obj") != std::string_view::npos) {
                    word = female ? "her" : "him";
                } else if (modifier.find("Ref") != std::string_view::npos) {
                    word = female ? "herself" : "himself";
                } else {
                    word = female ? "she" : "he";
                }
                if (modifier.find("Cap") != std::string_view::npos && !word.empty()) {
                    word[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(word[0])));
                }
                return word;
            }
            if (modifier == std::string_view("ShortName") && npc && !npc->shortName.empty()) {
                return npc->shortName.c_str();
            }
            if (const char* name = ref->GetDisplayFullName(); name && name[0] != '\0') {
                return name;
            }
        }
        if (pronoun) {
            if (modifier.find("PosObj") != std::string_view::npos) return "theirs";
            if (modifier.find("Pos") != std::string_view::npos) return "their";
            if (modifier.find("Obj") != std::string_view::npos) return "them";
            if (modifier.find("Ref") != std::string_view::npos) return "themselves";
            return "they";
        }
        return HumanizeAliasName(aliasName);
    }

    std::string ResolveQuestText(RE::TESQuest* quest, std::string_view text)
    {
        std::string out;
        out.reserve(text.size());
        std::size_t pos = 0;
        while (pos < text.size()) {
            const auto open = text.find('<', pos);
            const auto close = open == std::string_view::npos ? std::string_view::npos : text.find('>', open);
            if (open == std::string_view::npos || close == std::string_view::npos) {
                out.append(text.substr(pos));
                break;
            }
            out.append(text.substr(pos, open - pos));
            const auto token = text.substr(open + 1, close - open - 1);
            const auto equals = token.find('=');
            const auto kind = equals == std::string_view::npos ? std::string_view{} : token.substr(0, equals);
            const auto name = equals == std::string_view::npos ? std::string_view{} : token.substr(equals + 1);

            if (kind == std::string_view("Global") && !name.empty()) {
                auto* global = RE::TESForm::LookupByEditorID<RE::TESGlobal>(name);
                if (global && std::isfinite(global->value)) {
                    char buffer[32]{};
                    if (global->value == std::floor(global->value)) {
                        std::snprintf(buffer, sizeof(buffer), "%.0f", global->value);
                    } else {
                        std::snprintf(buffer, sizeof(buffer), "%.1f", global->value);
                    }
                    out += buffer;
                } else {
                    out += '?';
                }
            } else if (kind.starts_with("Alias") && !name.empty() && (kind.size() == 5 || kind[5] == '.')) {
                out += ResolveAliasToken(quest, name, kind.size() > 5 ? kind.substr(6) : std::string_view{});
            } else {
                // Not a substitution token (e.g. literal angle brackets): keep it.
                out.append(text.substr(open, close - open + 1));
            }
            pos = close + 1;
        }
        return out;
    }

    void RefreshQuests(Host::View::ViewHandle view)
    {
        logger::info("DovahHub: quest refresh requested");

        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            logger::error("DovahHub: quest send failed because the Meridian view is invalid");
            return;
        }

        std::vector<QuestRow> rows;

        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* dataHandler = RE::TESDataHandler::GetSingleton();
        if (!player || !dataHandler) {
            logger::warn("DovahHub: quests unavailable because the player or data handler is unavailable");
        } else {
            // Per-playthrough objective state comes from here (BGSQuestObjective::state isn't reliable).
            // Built once per refresh.
            std::unordered_map<RE::BGSQuestObjective*, RE::QUEST_OBJECTIVE_STATE> objectiveStates;
            for (const auto& instanced : player->GetPlayerRuntimeData().objectives) {
                if (instanced.Objective) {
                    objectiveStates[instanced.Objective] = instanced.InstanceState;
                }
            }

            // Quests the journal knows about. TESQuest::IsActive() is the journal's tracked flag, not
            // "running", so it can't filter on its own. Only objectives the journal actually shows count
            // (displayed, or completed/failed and still displayed); otherwise hidden quests such as
            // My Time of Need slip in.
            std::unordered_set<const RE::TESQuest*> journalQuests;
            for (const auto& [objective, state] : objectiveStates) {
                using State = RE::QUEST_OBJECTIVE_STATE;
                const bool shown = state == State::kDisplayed || state == State::kCompletedDisplayed || state == State::kFailedDisplayed;
                if (objective->ownerQuest && shown) {
                    journalQuests.insert(objective->ownerQuest);
                }
            }

            for (auto* quest : dataHandler->GetFormArray<RE::TESQuest>()) {
                if (!quest) {
                    continue;
                }
                const bool inJournal = quest->IsEnabled() && journalQuests.contains(quest);
                if (!(inJournal || quest->IsActive() || quest->IsCompleted())) {
                    continue;
                }

                const char* name = quest->GetFullName();
                if (!name || name[0] == '\0') {
                    continue;
                }

                QuestRow row;
                row.id = std::to_string(quest->GetFormID());
                row.name = ResolveQuestText(quest, name);
                row.category = QuestCategory(quest->GetType());
                row.completed = quest->IsCompleted();
                row.tracked = !row.completed && quest->IsActive();
                row.noteId = "quest:" + FormKey(quest);
                if (const auto it = g_noteMap.find(row.noteId); it != g_noteMap.end()) {
                    row.note = it->second;
                }

                // Current journal text comes from the player's quest log (a static stage read has no link
                // back to log text). The entry from the highest stage reached is the latest. Many misc
                // quests have none; the page shows the objectives instead.
                std::vector<RE::TESQuestStageItem*> logItems;
                for (auto* item : player->GetQuestLog()) {
                    if (item && item->owner == quest && item->hasLogEntry) {
                        logItems.push_back(item);
                    }
                }
                std::stable_sort(logItems.begin(), logItems.end(), [](const RE::TESQuestStageItem* a, const RE::TESQuestStageItem* b) {
                    const auto stageOf = [](const RE::TESQuestStageItem* item) { return item->owningStage ? item->owningStage->data.index : 0; };
                    return stageOf(a) > stageOf(b);
                });
                for (auto* item : logItems) {
                    if (const char* logText = item->GetLogEntry(quest); logText && logText[0] != '\0') {
                        row.journal = ResolveQuestText(quest, logText);
                        break;
                    }
                }

                for (auto* objective : quest->objectives) {
                    if (!objective) {
                        continue;
                    }

                    const char* rawObjectiveText = objective->displayText.c_str();
                    if (!rawObjectiveText || rawObjectiveText[0] == '\0') {
                        continue;
                    }
                    const std::string objectiveText = ResolveQuestText(quest, rawObjectiveText);

                    const auto stateIt = objectiveStates.find(objective);
                    if (stateIt == objectiveStates.end()) {
                        // No runtime instance for this objective: show it as completed only if the quest is done,
                        // otherwise skip rather than guess.
                        if (row.completed) {
                            row.objectives.push_back({ objectiveText, true });
                        }
                        continue;
                    }

                    switch (stateIt->second) {
                    case RE::QUEST_OBJECTIVE_STATE::kDisplayed:
                        row.objectives.push_back({ objectiveText, false });
                        break;
                    case RE::QUEST_OBJECTIVE_STATE::kCompleted:
                    case RE::QUEST_OBJECTIVE_STATE::kCompletedDisplayed:
                    case RE::QUEST_OBJECTIVE_STATE::kFailed:
                    case RE::QUEST_OBJECTIVE_STATE::kFailedDisplayed:
                        row.objectives.push_back({ objectiveText, true });
                        break;
                    default:
                        // kDormant: not yet revealed to the player, skip.
                        break;
                    }
                }

                rows.push_back(std::move(row));
            }
        }

        std::string script = "window.dovahhubSetQuests({\"quests\":[";
        bool firstQuest = true;
        for (const auto& row : rows) {
            if (!firstQuest) {
                script.push_back(',');
            }
            script += "{\"id\":";
            script += EscapeJavaScriptString(row.id);
            script += ",\"name\":";
            script += EscapeJavaScriptString(row.name);
            script += ",\"category\":";
            script += EscapeJavaScriptString(row.category);
            script += ",\"completed\":";
            script += (row.completed ? "true" : "false");
            script += ",\"tracked\":";
            script += (row.tracked ? "true" : "false");
            script += ",\"journal\":";
            script += EscapeJavaScriptString(row.journal);
            script += ",\"noteId\":";
            script += EscapeJavaScriptString(row.noteId);
            script += ",\"note\":";
            script += EscapeJavaScriptString(row.note);
            script += ",\"objectives\":[";
            bool firstObjective = true;
            for (const auto& objective : row.objectives) {
                if (!firstObjective) {
                    script.push_back(',');
                }
                script += "{\"text\":";
                script += EscapeJavaScriptString(objective.text);
                script += ",\"completed\":";
                script += (objective.completed ? "true" : "false");
                script += '}';
                firstObjective = false;
            }
            script += "]}";
            firstQuest = false;
        }
        script += "]});";

        const auto openQuests = std::ranges::count_if(rows, [](const QuestRow& row) { return !row.completed; });
        logger::info("DovahHub: quest snapshot resolved with count {} ({} open, {} completed)", rows.size(), openQuests, rows.size() - static_cast<std::size_t>(openQuests));
        if (rows.empty()) {
            logger::info("DovahHub: quest snapshot is empty");
        }

        if (g_viewApi->ExecuteJavaScript(view, script.c_str())) {
            logger::info("DovahHub: quest snapshot sent");
        } else {
            logger::error("DovahHub: quest send failed because Meridian rejected the dispatch");
        }
    }

