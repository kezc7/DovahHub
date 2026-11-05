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
- **Relationships**: everyone you're close to, grouped by relationship rank, with custom ranks
  if you want them.
- **Family**: spouse and children, read from the marriage and adoption quests.
- **Character**: stats, milestones worked out from the game's counters, a shareable character
  card, a wardrobe (outfits for you and your followers, by situation) and the homes you own.
- **Journey**: Your Story (a record of your playthrough, with pictures of big moments) and the
  journey log.
- **Loot**, **Bestiary** and **Library**: what you've picked up this session, what you've
  killed, and every book you've read.

Optional modules add Inventory, Magic, Map, Quests, Skills and crafting-station screens. Each one
drops a marker file into `PrismaUI/views/DovahHub/modules/`; without it the game's own menu is
used.

The interface is in English, French, German, Italian, Spanish, Polish, Turkish, Simplified Chinese,
Japanese and Korean (Settings > Language). Translations other than English are machine translations;
corrections welcome.

Keyboard, mouse and controller all work. It opens with N by default (change it in Settings).

Web access (off by default, in Settings) opens the same menu in a browser on your PC or phone
while the game runs; the 3D views stay in the game.

## Requirements

- Skyrim Special Edition 1.6.1170
- [SKSE](https://skse.silverlock.org/)
- [Address Library for SKSE Plugins](https://www.nexusmods.com/skyrimspecialedition/mods/32444)
- [Magelight UI](https://www.nexusmods.com/skyrimspecialedition/mods/193303) 1.5 or later (preferred), or PrismaUI 1.5 or later. With both installed, Magelight is used.

Optional integrations are picked up when they're installed: OBody NG, OStim Standalone, Legacy
of the Dragonborn, Wheeler, SkyUI's MCM and Custom Skills Framework.

## Installing

Install the packaged zip with your mod manager. It contains:

```text
SKSE\Plugins\DovahHub.dll
PrismaUI\views\DovahHub\...
```

## Building

You need Visual Studio 2022 or later (MSVC), xmake 3.0 or later, and the submodules.

```powershell
git submodule update --init --recursive
xmake f -m release -y
xmake -y DovahHub
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\package.ps1
```

The packaged mod ends up in `dist\DovahHub`. Tests are in `tests/`: plain C++ files for the
parts with no game types, and Node scripts that check the sources.

The SVG art in `web/art/` is generated and committed. Re-run `node scripts/generate-art.js`
only if you change the art.

## Licence

GPL-3.0-or-later with the same Modding Exception as CommonLibSSE-NG; see `LICENSE` and
`EXCEPTIONS.md`. Third-party code keeps its own licence: CommonLibSSE-NG (`lib/`), nlohmann/json,
miniz and cpp-httplib (`src/third_party/`), the Magelight UI API header (`src/host/magelight/`), and Barlow Condensed and Noto Sans CJK (subset) under the SIL Open Font License
(`web/fonts/`).
