# Where this code comes from

DHUB-215 (merge cut 3, MERGE-DESIGN.md): the Heraldry feature is DovahHeraldry's code, copied from the DovahHeraldry
repository at commit 6066d3a (0.5.0) by commit dd6ba50, then ported into DovahHub. Same author; DovahHub's licence and
its Modding and Linking Exceptions (EXCEPTIONS.md) cover it. Its third-party notices (lunasvg, plutovg, FreeType, the
XPMSSE and horse skeletons' bone names) are in DovahHub's THIRD_PARTY_NOTICES.txt; NOTICES.md here is the original.

Where its parts went: the plugin's code is `src/features/heraldry`, its core (no game types) the static library
`heraldry-core` (`src/features/heraldry/core`), its page `web/modules/heraldry`, its plugin's YAML `esp/DovahHeraldry`,
its tools `tools/heraldry` and its tests `tests/heraldry` (target `dhub-heraldry-tests` and `node --test
tests/heraldry/page`).

What the port changed, against 6066d3a:
- No plugin of its own: `main.cpp`, `pch.h` and the pinned headers are gone (`Plugin.h` keeps the rest of the pch).
  `Feature.cpp` starts the feature at kDataLoaded when Settings > Features has it on (default on), and DovahHub's save
  lifecycle (`src/hub/Lifecycle.inc`, `src/FeatureHost.cpp`) calls its load, new-game and save steps.
- Its co-save records are records in DovahHub's co-save (`WYFR`). `src/FeatureHost.cpp` reads an older save's `DHER`
  chunk out of the .skse file once (`src/CosaveFile.h`) and takes it only when the save has none of Heraldry's records
  in `WYFR`. `CoSave.cpp` loads in stages (read every record, then finish), and its revert leaves the world alone
  unless the feature was started.
- The settings file is `DovahHub-Heraldry.ini` beside DovahHub.ini, copied once from DovahHeraldry.ini.
- One game-thread pump, DovahHub's (`src/api/DovahGameThread.h`): `GameThread::Defer` posts to it, for the next frame.
- `DovahHeraldry_RequestApi` is exported from DovahHub.dll and answers nothing while the feature is off; the
  `DovahHeraldry_API.h` loader looks in DovahHeraldry.dll, then DovahHub.dll. Its messages come from "DovahHub".
- DovahHub's arms and family refresh are calls inside the DLL (`Feature::OnArmsChanged`, `Feature::FamilyChanged`)
  instead of messages to itself.
- DovahHeraldry.esp keeps its name and form IDs. It gains the global `DovahHeraldry_Enabled` (0x813), which DovahHub
  sets from Settings > Features, and its five recipes need it at 1: with Heraldry off, the forge shows none of them.
- CommonLibSSE-NG 8b032fa instead of b93280e: `shaderProperty` for the geometry's effect property (`Cloth.cpp`), the
  collision filter's `filter` (`Ground.cpp`), `MessageBoxMenu::QueueMessage` and the callback's `std::uint8_t` answer
  (`StandingBanners.cpp`), and `port::DebugNotification` for the notification `RE::DebugNotification` was.
- DovahHub's pch brings in `<windows.h>`: `(std::min)`/`(std::max)` around the calls.
- The tab is named Herald and is the last tab under Character; its page is `web/modules/heraldry`, on DovahHub's own
  theme kit (its copy of the kit is gone).
- Its meshes and plain textures are made fresh by `scripts/heraldry-assets.ps1` (Blender, PyNifly, the renderer
  `heraldry-texture`), as DovahHeraldry's release made them, with the same SMP check and texture allow-list.
