    // --- Brewing at an alchemy lab through the game's own AlchemyMenu (experimental,
    // [Crafting] AlchemyScreenTest=). The menu stays open with its screen hidden, as for improving;
    // g_improveHidden / g_improveVisit cover any station screen. Picking presses ChooseItem [index]
    // (the index is the game's ingredientEntries order) and the card shows the game's own result
    // (resultPotion, or unknownPotion when effects aren't known). Brew presses CraftButtonPress, so
    // skill, perks, experience and alchemy mods are the game's. ---
    AlchemySubMenu* AlchemyScreenSubMenu(RE::CraftingMenu* a_menu)
    {
        auto* sub = a_menu ? a_menu->GetCraftingSubMenu() : nullptr;
        return sub ? skyrim_cast<AlchemySubMenu*>(sub) : nullptr;
    }

    std::string AlchemyPotionJson(RE::AlchemyItem* a_potion, bool a_known)
    {
        if (!a_potion) {
            return "null";
        }
        const char* name = a_potion->GetName();
        std::string json = "{\"name\":" + EscapeJavaScriptString(name && *name ? name : "Potion");
        json += a_known ? ",\"known\":true" : ",\"known\":false";
        json += a_potion->IsPoison() ? ",\"poison\":true" : "";
        json += ",\"effects\":[";
        bool first = true;
        for (const auto* effect : a_potion->effects) {
            if (!effect || !effect->baseEffect) {
                continue;
            }
            const char* effectName = effect->baseEffect->GetName();
            if (!first) {
                json.push_back(',');
            }
            first = false;
            json += "{\"name\":" + EscapeJavaScriptString(effectName && *effectName ? effectName : "Unknown effect");
            json += ",\"magnitude\":" + FormatRecordValue(effect->GetMagnitude());
            json += ",\"duration\":" + std::to_string(effect->GetDuration()) + '}';
        }
        return json + "]}";
    }

    void SendAlchemyScreenSnapshot(const char* a_why)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }
        auto* ui = RE::UI::GetSingleton();
        const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
        auto* alchemy = AlchemyScreenSubMenu(menu.get());
        if (!alchemy) {
            g_viewApi->ExecuteJavaScript(g_view, "window.dovahhubSetCrafting({\"station\":null,\"recipes\":[]});");
            return;
        }
        const char* stationName = alchemy->furniture ? alchemy->furniture->GetName() : nullptr;
        std::string script = "window.dovahhubSetCrafting({\"station\":{\"name\":";
        script += EscapeJavaScriptString(stationName && *stationName ? stationName : "Alchemy Lab");
        script += ",\"skill\":\"Alchemy\",\"type\":\"alchemy\",\"preview\":";
        script += alchemy->resultPotion ? AlchemyPotionJson(alchemy->resultPotion, true)
                                        : AlchemyPotionJson(alchemy->unknownPotion, false);
        script += ",\"picked\":" + std::to_string(alchemy->selectedIndexes.size());
        script += "},\"recipes\":[";
        std::size_t sent = 0;
        const auto count = alchemy->ingredientEntries.size();
        for (std::uint32_t i = 0; i < count; ++i) {
            const auto& entry = alchemy->ingredientEntries[i];
            auto* data = entry.ingredient;
            auto* ingredient = data && data->object ? data->object->As<RE::IngredientItem>() : nullptr;
            if (!ingredient) {
                continue;
            }
            const char* name = data->GetDisplayName();
            std::string effects;
            std::uint32_t index = 0;
            for (const auto* effect : ingredient->effects) {
                const auto bit = index++;
                if (!effect || !effect->baseEffect || (ingredient->gamedata.knownEffectFlags & (1u << bit)) == 0) {
                    continue;
                }
                const char* effectName = effect->baseEffect->GetName();
                if (!effects.empty()) {
                    effects.push_back(',');
                }
                effects += EscapeJavaScriptString(effectName && *effectName ? effectName : "Unknown effect");
            }
            if (sent++) {
                script.push_back(',');
            }
            script += "{\"id\":" + EscapeJavaScriptString("alc" + std::to_string(i));
            script += ",\"name\":" + EscapeJavaScriptString(name && *name ? name : "Ingredient");
            script += ",\"itemFormId\":" + EscapeJavaScriptString(std::to_string(ingredient->GetFormID()));
            script += ",\"count\":1,\"kind\":\"ingredient\",\"subtype\":\"\"";
            script += ",\"carried\":" + std::to_string((std::max)(data->countDelta, 0));
            script += ",\"value\":" + std::to_string(RE::TESValueForm::GetFormValue(ingredient));
            if (const float weight = ingredient->GetWeight(); weight >= 0.0f) {
                script += ",\"weight\":" + FormatRecordValue(weight);
            }
            script += entry.isSelected ? ",\"picked\":true" : "";
            script += ",\"canMake\":";
            script += entry.isNotGreyed || entry.isSelected ? "true" : "false";
            script += ",\"effects\":[" + effects + "],\"materials\":[]}";
        }
        script += "]});";
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
        logger::info("DovahHub: alchemy screen: snapshot ({}) of {} ingredients, {} picked, preview {}", a_why, sent,
                     alchemy->selectedIndexes.size(), AlchemyPreviewText(alchemy));
    }

    bool BeginAlchemyScreen()
    {
        if (!g_alchemyScreen.load() || !ModuleOn(Module::Crafting) || g_isOpen || g_closePending) {
            return false;
        }
        auto* ui = RE::UI::GetSingleton();
        const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
        auto* alchemy = AlchemyScreenSubMenu(menu.get());
        if (!alchemy) {
            return false;
        }
        if (!HasMenuControl(menu.get(), "ChooseItem") || !HasMenuControl(menu.get(), "CraftButtonPress")) {
            logger::warn("DovahHub: alchemy screen: the alchemy menu lacks ChooseItem or CraftButtonPress; left to the game");
            return false;
        }
        if (!alchemy->selectedIndexes.empty()) {
            logger::info("DovahHub: alchemy screen: the game's menu already has a selection; left to the game");
            return false;
        }
        logger::info("DovahHub: alchemy screen: alchemy lab opened ({} ingredients)", alchemy->ingredientEntries.size());
        g_improveHidden = true;
        g_improveVisit = true;
        if (menu->uiMovie) {
            menu->uiMovie->SetVisible(false);
        }
        OpenView("crafting", [](Host::View::ViewHandle) { SendAlchemyScreenSnapshot("opened"); });
        if (!g_isOpen) {
            logger::warn("DovahHub: alchemy screen: DovahHub did not open over the alchemy menu");
            RestoreImproveMenu();
            if (menu->uiMovie) {
                menu->uiMovie->SetVisible(true);
            }
        }
        return true;
    }

    // Page: {index}. Picks or unpicks an ingredient, as a click in the
    // game's list does; the game greys out what can no longer combine.
    void OnWebAlchemyPick(const char* a_payload)
    {
        const int index = static_cast<int>(ExtractJsonNumberField(a_payload, "index").value_or(-1.0));
        DovahHub::GameThread::Defer([index]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
            auto* alchemy = AlchemyScreenSubMenu(menu.get());
            if (!alchemy || !menu->fxDelegate || !menu->uiMovie || index < 0 ||
                static_cast<std::size_t>(index) >= alchemy->ingredientEntries.size()) {
                return;
            }
            PressMenuControl(menu.get(), "ChooseItem", static_cast<double>(index));
            logger::info("DovahHub: alchemy screen: ChooseItem {} ({}): picked {}", index,
                         AlchemyIngredientName(alchemy, static_cast<std::uint32_t>(index)), AlchemySelectionText(alchemy));
            SendAlchemyScreenSnapshot("pick");
        });
    }

    // Page: {}. Brews what is picked with the game's own craft button.
    void OnWebAlchemyBrew(const char*)
    {
        DovahHub::GameThread::Defer([]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
            auto* alchemy = AlchemyScreenSubMenu(menu.get());
            if (!alchemy || !menu->fxDelegate || !menu->uiMovie) {
                SendCraftResult(false, "The game's alchemy menu isn't there any more.");
                return;
            }
            if (alchemy->selectedIndexes.size() < 2 || (!alchemy->resultPotion && !alchemy->unknownPotion)) {
                SendCraftResult(false, "Pick two or three ingredients that share an effect.");
                return;
            }
            const std::string preview = AlchemyPreviewText(alchemy);
            const std::string brewed = AlchemyPotionName(alchemy);
            std::vector<std::pair<RE::TESBoundObject*, std::int32_t>> before;
            auto* player = RE::PlayerCharacter::GetSingleton();
            for (const auto index : alchemy->selectedIndexes) {
                if (index < alchemy->ingredientEntries.size()) {
                    auto* data = alchemy->ingredientEntries[index].ingredient;
                    if (data && data->object) {
                        before.emplace_back(data->object, static_cast<std::int32_t>(ObjectCountIn(player, data->object)));
                    }
                }
            }
            RE::GFxValue args[1];
            args[0].SetNumber(0.0);
            menu->fxDelegate->Callback(menu->uiMovie.get(), "CraftButtonPress", args, 1);
            const bool askedToConfirm = ui->IsMenuOpen(RE::MessageBoxMenu::MENU_NAME);
            std::string used;
            for (const auto& [object, count] : before) {
                const char* name = object->GetName();
                used += std::format("{}{} {} -> {}", used.empty() ? "" : ", ", name ? name : "?", count, ObjectCountIn(player, object));
            }
            logger::info("DovahHub: alchemy screen: CraftButtonPress for {}: {}{}", preview, used,
                         askedToConfirm ? " -- the game opened a message box (confirmation?)" : "");
            // DHUB-264: brewed only if an ingredient was used: a "No" to the game's question (whichever button that is)
            // or a brew the game refused uses none.
            const auto finish = [brewed, before]() {
                SendAlchemyScreenSnapshot("after brew");
                auto* player = RE::PlayerCharacter::GetSingleton();
                const bool used = before.empty() || (player && std::ranges::any_of(before, [player](const auto& a_held) {
                    return static_cast<std::int32_t>(ObjectCountIn(player, a_held.first)) < a_held.second;
                }));  // none read before: can't tell, as before
                if (!used) {
                    logger::info("DovahHub: alchemy screen: {} not brewed: no ingredient was used", brewed);
                    SendCraftResult(false, Ui("The game didn't make it; nothing was used."));
                    return;
                }
                SendCraftResult(true, Ui("Brewed {0}.", brewed));
            };
            DovahHub::GameThread::Defer([finish]() {
                if (!OfferGameQuestion(finish)) {
                    finish();
                }
            });
        });
    }

    void OnWebSetAlchemyScreen(const char* a_payload)
    {
        const bool on = ExtractJsonBoolField(a_payload, "on", false);
        DovahHub::GameThread::Defer([on]() {
            const bool before = g_settings.alchemyScreen;
            g_settings.alchemyScreen = on;
            g_alchemyScreen.store(on);
            const bool saved = SaveSettings();
            logger::info("{}", DovahHub::SettingsLog::Line("Alchemy screen test", before, on, saved));
            RefreshSettings(g_view, saved ? "alchemyScreenSaved" : "saveFailed");
        });
    }

