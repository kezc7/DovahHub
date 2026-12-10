# DovahHeraldry: playthrough script (0.4.59-beta)

What to do in a normal playthrough to touch every feature, in an order that fits a real game. Each step says what you
should see and the line in `Documents\My Games\Skyrim Special Edition\SKSE\DovahHeraldry.log` that proves it.
Nothing here has been seen in game yet; everything was tested outside it (unit tests, the page in a browser inside
DovahHub's own shell, the textures and the meshes rendered on their own).

Install: the zip, with `DovahHeraldry.esp` enabled. DovahHub 0.95 or later. XPMSSE for the cape, and HDT-SMP for it
to move (both are in the JOJ list). DovahStable 0.3.4 or later for the barding (section 12).

## 1. Start

1. Start the game and load or begin a character.
   - Log: `DovahHeraldry 0-4-59-0 loading on Skyrim 1.6.1170`, `suite: DovahHub ... -> Herald tab registered`,
     `home banners: DovahHeraldry.esp has the banner`, `standing banners: DovahHeraldry.esp has the standing banner
     and its packed form`, `worn: DovahHeraldry.esp has the heraldic shield`, `worn: DovahHeraldry.esp has the
     heraldic cape`, `worn: DovahHeraldry.esp has the heraldic barding`, `worn: DovahHeraldry.esp has the heraldic
     tabard`, `DovahHeraldry: game-thread work goes to DovahHub 0.97.4-beta's pump` (without DovahHub: `DovahHeraldry: game-thread pump: hooked the main loop's call to
     Main::Update ...` and later `... first frame on thread <n>`), `textures: folder ...\Data\textures\DovahHeraldry\arms`.

## 2. Your first arms (DHR-7, DHR-10, DHR-11, DHR-38)

2. On a new character, open DovahHub and go to Integrations > DovahHeraldry, before or after you take a standing
   stone.
   - You see arms already made for you, with the blazon written under them.
   - Before a stone they fit your race only. Log: `arms seeded for the player (Skyrim.esm|0x..., no stone): <blazon>
     (provisional: seeded again when you take a standing stone, unless you change them first)`.
   - Take your first stone (the Guardian Stones outside Helgen): a moment later your arms are seeded again with the
     stone's charges, once. Log: `arms seeded again for the player, who took the <stone> stone (...): <blazon>`, then
     `textures: ready ...`. A second stone later changes nothing.
   - If you change, roll or paste arms before taking a stone, they are yours and a stone leaves them alone. Log:
     `arms set for player: ... (yours now: no longer seeded again by a stone)`.
   - A save from 0.4.0 or earlier whose arms are still the untouched no-stone ones: on load, `arms: this save's arms
     are the first ones seeded before a standing stone, untouched: provisional`, and the first stone reseeds them.
3. If you start a second character of another race and stone, its arms differ. Reloading either keeps them, and a
   provisional save stays provisional (`co-save: the player's arms are provisional ...`).

## 3. The Herald tab (DHR-9, DHR-28, DHR-13, DHR-15, DHR-26, DHR-14, DHR-33)

4. The page fits DovahHub's panel with no scrollbar; the Settings button at the top right is whole.
5. With the controller:
   - Pick a part (Shape, Field, Charges and so on) with A: the highlight stays on it.
   - Press Down: it goes to that part's options. Choose one with A: the shield and blazon change, and the highlight
     stays where it was.
   - Roll and Undo work. Locks ("Keep when rolling") keep their part.
6. Charges: the five rampant beasts (wolf, bear, horse, sabre cat, mammoth) are there beside the heads and the walking
   bear.
6b. The charges at chief size (DHR-43): give the arms a chief, then open "On the chief". Each thumbnail is a close-up
    of the chief with one charge filling it. Tree, Anvil and Ship read as what they're called: a round-crowned tree
    on its roots, an anvil with its horn to the left, a ship under sail. Pick each and look at the shield too.
    "Colour on the chief" shows the same close-up. With charges on the field too, the choices still look different
    from each other: the field's charges aren't in the thumbnails.
6f. More fields and ordinaries (DHR-17): Field ends with Per saltire, Bendy and Bendy sinister; Ordinary ends with Pile
    and Pall; a new Canton row comes after Bordure. Pick a pile with Charges: two sit either side of it. Pick a pall: three
    sit in its openings. Add a canton and a bordure: the canton lies over the bordure in the upper corner. The blazon
    reads "..., a pile Or between two towers argent" and so on. First colour now ends with Potent (blue crutches on
    white), and Ordinary with Two bars, Two chevronels and Two bendlets; the blazon says "two bars gules between three
    crowns azure". In the banner editor, a layer's colours end with the three furs. Line of partition and Ordinary
    line end with Raguly (slanted battlements) and Dovetailed (tabs wider at the top).
6h. Armed and langued (DHR-18): pick Charges: Rampant wolf, Charge colour Silver on a blue field. Two new rows appear,
    Claws and teeth and Tongue. Set both to Red: the claws on all four paws and the tongue turn red, and the blazon
    reads "..., a wolf rampant argent armed and langued gules". Try the rampant bear and sabre cat (its fang is
    armed too). Pick a tower: the two rows go away. Copy the share code, paste it back: the red claws and tongue stay.
6n. Postures (DHR-21): pick Charges: Rampant wolf. A Posture row appears: Rearing, Walking, Standing, Sitting and
    Lying down. Each option shows the wolf so; pick each in turn. The big shield shows the wolf walking with a forepaw
    raised, standing on all four, sitting on its haunches, or lying with its head up. The legs behind are tucked behind
    the body, with no line through it. The blazon reads "a wolf passant", "statant", "sejant" or "couchant". Try the
    bear (no Walking: the walking bear is a charge of its own), the horse, the sabre cat and the mammoth (no Standing,
    for the same reason). With a Crown and Holding a sword, the crown sits on the head and the sword is at a forepaw
    in every posture. Copy the share code and paste it back: the posture stays. Rearing gives the same beast as before.
6o. Children's marks (DHR-21): in the blazon box, type "Azure, a wolf's head erased argent, a martlet argent for
    difference": a small bird appears at the top of the shield. Try "an annulet", "a fleur-de-lis", "a rose", "a cross
    moline" and "an octofoil": each draws its mark. Children aren't listed yet: who they are waits on a decision.
6p. Family (DHR-49): with DovahHub 0.98.3 or later and someone in DovahHub's Family tab (a spouse, an adopted child),
    open the Herald tab: a Family tab sits beside Heraldic arms and Banner. Open it: under Our arms, my arms and my
    spouse's on one shield, with the blazon. Beside them, a card for each spouse and child. Each child bears my arms
    with their mark, by birth order: the eldest a label, the second a crescent, the third a mullet. A baby with no
    actor yet shows the arms with no Edit button. Edit their arms on a child: the Herald tab opens on them. Roll
    once: "Use the family arms" appears above; press it, and they bear my arms with their mark again. Change my own
    arms: every child's change with them, unless they've been given their own. Add or remove someone in DovahHub's
    Family and open the tab again: the cards follow (log: `family: ...`). With an older DovahHub, there's no Family
    tab.
    DHR-21: other mods asking DovahHeraldry for a family member's arms (GetArmsSvg, GetArmsJson, GetArmsTexture) now
    get them: every spouse's as the Herald tab shows them, and a child's the family arms with their mark. When I change
    my arms, each such child is said to have changed too (kMsgArmsChanged), so those mods ask again. DovahHub's own
    Family page shows my arms on my card; showing the spouse's and children's there is DovahHub's (DHUB-83).
6x. The gallery (DHR-23): the Family view ends with Everyone's arms: my own first, then each follower with me ("With
    me now"), then anyone else given arms or a difference in this save, such as a follower I've parted from ("Given
    arms in this save"). A spouse or child is shown once, on their family card above, not again here. Edit their arms
    opens the Herald tab on them. With no family in DovahHub but a follower with me, the Family tab still shows, for
    the gallery alone. When I change my arms, each follower bearing them with a difference is announced as changed
    too (kMsgArmsChanged), as each child bearing them with a mark already is. When DovahHub's Family changes (someone
    added, removed or moved), each of them is announced too, so DovahHub's Family page draws a new child's arms at once.
