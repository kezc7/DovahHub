    // --- Containers through the game's own ContainerMenu (experimental, Settings > Containers).
    // Opening a container hides the game's menu and we open over it with a Container screen built
    // from the menu's item list. Take / Store / Take all press the menu's own controls
    // (ItemTransfer [count, viewingContainer], TakeAllItems), so the game handles stealing, crime,
    // weight and mod rules. Closing shows the game's menu again. ---
    std::atomic_bool g_containerHidden{ false };

    const char* ContainerModeName(RE::ContainerMenu::ContainerMode a_mode)
    {
        switch (a_mode) {
        case RE::ContainerMenu::ContainerMode::kLoot:
            return "loot";
        case RE::ContainerMenu::ContainerMode::kSteal:
            return "steal";
        case RE::ContainerMenu::ContainerMode::kPickpocket:
            return "pickpocket";
        case RE::ContainerMenu::ContainerMode::kNPCMode:
            return "npc";
        default:
            return "unknown";
        }
    }

    // Which side each list entry is on: 1 container, 2 player, 0 unknown. The owner handle is the
    // player's on every entry, so it can't tell sides apart. An item held by only one side settles
    // it; items both hold (gold) follow the filter flag's vote among the settled entries.
    std::vector<int> ContainerSides(RE::ItemList* a_list, RE::TESObjectREFR* a_target, RE::PlayerCharacter* a_player, std::string* a_flagsLog)
    {
        std::vector<int> sides(a_list ? a_list->items.size() : 0, 0);
        if (!a_list) {
            return sides;
        }
        std::unordered_map<RE::TESBoundObject*, std::int32_t> inTarget, inPlayer;
        if (a_target) {
            for (const auto& [object, entry] : a_target->GetInventory()) {
                if (object && entry.first > 0) inTarget[object] = entry.first;
            }
        }
        if (a_player) {
            for (const auto& [object, entry] : a_player->GetInventory()) {
                if (object && entry.first > 0) inPlayer[object] = entry.first;
            }
        }
        std::map<std::uint32_t, std::pair<int, int>> flagVotes;  // flag -> (container, player)
        for (std::uint32_t index = 0; index < a_list->items.size(); ++index) {
            auto* item = a_list->items[index];
            auto* object = item && item->data.objDesc ? item->data.objDesc->object : nullptr;
            if (!object) {
                continue;
            }
            const bool t = inTarget.contains(object);
            const bool p = inPlayer.contains(object);
            if (t != p) {
                sides[index] = t ? 1 : 2;
                auto& vote = flagVotes[item->data.GetFilterFlag()];
                (t ? vote.first : vote.second)++;
            }
        }
        for (std::uint32_t index = 0; index < a_list->items.size(); ++index) {
            auto* item = a_list->items[index];
            // Entries can have no item behind them; the game's GetFilterFlag/GetName read through objDesc
            // unchecked, which crashed trading.
            if (!item || !item->data.objDesc || !item->data.objDesc->object || sides[index] != 0) {
                continue;
            }
            // Only items both sides hold need the vote; an item neither holds is a stale entry and isn't read.
            if (!inTarget.contains(item->data.objDesc->object) || !inPlayer.contains(item->data.objDesc->object)) {
                continue;
            }
            // An entry's count matching one side's count and not the other's settles it (the flag vote
            // alone could leave gold on neither side).
            const auto object = item->data.objDesc->object;
            const auto entryCount = static_cast<std::int32_t>(item->data.GetCount());
            const bool targetCount = inTarget[object] == entryCount;
            const bool playerCount = inPlayer[object] == entryCount;
            if (targetCount != playerCount) {
                sides[index] = targetCount ? 1 : 2;
                continue;
            }
            const auto vote = flagVotes.find(item->data.GetFilterFlag());
            if (vote != flagVotes.end() && vote->second.first != vote->second.second) {
                sides[index] = vote->second.first > vote->second.second ? 1 : 2;
            }
        }
        if (a_flagsLog) {
            for (const auto& [flag, vote] : flagVotes) {
                *a_flagsLog += std::format("{}{:X}: {} container / {} player", a_flagsLog->empty() ? "" : "; ", flag, vote.first, vote.second);
            }
        }
        return sides;
    }

    void SendContainerResult(bool a_ok, const std::string& a_message)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }
        std::string script = "window.dovahhubContainerResult && window.dovahhubContainerResult({\"ok\":";
        script += a_ok ? "true" : "false";
        script += ",\"message\":" + EscapeJavaScriptString(a_message) + "});";
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
    }

    // UI thread: the menu's list as the page sees it, plus each entry's side. Also hidden, as in
    // the game's menus: non-playable weapons and armour (creature skins, NPC-only gear).
    bool IsNonPlayableItem(RE::TESBoundObject* a_object)
    {
        if (!IsCarriableItemType(a_object)) {
            return true;  // a leveled list not yet rolled, or not an item at all
        }
        if (const auto* weapon = a_object->As<RE::TESObjectWEAP>()) {
            return weapon->weaponData.flags.any(RE::TESObjectWEAP::Data::Flag::kNonPlayable);
        }
        if (const auto* armor = a_object->As<RE::TESObjectARMO>()) {
            return IsBodyArmor(armor);
        }
        return false;
    }

    // The page's list comes from the two inventories, not the menu's ItemList: right after a move
    // the ItemList can still hold a freed entry, and reading it crashed (51806). GetInventory()
    // returns copies owned by the map, always current.
    void SendContainerSnapshot(RE::ContainerMenu* a_menu, const char* a_why)
    {
        if (!a_menu || !g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        const RE::RefHandle targetHandle = RE::ContainerMenu::GetTargetRefHandle();
        RE::TESObjectREFRPtr target;
        RE::LookupReferenceByHandle(targetHandle, target);
        const char* targetName = target ? target->GetDisplayFullName() : nullptr;
        const bool stealing = RE::ContainerMenu::GetContainerMode() == RE::ContainerMenu::ContainerMode::kSteal;
        const auto museum = BuildMuseumStates();
        // The game's sMissingName is what a display name gives when its text can't be worked out
        // (some journals); those rows show the item's own name instead.
        const std::string missingName = GameSettingString("sMissingName", "Missing Name");

        std::string script = "window.dovahhubSetContainer({\"target\":";
        script += EscapeJavaScriptString(targetName && targetName[0] ? targetName : "Container");
        script += ",\"mode\":";
        script += EscapeJavaScriptString(ContainerModeName(RE::ContainerMenu::GetContainerMode()));
        script += ",\"items\":[";
        std::size_t counts[2] = { 0, 0 };
        std::size_t outfitHidden = 0;
        bool firstEntry = true;
        const auto addSide = [&](RE::TESObjectREFR* a_owner, bool a_isPlayer) {
            if (!a_owner) {
                return;
            }
            for (const auto& [object, entry] : a_owner->GetInventory()) {
                if (!object || entry.first <= 0 || !entry.second || IsNonPlayableItem(object)) {
                    continue;
                }
                auto* data = entry.second.get();
                // A person's outfit items (ExtraOutfitItem) aren't in the game's trade list and can't be
                // taken; only the rest of the stack is offered.
                std::int32_t count = entry.first;
                if (!a_isPlayer && a_owner->As<RE::Actor>() && data->extraLists) {
                    for (auto* extra : *data->extraLists) {
                        if (extra && extra->HasType(RE::ExtraDataType::kOutfitItem)) {
                            count -= (std::max)(1, extra->GetCount());
                        }
                    }
                    if (count <= 0) {
                        ++outfitHidden;
                        continue;
                    }
                }
                const char* name = data->GetDisplayName();
                if (name && missingName == name) {
                    const char* baseName = object->GetName();
                    logger::info("DovahHub: container: {:08X} has no display name (\"{}\"), {} extra data; shown as \"{}\"",
                                 object->GetFormID(), name, data->extraLists && !data->extraLists->empty() ? "with" : "no",
                                 baseName ? baseName : "");
                    name = baseName;
                }
                if (!name || name[0] == '\0') {
                    continue;
                }
                counts[a_isPlayer ? 1 : 0]++;
                if (!firstEntry) {
                    script += ',';
                }
                firstEntry = false;
                script += "{\"index\":-1";
                script += ",\"name\":" + EscapeJavaScriptString(name);
                script += ",\"count\":" + std::to_string(count);
                script += std::string(",\"side\":\"") + (a_isPlayer ? "player" : "container") + "\"";
                script += ",\"formId\":" + EscapeJavaScriptString(std::to_string(object->GetFormID()));
                script += ",\"category\":" + EscapeJavaScriptString(InventoryCategoryLabel(InventoryCategoryRank(object)));
                const char* subtype = ItemSubtype(object);
                script += ",\"subtype\":" + (subtype ? EscapeJavaScriptString(subtype) : std::string("null"));
                script += ",\"weight\":" + JsonNumber(data->GetWeight());
                script += ",\"value\":" + std::to_string(data->GetValue());
                script += std::string(",\"enchanted\":") + (data->IsEnchanted() ? "true" : "false");
                script += std::string(",\"worn\":") + (data->IsWorn() ? "true" : "false");
                // Stolen: an item of yours someone else owns; in a container
                // you'd be stealing from, everything in it.
                const bool stolen = a_isPlayer ? !data->IsOwnedBy(player, true) : stealing;
                script += std::string(",\"stolen\":") + (stolen ? "true" : "false");
                if (const auto* book = object->As<RE::TESObjectBOOK>()) {
                    script += std::string(",\"read\":") + (book->IsRead() ? "true" : "false");
                }
                script += ",\"museum\":" + MuseumStateJson(museum, object->GetFormID());
                script += '}';
            }
        };
        addSide(target.get(), false);
        addSide(player, true);
        script += "]});";
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
        logger::info("DovahHub: container: snapshot ({}) from the inventories: {} container, {} player{}",
                     a_why, counts[0], counts[1], outfitHidden ? std::format(" ({} outfit item(s) left out)", outfitHidden) : std::string());
    }

    // Closing us closes the game's container too (its CloseMenu control), as leaving the native
    // screen would.
    void RestoreContainerMenu()
    {
        if (!g_containerHidden.exchange(false)) {
            return;
        }
        DovahHub::GameThread::Defer([]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::ContainerMenu>() : RE::GPtr<RE::ContainerMenu>{};
            if (!menu) {
                return;
            }
            if (menu->fxDelegate && menu->uiMovie) {
                RE::GFxValue args[1];
                args[0].SetNumber(0.0);
                menu->fxDelegate->Callback(menu->uiMovie.get(), "CloseMenu", args, 1);
                logger::info("DovahHub: container: closed the game's container menu");
            } else if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
                queue->AddMessage(RE::ContainerMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
                logger::info("DovahHub: container: asked the container menu to hide");
            }
        });
    }

    void BeginContainerTest()
    {
        if (!g_containerTest.load() || !ModuleOn(Module::Containers) || g_isOpen || g_closePending) {
            return;
        }
        auto* ui = RE::UI::GetSingleton();
        const auto menu = ui ? ui->GetMenu<RE::ContainerMenu>() : RE::GPtr<RE::ContainerMenu>{};
        if (!menu) {
            logger::info("DovahHub: container test: ContainerMenu not found; nothing done");
            return;
        }
        logger::info("DovahHub: container test: ContainerMenu opened (mode {})", ContainerModeName(RE::ContainerMenu::GetContainerMode()));
        if (menu->fxDelegate) {
            std::string names;
            for (const auto& callback : menu->fxDelegate->callbacks) {
                names += names.empty() ? "" : ", ";
                names += callback.first.c_str();
            }
            logger::info("DovahHub: container test: controls: {}", names);
        }
        g_containerHidden = true;
        DovahHub::GameThread::Defer([]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::ContainerMenu>() : RE::GPtr<RE::ContainerMenu>{};
            if (menu && menu->uiMovie) {
                menu->uiMovie->SetVisible(false);
                logger::info("DovahHub: container test: game menu screen hidden");
            }
        });
        OpenView("container", [](Host::View::ViewHandle) {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::ContainerMenu>() : RE::GPtr<RE::ContainerMenu>{};
            SendContainerSnapshot(menu.get(), "opened");
        });
        if (!g_isOpen) {
            logger::warn("DovahHub: container test: DovahHub did not open over the container menu");
            RestoreContainerMenu();
            return;
        }
    }

    std::uint32_t ObjectCountIn(RE::TESObjectREFR* a_ref, RE::TESBoundObject* a_object)
    {
        if (!a_ref || !a_object) {
            return 0;
        }
        const auto inventory = a_ref->GetInventory([a_object](RE::TESBoundObject& a_candidate) { return &a_candidate == a_object; });
        const auto it = inventory.find(a_object);
        return it == inventory.end() ? 0u : static_cast<std::uint32_t>((std::max)(it->second.first, 0));
    }

    // Page: {action: "transfer", index, count} or {action: "takeAll"}. The game rebuilds the
    // menu's ItemList some frames after a move and can hold freed entries until then, so moves
    // wait a little after the last one.
    std::chrono::steady_clock::time_point g_containerSettleAt{};

    void RunWhenContainerSettled(std::function<void()> a_task)
    {
        DovahHub::GameThread::Defer([a_task = std::move(a_task)]() mutable {
            const auto now = std::chrono::steady_clock::now();
            if (now < g_containerSettleAt) {
                // Waits on a timer: queued again straight away, it would run again in the same pass.
                DovahHub::GameThread::After(std::chrono::duration_cast<std::chrono::milliseconds>(g_containerSettleAt - now),
                                            [a_task = std::move(a_task)]() mutable { RunWhenContainerSettled(std::move(a_task)); });
                return;
            }
            a_task();
        });
    }

    void OnWebContainerAction(const char* a_payload)
    {
        const std::string action = ExtractJsonStringField(a_payload, "action");
        const int index = static_cast<int>(ExtractJsonNumberField(a_payload, "index").value_or(-1.0));
        const int count = static_cast<int>(std::clamp(ExtractJsonNumberField(a_payload, "count").value_or(1.0), 1.0, 100000.0));
        const std::string side = ExtractJsonStringField(a_payload, "side");
        const std::string formIdText = ExtractJsonStringField(a_payload, "formId");
        std::uint32_t formId = 0;
        std::from_chars(formIdText.data(), formIdText.data() + formIdText.size(), formId);
        RunWhenContainerSettled([action, index, count, side, formId]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::ContainerMenu>() : RE::GPtr<RE::ContainerMenu>{};
            if (!menu || !menu->fxDelegate || !menu->uiMovie) {
                logger::warn("DovahHub: container test: {} ignored, the container menu is gone", action);
                return;
            }
            // The list is rebuilt a frame after a change, so the page's view
            // is re-sent on the next UI tick, not straight away.
            const auto resendLater = []() {
                DovahHub::GameThread::Defer([]() {
                    auto* ui = RE::UI::GetSingleton();
                    const auto menu = ui ? ui->GetMenu<RE::ContainerMenu>() : RE::GPtr<RE::ContainerMenu>{};
                    SendContainerSnapshot(menu.get(), "after change");
                });
            };
            if (action == "takeAll") {
                RE::GFxValue args[1];
                args[0].SetNumber(0.0);
                menu->fxDelegate->Callback(menu->uiMovie.get(), "TakeAllItems", args, 1);
                g_containerSettleAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(400);
                logger::info("DovahHub: container test: pressed TakeAllItems");
                SendContainerResult(true, "Took everything.");
                resendLater();
                return;
            }
            auto* list = menu->GetRuntimeData().itemList;
            auto* player = RE::PlayerCharacter::GetSingleton();
            RE::TESObjectREFRPtr target;
            RE::LookupReferenceByHandle(RE::ContainerMenu::GetTargetRefHandle(), target);
            if (action != "transfer" || !list) {
                return;
            }
            // Find the entry by item and side: positions shift when the list is rebuilt, so the page's
            // index is only a hint.
            const std::vector<int> sides = ContainerSides(list, target.get(), player, nullptr);
            const int wantSide = side == "container" ? 1 : side == "player" ? 2 : 0;
            const auto matches = [&](int i) {
                if (i < 0 || static_cast<std::size_t>(i) >= list->items.size() || !list->items[i]) return false;
                auto* obj = list->items[i]->data.objDesc ? list->items[i]->data.objDesc->object : nullptr;
                return obj && (formId == 0 || obj->GetFormID() == formId) && (wantSide == 0 || sides[i] == wantSide);
            };
            int found = matches(index) ? index : -1;
            for (int i = 0; found < 0 && i < static_cast<int>(list->items.size()); ++i) {
                if (matches(i)) found = i;
            }
            if (found < 0) {
                bool outfit = false;
                if (auto* actor = target ? target->As<RE::Actor>() : nullptr; actor && formId) {
                    auto* object = RE::TESForm::LookupByID<RE::TESBoundObject>(formId);
                    for (const auto& [carried, held] : actor->GetInventory([object](RE::TESBoundObject& a_object) { return &a_object == object; })) {
                        if (held.second && held.second->extraLists) {
                            for (auto* extra : *held.second->extraLists) {
                                outfit = outfit || (extra && extra->HasType(RE::ExtraDataType::kOutfitItem));
                            }
                        }
                    }
                }
                logger::warn("DovahHub: container test: {:08X} ({}) not found in the list ({} rows; {})", formId, side, list->items.size(),
                             outfit ? "an outfit item" : "not an outfit item");
                SendContainerResult(false, "That item isn't there any more.");
                resendLater();
                return;
            }
            auto* item = list->items[found];
            auto* object = item->data.objDesc ? item->data.objDesc->object : nullptr;
            const auto beforePlayer = ObjectCountIn(player, object);
            const auto beforeTarget = ObjectCountIn(target.get(), object);
            // The page says which list the button was in.
            const bool fromContainer = side == "container" ? true : side == "player" ? false : beforeTarget > 0;

            // Highlight the entry as the list does (selectedIndex) and check the game reads back the same
            // entry before pressing. The list won't highlight an entry filtered out of the side being
            // viewed, so then _selectedIndex is set directly; nothing is pressed unless it's the right entry.
            RE::GFxValue selected;
            selected.SetNumber(static_cast<double>(found));
            list->root.SetMember("selectedIndex", selected);
            const char* how = "highlighted";
            if (list->GetSelectedItem() != item) {
                list->root.SetMember("_selectedIndex", selected);
                how = "set _selectedIndex for";
            }
            auto* readBack = list->GetSelectedItem();
            const bool sameEntry = readBack == item;
            logger::info("DovahHub: container test: {} entry {} ({}); the game reads back {}", how, found, item->data.GetName(),
                         sameEntry ? "the same entry" : readBack ? "A DIFFERENT entry" : "no entry");
            if (!sameEntry) {
                SendContainerResult(false, Ui("Couldn't select {0} in the game's menu.", item->data.GetName()));
                return;
            }
            // The entry may be freed by the move, so nothing reads it after.
            const char* rawName = item->data.GetName();
            const std::string name = rawName && rawName[0] ? rawName : "the item";
            item = nullptr;
            RE::GFxValue args[3];
            args[0].SetNumber(0.0);
            args[1].SetNumber(static_cast<double>(count));
            args[2].SetBoolean(fromContainer);
            menu->fxDelegate->Callback(menu->uiMovie.get(), "ItemTransfer", args, 3);
            g_containerSettleAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(400);
            const auto afterPlayer = ObjectCountIn(player, object);
            const auto afterTarget = ObjectCountIn(target.get(), object);
            logger::info("DovahHub: container test: ItemTransfer {} x{} ({}): player {} -> {}, container {} -> {}",
                         name, count, fromContainer ? "take" : "store", beforePlayer, afterPlayer, beforeTarget, afterTarget);
            const bool moved = fromContainer ? afterPlayer > beforePlayer : afterTarget > beforeTarget;
            const auto movedCount = fromContainer ? afterPlayer - beforePlayer : afterTarget - beforeTarget;
            SendContainerResult(moved, moved
                ? std::format("{} {} {}", fromContainer ? "Took" : "Gave", movedCount, name)
                : Ui("The game didn't move {0}.", name));
            resendLater();
        });
    }

    void OnWebSetContainerTest(const char* a_payload)
    {
        const bool on = ExtractJsonBoolField(a_payload, "on", false);
        DovahHub::GameThread::Defer([on]() {
            const bool before = g_settings.containerTest;
            g_settings.containerTest = on;
            g_containerTest.store(on);
            const bool saved = SaveSettings();
            logger::info("{}", DovahHub::SettingsLog::Line("Container test", before, on, saved));
            RefreshSettings(g_view, saved ? "containerTestSaved" : "saveFailed");
        });
    }

