    // --- Trading (experimental). The game's BarterMenu stays open and hidden and we press its own
    // control: doTransaction calls ItemSelect [amount, unit price, isViewingVendorItems]. An
    // entry's owner comes from its filter flag (1024 and up is the vendor's). Unit price is value
    // times the menu's multiplier (SetBarterMultipliers -> _buyMult / _sellMult), rounded as
    // UpdateItemCardInfo does; buying is at least 1. The list is only read once settled (see
    // RunWhenContainerSettled), never straight after a trade. ---
    std::atomic_bool g_barterHidden{ false };

    struct BarterNumbers
    {
        double buyMult = 1.0;
        double sellMult = 1.0;
        double playerGold = -1.0;
        double vendorGold = -1.0;
    };

    BarterNumbers ReadBarterNumbers(RE::BarterMenu* a_menu)
    {
        BarterNumbers numbers;
        if (!a_menu || !a_menu->uiMovie) {
            return numbers;
        }
        const auto read = [&](const char* a_path, double& a_out) {
            RE::GFxValue value;
            if (a_menu->uiMovie->GetVariable(&value, a_path) && value.IsNumber()) {
                a_out = value.GetNumber();
            }
        };
        read("_root.Menu_mc._buyMult", numbers.buyMult);
        read("_root.Menu_mc._sellMult", numbers.sellMult);
        read("_root.Menu_mc._playerGold", numbers.playerGold);
        read("_root.Menu_mc._vendorGold", numbers.vendorGold);
        return numbers;
    }

    std::int32_t BarterUnitPrice(std::int32_t a_value, bool a_vendor, const BarterNumbers& a_numbers)
    {
        const double price = a_vendor ? (std::max)(1.0, a_value * a_numbers.buyMult) : a_value * a_numbers.sellMult;
        return DovahHub::SafeNumber::ToInt<std::int32_t>(std::floor(price + 0.5));  // DHUB-191: a modded multiplier can be NaN
    }

    bool IsVendorEntry(RE::ItemList::Item* a_item)
    {
        return a_item->data.GetFilterFlag() >= 1024;
    }

    std::uint32_t PlayerGoldCount()
    {
        auto* gold = RE::TESForm::LookupByID<RE::TESBoundObject>(0xF);
        return ObjectCountIn(RE::PlayerCharacter::GetSingleton(), gold);
    }

    // UI thread, settled list only. Items bought or sold this visit (main thread only).
    std::unordered_set<RE::TESBoundObject*> g_barterTraded;

    void SendBarterSnapshot(RE::BarterMenu* a_menu, const char* a_why)
    {
        if (!a_menu || !g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }
        auto* list = a_menu->GetRuntimeData().itemList;
        auto* player = RE::PlayerCharacter::GetSingleton();
        const auto numbers = ReadBarterNumbers(a_menu);
        RE::TESObjectREFRPtr target;
        RE::LookupReferenceByHandle(RE::BarterMenu::GetTargetRefHandle(), target);
        const char* targetName = target ? target->GetDisplayFullName() : nullptr;
        const auto museum = BuildMuseumStates();
        const std::int32_t playerGold = numbers.playerGold >= 0 ? static_cast<std::int32_t>(numbers.playerGold) : static_cast<std::int32_t>(PlayerGoldCount());

        std::string script = "window.dovahhubSetContainer({\"target\":";
        script += EscapeJavaScriptString(targetName && targetName[0] ? targetName : "Merchant");
        script += ",\"mode\":\"barter\"";
        script += ",\"playerGold\":" + std::to_string(playerGold);
        script += ",\"vendorGold\":" + std::to_string(numbers.vendorGold >= 0 ? static_cast<std::int32_t>(numbers.vendorGold) : 0);
        script += ",\"items\":[";
        std::size_t counts[2] = { 0, 0 };
        int compared = 0;
        bool firstEntry = true;
        // The game rebuilds the menu's list a while after a trade, so a traded entry still shows its
        // old count. What each side really holds caps its entries: your inventory, and the vendor's
        // own plus its faction's merchant chest. Entries at 0 are left out.
        std::unordered_map<RE::TESBoundObject*, std::int32_t> playerHas, vendorHas;
        const auto countInto = [](std::unordered_map<RE::TESBoundObject*, std::int32_t>& a_into, RE::TESObjectREFR* a_ref) {
            if (!a_ref) {
                return;
            }
            for (const auto& [object, data] : a_ref->GetInventory()) {
                if (object && data.first > 0) {
                    a_into[object] += data.first;
                }
            }
        };
        countInto(playerHas, player);
        bool vendorKnown = false;
        if (auto* vendorActor = target ? target->As<RE::Actor>() : nullptr) {
            countInto(vendorHas, vendorActor);
            vendorKnown = true;
            if (auto* faction = vendorActor->GetActorRuntimeData().vendorFaction; faction && faction->vendorData.merchantContainer) {
                countInto(vendorHas, faction->vendorData.merchantContainer);
            }
        }
        if (list) {
            for (std::uint32_t index = 0; index < list->items.size(); ++index) {
                auto* item = list->items[index];
                auto* entry = item ? item->data.objDesc : nullptr;
                auto* object = entry ? entry->object : nullptr;
                if (!object || !IsCarriableItemType(object)) {
                    continue;
                }
                const bool vendor = IsVendorEntry(item);
                const char* name = item->data.GetName();
                if (!name || name[0] == '\0') {
                    continue;
                }
                const std::int32_t value = entry->GetValue();
                const std::int32_t price = BarterUnitPrice(value, vendor, numbers);
                // The first few against the list's own numbers (test build).
                if (compared < 6) {
                    RE::GFxValue flashValue;
                    std::string shown = "none";
                    if (item->obj.IsObject() && item->obj.GetMember("value", &flashValue) && flashValue.IsNumber()) {
                        shown = std::format("{:.2f}", flashValue.GetNumber());
                    }
                    logger::info("DovahHub: barter test: {} ({}): value {}, DovahHub price {}, list shows {}",
                                 name, vendor ? "vendor" : "player", value, price, shown);
                    ++compared;
                }
                std::int32_t count = static_cast<std::int32_t>(item->data.GetCount());
                // The vendor's side only for items traded this visit: a
                // mod may stock a merchant from somewhere not counted here.
                if (!vendor || (vendorKnown && g_barterTraded.contains(object))) {
                    const auto& has = vendor ? vendorHas : playerHas;
                    const auto it = has.find(object);
                    count = (std::min)(count, it == has.end() ? 0 : it->second);
                    if (count <= 0) {
                        continue;
                    }
                }
                counts[vendor ? 0 : 1]++;
                if (!firstEntry) {
                    script += ',';
                }
                firstEntry = false;
                script += "{\"index\":" + std::to_string(index);
                script += ",\"name\":" + EscapeJavaScriptString(name);
                script += ",\"count\":" + std::to_string(count);
                script += std::string(",\"side\":\"") + (vendor ? "container" : "player") + "\"";
                script += ",\"formId\":" + EscapeJavaScriptString(std::to_string(object->GetFormID()));
                script += ",\"category\":" + EscapeJavaScriptString(InventoryCategoryLabel(InventoryCategoryRank(object)));
                const char* subtype = ItemSubtype(object);
                script += ",\"subtype\":" + (subtype ? EscapeJavaScriptString(subtype) : std::string("null"));
                script += ",\"weight\":" + JsonNumber(entry->GetWeight());
                script += ",\"value\":" + std::to_string(price);
                script += std::string(",\"enchanted\":") + (entry->IsEnchanted() ? "true" : "false");
                script += std::string(",\"worn\":") + (entry->IsWorn() ? "true" : "false");
                script += std::string(",\"stolen\":") + (!vendor && player && !entry->IsOwnedBy(player, true) ? "true" : "false");
                if (const auto* book = object->As<RE::TESObjectBOOK>()) {
                    script += std::string(",\"read\":") + (book->IsRead() ? "true" : "false");
                }
                script += ",\"museum\":" + MuseumStateJson(museum, object->GetFormID());
                script += '}';
            }
        }
        script += "]});";
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
        logger::info("DovahHub: barter test: snapshot ({}) of {} entries: {} vendor, {} player; buy x{:.3f}, sell x{:.3f}; gold: you {} (menu {:.0f}, runtime {}), vendor {:.0f} (runtime {})",
                     a_why, list ? list->items.size() : 0, counts[0], counts[1], numbers.buyMult, numbers.sellMult,
                     PlayerGoldCount(), numbers.playerGold, a_menu->GetRuntimeData().playerGold, numbers.vendorGold,
                     a_menu->GetRuntimeData().merchantGold);
    }

    void RestoreBarterMenu()
    {
        if (!g_barterHidden.exchange(false)) {
            return;
        }
        DovahHub::GameThread::Defer([]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::BarterMenu>() : RE::GPtr<RE::BarterMenu>{};
            if (!menu) {
                return;
            }
            if (menu->fxDelegate && menu->uiMovie) {
                RE::GFxValue args[1];
                args[0].SetNumber(0.0);
                menu->fxDelegate->Callback(menu->uiMovie.get(), "CloseMenu", args, 1);
                logger::info("DovahHub: barter: closed the game's barter menu");
            } else if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
                queue->AddMessage(RE::BarterMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
                logger::info("DovahHub: barter: asked the barter menu to hide");
            }
        });
    }

    void BeginBarterTest()
    {
        if (!g_barterTest.load() || !ModuleOn(Module::Containers) || g_isOpen || g_closePending) {
            return;
        }
        auto* ui = RE::UI::GetSingleton();
        const auto menu = ui ? ui->GetMenu<RE::BarterMenu>() : RE::GPtr<RE::BarterMenu>{};
        if (!menu) {
            logger::info("DovahHub: barter test: BarterMenu not found; nothing done");
            return;
        }
        if (menu->fxDelegate) {
            std::string names;
            for (const auto& callback : menu->fxDelegate->callbacks) {
                names += names.empty() ? "" : ", ";
                names += callback.first.c_str();
            }
            logger::info("DovahHub: barter test: BarterMenu opened; controls: {}", names);
        }
        g_barterHidden = true;
        g_barterTraded.clear();
        DovahHub::GameThread::Defer([]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::BarterMenu>() : RE::GPtr<RE::BarterMenu>{};
            if (menu && menu->uiMovie) {
                menu->uiMovie->SetVisible(false);
                logger::info("DovahHub: barter test: game menu screen hidden");
            }
        });
        OpenView("barter");
        if (!g_isOpen) {
            logger::warn("DovahHub: barter test: DovahHub did not open over the barter menu");
            RestoreBarterMenu();
            return;
        }
        // The menu fills its list as it opens; read it once that has settled.
        g_containerSettleAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(150);
        RunWhenContainerSettled([]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::BarterMenu>() : RE::GPtr<RE::BarterMenu>{};
            SendBarterSnapshot(menu.get(), "opened");
        });
    }

    // Page: {formId, side ("container" = the vendor's, "player"), count, index}.
    void OnWebBarterAction(const char* a_payload)
    {
        const int index = static_cast<int>(ExtractJsonNumberField(a_payload, "index").value_or(-1.0));
        const int count = static_cast<int>(std::clamp(ExtractJsonNumberField(a_payload, "count").value_or(1.0), 1.0, 100000.0));
        const bool wantVendor = ExtractJsonStringField(a_payload, "side") == "container";
        const std::string formIdText = ExtractJsonStringField(a_payload, "formId");
        std::uint32_t formId = 0;
        std::from_chars(formIdText.data(), formIdText.data() + formIdText.size(), formId);
        RunWhenContainerSettled([index, count, wantVendor, formId]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::BarterMenu>() : RE::GPtr<RE::BarterMenu>{};
            if (!menu || !menu->fxDelegate || !menu->uiMovie) {
                logger::warn("DovahHub: barter test: trade ignored, the barter menu is gone");
                return;
            }
            const auto resendLater = []() {
                RunWhenContainerSettled([]() {
                    auto* ui = RE::UI::GetSingleton();
                    const auto menu = ui ? ui->GetMenu<RE::BarterMenu>() : RE::GPtr<RE::BarterMenu>{};
                    SendBarterSnapshot(menu.get(), "after trade");
                });
            };
            auto* list = menu->GetRuntimeData().itemList;
            if (!list || formId == 0) {
                return;
            }
            const auto matches = [&](int i) {
                if (i < 0 || static_cast<std::size_t>(i) >= list->items.size() || !list->items[i]) return false;
                auto* item = list->items[i];
                auto* obj = item->data.objDesc ? item->data.objDesc->object : nullptr;
                return obj && IsCarriableItemType(obj) && obj->GetFormID() == formId && IsVendorEntry(item) == wantVendor;
            };
            int found = matches(index) ? index : -1;
            for (int i = 0; found < 0 && i < static_cast<int>(list->items.size()); ++i) {
                if (matches(i)) found = i;
            }
            if (found < 0) {
                logger::warn("DovahHub: barter test: {:08X} ({}) not found in the list", formId, wantVendor ? "vendor" : "player");
                SendContainerResult(false, "That item isn't there any more.");
                resendLater();
                return;
            }
            auto* item = list->items[found];
            auto* object = item->data.objDesc->object;
            const char* rawName = item->data.GetName();
            const std::string name = rawName && rawName[0] ? rawName : "the item";
            const auto numbers = ReadBarterNumbers(menu.get());
            const std::int32_t value = item->data.objDesc->GetValue();
            const std::int32_t unit = BarterUnitPrice(value, wantVendor, numbers);
            // DHUB-163: the game keeps the count signed (countDelta); GetCount hands it back unsigned, so -1 read as
            // 4294967295 and came back as -1 through the int cast, a negative amount the gold check let through.
            const auto available = static_cast<std::int32_t>(item->data.GetCount());
            if (available <= 0) {
                SendContainerResult(false, "That item isn't there any more.");
                return;
            }
            const int amount = std::clamp(count, 1, static_cast<int>(available));
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto goldBefore = PlayerGoldCount();
            if (wantVendor && static_cast<std::int64_t>(unit) * amount > goldBefore) {
                logger::info("DovahHub: barter test: {} x{} costs {} and you have {} gold; not bought", name, amount, unit * amount, goldBefore);
                SendContainerResult(false, Ui("You can't afford {0}.", name));
                return;
            }

            // Do what a click does. The game reads the side from the menu's own tab (isViewingVendorItems)
            // and the price from the item card it fills on highlight; calling ItemSelect directly bought
            // for 0 gold and sold nothing. So: switch to the item's side (onTabPress), highlight it, check
            // the card, then call the menu's own doTransaction(amount).
            auto& root = menu->GetRuntimeData().root;
            RE::GFxValue lists;
            RE::GFxValue tabConstant;
            const bool haveTab = root.GetMember("inventoryLists", &lists) && lists.IsObject() &&
                                 menu->uiMovie->GetVariable(&tabConstant,
                                     wantVendor ? "skyui.components.TabBar.LEFT_TAB" : "skyui.components.TabBar.RIGHT_TAB") &&
                                 tabConstant.IsNumber();
            if (haveTab && menu->IsViewingVendorItems() != wantVendor) {
                RE::GFxValue event;
                menu->uiMovie->CreateObject(&event);
                event.SetMember("index", tabConstant);
                RE::GFxValue tabArgs[1] = { event };
                lists.Invoke("onTabPress", nullptr, tabArgs, 1);
            }
            const bool sideShown = menu->IsViewingVendorItems() == wantVendor;
            logger::info("DovahHub: barter test: the menu shows {} items{}", menu->IsViewingVendorItems() ? "the vendor's" : "your",
                         haveTab ? "" : " (its tab controls weren't found)");
            if (!sideShown) {
                SendContainerResult(false, wantVendor ? "Couldn't switch the game's menu to the merchant's items." : "Couldn't switch the game's menu to your items.");
                return;
            }

            RE::GFxValue selected;
            selected.SetNumber(static_cast<double>(found));
            list->root.SetMember("selectedIndex", selected);
            const char* how = "highlighted";
            if (list->GetSelectedItem() != item) {
                // Filtered out of the shown category: set it underneath.
                list->root.SetMember("_selectedIndex", selected);
                how = "set _selectedIndex for";
            }
            const bool sameEntry = list->GetSelectedItem() == item;
            logger::info("DovahHub: barter test: {} entry {} ({}, filter {:X}); the game reads back {}", how, found, name,
                         item->data.GetFilterFlag(), sameEntry ? "the same entry" : "A DIFFERENT entry");
            if (!sameEntry) {
                SendContainerResult(false, Ui("Couldn't select {0} in the game's menu.", name));
                return;
            }

            // The card's price is what doTransaction hands the game.
            const auto cardPrice = [&]() -> std::optional<double> {
                RE::GFxValue card, info, price;
                if (root.GetMember("itemCard", &card) && card.IsObject() && card.GetMember("itemInfo", &info) &&
                    info.IsObject() && info.GetMember("value", &price) && price.IsNumber()) {
                    return price.GetNumber();
                }
                return std::nullopt;
            };
            // The menu's card keeps the unrounded buy price (value x buy
            // multiplier); compare rounded.
            const auto cardMatches = [&](const std::optional<double>& a_card) {
                return a_card && std::llround(*a_card) == unit;
            };
            auto card = cardPrice();
            if (!cardMatches(card)) {
                // The highlight event may not have fired (same index as
                // before): ask the menu to refresh the card for this entry.
                RE::GFxValue event;
                menu->uiMovie->CreateObject(&event);
                event.SetMember("index", selected);
                RE::GFxValue highlightArgs[1] = { event };
                root.Invoke("onItemHighlightChange", nullptr, highlightArgs, 1);
                card = cardPrice();
            }
            logger::info("DovahHub: barter test: item card price {} (DovahHub price {}){}",
                         card ? std::format("{:.2f}", *card) : std::string("missing"), unit,
                         cardMatches(card) ? "" : " -- DIFFERENT; the game's card is used");
            if (!card) {
                SendContainerResult(false, Ui("The game's menu has no price for {0}; nothing traded.", name));
                return;
            }

            const auto itemsBefore = ObjectCountIn(player, object);
            item = nullptr;  // may be freed by the trade
            RE::GFxValue transactionArgs[1];
            transactionArgs[0].SetNumber(static_cast<double>(amount));
            const bool called = root.Invoke("doTransaction", nullptr, transactionArgs, 1);
            g_barterTraded.insert(object);
            g_containerSettleAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(400);
            const auto goldAfter = PlayerGoldCount();
            const auto itemsAfter = ObjectCountIn(player, object);
            logger::info("DovahHub: barter test: doTransaction({}){} for {} (value {}, buy x{:.3f}, sell x{:.3f}): your {} {} -> {}, gold {} -> {} (expected {}{})",
                         amount, called ? "" : " FAILED TO CALL", name, value, numbers.buyMult, numbers.sellMult, name, itemsBefore, itemsAfter,
                         goldBefore, goldAfter, wantVendor ? "-" : "+", static_cast<std::int64_t>(unit) * amount);
            const bool moved = wantVendor ? itemsAfter > itemsBefore : itemsAfter < itemsBefore;
            const auto movedCount = wantVendor ? itemsAfter - itemsBefore : itemsBefore - itemsAfter;
            const auto goldMoved = wantVendor ? static_cast<std::int64_t>(goldBefore) - goldAfter : static_cast<std::int64_t>(goldAfter) - goldBefore;
            SendContainerResult(moved, moved
                ? std::format("{} {} {} for {} gold", wantVendor ? "Bought" : "Sold", movedCount, name, goldMoved)
                : Ui("The game didn't trade {0}.", name));
            resendLater();
        });
    }

    void OnWebSetBarterTest(const char* a_payload)
    {
        const bool on = ExtractJsonBoolField(a_payload, "on", false);
        DovahHub::GameThread::Defer([on]() {
            const bool before = g_settings.barterTest;
            g_settings.barterTest = on;
            g_barterTest.store(on);
            const bool saved = SaveSettings();
            logger::info("{}", DovahHub::SettingsLog::Line("Barter test", before, on, saved));
            RefreshSettings(g_view, saved ? "barterTestSaved" : "saveFailed");
        });
    }

