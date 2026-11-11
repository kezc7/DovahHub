    // --- Crafting takeover. When the vanilla CraftingMenu opens at a kCreateObject station with
    // the setting on, the station is remembered and the menu closed with CraftingMenu::QuitMenu
    // (same as Tab, so the player gets up); then we open on the Crafting tab. Improving,
    // enchanting and alchemy stations are never touched. ---
    void BeginCraftingTakeover()
    {
        if (!g_craftingTakeover.load() || !ModuleOn(Module::Crafting) || g_isOpen || g_closePending) {
            return;
        }
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            logger::warn("DovahHub: crafting menu left vanilla because the Meridian view is invalid");
            return;
        }

        RE::TESFurniture* furniture = nullptr;
        if (auto* ui = RE::UI::GetSingleton()) {
            if (const auto menu = ui->GetMenu<RE::CraftingMenu>()) {
                if (auto* subMenu = menu->GetCraftingSubMenu()) {
                    furniture = subMenu->furniture;
                }
            }
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        const RE::ObjectRefHandle refHandle = player ? player->GetOccupiedFurniture() : RE::ObjectRefHandle{};
        const auto ref = refHandle.get();
        if (!furniture && ref) {
            if (auto* base = ref->GetBaseObject()) {
                furniture = base->As<RE::TESFurniture>();
            }
        }
        if (!furniture) {
            logger::warn("DovahHub: crafting menu left vanilla because its station was not found");
            return;
        }

        const auto benchType = furniture->workBenchData.benchType.get();
        if (benchType != RE::TESFurniture::WorkBenchData::BenchType::kCreateObject) {
            logger::info("DovahHub: crafting menu left vanilla (bench type {})", static_cast<std::uint32_t>(benchType));
            return;
        }
        // Only the station kinds ticked in Settings.
        {
            const std::string_view kind = CraftStationType(furniture);
            const auto at = std::ranges::find(kTakeoverKinds, kind);
            const auto bit = at == kTakeoverKinds.end() ? 1u << 4 : 1u << static_cast<std::uint32_t>(at - kTakeoverKinds.begin());
            if (!(g_takeoverStationMask.load() & bit)) {
                logger::info("DovahHub: crafting menu left vanilla ({} stations are unticked in Settings)", kind);
                return;
            }
        }

        CraftStation station;
        station.furniture = furniture;
        station.ref = refHandle;
        station.skill = furniture->workBenchData.usesSkill.get();
        const char* name = ref ? ref->GetDisplayFullName() : nullptr;
        if (!name || name[0] == '\0') {
            name = furniture->GetName();
        }
        station.name = name && name[0] ? name : "Crafting station";

        logger::info("DovahHub: crafting station {} taken over (bench type {}, skill {})", station.name,
                     static_cast<std::uint32_t>(benchType),
                     IsCraftSkill(station.skill) ? SkillName(station.skill) : "none");
        g_craftStation = std::move(station);
        g_craftTakeoverPending = true;

        DovahHub::GameThread::Defer([]() {
            RE::CraftingMenu::QuitMenu();
            logger::info("DovahHub: vanilla crafting menu quit requested");
        });
    }

    void FinishCraftingTakeover()
    {
        if (!g_craftTakeoverPending) {
            return;
        }
        g_craftTakeoverPending = false;
        logger::info("DovahHub: vanilla crafting menu closed; opening DovahHub");
        OpenView("crafting", [](Host::View::ViewHandle a_view) { RefreshCrafting(a_view); });
        if (!g_isOpen) {
            logger::warn("DovahHub: crafting takeover ended because DovahHub could not open");
            g_craftStation.reset();
        }
    }

    // --- Alchemy takeover test. With [Crafting] AlchemyProbe=true, at an alchemy station it
    // reports the station, the open sub-menu type, the menu's callback names (never called) and
    // its ingredient/selection/result state, then hides the game's alchemy screen and opens over
    // it without quitting; CloseView shows it again.
    // Pick test: it also presses the menu's own ChooseItem control (what SkyUI's crafting screen
    // calls on a click) on two ingredients sharing an effect, reads back the selection and potion
    // preview, then presses ChooseItem again to unselect. Nothing is brewed. ---
    using AlchemySubMenu = RE::CraftingSubMenus::CraftingSubMenus::AlchemyMenu;

    bool HasMenuControl(const RE::CraftingMenu* menu, std::string_view name)
    {
        if (!menu || !menu->fxDelegate) {
            return false;
        }
        for (const auto& callback : menu->fxDelegate->callbacks) {
            if (name == callback.first.c_str()) {
                return true;
            }
        }
        return false;
    }

    // Press a menu control the way its Flash screen does. GameDelegate.call sends (name,
    // responseID, ...args) to FxDelegate::Callback, so an unknown response ID (0) goes first and
    // any reply is dropped.
    void PressMenuControl(RE::CraftingMenu* menu, const char* name, double argument)
    {
        RE::GFxValue args[2];
        args[0].SetNumber(0.0);
        args[1].SetNumber(argument);
        menu->fxDelegate->Callback(menu->uiMovie.get(), name, args, 2);
    }

    std::string AlchemyIngredientName(AlchemySubMenu* alchemy, std::uint32_t index)
    {
        if (index >= alchemy->ingredientEntries.size()) {
            return "(out of range)";
        }
        auto* entry = alchemy->ingredientEntries[index].ingredient;
        const char* name = entry ? entry->GetDisplayName() : nullptr;
        return name && name[0] ? name : "(unnamed)";
    }

    std::string AlchemySelectionText(AlchemySubMenu* alchemy)
    {
        if (alchemy->selectedIndexes.empty()) {
            return "none";
        }
        std::string text;
        for (const auto index : alchemy->selectedIndexes) {
            if (!text.empty()) {
                text += ", ";
            }
            text += std::to_string(index) + " " + AlchemyIngredientName(alchemy, index);
        }
        return text;
    }

    // The potion the picked ingredients make, by the game's own name: what the player is told.
    std::string AlchemyPotionName(AlchemySubMenu* alchemy)
    {
        RE::AlchemyItem* potion = alchemy->resultPotion ? alchemy->resultPotion : alchemy->unknownPotion;
        if (!potion) {
            return "none";
        }
        const char* name = potion->GetName();
        const std::string potionName = name && name[0] ? name : "(unnamed)";
        return alchemy->resultPotion ? potionName : Ui("(unknown effects) {0}", potionName);
    }

    // For the log: the name with each effect's magnitude and duration.
    std::string AlchemyPreviewText(AlchemySubMenu* alchemy)
    {
        RE::AlchemyItem* potion = alchemy->resultPotion ? alchemy->resultPotion : alchemy->unknownPotion;
        if (!potion) {
            return "none";
        }
        const std::string text = AlchemyPotionName(alchemy);
        std::string effects;
        for (const auto* effect : potion->effects) {
            if (effect && effect->baseEffect) {
                const char* effectName = effect->baseEffect->GetName();
                if (!effects.empty()) {
                    effects += ", ";
                }
                effects += std::string(effectName && effectName[0] ? effectName : "?") + " " +
                           FormatRecordValue(effect->GetMagnitude()) + " for " + std::to_string(effect->GetDuration()) + "s";
            }
        }
        return text + (effects.empty() ? "" : " [" + effects + "]");
    }

    // Two ingredient entries whose ingredients share a magic effect.
    std::optional<std::pair<std::uint32_t, std::uint32_t>> FindSharedEffectPair(AlchemySubMenu* alchemy)
    {
        const auto count = (std::min)(alchemy->ingredientEntries.size(), 300u);
        const auto ingredientAt = [&](std::uint32_t i) -> RE::IngredientItem* {
            auto* entry = alchemy->ingredientEntries[i].ingredient;
            return entry && entry->object ? entry->object->As<RE::IngredientItem>() : nullptr;
        };
        for (std::uint32_t i = 0; i < count; ++i) {
            auto* first = ingredientAt(i);
            if (!first) {
                continue;
            }
            for (std::uint32_t j = i + 1; j < count; ++j) {
                auto* second = ingredientAt(j);
                if (!second) {
                    continue;
                }
                for (const auto* a : first->effects) {
                    for (const auto* b : second->effects) {
                        if (a && b && a->baseEffect && a->baseEffect == b->baseEffect) {
                            return std::make_pair(i, j);
                        }
                    }
                }
            }
        }
        return std::nullopt;
    }

    void RunAlchemyPickTest(RE::CraftingMenu* menu)
    {
        auto* subMenu = menu ? menu->GetCraftingSubMenu() : nullptr;
        auto* alchemy = subMenu ? skyrim_cast<AlchemySubMenu*>(subMenu) : nullptr;
        if (!alchemy || !menu->uiMovie || !HasMenuControl(menu, "ChooseItem")) {
            logger::info("DovahHub: alchemy pick test: not run (no game alchemy menu, screen or ChooseItem control)");
            return;
        }
        if (!alchemy->selectedIndexes.empty()) {
            logger::info("DovahHub: alchemy pick test: not run, the game menu already has a selection ({})", AlchemySelectionText(alchemy));
            return;
        }
        const auto pair = FindSharedEffectPair(alchemy);
        if (!pair) {
            logger::info("DovahHub: alchemy pick test: not run, no two carried ingredients share an effect");
            return;
        }
        const auto [first, second] = *pair;
        logger::info("DovahHub: alchemy pick test: choosing entry {} ({}) then {} ({})", first, AlchemyIngredientName(alchemy, first),
                     second, AlchemyIngredientName(alchemy, second));

        PressMenuControl(menu, "ChooseItem", first);
        const bool firstMatches = alchemy->selectedIndexes.size() == 1 && *alchemy->selectedIndexes.begin() == first;
        logger::info("DovahHub: alchemy pick test: after ChooseItem {} the game has selected: {} -- {}", first, AlchemySelectionText(alchemy),
                     firstMatches ? "the index is the game's own entry order" : "MISMATCH: the index is not the entry order");

        PressMenuControl(menu, "ChooseItem", second);
        logger::info("DovahHub: alchemy pick test: after ChooseItem {} the game has selected: {}", second, AlchemySelectionText(alchemy));
        logger::info("DovahHub: alchemy pick test: the game's potion preview: {}", AlchemyPreviewText(alchemy));

        // Unselect in reverse; pressing a chosen ingredient again toggles it off.
        PressMenuControl(menu, "ChooseItem", second);
        PressMenuControl(menu, "ChooseItem", first);
        logger::info("DovahHub: alchemy pick test: after choosing both again the game has selected: {} (nothing was brewed)",
                     AlchemySelectionText(alchemy));
    }

    void BeginAlchemyProbe()
    {
        if (!g_alchemyProbe.load() || !ModuleOn(Module::Crafting) || g_isOpen || g_closePending) {
            return;
        }
        auto* ui = RE::UI::GetSingleton();
        const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
        auto* subMenu = menu ? menu->GetCraftingSubMenu() : nullptr;
        RE::TESFurniture* furniture = subMenu ? subMenu->furniture : nullptr;
        auto* player = RE::PlayerCharacter::GetSingleton();
        const RE::ObjectRefHandle refHandle = player ? player->GetOccupiedFurniture() : RE::ObjectRefHandle{};
        const auto ref = refHandle.get();
        if (!furniture && ref) {
            if (auto* base = ref->GetBaseObject()) {
                furniture = base->As<RE::TESFurniture>();
            }
        }
        if (!menu || !furniture) {
            logger::info("DovahHub: station probe: crafting menu or station not found; nothing done");
            return;
        }
        using BenchType = RE::TESFurniture::WorkBenchData::BenchType;
        const auto benchType = furniture->workBenchData.benchType.get();
        // The same read-only test at the grindstone, armour workbench and arcane enchanter as well as
        // the alchemy lab. Make-things stations belong to the takeover.
        const bool alchemyBench = benchType == BenchType::kAlchemy || benchType == BenchType::kAlchemyExperiment;
        const bool smithingBench = benchType == BenchType::kSmithingWeapon || benchType == BenchType::kSmithingArmor;
        const bool enchantingBench = benchType == BenchType::kEnchanting || benchType == BenchType::kEnchantingExperiment;
        if (!alchemyBench && !smithingBench && !enchantingBench) {
            return;
        }

        const char* name = ref ? ref->GetDisplayFullName() : nullptr;
        if (!name || name[0] == '\0') {
            name = furniture->GetName();
        }
        logger::info("DovahHub: station probe: station {} (bench type {})", name && name[0] ? name : "unnamed",
                     static_cast<std::uint32_t>(benchType));

        auto* alchemy = subMenu && alchemyBench ? skyrim_cast<RE::CraftingSubMenus::CraftingSubMenus::AlchemyMenu*>(subMenu) : nullptr;
        auto* smithing = subMenu && smithingBench ? skyrim_cast<RE::CraftingSubMenus::SmithingMenu*>(subMenu) : nullptr;
        auto* enchanting = subMenu && enchantingBench ? skyrim_cast<RE::CraftingSubMenus::EnchantConstructMenu*>(subMenu) : nullptr;
        const char* expected = alchemyBench ? "AlchemyMenu" : smithingBench ? "SmithingMenu" : "EnchantConstructMenu";
        logger::info("DovahHub: station probe: sub-menu is {}{}", (alchemy || smithing || enchanting) ? "the game's " : subMenu ? "NOT the game's " : "missing",
                     subMenu ? std::string(expected) + ((alchemy || smithing || enchanting) ? "" : " (a replacer?)") : std::string());

        if (menu->fxDelegate) {
            std::size_t count = 0;
            for (const auto& callback : menu->fxDelegate->callbacks) {
                logger::info("DovahHub: station probe: callback \"{}\"", callback.first.c_str());
                ++count;
            }
            logger::info("DovahHub: station probe: {} callbacks listed (none called)", count);
        } else {
            logger::info("DovahHub: station probe: the menu has no callback table");
        }

        // Read-only looks at each sub-menu's own lists.
        if (alchemy) {
            logger::info("DovahHub: station probe: {} ingredient entries, {} selected, result potion {}",
                         alchemy->ingredientEntries.size(), alchemy->selectedIndexes.size(),
                         alchemy->resultPotion ? "set" : "not set");
        }
        if (smithing) {
            logger::info("DovahHub: station probe: {} improvable entries, current index {}, smithing form type {}",
                         smithing->recipes.size(), smithing->currentIndex, static_cast<std::uint32_t>(smithing->smithingType));
        }
        if (enchanting) {
            logger::info("DovahHub: station probe: {} list entries, category {}, {} effects chosen, {} enchantments allowed, item {}, soul gem {}",
                         enchanting->listEntries.size(), enchanting->currentCategory.underlying(),
                         enchanting->selected.effects.size(), enchanting->selected.numEnchantmentsAllowed,
                         enchanting->selected.item ? "chosen" : "none", enchanting->selected.soulGem ? "chosen" : "none");
        }

        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            logger::warn("DovahHub: station probe: DovahHub's view is invalid; the game menu is left as it is");
            return;
        }

        g_alchemyProbeHidden = true;
        DovahHub::GameThread::Defer([alchemyBench]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
            if (menu && menu->uiMovie) {
                menu->uiMovie->SetVisible(false);
                logger::info("DovahHub: station probe: game menu screen hidden");
                // Pick test, on the UI thread like the menu's own Flash calls.
                if (alchemyBench) {
                    RunAlchemyPickTest(menu.get());
                }
            }
        });

        logger::info("DovahHub: station probe: opening DovahHub over the open game menu");
        OpenView();
        if (!g_isOpen) {
            logger::warn("DovahHub: station probe: DovahHub did not open over the game menu");
            RestoreAlchemyProbeMenu();
        }
    }

