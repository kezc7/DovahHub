# DovahHub Keepsakes 0.1.30-beta: playthrough script

Everything in the order a normal game reaches it. For each step: what to do, what you should see, and the line in
`Documents\My Games\Skyrim Special Edition\SKSE\DovahHubKeepsakes.log` that proves the code ran. Steps marked
**(Chronicle)** use Chronicle's input bar for a shortcut; everything also happens without it, just more slowly.

Needs: DovahHub **0.97.0** or later (the agreed reads: People, homes, portraits, the Library shelf). DovahHeraldry
and DovahDamage are optional and each step says what changes without them. Install `DovahHubKeepsakes.esp` (light
plugin) with the zip.

## Stage 0: loading the game

1. Start the game and load a save (or start a new one).
   - See: nothing yet.
   - Log, in this order: `DovahHub Keepsakes 0.1.30 loading on Skyrim 1.6.1170`,
     `Plugin: DovahHubKeepsakes.esp version 4 (light: yes); 64 letters, 32 poster keepsakes, 16 of 16 trophy families`,
     `Plugin: 99 names set in en`, `Posters: 17 spots from PosterSpots.json`, `Letters: N family links from the game's
     relationship records`, `DovahHub 0.97.x (PrismaUI): Keepsakes tab registered`, `Trophy: DovahDamage ... found`,
     `Trophy: DovahHeraldry found: plaques bear the player's arms`, `Chronicle 1.4.x: /keepsakes.poster.mark 0, /keepsakes 0`,
     and, from the suite's game-thread pump: `DovahHubKeepsakes: game-thread work goes to DovahHub 0.97.4...'s pump`
     (without DovahHub 0.97.4: `DovahHubKeepsakes: game-thread pump: hooked the main loop's call to Main::Update ...`).
   - After the load: `Co-save: loaded, N placed objects` (a save from before Keepsakes: `Co-save: no Keepsakes data
     in this save; starting empty`), `Game ready (save loaded)`, `Game thread: N by the pump (pumping); RE::Main
     says M; this message came on K` (N is the frame's thread, the one DovahHub.log's pump names; M and K may differ),
     `Bounty: N holds with a poster tier in this save`,
     `Trophy: seeded from the Bestiary (N entries of trophy families)` (once per save),
     `Letters: N in this save, N waiting; DovahHub's story messages heard, People read`.
2. Open DovahHub → Integrations → **DovahHub Keepsakes**.
   - See: three chips (Trophies, Wanted posters, Letters), each with an empty note. The cog at the top right shows the
     settings: Language (Follow DovahHub, with the machine-translation note), Wanted posters / Trophies / Letters on,
     Bounty for "Wanted" 1000, "Dead or alive" 3000, Letters a day 1, a week 3.
   - Log: `Tab shown`.
3. Change one setting (turn Letters off and on again).
   - See: the change sticks after closing and reopening DovahHub.
   - Log: `Settings: letters set; posters on, trophies on, letters off, language follow`.

## Stage 1: the first kills (trophies, DKS-9)

4. Kill a wolf or a mudcrab, or any creature of a trophy family (bear, sabre cat, wolf, troll, frost troll,
   mammoth, giant, dragon, dragon priest, Dwemer sphere/spider/centurion, frostbite spider, chaurus, horker,
   slaughterfish, mudcrab) that you haven't killed before in this save.
   - See: the notice **"Trophy: Wolf (level 3)"**.
   - Log: `Trophy: Wolf (wolf, level 3) at <place>: first; <damage> damage taken in <n> hits, killing blow <weapon>, <s> s`.
     Without DovahDamage the damage and blow are 0/unknown.
5. Kill another of the same kind at a lower level: no notice (`Trophy: no (... the wolf family's best is 3)`). Kill a
   higher-level one: notice again, reason `higher`.
6. Open the Keepsakes tab → Trophies. Select the trophy.
   - See: its card: "<place>, 17th of Last Seed", the fight's length, the killing blow, the damage taken, and the
     button **Mount on a wall here**.
7. Open DovahHub → Bestiary and select the Wolf.
   - See: a **Trophies** block: "Trophy · Level 3".

## Stage 2: crime and wanted posters (DKS-6 to DKS-8)

8. In Whiterun, run up a bounty of 1,000 or more (or **(Chronicle)** `/keepsakes bounty 1200` standing in the hold).
   - Log: `Bounty: Whiterun (Whiterun Hold): none -> wanted (1200 gold)`, then
     `Poster: Whiterun: wanted for 1200 gold, A Nord woman, face from DovahHub's card portrait (WxH)` (or
     `face from an ink silhouette (DovahHub has no picture of the player yet)` when you haven't saved a character
     card), then `Textures: wrote <hash>-512x704.dds for poster:Whiterun` and `Textures: poster:Whiterun ready`.
9. Walk to the Bannered Mare's door, and to the inside of Whiterun's gate.
   - See: a wanted poster nailed to the wall beside each door: parchment, **Wanted** (or **Wanted, dead or alive**,
     **Wanted for murder**), your face as an ink drawing, "A Nord woman", "Reward: 1,200 gold".
   - Log: `Posters: Whiterun@... now shows a poster (a cell loaded)`, `Placed: poster inn for Whiterun ...`,
     `Posters: <ref> (Whiterun) dressed: textures\DovahHubKeepsakes\made\<hash>-512x704.dds`.
   - The first poster of a tier tells the story: DovahHub → Story shows "My face went up on the walls of Whiterun
     Hold: 1,200 gold." (`Posters: story "posters went up in Whiterun": 0`).
   - If a starter spot has no wall beside its door: `Posters: Whiterun gate spot at (...): no wall found beside the
     door; skipped until the next load`. Mark a better one (step 13).
10. Raise the bounty past 3,000: the posters are drawn again as **Wanted, dead or alive** (`... wanted -> dead or alive`).
11. Activate a poster with a guard watching.
    - See: **"A guard saw you tear it down."**, +25 bounty, and a **Wanted poster** book in your pack.
    - Log: `Posters: torn down in Whiterun in a guard's sight: +25 bounty`, `Removed: poster (torn down by the player)`,
      `Posters: keepsake book 0 given (Whiterun wanted)`, `Posters: Library entry: 0`, `Posters: story "tore one down": 0`.
    - That spot stays empty for three game days, then a new poster goes up.
12. Read the Wanted poster book.
    - See: no book page; DovahHub opens on the Keepsakes tab, Wanted posters, with that poster selected: its picture,
      heading and reward. DovahHub → Library → Keepsakes shows "Wanted poster from Whiterun Hold", which opens the same.
    - Log: `Reading: Wanted poster (860): shown in the Keepsakes tab`, `Tab: opened on posters keepsake:0`.
