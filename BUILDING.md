# Building DovahHub

You need Visual Studio 2022 (MSVC 14.4x), xmake 3.0 or later, and the submodules.

```powershell
git submodule update --init --recursive
xmake f -m release -y
xmake -y DovahHub
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\package.ps1
```

The packaged mod ends up in `dist\DovahHub-v<version>`; `scripts\release.ps1` builds, tests and zips
a release. Tests are in `tests/`: plain C++ files for the parts with no game types, Node scripts that
check the sources, and browser checks that drive the real page in headless Edge.

Nothing in the build or tests names a folder on any one machine. They find what they need beside
the checkout, or through these environment variables:

- `DOVAH_EDGE`: the full path of `msedge.exe`, for the browser checks. Without it they look in Edge's
  usual install folders and say so if it isn't there.
- `DOVAH_SIBLINGS`: the folder holding checkouts of DovahHeraldry, DovahHub Keepsakes and
  DovahStable, at the tags the check pins, for the check that runs those releases' pages inside DovahHub. Without it, the folder beside
  this checkout; the check is skipped, with a message, when they aren't there.
- `DOVAH_ADDRESS_LIBRARY` and `DOVAH_ADDRESS_LIBRARY_SE`: other address library files for the pump
  test. Without them it uses the ones CommonLibSSE-NG ships in its tests.
- `DOVAH_CJK_FONTS`: the folder holding the Noto Sans CJK 2.004 sources, needed only to rebuild the
  CJK font subsets (`tools/subset_cjk.py` for the page, `tools/damage/subset_fonts.py` for Damage). The
  list of mod menus' and Keepsakes' subsets take the folder as `--source` instead (`tools/menu/subset_cjk.py`,
  `tools/keepsakes/fonts/subset_cjk.py`).
- `DOVAH_ESP_TOOLS`: a folder with Spriggit and the .NET SDK for `scripts/esp.ps1`, if you don't
  want them fetched into `tools/`.
- `DOVAH_CHECK_ZIP`: a release zip for the allowlist test to check as well (optional).
- `DOVAH_BLENDER`, `DOVAH_SKYRIM_DATA` and `DOVAH_XPMSSE_RESOURCE` (or `DOVAH_XPMSSE_SKELETON`, with `DOVAH_7ZIP`
  for the first): Blender 5.2 with PyNifly, the game's Data folder and the XPMSSE modders resource, for Heraldry's
  meshes (`scripts\heraldry-assets.ps1`, which `scripts\release.ps1` runs). Nothing of either skeleton ships.
- `DOVAH_TEXCONV` (DirectXTex's texconv.exe) and `XSE_TES5_GAME_PATH` (the game's folder, with the Creation Kit's
  Papyrus compiler), with `DOVAH_BLENDER`, for Keepsakes' meshes, textures and script
  (`scripts\keepsakes-assets.ps1`, which `scripts\release.ps1` runs).

`scripts\release.ps1` keeps xmake's packages and temporary files in `xmake-global\DovahHub` at the
root of the drive the checkout is on, so no user folder ends up in the build. It builds through a
drive it makes with `subst` on the first free letter from `W:` down, and removes afterwards. The
drive shows the checkout as `src\DovahHub` and that folder as `pkgs`, through links kept in
`xmake-global\neutral-roots\DovahHub`, so the DLL and its PDB name no folder on the machine that
built them: the sources read `\src\DovahHub\...` and the DLL names its PDB by file name.

The SVG art in `web/art/` is generated and committed. Re-run `node scripts/generate-art.js`
only if you change the art.
