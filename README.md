# DovahHub

An SKSE plugin and web page (on Magelight UI or PrismaUI) that adds a menu for Skyrim's people and your character:
who you've met, your companions and their outfits, your relationships, your family and homes,
and a running story of your playthrough. It reads the game's own data throughout, so most of it
works on existing saves.

Built for Skyrim AE 1.6.1170.

## What's in it

- **People**: everyone you've talked to, with portraits (heads drawn by the game), notes and
  what they've said to you.
- **Companions**: your current party, their gear and a history of your time together.
- **Party card** (Magelight UI): your party's portraits, health, magicka and stamina on screen while
  you play, wherever you put it. Off until you turn it on in Settings > People; Set up there sizes,
  moves and fills it in.
- **Relationships**: everyone you're close to, grouped by relationship rank, with custom ranks
  if you want them.
- **Family**: spouse and children, read from the marriage and adoption quests.
- **Character**: stats, milestones worked out from the game's counters, a shareable character
  card, a wardrobe (outfits for you and your followers, by situation) and the homes you own.
- **Journey**: Your Story (a record of your playthrough, with pictures of big moments) and the
  journey log.
- **Loot**, **Bestiary** and **Library**: what you've picked up this session, what you've
  killed, and every book you've read.
- **Damage** (on Journey): the numbers over the people you fight, and a record of your fights, your
  records, your followers', your foes and your weapons. This was DovahDamage; it's built in now, and
  Settings > Features turns it off, or just its numbers.
- **Mod menus**: one list of every mod menu you have, opened with Home (or Back and Start on a
  controller): pick a mod to open its menu, press one of its hotkeys, pin or hide rows, or go to its
  settings on DovahHub's Mods tab. This was DovahMenu; it's built in now, needs Magelight UI, and
  Settings > Features turns it off.
- **Herald** (on Character): your coat of arms, drawn on shields, capes, tabards, barding and banners
  you make at the forge, the arms of everyone you know, and banners for your homes. This was
  DovahHeraldry; it's built in now, and Settings > Features turns it off.
- **Keepsakes**: wanted posters, trophies and letters. This was DovahHub Keepsakes; it's built in
  now and off: `Keepsakes=true` under `[Features]` in DovahHub.ini turns it on.

Optional modules add Inventory, Magic, Map, Quests, Skills and crafting-station screens. Each one
drops a marker file into `PrismaUI/views/DovahHub/modules/`; without it the game's own menu is
used.

The interface is in English, French, German, Italian, Spanish, Polish, Turkish, Simplified Chinese,
Japanese and Korean (Settings > Language). I wrote the English; the other languages are machine
translations, so I'd welcome corrections.

Keyboard, mouse and controller all work. It opens with N, or LB and A on a controller, by default
(change either in Settings).

Damage, Mod menus, Heraldry and Keepsakes used to be mods of their own. Their code is in DovahHub.dll now,
so there's nothing else to install for them. Settings > Diagnostics lists each one as built in, and says
whether it's running.

My other mods add tabs of their own under Integrations when they're installed, such as
DovahStable. DovahHub works without any of them.

Web access (off by default, in Settings) opens the same menu in a browser on your PC or phone
while the game runs; the 3D views stay in the game.

## Requirements

- Skyrim Special Edition / Anniversary Edition 1.6.1170 only. 1.7.104 and other versions aren't supported: on them
  DovahHub writes one line to DovahHub.log and stays off.
