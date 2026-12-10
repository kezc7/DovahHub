# Testing checklist

## Automated

Run `xmake build -P . -y core-tests` and `xmake run -P . core-tests`.

## Which thread does what

Since 0.4.7 (DDA-15) the overlay is in two halves that share nothing but a snapshot.

| Work | Thread | Touches |
|---|---|---|
| The hit event sink and the `HandleHealthDamage` hook | whichever the game calls them on | the hit only; queued under the capture lock |
| `Renderer::Prepare`: queued hits become numbers, numbers are placed from the actors and the camera, the hit marker, the stats counters (`api::Tick`) | the game thread, once a frame, through the pump | actors, the camera, the UI's paused state; never the movie |
| `Renderer::Render` (`src/OverlayRender.cpp`), from the overlay menu's `AdvanceMovie` | whichever thread the game advances menus on | the latest finished snapshot and the overlay's own movie only: no game object, no lock, no log, no wait |
| DovahHub requests, the stats API, the self-test's run | the game thread | |

The snapshot passes through a triple buffer: the game thread fills one copy and publishes it with one atomic exchange, and the overlay's update takes the newest with another, so neither side ever waits for the other. An update that arrives while another is drawing skips its frame. `tools/check_threads.py` fails the build if `OverlayRender.cpp`, or a region marked `RENDER PATH`, touches a game object, locks, logs, waits or posts work, and `tools/test_render_guard.py` proves the check catches each of those.

## Self-test

The self-test checks in the game what the unit tests can't: that hits reach the overlay as numbers, which thread the overlay's updates arrive on, that the label fonts built into `DovahDamage.swf` draw their letters, that the stats API sees the fight, and that the Settings page opens. It runs only when asked, once, and takes about 40 seconds. **It changes the save: use one you can throw away.**

**Starting it.**