6aa. DovahHub's Family page (DHR-23, DovahHub 0.98.7 or later): open DovahHub's Family page and pick a spouse or a
    child. Under their details, an Arms block: "Child 2 · crescent" (or "Spouse"), the blazon, and an Edit their arms
    button. A child given arms of their own also has Use the family arms: pressing it gives them the family's arms with
    their mark again, and the button goes. Edit their arms opens the Herald tab on them. The Herald tab's Family view
    then says my family's arms are on DovahHub's Family page and keeps only the gallery. Log at start: `family: the
    family's arms are on DovahHub's Family page`. With an older DovahHub nothing changes: the Family view is as in 6l.
    The gallery too (DHR-53, DovahHub 0.99.0 or later): under the family tree, an Everyone's arms block with a shield
    for me, each follower with me and anyone else given arms or a difference, never a spouse or a child. Each shield
    has its name, "My own arms", "With me now" or "Given arms in this save" (with the difference, "· bordure"), the
    blazon and Edit their arms, which opens the Herald tab on them (on me, for mine). Give someone arms in the Herald
    tab and their shield appears on the Family page without reopening it. The Herald tab's Family view then shows
    only one line: my family's arms and everyone else's are on DovahHub's Family page. Log at start: `family: the gallery of everyone else's arms is on DovahHub's Family page`. With DovahHub
    0.98.7 or 0.98.8 the gallery stays on the Herald tab.
6y. Drawing a charge (DHR-23): a Draw a charge row, after Charges. It shows a 32 x 32 grid: click or drag to fill
    cells (dragging over filled ones empties them), or put the cursor on it and use the arrows and Space or Enter.
    Clear empties it. Use as my charge puts the drawing on the field, traced into a smooth outline, in the field's
    arrangement and the charge colour, and it can be counterchanged, placed by hand and so on like any charge. The
    blazon calls it "a device of my own"; typed back into the blazon box it isn't read (the blazon can't carry a
    drawing), but a share code carries it whole. Picking a built-in charge afterwards drops the drawing; opening the
    row again shows the drawing the arms bear.
6z. The 3D view (DHR-23, DovahHub 0.97.7 or later): under my arms, See it in 3D. The shield picture gives way to
    DovahHub's 3D view: someone of my race and sex wearing the heraldic shield on the left arm and the heraldic cape,
    each showing my arms (the shield painted, the cape as cloth). Wearing the heraldic tabard, they wear it in the
    cape's place. It turns with a drag, the wheel and the right stick,
    and zooms with the triggers. Press the button again, or change anything, and the picture comes back. Choose a
    follower in Whose arms and do the same: they wear their own arms. A part whose texture isn't drawn yet shows its
    plain face. Log on a miss: `worn: no 3D preview for ...`.
    See the barding in 3D, beside it, shows my barded horse from the side (DHR-23): a horse showing my arms this
    session (DovahStable's Barding on), or else the horse I last rode, wearing the barding with my arms. A horse that
    is nearby and already dressed shows as it is, coat and saddle and all (log: `worn: the 3D view shows horse <id>
    as it is`); otherwise it is built from its records, in its base coat (`worn: the 3D view builds horse <id> from
    its records`). The first time, it may say it is drawing the barding: press it again. For a follower, their horse
    once it wears the barding with their arms. With no horse at all: "There's no barded horse to show for these arms
    yet".
6q. The full achievement (DHR-50): open Helm. The big view becomes the whole achievement: an iron helm over the
    shield, with mantling in the shield's colour lined with its metal. Try Gold and None (None takes the helm, the
    mantling and the crest away). Open Crest and pick a charge: it stands on a twisted wreath on the helm; Crest
    colour changes it. Open Supporters: sabre cats, wolves, bears, horses, or a horse and a wolf. They stand
    on a grassy mound either side, forepaws on the shield, facing it. Type a motto in the box under Roll and Undo
    (up to 40 letters): a scroll appears under the shield with the words on it. Roll: the shield changes, and what is
    round it stays. Type a blazon: the same. Copy the share code and paste it back: the achievement comes too. Go
    back to any other layer: the big view is the shield again.
6r. New beasts (DHR-50): in Charges, pick Elk, then Goat. Each has antlers or horns and hooves, and the Posture row
    gives all five postures, rearing included. Roll many times: neither ever comes up by itself.
6s. Charge packs (DHR-51): the mod ships a small Samples pack (Data\SKSE\Plugins\DovahHeraldry\Charges\Samples).
    Log at start: `packs: samples: 3 charges` and `packs: 3 charges from 1 packs`. In the Herald tab, a From packs row
    appears: Feather, Key and Lantern, named in the chosen language. Pick the lantern: it takes the charge colour,
    with its dark window, and the blazon reads "... a lantern Or". Copy the share code. Rename the Samples folder (or
    move it out), restart, and paste the code back: a plain roundel stands in, and the note under the blazon says the
    pack "samples" isn't installed. Put the folder back. To try a pack of my own, see "Making a charge pack.txt" in
    the Charges folder.
