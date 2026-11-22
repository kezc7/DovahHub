    // --- Enchanting and disenchanting through the game's own EnchantConstructMenu (experimental,
    // [Crafting] EnchantTest=). Entries are its listEntries in the game's order; filter flags give
    // the shelf (to enchant, to disenchant, known enchantments, soul gems). A click presses
    // ChooseItem [index]; naming uses RenameItem; Enchant / Disenchant presses CraftButtonPress and
    // the game's question is answered on the page. Strength goes through the game's own slider
    // controls (OnWebEnchantStrength). ---
    using EnchantSubMenu = RE::CraftingSubMenus::EnchantConstructMenu;

    EnchantSubMenu* EnchantScreenSubMenu(RE::CraftingMenu* a_menu)
    {
        auto* sub = a_menu ? a_menu->GetCraftingSubMenu() : nullptr;
        return sub ? skyrim_cast<EnchantSubMenu*>(sub) : nullptr;
    }

    // "item" (to enchant), "disenchant", "effect" (a known enchantment) or
    // "soulgem", from an entry's filter flags.
    const char* EnchantEntryKind(std::uint32_t a_flags)
    {
        if (a_flags & 0x40u) {
            return "soulgem";
        }
        if (a_flags & (0x10u | 0x20u)) {
            return "effect";
        }
        if (a_flags & (0x2u | 0x8u)) {
            return "disenchant";
        }
        if (a_flags & (0x1u | 0x4u)) {
            return "item";
        }
        return "other";
    }

    bool g_enchantLogged = false;

    void SendEnchantSnapshot(const char* a_why)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }
        auto* ui = RE::UI::GetSingleton();
        const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
        auto* enchant = EnchantScreenSubMenu(menu.get());
        if (!enchant) {
            g_viewApi->ExecuteJavaScript(g_view, "window.dovahhubSetCrafting({\"station\":null,\"recipes\":[]});");
            return;
        }
        const char* stationName = enchant->furniture ? enchant->furniture->GetName() : nullptr;
        const auto& selected = enchant->selected;
        const auto entryName = [](RE::CraftingSubMenus::EnchantConstructMenu::CategoryListEntry* a_entry) -> std::string {
            const char* name = a_entry ? a_entry->GetName() : nullptr;
            return name && *name ? name : std::string();
        };
        std::string script = "window.dovahhubSetCrafting({\"station\":{\"name\":";
        script += EscapeJavaScriptString(stationName && *stationName ? stationName : "Arcane Enchanter");
        script += ",\"skill\":\"Enchanting\",\"type\":\"enchant\",\"enchant\":{\"item\":";
        script += EscapeJavaScriptString(entryName(selected.item.get()));
        script += ",\"soulGem\":" + EscapeJavaScriptString(entryName(selected.soulGem.get()));
        script += ",\"name\":" + EscapeJavaScriptString(enchant->customName.c_str() ? enchant->customName.c_str() : "");
        script += ",\"allowed\":" + std::to_string(selected.numEnchantmentsAllowed);
        script += ",\"effects\":[";
        bool firstEffect = true;
        for (const auto& effect : selected.effects) {
            if (!effect) {
                continue;
            }
            if (!firstEffect) {
                script.push_back(',');
            }
            firstEffect = false;
            script += "{\"name\":" + EscapeJavaScriptString(entryName(effect.get()));
            script += ",\"magnitude\":" + FormatRecordValue(effect->magnitude);
            script += ",\"max\":" + FormatRecordValue(effect->maxMagnitude) + '}';
        }
        script += "]}},\"recipes\":[";
        std::size_t sent = 0;
        for (std::uint32_t i = 0; i < enchant->listEntries.size(); ++i) {
            auto* entry = enchant->listEntries[i].get();
            const std::string name = entryName(entry);
            if (!entry || name.empty()) {
                continue;
            }
            const auto flags = entry->filterFlag.underlying();
            const char* kind = EnchantEntryKind(flags);
            if (sent++) {
                script.push_back(',');
            }
            script += "{\"id\":" + EscapeJavaScriptString("enc" + std::to_string(i));
            script += ",\"name\":" + EscapeJavaScriptString(name);
            script += ",\"count\":1,\"kind\":\"other\",\"subtype\":\"\",\"value\":0";
            script += ",\"enchantKind\":" + EscapeJavaScriptString(kind);
            script += ",\"weaponSide\":";
            script += (flags & (0x1u | 0x2u | 0x10u)) ? "true" : "false";
            if (std::string_view(kind) == "effect") {
                auto* effect = static_cast<RE::CraftingSubMenus::EnchantConstructMenu::EnchantmentEntry*>(entry);
                script += ",\"magnitude\":" + FormatRecordValue(effect->magnitude);
                script += ",\"max\":" + FormatRecordValue(effect->maxMagnitude);
            }
            script += entry->selected ? ",\"picked\":true" : "";
            script += ",\"canMake\":";
            script += entry->enabled || entry->selected ? "true" : "false";
            script += ",\"effects\":[],\"materials\":[]}";
        }
        script += "]});";
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
        if (!g_enchantLogged) {
            g_enchantLogged = true;
            logger::info("DovahHub: enchanting test: item card {{{}}}; button {{{}}}", GfxMembersText(enchant->itemInfo),
                         GfxMembersText(enchant->buttonText));
        }
        logger::info("DovahHub: enchanting test: snapshot ({}) of {} entries; item '{}', soul gem '{}', {} effect(s), {} allowed, name '{}'",
                     a_why, sent, entryName(selected.item.get()), entryName(selected.soulGem.get()), selected.effects.size(),
                     selected.numEnchantmentsAllowed, enchant->customName.c_str() ? enchant->customName.c_str() : "");
    }

    bool BeginEnchantTest()
    {
        if (!g_enchantTest.load() || !ModuleOn(Module::Crafting) || g_isOpen || g_closePending) {
            return false;
        }
        auto* ui = RE::UI::GetSingleton();
        const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
        auto* enchant = EnchantScreenSubMenu(menu.get());
        if (!enchant) {
            return false;
        }
        if (!HasMenuControl(menu.get(), "ChooseItem") || !HasMenuControl(menu.get(), "CraftButtonPress")) {
            logger::warn("DovahHub: enchanting test: the enchanting menu lacks ChooseItem or CraftButtonPress; left to the game");
            return false;
        }
        logger::info("DovahHub: enchanting test: arcane enchanter opened ({} entries)", enchant->listEntries.size());
        g_improveHidden = true;
        g_improveVisit = true;
        g_enchantLogged = false;
        if (menu->uiMovie) {
            menu->uiMovie->SetVisible(false);
        }
        OpenView("crafting", [](Host::View::ViewHandle) { SendEnchantSnapshot("opened"); });
        if (!g_isOpen) {
            logger::warn("DovahHub: enchanting test: DovahHub did not open over the enchanting menu");
            RestoreImproveMenu();
            if (menu->uiMovie) {
                menu->uiMovie->SetVisible(true);
            }
        }
        return true;
    }

    // Page: {index}. Picks or unpicks an entry, as a click in the game's list.
    void OnWebEnchantPick(const char* a_payload)
    {
        const int index = static_cast<int>(ExtractJsonNumberField(a_payload, "index").value_or(-1.0));
        DovahHub::GameThread::Defer([index]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
            auto* enchant = EnchantScreenSubMenu(menu.get());
            if (!enchant || !menu->fxDelegate || !menu->uiMovie || index < 0 ||
                static_cast<std::size_t>(index) >= enchant->listEntries.size()) {
                return;
            }
            // The game's disenchant answer destroys the highlighted entry (listEntries[highlightIndex]),
            // so a disenchant pick goes the way the game's screen does it: the Disenchant category
            // (SetSelectedCategory [0]), the highlight (SetSelectedItem [index]), then ChooseItem.
            if (auto* picked = enchant->listEntries[index].get();
                picked && std::string_view(EnchantEntryKind(picked->filterFlag.underlying())) == "disenchant") {
                if (enchant->currentCategory.underlying() != 0) {
                    PressMenuControl(menu.get(), "SetSelectedCategory", 0.0);
                }
                PressMenuControl(menu.get(), "SetSelectedItem", static_cast<double>(index));
                logger::info("DovahHub: enchanting test: disenchant pick: category {}, highlight {}",
                             enchant->currentCategory.underlying(), enchant->highlightIndex);
            }
            PressMenuControl(menu.get(), "ChooseItem", static_cast<double>(index));
            // DHUB-165: the game's answer can change the list (a disenchant destroys its entry): look again.
            auto* entry = static_cast<std::size_t>(index) < enchant->listEntries.size() ? enchant->listEntries[index].get() : nullptr;
            logger::info("DovahHub: enchanting test: ChooseItem {} ({}, flags {:X}) -> selected {}", index,
                         entry && entry->GetName() ? entry->GetName() : "?", entry ? entry->filterFlag.underlying() : 0u,
                         entry && entry->selected ? "yes" : "no");
            // Picking an enchantment opens the game's strength slider (ShowSlider in the hidden screen);
            // accept its value as confirming the slider does: SliderClose [accepted, value].
            if (entry && entry->selected && (entry->filterFlag.underlying() & (0x10u | 0x20u)) &&
                enchant->sliderEnchantmentIndex >= 0) {
                auto* effect = static_cast<RE::CraftingSubMenus::EnchantConstructMenu::EnchantmentEntry*>(entry);
                RE::GFxValue args[3];
                args[0].SetNumber(0.0);
                args[1].SetBoolean(true);
                args[2].SetNumber(effect->magnitude);
                menu->fxDelegate->Callback(menu->uiMovie.get(), "SliderClose", args, 3);
                logger::info("DovahHub: enchanting test: strength slider accepted at {} (max {}), slider entry {}",
                             effect->magnitude, effect->maxMagnitude, enchant->sliderEnchantmentIndex);
            }
            if (OfferGameQuestion([]() { SendEnchantSnapshot("after question"); })) {
                return;
            }
            SendEnchantSnapshot("pick");
        });
    }

    // Page: {value, name}. Sets a picked enchantment's strength. Its slider closed when it was
    // picked, so reopen it as a click would (ChooseItem twice: unpick, pick) and only once the game
    // shows a slider (sliderEnchantmentIndex >= 0) move and confirm it: CalculateCharge [value],
    // then SliderClose [true, value].
    void OnWebEnchantStrength(const char* a_payload)
    {
        const double value = ExtractJsonNumberField(a_payload, "value").value_or(-1.0);
        const std::string name = ExtractJsonStringField(a_payload, "name");
        DovahHub::GameThread::Defer([value, name]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
            auto* enchant = EnchantScreenSubMenu(menu.get());
            if (!enchant || !menu->fxDelegate || !menu->uiMovie || !(value > 0.0)) {
                return;
            }
            // The picked enchantment by name (the first one if no name), and
            // where it sits in the game's list.
            RE::CraftingSubMenus::EnchantConstructMenu::EnchantmentEntry* target = nullptr;
            for (const auto& effect : enchant->selected.effects) {
                const char* effectName = effect ? effect->GetName() : nullptr;
                if (effect && (!target || (effectName && name == effectName))) {
                    target = effect.get();
                    if (name.empty() || (effectName && name == effectName)) {
                        break;
                    }
                }
            }
            int listIndex = -1;
            for (std::uint32_t i = 0; target && i < enchant->listEntries.size(); ++i) {
                if (enchant->listEntries[i].get() == target) {
                    listIndex = static_cast<int>(i);
                    break;
                }
            }
            if (listIndex < 0) {
                logger::warn("DovahHub: enchanting test: strength {} for '{}' ignored, no such picked enchantment", value, name);
                SendEnchantSnapshot("strength");
                return;
            }
            PressMenuControl(menu.get(), "ChooseItem", static_cast<double>(listIndex));
            PressMenuControl(menu.get(), "ChooseItem", static_cast<double>(listIndex));
            // DHUB-165: the list may have changed under the two presses.
            auto* entry = static_cast<std::size_t>(listIndex) < enchant->listEntries.size() ? enchant->listEntries[listIndex].get() : nullptr;
            if (!entry || !entry->selected || enchant->sliderEnchantmentIndex < 0) {
                logger::warn("DovahHub: enchanting test: re-picking '{}' did not open the game's slider (picked {}, slider entry {}); default strength kept",
                             name, entry && entry->selected ? "yes" : "no", enchant->sliderEnchantmentIndex);
                SendEnchantSnapshot("strength");
                return;
            }
            const double clamped = (std::min)(value, static_cast<double>(enchant->sliderMaxMagnitude > 0.0f ? enchant->sliderMaxMagnitude : value));
            PressMenuControl(menu.get(), "CalculateCharge", clamped);
            RE::GFxValue args[3];
            args[0].SetNumber(0.0);
            args[1].SetBoolean(true);
            args[2].SetNumber(clamped);
            menu->fxDelegate->Callback(menu->uiMovie.get(), "SliderClose", args, 3);
            logger::info("DovahHub: enchanting test: strength of '{}' set to {} (asked {}, slider max {}, slider entry {}, list {})",
                         name, clamped, value, enchant->sliderMaxMagnitude, enchant->sliderEnchantmentIndex, listIndex);
            SendEnchantSnapshot("strength");
        });
    }

    // Page: {name}. Names the item being made, with the menu's own rename.
    void OnWebEnchantRename(const char* a_payload)
    {
        std::string name = ExtractJsonStringField(a_payload, "name");
        if (name.size() > 64) {
            name.resize(64);
        }
        DovahHub::GameThread::Defer([name]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
            auto* enchant = EnchantScreenSubMenu(menu.get());
            if (!enchant || !enchant->craftItemPreview || name.empty()) {
                return;
            }
            enchant->RenameItem(name.c_str());
            logger::info("DovahHub: enchanting test: item named '{}'", name);
            SendEnchantSnapshot("rename");
        });
    }

    // Page: {}. When the item card is in naming mode (the game called EditItemName), close it as
    // the card does and answer EndItemRename with the page's name or the game's default. True when
    // it answered.
    bool AnswerEnchantNaming(RE::CraftingMenu* a_menu, EnchantSubMenu* a_enchant)
    {
        if (!a_menu || !a_enchant || !a_menu->fxDelegate || !a_menu->uiMovie || !a_enchant->itemInfo.IsObject()) {
            return false;
        }
        RE::GFxValue naming;
        const bool editing =
            (a_enchant->itemInfo.GetMember("_bEditNameMode", &naming) && naming.IsBool() && naming.GetBool()) ||
            (a_enchant->itemInfo.GetMember("bEditNameMode", &naming) && naming.IsBool() && naming.GetBool());
        if (!editing) {
            return false;
        }
        const char* typed = a_enchant->customName.c_str();
        const std::string name = typed ? typed : "";
        a_enchant->itemInfo.Invoke("EndEditName");
        RE::GFxValue args[3];
        args[0].SetNumber(0.0);
        args[1].SetBoolean(!name.empty());
        args[2].SetString(name.c_str());
        a_menu->fxDelegate->Callback(a_menu->uiMovie.get(), "EndItemRename", args, 3);
        logger::info("DovahHub: enchanting test: the game asked for a name; answered EndItemRename [{}, '{}']", !name.empty(), name);
        return true;
    }

    // The menu's bCanCraft, as its craft button checks it (onCraftButtonPress only calls
    // CraftButtonPress when bCanCraft). Read from the shared CraftingSubMenu's craftingMenu.
    std::optional<bool> CraftMenuCanCraft(RE::CraftingSubMenus::CraftingSubMenu* a_sub)
    {
        RE::GFxValue value;
        if (a_sub && a_sub->craftingMenu.IsObject() && a_sub->craftingMenu.GetMember("bCanCraft", &value) && value.IsBool()) {
            return value.GetBool();
        }
        if (a_sub && a_sub->craftingMenu.IsObject() && a_sub->craftingMenu.Invoke("__get__bCanCraft", &value) && value.IsBool()) {
            return value.GetBool();
        }
        return std::nullopt;
    }

    std::string EnchantStateText(EnchantSubMenu* a_enchant)
    {
        const auto canCraft = CraftMenuCanCraft(a_enchant);
        return std::format("can craft {}, slider shown {}, slider entry {}, cost {}, charge {}, preview {}, button {{{}}}, item card {{{}}}",
                           canCraft ? (*canCraft ? "true" : "false") : "unknown", a_enchant->sliderShown,
                           a_enchant->sliderEnchantmentIndex, a_enchant->enchantmentCost, a_enchant->chargeAmount,
                           a_enchant->craftItemPreview ? "yes" : "no", GfxMembersText(a_enchant->buttonText),
                           GfxMembersText(a_enchant->itemInfo));
    }

    // Page: {}. Enchant (or disenchant) with the game's own craft button. A slider still shown is
    // confirmed first, bCanCraft is respected, the game's state is logged before and after, and
    // its question is looked for once the menu has settled.
    void OnWebEnchantCraft(const char*)
    {
        DovahHub::GameThread::Defer([]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
            auto* enchant = EnchantScreenSubMenu(menu.get());
            if (!enchant || !menu->fxDelegate || !menu->uiMovie) {
                SendCraftResult(false, "The game's enchanting menu isn't there any more.");
                return;
            }
            logger::info("DovahHub: enchanting test: before craft: {}", EnchantStateText(enchant));
            if (enchant->sliderShown && enchant->sliderEnchantmentIndex >= 0) {
                const auto index = static_cast<std::uint32_t>(enchant->sliderEnchantmentIndex);
                double magnitude = enchant->sliderMaxMagnitude;
                if (index < enchant->listEntries.size() && enchant->listEntries[index]) {
                    magnitude = static_cast<RE::CraftingSubMenus::EnchantConstructMenu::EnchantmentEntry*>(enchant->listEntries[index].get())->magnitude;
                }
                RE::GFxValue args[3];
                args[0].SetNumber(0.0);
                args[1].SetBoolean(true);
                args[2].SetNumber(magnitude);
                menu->fxDelegate->Callback(menu->uiMovie.get(), "SliderClose", args, 3);
                logger::info("DovahHub: enchanting test: the game still showed its slider; confirmed at {} first", magnitude);
            }
            if (const auto canCraft = CraftMenuCanCraft(enchant); canCraft && !*canCraft) {
                logger::info("DovahHub: enchanting test: the menu's bCanCraft is false; not pressed");
                SendCraftResult(false, "The game won't enchant this yet: pick an item, an enchantment and a soul gem.");
                SendEnchantSnapshot("can't craft");
                return;
            }
            // SkyUI's enchanting screen crafts from the game's own input, not CraftButtonPress (that
            // listener is commented out in CraftingMenu.as): the craft key reaches the submenu as the
            // XButton user event. So refresh the submenu's interface (EnchantConstructMenu::UpdateInterface)
            // and send the key the way the menu receives it (ProcessUserEvent); CraftButtonPress is only a
            // fallback. The craft key does nothing while currentCategory is Disenchant, so the Items
            // category is chosen first, as clicking it would.
            if (enchant->currentCategory.underlying() == 0) {
                PressMenuControl(menu.get(), "SetSelectedCategory", 2.0);
                logger::info("DovahHub: enchanting test: category was Disenchant; now {}", enchant->currentCategory.underlying());
            }
            enchant->UpdateInterface();
            logger::info("DovahHub: enchanting test: after UpdateInterface: {}", EnchantStateText(enchant));
            bool handled = false;
            if (auto* events = RE::UserEvents::GetSingleton()) {
                RE::BSFixedString control = events->xButton;
                handled = enchant->ProcessUserEvent(&control);
            }
            logger::info("DovahHub: enchanting test: craft key (XButton) {}", handled ? "handled by the menu" : "not handled");
            if (!handled) {
                RE::GFxValue args[1];
                args[0].SetNumber(0.0);
                menu->fxDelegate->Callback(menu->uiMovie.get(), "CraftButtonPress", args, 1);
                logger::info("DovahHub: enchanting test: CraftButtonPress");
            }
            // Making an enchanted item is a handshake: the press makes the game call EditItemName (the
            // "name your item" box) and it waits for EndItemRename [useNewName, newName] when naming ends.
            // With the menu hidden that box would sit open forever, so when the card is in naming mode it
            // is closed as the card does and answered with the page's name or the game's default.
            if (!AnswerEnchantNaming(menu.get(), enchant)) {
                logger::info("DovahHub: enchanting test: no naming box straight after the press");
            }
            g_containerSettleAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(300);
            const auto finish = []() {
                auto* ui = RE::UI::GetSingleton();
                const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
                // Making or destroying an item clears the menu's picks.
                bool crafted = true;
                if (auto* enchant = EnchantScreenSubMenu(menu.get())) {
                    crafted = !enchant->selected.item;
                    logger::info("DovahHub: enchanting test: after craft: {}; item '{}', {} effect(s)", EnchantStateText(enchant),
                                 enchant->selected.item && enchant->selected.item->GetName() ? enchant->selected.item->GetName() : "",
                                 enchant->selected.effects.size());
                }
                SendEnchantSnapshot("after craft");
                SendCraftResult(crafted, crafted ? "Done." : "The game didn't make it; nothing was used.");
            };
            RunWhenContainerSettled([finish]() {
                // The name box may open a frame after the press.
                auto* ui = RE::UI::GetSingleton();
                const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
                if (AnswerEnchantNaming(menu.get(), EnchantScreenSubMenu(menu.get()))) {
                    g_containerSettleAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(300);
                    RunWhenContainerSettled([finish]() {
                        if (!OfferGameQuestion(finish)) {
                            finish();
                        }
                    });
                    return;
                }
                if (!OfferGameQuestion(finish)) {
                    finish();
                }
            });
        });
    }

    void OnWebSetEnchantTest(const char* a_payload)
    {
        const bool on = ExtractJsonBoolField(a_payload, "on", false);
        DovahHub::GameThread::Defer([on]() {
            const bool before = g_settings.enchantTest;
            g_settings.enchantTest = on;
            g_enchantTest.store(on);
            const bool saved = SaveSettings();
            logger::info("{}", DovahHub::SettingsLog::Line("Enchanting test", before, on, saved));
            RefreshSettings(g_view, saved ? "enchantTestSaved" : "saveFailed");
        });
    }