* On its own: set `bSelfTest = true` under `[Debug]` in `DovahDamage.ini` (MO2's Overwrite), or turn on Debug › Run the self-test on the tab's Settings page, then load a save. It starts about three seconds after the load and sets `bSelfTest` back to `false`, so it runs once.
* From DovahHub 0.98.0 or later: Settings › Diagnostics › Run self-test (shown when `DovahHub.ini` has `bSelfTest=1` under `[Debug]`). DovahHub runs each mod's self-test in turn; DovahDamage closes DovahHub while it hits the target and opens Diagnostics again at the end.

Stand somewhere open, with a clear view of three metres or so in front of you, outside a town, and leave the controls alone until the `DONE` line. The test waits up to 20 seconds for any menu to close before it hits anything.

**The steps**, in order:

| Step | What it does | Passes when |
|---|---|---|
| `hit-physical` | Spawns a skeever (`EncSkeever`, Skyrim.esm 0x23AB7) about three metres in front of you, AI off, 5000 health. As it's placed it's made no one's enemy: taken out of its factions, aggression 0, assistance 0, so your followers don't go for it and you're not put in a fight (0.4.13, DDA-21: the 0.4.12 run's followers joined a fight with it, and the modules tested next started in combat). It's made neutral again once it has loaded. The log says each time whether the game still reads it as hostile to you; that's information, not a verdict (0.4.14: the 0.4.13 run read "yes" and still drew no one in). Any fight on it is ended as soon as it's seen: a real spell hit puts your side and the skeever in combat for a moment (the 0.4.13 run's Firebolt did), and the first ten fights get a log line each. Anyone else found in one is stopped and named in the log. Someone already in a fight of their own nearby who turns on the skeever is stopped too, but counted as "a fight nearby, not the test's" (the 0.4.14 run's 000846DC was fighting 000DC54E before the skeever drew anyone): an actor seen fighting something other than the skeever at any point after it was placed counts as already fighting. Sends the game's hit event with an Iron Sword and no projectile, then makes the game's own health-damage call (20 damage) with you as the attacker: the two calls a sword swing makes. | at least one hit reached the damage hook, and every number drawn for it is found as a text field in the overlay's movie |
| `hit-fire`, `hit-frost`, `hit-shock` | Firebolt, Ice Spike and Lightning Bolt, one each, with you as the caster. Each spell's projectile is launched from about 1.7 metres in front of the skeever (120 units), level with its middle and aimed at it, so it lands whichever way you're looking (the player's own caster fires where you look, which sent the 0.4.8 test's spells over the skeever). If no hit of yours has reached the skeever 1 second after the launch, the step sends the spell's hit event and health-damage call itself, as `hit-physical` does, and its verdict says "the projectile missed; the step sent the spell's hit itself" (0.4.11, DDA-19): Lightning Bolt's beam never reached it in the 0.4.10 run. Each step after the first waits until your ticks on the skeever have stopped for 1.25 seconds (6 at most), so one spell's burn isn't counted as the next step's (0.4.11, DDA-18: the 0.4.10 run's frost step took a fire tick from the Firebolt's burn). Only your hits on the skeever count: anything else near it may hit it too. | as above, and the step's first number, the hit's own, is coloured as that element (`hit-physical` as physical); every colour seen is logged (`self-test fire: the player's numbers on the skeever, first fire; all: ...`) |
| `hit-poison` | A chaurus's poison spit, launched the same way (5 damage a second for 5 seconds), with the same 1-second fallback: the 0.4.10 run's spit never reached the skeever either. Its ticks are summed, so there are fewer numbers than hits; the ticks after the first take the poison's element. | at least one number, coloured as poison |
| `hit-critical` | Counts the game's last-hit records read during the run: weapon hits, records read, matched, critical. A crit can't be forced, and the test's swing is simulated, so the game keeps no record of it. | PASS only when a record matched (a real weapon hit during the run); otherwise SKIP with what was seen |
| `heal` | Gives the skeever 60 health back, as a potion or spell would. Only the healing path's numbers count, and only drawn numbers with the plus sign: other actors' damage on the skeever meanwhile doesn't (0.4.12, DDA-20: the 0.4.11 run's heal step took another actor's shock as its first number). | a healing number is drawn and found in the movie, coloured as healing |
| `numbers` | All the hits against all the numbers. **`hits > 0, numbers = 0` is the 0.4.2 fault.** | at least one number, every number found in the movie |
| `threads` | How many of the overlay's updates arrived on the game thread and how many on others (with their thread ids), how many frames were drawn, and how many snapshots the game thread prepared. Updates on other threads aren't a failure: they draw the latest snapshot. | the overlay got updates, drew frames, and the game thread prepared snapshots |
| `font-pl`, `font-tr`, `font-zh-CN`, `font-ja`, `font-ko` | Draws each character of that language's labels off screen in its built-in font, one at a time, and measures it; also a character no label font has (U+E000), and the same characters in a font the movie doesn't have. | no character drew nothing, none drew exactly as the missing glyph (using Scaleform's glyph bounds), and the font was really used. With widths alone a CJK glyph can't be told from a missing one; that's a SKIP that says so |
| `api` | Reads the stats API's own table: `GetActor` for the skeever, `GetTotals` and `GetSaveTotals` before and after. | the skeever's hits taken and the gains in both totals cover every test hit |
| `settings` | Opens DovahHub on the DovahDamage tab, has the page open its Settings page, count its groups, rows and controls and close it again, then closes DovahHub. SKIP without DovahHub. | 6 groups, one row and one control for each of the 60 options (the Style, Preview and Reset rows are the page's own and aren't counted), the page and DovahHub closed |
| `cleanup` | Disables and deletes the skeever, puts DovahDamage's settings back as they were before the test, checks the font probe has left the movie. Before the skeever goes, every fight on it is ended (whoever has it as a target is stopped, and the game's alarm on it). The game takes a disabled actor off the world on a later frame, so the skeever is read back for up to 5 seconds. The cleanup also waits, at most 10 seconds, until you and your followers are out of combat, so the next module's self-test doesn't start in a fight; if you're still fighting something else by then, the line says so without failing (0.4.13, DDA-21). The line says how many fights on the skeever the test ended. Problems come first in the line, since DovahHub cuts a step's detail at 200 characters, and a longer line is logged in full (`self-test cleanup in full: ...`). | the settings, the font probe and the skeever as above; no one the test drew into a fight with the skeever, and no fight on it left after the wait. How hostile the game says it is, and anyone already fighting nearby who turned on it, don't count; the line notes them. When the line would go past 200 characters, the test's hits left in the save are left off it and logged with the rest |

**Where the lines land.** `DovahDamage.log` (in `Documents\My Games\Skyrim Special Edition\SKSE`) gets one line per step and a last line with the totals:

```
SELFTEST DovahDamage hit-fire PASS 1 hit, 1 number in the overlay, coloured as fire
SELFTEST DovahDamage DONE pass=15 fail=0 skip=2 ms=44250
```

Each font step also logs the overlay's raw measurements (`self-test font ja (DovahDamage JP): ...`). When DovahHub ran it, the same step lines are in DovahHub's `DovahSuite-SelfTest-<runId>.log` and `DovahHub.log`.

**What it leaves behind.** The skeever is removed and the settings are put back. The test's hits stay in this save's DovahDamage record (a fight, the session's and the character's totals, and the Skeever line of the per-race records); the `cleanup` line says how many. The physical hit's event goes to every mod that listens for hits. Combat music may start, though the skeever is no one's enemy.

None of this has been run in game yet: until it has, its PASS lines are untested too.

## Playthrough (0.4.8-beta)

One normal session that touches every feature, in the order a game gets to them. Each step says what you should see and the `DovahDamage.log` line that proves it (in `Documents\My Games\Skyrim Special Edition\SKSE`). The numbered checks further down are the same features in more detail.

Before starting: install the zip over the old one; DovahHub installed. In `DovahDamage.ini` (MO2's Overwrite) set `bDebugLogging = true` for this run, since most of the proof lines need it. A save from 0.3.x is useful for step 2.

1. **Start the game.** Nothing changes on the main menu.
   Log: `DovahDamage 0-4-8-0 loading on Skyrim 1-6-1170-0` (CommonLib writes versions with dashes), `HandleHealthDamage hook installed`, `ArrowProjectile::AddImpact hook installed`, then one summary line: `ready: damage hook installed, arrow locations on, hit marker on, language en (labels in the game's font), translations loaded, DovahHub registered`, and `Scaleform overlay menu registered` (sometimes just after the summary). A first install also logs `wrote default INI`.
   Threads: with DovahHub 0.97.4 or later, `DovahDamage: game-thread work goes to DovahHub 0.97.4's pump` (without DovahHub, `game-thread pump: hooked the main loop's call to Main::Update` and then `first frame on thread N`). Then `kDataLoaded on thread M; game thread ...`, and `first work posted to the game thread (the overlay menu registration) ran on thread N`: N is the frame update's thread and must be the same in every line that names the game thread. `game-thread pump not installed` means no pump: say so. `the overlay's numbers are worked out on the game thread each frame and drawn from its latest snapshot` once at start-up. In some load orders `the overlay's updates arrive on thread ... as well as the game thread ...` follows, once: expected, those updates draw the game thread's latest snapshot and numbers still draw. With `bDebugLogging = true`, each number drawn logs `number #N`; hits logged as `HandleHealthDamage target=...` with no `number #` lines at all mean nothing is being drawn (DDA-13). Any other `ran on thread ..., not the game thread` line is worth reporting with the place it names.
2. **Load a save.** A 0.3.x save keeps its fight history.
   Log: `loaded Interface/DovahDamage.swf`, `fight history loaded, N fights, M days` (only for a save that has some). An old INI with `sLanguage = French` logs `sLanguage French stored as fr` once and the line now reads `fr`.
3. **First fight, melee** (bandits or wolves). A number rises over each target you hit, yellow, orange then red as hits get bigger. The crosshair marker flashes white on a hit and red on the kill. Hits on you show over you. Hitting the corpse afterwards shows nothing.
   Log: `HandleHealthDamage target=... raw=-12...` (raw is negative), `number #N "12" label=""`, `hit marker ... kill=true ... shown=true` on the kill.
4. **A follower joins in.** Their hits, and hits on them, get numbers. Two NPCs fighting each other with you out of it get none (off by default).
5. **Bow.** Arrow hits on people show HEAD, TORSO, ARM or LEG under the number; creatures usually get no label. A sneak shot adds SNEAK.
   Log: `number #N "45" label="HEAD  SNEAK"`.
6. **Spells.** Hold Flames on an enemy: one number straight away, then one summed number about every half second, and the marker pulses about once a second, red on the kill. A Firebolt shows once per hit. Set something on fire and keep swinging: each swing still shows its own number.
   Log: `hit marker ... continuous=true` for the Flames ticks, `continuous=false` for the swings.
7. **Menus mid-fight.** Open the map, inventory and journal while something is still taking damage: no numbers over the menu, and nothing bursts onto the screen when you close it.
8. **A crowd, or fast hits on one target.** Never more than four numbers stack over one target: they stack upwards, newest at the bottom, older ones fainter, and once there are four a fast hit adds to the newest instead of pushing the oldest off. Your own numbers are drawn on top of everyone else's. See "A big fight" below.
    Log (with `bDebugLogging`): `number #N "40" ... (merged)` when a hit joins a number.
9. **DovahHub › DovahDamage tab.** Overview shows "This fight" with time so far during a fight, then "Last fight" about five seconds after it ends, with place, game date, damage, kills and the top three foes. Fights, Days, Records and Followers fill in.
10. **DovahHub settings for DovahDamage** (the cog on the tab). Change number size and opacity and turn the hit marker off and on: each applies straight away. Only those lines change in the INI, comments kept. Then the tab's own **Settings** page: all six groups are there; set Fire to Blue under Colours and hit something with Flames (the number is blue); with the pad, highlight a slider, press A, step it with the D-pad and press A again; push "Medium hit from" above "Heavy hit from" and it springs back with a note.
    Log: `fFontSize = 30 from DovahHub` and so on.
11. **Languages.** Set Language to Français. The tab is in French straight away, with dates such as "17 Vifazur, 4E 201" and numbers as 12 345; the settings are in French the next time DovahHub opens. Shoot someone in the head: TÊTE, and ATTAQUE SOURNOISE on a sneak shot. Then Polski (GŁOWA), 日本語 (頭, 隠密攻撃) and 한국어 (머리). Every letter should be drawn, with no boxes or gaps: those four use fonts built into DovahDamage.swf, and this is the check only the game can do. Back to English at the end.
    Log: `sLanguage = fr from DovahHub`, `sLanguage = ja from DovahHub`.
12. **Save, quit to desktop, load.** The tab's Fights, Days, Records, Followers and "This character" are all still there; "Since you loaded" starts from zero.
    Log: `fight history loaded, N fights, M days`.
13. **Next restart, optional:** set `bFollowActors = false` in the INI. Numbers now stay where they appeared while the target moves on.

Afterwards set `bDebugLogging = false` again.

For the self-test, see Self-test above.

14. **Healing, crits and elements (0.4.8).** Drink a healing potion while hurt: one green-ish number (the healing colour) over you, about half a second later, with no plus or minus muddle. Cast Healing on yourself: numbers about every half second. Standing still out of a fight shows nothing (regeneration is under `fMinimumHealing`). A follower healing shows over them. Firebolt numbers are orange, Ice Spike light blue and Lightning Bolt yellow, even big ones, and holding Flames keeps its ticks orange; a sword's and a bow's are by size as before. A poisoned blade's poison ticks stay in the "other" colour: the hit names the weapon, not the poison. With a mod that adds a burn to fire spells, the small numbers after a Firebolt are orange too (0.4.10, DDA-18), and stop once the burn ends; a fire hit and a frost hit on the same target within a second leave the ticks after them in "other". Swing a weapon with a crit perk (One-Handed's Bladesman) until a crit lands: CRIT under that number.
    Log (with `bDebugLogging`): `elements known for N spells, ... and M weapons` at start-up; `healing 25.0 on 00000014`; and, for the first 50 weapon hits after a load whatever `bDebugLogging` says, one `last-hit record, hit #N ...` line per record with what it says (aggressor, target, weapon, damage, flags, position), what was expected and the outcome (`matched`, `another hit`, `already used`, or `unreadable or empty`), then a `last-hit records: ...` total. **Send these lines back:** they settle whether this runtime's record has the layout DovahDamage reads. If no swing ever logs `matched`, there will never be a CRIT label, and that's the safe failure.

## A big fight

Five minutes in a crowd (a bandit camp, a dragon attack in a city, or summoned atronachs against a group), with followers, `bDebugLogging = false`.

1. **Readable.** No more than four numbers over any one target, stacked upwards rather than on top of each other; nothing flickers or jumps between lanes.
2. **Yours on top.** Your numbers sit over your followers' and the enemies' where they overlap.
3. **Full screen.** With many targets in view, your own numbers still appear; others' may not. Nothing freezes on screen.
4. **Far away.** Numbers on distant targets are visibly smaller than close ones (turn `bScaleWithDistance` off and they aren't).
5. **Fast hits.** A dual-cast Flames or a flurry of dagger hits on one target: once there are four, the newest number grows rather than a fifth appearing.
6. **Smooth.** No stutter compared with no DovahDamage; the overlay's updates on another thread (the `arrive on thread` log line) still draw.

Essential NPCs going into bleedout may get a red marker. The stats API has no user in the suite yet (DovahHub doesn't read it), so it isn't part of the playthrough.

## Skyrim AE 1.6.1170 manual checks

Record the exact load order, SKSE version, Address Library version, HUD replacer set and renderer log for each run.

1. One-on-one combat.
2. Melee attacks.
3. Bows and crossbows.
4. Spells.
5. Healing and regeneration (expected current limitation).
6. Blocking and fully resisted hits.
7. Critical hits (expected label limitation).
8. Sneak attacks.
9. Damage-over-time effects.
10. Flying dragons.
11. A battle involving at least 30 NPCs.
12. Open the world map during combat.
13. Open inventory during combat.
14. Save, load and continue combat.
15. Change characters or load a different save.
16. Alt-tab during active numbers.
17. Ultrawide resolution and UI scale changes.
18. Simultaneous TrueHUD usage.
19. `DovahDamage.log` is created and reports the overlay movie loaded and the `HandleHealthDamage` hook installed.
20. With `bDebugLogging = true`, confirm the `raw` damage values are still negative for melee, arrows and spells (settled in E5 of `docs/evidence/arrow-impact-hook.md`; a positive value means the runtime changed).
21. Numbers still appear after fast travel and after loading a second save in the same session (overlay reopened after the loading screen).
22. Arrow impact probe (evidence only; see `docs/evidence/arrow-impact-hook.md`). Set `bArrowImpactProbe = true` under `[Debug]` and restart the game. Then:
    1. The log shows `ArrowProjectile::AddImpact probe installed`. Record whether a `slot 0xBD points to ... expected ID 43710` warning appears, and which other plugins are loaded if it does.
    2. Shoot an NPC in the head, torso, an arm and a leg with a bow, then repeat with a crossbow. For each shot record the `node="..."` value and whether the `AddImpact` line comes before the matching `HandleHealthDamage` line, with the same `tid`.
    3. Shoot a wall, a raised shield, a dragon in flight, and have an archer shoot the player. Record the lines for each.
    4. Confirm damage, staggers and kills behave exactly as with the probe off; the probe must change nothing.
    5. Set `bArrowImpactProbe = false`, restart, and confirm no `probe` lines are logged.
23. Arrow location labels (`bShowLocationLabels = true`, the default):
    1. The log shows `ArrowProjectile::AddImpact hook installed (... locations true, probe log false)`.
    2. With a bow, shoot a human NPC in the head, torso, an arm and a leg. Each number shows HEAD, TORSO, ARM or LEG on the line underneath. A sneak shot shows, for example, `HEAD  SNEAK`.
    3. Hits the game reports as `OBJECT ROOT`, and creatures such as mudcrabs, show the number with **no** label rather than a guessed one.
    4. Melee hits, spells, and arrows fired by followers or enemies never show a location label.
    5. Two quick shots on the same target, to different parts, each get their own label. A miss followed by a melee hit does not inherit a label.
    6. Repeat step 2 with a crossbow.
    7. Set `bShowLocationLabels = false` and restart. No labels appear, and the log shows no `AddImpact hook` line, unless the probe is on.
    8. Run a 30-NPC battle with several archers and confirm there are no crashes or stale labels across a save and load.
    9. Set `bEnabled = false` (with `bShowLocationLabels = true`) and restart. The log still shows the `AddImpact hook installed` line. Turn DovahDamage on from DovahHub's Settings tab, then shoot a human NPC: the location labels show without a restart (DDA-33).
24. Hit marker (`bShowHitMarker = true`, the default):
    1. Melee, arrow and spell hits from the player flash a white X at the crosshair for about `fHitMarkerDuration` seconds, in first and third person.
    2. The killing blow flashes red. With `bDebugLogging = true`, record the `hit marker ... healthAfter=... kill=...` line for several kills, including an essential NPC (expected limitation: entering bleedout may show red).
    3. Burning or poisoned targets pulse the marker about once a second while the ticks land, never every frame. Real hits still show it straight away, and the kill shows red.
    4. Followers' and enemies' hits never show a marker, nor does damage the player takes.
    5. `bShowHitMarker = false` shows no marker. `sHitMarkerColour`, `sKillMarkerColour` and `fHitMarkerSize` change its look.
    7. The X starts about `fHitMarkerStartScale` times bigger and shrinks onto the crosshair before fading. `fHitMarkerStartScale = 1` gives a plain flash; raising `fHitMarkerDuration` to 0.5 makes the shrink easy to see.
    6. No marker remains on screen after a load or fast travel.
25. Menus: open the map, inventory and journal mid-fight, including while a follower is taking damage. No numbers or marker show over the menu, and nothing bursts onto the screen when you close it.
26. Hit a corpse a few times. No number and no red marker appear; the killing blow itself still shows both.
27. Put a bad value in the INI, e.g. `fOpacity = 2.0`. The log warns and the default is used for that key; the rest of the INI still applies.
28. Delete `DovahDamage.ini` and start the game. The log shows `wrote default INI`, the file appears in MO2's Overwrite with the full comments, and a second start does not rewrite it.
29. Hold Flames (and Frostbite, Sparks) on an NPC for a few seconds. One small number appears straight away, then one summed number roughly every `fSmallDamageWindowMs`, not a column of 3s. The hit marker pulses about once a second while the spell keeps landing (white), and red on the kill, never every frame. A Firebolt shows it once per hit. Melee and bow hits still show one number each, right away.
30. Set a target on fire (Flames, then switch to a sword, or Dawnbreaker's fire) and keep hitting it while it burns. Every swing shows its number right away and flashes the hit marker. With `bDebugLogging = true` each swing logs `hit marker ... streaming=false continuous=false shown=true`; the burn ticks in between log `continuous=true` and show it about once a second.

31. Statistics (needs a plugin or console tool that calls `DovahDamage_RequestApi`; with `bDebugLogging = true` each player kill also logs a `stats kill` line with running totals):
    1. Calls from the game thread (`RE::Main`'s `threadID`, logged as `game thread N` at start) return `Ok`; from any other thread they return `NotReady`.
    2. Fight a bandit camp. Each `stats kill` line names the target and the weapon or spell, and `dealt`, `hits` and `kills` only go up.
    3. `GetActor(0x14)` after taking hits shows `taken`, `hitsTaken`, and the last attacker and weapon.
    4. Load a save or start a new game: the totals start from zero again.
    5. Fight for ten minutes with mixed melee, bows and spells. There's no new stutter and no errors in the log.

32. DovahHub settings (needs DovahHub):
    1. The log shows `DovahHub ... settings registered`. Without DovahHub it shows `DovahHub not found, settings stay in the INI`.
    2. DovahHub's Settings tab has a DovahDamage section with the current values. Healing, crit and elemental settings aren't there.
    3. Change number size, opacity and the hit marker size, close DovahHub and hit something: the change shows straight away, with no restart.
    4. Turn off "Show damage numbers" while numbers are on screen: they go, and none appear until it's back on.
    5. Open `DovahDamage.ini` (in MO2's Overwrite): only the changed lines differ, every comment is still there. Restart the game and the values are kept.
    6. Load a second save: the section is still there and still works.
    7. Change Language through each of the ten languages, and shoot an NPC in the head after each. HEAD becomes TÊTE, KOPF, TESTA, CABEZA, GŁOWA, KAFA, 头部, 頭 or 머리 straight away, with every letter drawn (Ê, Ł, the CJK and Hangul ones) rather than a gap or a box. A sneak shot shows ATTAQUE SOURNOISE, SCHLEICHANGRIFF, ATAK Z UKRYCIA, 隠密攻撃 and so on. The log shows `sLanguage = fr from DovahHub` and so on. Return to English and confirm the INI contains `sLanguage = en`.
    8. Set `sLanguage = zh-Hans` in the INI by hand and restart: the labels are Chinese and the line now reads `sLanguage = zh-CN`.
    9. Set `sLanguage = French` in the INI by hand (as 0.3.2-beta wrote it) and start the game: the labels are French, the line now reads `sLanguage = fr` with its comments still above it, and the log shows `sLanguage French stored as fr`.

33. DovahHub tab and fight history (DovahHub for the tab; the history is kept either way):
    1. DovahHub has a DovahDamage tab under Integrations, and DovahMenu has "DovahHub › DovahDamage", which opens it.
    2. Fight a bandit camp. During the fight Overview shows "This fight" with the time so far. About five seconds after the last enemy dies it becomes "Last fight", with the place, the damage, kills and the top three foes.
    3. Get spotted and run off without a hit: no fight is added.
    4. Fights has the fight at the top, Days has today's game date, Records has the biggest hit with its weapon or spell.
    5. With a follower, Followers lists them with their damage dealt and taken. Overview's "Damage dealt" for the fight shows the followers' share underneath.
    6. Save, quit to the desktop, load: Fights, Days, Records, Followers and "This character" are all still there. "Since you loaded" starts from zero.
    7. Load an older save: the history is that save's, not the newer one's. Start a new game: everything is empty.
    8. Remove DovahDamage and load the save: the game loads (SKSE skips the record). Put it back: the history is back.
    9. Without DovahHub, fight a few fights, then install DovahHub: the tab shows them.

34. Languages on the tab and settings (DDA-8; needs DovahHub):
    1. For each of the nine other languages, set Language in DovahDamage's settings, then close and reopen DovahHub. The settings are in that language, notes and units included (the Language choices stay in their own names), and the note under Language ends with the machine-translation line. Go back to the tab: every page heading, tile, empty message and summary is in that language too, with no English apart from names from the game (places, foes, weapons, followers) and DovahDamage itself.
    2. Dates on Overview, Fights, Days and Records read in that language: "17 Vifazur, 4E 201" in French, "17. Letzte Saat, 4Ä 201" in German, "第4紀201年 収穫の月 17日" in Japanese. Numbers group as 12 345 in French and Polish, 12.345 in German, Italian, Spanish and Turkish.
    3. Chinese, Japanese and Korean show no boxes on the tab or in the settings, whatever DovahHub's own language is.
    4. Load a save made with 0.3.3-beta: its fights' dates show in the chosen language too.
    5. Close and reopen DovahHub straight after loading: the tab shows DovahHub's own "Loading…" for a moment at most, in DovahHub's language, never English words from DovahDamage.

35. The 0.4.21 look options (DDA-40 to DDA-42), all off by default. Turn each on from the DovahDamage tab's Settings page:
    1. **Blocked hit label:** block a bandit's swing with a shield, then with a weapon, and have a mage's spell hit a ward. Each number shows BLOCKED (last, after any other label). Hits that aren't blocked don't. A blocked hit that merges with another keeps it.
    2. **Bigger standout hits** at 1.3: a sneak attack, a critical, an arrow to the head and a hit from `fMassiveDamageThreshold` are drawn bigger than a plain hit; a sneak critical to the head bigger still, but never past 2.5 times. Healing never grows. With hit combining off, land a plain hit and then a standout hit on the same target while the plain number is still up. The bigger number stays at the bottom and the older number clears it. Repeat with Arcade, and with the bigger hit landing first. At 1 nothing changes.
    3. **Mark damage you take:** the numbers over the player have a minus sign and drift down; healing on the player doesn't.
    4. **Keep targets' numbers apart:** fight three bandits standing close together. Numbers over different bandits don't sit on top of each other; the newer one glides up out of the way, never more than about three stack steps. One bandit's own numbers still stack as before. Nothing flickers.
    5. **Arc both ways,** with Animation set to Arc: numbers bend right and left in turn.
    6. With all five off again, the overlay looks as it did in 0.4.20.
36. Refusals and the reset (DDA-43, DDA-44):
    1. Set "High damage" below "Medium damage" on the Settings page: the page says each damage threshold must be above the one before, and the log line names the rule.
    2. The log line for any other refused value says which rule refused it.

37. The 0.4.22 pages and options (DDA-43, DDA-45 to DDA-47; needs DovahHub for the pages):
    1. **Foes:** fight a few kinds (draugr, bandits, a wolf). The Foes page lists them, most kills first, with the date of each first kill in the tab's language.
    2. **Arsenal:** hit with a sword, a bow and a spell. Each is listed with its damage and a bar of its share; burning ticks aren't put under a weapon.
    3. **DPS:** a fight's DPS shows on the Fights page. Fight, open the inventory for a while mid-fight, then finish: its DPS isn't dragged down by the time in the menu. Records shows the highest.
    4. **Readout:** turn on "Fight readout". During a fight the top right corner shows DPS, damage and time; a second after the fight ends it fades. With Chinese, Japanese or Korean as the language, "DPS" draws with no boxes.
    5. **Style:** choose Minimal, Arcade, High contrast and Default in turn. Each changes the numbers' look straight away and in `DovahDamage.ini`; change Number size afterwards and the row reads Custom.
    6. **Preview numbers:** press Preview. A burst appears in the middle of the screen and fades; the Overview's figures and the fight history don't change, and no fight starts.
    7. **Reset to defaults:** change a few settings, press Reset, choose Cancel: nothing changes. Press it again and confirm: everything is back to the defaults except the language, and the log has one line per setting.

For each case verify no stale number survives a save transition, no crash occurs when the HUD is unavailable, and the configured queue/active-number limits remain bounded.
