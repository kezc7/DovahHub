# Where this code comes from

DHUB-213 (merge cut 1, MERGE-DESIGN.md): the Damage feature is DovahDamage's code, copied from the DovahDamage
repository at commit 161c5a4 (0.4.23-beta) by commit 8cda970, then ported into DovahHub. Same author; DovahHub's
licence and its Modding and Linking Exceptions (EXCEPTIONS.md) cover it.

What the port changed, against 161c5a4:
- No plugin of its own: `main.cpp` and `pch.h` are gone. `Feature.cpp` starts the feature at kDataLoaded when Settings >
  Features has it on, and DovahHub's save lifecycle (`src/hub/Lifecycle.inc`) calls its load and new-game steps.
- The fight history (`HIST`, version 1) is a record in DovahHub's co-save (`WYFR`); `src/FeatureHost.cpp` reads an
  older save's `DDMG` chunk out of the .skse file once (`src/CosaveFile.h`).
- The settings file is `DovahHub-Damage.ini` beside DovahHub.ini, copied once from DovahDamage.ini.
- One game-thread pump, DovahHub's (`src/api/DovahGameThread.h`); `GameThread.cpp` no longer installs its own.
- `DovahDamage_RequestApi` is exported from DovahHub.dll and answers nothing while the feature is off.
- CommonLibSSE-NG 8b032fa instead of b93280e: `ActorValueOwner` slot 06 is `ModActorValue` there (`SelfTest.cpp`).
- DovahHub's pch brings in `<windows.h>`: `(std::min)`/`(std::max)` around the calls, and `PlaceWords::nearBoth`
  (`near` is a Windows macro).
- Every JSON `dump()` replaces bytes that aren't UTF-8 (DHUB-140).
- The tab is named Damage and sits on Journey; its page is `web/modules/damage`, on DovahHub's own theme kit.
- Its tests: `tests/damage-core.cpp` (target `dhub-damage-tests`), `tests/damage-settings-browser-check.js` under
  DovahHub's harness, and `tools/damage/*.py`, which `scripts/release.ps1` runs.
