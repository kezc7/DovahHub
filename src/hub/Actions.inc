    // --- One inventory action, on the game thread. Everything from the page is re-checked: the
    // item is looked up again in the current inventory, its kind decides what's allowed, quest
    // items and worn instances are never dropped. The calls are the ones the vanilla Inventory
    // menu makes, applied immediately (queueEquip false, applyNow true) so the result shows while
    // paused. ---
    struct InventoryActionOutcome
    {
        bool ok = false;
        std::string message;
        bool readBook = false; // close DovahHub, then let the game open the book
        std::string followUp;  // a second action to run on the next task (hand moves)
    };

    InventoryActionOutcome PerformInventoryAction(RE::FormID formId, const std::string& action, std::int32_t requested)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* equipManager = RE::ActorEquipManager::GetSingleton();
        if (!player || !equipManager) {
            return { false, "The game isn't ready for that right now." };
        }

        // Freeze guard: these actions write the player's inventory, which write-locks the extra-data
        // lock. If a reader is stuck holding it, writing would hang the game, so refuse instead.
        if (const auto lock = ReadPlayerExtraLock(); lock && (lock->readers != 0 || lock->writeLocked)) {
            LogPlayerExtraLock("inventory action refused");
            return { false, "The game is busy — try again in a moment." };
        }

        auto* object = RE::TESForm::LookupByID<RE::TESBoundObject>(formId);
        if (!object) {
            return { false, "That item no longer exists." };
        }
        auto inventory = player->GetInventory();
        const auto it = inventory.find(object);
        if (it == inventory.end() || it->second.first <= 0 || !it->second.second) {
            return { false, "That item is no longer in your inventory." };
        }
        auto& entry = *it->second.second;
        const char* rawName = entry.GetDisplayName();
        const std::string name = rawName && rawName[0] != '\0' ? rawName : "item";
        const auto kind = ClassifyItem(object);
        const auto inst = InspectInstances(entry, it->second.first);
        const std::int32_t unwornCount = inst.total - inst.wornCount;

        // The instance to act on: plain (no extra data) first, else the
        // first unworn stack -- enchanted or tempered copies carry extra data.
        const auto unwornInstance = [&]() -> std::optional<RE::ExtraDataList*> {
            if (inst.plainCount > 0) {
                return static_cast<RE::ExtraDataList*>(nullptr);
            }
            if (!inst.unworn.empty()) {
                return inst.unworn.front().first;
            }
            return std::nullopt;
        };

        if (action == "equip" || action == "equipLeft") {
            const bool left = action == "equipLeft";
            if (!IsEquippable(kind) || (left && (kind != ItemKind::OneHandedWeapon || !g_leftHandSlot))) {
                return { false, Ui("{0} can't be equipped that way.", name) };
            }
            const auto instance = unwornInstance();
            if (!instance || unwornCount <= 0) {
                return { false, Ui("{0} is already equipped.", name) };
            }
            const std::uint32_t count = kind == ItemKind::Ammo ? static_cast<std::uint32_t>(unwornCount) : 1u;
            equipManager->EquipObject(player, object, *instance, count, left ? g_leftHandSlot : nullptr, false, false, true, true);
            return { true, left ? Ui("Equipped {0} in your left hand.", name) : Ui("Equipped {0}.", name) };
        }

        if (action == "unequip") {
            if (inst.wornCount <= 0) {
                return { false, Ui("{0} isn't equipped.", name) };
            }
            auto* worn = inst.wornRight ? inst.wornRight : inst.wornLeft;
            const RE::BGSEquipSlot* slot = worn == inst.wornLeft && !inst.wornRight ? g_leftHandSlot : nullptr;
            const std::uint32_t count = kind == ItemKind::Ammo ? static_cast<std::uint32_t>(inst.wornCount) : 1u;
            equipManager->UnequipObject(player, object, worn, count, slot, false, false, true, true);
            return { true, Ui("Unequipped {0}.", name) };
        }

        if (action == "moveLeft" || action == "moveRight") {
            const bool toLeft = action == "moveLeft";
            auto* from = toLeft ? inst.wornRight : inst.wornLeft;
            auto* other = toLeft ? inst.wornLeft : inst.wornRight;
            if (kind != ItemKind::OneHandedWeapon || !g_leftHandSlot || !from || other || unwornCount != 0) {
                return { false, Ui("{0} can't be moved that way.", name) };
            }
            // Only the unequip happens here. The equip runs on the next task against a fresh inventory
            // read, so no ExtraDataList pointer is held across the change.
            equipManager->UnequipObject(player, object, from, 1, toLeft ? nullptr : g_leftHandSlot, false, false, true, true);
            InventoryActionOutcome outcome{ true, Ui("Unequipped {0}.", name) };
            outcome.followUp = toLeft ? "equipLeft" : "equip";
            return outcome;
        }

        if (action == "unequipLeft") {
            if (!inst.wornLeft || kind != ItemKind::OneHandedWeapon || !g_leftHandSlot) {
                return { false, Ui("{0} isn't in your left hand.", name) };
            }
            equipManager->UnequipObject(player, object, inst.wornLeft, 1, g_leftHandSlot, false, false, true, true);
            return { true, Ui("Unequipped {0} from your left hand.", name) };
        }

        if (action == "use") {
            if (kind != ItemKind::Consumable) {
                return { false, Ui("{0} can't be used from here.", name) };
            }
            const auto instance = unwornInstance();
            if (!instance) {
                return { false, Ui("{0} can't be used right now.", name) };
            }
            equipManager->EquipObject(player, object, *instance, 1, nullptr, false, false, true, true);
            return { true, Ui("Used {0}.", name) };
        }

        if (action == "read") {
            auto* book = object->As<RE::TESObjectBOOK>();
            if (kind != ItemKind::Book || !book) {
                return { false, Ui("{0} isn't something you can read.", name) };
            }
            // TESObjectBOOK::Read is the game's reading step: marks it read, gives a skill book's increase
            // once, teaches a tome's spell. Tomes have no book screen, so they're learned in place; other
            // books then open the game's BookMenu (see OnWebInventoryAction).
            if (book->TeachesSpell()) {
                auto* spell = book->GetSpell();
                const char* rawSpellName = spell ? spell->GetName() : nullptr;
                const std::string spellName = rawSpellName && rawSpellName[0] != '\0' ? rawSpellName : "that spell";
                if (spell && player->HasSpell(spell)) {
                    return { false, Ui("You already know {0}.", spellName) };
                }
                const auto beforeCount = player->GetItemCount(book);
                book->Read(player);
                if (spell && player->HasSpell(spell)) {
                    if (player->GetItemCount(book) >= beforeCount) {
                        player->RemoveItem(book, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
                    }
                    return { true, Ui("Learned {0}.", spellName) };
                }
                return { true, "Read " + name + "." };
            }
            book->Read(player);
            return { true, "", true };
        }

        if (action == "drop") {
            if (entry.IsQuestObject()) {
                return { false, "Quest items can't be dropped." };
            }
            if (unwornCount <= 0) {
                return { false, Ui("Unequip {0} before dropping it.", name) };
            }
            const std::int32_t count = std::clamp<std::int32_t>(requested, 1, unwornCount);
            std::int32_t remaining = count;
            if (inst.plainCount > 0) {
                const auto take = (std::min)(remaining, inst.plainCount);
                player->DropObject(object, nullptr, take);
                remaining -= take;
            }
            // Re-query inventory between extra-data DropObject calls so no sibling ExtraDataList* goes stale.
            while (remaining > 0) {
                auto freshInv = player->GetInventory([object](RE::TESBoundObject& o) { return &o == object; });
                const auto freshIt = freshInv.find(object);
                if (freshIt == freshInv.end() || !freshIt->second.second) {
                    break;
                }
                const auto freshInst = InspectInstances(*freshIt->second.second, freshIt->second.first);
                if (freshInst.plainCount > 0) {
                    const auto take = (std::min)(remaining, freshInst.plainCount);
                    player->DropObject(object, nullptr, take);
                    remaining -= take;
                } else if (!freshInst.unworn.empty()) {
                    const auto& [xList, stackCount] = freshInst.unworn.front();
                    const auto take = (std::min)(remaining, stackCount);
                    player->DropObject(object, xList, take);
                    remaining -= take;
                } else {
                    break;
                }
            }
            const auto dropped = count - remaining;
            return { true, dropped == 1 ? Ui("Dropped {0}.", name) : Ui("Dropped {0} × {1}.", dropped, name) };
        }

        if (action == "favorite" || action == "unfavorite") {
            auto* changes = player->GetInventoryChanges();
            auto* realEntry = FindRealInventoryEntry(player, object);
            if (!changes || !realEntry) {
                return { false, Ui("{0} can't be favourited from here.", name) };
            }
            if (action == "favorite") {
                RE::ExtraDataList* xList = realEntry->extraLists && !realEntry->extraLists->empty() ? realEntry->extraLists->front() : nullptr;
                changes->SetFavorite(realEntry, xList);
                return { true, Ui("Added {0} to favourites.", name) };
            }
            RE::ExtraDataList* favoriteList = nullptr;
            if (realEntry->extraLists) {
                for (auto* xList : *realEntry->extraLists) {
                    if (xList && xList->HasType<RE::ExtraHotkey>()) {
                        favoriteList = xList;
                        break;
                    }
                }
            }
            if (!favoriteList) {
                return { false, Ui("{0} isn't a favourite.", name) };
            }
            changes->RemoveFavorite(realEntry, favoriteList);
            return { true, Ui("Removed {0} from favourites.", name) };
        }

        return { false, "Unknown action." };
    }

    void SendInventoryActionResult(bool ok, const std::string& message)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }
        std::string script = "window.dovahhubInventoryActionResult({\"ok\":";
        script += ok ? "true" : "false";
        script += ",\"message\":";
        script += EscapeJavaScriptString(message);
        script += "});";
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
    }

    // Page-side diagnostics: decisions the page makes before anything reaches native (e.g. an
    // action it chose not to send), so they appear in DovahHub.log. Plain text, capped, control
    // characters replaced; nothing is acted on.
    void OnWebLog(const char* a_payload)
    {
        std::string text = a_payload ? a_payload : "";
        if (text.size() > 300) {
            text.resize(300);
        }
        for (auto& c : text) {
            if (static_cast<unsigned char>(c) < 0x20) {
                c = ' ';
            }
        }
        logger::info("DovahHub: page: {}", text);
    }

    // --- Charge an enchanted weapon with a soul gem through the game's own inventory menu. In the
    // inventory SWF, AttemptChargeItem calls GameDelegate "ShowSoulGemList"; the game fills the
    // item card's list (ItemCard.ItemList = CardList_mc.List_mc) with gems, and picking one calls
    // "ItemCardListCallback" with its index. The game does the charging (perks, Azura's Star, using
    // up the gem). We open InventoryMenu hidden, select the item as the list would (and check the
    // game reads the same entry back), and close it as soon as we're done so it never takes the
    // player's buttons: once to read the gem list, once to charge with the chosen gem (found again
    // by name). Our item 3D is paused while the game's menu has the renderer. ---
    struct ChargeRequest
    {
        RE::FormID formId = 0;
        int gemIndex = -1;        // -1: just list the gems
        std::string gemText;      // the gem picked, to find it again
    };
    std::atomic<bool> g_chargeBusy{ false };

    void SendChargeResult(const nlohmann::json& a_result)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }
        const std::string script = "window.dovahhubChargeResult && window.dovahhubChargeResult(" +
                                   a_result.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + ");";
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
    }

    // The menu's row for this item that is most in need of charge.
    int FindChargeRow(RE::ItemList* a_list, RE::FormID a_formId, double* a_charge)
    {
        int best = -1;
        double bestCharge = 101.0;
        for (int i = 0; i < static_cast<int>(a_list->items.size()); ++i) {
            auto* item = a_list->items[i];
            auto* data = item ? item->data.objDesc : nullptr;
            if (!data || !data->object || data->object->GetFormID() != a_formId) {
                continue;
            }
            const auto charge = data->GetEnchantmentCharge();
            if (charge && *charge < bestCharge) {
                best = i;
                bestCharge = *charge;
            }
        }
        if (a_charge) {
            *a_charge = bestCharge;
        }
        return best;
    }

    // The item card's list entries, as the game filled them.
    std::vector<std::string> ReadCardList(RE::InventoryMenu* a_menu)
    {
        std::vector<std::string> texts;
        RE::GFxValue card, list, entries;
        auto& root = a_menu->GetRuntimeData().root;
        if (!root.GetMember("itemCard", &card) || !card.IsObject()) {
            logger::warn("DovahHub: charge: the menu has no itemCard");
            return texts;
        }
        if (!card.GetMember("ItemList", &list) || !list.IsObject()) {
            RE::GFxValue holder;
            if (!card.GetMember("CardList_mc", &holder) || !holder.GetMember("List_mc", &list) || !list.IsObject()) {
                logger::warn("DovahHub: charge: the item card has no list");
                return texts;
            }
        }
        if (!list.GetMember("entryList", &entries) || !entries.IsArray()) {
            logger::warn("DovahHub: charge: the item card list has no entries array");
            return texts;
        }
        const auto size = entries.GetArraySize();
        for (std::uint32_t i = 0; i < size && i < 64; ++i) {
            RE::GFxValue entry, text;
            entries.GetElement(i, &entry);
            if (i == 0) {
                std::string members;
                entry.VisitMembers([&members](const char* a_name, const RE::GFxValue& a_value) {
                    members += std::format("{}{}={}", members.empty() ? "" : ", ", a_name ? a_name : "?",
                                           a_value.IsNumber() ? std::format("{}", a_value.GetNumber()) :
                                           a_value.IsString() ? std::string(a_value.GetString()) : "(other)");
                });
                logger::info("DovahHub: charge: first soul gem entry: {}", members);
            }
            texts.emplace_back(entry.GetMember("text", &text) && text.IsString() ? text.GetString() : "");
        }
        return texts;
    }

    void PollFinishChargeMenu(int a_tries)
    {
        auto* ui = RE::UI::GetSingleton();
        if (!ui || !ui->IsMenuOpen(RE::InventoryMenu::MENU_NAME) || a_tries <= 0) {
            if (g_isOpen.load()) {
                StartNativeItem3D();
            }
            g_chargeBusy = false;
            if (g_viewApi && g_viewApi->IsValid(g_view)) {
                RefreshInventory(g_view);  // the charge and the soul gems used
                g_viewApi->ExecuteJavaScript(g_view, "window.dovahhubChargeMenuClosed && window.dovahhubChargeMenuClosed();");
            }
            return;
        }
        DovahHub::GameThread::After(std::chrono::milliseconds(50), [a_tries]() {
            PollFinishChargeMenu(a_tries - 1);
        });
    }

    void FinishChargeMenu()
    {
        if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
            queue->AddMessage(RE::InventoryMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
        }
        // DovahHub's item 3D back once the game's menu has gone.
        DovahHub::GameThread::After(std::chrono::milliseconds(50), []() {
            PollFinishChargeMenu(60);
        });
    }

    // With the menu open: select the item, open the gem list, and either
    // report it or charge with the gem asked for.
    void ChargeWithMenu(RE::InventoryMenu* a_menu, const ChargeRequest& a_request)
    {
        auto* list = a_menu->GetRuntimeData().itemList;
        nlohmann::json result{ { "formId", std::to_string(a_request.formId) } };
        double before = 101.0;
        const int row = list ? FindChargeRow(list, a_request.formId, &before) : -1;
        if (row < 0 || before >= 100.0) {
            result["ok"] = false;
            result["message"] = row < 0 ? "The game's menu doesn't list it." : "It's fully charged.";
            SendChargeResult(result);
            return;
        }
        auto* item = list->items[row];
        RE::GFxValue selected;
        selected.SetNumber(static_cast<double>(row));
        list->root.SetMember("selectedIndex", selected);
        if (list->GetSelectedItem() != item) {
            list->root.SetMember("_selectedIndex", selected);
        }
        if (list->GetSelectedItem() != item) {
            logger::warn("DovahHub: charge: couldn't select row {} in the game's menu", row);
            result["ok"] = false;
            result["message"] = "Couldn't select it in the game's menu.";
            SendChargeResult(result);
            return;
        }
        RE::GFxValue none;
        a_menu->fxDelegate->Callback(a_menu->uiMovie.get(), "ShowSoulGemList", &none, 0);
        const auto gems = ReadCardList(a_menu);
        logger::info("DovahHub: charge: {:08X} row {} at {:.1f}%: {} soul gem entr(ies)", a_request.formId, row, before, gems.size());
        if (a_request.gemIndex < 0) {
            result["ok"] = !gems.empty();
            result["gems"] = gems;
            result["charge"] = before;
            if (gems.empty()) {
                result["message"] = "You have no soul gems with a soul in them.";
            }
            SendChargeResult(result);
            return;
        }
        int index = a_request.gemIndex;
        if (index >= static_cast<int>(gems.size()) || gems[index] != a_request.gemText) {
            index = -1;
            for (int i = 0; i < static_cast<int>(gems.size()); ++i) {
                if (gems[i] == a_request.gemText) {
                    index = i;
                    break;
                }
            }
        }
        if (index < 0) {
            result["ok"] = false;
            result["message"] = "That soul gem isn't there any more.";
            SendChargeResult(result);
            return;
        }
        RE::GFxValue args[1];
        args[0].SetNumber(static_cast<double>(index));
        a_menu->fxDelegate->Callback(a_menu->uiMovie.get(), "ItemCardListCallback", args, 1);
        double after = 101.0;
        FindChargeRow(list, a_request.formId, &after);
        // The charged row may now be full (and so not "in need"): read the
        // item's charge from the player's inventory to be sure.
        if (after >= 100.0 || after <= before) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* object = RE::TESForm::LookupByID<RE::TESBoundObject>(a_request.formId);
            if (player && object) {
                for (const auto& [carried, held] : player->GetInventory([object](RE::TESBoundObject& a_object) { return &a_object == object; })) {
                    if (held.second) {
                        if (const auto charge = held.second->GetEnchantmentCharge()) {
                            after = *charge;
                        }
                    }
                }
            }
        }
        logger::info("DovahHub: charge: ItemCardListCallback {} ('{}'): {:.1f}% -> {:.1f}%", index, a_request.gemText, before, after);
        const bool charged = after > before + 0.01;
        result["ok"] = charged;
        result["charged"] = true;
        result["charge"] = after;
        result["message"] = charged ? Ui("Charged to {0}%.", std::format("{:.0f}", (std::min)(after, 100.0))) : "The game didn't charge it.";
        SendChargeResult(result);
    }

    void RunChargeRequest(ChargeRequest a_request, int a_tries)
    {
        DovahHub::GameThread::After(std::chrono::milliseconds(50), [a_request, a_tries]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::InventoryMenu>() : RE::GPtr<RE::InventoryMenu>{};
            const bool ready = menu && menu->uiMovie && menu->fxDelegate && menu->GetRuntimeData().itemList &&
                               !menu->GetRuntimeData().itemList->items.empty();
            if (menu && menu->uiMovie) {
                menu->uiMovie->SetVisible(false);  // never shown over DovahHub
            }
            if (!ready) {
                if (a_tries > 0) {
                    RunChargeRequest(a_request, a_tries - 1);
                    return;
                }
                logger::warn("DovahHub: charge: the game's inventory menu didn't open");
                SendChargeResult({ { "formId", std::to_string(a_request.formId) }, { "ok", false }, { "message", "The game's inventory didn't open." } });
                FinishChargeMenu();
                return;
            }
            ChargeWithMenu(menu.get(), a_request);
            FinishChargeMenu();
        });
    }

    // Page: {formId, gem (index, -1 = list the gems), gemText}.
    void OnWebCharge(const char* a_payload)
    {
        const auto request = nlohmann::json::parse(a_payload ? a_payload : "", nullptr, false);
        if (!request.is_object()) {
            return;
        }
        ChargeRequest charge;
        const std::string text = request.value("formId", std::string());
        std::from_chars(text.data(), text.data() + text.size(), charge.formId);
        charge.gemIndex = request.value("gem", -1);
        charge.gemText = request.value("gemText", std::string());
        if (!charge.formId) {
            return;
        }
        if (g_chargeBusy.exchange(true)) {
            DovahHub::GameThread::Defer([text]() {
                SendChargeResult({ { "formId", text }, { "ok", false }, { "message", "Still busy with the last one." } });
            });
            return;
        }
        DovahHub::GameThread::Defer([charge]() {
            auto* ui = RE::UI::GetSingleton();
            auto* queue = RE::UIMessageQueue::GetSingleton();
            if (!ui || !queue || ui->IsMenuOpen(RE::InventoryMenu::MENU_NAME)) {
                g_chargeBusy = false;
                SendChargeResult({ { "formId", std::to_string(charge.formId) }, { "ok", false }, { "message", "The game's inventory is busy." } });
                return;
            }
            StopNativeItem3D();
            queue->AddMessage(RE::InventoryMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kShow, nullptr);
            logger::info("DovahHub: charge: opening the game's inventory hidden for {:08X} ({})", charge.formId,
                         charge.gemIndex < 0 ? std::string("list gems") : "gem " + charge.gemText);
            RunChargeRequest(charge, 60);
        });
    }

    // The item card. When an item is selected ({formId}) the reply carries what the game's card
    // shows: damage or armour (GetDamage / GetArmorValue, perks included), a weapon's stagger,
    // speed and reach, the enchantment's or potion's text from the game's description builder
    // (MagicSystem 11299/11427), charge left, and a soul gem's soul. Ingredients list only
    // discovered effects.
    void OnWebItemDetail(const char* a_payload)
    {
        const std::string formIdText = ExtractJsonStringField(a_payload, "formId");
        // Whose copy: "player" (default), "container" (the open container or person) or "vendor".
        const std::string owner = ExtractJsonStringField(a_payload, "owner");
        RE::FormID formId = 0;
        const auto [end, error] = std::from_chars(formIdText.data(), formIdText.data() + formIdText.size(), formId);
        if (error != std::errc{} || formId == 0) {
            return;
        }
        // UI task: the game's item card is built on the HUD movie.
        DovahHub::GameThread::Defer([formId, formIdText, owner]() {
            if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
                return;
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* object = RE::TESForm::LookupByID<RE::TESBoundObject>(formId);
            if (!player || !object) {
                return;
            }
            std::optional<InventoryMap> own;
            const auto& inventory = InventoryOf(player, nullptr, own);
            RE::InventoryEntryData* entry = nullptr;
            InventoryMap ownerInventory;
            std::unique_ptr<RE::InventoryEntryData> baseEntry;
            if (owner.empty() || owner == "player") {
                if (const auto it = inventory.find(object); it != inventory.end() && it->second.second) {
                    entry = it->second.second.get();
                }
            } else if (owner != "record") {  // "record": the item as its record makes it (a forge recipe's result)
                RE::TESObjectREFRPtr target;
                RE::LookupReferenceByHandle(owner == "vendor" ? RE::BarterMenu::GetTargetRefHandle() : RE::ContainerMenu::GetTargetRefHandle(), target);
                if (target) {
                    ownerInventory = target->GetInventory([object](RE::TESBoundObject& a_object) { return &a_object == object; });
                    if (const auto it = ownerInventory.find(object); it != ownerInventory.end() && it->second.second) {
                        entry = it->second.second.get();
                    }
                }
            }
            // Not in that inventory (a merchant's chest stock, say): the
            // item as its record makes it, through a fresh entry.
            if (!entry) {
                if (owner.empty() || owner == "player") {
                    return;
                }
                baseEntry = std::make_unique<RE::InventoryEntryData>(object, 1);
                entry = baseEntry.get();
            }
            nlohmann::json detail{ { "formId", formIdText }, { "owner", owner.empty() ? std::string("player") : owner } };
            const auto round1 = [](float a_value) { return std::round(a_value * 10.0f) / 10.0f; };
            if (auto* weapon = object->As<RE::TESObjectWEAP>()) {
                const float damage = player->GetDamage(entry);
                if (std::isfinite(damage)) {
                    detail["damage"] = round1(damage);
                }
                const auto& data = weapon->weaponData;
                if (!weapon->IsStaff() && !weapon->IsBow() && !weapon->IsCrossbow()) {
                    detail["reach"] = round1(data.reach);
                }
                detail["speed"] = round1(data.speed);
                detail["stagger"] = round1(data.staggerValue);
            } else if (object->IsArmor()) {
                const float armor = player->GetArmorValue(entry);
                if (std::isfinite(armor) && armor > 0.0f) {
                    detail["armor"] = round1(armor);
                }
            } else if (auto* ammo = object->As<RE::TESAmmo>()) {
                const float damage = player->GetDamage(entry);
                detail["damage"] = round1(std::isfinite(damage) && damage > 0.0f ? damage : ammo->GetRuntimeData().data.damage);
            }

            std::string description;
            if (auto* enchantment = entry->GetEnchantment()) {
                RE::BSString built;
                RE::MagicSystem::GetMagicItemDescription(built, enchantment, "", "");
                description = built.data() ? built.data() : "";
                if (const auto charge = entry->GetEnchantmentCharge()) {
                    detail["charge"] = std::clamp(*charge, 0.0, 100.0);
                }
            } else if (auto* ingredient = object->As<RE::IngredientItem>()) {
                std::vector<std::string> known;
                for (std::uint32_t i = 0; i < ingredient->effects.size() && i < 16; ++i) {
                    auto* effect = ingredient->effects[i];
                    const char* name = effect && effect->baseEffect ? effect->baseEffect->GetFullName() : nullptr;
                    if ((ingredient->gamedata.knownEffectFlags & (1u << i)) != 0 && name && *name) {
                        known.emplace_back(name);
                    }
                }
                detail["knownEffects"] = known;
                detail["effectCount"] = ingredient->effects.size();
            } else if (auto* magic = object->As<RE::MagicItem>()) {
                // Potions, poisons, food and scrolls: the game's own text.
                RE::BSString built;
                RE::MagicSystem::GetMagicItemDescription(built, magic, "", "");
                description = built.data() ? built.data() : "";
            } else if (auto* gem = object->As<RE::TESSoulGem>()) {
                static constexpr const char* kSouls[] = { "Empty", "Petty", "Lesser", "Common", "Greater", "Grand" };
                const auto soul = static_cast<int>(entry->GetSoulLevel());
                const auto size = static_cast<int>(gem->GetMaximumCapacity());
                detail["soul"] = soul >= 0 && soul <= 5 ? kSouls[soul] : "Empty";
                detail["gemSize"] = size >= 0 && size <= 5 ? kSouls[size] : "";
            }
            if (description.empty()) {
                if (auto* described = object->As<RE::TESDescription>(); described && !object->As<RE::TESObjectBOOK>()) {
                    description = DescriptionOf(described, object);
                }
            }
            detail["description"] = StripNumberTags(description);

            // The vanilla bottom bar: armour rating or weapon damage, and how the selected item would
            // change it. ItemCard::SetItem (51019/51897) builds the same card object the inventory menu
            // shows, armorChange / damageChange included (set bonuses count), here on the always-loaded HUD
            // movie. The armour rating is the DamageResist actor value.
            detail["armorTotal"] = player->GetActorValue(RE::ActorValue::kDamageResist);
            {
                float damage = -1.0f;
                for (const auto& [carried, held] : inventory) {
                    if (carried && carried->IsWeapon() && held.second && held.second->IsWorn(false)) {
                        damage = player->GetDamage(held.second.get());
                        break;
                    }
                }
                if (damage < 0.0f) {
                    damage = player->GetActorValue(RE::ActorValue::kUnarmedDamage);
                }
                detail["damageTotal"] = round1(damage);
            }
            auto* ui = RE::UI::GetSingleton();
            const auto hud = ui ? ui->GetMenu(RE::HUDMenu::MENU_NAME) : RE::GPtr<RE::IMenu>{};
            if (hud && hud->uiMovie) {
                RE::ItemCard card(hud->uiMovie.get());
                card.SetItem(entry, false);
                static bool logged = false;
                if (!logged) {
                    logged = true;
                    std::string members;
                    card.obj.VisitMembers([&members](const char* a_name, const RE::GFxValue& a_value) {
                        members += std::format("{}{}={}", members.empty() ? "" : ", ", a_name ? a_name : "?",
                                               a_value.IsNumber() ? std::format("{}", a_value.GetNumber()) :
                                               a_value.IsString() ? std::string(a_value.GetString()) :
                                               a_value.IsBool() ? (a_value.GetBool() ? "true" : "false") : "(object)");
                    });
                    float pieces = 0.0f;
                    for (const auto& [carried, held] : inventory) {
                        if (carried && carried->IsArmor() && held.second && (held.second->IsWorn(false) || held.second->IsWorn(true))) {
                            pieces += player->GetArmorValue(held.second.get());
                        }
                    }
                    logger::info("DovahHub: item card for {:08X}: {}", formId, members);
                    logger::info("DovahHub: armour rating: DamageResist {}, CalcArmorRating {}, worn pieces {}",
                                 player->GetActorValue(RE::ActorValue::kDamageResist), player->CalcArmorRating(), pieces);
                }
                for (const char* key : { "armorChange", "damageChange" }) {
                    RE::GFxValue value;
                    if (card.obj.GetMember(key, &value) && value.IsNumber() && std::isfinite(value.GetNumber())) {
                        detail[key] = value.GetNumber();
                    }
                }
            }
            const std::string script = "window.dovahhubSetItemDetail && window.dovahhubSetItemDetail(" +
                                       detail.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + ");";
            g_viewApi->ExecuteJavaScript(g_view, script.c_str());
        });
    }

    void OnWebInventoryAction(const char* a_payload)
    {
        // Logged on arrival, before any parsing, so a request that never
        // gets as far as the action log below is still visible.
        logger::info("DovahHub: inventory action request received ({})", a_payload ? a_payload : "<null>");
        // CEF callback thread: copy what we need, act on the game thread.
        const std::string formIdText = ExtractJsonStringField(a_payload, "formId");
        const std::string action = ExtractJsonStringField(a_payload, "action");
        const auto requested = ExtractJsonNumberField(a_payload, "count");
        RE::FormID formId = 0;
        const auto [end, error] = std::from_chars(formIdText.data(), formIdText.data() + formIdText.size(), formId);
        if (error != std::errc{} || end != formIdText.data() + formIdText.size() || formId == 0 || action.empty()) {
            logger::warn("DovahHub: inventory action rejected because the payload was malformed");
            return;
        }
        const std::int32_t count = requested && std::isfinite(*requested) && *requested >= 1.0 && *requested <= 1'000'000.0
                                       ? static_cast<std::int32_t>(*requested)
                                       : 1;

        DovahHub::GameThread::Defer([formId, action, count]() {
            const auto outcome = PerformInventoryAction(formId, action, count);
            logger::info("DovahHub: inventory action {} on {:08X} -> {} ({})", action, formId, outcome.ok ? "ok" : "refused", outcome.message);

            if (outcome.readBook) {
                // Equipping a book only applies its effects and never opens a book screen. Open the game's
                // BookMenu for the carried book instead (no "Take" button), from a UI task queued after
                // CloseView so we're gone first.
                CloseView();
                DovahHub::GameThread::Defer([formId]() {
                    auto* book = RE::TESForm::LookupByID<RE::TESObjectBOOK>(formId);
                    if (!book) {
                        logger::warn("DovahHub: read book {:08X} skipped because the book was not found", formId);
                        return;
                    }
                    RE::BookMenu::OpenMenuFromBaseForm(book);
                    logger::info("DovahHub: book menu opened for {:08X}", formId);
                });
                return;
            }

            // Refresh on the next task so the change has applied, then say
            // how it went (the refreshed inventory arrives first).
            const auto finish = [](bool ok, std::string message) {
                DovahHub::GameThread::Defer([ok, message = std::move(message)]() {
                    LogPlayerExtraLock("inventory action");
                    std::optional<InventoryMap> inventory;
                    if (auto* player = RE::PlayerCharacter::GetSingleton()) {
                        inventory.emplace(player->GetInventory());
                    }
                    const InventoryMap* shared = inventory ? &*inventory : nullptr;
                    RefreshInventory(g_view, shared);
                    RefreshPlayerName(g_view, shared);
                    RefreshLoot(g_view, shared);
                    RefreshSpells(g_view);
                    RefreshCharacter(g_view, shared);
                    RefreshAlchemy(g_view, shared);
                    SendInventoryActionResult(ok, message);
                });
            };

            if (outcome.ok && !outcome.followUp.empty()) {
                // Hand move: the unequip is done; equip into the other hand
                // on the next task, re-validated from scratch.
                DovahHub::GameThread::Defer([formId, followUp = outcome.followUp, finish]() {
                    const auto second = PerformInventoryAction(formId, followUp, 1);
                    logger::info("DovahHub: inventory action {} on {:08X} -> {} ({})", followUp, formId, second.ok ? "ok" : "refused", second.message);
                    finish(second.ok, second.message);
                });
                return;
            }
            finish(outcome.ok, outcome.message);
        });
    }

    // --- One magic action, on the game thread. The form is looked up again and must be something
    // the player knows: a spell from the same VisitSpells walk the Magic tab uses (covers racial
    // powers, which Actor::HasSpell may miss), or a known shout. No unequip: there's no safe call
    // for it, so equipping another spell replaces one. ---
    class SpellMembershipVisitor final : public RE::Actor::ForEachSpellVisitor
    {
    public:
        explicit SpellMembershipVisitor(const RE::SpellItem* target) :
            target_(target)
        {}

        RE::BSContainer::ForEachResult Visit(RE::SpellItem* spell) override
        {
            if (spell == target_) {
                found = true;
                return RE::BSContainer::ForEachResult::kStop;
            }
            return RE::BSContainer::ForEachResult::kContinue;
        }

        bool found = false;

    private:
        const RE::SpellItem* target_;
    };

    struct MagicActionOutcome
    {
        bool ok = false;
        std::string message;
    };

    MagicActionOutcome ToggleMagicFavorite(RE::TESForm* form, const std::string& name, bool add)
    {
        auto* favorites = RE::MagicFavorites::GetSingleton();
        if (!favorites) {
            return { false, "Favourites aren't available right now." };
        }
        if (add) {
            favorites->SetFavorite(form);
            return { true, Ui("Added {0} to favourites.", name) };
        }
        favorites->RemoveFavorite(form);
        return { true, Ui("Removed {0} from favourites.", name) };
    }

    MagicActionOutcome PerformMagicAction(RE::FormID formId, const std::string& action)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* equipManager = RE::ActorEquipManager::GetSingleton();
        if (!player || !equipManager) {
            return { false, "The game isn't ready for that right now." };
        }
        // Same freeze guard as inventory actions.
        if (const auto lock = ReadPlayerExtraLock(); lock && (lock->readers != 0 || lock->writeLocked)) {
            LogPlayerExtraLock("magic action refused");
            return { false, "The game is busy — try again in a moment." };
        }

        auto* form = RE::TESForm::LookupByID(formId);
        if (!form) {
            return { false, "That spell no longer exists." };
        }
        const char* rawName = form->GetName();
        const std::string name = rawName && rawName[0] != '\0' ? rawName : "that";

        if (auto* shout = form->As<RE::TESShout>()) {
            if (!shout->GetKnown()) {
                return { false, Ui("You don't know {0}.", name) };
            }
            if (action == "equipShout") {
                equipManager->EquipShout(player, shout);
                return { true, "Equipped " + name + "." };
            }
            if (action == "favorite" || action == "unfavorite") {
                return ToggleMagicFavorite(shout, name, action == "favorite");
            }
            return { false, Ui("{0} can't do that.", name) };
        }

        auto* spell = form->As<RE::SpellItem>();
        if (!spell) {
            return { false, Ui("{0} isn't a spell or shout.", name) };
        }
        SpellMembershipVisitor visitor{ spell };
        player->VisitSpells(visitor);
        if (!visitor.found) {
            return { false, Ui("You don't know {0}.", name) };
        }

        const auto type = spell->GetSpellType();
        const bool castable = type == RE::MagicSystem::SpellType::kSpell;
        const bool power = type == RE::MagicSystem::SpellType::kPower || type == RE::MagicSystem::SpellType::kLesserPower;

        if (action == "equipRight" || action == "equipLeft") {
            const bool left = action == "equipLeft";
            auto* slot = left ? g_leftHandSlot : g_rightHandSlot;
            if (!castable || spell->IsTwoHanded() || !slot) {
                return { false, Ui("{0} can't be equipped in one hand.", name) };
            }
            equipManager->EquipSpell(player, spell, slot);
            return { true, left ? Ui("Equipped {0} in your left hand.", name) : Ui("Equipped {0} in your right hand.", name) };
        }
        if (action == "equipBoth") {
            if (!castable || !spell->IsTwoHanded()) {
                return { false, Ui("{0} isn't a two-handed spell.", name) };
            }
            equipManager->EquipSpell(player, spell, spell->GetEquipSlot());
            return { true, Ui("Equipped {0} in both hands.", name) };
        }
        if (action == "equipPower") {
            if (!power) {
                return { false, Ui("{0} isn't a power.", name) };
            }
            equipManager->EquipSpell(player, spell, spell->GetEquipSlot());
            return { true, "Equipped " + name + "." };
        }
        if (action == "favorite" || action == "unfavorite") {
            if (!castable && !power) {
                return { false, Ui("{0} can't be favourited.", name) };
            }
            return ToggleMagicFavorite(spell, name, action == "favorite");
        }
        return { false, "Unknown action." };
    }

    void OnWebMagicAction(const char* a_payload)
    {
        const std::string formIdText = ExtractJsonStringField(a_payload, "formId");
        const std::string action = ExtractJsonStringField(a_payload, "action");
        RE::FormID formId = 0;
        const auto [end, error] = std::from_chars(formIdText.data(), formIdText.data() + formIdText.size(), formId);
        if (error != std::errc{} || end != formIdText.data() + formIdText.size() || formId == 0 || action.empty()) {
            logger::warn("DovahHub: magic action rejected because the payload was malformed");
            return;
        }

        DovahHub::GameThread::Defer([formId, action]() {
            const auto outcome = PerformMagicAction(formId, action);
            logger::info("DovahHub: magic action {} on {:08X} -> {} ({})", action, formId, outcome.ok ? "ok" : "refused", outcome.message);
            const bool ok = outcome.ok;
            const std::string message = outcome.message;
            DovahHub::GameThread::Defer([ok, message]() {
                LogPlayerExtraLock("magic action");
                RefreshSpells(g_view);
                RefreshCharacter(g_view);
                if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
                    return;
                }
                std::string script = "window.dovahhubMagicActionResult({\"ok\":";
                script += ok ? "true" : "false";
                script += ",\"message\":";
                script += EscapeJavaScriptString(message);
                script += "});";
                g_viewApi->ExecuteJavaScript(g_view, script.c_str());
            });
        });
    }

    // "Open World Map": close and ask the game for its MapMenu through the UI message queue, as a
    // hotkey would.
    void OnWebOpenWorldMap(const char*)
    {
        DovahHub::GameThread::Defer([]() {
            logger::info("DovahHub: open world map requested");
            CloseView();
            if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
                queue->AddMessage(RE::MapMenu::MENU_NAME.data(), RE::UI_MESSAGE_TYPE::kShow, nullptr);
                logger::info("DovahHub: world map show queued");
            } else {
                logger::error("DovahHub: world map unavailable because the UI message queue is unavailable");
            }
        });
    }

    void PollOpenGameMenu(int a_tries)
    {
        auto* ui = RE::UI::GetSingleton();
        const bool stillOpen = ui && ui->IsMenuOpen(g_viewApi ? g_viewApi->FocusMenuName() : Host::View::FOCUS_MENU_NAME);
        if ((!stillOpen && !g_isOpen.load()) || a_tries <= 0) {
            DovahHub::GameThread::After(std::chrono::milliseconds(100), []() {
                if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
                    queue->AddMessage(RE::JournalMenu::MENU_NAME.data(), RE::UI_MESSAGE_TYPE::kShow, nullptr);
                    logger::info("DovahHub: Journal menu show queued (after DovahHub's focus closed)");
                } else {
                    logger::error("DovahHub: Journal menu unavailable because the UI message queue is unavailable");
                }
            });
            return;
        }
        DovahHub::GameThread::After(std::chrono::milliseconds(50), [a_tries]() {
            PollOpenGameMenu(a_tries - 1);
        });
    }

    // Fallback: the game's Journal, where the player picks System, then Mod Configuration.
    void OnWebOpenGameMenu(const char*)
    {
        DovahHub::GameThread::Defer([]() {
            logger::info("DovahHub: game menu requested from the Mods tab");
            CloseView();
            // Ask for the Journal only once our focus menu has really closed; asking in the same frame
            // raced the close and left the game paused with no menu.
            DovahHub::GameThread::After(std::chrono::milliseconds(50), []() {
                PollOpenGameMenu(60);
            });
        });
    }

