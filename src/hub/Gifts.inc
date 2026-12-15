    // --- Gifts through the game's own GiftMenu (experimental, [Crafting] GiftTest=), on the
    // container screen like trading. The gift menu gives the highlighted entry with ItemSelect
    // [amount] from onQuantityMenuSelect; we highlight the entry (selectedIndex, else
    // _selectedIndex) and call the same onQuantityMenuSelect({amount}), so the game's rules (what
    // it accepts, stolen items, the script callback) all run. ---
    void SendGiftSnapshot(const char* a_why)
    {
        auto* ui = RE::UI::GetSingleton();
        const auto menu = ui ? ui->GetMenu<RE::GiftMenu>() : RE::GPtr<RE::GiftMenu>{};
        if (!menu || !g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }
        auto* list = menu->GetRuntimeData().itemList;
        auto* player = RE::PlayerCharacter::GetSingleton();
        RE::TESObjectREFRPtr receiver;
        RE::LookupReferenceByHandle(RE::GiftMenu::GetReceiverRefHandle(), receiver);
        const char* receiverName = receiver ? receiver->GetDisplayFullName() : nullptr;
        const auto museum = BuildMuseumStates();
        std::string script = "window.dovahhubSetContainer({\"target\":";
        script += EscapeJavaScriptString(receiverName && receiverName[0] ? receiverName : "Recipient");
        script += ",\"mode\":\"gift\",\"items\":[";
        std::size_t sent = 0;
        // The game rebuilds the gift list some time after a gift, so a given item still shows its old
        // count. What you really carry caps every entry, and items you no longer have are left out.
        std::unordered_map<RE::TESBoundObject*, std::int32_t> carried;
        if (player) {
            for (const auto& [object, data] : player->GetInventory()) {
                carried[object] = data.first;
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
                const char* name = item->data.GetName();
                if (!name || name[0] == '\0') {
                    continue;
                }
                const auto have = carried.find(object);
                const std::int32_t count = (std::min)(static_cast<std::int32_t>(item->data.GetCount()),
                                                      have == carried.end() ? 0 : have->second);
                if (count <= 0) {
                    continue;
                }
                if (sent++) {
                    script += ',';
                }
                script += "{\"index\":" + std::to_string(index);
                script += ",\"name\":" + EscapeJavaScriptString(name);
                script += ",\"count\":" + std::to_string(count);
                script += ",\"side\":\"player\"";
                script += ",\"formId\":" + EscapeJavaScriptString(std::to_string(object->GetFormID()));
                script += ",\"category\":" + EscapeJavaScriptString(InventoryCategoryLabel(InventoryCategoryRank(object)));
                const char* subtype = ItemSubtype(object);
                script += ",\"subtype\":" + (subtype ? EscapeJavaScriptString(subtype) : std::string("null"));
                script += ",\"weight\":" + JsonNumber(entry->GetWeight());
                script += ",\"value\":" + std::to_string(entry->GetValue());
                script += std::string(",\"enchanted\":") + (entry->IsEnchanted() ? "true" : "false");
                script += std::string(",\"worn\":") + (entry->IsWorn() ? "true" : "false");
                script += std::string(",\"stolen\":") + (player && !entry->IsOwnedBy(player, true) ? "true" : "false");
                script += ",\"museum\":" + MuseumStateJson(museum, object->GetFormID());
                script += '}';
            }
        }
        script += "]});";
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
        logger::info("DovahHub: gift test: snapshot ({}) of {} entries for {}; value given so far {}", a_why, sent,
                     receiverName ? receiverName : "?", menu->GetRuntimeData().totalValueTransferred);
    }

    void RestoreGiftMenu()
    {
        if (!g_giftHidden.exchange(false)) {
            return;
        }
        DovahHub::GameThread::Defer([]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::GiftMenu>() : RE::GPtr<RE::GiftMenu>{};
            if (!menu) {
                return;
            }
            if (menu->fxDelegate && menu->uiMovie) {
                RE::GFxValue args[1];
                args[0].SetNumber(0.0);
                menu->fxDelegate->Callback(menu->uiMovie.get(), "CloseMenu", args, 1);
                logger::info("DovahHub: gift test: closed the game's gift menu");
            } else if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
                queue->AddMessage(RE::GiftMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
            }
        });
    }

    void BeginGiftTest()
    {
        if (!g_giftTest.load() || !ModuleOn(Module::Containers) || g_isOpen || g_closePending) {
            return;
        }
        auto* ui = RE::UI::GetSingleton();
        const auto menu = ui ? ui->GetMenu<RE::GiftMenu>() : RE::GPtr<RE::GiftMenu>{};
        if (!menu || !menu->GetRuntimeData().itemList) {
            logger::info("DovahHub: gift test: GiftMenu not found; nothing done");
            return;
        }
        if (menu->fxDelegate) {
            std::string names;
            for (const auto& callback : menu->fxDelegate->callbacks) {
                names += names.empty() ? "" : ", ";
                names += callback.first.c_str();
            }
            logger::info("DovahHub: gift test: GiftMenu opened; controls: {}", names);
        }
        g_giftHidden = true;
        DovahHub::GameThread::Defer([]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::GiftMenu>() : RE::GPtr<RE::GiftMenu>{};
            if (menu && menu->uiMovie) {
                menu->uiMovie->SetVisible(false);
            }
        });
        OpenView("gift");
        if (!g_isOpen) {
            logger::warn("DovahHub: gift test: DovahHub did not open over the gift menu");
            RestoreGiftMenu();
            return;
        }
        g_containerSettleAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(150);
        RunWhenContainerSettled([]() { SendGiftSnapshot("opened"); });
    }

    // Page: {formId, count, index}.
    void OnWebGiftAction(const char* a_payload)
    {
        const int index = static_cast<int>(ExtractJsonNumberField(a_payload, "index").value_or(-1.0));
        const int count = static_cast<int>(std::clamp(ExtractJsonNumberField(a_payload, "count").value_or(1.0), 1.0, 100000.0));
        const std::string formIdText = ExtractJsonStringField(a_payload, "formId");
        std::uint32_t formId = 0;
        std::from_chars(formIdText.data(), formIdText.data() + formIdText.size(), formId);
        RunWhenContainerSettled([index, count, formId]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::GiftMenu>() : RE::GPtr<RE::GiftMenu>{};
            auto* list = menu ? menu->GetRuntimeData().itemList : nullptr;
            if (!menu || !list || !menu->uiMovie || formId == 0) {
                SendContainerResult(false, "The game's gift menu isn't there any more.");
                return;
            }
            const auto matches = [&](int i) {
                if (i < 0 || static_cast<std::size_t>(i) >= list->items.size() || !list->items[i]) return false;
                auto* obj = list->items[i]->data.objDesc ? list->items[i]->data.objDesc->object : nullptr;
                return obj && obj->GetFormID() == formId;
            };
            int found = matches(index) ? index : -1;
            for (int i = 0; found < 0 && i < static_cast<int>(list->items.size()); ++i) {
                if (matches(i)) found = i;
            }
            if (found < 0) {
                SendContainerResult(false, "That item isn't there any more.");
                g_containerSettleAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(150);
                RunWhenContainerSettled([]() { SendGiftSnapshot("missing item"); });
                return;
            }
            auto* item = list->items[found];
            auto* object = item->data.objDesc->object;
            const char* rawName = item->data.GetName();
            const std::string name = rawName && rawName[0] ? rawName : "the item";
            // DHUB-163: signed, as the game keeps it; none left is refused, not given as 1.
            const auto available = static_cast<std::int32_t>(item->data.GetCount());
            if (available <= 0) {
                SendContainerResult(false, "That item isn't there any more.");
                return;
            }
            const int amount = std::clamp(count, 1, static_cast<int>(available));
            RE::GFxValue selected;
            selected.SetNumber(static_cast<double>(found));
            list->root.SetMember("selectedIndex", selected);
            if (list->GetSelectedItem() != item) {
                list->root.SetMember("_selectedIndex", selected);
            }
            if (list->GetSelectedItem() != item) {
                SendContainerResult(false, Ui("Couldn't select {0} in the game's menu.", name));
                return;
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto before = ObjectCountIn(player, object);
            item = nullptr;  // may be freed by the gift
            RE::GFxValue event;
            menu->uiMovie->CreateObject(&event);
            RE::GFxValue amountValue;
            amountValue.SetNumber(static_cast<double>(amount));
            event.SetMember("amount", amountValue);
            RE::GFxValue args[1] = { event };
            const bool called = menu->GetRuntimeData().root.Invoke("onQuantityMenuSelect", nullptr, args, 1);
            g_containerSettleAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(400);
            const auto after = ObjectCountIn(player, object);
            logger::info("DovahHub: gift test: onQuantityMenuSelect({}){} for {}: you {} -> {}", amount, called ? "" : " FAILED TO CALL",
                         name, before, after);
            SendContainerResult(after < before, after < before ? Ui("Gave {0} {1}", before - after, name)
                                                                 : Ui("The game didn't take {0}.", name));
            RunWhenContainerSettled([]() {
                if (!OfferGameQuestion([]() { SendGiftSnapshot("after question"); })) {
                    SendGiftSnapshot("after gift");
                }
            });
        });
    }

    void OnWebSetGiftTest(const char* a_payload)
    {
        const bool on = ExtractJsonBoolField(a_payload, "on", false);
        DovahHub::GameThread::Defer([on]() {
            const bool before = g_settings.giftTest;
            g_settings.giftTest = on;
            g_giftTest.store(on);
            const bool saved = SaveSettings();
            logger::info("{}", DovahHub::SettingsLog::Line("Gift test", before, on, saved));
            RefreshSettings(g_view, saved ? "giftTestSaved" : "saveFailed");
        });
    }

    class CraftingMenuSink final : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
    {
    public:
        RE::BSEventNotifyControl ProcessEvent(
            const RE::MenuOpenCloseEvent* a_event,
            RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
        {
            if (a_event && a_event->menuName == RE::BookMenu::MENU_NAME) {
                const auto token = g_libraryBookReturn.epoch.load();
                const bool opening = a_event->opening;
                const auto* target = opening ? RE::BookMenu::GetTargetForm() : nullptr;
                const RE::FormID formId = target ? target->GetFormID() : 0;
                DovahHub::GameThread::Defer([token, opening, formId]() {
                    if (!g_libraryBookReturn.Matches(token)) return;
                    if (!g_libraryBookReturn.OnMenu(opening, formId)) return;
                    g_libraryBookReturn.Cancel();
                    auto* ui = RE::UI::GetSingleton();
                    auto* player = RE::PlayerCharacter::GetSingleton();
                    if (g_isOpen || g_closePending || !ui || !player || !player->Is3DLoaded() ||
                        ui->IsMenuOpen(RE::BookMenu::MENU_NAME) || ui->IsMenuOpen(RE::MainMenu::MENU_NAME) ||
                        ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME)) {
                        logger::info("DovahHub: library return cancelled because another screen/load is active");
                        return;
                    }
                    logger::info("DovahHub: library book closed; returning to DovahHub");
                    OpenView();
                });
                return RE::BSEventNotifyControl::kContinue;
            }
            if (a_event && a_event->opening &&
                (a_event->menuName == RE::MainMenu::MENU_NAME || a_event->menuName == RE::LoadingMenu::MENU_NAME)) {
                if(a_event->menuName==RE::MainMenu::MENU_NAME) { ++g_storyUiRequest; DovahHub::Biography::SetReady(false); DovahHub::Together::SetReady(false); DovahHub::Scrapbook::SetReady(false); DovahHub::Talk::SetReady(false); DovahHub::Homes::SetReady(false); }
                const auto token = g_libraryBookReturn.epoch.load();
                const bool mainMenu = a_event->menuName == RE::MainMenu::MENU_NAME;
                DovahHub::GameThread::Defer([token, mainMenu]() {
                    if (g_libraryBookReturn.Matches(token)) g_libraryBookReturn.Cancel();
                    // Nothing of ours stays over the main menu or a load screen.
                    if (g_isOpen) {
                        logger::info("DovahHub: {} opened while DovahHub was open; closing it", mainMenu ? "the main menu" : "a load screen");
                        if (!mainMenu) g_item3DYieldToLoad = true;  // DHUB-165
                        CloseView();
                    }
                });
            }
            if (a_event && a_event->opening && a_event->menuName == RE::SleepWaitMenu::MENU_NAME) {
                DovahHub::GameThread::Defer([]() {
                    // The menu can open before the lie-down finishes, so any bed state counts (waiting with T
                    // leaves it normal).
                    auto* player = RE::PlayerCharacter::GetSingleton();
                    const auto state = player ? player->AsActorState()->GetSitSleepState() : RE::SIT_SLEEP_STATE::kNormal;
                    if (state == RE::SIT_SLEEP_STATE::kIsSleeping || state == RE::SIT_SLEEP_STATE::kWantToSleep ||
                        state == RE::SIT_SLEEP_STATE::kWaitingForSleepAnim) PlayerAutoOutfitTick(true);
                });
            }
            if (a_event && a_event->menuName == RE::GiftMenu::MENU_NAME) {
                if (a_event->opening && g_giftTest.load()) {
                    DovahHub::GameThread::Defer([]() { BeginGiftTest(); });
                } else if (!a_event->opening) {
                    // Closed by the game while we stood in for it (a failed pickpocket, a script ending a gift):
                    // close with it, as the vanilla menu would. If we closed first, Restore* already cleared the flag.
                    if (g_giftHidden.exchange(false)) {
                        DovahHub::GameThread::Defer([]() {
                            if (g_isOpen) {
                                logger::info("DovahHub: the game closed its gift menu; closing DovahHub too");
                                CloseView();
                            }
                        });
                    }
                    DovahHub::GameThread::Defer([]() {
                        if (g_viewApi && g_viewApi->IsValid(g_view)) {
                            g_viewApi->ExecuteJavaScript(g_view, "window.dovahhubSetContainer && window.dovahhubSetContainer(null);");
                        }
                    });
                }
                return RE::BSEventNotifyControl::kContinue;
            }
            if (a_event && a_event->menuName == RE::BarterMenu::MENU_NAME) {
                if (a_event->opening && g_barterTest.load()) {
                    DovahHub::GameThread::Defer([]() { BeginBarterTest(); });
                } else if (!a_event->opening) {
                    // Closed by the game while we stood in for it: close with it. If we closed first, Restore*
                    // already cleared the flag.
                    if (g_barterHidden.exchange(false)) {
                        DovahHub::GameThread::Defer([]() {
                            if (g_isOpen) {
                                logger::info("DovahHub: the game closed its trading menu; closing DovahHub too");
                                CloseView();
                            }
                        });
                    }
                    DovahHub::GameThread::Defer([]() {
                        if (g_viewApi && g_viewApi->IsValid(g_view)) {
                            g_viewApi->ExecuteJavaScript(g_view, "window.dovahhubSetContainer && window.dovahhubSetContainer(null);");
                        }
                    });
                }
                return RE::BSEventNotifyControl::kContinue;
            }
            if (a_event && a_event->menuName == RE::ContainerMenu::MENU_NAME) {
                if (a_event->opening && g_containerTest.load()) {
                    DovahHub::GameThread::Defer([]() { BeginContainerTest(); });
                } else if (!a_event->opening) {
                    // Closed by the game while we stood in for it: close with it. If we closed first, Restore*
                    // already cleared the flag.
                    if (g_containerHidden.exchange(false)) {
                        DovahHub::GameThread::Defer([]() {
                            if (g_isOpen) {
                                logger::info("DovahHub: the game closed its container menu; closing DovahHub too");
                                CloseView();
                            }
                        });
                    }
                    // Always: Escape closes us first (g_isOpen false), then the container; skipping the page here
                    // left it on the container screen for the next open.
                    DovahHub::GameThread::Defer([]() {
                        if (g_viewApi && g_viewApi->IsValid(g_view)) {
                            g_viewApi->ExecuteJavaScript(g_view, "window.dovahhubSetContainer && window.dovahhubSetContainer(null);");
                        }
                    });
                }
                return RE::BSEventNotifyControl::kContinue;
            }
            if (!a_event || a_event->menuName != RE::CraftingMenu::MENU_NAME) {
                return RE::BSEventNotifyControl::kContinue;
            }
            if (a_event->opening) {
                // The improve test takes grindstones and armour workbenches; anything else goes on as before.
                DovahHub::GameThread::Defer([]() {
                    if (BeginImproveTest() || BeginAlchemyScreen() || BeginEnchantTest()) {
                        return;
                    }
                    if (g_craftingTakeover.load()) {
                        DovahHub::GameThread::Defer([]() { BeginCraftingTakeover(); });
                    }
                    if (g_alchemyProbe.load()) {
                        DovahHub::GameThread::Defer([]() { BeginAlchemyProbe(); });
                    }
                });
            } else {
                g_improveHidden = false;
                if (g_improveVisit.exchange(false)) {
                    DovahHub::GameThread::Defer([]() {
                        if (g_viewApi && g_viewApi->IsValid(g_view)) {
                            g_viewApi->ExecuteJavaScript(g_view, "window.dovahhubSetCrafting({\"station\":null,\"recipes\":[]});");
                        }
                        if (g_isOpen) {
                            CloseView();
                        }
                    });
                }
                DovahHub::GameThread::Defer([]() { FinishCraftingTakeover(); });
            }
            return RE::BSEventNotifyControl::kContinue;
        }
    };

    void SendCraftResult(bool ok, const std::string& message)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }
        std::string script = "window.dovahhubCraftResult({\"ok\":";
        script += ok ? "true" : "false";
        script += ",\"message\":";
        script += EscapeJavaScriptString(message);
        script += "});";
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
    }

    void OnWebCraftItem(const char* a_payload)
    {
        // CEF callback thread: copy what we need, act on the game thread.
        const std::string idText = ExtractJsonStringField(a_payload, "id");
        RE::FormID formId = 0;
        const auto [end, error] = std::from_chars(idText.data(), idText.data() + idText.size(), formId, 16);
        if (error != std::errc{} || end != idText.data() + idText.size() || formId == 0) {
            logger::warn("DovahHub: craft request rejected because the payload was malformed");
            return;
        }

        DovahHub::GameThread::Defer([formId]() {
            const auto outcome = CraftRecipe(formId);
            if (!outcome.ok) {
                logger::info("DovahHub: craft {:08X} refused ({})", formId, outcome.message);
            }
            // Refresh on the next task so the change has applied, then say
            // how it went (the refreshed lists arrive first).
            DovahHub::GameThread::Defer([ok = outcome.ok, message = outcome.message]() {
                std::optional<InventoryMap> inventory;
                if (auto* player = RE::PlayerCharacter::GetSingleton()) {
                    inventory.emplace(player->GetInventory());
                }
                const InventoryMap* shared = inventory ? &*inventory : nullptr;
                RefreshCrafting(g_view);
                RefreshInventory(g_view, shared);
                RefreshPlayerName(g_view, shared);
                RefreshLoot(g_view, shared);
                RefreshCharacter(g_view, shared);
                RefreshAlchemy(g_view, shared);
                SendCraftResult(ok, message);
            });
        });
    }

    // The controller for a host whose pages have no gamepad of their own (Magelight): read from
    // XInput itself, since the game's input events needn't reach us while the host holds focus,
    // and pushed to the page at 60 Hz as a standard gamepad.
    namespace XInputFeed
    {
        struct Gamepad
        {
            std::uint16_t buttons;
            std::uint8_t leftTrigger, rightTrigger;
            std::int16_t leftX, leftY, rightX, rightY;
        };
        struct State
        {
            std::uint32_t packet;
            Gamepad pad;
        };
        using GetState = std::uint32_t(__stdcall*)(std::uint32_t, State*);

        GetState Load()
        {
            for (const wchar_t* name : { L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll" }) {
                if (auto* module = LoadLibraryW(name)) {
                    if (auto* fn = reinterpret_cast<GetState>(GetProcAddress(module, "XInputGetState"))) {
                        return fn;
                    }
                }
            }
            return nullptr;
        }
    }

    // DHUB-254: one press of the open chord, whether the game's events or XInput saw it first (PadPress.h). Game thread.
    DovahHub::PadPress::Once g_openChordOnce;

    // DHUB-254: XInput saw the open chord pressed. The game's events may not have carried it (a DovahPad profile that
    // keeps LB keeps it from the game); when they did, g_openChordOnce makes the two one press. On the game thread,
    // through the pump, with the open key's rules.
    void OpenChordReadFromPad(std::uint64_t a_seenMs)
    {
        const auto now = DovahHub::PadChords::XInput::NowMs();
        if (now - a_seenMs > DovahHub::PadPress::kStaleMs) {
            logger::info("DovahHub: controller open combo read from the pad {} ms ago, after a stall; not opened", now - a_seenMs);
            return;
        }
        if (!g_openComboArmed || g_isOpen) {
            return;
        }
        if (auto* ui = RE::UI::GetSingleton(); ui && (ui->GameIsPaused() || ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME))) {
            return;
        }
        if (!g_openChordOnce.Fire(DovahHub::PadPress::Reader::XInput, now)) {
            return;  // the game's events had this press and it already opened
        }
        logger::info("DovahHub: controller open combo pressed (read from the pad; the game's events didn't carry it first)");
        OpenView();
    }

    void StartGamepadFeed()
    {
        DovahHub::PadChords::XInput::Watch(DovahHub::PadChords::XInput::Chord::Hub, &OpenChordReadFromPad);
        DovahHub::PadChords::XInput::Start();
        std::thread([]() {
            const auto getState = XInputFeed::Load();
            if (!getState) {
                logger::warn("DovahHub: XInput unavailable; no controller for the page on this host");
                return;
            }
            const auto axis = [](std::int16_t a_value) { return (std::max)(-1.0f, a_value / 32767.0f); };
            std::string last;
            int quiet = 0;
            std::uint32_t user = 0;
            for (;;) {
                std::this_thread::sleep_for(std::chrono::milliseconds(16));
                if (!g_isOpen || !g_viewApi || !g_viewApi->FeedsGamepad() || !g_viewApi->IsValid(g_view)) {
                    last.clear();
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    continue;
                }
                XInputFeed::State state{};
                if (getState(user, &state) != 0) {
                    // Try the other slots now and then; most people have one pad in slot 0.
                    user = (user + 1) % 4;
                    std::this_thread::sleep_for(std::chrono::milliseconds(250));
                    continue;
                }
                const auto& pad = state.pad;
                const auto script = std::format("window.__dovahhubPad && window.__dovahhubPad({},{:.3f},{:.3f},{:.3f},{:.3f},{:.3f},{:.3f});",
                                                pad.buttons, pad.leftTrigger / 255.0f, pad.rightTrigger / 255.0f,
                                                axis(pad.leftX), axis(pad.leftY), axis(pad.rightX), axis(pad.rightY));
                // Only changes, plus a keepalive so the page knows the pad is still there.
                if (script == last && ++quiet < 30) {
                    continue;
                }
                quiet = 0;
                last = script;
                g_viewApi->PushGamepad(g_view, script.c_str());
            }
        }).detach();
    }

    // DHUB-221: the party card's show or hide key ([CompanionHUD] Key): a press shows or hides the card for the session, and
    // a hold of a second opens Move and size. In normal play only, as the loadouts' keys are, and never with a modifier.
    bool g_partyKeyHoldOpened = false;
    bool HandlePartyCardKey(const RE::ButtonEvent& a_button)
    {
        const auto key = g_settings.companionHudLook.key;
        if (key == 0 || a_button.GetIDCode() != static_cast<std::uint32_t>(key) || g_isOpen || !g_settings.companionHud) return false;
        auto* ui = RE::UI::GetSingleton();
        if (!ui || ui->GameIsPaused() || ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME) || ui->IsMenuOpen(RE::Console::MENU_NAME)) return false;
        const auto held = [](int a_vk) { return (GetAsyncKeyState(a_vk) & 0x8000) != 0; };
        if (held(VK_SHIFT) || held(VK_CONTROL) || held(VK_MENU)) return false;
        // The global INI may overlap this character's binding. Preserve the character's shortcut.
        if (LoadoutsImpl::UsesBareKey(key)) return false;
        if (a_button.IsDown()) {
            g_partyKeyHoldOpened = false;
        } else if (a_button.IsHeld() && a_button.HeldDuration() >= 1.0f && !g_partyKeyHoldOpened) {
            g_partyKeyHoldOpened = true;
            logger::info("DovahHub: party card key held: Move and size");
            OpenView("party-card");
        } else if (a_button.IsUp()) {
            if (!g_partyKeyHoldOpened) CompanionHud::ToggleForSession();
            g_partyKeyHoldOpened = false;
        }
        return true;
    }

    class InputSink final : public RE::BSTEventSink<RE::InputEvent*>
    {
        // The open combo: first control held while the second is pressed, with the open key's rules
        // (not in a game menu or dialogue, not while already open).
        bool _modifierHeld = false;

        void HandleOpenCombo(const RE::ButtonEvent& a_button)
        {
            if (!g_openComboArmed) {
                return;
            }
            const auto code = a_button.GetIDCode();
            if (code == GamepadCodeFor(g_settings.openModifier)) {
                _modifierHeld = a_button.IsPressed();
                return;
            }
            // DHUB-254: XInput holding the first control counts too, for when another mod kept it from the game.
            const bool modifierHeld = _modifierHeld ||
                (DovahHub::PadChords::XInput::Held() & GamepadCodeFor(g_settings.openModifier)) != 0;
            if (code != GamepadCodeFor(g_settings.openButton) || !a_button.IsDown() || !modifierHeld || g_isOpen) {
                return;
            }
            if (auto* ui = RE::UI::GetSingleton();
                ui && (ui->GameIsPaused() || ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME))) {
                return;
            }
            if (!g_openChordOnce.Fire(DovahHub::PadPress::Reader::Game, DovahHub::PadChords::XInput::NowMs())) {
                return;  // XInput had this press and it already opened
            }
            logger::info("DovahHub: controller open combo pressed");
            OpenView();
        }

    public:
        // DHUB-191: the game's input feed calls this; a throw is logged and the input carries on to the game.
        RE::BSEventNotifyControl ProcessEvent(
            RE::InputEvent* const* a_eventList,
            RE::BSTEventSource<RE::InputEvent*>*) override
        {
            return DovahHub::Boundary::Value("the hub's input handler", RE::BSEventNotifyControl::kContinue,
                                             [&]() { return HandleInput(a_eventList); });
        }

        RE::BSEventNotifyControl HandleInput(RE::InputEvent* const* a_eventList)
        {
            if (!a_eventList) {
                return RE::BSEventNotifyControl::kContinue;
            }

            for (auto* event = *a_eventList; event; event = event->next) {
                if (event->eventType != RE::INPUT_EVENT_TYPE::kButton) {
                    continue;
                }

                const auto* button = event->AsButtonEvent();
                if (button && button->GetDevice() == RE::INPUT_DEVICE::kGamepad) {
                    HandleOpenCombo(*button);
                    continue;
                }
                if (button && button->GetDevice() == RE::INPUT_DEVICE::kKeyboard && HandlePartyCardKey(*button)) {
                    continue;
                }
                if (!button || button->GetDevice() != RE::INPUT_DEVICE::kKeyboard ||
                    !button->IsDown()) {
                    continue;
                }

                const auto scanCode = button->GetIDCode();
                if (scanCode == g_openScanCode.load()) {
                    // A bare key means bare: other mods bind chords on the same letter (Chronicle's settings
                    // are Shift+N), so leave the press alone while a modifier is held. Ask Windows rather than
                    // the event list, which is what those mods do, so the two agree.
                    const auto held = [](int a_vk) { return (GetAsyncKeyState(a_vk) & 0x8000) != 0; };
                    if (held(VK_SHIFT) || held(VK_CONTROL) || held(VK_MENU)) {
                        if (!g_isOpen) {
                            logger::info("DovahHub: open key ignored because a modifier is held");
                        }
                        continue;
                    }
                    // The open key is an ordinary letter, so only take it in normal play: not while typing in the
                    // console, reading, trading, in another game menu (all pause) or in dialogue (which doesn't).
                    if (auto* ui = RE::UI::GetSingleton();
                        ui && (ui->GameIsPaused() || ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME))) {
                        if (!g_isOpen) {
                            logger::info("DovahHub: open key ignored because a game menu is open");
                        }
                        continue;
                    }
                    OpenView();
                } else if (scanCode == kEscapeScanCode) {
                    logger::info("DovahHub: Escape/close request");
                    CloseView();
                } else if (!g_isOpen) {
                    // DHUB-91: a loadout's key, or Next loadout, in normal play only (as the open key).
                    if (auto* ui = RE::UI::GetSingleton(); ui && !ui->GameIsPaused() && !ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME) &&
                                                          !ui->IsMenuOpen(RE::Console::MENU_NAME)) {
                        LoadoutsImpl::OnKey(scanCode);
                    }
                }
            }

            return RE::BSEventNotifyControl::kContinue;
        }
    };

    void OnInputLoaded()
    {
        if (g_viewApi) {
            return;
        }

        auto* nativeHost = Host::View::Query();
        CompanionHud::host = nativeHost;
        g_viewApi = DovahHub::Web::Wrap(nativeHost);
        if (g_viewApi) {
            logger::info("DovahHub: UI host {} acquired during kInputLoaded", g_viewApi->Name());
        } else {
            logger::error("DovahHub: no UI host found (install Magelight UI 1.5+ or Prisma UI 1.5+)");
        }
    }

    // The page's console (Ultralight's UI thread): warnings, errors and the page's own "[wf]" lines.
    void OnPageConsole(int a_level, const char* a_message)
    {
        static std::atomic_int lines{ 0 };
        std::string text = a_message ? a_message : "";
        const bool tagged = text.starts_with("[wf]");
        if ((a_level != 1 && a_level != 2 && !tagged) || lines.fetch_add(1) >= 600) {
            return;
        }
        if (text.size() > 500) {
            text.resize(500);
        }
        for (auto& c : text) {
            if (static_cast<unsigned char>(c) < 0x20) {
                c = ' ';
            }
        }
        if (a_level == 2) {
            logger::error("DovahHub: page console: {}", text);
        } else if (a_level == 1) {
            logger::warn("DovahHub: page console: {}", text);
        } else {
            logger::info("DovahHub: page {}", text);
        }
    }

    // DHUB-139: each view's page loads, so a page the host loads again is told apart from its first. Game thread.
    DovahHub::PageLoads::Counter g_pageLoads;

    // Every page load, on both hosts: the first, and each time the host loads the page again (Magelight releases hidden
    // pages when video memory runs short). The page has lost everything sent to it before, so it gets these first-load
    // calls each time, and the open again when DovahHub is open (ReplayOpen).
    void OnDOMReady(Host::View::ViewHandle view)
    {
        logger::info("DovahHub: DOM ready for view {}", view);
        DovahHub::GameThread::Defer([view]() {
            // DHUB-282: a view gone by the next frame gets nothing, and the modules aren't told a page is ready. The host
            // knows a view from when it is made, before its first ready can reach here (DHUB-149), so none is lost.
            if (!g_viewApi || !g_viewApi->IsValid(view)) {
                logger::info("DovahHub: view {} went away before its DOM-ready setup; skipped", view);
                return;
            }
            const bool again = g_pageLoads.Loaded(view);
            if (again) {
                logger::info("{}", DovahHub::PageLoads::AgainLine(view, g_pageLoads.Reloads(), g_isOpen && !g_closePending, g_openScreen));
            }
            // The view starts hidden, so no gamepad polling until the first open. A page loaded again while DovahHub is
            // closed is told so too, and nothing here shows or focuses it.
            if (!g_isOpen && g_viewApi) {
                g_viewApi->ExecuteJavaScript(view, "window.dovahhubClosed && window.dovahhubClosed();");
            }
            if (g_viewApi) {
                const std::string modules = "window.dovahhubSetModules && window.dovahhubSetModules(" + ModuleListJson() + "," +
                                            DovahHub::ModuleHost::PageJson() + ");";
                g_viewApi->ExecuteJavaScript(view, modules.c_str());
                DovahHub::ModuleHost::SetViewReady(true);
            }
            RefreshPlayerName(view);
            // The theme applies before the menu is first shown.
            RefreshSettings(view, "");
            // Meridian recommends (re)configuring input from DOM-ready;
            // native configuration also persists across page reloads.
            ConfigureControllerInput();
            if (again && g_isOpen) {
                ReplayOpen(view);
            }
        });
    }

    void OnHostFocusLost(Host::View::ViewHandle)
    {
        logger::info("DovahHub: the UI host took focus away");
        DovahHub::GameThread::Defer([]() {
            if (g_isOpen && !g_closePending) {
                CloseView();
            }
        });
    }

    void OnWebClose(const char*)
    {
        logger::info("DovahHub: Escape/close request from Meridian page");
        DovahHub::GameThread::Defer([]() { CloseView(); });
    }

    void OnWebPing(const char* a_payload)
    {
        const std::string payload = a_payload ? a_payload : "";
        if (payload == "ping") {
            logger::info("DovahHub: web ping received");
            return;
        }

        logger::warn("DovahHub: unexpected web ping payload ({})",
                     a_payload ? payload : "<null>");
    }

