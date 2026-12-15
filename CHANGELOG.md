# 0.99.54-beta
Everything in 0.99.53-beta, and a round of fixes from a review of the code:
- Text that DovahHub cuts to fit (a life fact in Your Story, Ledger lines, notes, wheel names) is now cut on a whole character, so a name in another alphabet doesn't end in a broken one. A story saved with one cut in two loads.
- A home whose name isn't plain text (a mod's own bytes) no longer stops Homes loading its whole list from the save.
- Inventory, Magic and Crafting keys do nothing while a dialog or list is open over the tab.
- The Character card's Save works again if the card was closed mid-save, and a save that never answers gives up after 30 seconds.
- Loading another save, or starting a new game, now clears Loadouts, the Museum, the Family editor, a Homes note and a Story export that was waiting, so nothing from the last save shows in the next.
- Together counts your party as Companions lists it (Dovah Follower Control's followers included), not only by the game's teammate flag.
- On the phone page, an action waits until the game is free, and one that fails, or whose mod has gone, says it didn't work. A refresh asked for within 5 seconds of the last one now still happens.
- Two pages drawing coats of arms at once each get their own pictures back.
- A held D-pad direction stops repeating when DovahHub closes.
- On a mod's settings page: its phone layout never applies in the game, one key capture runs at a time, and a late answer for a section that was cleared shows nothing.
- Improving at a workbench or brewing a potion only says it worked when it did. Answering No to the game's question, or a brew that used nothing, says so.
- A recipe that lists the same material twice needs both amounts before it shows as one you can make.
- Equip on an item you only have worn copies of does nothing, and dropping several enchanted or tempered copies at once drops the right ones.
- A portrait or card picture waits until the person has been drawn for 4 frames in a row.
- A broken Scrapbook record in a save changes nothing, instead of keeping half of it.
- Dismiss works with Dovah Follower Control older than 0.9.2 again: its party members are dismissed through Follower Control, not left to the other routes.
- For mod authors: AddLibraryEntry and RemoveLibraryEntry give their real answer (no save, a bad entry, a full library, not found) when called from another thread, and an entry or key over the limit is refused, not cut.
- Behind the scenes: the Ledger, Loot, the Bestiary and the Wardrobe read the game on the game thread when an event comes from another thread; callbacks from PrismaUI and Magelight are caught if they fail; the self-test stops when a save loads; and a dozen smaller checks.

# 0.99.53-beta
Everything in 0.99.52-beta, and DovahHub loads on Steam's Skyrim 1.7.104 too:
- DovahHub now runs on Skyrim SE/AE 1.7.104 as well as 1.6.1170. On 1.7.104 it needs the SKSE build for 1.7.104 (2.3.1) and Address Library for SKSE Plugins with its 1.7.104 file. Every other game version still gets one line in DovahHub.log, and DovahHub stays off.

# 0.99.52-beta
Everything in 0.99.51-beta, the list of mod menus moves to LB and X on a controller, both controller combos are read from the pad itself, and a few smaller changes:
- The list of mod menus now opens with LB and X on a controller: hold LB and press X. It opened with Back and Start, which is also DovahPad's safety switch (Start and Back held for 3 seconds), so holding the pair did both. LB keeps doing what it does in the game, and so does X, apart from the press that opens or closes the list. Back and Start, and Back and Y, are still there to choose.
- If your DovahHub-Menu.ini still says Back+Start, the first start of this version changes it to LB+X, once, and DovahHub.log says so. If you choose Back and Start again afterwards, it stays.
- DovahHub and the list can't both open on LB and X. Choosing it for one while the other has it is refused with a note saying why, and nothing changes.
- If Chronicle opens on LB and X too, the list's settings and DovahHub.log say so.
- A DovahPad profile that keeps LB from the game (since DovahPad 0.2.4, most of its bundled profiles do) stopped LB and A, and the list's LB and X, from opening anything. DovahHub now also reads both combos straight from the controller through XInput, the way DovahPad's safety switch reads Start and Back, so it still sees them. A press it sees both ways opens or closes once, and only while the game is the window in front. The X of the list's combo is still kept from the game. A pad that isn't an XInput pad works as before, through the game's buttons, and so do Back and Start, and Back and Y.
- When a mod refuses one of its settings in DovahHub, the reason now shows under that setting and the setting goes back to what it was. Before, the page didn't say.
- A Magelight page with no key of its own, which only Magelight's own list (PageUp) opens, is now in the list of mod menus too, with a line under its name saying to open it from there. Magelight gives other mods no way to open it, so picking it says where it opens and opens nothing. You can pin or hide it like any other row, and a [RelayKeys] line in DovahHub-Menu.ini still gives it a key for the list to press.
- In Turkish, the Herald tab is now Arma.
- In Polish, Chinese and Korean, the Damage tab now has the word for damage in a fight, not the one for something broken.

# 0.99.51-beta
Everything in 0.99.50-beta, and one change to the list of mod menus:
- The headings in the list (Pinned, Mods, Hotkeys) are easier to tell apart from the mods. Each is now a dark band across the list with its name small and centred between two lines, and a mod's name over its hotkeys is a small caption. Only the mods and hotkeys can be selected, as before.

# 0.99.50-beta
Everything in 0.99.48-beta, a fix for a crash when starting a new game, and the fixes from a review of the whole mod. (0.99.49 was never released: it is all in here.)
- Starting a new game on Magelight UI could end the game during the load (a stack overflow in Magelight). DovahHub's Heraldry page failed as it started, and reporting that error to DovahHub.log is what crashed. Heraldry now starts as it should, and a page error is written to the log a moment later, outside the error itself, so an error in a page can no longer take the game down that way.
- The Heraldry tab works again on Magelight and PrismaUI: since 0.99.38 it stopped as it opened.
- Loadouts: a name in a language whose letters take more than one byte (Chinese, Japanese and Korean among them) could be cut in the middle of a letter at its 80-byte limit, and the next load then dropped every loadout and its key. Long names are now cut on a whole letter, and a save with one of those names loads with all its loadouts. If the loadouts had already gone and the game was saved after that, that save has none to bring back. Very long armour names in Your outfits are cut the same way.
- Loadouts: with 32 loadouts, saving one more with a key another loadout used was refused, but the other loadout still lost its key. It keeps it now.
- Your Story: two pictures taken after loading the same older save could share a file, so one save could show the other's picture or lose its own. Each picture now has a name of its own, and the pictures you already have still show.
- A portrait or map asked for just as a save loaded could stay blank until the game was restarted, and a portrait taken again while the old one was still being read could show the old one. Both are fixed.
- For mod authors: a capture started from another capture's onEnd, while a third capture replaced it, kept taking key presses. Starting a capture now ends every capture still on.
- For mod authors: DovahHub's copy of DovahStable_API.h is DovahStable 0.3.43's (a comment only).

# 0.99.48-beta
Everything in 0.99.47-beta, and the last piece of keeping the pictures out of a PrismaUI folder in Mod Organizer's overwrite:
- The pictures a mod takes of its 3D preview in DovahHub (today that's DovahStable's horse cards) can now go to SKSE\Plugins\DovahHub\pictures\modules, beside DovahHub's other pictures, instead of the page's folder. A mod gets this once it's updated to ask for it, and the first start after that moves the pictures it already took, with the same care as 0.99.45: nothing is removed until its copy is safe, the older of two different copies goes to pictures\older-copies, and files in a mod's own folder are only copied.
- Mods made for 0.99.47 or earlier, DovahStable 0.3.42 included, still save their pictures in PrismaUI\views\DovahHub\modules\<mod>\captures until they're rebuilt, and keep working as before. So with DovahStable installed, overwrite still gets that one PrismaUI folder for now.
- DovahHub's own self-test pictures go to SKSE\Plugins\DovahHub\pictures\modules\dovahhub, and the first start moves any old ones.
- For mod authors: API 1.1 in DovahHub_API.h (ModuleDesc::apiMinor, CaptureFolder, HasCapturesInPictures), and mod.showPicture and mod.loadPicture for a mod's page. MODULE-STYLE.md has the details.

# 0.99.47-beta
Everything in 0.99.46-beta, and before and after in the Wardrobe:
- Wardrobe, Companions: after Try on, the Try it on panel shows two pictures side by side. On the left is how they looked before, on the right the outfit. Dragging or zooming either one turns both. Take it off, saving or leaving the tab goes back to one picture.
- Your outfits gets the same after Equip, with how you looked before your first Equip there. It stays until you leave the tab or switch to Companions.
- Two chips under the pictures choose Side by side or Outfit only. DovahHub remembers your choice for the next visit (DovahHub.ini [Appearance] WardrobeBeforeAfter); the first time it's Side by side. The controller reaches both chips.
- This needs the previews from 0.99.46-beta: Magelight with GPU images. Elsewhere, or when DovahHub can't keep a separate copy of how they looked, the panel shows one picture as before.

# 0.99.46-beta
Everything in 0.99.45-beta, and the new people previews I built:
- On Magelight with GPU images, DovahHub now draws the people in its previews into its own picture instead of showing the game through a hole in the page. That covers People, Character, Companions, Wardrobe, Family and mods' previews. Nothing of the game shows around them, and the page can sit over them. DovahHub checks each time a page opens and each time a preview starts. Where GPU images aren't available (PrismaUI, or Magelight without them), the previews work as before.
- A person in a preview follows the real one's movement while the game runs: breathing, idles and head turns.
- While a page pauses the game, the person in a preview keeps playing the idle they were in, then picks up the real pose again when the game runs. If no plain looping idle matches, they hold still as before. DovahHub.ini [Preview] PausedIdle=0 turns it off.
- Portraits are taken from the preview's own picture.
- Companions: the first three rows of the list show each companion's face, drawn live, over their portrait or icon. A row keeps its portrait when the face can't be drawn: without GPU images, while that companion is in the large preview, or with DovahHub.ini [Preview] LiveFaces=0. The party card keeps its portraits.
- Full-body copies DovahHub no longer needs are let go safely, so a long session holds fewer of them. DovahHub.ini [Preview] FreeBodyCopies=0 keeps them until the game closes.
- If drawing a preview ever fails, DovahHub goes back to the old way for the rest of the session and says why in DovahHub.log.

# 0.99.45-beta
Everything in 0.99.44-beta, and what I changed so DovahHub stops filling a PrismaUI folder in Mod Organizer's overwrite:
- The pictures DovahHub makes while you play now go to SKSE\Plugins\DovahHub\pictures, beside DovahHub.ini. That covers portraits and saved heads with their notes, ranks and the wardrobe, the map's terrain, Your Story's photos. They used to go into the page's own folder, so under Mod Organizer they filled overwrite\PrismaUI, even if you play on Magelight.
- The first start after updating moves the pictures that are already there, and the map still counts as drawn, so it isn't drawn again. Nothing is lost. A file that can't be moved stays where it was and is tried again at the next start, and DovahHub.log says so. If both places have a file, the newer one is kept and the other goes to pictures\older-copies. Files that belong to a mod (DovahHub's own included) are only copied, never removed.
- The family tree, Homes, Your Story's photos and cover, the character card and the party card's preview in Set up now ask DovahHub for each picture. So a picture made in this session shows straight away instead of after a restart.

# 0.99.44-beta
Everything in 0.99.43-beta, and what I added so DovahPad's settings page can live in DovahHub:
- A mod's tab can put its own buttons in the prompt bar at the bottom, in both its controller and keyboard forms. LB and RB always stay the tab switch. B and Esc still close DovahHub unless the tab uses them.
- A mod's tab can read the next buttons you press, for example to set up a controller binding. While it does, DovahHub ignores those presses, so A clicks nothing and LB switches no tab. Hold B for two seconds, or press Esc, to stop. The prompt bar says so.
- With DovahPad 0.2.0 installed, its settings are a DovahPad tab under Integrations.
- DovahHub has no on-screen keyboard. Where a mod's page would need you to type a name, it makes one for you, such as a copied DovahPad profile.

# 0.99.43-beta
Everything in 0.99.42-beta, and the fixes from a second review I had done before the public beta:
- Wardrobe: saving a loadout, or changing your automatic outfits, while one of them had just been deleted could freeze the game. It now says the loadout or outfit no longer exists. Automatic outfits that point at a deleted outfit are cleared when the save loads.
- A change you made on a page just before loading another save (a wardrobe or loadout change, a mod's tab, Track on map, a phone's action) no longer runs in the save that loaded. It's dropped, and a mod's tab is told why.
- After a load that fails, DovahHub no longer brings in old records or runs its after-the-load work; it waits for the next load.
- A phone's quick action that has waited 5 seconds is dropped, even if the game becomes ready at that moment, and it's checked again just before it runs.
- The party card:
  - It shows when your only companion is a summon or your horse.
  - With a large, hurt party, members in danger who don't fit fold into "+N more" as flashing pips instead of being left off, and the whole card scales down if it would still pass its size limit.
  - It no longer fades for being idle while someone is hurt, and it starts counting again after a load.
  - Its key can't be one your loadouts or the loadout cycle use, and the choices in Set up leave those keys out. If DovahHub.ini gives it one anyway, your loadout keeps the key and the game tells you once after loading.
  - Leaving Set up no longer leaves a listener behind each time.
- Settings > Diagnostics shows a built-in feature as running only once it has really started, and a feature whose settings file can't be prepared still loads and saves its records.
- Settings no longer says the list of mod menus opens with Home, or checks keys against it, when the list isn't running.

# 0.99.42-beta
The first public beta of DovahHub with Damage, Mod menus and Heraldry built in. Everything in 0.99.41-beta, and what I fixed while getting it ready:
- A save made while the old DovahDamage.dll or DovahHeraldry.dll is still installed no longer gets a copy of Damage's or Heraldry's records from DovahHub. That copy hid what the old DLL recorded, so once you removed it, as DovahHub asks, the fights and arms recorded under it were lost.
- If one of the built-in features can't start (a mod folder whose name your system's code page can't spell, say), DovahHub.log says so and the others still start.
- Heraldry: a shield, cape or banner texture that can't be drawn is marked as failed instead of closing the game.
- The party card's key and DovahHub's open key can't be the same key any more. Settings doesn't offer the party card's key as the open key, and if DovahHub.ini has the two the same, the party card's key is cleared at the start. Before, the party card took that key's presses, so DovahHub didn't open from the keyboard and the party card's settings refused every change.
- The party card's preview in Set up picks its size for Auto from the rows it draws, as the game does, without counting members folded into "+N more".
- DovahHub.log names each switch on Settings > Features by its own name (it called the Mod menus and Heraldry switches "Damage numbers"). A value under [Features] that isn't true or false is logged as falling back to that feature's default. Damage logs the first 50 weapon hits of a session once, not again after every loading screen. Heraldry names DovahHub-Heraldry.ini instead of its old file.
- DovahHub.ini no longer gets the old GameRenderer key: the game draws every preview.
- The readme says Skyrim SE 1.5.97 and Skyrim VR aren't supported, lists the install steps, and ships in the zip with this changelog, as SKSE\Plugins\DovahHub-README.md and DovahHub-CHANGELOG.md.

# 0.99.41-beta
Everything in 0.99.40-beta, and the party card, the Companion HUD grown to hold a full party:
- The Companion HUD is now called the party card: Settings > People > Show party card. Your setting carries over; it is still `CompanionHUD=` under `[People]` in DovahHub.ini.
- The party card holds a full party. Each member has a portrait (or an initial), their level, health, magicka and stamina, and a mark while they fight, while their health is low, when they're downed, waiting or sent home, and which way they are when they're out of sight. Summons sit under whoever raised them, with their seconds left; a member's horse shows under them while they ride it or it fights. A member who dies stays, greyed, until you change cell.
- A full party never buries the screen: past Most rows the rest fold into "+N more", with a pip each for their health, and the card never takes more than 45% of the screen's height or 60% of its width. Followers who are waiting or at home share one line.
- Settings > People > Party card > Set up: a page of its own with every setting, a live preview and where the card sits on the screen. Show it always, in combat, when someone's hurt, or either; fade it when nothing's happening; vertical or horizontal; size, scale and opacity; show yourself, summons, mounts and away members; each line of a member on its own switch. With Damage on, a line of what each member dealt.
- Move and size puts the card over the game with outlines of the compass and the bars: drag it (it snaps to the edges and the game's HUD), or use the arrows or WASD, Q and E for its size, Tab for eight set places, L for its layout, Enter to keep it and Esc to leave it as it was. On a controller: the stick or the D-pad, LB and RB, X, Y, A and B.
- A key of your own (Settings > People > Party card > Show or hide key): press it to hide or show the card until you load, hold it for a second for Move and size.
- Its settings are saved under `[CompanionHUD]` in DovahHub.ini. While the card is off it reads nothing from the game, as before.

# 0.99.40-beta
Everything in 0.99.39-beta, and the tidy-up after bringing the Dovah suite's features into DovahHub (the fifth step):
- Settings > Diagnostics no longer looks for DovahDamage.dll or DovahMenu.dll. It lists Damage, the list of mod menus and Heraldry as built in, each saying whether it's running or turned off. An old DLL that's still installed and connects to DovahHub shows on a row of its own.
- Mods that use DovahDamage's API (such as Minipets) find it as soon as DovahHub has read its features at the game's start, not only once the game's data has loaded. It still answers nothing while Damage is off, and its counters answer "not ready" until Damage starts.
- The readme says the built-in features are part of DovahHub.dll, and where the font licences and font tools are.

# 0.99.39-beta
Everything in 0.99.38-beta, and the fourth step of bringing the Dovah suite's features into DovahHub, which stays switched off for now:
- DovahHubKeepsakes.esp ships with DovahHub, a light plugin for that step: keep it ticked.
- ESLifier: DovahHub.dll now looks for SkaldsMail.esp.

# 0.99.38-beta
Everything in 0.99.37-beta, and DovahHeraldry built in (the third step of bringing the Dovah suite's features into DovahHub):
- Heraldry is now part of DovahHub: the Herald tab is the last tab under Character, with your arms, the arms of everyone you know, and the shields, capes, tabards, barding and banners you make at the forge. It is on for a new install.
- Settings > Features has a new switch, Heraldry. A change takes effect the next time you start the game. With Heraldry off, the forge shows none of its recipes, and what you already made stays in your inventory.
- DovahHeraldry.esp ships with DovahHub under the same name and form IDs, so the pieces in your saves stay: keep it ticked.
- Your DovahHeraldry settings come with you: DovahHub copies DovahHeraldry.ini once, to DovahHub-Heraldry.ini beside DovahHub.ini. Saves made with DovahHeraldry keep their arms, banners and grants: DovahHub reads them from the save on the first load and saves them as its own from then on.
- Untick the old DovahHeraldry mod in your mod manager. While its DLL is still installed, DovahHub leaves Heraldry off and says so once in game. Mods that use DovahHeraldry's API find it in DovahHub.

# 0.99.37-beta
Everything in 0.99.36-beta, and DovahMenu built in (the second step of bringing the Dovah suite's features into DovahHub):
- DovahMenu's list of mod menus is now part of DovahHub. Home (or Back and Start on a controller) opens it, as before: pick a mod to open its menu, press one of its hotkeys, pin or hide rows. It is on for a new install and needs Magelight UI; on PrismaUI, Settings > Features says it needs Magelight and it stays off.
- A mod whose menu is on DovahHub's Mods tab now has a Settings button on its row in the list, which opens DovahHub on the Mods tab at that mod.
- Settings > Features has a new switch, Mod menus. A change takes effect the next time you start the game.
- Your DovahMenu settings come with you: DovahHub copies DovahMenu.ini once, to DovahHub-Menu.ini beside DovahHub.ini. Other mods' dovahmenu.json files, the routes in Data\SKSE\Plugins\DovahMenu\routes and the built-in Devotion and Crown's Ledger routes work as before, and mods that use DovahMenu's API find it in DovahHub.
- Untick the old DovahMenu mod in your mod manager. While its DLL is still installed, DovahHub leaves the list off and says so once in game.
- With Magelight UI 1.11, DovahHub has its own entry in Magelight's mod list (PageUp). A mod page that is only in that list, with no key of its own, isn't in DovahMenu's list: Magelight gives other mods no way to open it yet, so DovahHub.log names it and you open it from PageUp.

# 0.99.36-beta
Everything in 0.99.35-beta, and DovahDamage built in (the first step of bringing the Dovah suite's features into DovahHub):
- Damage is now part of DovahHub: your combat record (fights, records, followers, Foes and Arsenal) is on Journey > Damage, and the numbers over the people you fight are drawn as before. It is on for a new install.
- Settings has a new Features section at the top. Damage can be turned off there, and "Show damage numbers" on its own, to use another mod's numbers and keep the record. A change takes effect the next time you start the game; turning Damage off keeps what it has saved.
- Your DovahDamage settings come with you: DovahHub copies DovahDamage.ini once, to DovahHub-Damage.ini beside DovahHub.ini.
- Saves made with DovahDamage keep their fight history: DovahHub reads it from the save on the first load and saves it as its own from then on.
- Untick the old DovahDamage mod in your mod manager. While its DLL is still installed, DovahHub leaves Damage off and says so once in game.
- The Bestiary's race records and Now read Damage inside DovahHub. Other mods that read DovahDamage's numbers (such as MiniPets) find them in DovahHub once their own updates for this are out; until then they show nothing from Damage.

# 0.99.35-beta
Everything in 0.99.34-beta, and five fixes from the pre-release code review:
- DovahHub runs on Skyrim SE/AE 1.6.1170 only. On any other game version, Steam's 1.7.104 included, it now writes one line to DovahHub.log and stays off, instead of possibly closing the game at start.
- A call from another mod's tab that was still waiting when a save loaded is now turned down, instead of running in the save that just loaded.
- The Library no longer shows a Keepsakes shelf for an add-on that has been removed. Its entries are kept and come back if the add-on is installed again.
- On a phone or tablet, a quick action's confirm prompt now closes if the game moves to another save, and a confirmed action always goes with the save it was asked on.
- The Wardrobe only records one of your pieces as moved to a follower once it has actually arrived, and keeps a record if a piece didn't come back on Restore.

# 0.99.34-beta
Everything in 0.99.33-beta, and three fixes from the in-game test pass:
- With a controller, D-pad Down in Settings no longer stops at "Import older wardrobe and rank choices". When there is nothing more to pick below, Down now scrolls the page on, so the Diagnostics list underneath can be read to the end. This works the same on every page.
- With DovahHeraldry installed, "Everyone's arms" now has its own People tab, Arms, beside Family, and the Family tab shows only the tree. Without DovahHeraldry, nothing changes.
- The Family header now says "1 spouse" and "1 child", with the right singular or plural in every language, instead of "0 spouses · 1 children".

# 0.99.33-beta
Everything in 0.99.32-beta, and the next step in splitting DovahHub's code into smaller parts. Nothing should look or play differently:
- The Inventory tab's list and the Magic tab are now their own parts of the plugin, unchanged.
- The Mods tab is now its own page script, unchanged.

# 0.99.32-beta
Everything in 0.99.31-beta, and the next step in splitting DovahHub's code into smaller parts. Nothing should look or play differently:
- The Character sheet and the Legacy of the Dragonborn museum markers and Museum tab are now their own parts of the plugin, unchanged.
- The Crafting tab is now its own page script, unchanged.

# 0.99.31-beta
Everything in 0.99.30-beta, and one fix:
- With a controller, moving the highlight onto a book in the Library no longer closes DovahHub and opens that book in the game (or, for another mod's keepsake, jumps to that mod's tab). This came in with 0.99.29; now only picking a book opens it, as before.

# 0.99.30-beta
Everything in 0.99.29-beta, and the next step in splitting DovahHub's code into smaller parts. Nothing should look or play differently:
- The Mods tab, the Ledger, the freeze checks and how the game's own text is looked up are now their own parts of the plugin, unchanged.
- The Alchemy tab is now its own page script, unchanged; the page still remembers which mode and entry were selected.

# 0.99.29-beta
Everything in 0.99.28-beta, and the next step in splitting DovahHub's code into smaller parts. Nothing should look or play differently:
- The Map's layers and trail are now their own part of the plugin, unchanged.
- The Library, Museum and Character tabs are now their own page scripts, unchanged; the page still remembers which book was selected.

# 0.99.28-beta
Everything in 0.99.27-beta, and the next step in splitting DovahHub's code into smaller parts. Nothing should look or play differently:
- How quest and location names and text are worked out, and the Journey log, are now their own parts of the plugin, unchanged.
- The Quests tab is now its own page script, unchanged; the page still remembers which quest was selected.

# 0.99.27-beta
Everything in 0.99.26-beta, with the Companion HUD, the save-change fixes and the fixes from the 25 Nov code review:
- New, off by default: Settings > People > Show Companion HUD. On Magelight, a small strip shows your nearby followers' portraits and their health, magicka and stamina while you play. It stays out of menus and load screens and never takes the controller.
- A phone action, a loadout change or an outfit change started in one save can no longer finish in the next one after a load; a dropped phone action says why. A phone's Now page clears when the save changes, and a tap on a page still showing the last save is refused.
- What they told you and Together no longer lose their whole history in a very long playthrough. Each now keeps within its co-save size (the oldest lines go first; everyone's first words and first moments stay), where a record over the size used to be left out of the save, so the next load had nothing.
- On Magelight, a big tab (a late-game People list, an add-on's page) is sent in small parts the page puts back together, so it can't arrive empty.
- The phone's Now page keeps its quick-action buttons through updates: a tap during an update still works, and the controller highlight stays on the action. Turning a device's Actions on or off reaches its open page at once.
- Phones no longer receive the access code or the list of paired devices. Wrong pairing codes are also limited overall (30 in 10 minutes pauses pairing, shown in Settings).
- Steadier in rare cases: an add-on folder with an unusual name, an add-on page that can't be read (no more endless "Loading..."), a self-test while a mod unregisters, a creature preview after changing form, settings written just before a power cut, the character card drawn twice, add-on drop-downs in DovahHub's own markup, and one add-on's bad row emptying the others.

# 0.99.26-beta
Everything in 0.99.25-beta, and the next step in splitting DovahHub's code into smaller parts. Nothing should look or play differently:
- The game clock and dates, item categories, form keys, the Now snapshot for phones and add-on item icons are now their own parts of the plugin, unchanged.
- The Bestiary tab is now its own page script, unchanged; the page still remembers which creature was selected.

# 0.99.25-beta
Everything in 0.99.24-beta, and the next step in splitting DovahHub's code into smaller parts. Nothing should look or play differently:
- The page's shared state, the optional tabs and the portrait store, and how pictures reach the page are now their own parts of the plugin, unchanged.
- The Loot tab is now its own page script, unchanged.

# 0.99.24-beta
Everything in 0.99.23-beta, and the next step in splitting DovahHub's code into smaller parts. Nothing should look or play differently:
- Where DovahHub's page and portraits live on disk, and which actions an inventory item allows, are now their own parts of the plugin, unchanged.
- The Journey log, Stats and Skills tabs are now their own page scripts, unchanged.

# 0.99.23-beta
Everything in 0.99.22-beta, and the first step in splitting DovahHub's code into smaller parts. Nothing should look or play differently:
- What the game knows about a person (whether you've talked, their relationship and faction titles, their hold) is now its own part of the plugin, unchanged.

# 0.99.22-beta
Everything in 0.99.21-beta, and every dialog, list and picker on the page follows one set of rules:
- Escape closes only what opened last. A dropdown opened inside a dialog closes first and the dialog stays; the game's own question still waits for one of its buttons.
- Closing DovahHub closes an open dropdown, key capture or add-on question first, as before.
- The controller works as before: B closes each dialog, and the full pad walk and dropdown checks pass.

# 0.99.21-beta
Everything in 0.99.20-beta, and DovahHub's waiting and file writing tidied. Nothing should look or play differently:
- Everything DovahHub waits for (a refresh a moment later, a retry, its regular checks) runs on one timer, not a thread each, so a busy session no longer piles up sleeping threads.
- Portraits, cards and Scrapbook pictures are written a few at a time on shared workers, and the map is built one at a time.

# 0.99.20-beta
Everything in 0.99.19-beta, and what happens when a save changes now lives in one place. Nothing should look or play differently:
- Every step DovahHub takes before a load, after it, on a new game and when the save data is reset runs from one list, in the same order as before. A step that fails is written to DovahHub.log and the rest still run, so one fault can no longer leave the last save's data behind.

# 0.99.19-beta
Everything in 0.99.18-beta, and the edge between DovahHub and the outside made safe in one place. Nothing should look or play differently:
- A number the game or a mod breaks (a modded value that isn't a number) shows as 0 on Collections, Bestiary, Journey, Loot and the crafting pages, instead of stopping the whole page update.
- A fault inside DovahHub while the game saves or loads, or while DovahMenu, DovahWheel, Chronicle, DovahHeraldry or an MCM page calls in, is written to DovahHub.log and skipped, instead of ending the game.

# 0.99.18-beta
Everything in 0.99.17-beta, and a full pass over crashes, save data, web access and the controller:
- Wardrobe outfits no longer carry over onto people in the next save or a new game; each load puts the game's own outfits back first. A wardrobe change asked for while a save is loading is refused (the page says to wait) instead of landing in the wrong save or emptying the saved wardrobe.
- Fewer ways to crash: creature previews that fail part-way are kept instead of freed while the game still uses their parts; the MCM page waits for a message box on the game's own thread; a mod's setting of the wrong type, a bad number, or text in an older Windows encoding no longer takes the game down; enchanting, MCM lists, wheels, long Atlas trails and big Story records are all checked; item previews leave the game's 3D alone under a loading screen.
- Add-ons: one that unregisters is never called again mid-call; DovahMenu learns DovahHub's host and hotkey once they're known; a remote add-on call always gets an answer, and carries the language.
- Loadouts keep a shield's or torch's enchantment and temper, and offer them only for the left hand. Trading and gifts refuse a negative count. Dismiss, Wardrobe, People and Homes use the same party check as Companions.
- Web access: large or malformed requests are refused before they are read; turning it off no longer pauses the game; served files stay inside the page folder; a browser on this PC is no longer treated as a phone for add-on calls; settings for phones can't bring back a revoked device. A device paired before 0.99 pairs again with the code. Pictures and add-on pages are read a few at a time, however many a page asks for.
- Controller: focus comes back to the right place after a dropdown, dropdowns close with DovahHub, the triggers have a small dead zone, key capture can't be stolen by another control, and dialogs, the card and confirm boxes hold the controller while open.
- A remade portrait shows at once. Dropdowns keep their style. The browser's connection banner shows before the page has loaded, and stops retrying when refused.
- DovahHub.ini is written in one step, so a crash mid-save leaves the last good settings.
- Settings > Integrations > OStim says what the switch does: it counts encounters on Relationships and never changes anyone's rank (all ten languages).

# 0.99.17-beta
Everything in 0.99.16-beta, and:
- The debug file (DovahHub.pdb) still ships, so a crash log can name the functions it went through, but neither it nor DovahHub.dll names a folder on the machine that built them any more. The log lines that give a source file now show it as \src\DovahHub\..., and the DLL finds its debug file beside it by name. Nothing changes in the game.

# 0.99.16-beta
Everything in 0.99.15-beta, and:
- The source repository names no folder on any one machine: the tests and tools find what they need beside the checkout or through environment variables, listed in the README. Nothing changes in the game.

# 0.99.15-beta
Everything in 0.99.14-beta, and:
- Saving no longer crashes when a mod in your load order has names or a file name in an older Windows text encoding (Russian, Polish, Czech and other accented names). DovahHub wrote such text into its save records as it was, and the encoder stopped the save. A character it can't read is now kept as a placeholder instead. Saves from earlier betas load as before.
- A page call that fails is now written to DovahHub.log and dropped, on Magelight and on PrismaUI, instead of being able to take the game down.
- The Atlas trail: a very long session with no load could save more map points than the next load accepts, losing the whole trail. The current session now gives way too, keeping the places it crossed.
- The README and the third-party notices are complete for the public release, and the host versions are stated: Magelight UI 1.9.3 or later, or PrismaUI 1.5 or later.

# 0.99.14-beta
Everything in 0.99.13-beta, and:
- Coming back after the game runs short of video memory: Magelight lets go of hidden pages when the game is over its video-memory budget, and loads them again later. DovahHub now comes back whole: your theme, your settings as saved, every add-on tab (Chronicle, DovahDamage, DovahWorks, MiniPets, DovahHeraldry and the rest) with its own state, and the tab you were on. If it was open, it opens again where you were and the controller works; if it was closed, it stays closed. Its setup no longer runs twice each time. The same on PrismaUI.
- Add-on tabs hear that they're shown only when DovahHub is on screen, not while it's closed.

# 0.99.13-beta
Everything in 0.99.12-beta, and:
- Companions: each time the Companions list is read, DovahHub.log has one line for each person who could be a companion: whether they count as following, what decided it (Follower Control's own answer, its party, or the game's follower faction without it), and whether they're loaded near you. Follower Control's party members who aren't loaded near you get a line too, saying they aren't listed.

# 0.99.12-beta
Everything in 0.99.11-beta, and:
- Dropdowns: every dropdown on DovahHub's pages is now a button that opens DovahHub's own list, never the game's plain system list: Settings, Story, Family, Wardrobe, Loadouts, the Map, the Atlas, wheels, and the settings DovahHub shows for other mods. On a controller, A opens it, the D-pad moves in it, A chooses, B closes; closed, the D-pad moves past it.
- Settings: every setting saved from DovahHub is written to DovahHub.log once, with its old and new value.
- Family: "Find another parent" sets the person you pick as the other parent (it set them as the family member). In languages other than English, the alchemy lab's first rail button shows every ingredient again, and a preview that couldn't load says why.

# 0.99.11-beta
Everything in 0.99.10-beta, and:
- Dropdowns on a controller: A on any dropdown opens its list, on DovahHub's pages, on the settings it shows for other mods (such as Follower Control's "Relax in safe places") and on add-on pages. Up and Down move in the list, A chooses and saves once, B closes it with nothing changed. A closed dropdown never changes under the D-pad, the arrow keys or a typed letter, and the highlight moves past it like any other control. Add-on pages can use the same list (window.DovahHubChoices).
- The zip carries DovahHub.pdb, the debug file of the DLL beside it, so a crash log can name the code.
- The DLL's file version reads 0.99.11.0, numbers only.

# 0.99.10-beta
Everything in 0.99.9-beta, and fixes from playing it:
- Relationships: someone is a Lover only by the game's own rank, a marriage, or your choice. An OStim encounter no longer makes anyone a Lover; they're listed under their own rank.
- Ranks: a rank changes only when you choose one. The rank button opens a list; only choosing in it (a click, Enter, or A) changes the rank. The mouse wheel, the keys, the stick and moving between people never do. A new rank of your own starts empty and moves nobody, and the game's ranks (Lover and the rest) are always kept.
- People's Stock: only real items, each with its name; no "<Missing Name>" entries, and no price shown where the game gives none (never -1).
- Companions: with Dovah Follower Control, those it says are following you (its party, and followers with their own AI such as Serana or Inigo while they follow); not someone with a job of their own, such as a steward. Without it, only followers in the game's follower faction who are with you. People's Following tag matches.
- The zip carries the notices of the code DovahHub includes (DovahHub-THIRD_PARTY_NOTICES.txt) and only DovahHub's own files.

# 0.99.9-beta
Everything in 0.99.8-beta, and People:
- Roles: trainer, merchant, fence, innkeeper, follower, can marry and in a quest, as filters beside the others and as tags in the list. They come from the game's own factions and records, never from names. A trainer's page says what they teach and up to which level; a merchant's, when they trade.
- Quest people: everyone the journal's active quests point at is listed, with the quest's name, even before you've met them (tagged Not met).
- Stock: a merchant's stock, look only, with enchantment, potion and scroll effects (ingredients show none: those are yours to find). With People inventories on in Settings, anyone's own inventory too. Nothing is ever taken, moved or bought.
- Find item: search every merchant you know by name or effect ("robe", "fortify alteration"), and people's inventories when that setting is on. Each result says who has it and where.
- Track on map: marks the person on DovahHub's Map, and on the game's compass and world map with a quest marker. Other quests' markers are hidden while you track and come back when you stop. This needs DovahHub's first plugin, DovahHub.esp (ESL-flagged: it doesn't use a load order slot). Stop tracking before you remove DovahHub; if you didn't, set your quests active again in the journal.

# 0.99.8-beta
Everything in 0.99.7-beta, and:
- Game work never runs off the game thread. When the frame hook isn't running (it couldn't be installed, or frames stopped reaching it), the work waits until a UI task finds itself on the game thread, or frames come again; it used to run anyway after a few tries. What waits is bounded; past it new work is refused (said once in the log), never run. The game-thread header (src/api/DovahGameThread.h) is the one every Dovah mod copies.
- A device signed out of web access stops getting updates at once. Its open page used to keep receiving them until it reloaded. The same for a new access code or key, a device pushed out by a new pairing, and the home network turned off. This PC's browsers are unaffected.
- The release is built with xmake's folders and the compiler's temporary folder outside the user's own folder, from clean, and every zip is checked for a user-folder path or the builder's name.

# 0.99.7-beta
Everything in 0.99.6-beta, and:
- The D-pad on every page: Up and Down go by rows everywhere, as Settings has since 0.99.2. On Integrations > Follower Control, Down no longer stops at "Relax in safe places" (a wide dropdown over narrow ones). After A on a dropdown or number, Left and Right change it and Up and Down leave it for the next row, on every page. Left and Right are as before. Relationships, the skill sky and the family tree keep their column moves.
- Known limits:
  - Inside an interior that isn't loaded, the door out may not be known; the Location picture uses the location's map marker instead.

# 0.99.6-beta
Everything in 0.99.5-beta, and:
- People, Location: the picture is now a crop of DovahHub's own map of that world, centred on where the person is, with a pin. Inside, it shows the door out of that interior, with the interior named under the picture; failing that, their location's own map marker. With nowhere known (a dragon's "Unknown location"), or a world DovahHub has no map of, there's no picture and no Show on Map. The Map's location details use the same crop. The stock location pictures are gone.
- The self-test gains people.place.known and people.place.unknown.
- Known limits:
  - The pictures come from DovahHub's own map renders, so a world shows one only once its map has been drawn (the first time a save is loaded with that world's mods).
  - Inside an interior that isn't loaded, the door out may not be known; the location's map marker is used instead.

# 0.99.5-beta
- Wardrobe, Castle and Cold: two more situations beside Town, Home and Bed. Castle is a jarl's palace or keep, and uses Town's outfit when it has none of its own. Cold is outdoors in rain or snow, or anywhere outdoors in a region whose weather is mostly snow. Where more than one fits, the first wins: Bed, Castle, Home, Town, Cold, then Everyday. Followers wear their Everyday outfit in every fight.
- Wardrobe, Random: a situation can hold several outfits. With Random on, one is picked each time that situation begins, and Another (the dice beside the situation they're in now) picks a different one at once.
- Wardrobe, empty slots: a setting for what dressed people may wear where their outfit has nothing: everything, everything but headgear (the default), or the outfit only. Gear another mod puts on there comes off the next time they're dressed: after a trade or gift, when their area loads, and when a save loads. It stays in their pack; shields are never taken off.
- Wardrobe, better copies: give someone you dress a better copy of a piece they wear (the same armour, enchanted or tempered higher) and they wear it in its place once the trade or gift closes. The outfit itself doesn't change.
- Wardrobe, who can be dressed: followers and your spouse, friends, and everyone else can each be Full, Save only (save what they wear as an outfit, but not change it) or Off. By default: Full, Save only, Off. Children never; only unique characters, as before. The Who list shows friends and others nearby by these settings, and says why someone can't be dressed.
- Wardrobe, your own pieces: give a follower or your spouse your own copies of pieces in their outfits instead of the outfit making new ones. They keep their enchantments and tempering, are saved with the game, and stay theirs through every re-dress and load. Quest items are never listed, and favourites stay with you unless you turn that off. Restore their own clothes asks whether your pieces come back to you or stay with them.
- The self-test gains wardrobe.situations, wardrobe.emptyslots and wardrobe.move, on the first follower nearby, who is put back as they were.
- Other mods still see four situations: Castle is sent as town, Cold and fights as everyday. DovahHub_API.h is unchanged.
- Known limits:
  - A Kill Log entry from before 0.99.0 takes its race key from its first kill on 0.99.0. If it already held kills of two races with one name (a vampire Nord and a Nord), those stay together in it.
  - Assets prices the vanilla homes by their English names, so in a game in another language they show without a price.
  - A phone's quick actions wait while you're in dialogue or a menu, and give up after 5 seconds.
  - The self-test checks for leftover menus and fights only between modules, not between one module's own steps.
  - Castle needs Skyrim.esm's LocTypeCastle keyword on the location; a palace another mod adds without it counts as Town.
  - Your own outfits (Your outfits) keep their four situations: Castle is Town for you, and Cold is Everyday.

# 0.99.4-beta
- The suite self-test: a fight one module's test leaves running no longer spoils the modules after it. Before each module's turn, DovahHub checks whether you or a follower is in combat. If so, it waits up to 10 seconds for the fight to end, writing "waiting for combat to end (left by module X)" and who is fighting to the run's file and DovahHub.log. If the fight doesn't end, the module starts anyway and the log says so, so the module's own reason shows. The wait is not a FAIL and isn't counted in either module's time.
- Known limits:
  - A Kill Log entry from before 0.99.0 takes its race key from its first kill on 0.99.0. If it already held kills of two races with one name (a vampire Nord and a Nord), those stay together in it.
  - Assets prices the vanilla homes by their English names, so in a game in another language they show without a price.
  - A phone's quick actions wait while you're in dialogue or a menu, and give up after 5 seconds.
  - The self-test checks for leftover menus and fights only between modules, not between one module's own steps. It waits for a fight to end but never ends one itself; with the game paused a fight can't end, so it gives up after 10 seconds.

# 0.99.3-beta
- The suite self-test: a game menu one module leaves open no longer spoils the modules after it. Half a second after each module's turn, DovahHub looks for the Journal Menu or any menu that pauses the game and wasn't open when the run started. It closes it, writes "module X left <menu> open", and counts a FAIL (menu.left-open) for that module. The next module starts once the menu has gone. The console and the game's loading and main-menu screens are never counted. DovahHub.log lists the menus open when the run started.
- Known limits:
  - A Kill Log entry from before 0.99.0 takes its race key from its first kill on 0.99.0. If it already held kills of two races with one name (a vampire Nord and a Nord), those stay together in it.
  - Assets prices the vanilla homes by their English names, so in a game in another language they show without a price.
  - A phone's quick actions wait while you're in dialogue or a menu, and give up after 5 seconds.
  - The self-test checks for leftover menus only between modules, not between one module's own steps.

# 0.99.2-beta
- Settings with a controller: Up and Down on the D-pad now always go to the next or previous row. Before, Down stopped at Theme, because the row under it starts further left, and only Left got past it. Left and Right stay in their row (the open chord's two buttons, a paired device's Actions and Revoke, the DovahHub screens ticks).
- After A on a dropdown in Settings (language, theme, the open chord, the open key), Left and Right change it and Up or Down moves on to the next row. A on the web port, then Left and Right, steps the number; the new port is used once you leave it (A, B or Down), not at every step.
- Known limits:
  - A Kill Log entry from before 0.99.0 takes its race key from its first kill on 0.99.0. If it already held kills of two races with one name (a vampire Nord and a Nord), those stay together in it.
  - Assets prices the vanilla homes by their English names, so in a game in another language they show without a price.
  - A phone's quick actions wait while you're in dialogue or a menu, and give up after 5 seconds.

# 0.99.1-beta
- A dungeon run for the Ledger's Best hauls now survives a save and load in the middle of it: load a save made inside the dungeon and the run carries on, and counts when you come out. Saves made outside a dungeon, and saves from 0.99.0, load with no run open, as before.
- People previews (Character, People, Companions, Family, Wardrobe, and mods' previews of people and creatures) are lit by neutral daylight instead of the inventory's tinted light, so fair hair and skin look as they do in the world. Only the preview's lights change: the game's own item menus and DovahHub's item previews keep the game's light. DovahHub.ini [Preview] PersonLight=game puts the old light back, and PersonLightBrightness (1.0, from 0.5 to 2) makes it brighter or darker. DovahHub.log names the light in use.
- The self-test brings its preview box into view before using it. Before, a box below the visible part of Settings was never drawn, so its capture failed. Leaving a tab with a 3D preview passes when nothing is drawn over Settings. A copy kept hidden for a quick return is fine.
- A picture a mod asks for (CapturePreview) that can't be taken now says why, in DovahHub.log and to the mod: for example, its box isn't on screen. A mod's capture still waiting when a portrait was asked for is now answered instead of waiting for ever.
- The self-test gains a step for the preview light.
- Known limits:
  - A Kill Log entry from before 0.99.0 takes its race key from its first kill on 0.99.0. If it already held kills of two races with one name (a vampire Nord and a Nord), those stay together in it.
  - Assets prices the vanilla homes by their English names, so in a game in another language they show without a price.
  - A phone's quick actions wait while you're in dialogue or a menu, and give up after 5 seconds.

# 0.99.0-beta
- **Loadouts.** Wardrobe > Loadouts saves what's in your hands (weapons, shield or torch, spells, a shout, ammo, and an outfit if you want one) and puts it all back on with one click, a key, or a DovahWheel slice (one per loadout, with DovahWheel 0.7.7 or later). A loadout can be temporary: the next time you sheathe, your hands go back to what they held before. Anything you no longer carry is left out, and it tells you what. In the middle of a swing, staggered, in a kill move, or on horseback with something that can't be used mounted, it says why instead.
- **The Ledger**, under Journey: every change to your gold, sorted into trade, training, fines, loot, finds, rewards, payments and more, with a balance chart and each day's spending. Buying and selling in one visit to a merchant shows as one entry. Passing 10,000 and 100,000 gold, and each new biggest purchase, go to Your Story. Assets shows your homes and what you carry, with your net worth, and Best hauls shows your best dungeon runs: the gold found plus the value carried out, minus what you spent trading the day before going in. Older entries roll up into daily totals so the save stays small.
- **The Map's layers.** A layers panel on the Map: Your Story's places, your homes, your trail (where you've walked, one route per play session, older ones fainter), and where you fight (a glow where your kills were, stronger where you killed more). A Parchment switch draws the map in ink on old paper. Journey > Sessions lists your play sessions and shows any route on the map. Other mods can add their own layers.
- **Phones and tablets.** On a phone, DovahHub fits the screen and can be added to the home screen. A new Now page shows your health, magicka and stamina, active effects, followers, the current fight and the latest Your Story moments, live. Each paired device now has its own name and pass, in Settings > Web access, where you can revoke it or let it act. Devices are read-only until you allow them. A device that may act gets quick actions (your loadouts, and actions other mods offer); while you're in dialogue, a menu or a load, they wait (up to 5 seconds) or say why they can't run.
- Devices paired with 0.98.8 stay paired, read-only.
- **The Family page's gallery.** With a DovahHeraldry that supports it, the arms of everyone else given arms (you, your followers, anyone else) show under the family tree, each with its caption and blazon and a button to edit them on the Herald tab.
- The Kill Log keeps foes that share a name but not a race apart (a vampire Nord bandit and a Nord bandit), from your first kill on 0.99.0.
- The self-test gains a step for each new piece: the new save records read back, one wheel slice per loadout, the map's pins, the Now snapshot, the paired devices, the Kill Log's foe keys, a timed pan of the map with its layers on, and the Ledger page.
- For mod authors: SaveLoadout, EquipLoadout, GetLoadoutsJson and kMsgLoadoutChanged (`HasLoadouts`); SetRemote (`HasRemote`); AddMapLayer, AddLedgerEntry and GetMapPinsJson, the "now" and "ledger" section tabs, and the Bestiary's foe keys, also in GetBestiaryJson (`HasAtlas`); the "familyGallery" section tab (`kHostWithFamilyGallery`), in DovahHub_API.h.
- Known limits:
  - A Kill Log entry from before 0.99.0 takes its race key from its first kill on 0.99.0. If it already held kills of two races with one name (a vampire Nord and a Nord), those stay together in it.
  - A dungeon run for Best hauls doesn't survive a save and load in the middle of it.
  - Assets prices the vanilla homes by their English names, so in a game in another language they show without a price.
  - A phone's quick actions wait while you're in dialogue or a menu, and give up after 5 seconds.

# 0.98.8-beta
- Web access is safer on the home network. DovahHub now refuses any connection from outside your home network, and a phone or tablet that pairs gets its own signed pass instead of the access code itself.
- **Phones and tablets you paired before need to type the access code once more after updating.** Your browser on the same PC doesn't need to.
- Checked with the build and the native, source and browser tests.

# 0.98.7-beta
- When you're married, your card on the Family page shows the couple's coat of arms from DovahHeraldry; otherwise your own.
- Other mods can add their own rows to the Family page's details for a spouse or child, and any mod's rows on DovahHub's pages can now be buttons. For mod authors: AddSection "family" and row actions, in DovahHub_API.h.
- In the Skyrim colour themes, mods' panel corners are wholly in the theme's colour, and mods' dropdown arrows match DovahHub's own.
- Checked with the build and the native, source and browser tests.

# 0.98.6-beta
- With DovahHeraldry 0.4.23 or later, the Family page shows your spouse's and children's coats of arms in a corner of their portraits, as it already did for you. Anyone DovahHeraldry has no arms for shows none, and they change when your arms change.
- Checked with the build and the native, source and browser tests.

# 0.98.5-beta
- Mods with a page in DovahHub can show an item's icon, the same one DovahHub's own lists use. For mod authors: `mod.itemIcon(element, formKey)`, in MODULE-STYLE.md.
- The way DovahHub (and every Dovah mod) runs its work on the game's main thread now also works on Skyrim SE 1.5.97 and Skyrim VR, not only AE. Where it can't find what it needs, it says why in the log and uses the old way, as before. For mod authors: DovahGameThread.h.

# 0.98.4-beta
- Nothing changes in the game. DovahHub's code is now in one file per part of the hub (People, the Bestiary, the wardrobe, previews, settings and so on) instead of one very large file, so later fixes are smaller and easier to check.
- DovahHub.log names those files where it used to say main.cpp (for example in the game-thread pump's slowest-job lines).

# 0.98.3-beta
- With DovahDamage 0.4.5 or later, the Bestiary shows its record for the selected foe's race: how many of that race you've killed, the damage you've dealt them and taken from them, your biggest hit and your first kill. Without DovahDamage the Bestiary looks as before.
- Other mods can read your character's family from DovahHub's Family tab: your spouse and children, with their life stage and, where Fertility Mode records it, birth order. DovahHeraldry uses it for family arms. For mod authors: GetFamilyJson and kMsgFamilyChanged in DovahHub_API.h (`HasFamily`).

# 0.98.2-beta
- 3D previews built from a creature's records (a mod showing a horse that isn't nearby, or in a different coat) are now let go when they're no longer used, instead of staying in memory for the whole session. Each mod keeps its 8 most recent for quick reuse, so mods can show as many horses and coats as they like. Copies of people and creatures standing nearby are still kept for the session, as before.
- The self-test gains a step that shows and puts away twelve previews in a row, and checks that the older ones were let go.
- For mod authors: no looks limit on "base" previews from this version (DovahHub_API.h `HasFreedPreviews`). Nothing else in the API changed.
- Every native test now runs with every build, so the release build fails if any of them fails.
- Checked with the build, the native, source and browser tests. Freeing previews has not run in the game yet.

# 0.98.1-beta
- With web access on, a phone or browser can no longer ask the game to build, draw or capture a mod's 3D preview. Those calls now work only in game, as the self-test's already did. A test sorts every call DovahHub's page makes into "in game only" or "a browser may call", so a new call can't reach browsers by accident.
- `LockTracer` in DovahHub.ini is kept when settings are saved, under `[Debug]` beside `bSelfTest`. A `LockTracer` under an older heading still counts and moves there on the next save.
- Three of the native test programs that were built but never run now run after every build.
- Checked with the build and source tests. Nothing in this version draws differently in game.

# 0.98.0-beta
- A self-test for the Dovah suite, for testing only. With `bSelfTest=1` under `[Debug]` in DovahHub.ini, Settings > Diagnostics gets Run self-test. After asking first (it changes the save it runs on), it runs DovahHub's own checks, then every installed mod's self-test one at a time. It shows each step's PASS, FAIL or SKIP as it goes, and writes them all to DovahSuite-SelfTest-<date>-<time>.log in the SKSE log folder, and to DovahHub.log.
- DovahHub's own checks: the game-thread pump, the theme and language a mod's page gets, a vanilla horse built from its records with a swapped coat (shown, saved as a picture and released), and every tab with a 3D preview.
- For mod authors: RegisterSelfTest, ReportSelfTestStep and FinishSelfTest in DovahHub_API.h (HasSelfTest). A mod gets 180 seconds to finish.
- Saving settings now keeps a `[Debug]` section in DovahHub.ini.
- Checked in the browser with simulated game data, and built in Release with the native tests. Nothing has run in the game yet.

# 0.97.7-beta
- Mods with a tab in DovahHub can show a creature in 3D on their own page and save a picture of it. A creature can be one nearby, or one built from its records with a saddle and a different coat, so horses stabled far away can be shown too. You can turn it with the mouse, the wheel or the right stick, and zoom with the triggers. For mod authors: RequestPreview to ReleasePreview in DovahHub_API.h, and mod.requestPreview, showPreview and capturePreview on the page.
- The character card shows your coat of arms from DovahHeraldry in its corner, and redraws when you change them.
- A preview on a mod's tab now ends when you leave that tab.
- Checked in the browser with simulated game data, and built in Release. In-game drawing remains to be tested.

# 0.97.6-beta
- Module tabs inside DovahHub now wear the open theme everywhere: the panel corners and the drop-down arrows follow Skyrim menus and its red, pink, green and blue variants instead of staying gold, and drop-down edges match the theme's lines.
- The controller's highlight glow follows the theme's colour, on DovahHub's own pages and on module tabs.
- Checked in the browser in the Skyrim and red themes. In-game look remains to be checked.

# 0.97.5-beta
- Family and Character show the player's current DovahHeraldry design; Companions shows the selected follower's arms beside their name. Designs refresh after edits and clear when changing saves. Without DovahHeraldry these badges stay hidden.
- Module pages can show a nearby actor's actual copied model through `previewActor`, with loading status, a fallback and automatic positioning inside the host panel. DovahStable uses it on the selected horse's detail page.
- Checked in the browser with simulated game data and built in Release. In-game rendering remains to be tested.

# 0.97.4-beta
- DovahHub's game work now runs from the game's own frame update, the one place sure to be the game's main thread. In some load orders SKSE runs both of its task queues on other threads, and 0.97.3's work could still end up there. DovahHub.log says which thread the first frame ran on.
- For mod authors: DovahHub shares this with other mods (RunOnGameThread, IsGameThread and GameThreadId, HasPump), and DovahGameThread.h beside DovahHub_API.h uses it, or hooks the frame itself when DovahHub isn't installed.

# 0.97.3-beta
- All of DovahHub's game work now runs on the game's main thread, also in load orders where SKSE runs tasks elsewhere (before, it could run at the same time as the game's own update: a crash and freeze risk).
- Work that waits for the game (moving items in a container, changing a player outfit piece by piece, charging, checking a follower is dressed, scrapbook shots) now lets the game draw between tries.

# 0.97.2-beta
- In load orders where SKSE runs tasks off the game's main thread, other mods now hear DovahHub's messages and requests on the main thread, as promised. DovahHub.log says when a task ran elsewhere.
- Milestone tiers reach other mods with their tier and name again.

# 0.97.1-beta
- Nothing from one character shows in another: starting a new game during a session now clears what DovahHub's pages still showed of the last character, and each character has their own card picture (Your Story's cover no longer shows the last character's face). A character's card picture from before this version needs taking again.

# 0.97.0-beta
- The Library has a Keepsakes shelf for letters, posters and other keepsakes that mods add (DovahHub Keepsakes). Opening one opens that mod's tab.
- Mods can add their own block on a person's People page.
- For mod authors: reads of the Bestiary, People, a person's What they told you, owned homes and saved portraits, and Library entries of your own (HasKeepsakes; see DovahHub_API.h and MODULE-STYLE.md). Story events also say which hold they happened in.

# 0.96.4-beta
- For mod authors: the story and outfit messages carry the fields agreed with Minipets: where a story event came from, its category, and a milestone tier's number and name; and why someone was dressed (the Wardrobe tab, moving somewhere, a load, a cell loading, or another mod). The messages start with this version (HasStoryMessages).

# 0.96.3-beta
- For mod authors: other mods hear what Your Story records (kMsgStoryEvent), and the player's outfit message says which outfit went on. See DovahHub_API.h and MODULE-STYLE.md.

# 0.96.2-beta
- Body previews of custom followers (and the player) are reused again for the same look; 0.96.1 made a new copy every time, so a follower could run out of previews. A person whose previews are used up now shows their head instead of nothing.
- Companions shows a follower's full Form ID, as the console does (an ESL follower read 0x00000001).

# 0.96.1-beta
- Person previews hold on to the game's preview scene instead of pointing into it, and check it every frame, so a scene the game changes or unloads under an open preview is never touched afterwards.
- A body or head copy that still follows the live actor in any way (a skin root, or a material faded by the live actor's nodes) is made again rather than shown again.
- New setting DovahHub.ini [Preview] LiveBodyPreviews (1 by default). 0 makes no copy of anyone's live 3D: full-body views show the head instead. DovahHub.log says which way it runs at startup.

# 0.96.0-beta
- DovahMenu lists DovahHub's own tabs under DovahHub's row (Inventory, Magic, Journey and the rest), named in DovahHub's language; picking one opens DovahHub on that tab. A tab switched off in Settings drops out.
- Settings shows DovahMenu's own key under DovahHub's, and picking DovahMenu's key says so.
- A mod that sends its settings again while DovahHub is open (a language change) has them redrawn at once.
- Your Story's Markdown export is written in your language. The browser pairing page, the automatic outfit messages and Your Story's new-event message follow DovahHub's language too.
- Times read on a 24-hour clock outside English. "The Dragonborn" reads correctly after a preposition in German and other languages.
- Corrected translations of the game's terms: the magic schools, Carry weight, Powers, Keys, Hold, Dismiss, All Items and more.

# 0.95.19-beta
- Journey follows your language: its entries (places discovered, quests completed, dragons slain, levels and skills), day headers and dates are worded in the language you pick, old entries included. The date in the bottom bar follows it too. Only quests your journal shows are recorded, and scripted scenes recorded before (such as Riften's) are removed when you load.
- Stats names every counter and category in your language, in the game's own words where it has them ("Combat", "Quêtes"). Several wrong translations of the game's terms were corrected (hold names, Civil War, Shouts).
- Companions > Together scrolls only its list of moments, not the whole column.
- A brewed potion's result names the potion only.

# 0.95.18-beta
- Homes finds a home you bought or acquired without your adding it: from its key in your inventory, its own finished quest (mod homes such as Myrwatch), or its rooms being yours when you're inside. DovahHub.log says for each home why it counts or doesn't. Homes you haven't bought stay hidden.

# 0.95.17-beta
- Other mods can follow DovahHub's language: DovahHub tells modules its language with their settings and sections, asks them again when you change it, and offers it to module pages and DLLs (for mod authors: DovahHubI18n.getLanguage() and GetLanguage(), see MODULE-STYLE.md).
- Text DovahHub builds from names and numbers (story lines, results of actions, Together moments) now tells the page how it was built, so it shows in your language without guessing. Anything still untranslated is noted once in DovahHub.log.

# 0.95.16-beta
- Body text in every language: Your Story, milestones, Together, dates, results of actions and the page's own labels, notes and tooltips now show in the chosen language, not just the menu titles. About 770 new texts in each language, with Skyrim's own localised names where known.
- About 145 earlier translations corrected, including wrong meanings ("Open World Map", "Force kick", "Following", "First").

# 0.95.15-beta
- Companions > Together keeps the companion's 3D model on screen, as Profile does; a long history scrolls in its own column.
- Together counts only real quests, by the same rule as Your Story (shown in the journal): the game's scripted scenes ("Riften Scripted Scene ...") are no longer moments or counted. Ones recorded before are removed when the save loads, and DovahHub.log lists them.

# 0.95.14-beta
- People > Interactions says "In your party" for anyone following you, own-AI followers included; "Recruitable" shows only for people who could join and haven't.
- People > What they told you: the line filters wrap inside the column instead of running under the portrait, so "Overheard" (and the longer German labels) show in full.

# 0.95.13-beta
- Other mods' settings leave DovahHub's Settings page. Each module opens its own from the Settings button at the top right of its Integrations tab; DovahWheel's from the Wheels tab. A module with nothing but settings (DovahMenu) shows them on its tab straight away. DovahHub's Settings keeps its own sections, and the empty stack of dividers under Theme is gone.
- Wardrobe: help text, buttons, lists and fields in all three columns line up with their headings, in Your outfits and Companions.
- Diagnostics for the player's hair in full-body previews: each new copy logs its hair shapes against the live ones (alpha, shader flags, textures, tint, skin bones) and what differs. Nothing else about previews changes.

# 0.95.12-beta
- Sixteen machine-translated texts in Italian, Japanese, Korean, Polish and Turkish no longer show stray text copied from other entries or hidden zero-width spaces; "Following you" reads correctly in Italian and Polish.
- The full Chinese, Japanese and Korean fonts used to build the subsets are no longer kept in the source history.

# 0.95.11-beta
- Translations other than English are machine translations, and Settings now says so under Language in every language; corrections welcome.
- The Chinese, Japanese and Korean fonts ship as subsets of the characters each language shows (1.1 MB in all instead of 48 MB). Game, mod and player names outside them use the system's fonts.

# 0.95.10-beta
- Homes: a room the player owns in a DLC or Creation Club cell (Severin Manor, Bloodchill Manor and the like) counts as acquired, as base-game homes do. Mod homes still need a purchase or "This is my home".
- "This is my home" and the older-choices import ask in DovahHub's own question box; the game's web view never showed the browser's.
- Importing older shared choices merges them into a save that already has some: the save's own outfits, situations, wigs, hair colours and ranks win, identical outfits are not added twice, and a second import adds nothing. Settings says what was added.
- A save whose choices can't be encoded writes the last good choices again instead of none. Encode, open and write failures log their own lines.
- The per-save choices are read and written under one lock; the save logs whether it ran on the game thread.
- Full-body and loaded-head previews are kept by the look itself (outfit, race, body, face, hair, meshes and textures), not scene addresses, so the same look after a reload or another load reuses its copy. At most 8 copies per person a session; copies are still never freed.
- Only English and the chosen language's strings load (one script per language, about 70 to 150 KB, instead of 975 KB for all ten).
- Tests: the museum give-up message is checked as shown; homes and preview checks run with assertions on.

# 0.95.9-beta
- Extends interface translations to dynamic wardrobe results, controller help, model errors, browser connection notices and confirmation actions. Keeps game, module and user text intact.
- Fixes translated display fallbacks so supplied quest journal text and native status explanations take precedence.
- Language switches preserve unsaved outfit edits, selections and badges. Detached translation bindings are released after rendering. Module-owned translation markers are preserved.
- Character cards follow the selected font and language; hiding the level works independently of the translated level label. Settings file paths remain literal.
- Translation and layout checks cover 1080p and ultrawide displays; in-game and language review remain required.

# 0.95.8-beta
- Settings adds a saved interface-language choice: English, French, German, Italian, Spanish, Polish, Turkish, Simplified Chinese, Japanese and Korean. Language changes apply immediately.
- Bundles interface translations and Chinese, Japanese and Korean fonts. Game records, module content and user-created names keep their own text.
- Initial translations require language review and in-game layout checks.

# 0.95.7-beta
- Automatic outfits recognise rooms inside a player-house parent location, with Home taking precedence over Town.
- Bed outfits keep retrying a temporarily busy inventory while the sleep menu is open. Waiting with T and unrelated paused menus do not count as bed.
- Returning to a previous situation after a failed or cancelled change rechecks the equipment instead of trusting the earlier completed outfit.
- Your outfits shows whether automatic changes are off, the detected situation and the last reported blocker. Configuration and saved assignments are logged.

# 0.95.6-beta
- People shows one portrait per character: a saved or chosen picture when available, otherwise a head preview (or creature model). Removes the portrait carousel and alternate full-body view from People. A missing saved image falls back to the head preview.

# 0.95.5-beta
- Selecting another tab or heading cancels a remembered integration that is still loading, so it cannot take focus when it arrives. Automatic fallback while modules register keeps the pending selection.
- Full-body and loaded-head previews reuse a skeleton only when the save, outfit and live appearance match. Head-part, hair-colour and scene changes get a separate retained copy; old skeleton copies remain alive. Custom-hair rendering and Family/Character/Wardrobe switching still need in-game confirmation.
- Updates the Homes regression check for the current acquisition policy.
- Hair diagnostics include the selected model path and hair-shader geometry even when its name contains neither hair nor wig.

# 0.95.4-beta
- Homes no longer promotes default mod-cell player ownership or visits to acquisition. Vanilla purchased homes and bought Hearthfire plots remain automatic.
- While inside a mod home, choose This is my home to confirm it for this save. Confirmations persist alongside visits and hidden homes; older data loads without promoting earlier guesses.
- Keeps the 0.95.3 preview crash rollback.

# 0.95.3-beta
- Reverts 0.95.2's player body-cache eviction. Switching Family to Character could destroy a retained skeleton copy and crash in flattened-bone storage cleanup. The previous retention policy is restored.
- Keeps save-specific choices, Museum request changes, home filtering and integration-tab memory from 0.95.2. The custom-hair reports remain unresolved pending a safe appearance refresh.
- Build and regression checks are separate from the required in-game Family/Character/Wardrobe switching retest.

# 0.95.2-beta
- NPC wardrobe choices, wigs, hair colours and relationship rank overrides now live in each save's SKSE co-save. New games and older saves without that record start empty. Settings offers a confirmed import of older shared choices; existing files are preserved.
- Integrations remembers its last selected tab, including while module tabs load.
- PlayerFaction-owned homes require a visit before appearing; bought Hearthfire plots retain their purchase evidence.
- Museum requests leave the incoming native JavaScript call before requesting the next page, and retry even when the bridge is not ready. Callback receipt is logged. Magelight runtime confirmation remains pending.
- Player body previews rebuild from current live 3D instead of reusing a cached outfit-only copy. This targets stale custom hair; the in-game hair reports still require retesting.

# Changelog

## 0.95.1

- **Museum on Magelight UI:** every script DovahHub sends to the page is now plain ASCII; other characters are escaped, and a plugin's Windows-1252 accented name is read as Windows-1252. In the playtest the first museum page arrived and the second never did, on every retry; one such name makes a whole page's script invalid, and Magelight dropped it without a word. The Museum also shows each page as it arrives, goes on without a page that never comes (and says how many didn't arrive), and `DovahHub.log` records each page sent.
- **3D views on Magelight UI, again:** Magelight 1.7.1 draws its pages in the game's UI pass through its overlay menu, at depth 9, not at its focus menu's depth (10). DovahHub's 3D menu, moved to depth 9 in 0.95.0, still drew over the pages. It now sits one below the lowest of the host's menus: depth 8 on Magelight, 12 on PrismaUI.
- **Integrations: settings on the module's own tab.** A module with a tab now has a Settings button (a cog) at the top right of its tab that shows its settings in place of its page; Back returns. The Settings tab keeps only modules that have no tab of their own, so it stays short with every integration installed.
- **Reopening on the last tab.** Opening with the controller chord (RB + A) could move one tab to the right, because the pad's first reading after an open could be from before the close: RB read as a fresh "next tab". Buttons held during the first moment after opening now count as held, not pressed.
- **People: Exclude on the view row.** The Exclude button is on the same row as Profile and What they told you, at the far right, and Related People moves up by a row.
- **Character's full body, hair:** not fixed yet. `DovahHub.log` now lists the player's hair head parts and every hair-like shape in the live 3D and in the copy, to show where the wrong hair comes from.
- **Your Story counts only quests you can see.** A quest is recorded only once it shows in the journal (a journal entry or a displayed objective). Mods' menu, tracker and alias quests ("MCM Quest Menu", "Quest Alias NPC Update" and the burst at a new game's start) stay out. A quest that starts before its first journal entry is told as begun when the entry appears. Quest lines already recorded for quests of no type or a misc type that the journal never showed are hidden the next time Your Story opens (kept, not deleted).
- **Settings, Dovah suite:** one row per mod with its version and one plain state: Connected, Installed or Not installed. A mod's link to DovahHub shows on its own row, not as a second "registered" row.
- **Family:** the player's portrait card has the same dark backing as the other family cards, instead of the world showing through.
- **Homes:** houses you only might own (a bed owned by a faction you're in) are listed only once you've been inside them. Houses you haven't found no longer appear.
- **For module authors:** `src/api/MODULE-STYLE.md` lists the classes, variables and rules a module's tab page should use to look like part of DovahHub, which names are supported, and how the controller reaches a module's controls.
- **`mod.confirm`:** a module's page can ask "Are you sure?" in DovahHub's own question box, which works with a controller (B cancels). It returns a Promise of true or false.

## 0.95.0-beta

More for other mods through `DovahHub_API.h`. The new calls are added to the end of the table, so modules built for 0.92 to 0.94 keep working; a module checks `Has095(hub)` before using them.

- **Close:** a mod can close DovahHub as Escape would, for example DovahMenu handing the screen to another menu.
- **Your Story moments from other mods:** `AddStoryEvent` records a moment such as a horse joining you or a forge built. Each key is told once per save, and the player's story categories apply. DovahHub writes a sentence for each kind (joined, acquired, lost, built, achieved, found, defeated), or uses the mod's own line, and can take a picture. These moments are saved as milestones, so going back to 0.94 keeps the story.
- **Blocks on DovahHub's tabs:** `AddSection` lets a mod add a titled list of rows to Companions (for the selected companion), Character or Bestiary (for the selected foe).
- **More setting types:** a button that sends the mod an action, a status line the mod updates with `SetSettingStatus`, and a key or controller binding the player sets by pressing it.
- **Wheels:** when DovahWheel registers its own tab, the built-in Wheels tab stops editing DovahWheel's wheels. It still edits Wheeler's.
- **Keys other mods use:** with DovahMenu 0.2.2 or later, picking DovahHub's open key, or a key for a mod's binding setting, shows which mod already opens with that key. The key is still saved.

For players:
- **Hide encounter counts:** a new OStim setting keeps counting encounters but doesn't show the numbers on Relationships, for screenshots. Off by default.
- The version in the corner comes from DovahHub itself, so it's always the one installed.
- Messages that named only PrismaUI now name Magelight UI too.
- **Body mods' pieces stay out of sight:** armour that is part of a body (non-playable, nameless, with no model or slot of its own, or a worthless piece on the body-mod slot, such as TNG's cover and genitals) no longer shows in Loot, Best currently held, outfits or gear lists.
- **3D views on Magelight UI:** DovahHub's game 3D is drawn under Magelight's pages, as it already was on PrismaUI. Drawn over them, it washed out the People portrait frame.
- **Museum on Magelight UI 1.7:** the museum list is sent in smaller pages; Magelight 1.7 dropped the larger ones, so the Museum never loaded. If nothing arrives after its retries, the Museum now says so.

## 0.94.0-beta

The first beta. Everything since 0.91.1. One DLL runs on Magelight UI 1.5 or later, or on PrismaUI.

### Other mods in DovahHub
- Other SKSE plugins can add their own tabs, settings and outfit calls through `DovahHub_API.h`. Their tabs go under one Integrations group, in title order.
- A mod's tab gets a DovahMenu entry only when the mod has no entry of its own.
- Modules can register, unregister and add settings from any thread. DovahMenu entries are still made on the game thread.
- No duplicate suite rows or DovahMenu entries.
- DovahHub opens a module's tab only once a game is loaded. Before that, `OpenTab` answers `NoSave`.

### Wheels
- New Wheels tab under Integrations, shown while DovahWheel (or Wheeler) is installed.
- You can rename a wheel, draw it as a square or a circle, add, clear and remove slots, and put a carried item or another mod's action in a slot. "Try the wheel" opens it.
- Wheels that another mod manages are read-only.

### Companions
- Dismiss and Force kick on the Companions tab.
- Dovah Follower Control comes first. Its party members leave through its own dismiss. Followers it leaves to their own AI (Serana, Inigo and the like) are not touched, and you part ways with them in their dialogue.
- Force kick is never offered to DFC's members or own-AI followers.
- Then NFF, then the game's own follower system.
- The log says which route was taken, and why when nobody had them.

### Portraits and people
- Hoods off the head no longer leave it bald. Serana's hood is handled.
- People wearing headgear get their saved heads made again, once, under the new head rules.
- People are named as the game shows them.

### Museum
- The museum list is sent page by page as the page asks for it, so Magelight no longer drops part of it.

### Magelight
- Magelight cuts the hole for the 3D view.
- Built against Magelight UI 1.7.1's API header. DovahHub's page is not a main-menu page.
- DovahHub does not open at the main menu or during a load, from any of its openers. If the main menu or a load screen opens while it is up, it closes.

### Startup
- Pictures and maps carried over from the old Wayframe folders are checked before copying. Under MO2 this ends thousands of failed copies on every start. One summary line in the log.
