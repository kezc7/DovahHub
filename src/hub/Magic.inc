    // --- DHUB-195: the Magic tab (spell actions, cached descriptions and the spell refresh) is in src/Magic.cpp; the names
    // stay as they were here. ---
    using DovahHub::Magic::StripNumberTags;
    using DovahHub::Magic::DescriptionOf;
    using DovahHub::Magic::ClearDescriptionCache;
    using DovahHub::Magic::RefreshSpells;

    // DHUB-195: quest and location text is in src/QuestText.cpp.
    using DovahHub::QuestText::LocationCategory;
    using DovahHub::QuestText::QuestCategory;
    using DovahHub::QuestText::EqualsIgnoreCase;
    using DovahHub::QuestText::HumanizeAliasName;
    using DovahHub::QuestText::ResolveAliasToken;
    using DovahHub::QuestText::ResolveQuestText;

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

