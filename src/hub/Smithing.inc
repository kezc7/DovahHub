    // --- Improving at a grindstone or armour workbench through the game's own SmithingMenu
    // (experimental, [Crafting] ImproveTest=). The menu stays open with its screen hidden; we show
    // the station screen with the menu's entries in the game's order. Improving presses the menu's
    // own controls (ChooseItem [index], which fills its item card and decides bCanCraft, then
    // CraftButtonPress), so skill, perks, materials and quality names are the game's. Every field
    // the game shows for an entry is logged. ---
    void SendCraftResult(bool ok, const std::string& message);  // below

    // --- The game's questions. A station button can make the game ask first ("Enchant this
    // item?"), but its message box would be hidden behind us. Instead the question (body text and
    // button labels from MessageBoxMenu::GetCurrentMessageBoxData) is shown on the page and
    // answered the way the box would. a_followUp (UI thread) refreshes the station afterwards. ---
    std::function<void()> g_questionFollowUp;
    // DHUB-264: the button the page chose for the last question the game asked (0 is the box's first, "Yes" in the
    // game's own Yes/No boxes), or -1 when the answer was ignored. Game thread; read by a follow-up.
    int g_lastQuestionAnswer = -1;

    bool OfferGameQuestion(std::function<void()> a_followUp)
    {
        auto* data = RE::MessageBoxMenu::GetCurrentMessageBoxData();
        if (!data || !g_viewApi || !g_viewApi->IsValid(g_view)) {
            return false;
        }
        const char* body = data->bodyText.c_str();
        std::string script = "window.dovahhubGameQuestion && window.dovahhubGameQuestion({\"text\":";
        script += EscapeJavaScriptString(body ? body : "");
        script += ",\"buttons\":[";
        std::string labels;
        for (std::uint32_t i = 0; i < data->buttonText.size(); ++i) {
            const char* label = data->buttonText[i].c_str();
            if (i) {
                script.push_back(',');
                labels += " | ";
            }
            script += EscapeJavaScriptString(label && *label ? label : (i == 0 ? "Yes" : "No"));
            labels += label ? label : "?";
        }
        script += "]});";
        g_questionFollowUp = std::move(a_followUp);
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
        logger::info("DovahHub: the game asks \"{}\" [{}]; shown on the page", body ? body : "", labels);
        return true;
    }

    // Page: {index} of the button chosen.
    void OnWebAnswerGameQuestion(const char* a_payload)
    {
        const int index = static_cast<int>(ExtractJsonNumberField(a_payload, "index").value_or(-1.0));
        DovahHub::GameThread::Defer([index]() {
            auto followUp = std::move(g_questionFollowUp);
            g_questionFollowUp = nullptr;
            g_lastQuestionAnswer = -1;
            auto* data = RE::MessageBoxMenu::GetCurrentMessageBoxData();
            if (!data || index < 0 || static_cast<std::uint32_t>(index) >= data->buttonText.size()) {
                logger::warn("DovahHub: game question answer {} ignored (no question, or no such button)", index);
            } else {
                // Copied: answering destroys the question.
                const char* text = data->buttonText[index].c_str();
                const std::string label = text ? text : "?";
                g_lastQuestionAnswer = index;
                // Pressed the way the box itself does: its SWF's ClickCallback calls GameDelegate
                // "buttonPress" [index] and the game's handler does the rest. CommonLib's SelectOption skipped
                // part of that (disenchanting never happened), so it's only a fallback.
                auto* ui = RE::UI::GetSingleton();
                const auto box = ui ? ui->GetMenu(RE::MessageBoxMenu::MENU_NAME) : RE::GPtr<RE::IMenu>{};
                if (box && box->fxDelegate && box->uiMovie) {
                    // [response slot, index], as every GameDelegate call reaches the game (PressMenuControl).
                    RE::GFxValue args[2];
                    args[0].SetNumber(0.0);
                    args[1].SetNumber(static_cast<double>(index));
                    box->fxDelegate->Callback(box->uiMovie.get(), "buttonPress", args, 2);
                    logger::info("DovahHub: answered the game's question with button {} ({}) through its buttonPress", index, label);
                } else {
                    logger::info("DovahHub: answering the game's question with button {} ({}) (no message box menu; SelectOption)", index, label);
                    RE::MessageBoxMenu::SelectOption(index);
                }
            }
            if (followUp) {
                // On a later UI task, so the game's callback has run.
                DovahHub::GameThread::Defer(std::move(followUp));
            }
        });
    }


    using SmithingSubMenu = RE::CraftingSubMenus::SmithingMenu;

    SmithingSubMenu* ImproveSubMenu(RE::CraftingMenu* a_menu)
    {
        auto* sub = a_menu ? a_menu->GetCraftingSubMenu() : nullptr;
        return sub ? skyrim_cast<SmithingSubMenu*>(sub) : nullptr;
    }

    std::string GfxMemberText(const RE::GFxValue& a_object, const char* a_member)
    {
        RE::GFxValue value;
        if (!a_object.IsObject() || !a_object.GetMember(a_member, &value)) {
            return {};
        }
        if (value.IsString()) {
            return value.GetString() ? value.GetString() : "";
        }
        if (value.IsNumber()) {
            return FormatRecordValue(static_cast<float>(value.GetNumber()));
        }
        if (value.IsBool()) {
            return value.GetBool() ? "true" : "false";
        }
        return {};
    }

    // One log line of an object's plain members (strings, numbers, bools).
    std::string GfxMembersText(const RE::GFxValue& a_object)
    {
        std::string text;
        if (!a_object.IsObject()) {
            return a_object.IsString() && a_object.GetString() ? a_object.GetString() : "(not an object)";
        }
        a_object.VisitMembers([&](const char* a_name, const RE::GFxValue& a_value) {
            std::string value;
            if (a_value.IsString()) {
                value = a_value.GetString() ? a_value.GetString() : "";
            } else if (a_value.IsNumber()) {
                value = FormatRecordValue(static_cast<float>(a_value.GetNumber()));
            } else if (a_value.IsBool()) {
                value = a_value.GetBool() ? "true" : "false";
            } else {
                return;
            }
            if (!text.empty()) {
                text += ", ";
            }
            text += std::string(a_name ? a_name : "?") + "=" + value;
        });
        return text;
    }

    bool ImproveCanCraft(SmithingSubMenu* a_smithing)
    {
        RE::GFxValue value;
        if (a_smithing->craftingMenu.IsObject() && a_smithing->craftingMenu.GetMember("bCanCraft", &value) && value.IsBool()) {
            return value.GetBool();
        }
        if (a_smithing->craftingMenu.IsObject() && a_smithing->craftingMenu.Invoke("__get__bCanCraft", &value) && value.IsBool()) {
            return value.GetBool();
        }
        return false;
    }

    // The item an improve entry is for. SmithingItemEntry::item is typed TESForm* in CommonLib but
    // doesn't point at a form (reading it crashed), so it's never read. The entry's tempering
    // recipe names the item instead (BGSConstructibleObject::createdItem, CNAM).
    RE::TESBoundObject* ImproveItemObject(const SmithingSubMenu::SmithingItemEntry& a_entry)
    {
        auto* cobj = a_entry.constructibleObject;
        auto* created = cobj ? cobj->createdItem : nullptr;
        return created ? created->As<RE::TESBoundObject>() : nullptr;
    }

    std::string ImproveEntryName(SmithingSubMenu* a_smithing, std::uint32_t a_index)
    {
        RE::GFxValue entry;
        if (a_smithing->entryList.IsArray() && a_index < a_smithing->entryList.GetArraySize() &&
            a_smithing->entryList.GetElement(a_index, &entry)) {
            if (auto text = GfxMemberText(entry, "text"); !text.empty()) {
                return text;
            }
        }
        if (auto* item = a_index < a_smithing->recipes.size() ? ImproveItemObject(a_smithing->recipes[a_index]) : nullptr) {
            const char* name = item->GetName();
            return name && name[0] ? name : "the item";
        }
        return "the item";
    }

    bool g_improveLogged = false;  // the first entry's fields, once per visit

    void SendImproveSnapshotUnguarded(const char* a_why);

    // A C++ exception escaping a game task ends the game, so here it only leaves the list empty
    // and is logged.
    void SendImproveSnapshot(const char* a_why)
    {
        try {
            SendImproveSnapshotUnguarded(a_why);
        } catch (const std::exception& e) {
            logger::error("DovahHub: improve test: snapshot ({}) failed: {}", a_why, e.what());
        } catch (...) {
            logger::error("DovahHub: improve test: snapshot ({}) failed", a_why);
        }
    }

    void SendImproveSnapshotUnguarded(const char* a_why)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }
        auto* ui = RE::UI::GetSingleton();
        const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
        auto* smithing = ImproveSubMenu(menu.get());
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!smithing || !player) {
            g_viewApi->ExecuteJavaScript(g_view, "window.dovahhubSetCrafting({\"station\":null,\"recipes\":[]});");
            return;
        }
        const char* stationName = smithing->furnitureRef ? smithing->furnitureRef->GetDisplayFullName() : nullptr;
        if ((!stationName || !*stationName) && smithing->furniture) {
            stationName = smithing->furniture->GetName();
        }
        const auto museum = BuildMuseumStates();
        std::string script = "window.dovahhubSetCrafting({\"station\":{\"name\":";
        script += EscapeJavaScriptString(stationName && *stationName ? stationName : "Workbench");
        script += ",\"skill\":\"Smithing\",\"type\":\"improve\"},\"recipes\":[";
        const auto count = smithing->recipes.size();
        std::size_t sent = 0;
        bool statMissingLogged = false;
        std::size_t gameDisabled = 0;
        for (std::uint32_t i = 0; i < count; ++i) {
            const auto& recipe = smithing->recipes[i];
            auto* item = ImproveItemObject(recipe);
            if (!item) {
                continue;
            }
            const std::string name = ImproveEntryName(smithing, i);
            std::string materials;
            bool canMake = true;
            // DHUB-265: a material listed twice is counted once against all it needs; no list, no materials read.
            if (auto* cobj = recipe.constructibleObject; cobj && cobj->requiredItems.containerObjects) {
                std::map<RE::FormID, std::int32_t> totalNeeded;
                for (std::uint32_t m = 0; m < cobj->requiredItems.numContainerObjects; ++m) {
                    const auto* entry = cobj->requiredItems.containerObjects[m];
                    if (!entry || !entry->obj) {
                        continue;
                    }
                    const std::int32_t needed = std::abs(entry->count);
                    const std::int32_t have = CraftMaterialCount(player, entry->obj);
                    if (have < (totalNeeded[entry->obj->GetFormID()] += needed)) {
                        canMake = false;
                    }
                    const char* materialName = entry->obj->GetName();
                    if (!materials.empty()) {
                        materials.push_back(',');
                    }
                    materials += "{\"name\":" + EscapeJavaScriptString(materialName && materialName[0] ? materialName : "Unknown item");
                    materials += ",\"needed\":" + std::to_string(needed);
                    materials += ",\"have\":" + std::to_string(have) + '}';
                }
                // The improve recipe's own conditions (perks such as Daedric
                // Smithing for daedric gear).
                if (canMake && cobj->conditions.head && !cobj->conditions.IsTrue(player, player)) {
                    canMake = false;
                }
            }
            if (!g_improveLogged && i == 0) {
                g_improveLogged = true;
                RE::GFxValue entry;
                const bool haveEntry = smithing->entryList.IsArray() && smithing->entryList.GetElement(0, &entry);
                logger::info("DovahHub: improve test: entry 0 '{}' item {:08X}, list entry {{{}}}; unk08 {:X} unk18 {} unk1C {} unk20 {} unk24 {} bytes {} {} {}",
                             name, item->GetFormID(), haveEntry ? GfxMembersText(entry) : std::string("missing"),
                             recipe.unk08, recipe.unk18, recipe.unk1C, recipe.unk20, recipe.unk24,
                             static_cast<int>(recipe.unk28), static_cast<int>(recipe.unk29), static_cast<int>(recipe.unk2A));
            }
            if (sent++) {
                script.push_back(',');
            }
            script += "{\"id\":" + EscapeJavaScriptString("imp" + std::to_string(i));
            script += ",\"name\":" + EscapeJavaScriptString(name);
            script += ",\"itemFormId\":" + EscapeJavaScriptString(std::to_string(item->GetFormID()));
            script += ",\"count\":1";
            script += ",\"kind\":" + EscapeJavaScriptString(CraftKind(item));
            script += ",\"museum\":" + MuseumStateJson(museum, item->GetFormID());
            script += ",\"subtype\":" + EscapeJavaScriptString(ItemSubtype(item));
            script += ",\"value\":" + std::to_string(RE::TESValueForm::GetFormValue(item));
            if (const float weight = item->GetWeight(); weight >= 0.0f) {
                script += ",\"weight\":" + FormatRecordValue(weight);
            }
            if (const auto* armor = item->As<RE::TESObjectARMO>()) {
                script += ",\"armorClass\":";
                script += armor->IsHeavyArmor() ? "\"heavy\"" : armor->IsLightArmor() ? "\"light\"" : "\"clothing\"";
            }
            // Damage / armour as the game's list entry shows it (with tempering, perks and skill).
            {
                RE::GFxValue listEntry;
                if (smithing->entryList.IsArray() && i < smithing->entryList.GetArraySize() &&
                    smithing->entryList.GetElement(i, &listEntry) && listEntry.IsObject()) {
                    const char* statMember = item->IsWeapon() ? "damage" : item->IsArmor() ? "armor" : nullptr;
                    RE::GFxValue stat;
                    if (statMember && listEntry.GetMember(statMember, &stat) && stat.IsNumber() && std::isfinite(stat.GetNumber())) {
                        script += std::string(",\"") + statMember + "\":" + FormatRecordValue(static_cast<float>(stat.GetNumber()));
                    } else if (statMember && !statMissingLogged) {
                        statMissingLogged = true;
                        logger::info("DovahHub: improve test: '{}' has no {} member; list entry {{{}}}", name, statMember, GfxMembersText(listEntry));
                    }
                }
            }
            // The game's own verdict too: the entry's enabled member is what the menu greys out by, so
            // items already at their best or out of reach sink and grey like the game's.
            {
                RE::GFxValue listEntry;
                RE::GFxValue enabled;
                if (smithing->entryList.IsArray() && i < smithing->entryList.GetArraySize() &&
                    smithing->entryList.GetElement(i, &listEntry) && listEntry.IsObject() &&
                    listEntry.GetMember("enabled", &enabled) && enabled.IsBool() && !enabled.GetBool()) {
                    canMake = false;
                    ++gameDisabled;
                }
            }
            script += ",\"canMake\":";
            script += canMake ? "true" : "false";
            script += ",\"materials\":[" + materials + "]}";
        }
        script += "]});";
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
        logger::info("DovahHub: improve test: snapshot ({}) of {} entries, {} sent, {} greyed by the game", a_why, count, sent, gameDisabled);
    }

    void RestoreImproveMenu()
    {
        if (!g_improveHidden.exchange(false)) {
            return;
        }
        DovahHub::GameThread::Defer([]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
            if (!menu) {
                return;
            }
            if (menu->fxDelegate && menu->uiMovie && HasMenuControl(menu.get(), "CloseMenu")) {
                RE::GFxValue args[1];
                args[0].SetNumber(0.0);
                menu->fxDelegate->Callback(menu->uiMovie.get(), "CloseMenu", args, 1);
                logger::info("DovahHub: improve test: closed the game's smithing menu");
            } else {
                RE::CraftingMenu::QuitMenu();
                logger::info("DovahHub: improve test: asked the game's smithing menu to quit");
            }
        });
    }

    // From the crafting menu sink: true when the improve test took this visit.
    bool BeginImproveTest()
    {
        if (!g_improveTest.load() || !ModuleOn(Module::Crafting) || g_isOpen || g_closePending) {
            return false;
        }
        auto* ui = RE::UI::GetSingleton();
        const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
        auto* smithing = ImproveSubMenu(menu.get());
        if (!smithing || !smithing->furniture) {
            return false;
        }
        using BenchType = RE::TESFurniture::WorkBenchData::BenchType;
        const auto benchType = smithing->furniture->workBenchData.benchType.get();
        if (benchType != BenchType::kSmithingWeapon && benchType != BenchType::kSmithingArmor) {
            return false;
        }
        if (!HasMenuControl(menu.get(), "ChooseItem") || !HasMenuControl(menu.get(), "CraftButtonPress")) {
            logger::warn("DovahHub: improve test: the smithing menu lacks ChooseItem or CraftButtonPress; left to the game");
            return false;
        }
        logger::info("DovahHub: improve test: {} opened ({} entries, bench type {})",
                     smithing->furniture->GetName() ? smithing->furniture->GetName() : "station", smithing->recipes.size(),
                     static_cast<std::uint32_t>(benchType));
        g_improveHidden = true;
        g_improveVisit = true;
        g_improveLogged = false;
        if (menu->uiMovie) {
            menu->uiMovie->SetVisible(false);
        }
        OpenView("crafting", [](Host::View::ViewHandle) { SendImproveSnapshot("opened"); });
        if (!g_isOpen) {
            logger::warn("DovahHub: improve test: DovahHub did not open over the smithing menu");
            RestoreImproveMenu();
            if (menu->uiMovie) {
                menu->uiMovie->SetVisible(true);
            }
        }
        return true;
    }

    // Page: {index}. Highlights the entry as the game's list does, checks
    // the game will allow it, then presses the craft button.
    void OnWebImproveItem(const char* a_payload)
    {
        const int pageIndex = static_cast<int>(ExtractJsonNumberField(a_payload, "index").value_or(-1.0));
        const std::string wanted = ExtractJsonStringField(a_payload, "name");
        RunWhenContainerSettled([pageIndex, wanted]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
            auto* smithing = ImproveSubMenu(menu.get());
            if (!smithing || !menu->fxDelegate || !menu->uiMovie) {
                SendCraftResult(false, "The game's smithing menu isn't there any more.");
                return;
            }
            // The game rebuilds its list a moment after an improve (the improved piece splits off its
            // stack), so the page's index can be one off. Find the entry by name (which carries the
            // quality, "(Flawless)"): the page's index first, else the nearest entry with that name.
            const auto count = static_cast<int>(smithing->recipes.size());
            int index = -1;
            if (wanted.empty()) {
                index = pageIndex;
            } else {
                for (int distance = 0; index < 0 && distance < count; ++distance) {
                    for (const int candidate : { pageIndex - distance, pageIndex + distance }) {
                        if (candidate >= 0 && candidate < count &&
                            ImproveEntryName(smithing, static_cast<std::uint32_t>(candidate)) == wanted) {
                            index = candidate;
                            break;
                        }
                    }
                }
            }
            if (index < 0 || index >= count) {
                logger::warn("DovahHub: improve test: '{}' (page index {}) is not in the game's list now", wanted, pageIndex);
                SendCraftResult(false, Ui("{0} isn't in the game's list now.", wanted.empty() ? std::string("That item") : wanted));
                SendImproveSnapshot("item moved");
                return;
            }
            if (index != pageIndex) {
                logger::info("DovahHub: improve test: '{}' moved from {} to {} in the game's list", wanted, pageIndex, index);
            }
            // The game's own greying (the entry's enabled member) is final:
            // its craft flag can still read true for an item at its best.
            {
                RE::GFxValue listEntry;
                RE::GFxValue enabled;
                if (smithing->entryList.IsArray() && static_cast<std::uint32_t>(index) < smithing->entryList.GetArraySize() &&
                    smithing->entryList.GetElement(static_cast<std::uint32_t>(index), &listEntry) && listEntry.IsObject() &&
                    listEntry.GetMember("enabled", &enabled) && enabled.IsBool() && !enabled.GetBool()) {
                    const std::string greyed = ImproveEntryName(smithing, static_cast<std::uint32_t>(index));
                    logger::info("DovahHub: improve test: '{}' is greyed in the game's list; not pressed", greyed);
                    SendCraftResult(false, Ui("The game won't improve {0} any further.", greyed));
                    SendImproveSnapshot("greyed");
                    return;
                }
            }
            const std::string before = ImproveEntryName(smithing, static_cast<std::uint32_t>(index));
            PressMenuControl(menu.get(), "ChooseItem", static_cast<double>(index));
            const bool canCraft = ImproveCanCraft(smithing);
            const std::string requirements = smithing->additionalDescription.IsString() && smithing->additionalDescription.GetString()
                ? smithing->additionalDescription.GetString() : GfxMembersText(smithing->additionalDescription);
            logger::info("DovahHub: improve test: ChooseItem {} '{}': current index {}, can craft {}; item card {{{}}}; requirements \"{}\"; button {{{}}}",
                         index, before, smithing->currentIndex, canCraft, GfxMembersText(smithing->itemInfo), requirements,
                         GfxMembersText(smithing->buttonText));
            if (!canCraft) {
                SendCraftResult(false, Ui("The game won't improve {0} now.", before));
                return;
            }
            RE::GFxValue args[1];
            args[0].SetNumber(0.0);
            menu->fxDelegate->Callback(menu->uiMovie.get(), "CraftButtonPress", args, 1);
            g_containerSettleAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(400);
            const bool askedToConfirm = ui->IsMenuOpen(RE::MessageBoxMenu::MENU_NAME);
            logger::info("DovahHub: improve test: CraftButtonPress on '{}'{}", before,
                         askedToConfirm ? " -- the game opened a message box (confirmation?)" : "");
            // DHUB-264: a_asked, the game asked a question first: anything but its first button ("Yes") improved nothing.
            const auto finish = [index, before](bool a_asked) {
                if (a_asked && g_lastQuestionAnswer != 0) {
                    logger::info("DovahHub: improve test: '{}' not improved: the game's question was answered {}", before, g_lastQuestionAnswer);
                    SendImproveSnapshot("cancelled");
                    SendCraftResult(false, Ui("The game won't improve {0} now.", before));
                    return;
                }
                auto* ui = RE::UI::GetSingleton();
                const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
                auto* smithing = ImproveSubMenu(menu.get());
                const std::string after = smithing && static_cast<std::size_t>(index) < smithing->recipes.size()
                    ? ImproveEntryName(smithing, static_cast<std::uint32_t>(index)) : std::string();
                logger::info("DovahHub: improve test: after: '{}' -> '{}'", before, after);
                SendImproveSnapshot("after improve");
                // Again once the game has rebuilt its list.
                DovahHub::GameThread::After(std::chrono::milliseconds(700), []() { SendImproveSnapshot("after rebuild"); });  // DHUB-193
                SendCraftResult(true, after.empty() || after == before
                    ? Ui("Improved {0}.", before) : Ui("{0} is now {1}.", before, after));
            };
            RunWhenContainerSettled([finish]() {
                if (!OfferGameQuestion([finish]() { finish(true); })) {
                    finish(false);
                }
            });
        });
    }

    void OnWebSetImproveTest(const char* a_payload)
    {
        const bool on = ExtractJsonBoolField(a_payload, "on", false);
        DovahHub::GameThread::Defer([on]() {
            const bool before = g_settings.improveTest;
            g_settings.improveTest = on;
            g_improveTest.store(on);
            const bool saved = SaveSettings();
            logger::info("{}", DovahHub::SettingsLog::Line("Improve test", before, on, saved));
            RefreshSettings(g_view, saved ? "improveTestSaved" : "saveFailed");
        });
    }

