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
- **People previews**: on Magelight UI with GPU images, I draw the people in the previews into DovahHub's own
  picture, so the page can sit over them; they follow the real person's movement, keep playing their idle while a page
  pauses the game, and the Companions list shows the first three faces live. In the Wardrobe, Try on (or Equip in Your
  outfits) shows how they looked before beside the outfit, turned as one. Elsewhere the previews show the game
  through the page, as before. DovahHub.ini's [Preview] section has the switches.
- **Party card** (Magelight UI): your party's portraits, health, magicka and stamina on screen while
  you play, wherever you put it. Off until you turn it on in Settings > People; Set up there sizes,
  moves and fills it in. Its show or hide key can't be one that opens DovahHub or one your loadouts already use.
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
- **Mod menus**: one list of every mod menu you have, opened with Home (or LB and X on a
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

On a controller you hold the first button and press the second: LB and A for DovahHub, LB and X for
the list of mod menus. LB keeps doing what it does in the game, and so does X, apart from the press
that opens or closes the list. The list used to open with Back and Start, which is also DovahPad's
safety switch (Start and Back held for 3 seconds), so holding the pair did both. The first start of
0.99.52 moves a DovahHub-Menu.ini that still says Back+Start to LB+X, once, and DovahHub.log says so.
If you'd rather keep Back and Start, or Back and Y, choose it again in DovahMenu's settings and it
stays.

- DovahHub and the list can't both open on LB and X: whichever you set second refuses it and says why.
- Chronicle can open on LB and X too (its default is LB and Y). When it does, DovahMenu's settings and
  DovahHub.log say so; change one of them.
- DovahPad sits in front of DovahHub on the controller, and a DovahPad profile can keep LB or X
  from the game. So DovahHub also reads its own combo and the list's LB and X straight from the pad
  (XInput), as DovahPad's safety switch reads Start and Back, and a profile that keeps those buttons
  doesn't stop them. A press seen both ways counts once, and only while the game is the window in
  front. A pad that isn't an XInput pad has only the game's buttons, as before, and Back and Start,
  and Back and Y, are always read from the game's buttons: if a DovahPad profile keeps one of those,
  give the profile another button or the list another combo.

Damage, Mod menus, Heraldry and Keepsakes used to be mods of their own. Their code is in DovahHub.dll now,
so there's nothing else to install for them. Settings > Diagnostics lists each one as built in, and says
whether it's running.

My other mods add tabs of their own under Integrations when they're installed, such as
DovahStable. DovahHub works without any of them.

Web access (off by default, in Settings) opens the same menu in a browser on your PC or phone
while the game runs; the 3D views stay in the game.

## Requirements

- Skyrim Special Edition / Anniversary Edition 1.6.1170 only. 1.7.104 and other versions aren't supported: on them
  DovahHub writes one line to DovahHub.log and stays off. That includes Skyrim SE 1.5.97 and Skyrim VR: they aren't
  supported either.
- [SKSE](https://skse.silverlock.org/)
- [Address Library for SKSE Plugins](https://www.nexusmods.com/skyrimspecialedition/mods/32444)
- [Magelight UI](https://www.nexusmods.com/skyrimspecialedition/mods/193303) 1.9.3 or later (preferred: it's what I play and test
  with; DovahHub won't use a Magelight older than 1.5, and older ones dropped the large page scripts that add-on
  tabs arrive in), or PrismaUI 1.5 or later. With both installed, Magelight is used.

Optional integrations are picked up when they're installed: OBody NG, OStim Standalone, Legacy
of the Dragonborn, Wheeler, SkyUI's MCM and Custom Skills Framework.

## Installing

1. Install the zip with your mod manager (Mod Organizer 2, Vortex or another): it goes straight into Data, with no
   installer to step through.
2. Tick all three of its plugins in your load order, even with a feature turned off:
   - `DovahHub.esp`: a light plugin with one quest, for Track on map.
   - `DovahHeraldry.esp`: a light plugin with Heraldry's items and recipes.
   - `DovahHubKeepsakes.esp`: a light plugin with Keepsakes' objects, letters and its guests' quest.
   They're light plugins (ESL-flagged), so they don't use up a full load order slot.
3. Start the game and press N (or hold LB and press A on a controller). Home, or LB and X, opens the
   list of mod menus.

The zip contains:

```text
DovahHub.esp
DovahHeraldry.esp
DovahHubKeepsakes.esp
meshes\DovahHeraldry\... and textures\DovahHeraldry\...
meshes\DovahHubKeepsakes\... and textures\DovahHubKeepsakes\...
Scripts\DKS_GuestQuest.pex (and its source)
SKSE\Plugins\DovahHub.dll (and its .pdb, licence and notices, and this readme and the changelog)
SKSE\Plugins\DovahHubKeepsakes\... (Keepsakes' poster spots and fonts)
PrismaUI\views\DovahHub\...
```

The pictures DovahHub makes while you play (portraits and saved heads with their notes, the map's terrain, Your
Story's photos and kept posters) go to `SKSE\Plugins\DovahHub\pictures`, beside DovahHub.ini. Under Mod Organizer
they land in overwrite, as everything the game makes does. Versions up to 0.99.44 put them in
`PrismaUI\views\DovahHub`, and the first start of a newer version moves them.

From 0.99.48, the pictures a mod takes of its 3D preview in DovahHub (DovahStable's horse cards) go there too, under
`pictures\modules\<mod>`, once that mod is updated to ask for it, and DovahHub moves the ones it already took. A mod
made for 0.99.47 or earlier, such as DovahStable 0.3.42, still saves them in
`PrismaUI\views\DovahHub\modules\<mod>\captures` until it's rebuilt, so until then Mod Organizer's overwrite still gets
that one PrismaUI folder. DovahHub's own self-test pictures already go to `pictures\modules\dovahhub`.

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

## Building it yourself

How I build, test and package DovahHub, and the environment variables the build reads, are in
`BUILDING.md` beside this file in the source.

## Licence

GPL-3.0-or-later with the same Modding Exception as CommonLibSSE-NG; see `LICENSE` and
`EXCEPTIONS.md` (in the zip, `SKSE\Plugins\DovahHub-LICENSE.txt` and `DovahHub-EXCEPTIONS.md`). Third-party code keeps its own licence: CommonLibSSE-NG (`lib/`), nlohmann/json,
miniz and cpp-httplib (`src/third_party/`), the Magelight UI API header (`src/host/magelight/`), the
Meridian UI API headers (`src/MeridianUIAPI/`), the PrismaUI API header (`src/host/`), lunasvg and plutovg (Heraldry's
drawing, through xmake), MinHook (Keepsakes' book hook, through xmake) and stb (`src/third_party/stb/`), and Barlow
Condensed and Noto Sans CJK (subset) under the SIL Open Font License (`web/fonts/`, and beside the subsets Damage,
the list of mod menus and Keepsakes ship). The full notices ship as `DovahHub-THIRD_PARTY_NOTICES.txt`.