- [SKSE](https://skse.silverlock.org/)
- [Address Library for SKSE Plugins](https://www.nexusmods.com/skyrimspecialedition/mods/32444)
- [Magelight UI](https://www.nexusmods.com/skyrimspecialedition/mods/193303) 1.9.3 or later (preferred: it's what I play and test
  with; DovahHub won't use a Magelight older than 1.5, and older ones dropped the large page scripts that add-on
  tabs arrive in), or PrismaUI 1.5 or later. With both installed, Magelight is used.

Optional integrations are picked up when they're installed: OBody NG, OStim Standalone, Legacy
of the Dragonborn, Wheeler, SkyUI's MCM and Custom Skills Framework.

## Installing

Install the packaged zip with your mod manager and tick `DovahHub.esp` (a light plugin with one
quest, for Track on map), `DovahHeraldry.esp` (a light plugin with Heraldry's items and recipes) and
`DovahHubKeepsakes.esp` (a light plugin with Keepsakes' objects, letters and its guests' quest). It
contains:

```text
DovahHub.esp
DovahHeraldry.esp
DovahHubKeepsakes.esp
meshes\DovahHeraldry\... and textures\DovahHeraldry\...
meshes\DovahHubKeepsakes\... and textures\DovahHubKeepsakes\...
Scripts\DKS_GuestQuest.pex (and its source)
SKSE\Plugins\DovahHub.dll (and its .pdb, licence and notices)
SKSE\Plugins\DovahHubKeepsakes\... (Keepsakes' poster spots and fonts)
PrismaUI\views\DovahHub\...
```

**Coming from DovahDamage:** untick (or remove) the old DovahDamage mod in your mod manager. DovahHub
copies your DovahDamage.ini once and reads your saves' fight history on their first load. While the old
DovahDamage.dll is still installed, DovahHub leaves Damage off and says so once.

**Coming from DovahMenu:** untick (or remove) the old DovahMenu mod in your mod manager. DovahHub copies
your DovahMenu.ini once, to DovahHub-Menu.ini, so your key, pins and hidden rows come with you. Other mods'
`dovahmenu.json` files and routes still work. While the old DovahMenu.dll is still installed, DovahHub
leaves its list off and says so once.

**Coming from DovahHeraldry:** untick (or remove) the old DovahHeraldry mod in your mod manager, and keep
`DovahHeraldry.esp` ticked: DovahHub ships it under the same name, so the shields, capes and banners in your
saves stay. DovahHub copies your DovahHeraldry.ini once, to DovahHub-Heraldry.ini, and reads your saves' arms on
their first load. While the old DovahHeraldry.dll is still installed, DovahHub leaves Heraldry off and says so once.
The cape follows XPMSSE's cape bones, so it needs XPMSSE (or a skeleton with the same bones), as before.

**Coming from DovahHub Keepsakes:** while Keepsakes is off in DovahHub (as it is unless you turn it on), the old
mod keeps working as before. Once you turn it on, untick (or remove) the old DovahHub Keepsakes mod, and keep
`DovahHubKeepsakes.esp` ticked: DovahHub ships it under the same name, so the posters, trophies, letters and guests
in your saves stay. DovahHub copies your DovahHubKeepsakes.ini once, to DovahHub-Keepsakes.ini, and reads your
saves' keepsakes on their first load. While the old DovahHubKeepsakes.dll is still installed, DovahHub leaves
Keepsakes off and says so once.

**ESLifier:** DovahHub.dll looks for `SkaldsMail.esp` (Keepsakes reads letters through Skald's Mail when it's
there), as DovahHubKeepsakes.dll did, so ESLifier with `show_dlls = False` leaves that plugin off its list. If your
ESLifier ignored files name `DovahHubKeepsakes.dll`, name `DovahHub.dll` there instead.

To uninstall, remove the mod and make a new save. DovahHub keeps its own records in the SKSE co-save,
which the game ignores without it.

## Building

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

## Licence

GPL-3.0-or-later with the same Modding Exception as CommonLibSSE-NG; see `LICENSE` and
`EXCEPTIONS.md`. Third-party code keeps its own licence: CommonLibSSE-NG (`lib/`), nlohmann/json,
miniz and cpp-httplib (`src/third_party/`), the Magelight UI API header (`src/host/magelight/`), the
Meridian UI API headers (`src/MeridianUIAPI/`), the PrismaUI API header (`src/host/`), lunasvg and plutovg (Heraldry's
drawing, through xmake), MinHook (Keepsakes' book hook, through xmake) and stb (`src/third_party/stb/`), and Barlow
Condensed and Noto Sans CJK (subset) under the SIL Open Font License (`web/fonts/`, and beside the subsets Damage,
the list of mod menus and Keepsakes ship). The full notices ship as `DovahHub-THIRD_PARTY_NOTICES.txt`.
