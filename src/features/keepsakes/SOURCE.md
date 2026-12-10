# Where this code comes from

DHUB-217 (merge cut 4, MERGE-DESIGN.md section 9 row 4 and P2-K1 to P2-K10): the Keepsakes feature is DovahHub
Keepsakes' code, copied from the DovahHub Keepsakes repository at commit 35d1ccb (0.1.32-beta) by commit b4446ba, then
ported into DovahHub. Same author; DovahHub's licence and its Modding and Linking Exceptions (EXCEPTIONS.md) cover it.
Its third-party notices (MinHook, stb, its fonts) are in DovahHub's THIRD_PARTY_NOTICES.txt; NOTICES.md here is the
original.

Where its parts went: the plugin's code is `src/features/keepsakes`, its core (no game types) the static library
`keepsakes-core` (`src/features/keepsakes/core`), its data folder (poster spots and the posters' fonts)
`src/features/keepsakes/data`, its page `web/modules/keepsakes`, its plugin's YAML `esp/DovahHubKeepsakes`, its
Papyrus source `papyrus`, its tools `tools/keepsakes` and its tests `tests/keepsakes` (target `dhub-keepsakes-tests`,
`node --test tests/keepsakes/page`, and `python -m unittest discover -s tests/keepsakes/<source, esp, localization>`).

What the port changed, against 35d1ccb:
- No plugin of its own: `main.cpp`, `pch.h` and the pinned headers are gone (`Plugin.h` keeps the rest of the pch).
  `Feature.cpp` registers its parts at kPostLoad and starts them at kDataLoaded when `Keepsakes=true` is under
  `[Features]` in DovahHub.ini (off by default, and no row on Settings > Features: the player's decision), and
  DovahHub's save lifecycle (`src/FeatureHost.cpp`) calls its load, new-game and save steps.
- Its co-save records are records in DovahHub's co-save (`WYFR`). `src/FeatureHost.cpp` reads an older save's `DKSK`
  chunk out of the .skse file once (`src/CosaveFile.h`) and takes it only when the save has none of Keepsakes' records
  in `WYFR`, and never while the old DovahHubKeepsakes.dll is loaded (it reads its own chunk). `Saves.cpp` reads every
  record, then finishes the load; while Keepsakes is off it saves only what that load read, and its revert leaves the
  world alone unless the feature was started.
- The settings file is `DovahHub-Keepsakes.ini` beside DovahHub.ini, copied once from DovahHubKeepsakes.ini.
- One game-thread pump, DovahHub's (`src/api/DovahGameThread.h`): Keepsakes installs none. Its sleeping poll threads
  (bounties, letters, notice, poster walls, placing) and its waits (`gamethread::After`, the self-test's start) are
  beats of DovahHub's one timer (`src/Timer.h`). Its four picture jobs keep their own short threads, as before.
- `DovahHubKeepsakes_RequestApi` is exported from DovahHub.dll and answers nothing while the feature is off; the
  `DovahHubKeepsakes_API.h` loader looks in DovahHubKeepsakes.dll, then DovahHub.dll.
- DovahHub's API, Heraldry's and Damage's are reached in-process (`DovahHub_RequestApi`, `DovahHeraldry_RequestApi`,
  `DovahDamage_RequestApi`); DovahHub's story events are a call from `ModuleHost::Dispatch` (`letters::StoryEvent`),
  and Heraldry's finished textures a callback (`Feature::OnTextureReady`). The "DovahHeraldry" listener stays for a
  player still on the old DovahHeraldry.dll.
- The DDS and image code is shared with Heraldry (`src/features/shared/texture`, the library `texture-shared`); the
  `keepsakes::texture` names point at it.
- DovahHubKeepsakes.esp keeps its name, form IDs, quest and script (`Scripts/DKS_GuestQuest.pex`).
- CommonLibSSE-NG 8b032fa instead of b93280e: `shaderProperty` for the geometry's effect property (`Dress.cpp`),
  `GetInteger` (`Bounties.cpp`), the collision filter's `filter` and `RE::CFilter` (`Placement.cpp`),
  `RE::hkpMotion::MotionType` (`Trophies.cpp`), `port::DebugNotification` for the notification
  `RE::DebugNotification` was, and `port::OpenBookMenu` for the book reader 8b032fa declares without a body.
- DovahHub's pch brings in `<windows.h>`: `Plugin.h` undefines its `min` and `max`.
- The tab's page is `web/modules/keepsakes`, on DovahHub's own theme kit (its copy of the kit is gone).
- Its meshes, textures and script are made fresh by `scripts/keepsakes-assets.ps1` (Blender, PyNifly, texconv, the
  Creation Kit's compiler), as DovahHub Keepsakes' release made them, with the same mesh checks.
- Not brought: its release script, its preview tools, its copies of the suite's release tools and their tests
  (`test_notices`, `test_pex_header`, `test_user_scan`, `test_worktree_guard`, `test_zip_allowlist`,
  `test_no_machine_paths`): DovahHub's own release and tests do that work.