13. **(Chronicle)** Look at a wall in a town and type `/keepsakes.poster.mark` (or `/keepsakes.poster.mark Rift`).
    - See in Chronicle: "Marked a poster spot for Whiterun at (...), facing ... Saved in ...PosterSpots-marked.json."
    - Log: `Posters: marked Whiterun at (...)`. With a bounty in that hold, a poster goes up there at once.
    - Please send the PosterSpots-marked.json from Overwrite: those spots ship in the next build.
14. Pay the bounty (or serve the time).
    - See: every poster in Whiterun swaps to a **torn poster** (its top half, ragged) when you next pass; a game day
      later they are gone.
    - Log: `Bounty: Whiterun ...: wanted -> none (0 gold)`, `Posters: ... now shows a torn poster`, later `Removed:`.
15. **(Chronicle)** `/keepsakes posters` lists every spot and what it shows.
16. Murder someone in a town in sight of a guard: the hold's poster becomes **Wanted for murder** (`Bounty: ...:
    -> murder (... gold, a murder)`).

## Stage 3: the main quest and the Jarls (letters, DKS-12 to DKS-14)

17. Finish Dragon Rising. Later posters say **"The one they call Dragonborn"**.
18. Become Thane of a hold (Whiterun: after Dragon Rising, buy Breezehome; others: help the hold's people).
    - Log: `Letters: Thane of Whiterun (FavorJarlsMakeFriends stage 45)`, `Letters: queued, 1 waiting (thane from The
      Jarl of Whiterun Hold...)`. **Please confirm the stage that fires matches the moment you're named Thane**: the
      mapping (Reach 15, Rift 25, Haafingar 35, Whiterun 45, Eastmarch 55, Hjaalmarch 65, Pale 75, Winterhold 85,
      Falkreath 95) was read from the quest's objectives. Check A below says exactly what to do and send.
19. Wait until a courier finds you in a town (at most one letter a game day).
    - See: the courier hands you **"A letter from The Jarl of Whiterun Hold"**.
    - Log: `Letters: sent in book 0 by the courier (thane from The Jarl of Whiterun Hold, ...)`.
20. Read it.
    - Before opening: highlight it in the inventory. Its 3D preview is a sheet of paper, not a bound book. Check a
      letter received before updating as well as a newly delivered one. Opening either must not crash in BookMenu.
    - See: Skyrim's note reader opens on paper with the greeting, body and signature. DovahHub stays closed. Its
      Keepsakes → Letters card still contains the same words. DovahHub → Library → Keepsakes lists it; the story says "The Jarl of Whiterun Hold wrote to me as
      Thane."
    - Log: `Reading: note text for ...`, `Reading: A letter from ...: read on Skyrim's note paper`, `Letters: read for the first time: thane from ...`,
      `Letters: Library entry: 0`, `Letters: story "thane": 0`.

## Stage 4: a home and its trophies (DKS-10, DKS-11)

21. Buy a home (Breezehome).
    - Log: `Letters: story event home (Breezehome)`, then a letter from "The steward of Whiterun Hold" arrives later.
22. In Breezehome, open the Keepsakes tab → Trophies → your best trophy → **Mount on a wall here**.
    - See: DovahHub closes; **"Look at a wall and press Activate to hang it. Sneak to cancel."**; a plaque follows
      your crosshair on the walls you look at. Activate.
    - See: the trophy (Hearthfire's own taxidermy piece) stands upright on Hearthfire's own trophy pedestal at the foot
      of the wall (never on the floor), centred under the plaque, which hangs above it **with your arms painted on it**
      (DovahHeraldry; a plain carved board without it). A dragon's or a mammoth's skull hangs on the wall instead,
      centred on a plaque sized to it, facing out. A giant's club lies level along the wall in two iron cradles, and a
      dragon priest's mask rests on a leather-lined mount.
    - Look at the plaque: its name reads **"Wolf, <place>, 17th of Last Seed"**.
    - Log: `Placing: trophy Wolf began`, `Placing: trophy Wolf confirmed at (...)`, `Placed: trophy Wolf ...`,
      `Placed: trophy Wolf (plaque) ...`, `Trophy: Wolf mounted in Breezehome (floor ..., on the large pedestal, plaque at ... scale 1.00)`, `Trophy: plaque <ref>
      dressed: textures\DovahHeraldry\arms\...`, `Trophy: story "mounted Wolf in Breezehome": 0`.
    - DovahHub → Story: "I mounted my trophy, the Wolf, in Breezehome."; Bestiary → Wolf: "Level 3, Mounted in
      Breezehome".
    - **Please look at the giant's club and the priest's mask closely**: their placement on the mounts is a first
      guess from their mesh sizes. Check B below says how to get both quickly and what to send.
23. Activate the plaque: the trophy's card opens in DovahHub, with **Move** and **Take down**. Try both.
    - Log: `Trophy: Wolf taken down from Breezehome (taken down by the player)`.
24. Outside a home you own, Mount on a wall here says **"Trophies are hung in a home you own. Go home first."**

## Stage 5: people (letters, DKS-12 to DKS-14)

25. Marry (any spouse). Friends you've met (rank Friend or better in DovahHub's People) write over the next days, each
    with 50 gold.
    - Log: `Letters: story event marriage (<spouse>)`, `Letters: queued ... (married from <friend>, about <spouse>)`.
26. Adopt a child (Hearthfire): a friend writes.
27. Stay away from your spouse for 30 game days: your spouse writes "Come home", and so does each child.
    - Log: `Letters: queued ... (long away from <spouse>)`.
28. Raise someone to Friend or better (a favour, a gift): the next game day they write, sometimes quoting something
    they once told you (DovahHub's What they told you). The first game day after a load only notes ranks
    (`Letters: ranks noted for N people (the first day: no letters)`, N the number of living people DovahHub's People
    lists, not 0).
    - Never in DovahHub.log: `module API GetPeopleJson was called off the game thread`. Never in Keepsakes' log:
      `DovahHub: ... answered nothing on thread ...` (DKS-16).
29. Kill someone whose family member you've talked to (for example a shopkeeper's relative): that relative writes, in
    grief or as a threat.
    - Log: `Letters: queued ... (killed kin from <relative>, about <victim>)`.
30. Let a follower die: their family writes (`follower died`).
31. Reach a DovahHub milestone tier: someone you know in that hold writes (`milestone`). Horse Master I (buy a horse)
    in Whiterun after talking to someone there is the quickest.
    - Log: `Letters: story event milestone (Horse Master I)`, then `Letters: queued ...` with the writer, not
      `nobody the player knows in Whiterun` (DKS-16).
32. Get posters in a hold where you have a friend: they write "What have you done?" (`posters`).
33. Open DovahHub → People → a friend who wrote: a **Letters** block: how many, and the last date.
34. **(Chronicle)** `/keepsakes letters` shows letters, waiting, spouse, children, ranks.