6m. Earned parts (DHR-20): in DovahHub's Settings tab, turn on Earn some parts in play. In a game where I haven't
    taken a dragon soul yet (a new game, before Whiterun's watchtower), open the Herald tab's Charges: Dragon is
    greyed, and the note under the options says I can bear it once I've taken a dragon's soul. Roll a few times: no
    dragon. Take the first dragon soul at the watchtower, open the tab again: Dragon can be chosen, and Your Story has
    one line about it (only one, however many souls follow). Turn the setting off: Dragon is open whatever the save.
    With the setting on, the Sun is greyed too, with its own note, until I walk in Sovngarde (the main quest's end).
    Arriving there opens it, and Your Story gets one line. A save already past Sovngarde opens it on load. Log:
    `earned: sovngarde (standing in Sovngarde)` or `(Sovngarde's quest done)`.
6t. Thanes' cantons (DHR-20): a new row, Thane's canton, after Canton. It lists None and the nine holds; each draws a
    small canton in the top left (the dexter chief) in that hold's own design: a partition in two tinctures, no
    charge. A hold is greyed until I'm its Thane, whether Earn some parts in play is on or off (DHR-68); the note
    under the options says "Become Thane of Whiterun first." (and so on, one for each), and so does the greyed
    option's tooltip. Arms that already bear a hold's canton keep it. A hold whose Thane the game can't say isn't in
    the row at all (log: `thanes: the Thane's canton row leaves out <holds>`); in a plain Skyrim.esm game, none is.
    Become Thane of Whiterun (Balgruuf, after buying Breezehome): within a few seconds of the ceremony, or at the next
    load or change of place, Whiterun's canton opens, and Your Story gets one line ("Whiterun: I was made its
    Thane, ..."). Pick it: the blazon ends "a canton per bend Or and vert for Whiterun", and a share code carries it.
    Picking a Canton colour takes its place, and picking a hold takes the Canton's. A save where I'm Thane already
    opens those holds on load. Log: `earned: thane-whiterun (Thane of Whiterun)`; if the game's record can't be read,
    one line `thanes: ... so no Thane's canton is opened by play`.
6u. Guild offices (DHR-20): Charges ends with four charges drawn in the spirit of the guilds' own signs: Eye with
    rays, Battle-axe (two blades, a spike above), Lozenge over a ring and Open hand (a right hand's print: the palm,
    and each finger and the thumb apart from it, the field showing between, the fingers fanned and the thumb splayed
    out to the left; DHR-54).
    Each draws on the shield, on a chief and as a crest, and the blazon names it ("an eye irradiated Or", "a
    battle-axe", "a lozenge surmounting an annulet", "a dexter hand appaumée"); typed back into the blazon box, each
    is read. Arms from before 0.4.28 that bore the old book, bugle-horn, purse or dagger now bear the same office's
    new charge. With Earn some parts in play on, each is greyed, with its own note, until I head its guild: the eye
    once I'm Arch-Mage (the end of "The Eye of Magnus"), the battle-axe once I'm Harbinger (the end of "Glory of the
    Dead"), the lozenge once I'm Guild Master (the end of "Under New Management"), the hand once I'm the Listener (the
    end of "Whispers in the Dark"). Within a few seconds of that quest's last stage, or at the next load
    or change of place, it opens, and Your Story gets one line ("I became Arch-Mage, ..."). A save that holds an
    office already opens it on load. Rolls never draw these four. Log: `earned: arch-mage (the office held)`.
6v. Sibling deeds (DHR-20): with Earn some parts in play on, pick Charges: Rampant horse. In the Posture row, Rearing
    is open and the other four are greyed, with a note, until a foal of mine is born in DovahStable. When one is
    (DovahStable's "has given birth" message), they open at once, and Your Story gets one line. Charges ends with a
    Cogwheel, greyed until I've built a Reclamator in DovahWorks; placing one opens it within a moment (or within a
    few seconds of the next load), with its own line. A save with a recent foal (its birth still in the horse's bond
    log) or a Reclamator already standing opens them on load. Without DovahStable or DovahWorks they stay greyed with
    the setting on. Log: `earned: foal (a foal born in DovahStable)`, `earned: reclamator (a Reclamator built in
    DovahWorks)`.
6w. Cantons offered (DHR-20): the first time I open the Herald tab after taking a dragon's soul, a line above my arms
    asks "I've taken a dragon's soul. Add the dragon's canton of honour to my arms?", with Add and Not now. Add puts a
    canton gules with a gold dragon in the top left (in place of any canton there), and the blazon ends "a canton
    gules charged with a dragon displayed Or". Not now leaves my arms as they are. Either way it isn't asked again in
    that save. Being made a Thane asks the same for that hold ("Whiterun: I'm its Thane. Add its canton to my arms?").
    This happens whether Earn some parts in play is on or off: the cantons are offered, never put on by themselves.
    The Thane's canton row also ends with Dragon's canton and Dragon's head canton: the same canton gules with a gold
    dragon's head, jaws open, instead of the whole dragon ("a canton gules charged with a dragon's head erased Or"). The
    offer always puts on the whole dragon; the head is a choice in that row, greyed until the dragon is earned, like the
    whole one. Once either is borne, the offer isn't made. Any canton now lies over the field's charges: one that falls
    in the top left is covered by it, not drawn over it. Log: `arms set for the player: ... (the dragon canton,
    offered)` or `the dragon canton offered: not now`.
6l. Married (DHR-21, DHR-49): with DovahHub 0.98.3 or later, in a game where DovahHub's Family tab lists a spouse,
    open the Herald tab (with an older DovahHub there is no spouse; log: `family: DovahHub 0.98.3 or later lists
    the spouse and children; until then there are none`). Log on load: `family: 1 spouse, ... arms impaled with
    <name>`. The spouse is in Whose arms, even when they're at home. On my own arms, With my spouse sits beside Roll and Undo: press it
    and the big shield shows my arms on the left and the spouse's on the right, the charges in proportion, with a
    line down the middle; the message under Share gives the blazon ("...; impaling ..."). Press it again, or change
    anything: my own arms come back. Pick the spouse in Whose arms, give them arms, go back to me and press it again:
    the right half shows the arms just given. Unmarried, the button isn't there.
6k. Saved designs (DHR-19): under Share, type a name ("My tower") in Name this design and press Save: it appears
    in the list. Change the arms, then press Use beside "My tower" and confirm: the saved arms come back. Save again
    with the same name: it asks before saving over it. Delete asks first, then removes it. Then load another save or
    start a new game, open the Herald tab: "My tower" is still in the list and Use works there too.
6j. Typing a blazon (DHR-19): click the blazon on the right of the Herald tab, select it all and type
    "Gules, a tower Or". A moment later the shield is red with a gold tower, on the same shield shape. Undo puts the
    old arms back. Type "Gules, a towr Or": "towr" gets a red wavy underline, the message says I can't read the
    underlined word, and the shield doesn't change. Type "red, a tower gold" and press Enter: it works. Pick a shape:
    the blazon is written out in full again ("Gules, a tower Or").
6i. Crowned and holding (DHR-18): with the rampant wolf from 6h, set Crown to Gold: a small crown sits on its head.
    Set Holding to Sword: a sword appears in its lower forepaw, angled out to the left, clear of the head; Held colour
    changes it. Try Axe: its blade faces away from the beast. The blazon ends "crowned Or holding a sword Or". Move the
    charges: drag the wolf, and the crown and sword move with it.
6g. More arrangements (DHR-18): with charges on a plain field and no main ordinary, Arrangement ends with Three on a
    slant, Eight round the edge and Scattered all over. Three on a slant runs from the upper left to the lower right;
    eight round the edge sit three across the top, two down each side and one at the base; scattered all over fills
    the field with small whole charges, none cut by the edge. Add a chief and a canton to a scattered field: the
    charges stay below the chief and out of the canton. The blazon reads "..., semé of crowns Or". Drag one of the
    eight in orle: it moves; on a scattered field nothing drags.
6c. The other small choices (DHR-43): "How many on the chief" shows the whole chief; "Chief line" the chief's lower
    edge; "Line of partition" (on a divided field) and "Ordinary line" the middle of the field. Each line is easy to
    tell from the others. The big shield on the left always shows the whole arms. In the banner editor, pick a
    layer such as a chevron and its "Line of partition": each choice is that layer alone, large; picking one changes
    only that layer.
6d. A chief with a bordure (DHR-44): give the arms a chief with a line (invected, say) and a bordure (vair, say).
    The chief runs across the whole top of the shield, its line unbroken from side to side, and the bordure runs
    round the sides and base below it: no strip of bordure above the chief, no gap or step where they meet. The
    blazon ends "..., a bordure vair, a chief invected Or". Try a few shapes and lines, and look at the shield, cape
    and a home banner in the world too.
6e. The look (THEME): the Herald tab's tabs, chips, buttons, dropdowns, square toggles and sliders look like the rest
    of DovahHub. In DovahHub's settings, switch its theme to a colour (red, say) and back to Skyrim menus: the Herald
    tab follows each time, while the shields and banners keep their own colours. In the banner editor, the sliders
    fill in the theme's colour as you drag them. With the controller, the highlight shows on every control.
7. Settings (the button at the top right):
   - "Follow the rule of tincture" off lets you pick metal on metal. Log: `rule of tincture off`.
   - Finish: try Enamel and paint, Enamel, Quiet and Flat. Log: `finish set to quiet` (and so on).
   - Language: German, for example. The tab and the settings change language. Log: `language set to de (showing de)`.
8. Lines and furs (DHR-33):
   - Pick a divided field (per pale, for example): a "Line of partition" part appears with seven lines. Choose one;
     the blazon says it ("Per pale wavy ...").
   - First colour: Ermine and Vair are at the end. With an ordinary or a chief, "Ordinary line" and "Chief line" do
     the same for them.
   - Copy the share code of arms with a line and paste it on another save: the same arms.
   - Log: `arms set for player: Per pale wavy ...`.
9. With the mouse, and on a phone or tablet over DovahHub's web access if you use it: the same.

## 3b. Placing the charges (DHR-40)

10a. On arms with charges (three wolves' heads and a chief with three crowns, say), drag a charge on the shield: it
     follows the pointer and stays where you let go. The wheel over a charge sizes it. The blazon doesn't change.
     - Log: `arms set for player: <the same blazon>`.
     - "Put the charges back" appears once a charge is placed, and puts them all back.
10b. With the controller, "Move the charges": a dashed box shows the charge you have. The left stick moves it (hold LT
     for fine steps), the right stick sizes it (up bigger), LB and RB pick another, X puts that one back, B goes back
     to the button. B never closes DovahHub here.
10c. The placed charges show in the home banners, on the shield and cape, and in "Start from my arms". Copy the share
     code (a longer one now) and paste it on another save: the charges are where you put them.
10d. Change how many charges there are, or roll them: they start from their places again.

## 3c. Arms for followers (DHR-41)

10e. With Lydia (or any follower, or a DFC member) in your party, open the Herald tab. The top row reads "Whose arms":
     You, then their name. Pick them: their arms show under their name, made from their race and class, and the
     Heraldic arms / Banner buttons give way to how they bear arms.
     - Log: nothing until you change something; their generated arms aren't stored.
10f. Edit them as you would yours (a roll, a colour, dragging a charge): `arms set for Skyrim.esm|0x...: <blazon>`.
     Then "Yours with a crescent" (or a bordure, label or mullet): your arms with the mark, the blazon ending "for
     difference". Log: `Skyrim.esm|0x... bears your arms with a crescent`. Change your own arms: theirs follow.
10g. Give them the heraldic shield and cape and have them wear them: after a moment the shield's face and the cape show
     their arms. Log: `textures: drawing Skyrim.esm|0x...'s arms ...`, then `worn: Skyrim.esm|0x...'s shield (third
     person) shows the arms`.
10h. Put a packed standing banner in their inventory: they set it up beside them, facing you, with their arms. Log:
     `standing banners: Skyrim.esm|0x... set up <id> ...; it shows their arms`. "Take down" gives it back to you.
10h2. Two followers side by side, both in the heraldic shield and cape, with different arms (say Lydia with her own,
     another with yours and a label): each shows their own, and changing one never changes the other. Then give one
     "A copy of yours" and change your own arms: theirs stay as they were.
10i. Dismiss them, save, load, recruit them again: their arms, difference, shield, cape and banner are as before.
     Log on load: `co-save: <n> followers bear your arms with a difference` and `co-save: <n> standing banners belong
     to followers` when there are any.

## 4. Share codes (DHR-12)

10. Copy your share code, load another save, paste it into "Paste a share code" and use it: the same arms. A broken
   code says so. Log: `arms set for player: <blazon>`.

## 5. The banner editor (DHR-27, DHR-28, DHR-33, DHR-39)

11. Switch to Banner. Log: `player shows the banner`.
12. With the controller:
    - Build 15 or more layers. A on a layer takes the controller to the banner: move with the left stick (hold LT for
      fine steps), turn and size with the right stick, LB/RB for the other layers.
    - A opens the art picker beside the banner and Y adds a layer. Picking, or B, goes back to the banner. B on the
      banner goes back to the list. B never closes DovahHub from a picker.
    - Log: `banner set for player: <n> layers`.
13. Background: a divided field has a "Line of partition", and the colour rows end with Ermine and Vair (a sketch of
    each). A layer's colours end with them too, before the +.
    - A stripe or chevron layer has its own "Line of partition" under Art: pick one and both long edges take it.
    - Give your arms a lined chief and a fur bordure (say "a chief invected Or, a bordure vair"), then "Start from my
      arms": the chief's stripe keeps its invected edge and the border is vair, as on the arms.
    - Their DH3 code pasted on another save gives the same banner.
13b. More shapes (DHR-45): Add a layer, and the picker ends with Lozenge, Mascle, Triangle, Cross, Saltire, Crescent, Heart,
    Cross formée, Six-pointed star and Hexagon after the old six. Add a few: each looks like its name, takes a colour, turns
    and sizes; a lozenge, triangle or cross also takes Stretch. Their names show in the layer list in your language.
14. Copy the banner's DH3 code and paste it on another save: the same banner.
15. The Character tab says "A banner of your own design". Switch back to Heraldic arms and it shows the blazon again.

## 6. Save and reload (DHR-8)

16. Save, quit to the menu, load. Your arms and banner are as you left them.
    - Log: `co-save: arms for 1 actors`, `co-save: banners for 1 actors`, `textures: the player's design after load`.
16b. Nothing carries between saves (SAVE-LEAK). Change your arms two or three times in the Herald tab, lock a layer
     ("keep"), then load a different save (or start a new game) without quitting. Open the Herald tab: that save's own
     arms, nothing locked, the Shape layer chosen, and Undo says "Nothing to undo." The same in the banner editor. Your
     home banners, shield, cape and any follower's arms show that save's designs, not the other one's.
16c. Loading outdoors (DHR-52, the crash in 0.4.16). Drop a heraldic shield outdoors, away from any town, save there,
     quit to the main menu and load that save. It loads and play goes on, and the shield on the ground shows your arms.
     Do the same with the shield dropped inside a house. Log, each time: `worn: the shield <id> on the ground shows
     your arms` (or nothing new for it if it was dressed already), and no crash log naming DovahHeraldry.dll. When you
     drop it (DHR-61), it shows your arms on the floor within a moment, never blank; the log may also say `worn: a shield
     of ours was dropped without naming it; walked ... and found 1 on the ground`.

## 7. Your first home (DHR-29 to DHR-32)

17. Buy Breezehome (or whichever home comes first) and go in.
    - The banner hangs on the left-hand (west) wall of the main room as you come in from the front door, about 2 m up,
      showing the design you have chosen to show. Arms fill the cloth as a banner of arms; a banner design sits on
      undyed linen.
    - Look closely: it should be flat against the wall on its brackets, not floating, not cutting into anything.
    - Log: `home banners: WhiterunBreezehome: hung at (-593, -278, 269) facing 90 (its rooms are yours; a wall behind it)`, then
      `home banners: WhiterunBreezehome: shows your design (textures\DovahHeraldry\arms\<hash>-1024.dds)`.
18. Stand in front of it, open DovahHub and change your arms (or switch between arms and banner). Close DovahHub: the
    banner shows the new design within a second or two.
    - Try arms with a line and a fur: the banner shows them (an ermine field with its black spots, a wavy edge).
    - Log: `textures: wrote <new hash>-1024.dds (... KB, ... ms)`, `textures: removed 1 old file`,
      `textures: ready ...`, `home banners: WhiterunBreezehome: shows your design (...)`.
19. Settings > "Banners in my homes" off: the banner comes down. On again: it goes back up.
    - Log: `home banners off`, `home banners: WhiterunBreezehome: taken down (Banners in my homes is off)`,
      `home banners on`, `home banners: WhiterunBreezehome: hung at ...`.
20. Save inside the home and load that save: the banner is there with your design.
    - Log: `home banners: WhiterunBreezehome: already hanging at (-593, -278, 269) facing 90 (its rooms are yours)`.
21. Optional: quit, delete `textures\DovahHeraldry\arms` (under MO2 it is in Overwrite), start again and go home. The
    texture is drawn again (`textures: wrote ...`) and the banner shows it.
22. Before you own a home, nothing hangs there. Log on entering: `home banners: <home>: no banner, its rooms have no
    owner yet` (or "belong to someone else").

## 8. The other homes, as you get them

Each logs `home banners: <cell>: hung at (...)` the first time and `already hanging` after. Where to look:

| Home | Where the banner hangs |
|---|---|
| Honeyside (Riften) | the lower floor, on a west wall, facing east |
| Proudspire Manor (Solitude) | the entrance floor, on a north wall, facing south |
| Vlindrel Hall (Markarth) | a Dwemer room's west wall, high up, beside the mounted slaughterfish |
| Hjerim (Windhelm) | the ground floor, on a stone wall, facing north |
| Severin Manor (Raven Rock) | the alcove with the weapon plaques, on its west wall, south of the plaques |
| Lakeview, Windstad, Heljarchen | the main hall's right-hand wall as you come in at the front, between two posts |

23. A Hearthfire house: before its main hall is built, nothing (`no banner, its main hall isn't built yet`). Once it
    is: `hung at (353, -128, 205) facing 270 (its main hall stands (HearthFires.esm|0x...))`.

## 9. A standing banner (DHR-34)

24. At any forge, under the misc items: "Standing Banner (packed)", from 2 iron ingots, 2 linen wraps and a leather
    strip. Make one (or `player.additem` the esp's `DovahHeraldry_BannerPacked`).
    - Log at start: `standing banners: DovahHeraldry.esp has the standing banner and its packed form`.
25. Drop it from your inventory, outdoors and then in a room. The packed banner falls and settles on the floor.
    Aim at the roll to check that its pickup prompt appears. Wait for the placement prompt and choose "Place here".
    Each time it stands up where the bundle settled, facing you and showing your design on both sides.
    - Log: `standing banners: set up <id> at (x, y, z) in <cell> (persistent true)`, then
      `standing banners: <id>: shows your design (textures\DovahHeraldry\arms\<hash>-1024.dds)`.
26. Change your design in DovahHub while one is in view: it follows within a second or two, as the home banner does.
27. Save, load, walk away to another cell and come back: it is still there, with your design.
28. Look at it: the prompt reads "Take down Standing Banner", or in the chosen language ("Démonter Bannière sur pied"
    in French, DHR-49). Activate it: it is gone and the packed banner is back in
    your inventory.
    - Log: `standing banners: took down <id>; the packed banner is back in your inventory`.
29. Drop two packed banners at once (a stack of 2). Choose "Keep moving", then tap Activate to pick both back up.
    Drop the stack again and choose "Place here". One stands up and the other comes back to your inventory.

## 10. A heraldic shield (DHR-35)

29b. Item names (DHR-37): with DovahHeraldry's language set to French, the forge lists "Bouclier héraldique", "Cape
    héraldique" and "Bannière sur pied (rangée)". Set it back to English in DovahHub and they say "Heraldic Shield" and
    so on at once. Log: `names: 5 items named in fr`.
30. At any forge, under the armour: "Heraldic Shield", from an iron ingot, 2 firewood and 2 leather strips. Make one.
    - Log at start: `worn: DovahHeraldry.esp has the heraldic shield`. After any change to your arms (or a load):
      `textures: wrote <hash>-1024.dds (painted, ...)` and `textures: ready ... (painted)`.
    - At a workbench it improves with an iron ingot.
31. In the inventory it turns its face to you, a heater with your arms. Equip it. In third person it sits on your left
    forearm, the face outwards, the point down, your arms upright and not mirrored.
    - Log: `worn: you put on the heraldic shield`, then
      `worn: your shield (third person) shows your arms (textures\DovahHeraldry\arms\<hash>-1024.dds, equipped)`
      and the same for first person.
32. First person: raise the shield (block). Its back faces you: planks and two straps, the arm through them.
33. Change your arms in DovahHub while carrying it: within a second or two the shield shows the new arms. Change the
    finish in Settings (Flat has no gold rim; Enamel and Enamel paint have one).
34. Unequip and equip another piece of armour while carrying it, save and load, go through a door: it keeps your
    arms each time (it may show the plain face for a moment).
35. Drop it: it falls, settles flat on the ground showing your arms, not through the floor, and you can pick it up
    again. In the forge, the inventory, a container and a shop, its preview shows your arms too (DHR-46).
36. With a shield-on-back setup (Simple Dual Sheath's player flag, or XPMSSE's shield on back), sheathe: it moves to
    your back like any shield.

## 11. A heraldic cape (DHR-36)

37. At any forge: "Heraldic Cape", from 4 linen wraps and a leather strip. Make one and put it on over your armour.
    - Log at start: `worn: DovahHeraldry.esp has the heraldic cape`. On putting it on: `worn: you put on the heraldic
      cape`, then `worn: your cape (third person) shows your arms (textures\DovahHeraldry\arms\<hash>-1024.dds,
      equipped)`, after `textures: ready ... (cape)`.
38. Third person, standing: look at the cape from the front, side and back. It hangs from the shoulders to mid-calf in
    your field's first colour on both sides, with bronze clasps at the shoulders and your arms upright on the upper
    back. Check that the shoulders and folds stay clear of the pauldrons and armour, with nothing around the neck or
    face.
39. Let a third-person idle shift your weight left and right. The shoulders stay with your upper body and the cloth
    below the shoulders responds and settles. Walk, run, sprint, jump and turn on the spot with HDT-SMP. Check that
    your legs push the cloth aside and that the cape doesn't jitter, stretch, fly off or vanish.
    - SMP's own log (`Documents\My Games\Skyrim Special Edition\SKSE\hdtSMP64.log`) should name
      `meshes\DovahHeraldry\Cape.xml` without errors.
40. Change your arms in DovahHub while wearing it: the cape follows within a second or two. Change to arms with a
    different first colour: the cloth changes colour.
41. Wear it over a few armours (light, heavy, robes) and with a shield on your back: note where anything shows through.
    Compare the same armour with the cape on and off, on both the player and Lydia. Look from the front and side at
    the shoulders, waist, thighs and shins while standing and walking. Check for blue-grey patches over the armour
    and confirm the cape still swings and settles with HDT-SMP.
42. Drop it: a folded bundle on the ground. Save, load, go through a door with it on: it keeps your arms.

## 12. Barding for your horses (DHR-42, DHR-58, with DovahStable's DST-34)

43. With a horse of your own from DovahStable, turn its Barding on (its gear, on the horse sheet or the Stables page).
    Look at it from the side: a cloth caparison from under the saddle to above the knees, in your field's first
    colour with a hem band, and your arms low on each flank, facing forward (towards the head) on both sides. The
    saddle sits on top of it, and the cloth is joined behind the saddle and across the chest.
    - Log: `worn: horse <id>'s barding shows player's arms (textures\DovahHeraldry\arms\<hash>-1024.dds, equipped)`,
      after `textures: ready ... (barding)`. DovahStable's log: `barding: '<horse>' <id> on (...)`.
44. Ride it at a walk, a trot and a gallop, and stand still. With HDT-SMP (DHR-58) the flanks below the shoulder line
    swing and settle, the legs push the cloth rather than pass through the hem, and it falls back to hang when the
    horse stops; the cloth over the back and round the saddle stays put. Note any stretching, shaking or flying off,
    where the legs still pass through, and anything poking through (the saddle's flaps, the tail, the neck).
    - Log at start: `worn: HDT-SMP is loaded, so the barding swings down the flanks: wears
      DovahHeraldry\BardingSMP.nif, wears DovahHeraldry\BardingSMP.nif`. `hdtSMP64.log` should name
      `meshes\DovahHeraldry\BardingSMP.xml` without errors.
45. Change your arms in DovahHub while the horse is in view: within a second or two its flanks follow.
46. Give a horse to a follower (DovahStable's Ride with) and barding on it too. With their arms never set, it shows
    yours. Set their arms in the Herald tab (or "Yours with a crescent"): only that horse changes to theirs, not
    yours. Log: `barding: horse <id> shows Skyrim.esm|0x...'s arms`, then `worn: horse <id>'s barding shows
    Skyrim.esm|0x...'s arms`.
47. Two barded horses side by side with different arms: each shows its own, and changing one rider's arms never
    changes the other horse.
48. Save, load, stable the horse and call it back, go through a door with it: it keeps its barding and its arms. Log
    on load: `co-save: <n> barded horses` (once DovahStable has named whose arms one shows). Barding off: it comes off
    and nothing lands in your inventory.

## 13. A heraldic tabard (DHR-23, DHR-56, DHR-57)

49. At any forge: "Heraldic Tabard", from 5 linen wraps and a leather strip. Make one and put it on over your armour.
    It takes the cape's place: putting it on takes a cape off, and the other way round.
    - Log at start: `worn: HDT-SMP is loaded, so the tabard swings below the belt: wears DovahHeraldry\TabardSMP.nif,
      wears DovahHeraldry\TabardFSMP.nif` (without SMP: `worn: no HDT-SMP loaded, so the tabard and the barding hang
      without physics`), then `worn: DovahHeraldry.esp has the heraldic tabard`. On putting it on: `worn: you put on the
      heraldic tabard`, then `worn: your tabard (third person) shows your arms (textures\DovahHeraldry\arms\<hash>-1024.dds;
      its shape "TabardCloth" by name, equipped)`, after `textures: ready ... (tabard)`.
50. Third person, standing: a front and a back panel from your shoulders to just above the knee, joined over the
    shoulders, open at the sides, with a leather belt and an iron buckle at the waist. It reads as cloth worn on you,
    not a shell round you (DHR-56): the panels rest on your chest and back, fall straight to the belt, and below it fall
    over your hips and flare a little to the hem in folds that show standing still. Try it on a man and a woman (a follower), over clothes, over
    iron or steel, and on a bare body: it sits close on each. Bulky armour (daedric, say) shows through in places.
    Each panel shows your arms under the neckline, upright and not mirrored (from behind
    too), with the field's colour below them. A trim runs round the sides, the hem and the neck opening in gold, or in
    silver when your arms bear silver and no gold anywhere (gold for arms with no metal). Through the open sides the inside shows in the field's colour, not plain linen.
51. Walk, run, sprint, jump, turn on the spot, sit, ride. With HDT-SMP (DHR-57) the cloth below the belt swings and
    settles: a stride pushes the front panel out rather than the knee coming through it, and it falls back to hang
    when you stop. The belt and everything above it stay put. Note any stretching, shaking or flying off, where a knee
    or a thigh still comes through, and where the panels cut into your armour (light, heavy, robes, a big pauldron).
    - DHR-60: the wearer's neck, head, shoulders and upper back are their own, never stretched or pulled, standing,
      moving and after a load; check a woman (Lydia) and a man.
    - SMP's own log (`Documents\My Games\Skyrim Special Edition\SKSE\hdtSMP64.log`) shows no errors for
      `meshes\DovahHeraldry\Tabard.xml` (Faster HDT-SMP 3.0 logs only its version unless something is wrong).
52. Change your arms in DovahHub while wearing it: it follows within a second or two. Arms with a different first
    colour change the cloth. Taking the last gold off arms that bear silver turns the trim silver, and adding gold back
    turns it gold.
53. Give one to a follower (trade, or DFC's outfits): they wear their own arms on it, as with the shield and cape.
54. With it on, open DovahHub's Character tab and turn the full-body figure. The figure shows the tabard over the
    armour, with no bright green collision legs and no missing worn pieces. Close and reopen the tab, then check
    the figure with the tabard off and on again. Also check See it in 3D (6z) on the Herald tab.
55. Drop it: a folded bundle on the ground. Save, load, go through a door with it on: it keeps your arms.

## 14. Without DovahHub (DHR-63)

DovahHeraldry is a DovahHub add-on: its editor and settings need DovahHub. In a test profile, untick DovahHub (and
nothing else) and load a save where you wear the heraldic shield, cape or tabard, with a banner up at home.

56. The game loads with no error and no crash. Log: `suite: DovahHub not found. DovahHeraldry is a DovahHub add-on:
    its editor (the Herald tab) and its settings need DovahHub. ...`, after `settings: language ...` when you have a
    `DovahHeraldry.ini`, and `names: 6 items named in ...`.
57. A few seconds after the save loads, a message at the top left: "DovahHeraldry's editor and settings need
    DovahHub, which isn't installed. Your arms still show on what you wear and on your banners." (in your
    language). Log: `suite: told the player in game, once, that the editor needs DovahHub`. Load another save: it
    doesn't come again until you restart the game.
58. Your shield, cape and tabard show your arms, a horse's barding shows its arms, the home banner and a standing
    banner show your design, and a dropped shield shows your arms on the floor. With "Banners in my homes" set off
    in the ini (`bHomeBanners=0`), no banner hangs at home.
59. With `bSelfTest=1`, the self-test runs: `tab` is a SKIP that says DovahHub isn't installed and the player was
    told, `family` says there is no family, and the steps in the world pass as with DovahHub.
60. Tick DovahHub again: the log says `-> Herald tab registered` and no message shows.

## 15. Custom: paint your shield (DHR-69)

61. On the Herald tab, pick **Custom** (after Shape). Rows of buttons for Shape, Background and Colour (the eraser,
    then the seven colours) sit over a blank 32 x 32 grid in the shield's outline. Pick a shape: the outline changes.
    Pick a background: the empty cells change colour.
62. With the mouse, drag on the shield to paint, with the eraser to clear. Undo takes back the last stroke, Clear
    empties the grid. **Use this design**: the big shield shows the drawing in your finish, and the blazon reads "Hand-drawn
    arms". Log: `arms set for the player: Hand-drawn arms ...`.
63. With the keyboard, Tab to the shield: the arrows move a cursor, Space or Enter paints, Delete erases, Ctrl+Z undoes,
    [ and ] change the colour.
64. With the controller, go Down from Custom to the buttons, pick a colour with A, then go to the shield and press A:
    the shield is outlined and the cursor shows. The D-pad or left stick moves it, A paints, X erases, Y undoes the
    last stroke, LB and RB change the colour (the Colour row follows), and B gives the controller back. B again leaves
    the grid as usual.
65. Your shield, cape, tabard, barding and home banner show the drawing. Save, load: it's still there, and **Custom**
    opens on it. Copy its share code and use it on another save: the same drawing. Save it as a named design and use
    it from the list.
66. With painted arms, the Herald tab offers only Custom and the parts round the shield (Helm, Crest, Supporters, the
    motto); Roll is hidden. **Heraldic editor** asks first, then goes back to a plain shield to build heraldic arms.
    A follower given your arms with a bordure, or a child with their mark, shows the drawing with it.
67. (DHR-71) With the controller, press A on the shield so the grid has the controller, then close DovahHub and open
    it again: the controller is on the page's buttons, not the grid, and LB and RB change tabs. Do the same on the
    banner editor's stage (A on a layer) and while placing the charges: each lets go as B would, and the charges stay
    where you put them.

## 16. Barding on a horse placed in play (DHR-75)

68. With DovahStable, put the heraldic barding on a foal born in play (or any horse a mod placed during play) and
    give it your arms on its page. The barding shows your arms, not plain cloth. Log: `worn: horse FF......'s
    barding shows player's arms`. Save, load: still there.

## 17. The playthrough of 21 Nov (DHR-79, DHR-80, DHR-81)

69. (DHR-79) With a controller, drop a packed standing banner. When the prompt opens, choose "Keep moving" and wait.
    It stays packed, with no second prompt. Hold Activate, drag the bundle to a different spot and release it. Choose
    "Place here" with the pad. It stands upright where the bundle settled, facing you. Repeat with keyboard and mouse.
70. (DHR-80) Go into a home you own that isn't one of the nine (Hjertesten Hall). A banner on a stand is just inside
    the door, showing your design. Log: `home banners: <cell>: banner stand set inside the way in at (...) facing ...
    (its rooms belong to ..., a faction you're in)`, then `shows your design`. A home of the nine still has its wall
    banner. A player home you don't own logs `a player home, no banner, ...`.
    (DHR-104, on since 0.4.59.) Start with a save that already has the static stand in Hjertesten Hall. On load
    there is one stand in the same spot, now with "Take down". Tap Activate on the controller and check you get exactly one packed banner.
    Drop it, drag it to a new spot, release it and choose "Place here". Change your arms, toggle "Banners in my
    homes" off and on, leave and return, then save and reload. The banner stays where you put it and no new
    stand appears by the door. Load a save from before taking it down and check that the automatic stand is back.
71. (DHR-81) Wear the cape, then the tabard, over armour (heavy plate, a pouch, a bow on the back), and give them to a
    follower in armour. At rest, nothing comes through the cloth. Walk, run, turn: the cape drapes and folds over the
    legs and bow rather than swinging as one flat board, and the tabard's skirt folds and settles. Up close, the cloth
    shows a weave and some thickness at its edges.

## 18. The playthrough of 21 Nov, evening (DHR-79, DHR-80, DHR-81 again)

72. (DHR-79) Drop a packed standing banner and tap Activate before the prompt opens. It goes back into your inventory
    and the prompt does not open. Drop it again, choose "Keep moving", then save and reload with the bundle on the
    ground. It stays packed until you grab and release it and confirm placement. If a save already contains a packed
    banner dropped on 0.4.55, also check that it can be picked up or dragged after loading.
73. (DHR-80) Go back into Hjertesten Hall. The stand inside the door shows your design. Log: `home banners: <cell>:
    shows your design` (on a first visit, `dressed once its 3D is loaded (not yet)` comes first).
74. (DHR-81) Give Lydia (or any follower) the cape, then the tabard. Each shows her arms, not plain cloth. Log:
    `worn: Update.esm|0xA2C94's cape (third person) shows the arms (...)`. On you and on her over armour: the cape sits
    on the shoulders, its sides are its own colour, and the cloth reads as plain woven cloth, not knitted. Run and turn:
    the cape and the tabard's skirt sway and settle, and don't swing through the legs or the armour. If the armour
    under or around it looks broken, a screenshot up close says what it is.

## 19. A banner set up on uneven ground (DHR-79, 21 Nov, night)

75. (DHR-79) Drop a packed standing banner on steps or a slope, and once on flat ground. Let it settle and choose
    "Place here". Its foot touches the ground where the bundle stopped, facing you. Repeat across an exterior cell
    boundary. Drop another, leave the area before the prompt, then return and grab and release it to place it.
    Then drag one onto a table and release it, and drag one so it rests standing on its end against a wall: each
    time "Place here" stands it on what the bundle rests on, never "No ground found".

## 20. The banners move (DHR-82)

76. (DHR-82) Set a standing banner up outdoors and watch it for ten seconds: the lower half of the cloth drifts out
    from the pole and back, slowly and out of step across its width; the top stays at the crossbar, and the leather
    edging moves with the cloth. Go into a home with a banner (on the wall or on its stand): it moves too, but barely.
    Log: `standing banners: <id>: sways in the breeze`, and `home banners: <home>: sways a little, as cloth does
    indoors`. Nothing should pass through the pole or the wall, and the design should still be on the cloth.
77. (DHR-82) Up close, any banner reads as heavy woven cloth: a canvas grain in the light, no shine, the arms' colours
    with the weave running through them, not printed on top, and the top edge dipping a little between the leather
    loops. The cape, tabard and barding show their finer weave through their colours too. On your first load the log
    has `textures: wrote ...` for each texture again (they are woven now).

## 21. 0.4.49: the code-review fixes (DHR-83 to DHR-94)

78. (DHR-86) Drop a packed standing banner from the inventory and keep the inventory open for a minute. Close it: once
    the bundle settles the prompt still opens. Drop another, open the map or the console for a minute: the same.
79. (DHR-87) With a controller, on the Herald tab open Charges, "Draw a charge". Press A on the grid: it is outlined.
    Move with the stick or the d-pad and press A to fill a cell, A again to clear it; B gives the controller back.
    Draw something and choose "Use as my charge". Then, with A on the Custom grid, click the Banner view with the
    mouse and come back: the pad drives the page's buttons, not a hidden grid. In the banner editor, open a picker
    and close it with B at once: nothing is left driving a hidden picker. A mouse click on a layer selects it
    without outlining the drawing; A on a layer from the pad still does.
80. (DHR-94) Nothing here should look different: equip the shield and the cape and drop the shield; within a few
    seconds each shows your arms, as before. Activate a standing stone with provisional arms: they are seeded again
    within about eight seconds. Quit to the desktop from the main menu and from a save: no crash on the way out.
81. (DHR-91) Start a drawing in "Draw a charge", don't use it, and load another save: the grid shows that save's
    arms (empty, or its own drawn charge), not the drawing. Open the 3D view, switch to another DovahHub tab and
    back: the Herald tab shows the arms, not an empty 3D frame. With a follower bearing your arms with a difference
    and a Thane's canton or an office's charge on them, change their arms: the change is taken, not refused.
82. (DHR-88) In the banner editor, give the field ermine, add three layers in custom colours, and roll the colours
    a few times: every layer stays visible against the field.
83. (DHR-89) Copy the sample pack's folder in Data\SKSE\Plugins\DovahHeraldry\Charges to one named "Bêtes", and one
    of its files to "clé.svg" (no pack.json entry for it). Start the game: the log's `packs:` lines list both packs,
    and the Herald tab's "From packs" shows "clé" as written. Load a save at once from the main menu with a pack
    charge on your arms: the shield, cape and banners show that charge, not a plain roundel, once the log says
    `packs: ... charges from ... packs`. Change DovahHeraldry's language: "From packs" follows it. Give a pack charge
    with a tongue (blue in its file) a tongue colour: it shows on the shield and in the blazon, and stays after a
    further change.
84. (DHR-93) In a home of yours with no wall spot and a narrow way in (or stairs just inside), the banner stand is
    on the floor, clear of the walls and furniture, a little to one side of where you come in. Log: `banner stand set
    inside the way in at (...) (...; clear of walls, on the floor)`. Give a packed banner to a follower standing by a
    wall, and to one on steps: it stands on the open side, its foot on the ground.

## 22. 0.4.50: the player's improvements list (DHR-95 to DHR-98)

85. (DHR-97) On the Herald tab open Charges, "Draw a charge". Draw a few cells with the mouse, then press "Undo":
    the last stroke goes. Press "Clear", then "Undo": the drawing comes back. With a controller, A on the grid, then
    A fills or clears a cell, X clears it, Y undoes, B gives the controller back; the line under the grid says so.
    The Custom grid works as before (A paints, X erases, Y undoes, LB and RB the colour).
86. (DHR-95) Equip the shield, then load another save within two seconds: in the log no `dressing what an actor
    wears` work runs for the save before. Activate a standing stone and load another save at once: the new save's
    stone is still checked when you activate one there. The "needs DovahHub" notice (without DovahHub) still shows
    once a session.
87. (DHR-96) Drop a packed standing banner on uneven ground and choose "Place here": it stands on the ground, as in
    step 75 (on steps, a slope and a table).

## 23. 0.4.51: the mirror, the fill and "How it wears" (DHR-97, DHR-98)

88. (DHR-97) In "Draw a charge", press "Mirror" and draw down the left half: each cell is drawn on the right too.
    Press "Fill" and click inside a closed outline: the inside fills, nothing outside it; click outside: the rest of
    the empty grid fills. "Undo" takes a mirrored stroke or a fill back in one go. In Custom the same, in the brush's
    colour. With a controller, B off the grid, move to "Mirror" or "Fill" and press A; back on the grid, A paints
    with them.
89. (DHR-98) On the Herald tab, press "How it wears" under the buttons: the shield, cape, tabard (with its trim),
    the barding and the banner show the arms as each wears them. Change a colour or a charge: a moment later the
    strip follows. Press "How it wears" again: it closes. Roll, Undo and the 3D buttons stay where they were.

## 24. 0.4.52: quartered arms, the house livery, the Weathered finish (DHR-99, DHR-100, DHR-101)

90. (DHR-99) Married, on your own arms, open the Herald tab's "Quartering": "Your arms alone", "Quarterly with your
    spouse's", and each saved design. Choose your spouse's: your arms in the first and fourth quarters, theirs in the
    second and third, on the shield, cape, tabard, barding and banners. Change your spouse's arms: yours follow. Copy
    the share code, choose "Your arms alone", paste it back: quartered again. A follower's arms have no "Quartering".
91. (DHR-100) With followers given nothing of their own, on your own arms, the row "House livery": choose "Yours with
    a bordure". Each of them now bears your arms with a bordure (their shield, cape or tabard redrawn); a follower
    with their own arms, the spouse and children keep theirs. "Wearing your arms" lists who wears what. Save, load:
    still on. In an older save it is off.
92. (DHR-100) Without DovahHub, in a save with the livery on: the followers still wear it.
93. (DHR-101) In DovahHeraldry's settings, Finish: "Weathered". The shield in the world shows chips along its rim and
    a few faint scratches; the cape, tabard, banners and barding are faded and darker at their edges and hem. The
    Herald tab's drawing looks as Enamel. With HDT-SMP the cape and tabard move as before.

## 25. 0.4.53: quartered arms finished (DHR-102)

94. (DHR-102) As a Thane, quarter your arms with your spouse's: the Thane's canton shows over the whole shield, in
    the first quarter's corner, not inside a quarter. A child of the family bears the quartered arms with their mark
    at the top of the whole shield. Press Roll while quartered: the first and fourth quarters change, the second and
    third stay your spouse's.

## 26. 0.4.54: the mark over quartered arms (DHR-103)

95. (DHR-103) A child of a family whose arms are quartered, with a colour in the first quarter and a metal in the
    second (say azure and argent): the label at the top is argent, as chosen, though no tincture but a fur keeps the
    rule against both. With azure and ermine: Or, not argent; with azure and gules: argent. The blazon names the mark once, at the end: "..., over all a label of three points
    Or for difference".
96. (DHR-106) As a man in steel armour, wear the heraldic cape and stand in third person: the cape lies on your back
    from the shoulders down, not hanging away from it behind you. Walk, run and turn: it swings and settles back onto
    your back. The same as a woman, and on Lydia.
    - `hdtSMP64.log` names `meshes\DovahHeraldry\Cape.xml` and `CapeF.xml` without errors.
97. (DHR-107) In a save that has Breezehome with its banner (the 3 Dec run's save), go in: the banner is flat on the
    west wall of the main room, as in step 17, not on its own near the beam.
    - Log: `home banners: WhiterunBreezehome: hung at (-593, -278, 269) facing 90 (its rooms are yours; a wall behind
      it)` the first time, as the old banner is swapped for one you can take down; `already hanging at (-593, -278,
      269) facing 90` after that. Note where it hangs: flat on the plaster, or out on a timber post under the loft.
    - Look at it: "Take down". It goes into your inventory. Drop it anywhere and "Place here": it stands there. Leave
      and come back: the wall stays bare (log: `home banners: WhiterunBreezehome: none hung (you took this home's banner
      down)`).
98. (DHR-114) Go to the standing banner you set up outside Hjertesten Hall (or set one up anywhere outside, then save
    and load). It shows your design, not plain linen. Then:
    - Save and load that save beside it: it shows your design again within a second or two.
    - Walk or ride far enough away for its cell to unload (a few cells), then come back: it shows your design.
    - Change your arms in DovahHub while standing beside it: it follows.
    - Log, after a load: `standing banners: <id>: found at (...) in <cell>, yours (the game loaded; its 3D ...)`, then
      `standing banners: <id>: shows your design (...)`, and `standing banners: 1 in the 9 loaded cells (the game
      loaded)`. Coming back to it: `found at ... (its cell loaded; ...)` and `shows your design`.

## Self-test (DHR-47)

A run that checks, in about a minute, what the tests outside the game can't reach. It changes the save it runs in,
then puts back what it can: use a save you can throw away, in a quiet spot with a floor (not on a horse or in a
menu).

**Start it.** Either:
- In `Data\SKSE\Plugins\DovahHeraldry.ini` (under MO2, in Overwrite), set `bSelfTest=1` under `[Debug]`. Start the
  game and load the save: it runs once, five seconds after that first load, and sets the flag back to `0` as it
  starts (log: `self-test: bSelfTest set back to 0, so it runs once`). A new game never starts it.
- From DovahHub 0.98.0: Settings > Diagnostics > Run self-test, with DovahHub's own `[Debug] bSelfTest=1`. After the
  tab step it closes DovahHub, so the shield and drop run with the game going, and opens Settings again at the end.

**What each step checks** (each is one line):
1. `tab`: DovahHub opens on the Herald tab, and the page asks for its state. DovahHub is closed again. Without
   DovahHub (DHR-63) it's a SKIP once the one-time message was shown, and a FAIL if it never was.
2. `set`: fixed test arms are set as the page sets them, and the store holds them.
3. `roll`: a roll gives other arms, and once set, the store holds them.
4. `textures`: the cloth, painted, cape, barding and tabard textures for the new arms are drawn, current, and
   1024x1024.
5. `shield`: a copy of Lydia's record (never Lydia) is placed in front of you, given a heraldic shield and made to
   wear it. It's equipped, and its face shows that actor's own arms (the blank shield of DHR-46). The 3D view's spec
   for that actor (DHR-23) puts the same texture on the shield's face.
6. `tabard`: the same actor is given a heraldic tabard and made to wear it (DHR-23). It's worn in the cape's slot,
   and its cloth shows that actor's own arms. The 3D view's spec for that actor puts the tabard on, with the same
   texture, and not the cape.
7. `drop`: the actor drops it from above the floor. Within 3 s it has fallen at least 10 units, on a collision layer
   the crosshair picks up, and (DHR-61) its own face shows your arms, read on its 3D before any sweep: watch it fall,
   it shows your arms within a moment of leaving the actor's hand, never blank on the floor. The sweep that runs after a load and when your painted texture is new walks the loaded
   cells and finds it on the ground (DHR-52; outdoors that is every attached cell of the grid, the walk that crashed
   0.4.16, so run the self-test from a save outdoors as well as one indoors). You then pick it up (the "added"
   message shows), and it goes back to the actor, so your inventory is as it was.
8. `names`: the items are named in another language (German, or French when yours is German), checked against the
   catalogue, then named back in yours.
9. `family`: DovahHub's family is read (or, before DovahHub 0.98.3, there is none). The test actor stands in as
   the spouse (the impaled view draws), then as the eldest child (they bear your arms with a label, and the API
   draws them, as DovahHub's Family page would ask). Then DovahHub's family is read again.
10. `dragon`: the dragon-soul handler is fed no soul (the dragon stays closed), then one soul (it opens). Then the
    game's record of who is Thane where is read (DHR-20), and only those holds' cantons open; the line names them
    ("Thane of no hold yet" in a young save). Then the guilds' offices are read, and only the charges of those held
    open ("none held yet"). The line ends with what DovahStable and DovahWorks say ("DovahStable: no foal yet",
    "no DovahWorks", and so on). Your Story gets no line, and what you had earned is put back.
11. `cosave`: the arms, provisional, differences, banner and earned records are written, read back into fresh stores
    and written again, byte for byte the same. This is the record format, not a save and load: section 6 (Save and
    reload) is still the real check.
12. `cleanup`: your arms, whether they were provisional, what you had earned, the barding texture and the spouse are
    as they were. The test actor, its shield and its tabard are gone, and the item names are in your language.

**Where the lines land.** In `DovahHeraldry.log`, one line per step and one at the end:
```
SELFTEST DovahHeraldry <step> PASS|FAIL|SKIP <detail>
SELFTEST DovahHeraldry DONE pass=N fail=N skip=N ms=N
```
From DovahHub's Diagnostics they also go to its list and its `DovahSuite-SelfTest-<runId>.log`. A step that can't
run here (no DovahHub, the game paused by a menu) is a SKIP with the reason. Anything the clean-up couldn't put back is its FAIL
line, and a `self-test: not put back: ...` warning. Loading another save mid-run stops it, and the new save is left
alone.

## What would be a bug

- A banner floating off a wall, cutting into furniture, a beam or a doorway, or hanging somewhere odd: note the home.
  The spot is one line to move.
- The cloth plain linen after `shows your design` is logged, or mirrored (writing or a charge facing the wrong way).
- Two banners in one home, or a banner in a home you don't own.
- Any log line `could not`, `is not loaded` or `the banner could not be placed`.
- Any log line `DovahHeraldry: <place> ran on thread <n>, not the game thread <m>`, or `game-thread pump not
  installed`: note what you were doing.
- A standing banner leaning or facing away from you, or set up somewhere other than where the packed banner settled.
  On a steep slope its foot may float a little or sink a little: it stands where the packed banner lay.
- A packed banner that lies on the ground and never stands up, or stands up while you're still dragging it.
- A banner's cloth jumping once a loop, flapping hard indoors, passing through its pole or the wall, or its edging
  staying behind while the cloth moves.
- A home's banner stand in a doorway, inside a wall or furniture, or two of them in one home.
- The cape or tabard with armour coming through at rest, or looking flat and stiff like paper.
- A standing banner that is gone after a load, or a "Take down" that leaves it standing.
- The shield held wrongly: in the hand rather than on the forearm, the face inwards, the point up, floating off the
  arm or cutting deep into it. The grip is one line to move in `tools/blender/shield_model.py`.
- The cape floating off your back or sunk into it at rest, the top hovering above the shoulders, the hem dragging, or
  the cape stretching, shaking or flying off under SMP. Note the body (3BA, HIMBO, other) and the armour.
- A follower's shield or cape staying plain after `shows the arms` is logged, a follower's banner showing your arms,
  or their arms changing after a load.
- Two followers in the same shield or cape showing the same arms when theirs differ, or one changing when the other's
  arms change.
- The shield's arms mirrored or upside down, plain while `shows your arms` is logged, or plain for good after an
  equip, a load or a door.
- The barding floating off the horse or sunk into it at rest, stretching wildly at a gallop, covering the saddle, or
  its arms mirrored, upside down or facing the tail. Two horses changing together, or a horse showing the wrong
  rider's arms.
