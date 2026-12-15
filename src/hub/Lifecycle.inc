    // --- DHUB-192: what happens to each part when a save changes (SaveLifecycle.h). Every step of the four phases is here,
    // grouped by phase; the order numbers reproduce the order these steps always ran in. A part with save state adds
    // its Revert here (tests/save-lifecycle-source.cjs fails otherwise). Before a load and on a new game the page and its
    // caches are cleared on the game thread; the revert, which SKSE may run on another thread, leaves them alone. ---
    void RegisterSaveLifecycle()
    {
        using DovahHub::SaveLifecycle::Phase;
        auto& life = DovahHub::SaveLifecycle::Lifecycle();
        const auto add = [&life](const char* a_part, const char* a_what, Phase a_phase, int a_order, std::function<void()> a_run) {
            if (!life.Add(a_part, a_what, a_phase, a_order, std::move(a_run))) {
                logger::error("DovahHub: save step {} ({}) not added: its place is taken", a_what, a_part);
            }
        };

        // Before a load (kPreLoadGame).
        add("OBody", "OBody preset requests dropped", Phase::PreLoad, 10, []() { ++g_obodyPresetRequest; });
        add("save", "save not ready", Phase::PreLoad, 20, []() { g_saveReady = false; });
        add("save", "save epoch moved on", Phase::PreLoad, 30, []() { ++g_characterGeneration; });
        add("Party card", "hidden before the load", Phase::PreLoad, 34, []() {
            CompanionHud::HideNow();  // off the screen now; the pump may not run again until the load is over
            DovahHub::GameThread::Defer(CompanionHud::Hide);
            CompanionHud::OnLoad();  // DHUB-221: no join order, fight or fall carries over to the next save
        });
        add("self-test", "a run that is on aborted", Phase::PreLoad, 25, []() { DovahHub::SelfTestHost::Abort("a save is loading"); });  // DHUB-262
        add("Now", "snapshot cleared", Phase::PreLoad, 35, []() { NowImpl::Reset(); });
        add("wardrobe", "game outfits back on NPC records", Phase::PreLoad, 40, []() { WardrobeRestoreBaseOutfits(); });  // DHUB-145
        add("item preview", "item 3D let go to the load screen", Phase::PreLoad, 50, []() {  // DHUB-165
            if (g_item3DActive.load()) {
                g_item3DYieldToLoad = true;
                StopNativeItem3D(true);
            }
        });
        add("people", "own person views closed", Phase::PreLoad, 55, []() { CloseOwnViews("a save is loading"); });  // DHUB-228
        add("people", "person preview removed", Phase::PreLoad, 60, []() { RemovePerson(false); });
        add("page", "character caches cleared", Phase::PreLoad, 70, []() { ClearCharacterFileState(); });
        add("MCM", "MCM replies and question watch dropped", Phase::PreLoad, 80, []() { ResetMcm(); });  // DHUB-165
        add("page", "page told the save is changing", Phase::PreLoad, 90, []() { TellPageSaveChanging(); });
        add("Your Story", "story page requests dropped", Phase::PreLoad, 100, []() { ++g_storyUiRequest; });
        add("Your Story", "not ready", Phase::PreLoad, 110, []() { DovahHub::Biography::SetReady(false); });
        add("Together", "not ready", Phase::PreLoad, 120, []() { DovahHub::Together::SetReady(false); });
        add("Scrapbook", "not ready", Phase::PreLoad, 130, []() { DovahHub::Scrapbook::SetReady(false); });
        add("Talk", "not ready", Phase::PreLoad, 140, []() { DovahHub::Talk::SetReady(false); });
        add("Homes", "not ready", Phase::PreLoad, 150, []() { DovahHub::Homes::SetReady(false); });
        // DHUB-213: Damage's numbers cleared, and a save from before the merge has its DovahDamage chunk read from its co-save
        add("Damage", "cleared, and an old save's DovahDamage records kept", Phase::PreLoad, 160, []() { DovahHub::FeatureHost::OnPreLoadGame(); });

        // The co-save revert, before every load and on a new game (any thread).
        add("save", "save not ready", Phase::Revert, 5, []() { g_saveReady = false; });
        add("save", "save epoch moved on", Phase::Revert, 10, []() { ++g_characterGeneration; });
        add("choices", "wardrobe and rank choices emptied", Phase::Revert, 20, []() {
            const std::lock_guard lock{ g_saveChoicesMutex };
            g_saveWardrobe = "{}";
            g_saveRanks.clear();
            g_lastGoodChoices.clear();
        });
        add("OBody", "OBody preset requests dropped", Phase::Revert, 30, []() { ++g_obodyPresetRequest; });
        add("Your Story", "story page requests dropped", Phase::Revert, 50, []() { ++g_storyUiRequest; });
        add("Your Story", "emptied", Phase::Revert, 60, []() { DovahHub::Biography::Revert(); });
        add("track on map", "emptied", Phase::Revert, 70, []() { RevertTrack(); });
        add("Together", "emptied", Phase::Revert, 80, []() { DovahHub::Together::Revert(); });
        add("Scrapbook", "emptied", Phase::Revert, 90, []() { DovahHub::Scrapbook::Revert(); });
        add("Talk", "emptied", Phase::Revert, 100, []() { DovahHub::Talk::Revert(); });
        add("Homes", "emptied", Phase::Revert, 110, []() { DovahHub::Homes::Revert(); });
        add("Library", "book return cancelled", Phase::Revert, 120, []() { g_libraryBookReturn.Cancel(); });
        add("Family", "emptied", Phase::Revert, 130, []() { DovahHub::Family::Revert(); });
        add("player outfits", "emptied", Phase::Revert, 140, []() { DovahHub::PlayerOutfits::Revert(); });
        add("Loadouts", "emptied", Phase::Revert, 150, []() { LoadoutsImpl::Revert(); });
        add("Ledger", "emptied", Phase::Revert, 160, []() { LedgerImpl::Revert(); });
        add("Atlas", "emptied", Phase::Revert, 170, []() { AtlasImpl::Revert(); });
        add("Now", "emptied", Phase::Revert, 180, []() { NowImpl::Reset(); });
        add("remote actions", "stale actions marked for discard", Phase::Revert, 185, []() { RemoteImpl::Revert(); });
        add("Bestiary", "emptied", Phase::Revert, 190, []() {
            const std::lock_guard lock{ g_bestiaryMutex };
            g_bestiary.clear();
            g_recordedDeaths.clear();
            g_bestiaryDropped = 0;
        });
        add("Journey", "emptied", Phase::Revert, 200, []() {
            const std::lock_guard lock{ g_journeyMutex };
            g_journey.clear();
            g_journeyDropped = 0;
        });
        add("add-on library", "emptied", Phase::Revert, 210, []() {
            const std::lock_guard lock{ g_moduleLibraryMutex };
            g_moduleLibrary.clear();
        });
        add("people met", "emptied", Phase::Revert, 220, []() {
            const std::lock_guard lock{ g_seenMutex };
            g_seenPeople.clear();
            g_seenNew = 0;
        });
        add("Damage", "emptied", Phase::Revert, 225, []() { DovahHub::FeatureHost::Revert(); });  // DHUB-213: the fight history (HIST)
        add("OStim encounters", "emptied", Phase::Revert, 230, []() {
            const std::lock_guard lock{ g_encounterMutex };
            g_encounters.clear();
        });

        // After a load (kPostLoadGame). The message handler has set g_saveReady from SKSE's result first.
        add("page", "character caches cleared", Phase::PostLoad, 20, []() { ClearCharacterFileState(); });
        add("Your Story", "ready if the load worked", Phase::PostLoad, 30, []() { DovahHub::Biography::SetReady(g_saveReady.load()); });
        add("Together", "ready if the load worked", Phase::PostLoad, 40, []() { DovahHub::Together::SetReady(g_saveReady.load()); });
        add("Scrapbook", "ready if the load worked", Phase::PostLoad, 50, []() { DovahHub::Scrapbook::SetReady(g_saveReady.load()); });
        add("Talk", "ready if the load worked", Phase::PostLoad, 60, []() { DovahHub::Talk::SetReady(g_saveReady.load()); });
        add("Homes", "ready if the load worked", Phase::PostLoad, 70, []() { DovahHub::Homes::SetReady(g_saveReady.load()); });
        add("Family", "add-ons told of the load", Phase::PostLoad, 80, []() {  // DHUB-79: kMsgFamilyChanged {"reason":"load"}
            if (g_saveReady.load()) DovahHub::Family::OnLoaded();
        });
        add("Journey", "background quests dropped", Phase::PostLoad, 90, []() {
            if (g_saveReady.load()) DovahHub::GameThread::Defer([]() { DovahHub::GameThread::Note("Journey's load check"); DropBackgroundJourneyQuests(); });
        });
        add("Loadouts", "after the load", Phase::PostLoad, 100, []() { if (g_saveReady.load()) LoadoutsImpl::AfterLoad(); });
        add("Ledger", "after the load", Phase::PostLoad, 110, []() { if (g_saveReady.load()) LedgerImpl::AfterLoad(); });
        add("Atlas", "after the load", Phase::PostLoad, 120, []() { if (g_saveReady.load()) AtlasImpl::AfterLoad(); });
        add("web access", "served-folder warning", Phase::PostLoad, 130, []() { ShowServedFolderWarning(); });
        add("MCM", "MCM replies and question watch dropped", Phase::PostLoad, 140, []() { ResetMcm(); });
        add("Loot", "history reset", Phase::PostLoad, 150, []() { ResetLootHistory("save loaded"); });
        add("wardrobe", "this save's outfits put on", Phase::PostLoad, 160, []() { WardrobeOnGameLoad(); });
        add("Museum", "lists reset", Phase::PostLoad, 170, []() { ResetMuseumLists(); });
        add("descriptions", "cache cleared", Phase::PostLoad, 180, []() { ClearDescriptionCache(); });
        add("map", "marker cache cleared", Phase::PostLoad, 190, []() { ClearMapMarkerCache(); });
        add("people", "actor cache cleared", Phase::PostLoad, 200, []() { ClearPeopleActorCache(); });
        add("Damage", "after the load", Phase::PostLoad, 210, []() { DovahHub::FeatureHost::OnPostLoadGame(g_saveReady.load()); });  // DHUB-213

        // A new game (kNewGame). No kPreLoadGame comes before it, so it does that phase's work too.
        add("save", "save epoch moved on", Phase::NewGame, 5, []() { ++g_characterGeneration; });
        add("self-test", "a run that is on aborted", Phase::NewGame, 7, []() { DovahHub::SelfTestHost::Abort("a new game starts"); });  // DHUB-262
        add("save", "save ready", Phase::NewGame, 10, []() { g_saveReady = true; });
        add("wardrobe", "game outfits back on NPC records", Phase::NewGame, 30, []() { WardrobeRestoreBaseOutfits(); });  // DHUB-145
        add("people", "own person views closed", Phase::NewGame, 35, []() { CloseOwnViews("a new game starts"); });  // DHUB-228
        add("page", "character caches cleared", Phase::NewGame, 40, []() { ClearCharacterFileState(); });
        add("Party card", "a new party", Phase::NewGame, 45, []() { CompanionHud::OnLoad(); });  // DHUB-221
        add("page", "page told the save is changing", Phase::NewGame, 50, []() { TellPageSaveChanging(); });
        add("Your Story", "ready", Phase::NewGame, 60, []() { DovahHub::Biography::SetReady(true); });
        add("Together", "ready", Phase::NewGame, 70, []() { DovahHub::Together::SetReady(true); });
        add("Scrapbook", "ready", Phase::NewGame, 80, []() { DovahHub::Scrapbook::SetReady(true); });
        add("Talk", "ready", Phase::NewGame, 90, []() { DovahHub::Talk::SetReady(true); });
        add("Homes", "ready", Phase::NewGame, 100, []() { DovahHub::Homes::SetReady(true); });
        add("Family", "add-ons told of the new game", Phase::NewGame, 110, []() { DovahHub::Family::OnLoaded(); });  // DHUB-79
        add("Loadouts", "after the load", Phase::NewGame, 120, []() { LoadoutsImpl::AfterLoad(); });
        add("Ledger", "after the load", Phase::NewGame, 130, []() { LedgerImpl::AfterLoad(); });
        add("Atlas", "after the load", Phase::NewGame, 140, []() { AtlasImpl::AfterLoad(); });
        add("web access", "served-folder warning", Phase::NewGame, 150, []() { ShowServedFolderWarning(); });
        add("MCM", "MCM replies and question watch dropped", Phase::NewGame, 160, []() { ResetMcm(); });
        add("Loot", "history reset", Phase::NewGame, 170, []() { ResetLootHistory("new game"); });
        add("wardrobe", "this save's outfits put on", Phase::NewGame, 180, []() { WardrobeOnGameLoad(); });
        add("Museum", "lists reset", Phase::NewGame, 190, []() { ResetMuseumLists(); });
        add("descriptions", "cache cleared", Phase::NewGame, 200, []() { ClearDescriptionCache(); });
        add("map", "marker cache cleared", Phase::NewGame, 210, []() { ClearMapMarkerCache(); });
        add("people", "actor cache cleared", Phase::NewGame, 220, []() { ClearPeopleActorCache(); });
        add("Damage", "new game", Phase::NewGame, 230, []() { DovahHub::FeatureHost::OnNewGame(); });  // DHUB-213

        logger::info("DovahHub: save lifecycle: {} steps (before a load {}, revert {}, after a load {}, new game {})", life.Size(),
                     life.Plan(Phase::PreLoad).size(), life.Plan(Phase::Revert).size(), life.Plan(Phase::PostLoad).size(),
                     life.Plan(Phase::NewGame).size());
    }

    // Runs one phase; a step that threw was logged by Boundary, and the count is logged here.
    void RunSavePhase(DovahHub::SaveLifecycle::Phase a_phase)
    {
        const int failed = DovahHub::SaveLifecycle::Lifecycle().Run(a_phase);
        if (failed > 0) {
            logger::error("DovahHub: {}: {} step(s) failed and were skipped", DovahHub::SaveLifecycle::PhaseName(a_phase), failed);
        }
    }