## Stage 6: languages

35. Change DovahHub's language (or Keepsakes' own Language setting) to German, then to Japanese.
    - See: the tab and settings in that language; posters are drawn again in it (German headings, Japanese with the
      Japanese font); the trophy plaque's name and letter books' names change; letters already received are shown in
      the new language.
    - Log: `Language: DovahHub's is de (showing de)`, `Plugin: 99 names set in de`, new `Textures: wrote ...` lines.
36. Polish or French with a female character: posters say **Poszukiwana** / **Recherchée**.
37. With the game itself in French (or German, Spanish...), look at a mounted trophy's plaque and open the Wait menu.
    - See: the plaque's month is the same word the Wait menu shows (for example **Vifazur**, not a translation of
      Last Seed). In English the months read Heartfire and Mid Year, as the game spells them.

## Stage 7: nothing leaks between saves

38. With trophies, a poster and letters in this save (A), open the Keepsakes tab on a letter's card, then load another
    character's save (B), or one from before Keepsakes.
    - See: the tab shows only B's rows (or empty pages), with no card left open from A. Letter books in B's pack carry
      B's senders and words on paper, and any other letter book is a plain "Sealed letter" with no text from A.
    - Log: `Co-save: another save is loading; everything of the last one forgotten`, then `Co-save: loaded, ...` (or
      `Co-save: no Keepsakes data in this save; starting empty`), then B's own `Bounty:`, `Trophy:` and `Letters:` lines.
39. Quit to the main menu and start a new game.
    - See: the tab's three pages are empty; no poster goes up for A's bounties.
    - Log: `Game ready (new game)`, `Co-save: a new game; starting empty`, `Trophy: 0 trophies in this save` (no
      "seeded from the Bestiary" line), `Letters: 0 in this save, 0 waiting; ...`.
40. Load save A again.
    - See: A's trophies, posters and letters are all back; its posters show the same face as before.
    - Log: A's counts as in step 1; `Textures: wrote ...` again for A's posters if B's cleanup removed their files.

## Stage 8: the extended warranty (DKS-17, needs DovahStable with DST-37)

41. Buy a horse from a stablemaster through DovahStable's market (Skulvar Sable-Hilt in Whiterun, say).
    - Log: `Letters: story event acquired (<horse>)`, then `Letters: warranty: <horse> bought from <stablemaster> (Skyrim.esm|0x...);
      its letter waits until game day N` and `Letters: queued, N waiting (warranty from <stablemaster>, about <horse>): warranty`.
42. Wait 7 game days (sleep or wait), then let the courier find you.
    - See: a letter from that stablemaster, by name: "I've been trying to reach you about your horse's extended
      warranty...", naming the horse, and "Not dragons. Never dragons." (or the final-notice version). Signed
      "Yours, <stablemaster>". In another language it reads as that language's spam call.
    - Log: `Letters: sent in book N by the courier (warranty from <stablemaster>, about <horse>): warranty`.
43. Buy a second horse: no second warranty letter (`not queued (already written)`), unless **A warranty letter for
    every horse** is on in the settings.

## Stage 8b: Nazeem (DKS-18)

43a. With Nazeem alive, buy Breezehome (or become Thane of Whiterun, whichever comes first).
    - Log: `Letters: Nazeem writes (bought a home in Whiterun)` (or `(Thane of Whiterun)`), then
      `Letters: queued, N waiting (nazeem from Nazeem, about -): nazeem`.
    - See, once the courier finds you: a letter from Nazeem, "My dear <you>,", a backhanded congratulation that comes
      round to whether you get up to the Cloud District much, signed "From the Cloud District, Nazeem". In another
      language, the game's own name for the district (Wolkenbezirk, Quartier des nuées...).
43b. The other rise later (Thane after Breezehome): no second letter (`not queued`, or nothing).
43c. In another playthrough, kill Nazeem first, then buy Breezehome: no letter.
    - Log: `Letters: Nazeem would write (bought a home in Whiterun), but he is dead: no letter`. A reanimated Nazeem:
      `... but he is reanimated, not alive: no letter`.

## Stage 8c: Belethor's advert (DKS-20)

43d. Buy or sell anything at Belethor's General Goods, with Belethor alive.
    - See: the barter menu opens and closes without a crash. Before 0.1.17 Keepsakes read the player's gold here with a
      call that crashes the game on every use (DKS-28); it now counts the gold in the pack.
    - Log: `Letters: the first trade with Belethor: his advert follows`, then
      `Letters: queued, N waiting (belethor from Belethor, about -): belethor`.
    - See, once the courier finds you: "An advert from Belethor": "Valued customer,", then "FOR SALE: one sister. Just
      kidding, I don't have a sister. But if I did..." and a few absurd listings, signed "Belethor, Belethor's General
      Goods" (the game's own shop name in another language).
43e. Trade with him again, or just open his barter menu and leave without trading: no second advert, and nothing logged.
43f. In another playthrough, kill Belethor first, then trade with his successor: no advert
    (`Letters: Belethor would send his advert, but he is dead: none` only if his barter menu still opens).

## Stage 9: only living people write (DKS-19)

44. Raise a thrall (Reanimate Corpse or Dead Thrall) from a dead townsperson who has family, and let it wear off or
    fall. Summon an atronach and let it die.
    - See: no letters from anyone's family.
    - Log: `Letters: <name> died (a reanimated corpse (mourned when they first died)): no family letters`, and
      `... died (a summon): no family letters` for the atronach (only when the dead one has family in the game's records).
45. With a friend's letter waiting in the queue (`/keepsakes letters` shows it waiting), kill that friend before it
    arrives.
    - See: the letter never comes.
    - Log: `Letters: dropped: <friend> is dead now (...)`.
46. Let a dog or other animal companion die.
    - Log: nothing from Letters, or `Letters: <name> died (a creature): no family letters`.
47. Kill someone whose relative is already dead: no letter from the dead relative
    (`Letters: <name>'s relative <relative> can't write: dead`).

## Stage 10: writing letters (DKS-22; sent with the courier when sealed, DKS-70)

48. Carry a quill, an inkwell and a roll of paper (`player.additem 4c3c8 1`, `4c3c6 1`, `33761 1`) and some gold.
    Open DovahHub, the Keepsakes tab, Letters, and press **Write a letter**.
    - See: the form (To, What it's for, Your letter, Seal the letter, Cancel), and "You write with your own quill and
      inkwell." Without paper, or with neither a desk nor your own quill and inkwell: "You need a roll of paper, and a
      desk with an inkwell or a quill and an inkwell of your own." and Seal off.
49. Write to someone you've met, as a gift of 50 gold, with a line of your own, and press **Seal the letter**.
    - See: "Your letter to <name> is on its way.", one roll of paper and 50 gold plus postage gone, nothing new in your
      pack, and in the list "On its way, due on the ...".
    - Log: `Letters: the player wrote to <name> (gift, 50 gold with it, N postage, at their own quill and inkwell);
      sealed and sent with the courier, ...`.
50. Wait the days on the road (and as many again for the answer), then let the courier find you.
    - Log: `Letters: the player's letter reached <name> (gift); an answer follows` (and `relationship 0 -> 1` for an
      acquaintance), then the answer `sent in book N by the courier`.
    - See: their answer, thanking you for the gold, as a note; in the tab, "Delivered on the ...".
51. Write to someone, then kill them before it arrives: it comes back from the courier with the gold
    (`Letters: the player's letter to <name> came back`).

## Stage 11: a correspondence (DKS-24)

52. Drop your quill and inkwell (or put them in a chest), then stand at a table with an inkwell on it (most inns
    have one, and so do the Jarls' keeps), or at a noble's writing desk. Open **Write a letter**.
    - See: "You're at a desk: its quill and inkwell are yours to use." Walk away from it and open the form again:
      the "need a roll of paper, and a desk ..." message.
53. **No mailboxes (DKS-70).** Walk to the inn of the hold you're in and look beside its door.
    - See: no mailbox, only the wanted posters' spot. Talking to the innkeeper says nothing about letters. Every
      letter, yours and theirs, goes with the courier.
54. Write to a friend and ask them something ("Will you come to the market with me?"), or name someone you both know,
    or a hold.
    - See, when the answer comes: the answer picks it up. A question: "You asked, "..." I've thought about it, ...". A
      name: "Give my regards to ...". A hold: "...! I haven't been there in years."
    - Log: `Letters: the player's letter reached <name> (...); an answer follows, picking up "..."`.
55. In a home you own, write to someone you've met with **Invite them to your home** and pick the home (Which home).
    Seal it: it's on its way.
    - See, when the answer comes: "I'd be glad to come. I'll be at <home> on the <day>." (or, from someone who
      dislikes you, a polite no). The tab shows "Invited to <home>" and "Coming on the <day>".
    - Be at that home on that day: "<name> has come to visit." They appear beside you and wander the house for six
      hours (DKS-25: sit, look around, use the furniture), then "<name> has gone home." (or as soon as you leave the
      house). Log: `Letters: <name> has come to visit at <home> (wandering the home, guest alias 0)` and `... visit to
      <home> is over (...)`. Your Story: "<name> visited me at <home>."
    - If the log says `held still: the guests' quest isn't running` instead, the guest stands where they arrived: the
      ESP is older than the DLL, or the quest didn't start. Please send the log.
    - Invite someone again and stay away: two days after their day, a letter: "I came to <home> on the <day>, as I said
      I would, but nobody was home."
56. Save while a guest is visiting, load that save: the guest goes free at once (`visit ... is over (a load)`), and
    is never stuck in your house.

## Stage 12: the courier at home, and the world noticing (DKS-25, DKS-70)

57. **No mailbox to hang (DKS-70).** In a home you own, open DovahHub → Keepsakes → Letters.
    - See: **Write a letter** only; no **Hang a mailbox here**.
58. **An older save's mailboxes come down (DKS-70).** Load a save from 0.1.30 or earlier that had a mailbox hung at
    home (and a sealed letter in your pack, if one has).
    - See: the mailbox is gone from the wall and from beside the inns, the sealed letter's book is gone from your pack,
      and in the tab that letter is "On its way". A letter that waited in the home mailbox comes with the next courier.
    - Log: `Letters: mailboxes are gone (DKS-70): N taken down, the old mailbox record dropped, N sealed letters posted`.
    - Stay at home while a letter is due: the courier comes to you there.
59. With a trophy mounted at home, bring someone in: a spouse, a follower, an invited guest. When they stand near the
    trophy they turn their head to it and a corner notice shows what they said, e.g. `Lydia: "Frost Troll... did you
    take that yourself?"`. With DovahHeraldry, sometimes `"Your arms, on the wall. Very grand."`. At most one remark
    every 45 seconds, and once a game day per person per trophy.
    - Log: `Notice: <name> remarked on the trophy <trophy>: ...`.
60. Get a bounty high enough for posters in a hold, then walk past a guard there: once a game day they turn to you and
    say `"Hold on... I've seen your face on a poster."`. Log: `Notice: <guard> remarked on the player's poster in <hold>`.
    - Please say whether the head turn shows (the remark asks for it with the game's own SetLookAt; it can't be seen
      without playing).
61. **No sealed book to carry (DKS-70, in place of DKS-27).** Seal a letter: no "Letter to <name>" book comes into your
    pack, so there is nothing to drop, post or tear up; it's "On its way" at once.

## Stage 13: without DovahHub (DKS-30)

Keepsakes is a DovahHub add-on. Without DovahHub it must still load, keep what needs no screen, and say once which
parts need DovahHub. Use a test profile: untick DovahHub in MO2 (leave everything else as it is) and load a save that
has met Keepsakes before, with a trophy mounted and a poster keepsake in the pack if you have them.

62. **It loads, and says why the tab is missing.**
    - Log, at the start: `DovahHub not found: Keepsakes is a DovahHub add-on. Still working: ...` then `Needs DovahHub:
      ...`, and the pump's own hook (`game-thread pump: hooked the main loop's call to Main::Update ...`). No crash.
    - See, about five seconds after the save loads, once this session: "DovahHub Keepsakes can't reach DovahHub, so its tab,
      writing letters and mounting trophies are off. Wanted posters and the letters you're sent still work." Log:
      `DovahHub: told the player once that ...`. Load another save: it doesn't come again until the game restarts.
63. **What still works.** Get a bounty over the Wanted amount in a hold: posters go up (with the ink silhouette: the
    portrait comes from DovahHub). A courier letter still arrives and opens as a note. A kill of a new kind still says
    `Trophy: <name> (level N)`. A mounted trophy and posters already up stay where they are.
64. **Nothing happens silently.** Activate a mounted trophy, or read a poster keepsake from the pack: a corner notice
    says "This keepsake opens in DovahHub, and DovahHub isn't running." Log: `Tab: ... would open in
    DovahHub, which isn't running for Keepsakes`.
65. **The self-test runs without DovahHub.** Set `[Debug]` `bSelfTest=1` (or use Chronicle's `/keepsakes selftest`).
    Log: `Self-test: DovahHub isn't running for Keepsakes; every step still runs (none needs the tab)`, then every
    step as usual. The poster step draws the silhouette.
66. Tick DovahHub again for the rest of the playthrough: the tab is back and the message never shows.

## Stage 14: letters that don't wait (DKS-33; the letterbox gone since DKS-70)

67. **News of what you did comes first (DKS-33).** With letters already waiting (`/keepsakes letters`), buy a home.
    - See: the steward's letter comes with the next delivery, however many others wait or were sent this week. Buying
      two homes in one day brings both letters. A wedding, a child taken in or becoming Thane does the same.
    - Log: `Letters: queued, N waiting (home from The steward of ...)`, then `sent in book N by the courier` within a
      minute or so, not days later.
68. **Each letter says where it is.** Open DovahHub → Keepsakes → Letters.
    - See: letters still waiting say "On its way, arrives with the next delivery", "... in about a day" or "... in about
      N days", and their card says "It hasn't reached you yet." A letter the courier carries says "With the courier
      since the ...". With Skald's Mail installed it adds "With Skald's Mail, look in your mailbox." (Skald's Mail
      sends the game's courier to a mailbox, so the letter waits there). One in your pack, unread: "In your pack, not
      yet read".
69. **The letterbox is gone (DKS-34 to DKS-36, DKS-70).** Look beside an inn's door and on your homes' walls.
    - See: no letterbox anywhere. Steps 70 and 71 (its outside walls and its look) are retired with it.
70. (Retired with the mailbox, DKS-70.)
71. (Retired with the mailbox, DKS-70.)

## Stage 15: the letter form on a pad, and what a save keeps (DKS-38, DKS-39)

72. **The letter form works on a pad (DKS-38).** With the controller only, open DovahHub → Keepsakes → Letters → **Write
    a letter**. Move to **To**, press A, move down the list and press A on another person; do the same for **What
    it's for** (choose an invitation) and **Which home**.
    - See: each opens DovahHub's own list (the one its Settings use), not the system's grey pop-up. Moving in the list
      changes nothing; A chooses and closes it, B closes it unchanged. The postage line follows the person, and an
      invitation shows **Which home**. Seal the letter: it's "On its way".
73. **A quicksave while placing leaves nothing behind (DKS-39).** Press a trophy's **Mount on a wall here**, and while the preview follows your aim press Quicksave. Cancel with Sneak, then Quickload.
    - See: after the load, no plaque or mount stands where the preview was.
    - Log: `Removed: the placing preview this save was written with <FF...> from ...`.
74. **A hung mask or club stays on its mount (DKS-39).** Hang the dragon priest mask or the giant's club (check B),
    leave the house, come back, then save and load the save.
    - See: the mask (or club) is still on its mount each time, not on the floor, and it can't be picked up.
75. **Cancelling a move leaves the trophy up (DKS-39).** In the Trophies tab, choose a mounted trophy's **Move**, then
    press Sneak instead of choosing a wall.
    - See: "Placing cancelled.", and the trophy is still where it hung. Choose **Move** again and confirm a new wall: it
      comes down from the old place and goes up on the new one.

## Stage 16: asking first, and what a load puts back (DKS-46 to DKS-51)

76. **Taking down asks first (DKS-50).** Press a mounted trophy's **Take down**.
    - See: DovahHub's question box, "Take the ... down from the wall?", with the highlight on the safe choice. B leaves
      it up. (A sealed letter's **Tear it up** is gone with the sealed book, DKS-70.)
77. **The tab says why (DKS-50).** Away from any home, on a trophy's card press **Mount on a wall here**.
    - See: "Trophies are hung in a home you own. Go home first." under the buttons. Turn Letters off in Settings:
      **Write a letter** goes.
78. **Activate while placing does only the placing (DKS-46).** Mount a trophy at home, and confirm the wall with
    Activate while the crosshair is on the preview.
    - See: the trophy goes up, and nothing else answers the Activate.
    - Log: `Activated: ... while placing; not answered`.
79. **A quickload while placing ends it (DKS-46).** Start mounting a trophy, then Quickload.
    - See: after the load, nothing is being placed and nothing stands where the preview was.
    - Log: `Placing: ... forgotten (another save is loading)` or `cancelled (a menu opened: Loading Menu)`.
80. **A hung mask or club is where it hung after a load (DKS-47).** Hang one (check B), save inside the house, and
    load that save.
    - See: on its mount, as hung. If the log has `Trophy: <FF...> put back where it was hung`, it had started to fall
      and was put back.
81. **A vampire writes (DKS-48).** With Serana (or Babette) met, open **Write a letter**.
    - See: she is in the **To** list, and a letter to her is answered.
82. **A milestone in a town (DKS-48).** Reach a DovahHub milestone while inside a city with a friend in its hold.
    - See: a letter from that friend. The log has no `nobody the player knows in`.
83. **Torn remains give nothing (DKS-51).** Pay a bounty, then activate one of the torn posters left on the wall.
    - See: it comes away; no keepsake in your pack, nothing new in the Library.
    - Log: `Posters: torn remains pulled off in <hold>; nothing kept`.
84. **A kept poster's picture (DKS-51).** Tear down a wanted poster, then open the Wanted posters page at once.
    - See: the keepsake's card shows the poster's picture (within a second or two of tearing it down).
85. **No trophy from a raised foe (DKS-47).** Reanimate a wolf or bear you killed (or summon a familiar) and kill it.
    - Log: `Trophy: no (... a summon, a thrall or a reanimated corpse)`.

## Stage 17: a teammate's finish, care packages and found inns (DKS-58, DKS-61, DKS-65)

86. **A follower's finish counts (DKS-58).** With a follower, hit a wolf or a bear at least three times (or take a
    quarter of its health with DovahDamage installed), then let the follower land the killing blow.
    - See: "Trophy: ..." if it's the family's first or best, and on its card "Finished by <follower>".
    - Log: `Trophy: ... ; finished by <follower> after N hits of the player's`.
87. **Too little of your own doesn't (DKS-58).** Let the follower kill another one you hit once or not at all.
    - Log: `Trophy: no (... a teammate's kill, the player hit it too few times; ...)`.
88. **A care package (DKS-65).** Write "keeping in touch" letters to a friend with a trade (a smith such as Adrianne
    Avenicci, an innkeeper, an apothecary). About one answer in five brings something.
    - See: the answer's last line says what came with it, and the item is in your pack with the letter.
    - Log: `Letters: <name>'s answer comes with a care package (N x <form>)`.
89. **An inn a city mod moved (DKS-61).** Only with a city overhaul whose hold has no inn spot: walk outside near its
    inn's door.
    - Log: `Posters: <hold> had no inn spot; found the inn behind door ...`, then that inn's posters as
      in stage 2.

## Stage 18: what the player approved, switched on (DKS-54 to DKS-61, 0.1.27)

90. **Why a spot won't do (DKS-54).** Mount a trophy and aim at the floor, then too low on a wall.
    - See: "That's the floor. Look at a wall." then "Too low. Aim higher." at the top left, each once it holds.
91. **The pedestal's footprint (DKS-54).** Mount a bear or a troll.
    - See: Hearthfire's pedestal stands on the floor in front of the plaque as you aim, and goes when you confirm or
      cancel; the real one stands in the same place.
92. **The nudge (DKS-54).** While aiming, press Page Up and Page Down (or turn the mouse wheel, or the d-pad's up and
    down on a pad).
    - See: the preview moves up and down a step, never past the height limits. On a pad, d-pad up doesn't cancel the
      placing (the Favorites menu it opens closes again at once).
93. **Letters by person (DKS-55).** Open the Letters page.
    - See: a line for each person ("Ysolda · 3 letters · 1 unread"); pressing it opens their letters; Inbox, Waiting,
      Sent and All show only those. A received letter's card has Reply: the letter form opens on its writer.
94. **The Hall of Fame (DKS-59).** On a trophy's card press Pin, then Hide on another.
    - See: the pinned one under "Pinned" at the top; the hidden one gone until "Show hidden trophies (1)" is switched
      on. A trophy you've bettered says "A higher ... is on your wall" (or "You have a higher ... now").
95. **An inscription (DKS-59).** On a mounted trophy's card type a few words in Inscription and press Save.
    - See: "Saved."; the plaque's name under the crosshair ends with your words.
96. **Hold posters (DKS-56).** Run up a bounty (stage 2).
    - See: "By order of the Jarl of ..." at the foot of the new posters; three game days later they've yellowed.
    - Log: `Poster: <hold> has weathered (step 1 of 3)`.
97. (Retired: the mailbox's envelope went with the mailbox, DKS-70.)
98. **A kept poster at home (DKS-57).** In a home you own, on a kept poster's card press **Hang it at home**.
    - See: the poster on the wall as you tore it down; its card says "Hanging in ..."; Activate on it opens its card;
      Move and Take down (asks first) work; the keepsake stays in your pack.
    - Log: `Posters: kept poster N (<hold>) hung in <home>`.
99. **Mark a poster wall (DKS-61).** In a town, look at a wall, open the Wanted posters page and press **Mark a poster
    wall here**.
    - See: "Posters will go up on this wall in ...", or why not (not in a hold's town, not a wall).

## Stage 19: portraits, charters and the writing box (DKS-62 to DKS-64, 0.1.28)

100. **Order a portrait (DKS-62).** With a follower or your spouse, open DovahHub's People on them once (so DovahHub has
     their picture), then the Keepsakes tab's **Portraits and charters** page. Choose them under Whose portrait and
     press **Order a portrait**.
     - See: "A portrait costs 100 gold. You have ..."; after ordering, 100 gold less and their row "Ready on the ...".
     - Log: `Frames: portrait N of <name> ordered for 100 gold`.
101. **Hang it (DKS-62).** A game day later, at home, press **Hang it at home** on its card.
     - See: the oak frame on the wall with their likeness inked on parchment and their name under it; Activate on it
       opens its card; Move and Take down (asks first) work.
     - Log: `Frames: portrait:N hung in <home>`.
102. **A charter (DKS-63).** Become Thane of a hold (or buy a home) and wait for the Jarl's (or the steward's) letter.
     - See: "Charter: Thane of ..." (or "Deed to ...") on the page; hung at home it shows your arms (DovahHeraldry) or
       a wax seal, the grant, the day and who gave it.
     - Log: `Frames: a charter came with the letter thane:...`.
103. **A writing box (DKS-64).** At home, on the Letters page press **Place a writing box here**, aim at a table and
     press Activate.
     - See: 60 gold less, the box on the table facing you; "Look at a table or the floor." when aiming at a wall.
     - Log: `Frames: writing box N set down in <home>`.
104. **Write at it (DKS-64).** With paper but no quill or inkwell, stand by the box and open the letter form.
     - See: "You're at a desk: its quill and inkwell are yours to use." Activate on the box opens the letter form.

## Stage 20: an order across a load, and a box that won't go down (DKS-66, DKS-67, 0.1.29)

105. **An order across a load (DKS-66).** Note your gold, order a portrait (step 100), and quickload at once.
     - See: the gold as it was in that save, and no new portrait on the page.
     - Log: `Frames: portrait order from an earlier save dropped` (or nothing, if the order finished before the load).
106. **A writing box that can't go down (DKS-67).** Press **Place a writing box here**, aim at a wall (refused), then
     at a spot the game can't place it, or cancel with Sneak.
     - See: no gold taken. With a box already down, move it and cancel or fail: the old box is still where it was.

## Stage 21: horse portraits (DKS-68, 0.1.30)

107. **A horse's portrait (DKS-68).** With DovahStable 0.3.42 and a horse of your own, open its card on DovahStable's
     Horses page once (it takes a new, larger picture), then the Keepsakes tab's **Portraits and charters** page.
     - See: your living horses after the people under **Whose portrait**, as "<name>, your horse". A horse whose picture
       is out of date says "DovahStable has no up-to-date picture of this horse. Open its card on DovahStable's Horses
       page to take one." Otherwise order it, and a day later hang it as in steps 100 and 101: the horse inked in the
       oak frame with its name.
     - Log: `Frames: DovahStable 0.3.42 found: its horses can sit for portraits`. With an older DovahStable, or none:
       no horses on the list (`... can't share its horses' pictures` or `not found`).

## Stage 22: no mailboxes, and letters worth reading (DKS-70, DKS-71, 0.1.31)

108. **Every letter by courier (DKS-70).** See stage 10 (step 49), stage 11 (step 53) and stage 12 (steps 57, 58 and 61):
     sealing a letter sends it, no mailbox hangs beside an inn or at home, and an older save's mailboxes come down.
109. **Milestones worth a letter (DKS-71).** Pick your first nirnroot, read books, mix potions: whatever milestone
     tiers they reach, no letter comes.
     - Log: `Letters: milestone life:milestone:<title>:<tier>: not one worth a letter`.
     - Kill your first dragon (or clear the 50th dungeon, see a whole questline through, reach a year in Skyrim): a
       letter comes from someone you know in that hold, in words for that news ("They're saying you killed a dragon and
       something of it went into you. ..."), not "Everyone here is talking about you: ...".
110. **Writers spread across the hold (DKS-71).** Over a few weeks of letters, note who writes.
     - See: different people, not the same friend each time; a friend is likelier than an acquaintance, but
       acquaintances write too. Nobody writes twice in seven days, except to answer a letter of yours.
     - Log, when someone would have written again too soon: `not queued (<name> wrote this week)`. When everyone in that
       hold has written this week: `nobody the player knows in <hold> who hasn't written this week`.
111. **An older save's waiting letters (DKS-71).** Load a save from 0.1.30 or earlier with letters waiting (a nirnroot
     letter, say, or two from one person a day apart).
     - Log: `Letters: N waiting letters dropped on load (DKS-71)`, with one `dropped on load (DKS-71: not sent under the
       new rules)` line for each.

112. **Nothing to tear up (DKS-70, 0.1.32).** Write and seal a letter, then find it under Sent on the Letters page.
     - See: "On its way, due on the ...", and no **Tear it up** button on its card (nor on any letter of an older save
       after it loads).

## Four checks to make while you play (DKS-26, DKS-44)

Four things in Keepsakes are informed guesses that only the game can settle. Each check below says what to do, what
right looks like, what to screenshot, and what to send. Do them in any order. A save you can throw away is best for
A and C, because they use the console.

The log is `Documents\My Games\Skyrim Special Edition\SKSE\DovahHubKeepsakes.log`. It's rewritten each time the game
starts, so copy it before you start the game again. Screenshots: F12 in Steam, or Print Screen.

### A. Becoming Thane: does the letter come at the right moment, from the right hold?

Keepsakes reads the quest **FavorJarlsMakeFriends** and guesses that stage 15 means Thane of the Reach, 25 the Rift,
35 Haafingar, 45 Whiterun, 55 Eastmarch, 65 Hjaalmarch, 75 the Pale, 85 Winterhold and 95 Falkreath.

1. **The two-minute check first.** On any save, run **(Chronicle)** `/keepsakes selftest` and wait for the `DONE`
   line (about a minute; the Self-test section below says what it does).
   - Right looks like: nine log lines starting `Self-test: Thane guess:`, each ending `(agrees)`, and the line
     `SELFTEST keepsakes guesses PASS 9 stages, 9 holds; ... the quest's objectives agree 9/9`.
   - If any line says `names <another hold>` or `names no hold`, that stage's guess is in doubt. Note which.
2. **The real moment.** Play until a Jarl names you Thane. Whiterun is quickest: finish Dragon Rising, buy Breezehome
   from Proventus Avenicci in Dragonsreach (5,000 gold; `player.additem f 5000` if you're short), then talk to Jarl
   Balgruuf.
   - The moment the Jarl says you're Thane, open the console and type `sqs FavorJarlsMakeFriends`. It lists the
     quest's stages. **Screenshot it.**
   - Right looks like: the log has `Letters: Thane of Whiterun (FavorJarlsMakeFriends stage 45)` at that moment (not
     before, not long after), and within a game day or two a courier brings "A letter from The Jarl of Whiterun
     Hold" that names Whiterun.
   - Wrong looks like: no `Thane of` line, a different hold in it, or the line appearing earlier in the quest (when
     you were only asked to help, say). Write down what happened in game at the time.
3. Each time you become Thane of another hold through play, check the same `Thane of <hold>` line.
4. **Send:** `DovahHubKeepsakes.log`, the `sqs` screenshot, and a line saying which hold you became Thane of.

### B. The giant's club and the dragon priest's mask on their wall mounts

Most trophies are Hearthfire's own pieces standing on Hearthfire's pedestals, and the two skulls hang on plaques (D).
These two hang on wooden mounts Keepsakes adds: the club lies in two forged iron cradles, and the mask rests on
leather-lined temple pads and a chin rest.

1. Get the two trophies. A trophy is your first kill of its kind, or a higher level than your best so far. A corner
   message says **"Trophy: <name> (level N)"**.
   - Outdoors (outside Whiterun's gate, say), open the console: `tgm` (so they can't kill you), `player.placeatme
     23aae 1` (a giant), kill it, then `player.placeatme 23a93 1` (a dragon priest), and kill it. `tgm` again turns it
     off.
   - No "Trophy:" message? The log says why (`Trophy: no (... the giant family's best is N)`): your save already
     killed a bigger one. Spawn another and try again, or use a newer save.
2. Go into a home you own. Open DovahHub → Keepsakes → Trophies, pick the giant, press **Mount on a wall here**, look
   at a bare wall at chest height, and press Activate. Do the same with the dragon priest, on another stretch of
   wall.
3. Look at each from the front, then from the side.
   - Right looks like, **club:** it lies flat along the wall, level, resting in both iron cradles, with the plaque just
     above it. Its head is wider than the cradles hold, so past the end of the rail it may just touch the wall.
   - Right looks like, **mask:** it sits on the padded mount, upright, facing out into the room, its face clear of
     the wall and the board, with the plaque just above it.
   - Wrong looks like: floating in front of the cradles or pads, sunk into the wall or the board, tilted, upside
     down, or facing the wall. Check that neither temple pad nor the chin support pokes through the front.
4. **Screenshot** each from the front and from the side, close enough to see where it rests on its mount.
5. **Send:** the four screenshots, `DovahHubKeepsakes.log` (it has `Trophy: <name> mounted in <home>`), and for
   anything wrong, which way and roughly how far: "about a hand too far into the wall", "a finger too high", "turned
   a quarter round". Those map straight onto the numbers to change (`trophy::DisplayFor` and `trophy::parts`: in and
   out, up and down, and the turn).

### C. Marking where wanted posters hang

Until spots are marked in game, posters only go up beside each hold's inn and main gate, at places found by a ray
from the door. Marked spots are exact, and they're yours. This needs Chronicle (its input bar runs the command).

1. In a town, stand where a passer-by would read a notice: by the main gate, the inn door, or the market. Look
   straight at a **flat outside wall** at about head height, from a few steps away (within about 10 m).
2. Open Chronicle's input bar and type `/keepsakes.poster.mark`. In a town it uses that town's hold. Elsewhere,
   name it: `/keepsakes.poster.mark Rift` (Whiterun, Rift, Haafingar, Eastmarch, Reach, Falkreath, Hjaalmarch, Pale,
   Winterhold).
   - Right looks like: **"Marked a poster spot for <hold> at (x, y, z), facing N. Saved in <path>."**
   - "Not marked: ... Look at a wall." means the crosshair wasn't on a wall it can use (too far, a door, a sloped
     roof, a fence). Move closer, or pick plainer stone or wood.
3. **Check it** (a throwaway save, since this adds a bounty): `/keepsakes bounty 1000`, then `/keepsakes update`.
   A wanted poster with your face should appear on that wall within a few seconds. **Screenshot it.** Pay the bounty
   to a guard afterwards.
4. Aim for two spots per hold: one by the main gate and one by the inn or the market. All nine holds: Whiterun,
   Riften, Solitude, Windhelm, Markarth, Falkreath, Morthal, Dawnstar and Winterhold. Any you do are useful.
   `/keepsakes posters` lists every spot so far.
5. **Send:** `PosterSpots-marked.json`, the file the reply named. With Mod Organizer 2 it's in
   `overwrite\SKSE\Plugins\DovahHubKeepsakes\`; without it, in the game's `Data\SKSE\Plugins\DovahHubKeepsakes\`. Add
   one screenshot per hold if you can. The marked spots then ship with the next beta, so every player gets them.

### D. Every trophy on its pedestal or its plaque (DKS-44)

1. Mount a Hearthfire trophy (a wolf, a bear, a troll) and, if you have one, the dragon skull, each on a bare wall.
2. Right looks like, **a figure:** it stands upright and level on Hearthfire's trophy pedestal, the pedestal flat on
   the floor at the foot of the wall and clear of it, the figure centred under its plaque, its feet on the pedestal's
   top, not sunk into it or floating above it.
3. Right looks like, **the dragon skull:** it hangs on the wall the right way up, its jaw underneath and level, its
   snout pointing out into the room, its horns against a plaque about twice the usual size, nothing on the floor.
4. Wrong looks like: anything on its side, tilted, facing the wall, sunk into the pedestal or the wall, or a pedestal
   standing off the floor or sunk into it.
5. **Screenshot** each from the front and the side, and **send** them with the log (it has `Trophy: <name> mounted in
   <home> (floor ..., on the large pedestal, plaque at ... scale ...)`).

### What to send, all together

| Check | Send |
|---|---|
| A. Thane | `DovahHubKeepsakes.log`, the `sqs FavorJarlsMakeFriends` screenshot, which hold |
| B. Mounts | 4 screenshots (club and mask, front and side), `DovahHubKeepsakes.log`, which way anything is off |
| C. Poster spots | `PosterSpots-marked.json`, a screenshot per hold |
| D. Pedestals and plaques | screenshots of a figure and the dragon skull (front and side), `DovahHubKeepsakes.log` |

## Self-test (DKS-23)

A run of Keepsakes' own checks in the game, about a minute long. **It changes the save it runs in: load one you can
throw away** (a new character in Whiterun is ideal), and don't save during or after it.

How to start it, any one of:
- **(Chronicle)** `/keepsakes selftest`, then close the console or input bar. The reply ends with the DONE line.
- `Data\SKSE\Plugins\DovahHubKeepsakes.ini`, `[Debug]` `bSelfTest=1`: it runs once, ten seconds after the first save
  loads in that session, and sets the flag back to 0 itself (`Settings: [Debug] bSelfTest set back to 0 after its run`).
- DovahHub's Settings > Diagnostics > **Run self-test**, once DovahHub serves it (0.98.0, DHUB-74). The log then says
  `Self-test: DovahHub's Diagnostics can run it`; before that, `not listed in DovahHub's Diagnostics (...)`. In
  Keepsakes' turn DovahHub closes (the letter has to open as a note in front of the game) and opens again on
  Settings when Keepsakes is done.

Stand indoors or in a quiet street, facing an open space: it hangs things a step or two in front of you. Each step
reads the game afterwards; a call that merely returned isn't a pass. A step that can't run here (a feature switched
off, no free letter book) is a SKIP with the reason, not a FAIL.

| Step | What it does and checks |
|---|---|
| `trophy` | Records a test dragon priest trophy and mounts it before you through the player's own path (mask, mask mount and plaque). Each part is placed, enabled, loaded, in your cell and the right object, and the mask can't be taken. |
| `poster` | In the hold you're in (else the first without posters), raises the bounty to 1,000 (or your `iWanted`) and checks the game reads it. Waits for the poster to be drawn, with DovahHub's portrait or the ink silhouette (the line says which), hangs one before you and checks it shows that texture. Then puts the bounty back to what it was and takes the poster down. |
| `letter-open` | Hands a Thane letter straight into your pack (the courier's walk is the shortcut) and opens it as you would from the inventory. Checks it opened as Skyrim's note, with the letter's own text and no `{0}` left in it, that the letters heard it was read, and that it closed. If reading it from the pack doesn't open it, it tries the reader directly and says so (DKS-21's path). |
| `letter-write` | Spawns a farmer (Skyrim.esm WEFarmerMale) and writes them a thank-you, without taking paper, ink or postage. **The shortcut:** the days on the road are skipped and logged (`Letters: self-test shortcut: ...`). Checks it was delivered, that the game's relationship rank went from 0 to 1, and that their answer came back in a book you can read. |
| `correspondence` | DKS-24's letters: spawns a farmer and seals an invitation to the place you stand ("Will you come and see me soon?"). Checks it is "On its way" at once (DKS-70: sealed letters go with the courier). The shortcut delivers it; the answer must say yes and pick up the question. Their answer comes back in a book you can read. **The shortcut** brings the visit's day forward: the farmer must come to you, be on the game's sandbox package (DKS-25: wandering, not standing still), and go when the visit ends. Also logs whether you stand at a desk. |
| `courier` | DKS-70: queues a test answer and has the timer send it, standing where you are (at home too): the courier must take it, since no mailbox keeps a letter back now. |
| `noticed` | DKS-25: places a farmer beside the `trophy` step's mask, between it and you, and has them remark on it at once (whatever the cooldown). Checks a remark was made about that trophy. Whether their head visibly turns can only be seen in game. SKIP when the trophy step didn't mount one. |
| `guesses` | The open guess about becoming Thane: for each FavorJarlsMakeFriends stage (15 to 95), the hold it picks, the quest's own objective text, and whether the Jarl's letter names that hold. One log line per stage; a FAIL if a letter misses its hold or an objective names another hold. |
| `cleanup` | Takes away everything the run placed (the trophy's three parts, the poster, any poster a spot near you put up, and the farmers) and the letter books it gave you, puts the bounty back, and puts every Keepsakes record back as it was before the run. Checks that each one is the same as before. |

While it runs, nothing it makes goes into DovahHub's story or Library, and no letter is sent or delivered by the
timer. A save loading mid-run ends it (`cleanup FAIL another save began loading ...`): that save was left alone.

Where the lines land: `DovahHubKeepsakes.log`, one line per step and a last one with the totals, in the suite's format:

```
SELFTEST keepsakes trophy PASS a dragon priest mask on its mount, with its plaque, before the player in ...
SELFTEST keepsakes poster PASS Whiterun: bounty 0 -> 1000 (tier wanted), the poster drawn with the portrait and hung: ...
...
SELFTEST keepsakes DONE pass=9 fail=0 skip=0 ms=58410
```

The lines before each step (`Self-test: <step> (...)`) and the feature's own lines in between say what happened. When
DovahHub ran it, the same steps are in its Diagnostics list and in `DovahSuite-SelfTest-<runId>.log`.

## What only the log or a file can show

- `Data\textures\DovahHubKeepsakes\made\` holds one DDS per poster (MO2: Overwrite); old ones are removed.
- `Data\PrismaUI\views\DovahHub\modules\keepsakes\made\` holds the pictures of posters you tore down.
- `Data\SKSE\Plugins\DovahHubKeepsakes.ini` holds the settings.
