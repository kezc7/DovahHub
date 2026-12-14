# Module page style

How a module's tab page (DovahHub_API.h, `pageDir`) should look, so it sits in DovahHub like one of its own tabs and not like a page from somewhere else. DovahDamage's page is the worked example: `DovahDamage/Data/PrismaUI/views/DovahHub/modules/damage/` (`index.html`, `damage.css`, `damage.js`). Its one slip, rounded tile corners, is noted under "Must not".

The page is put into DovahHub's own document, inside a tab panel; it is not a separate page. So DovahHub's fonts, colours, themes and controller support already apply. Your job is to use them, and not to override them.

## Rules

1. **Scope everything under one root class of your own.** Give the outermost element in your `index.html` a class named after your mod (DovahDamage: `<div class="ddmg">`), and start every rule in your CSS with it (`.ddmg .ddmg__tile { … }`). Your styles then can't leak into DovahHub's other tabs, and theirs can't break yours.
2. **Colours, lines and fonts come from DovahHub's variables** (below), never from fixed values. They change with the player's theme (Skyrim and its red, pink, green and blue variants).
3. **Use DovahHub's classes** (below) for headings, notes, buttons, chips, drop-downs, tick boxes, fact lists and bars. Keep your own classes for your own layout (DovahDamage's `ddmg__tiles`, `ddmg__item`), styled with the variables.
4. **Plain `<button>`s for anything clickable**, so the controller reaches it (see "Controller").
5. **Fill the panel; don't frame it.** Your page is already inside DovahHub's panel. Lay out with `display: flex` or `grid` and `gap`, with a sensible `max-width` for text (DovahDamage: `64rem`).

## Must not

- **Define variables with DovahHub's names.** Writing `--dim`, `--accent`, `--line`, `--ink` or any other name in the list below, even scoped under your root class, shadows the theme's value inside your page, so your page stops following the player's theme. If you need a value of your own, give it your own prefix (`--mymod-gap`).
- **Set fonts.** Don't load fonts (`@font-face`) and don't set `font-family`. Use `var(--font-display)` for a heading if you must name one; the body font is inherited.
- **Set backgrounds.** No solid or gradient fills on your page, panels or rows: the world and DovahHub's panel show behind. A selected row may use `var(--select)`.
- **Round corners.** DovahHub is square-cornered throughout; no `border-radius` on boxes, tiles, buttons or chips. (DovahDamage's `.ddmg__tile` has `border-radius: .4rem`, its one thing to drop.)
- **Frame the page:** no outer border or box shadow around your page.
- **Use fixed colours** (`#fff`, `rgb(…)`, named colours) for text, lines or highlights.
- **Style elements globally:** no rules on `html`, `body`, `button`, `input`, `select`, `h1`–`h6` or `*`. They land on all of DovahHub.
- **Use `<iframe>`, `@import` or outside URLs.** Everything comes from your `pageDir`. Scripts inside `index.html` don't run; put them in your `.js` files.
- **Use `window.confirm`, `alert` or `prompt`.** They don't work with a controller. Use `mod.confirm` (below).
- **Give your own controls `role="tab"`** (see "Sub-tabs").

## Supported names

These are a supported part of the module API. Their names stay as they are; if one ever has to change, the old name keeps working for at least one release, and the change is in DovahHub's changelog. Anything else in DovahHub's CSS (other `hearth-*` and `wf-*` names) is internal and may change without notice.

**Variables:**

| Use | Variable |
|---|---|
| Main text | `--ink` |
| Secondary text | `--ink-soft` |
| Quiet text (notes, labels) | `--muted` |
| Quietest text (meta, hints) | `--dim` |
| Highlight colour | `--accent`, brighter `--accent-bright` |
| Highlight with transparency | `--accent-rgb`, as `rgba(var(--accent-rgb), .3)` (the theme swaps the triplet) |
| Lines and borders | `--line`; soft `--line-soft`; strong `--line-strong`; `--line-rgb` for `rgba(var(--line-rgb), .2)` |
| Selected row background | `--select` |
| Fonts | `--font-display` (headings), `--font-body` (inherited) |

**Classes:**

| Class | What it is |
|---|---|
| `hearth-detail-kicker` | Small capitals section heading ("ARMOUR", "STATUS") |
| `hearth-detail-label` | The line under a big name |
| `hearth-detail-note` | A quiet note or one-line empty state |
| `hearth-empty-title`, `hearth-empty-note` | A larger empty state: a title and a sentence under it ("No horses yet", "Buy one at any stable.") |
| `hearth-rule` | A thin divider between sections |
| `hearth-facts` | A `<dl>` of label and value rows: `<dl class="hearth-facts"><div><dt>Killed</dt><dd>12</dd></div></dl>` |
| `hearth-item-badge` | A small outlined tag after a name ("EQUIPPED", "NEW") |
| `hearth-proof-button` | A normal button; add `hearth-proof-button--danger` for destructive ones |
| `hearth-filter-chip` | A small chip button for sub-pages and filters; add `is-selected` to the current one |
| `hearth-select` | A drop-down styled like DovahHub's own. Prefer `DovahHubChoices` (see "Drop-downs"); a native `<select>` still works |
| `wf-check` | A tick box: `<button class="wf-check" role="checkbox" aria-checked="true">Label</button>` |
| `hearth-level-progress` | One labelled bar (see "Bars") |
| `hearth-stats`, `hearth-stat`, `hearth-stat-bar` | Rows of stats with a bar under each, as on Character |

**Functions and events** (from DovahHub 0.95.17):

| Name | What it is |
|---|---|
| `DovahHubI18n.getLanguage()` | DovahHub's interface language, one of the suite's codes: `en`, `fr`, `de`, `it`, `es`, `pl`, `tr`, `zh-CN`, `ja`, `ko` |
| `dovahhubLanguageChanged` | A `window` event when the player changes DovahHub's language; `event.detail.language` is the new code |

**Messages to your DLL** (SKSE messaging: `RegisterListener("DovahHub", ...)`, a JSON string, on the game thread; see `DovahHub_API.h` for every field):

| Message | When |
|---|---|
| `kMsgOpened`, `kMsgClosed` | DovahHub opened or closed |
| `kMsgOutfitChanged` | Wardrobe re-dressed someone. From 0.96.4 each says why (`reason`: `wardrobe`, `situation`, `load`, `attach` or `api`), and the player's also has `playerOutfit`, `name` and `how` (`"automatic"` or `"manual"`) |
| `kMsgStoryEvent` | From 0.96.4: Your Story recorded an event (DovahHub's own, or one a module sent with `AddStoryEvent`): `kind`, `category`, `source` (a module's id, or `dovahhub`), `subject`, `tier` and `title` for a milestone tier, `text` and more. Only while the story records that event's category. Check `DOVAHHUB_API::HasStoryMessages(hub)` |

**The game thread** (from 0.97.4, after `DOVAHHUB_API::HasPump(hub)`): neither of SKSE's task queues reaches the game's main thread in every load order (in the playtest's, both have run tasks on worker threads). DovahHub hooks the game's frame update and runs queued work there: `RunOnGameThread(fn, ctx)` runs `fn(ctx)` at the start of the next frame, `IsGameThread()` and `GameThreadId()` say where that is. Easier: copy `DovahGameThread.h` (beside `DovahHub_API.h`), call `DovahGameThread::Install("YourMod")` at kPostLoad, then `Post`, `Run` and `Note`. It uses DovahHub's pump when DovahHub is there and hooks the frame itself when it isn't. Don't queue game work with `AddTask` or `AddUITask`.

**Reads for your DLL** (from 0.97.0, after `DOVAHHUB_API::HasKeepsakes(hub)`; game thread; JSON with keys like `Skyrim.esm|0x13BAB`): `GetBestiaryJson`, `GetPeopleJson`, `GetPersonJson`, `GetHomesJson` and `GetPortraitJson` (a picture DovahHub already saved; it never makes one). `AddLibraryEntry` and `RemoveLibraryEntry` put your keepsakes on the Library's Keepsakes shelf; opening one opens your tab and sends you `libraryOpen`. `AddSection` also takes `"people"`. See `DovahHub_API.h` for every field.

## Drop-downs

Players use a controller, so a drop-down is DovahHub's shared list, `window.DovahHubChoices`, never the engine's own `<select>` list. From DovahHub 0.99 it is version 3:

- **Check the version, not only that it's there:** `if (window.DovahHubChoices && window.DovahHubChoices.version >= 3)`. Older DovahHubs have `open` but not `create` or `upgrade`. Keep your own fallback for when it's missing (DovahHub not installed, or older).
- **A button made for you:** `const pick = DovahHubChoices.create();` gives a `button.hearth-select`; put `<option>`s in it as you would in a `<select>`, and read `pick.value`. It sends `change` like a `<select>`.
- **Your own markup:** `<button type="button" class="hearth-select" data-choice><option value="a">A</option>...</button>`. DovahHub upgrades every `button[data-choice]` in your page when it puts your page in (from 0.99.27); call `DovahHubChoices.upgrade(button)` for one you add later.
- **A list of your own:** `DovahHubChoices.open(owner, [{ value, label, disabled }], current, onChoose, { label })`. `owner` must be an element and every choice an object; anything else returns `null` and opens nothing.
- A native `<select>` left in your page still opens as the shared list, but `DovahHubChoices` is the supported way.

## Language

The suite's default for a module's own Language setting is **Follow DovahHub**: show your page in DovahHub's language unless the player picks another. DovahHub tells you its language three ways, so a module needs no Language setting of its own to start with:

- On your page, `DovahHubI18n.getLanguage()`, and the `dovahhubLanguageChanged` event when it changes: `window.addEventListener('dovahhubLanguageChanged', e => render(e.detail.language));`
- In your DLL, the `settings` and `section` requests carry it as `"language"` (`{"language":"de"}`). DovahHub sends both again when the player changes its language, so a reply in the new language is shown at once.
- In your DLL, for text outside those requests (HUD lines, notifications): `hub->GetLanguage()`, after `DOVAHHUB_API::HasLanguage(hub)`.

A DovahHub older than 0.95.17 sends none of these: treat a missing `"language"` (and `getLanguage` not being there) as English.

## Your settings

From DovahHub 0.95.1, a module that has a tab and calls AddSettings gets a **Settings** button (a cog) at the top right of its tab. It shows your settings in place of your page, and **Back** shows your page again. Your page hears `tabHidden` and `tabShown` as the settings open and close. A module with no tab (settings only) keeps its section on DovahHub's Settings tab. You don't need to do anything for this: it's the same AddSettings schema and the same `settings`, `setting`, `action` and `SetSettingStatus` calls. Leave the top right of your page clear for the button: it sits on its own line, above your page.

## Sub-tabs inside a module

Use **plain chips**, as DovahDamage does: a row of `<button class="hearth-filter-chip">`, with `is-selected` on the current one, and your own code showing that sub-page. The D-pad reaches them and A switches.

LB and RB belong to DovahHub's own tab row: they move between DovahHub's tabs, your module's tab among them. Don't give your chips `role="tab"`, or LB/RB would start stepping through your chips and DovahHub's tabs mixed together.

## Bars

For a single labelled bar (a horse's stamina, a forge's progress), use DovahHub's level bar. Set the fill's width yourself:

```html
<div class="hearth-level-progress">
  <div class="hearth-level-progress__text"><span>Stamina</span><strong>72 / 100</strong></div>
  <i class="hearth-stat-bar"><b style="width: 72%"></b></i>
</div>
```

The fill takes the theme's highlight. For several bars in a list, repeat that block. If you need a different look, draw your own from the variables: a track of `rgba(var(--line-rgb), .2)`, a fill of `var(--accent)`, square ends, about 4px high.

## Confirming a destructive action

From DovahHub 0.95.1, `mod.confirm` shows DovahHub's own question box over the page and returns a Promise of `true` (yes) or `false` (cancel, the pad's B, or another confirm taking its place). The highlight starts on the safe button and stays inside the box until it closes.

```js
if (typeof mod.confirm === 'function') {
  mod.confirm({ text: 'Let Frost go? She will return to the wild.', yes: 'Let go', no: 'Keep her', danger: true })
    .then(function (yes) { if (yes) mod.call('release', { horse: id }); });
}
```

`text` is required; `yes` defaults to "Yes" and `no` to "Cancel"; `danger: true` shows the yes button in the destructive style. On an older DovahHub `mod.confirm` is missing. Check for it and, if it isn't there, do the action only from a second press (a "Press again to let go" note) rather than at once.

## Your own prompt bar

From DovahHub 0.99.44, `mod.setPrompts(list)` sets the prompt bar at the bottom while your tab is open, in its pad and keyboard forms. Each entry is `{ pad, key, text, run, keys }`:

- `pad`: the button in the pad form (`'south'`, `'west'`, `'north'`, `'east'`, `'leftTrigger'`, `'rightTrigger'`, `'back'`, `'start'`, `'leftThumb'`, `'rightThumb'`, `'dpadUp'`...), a list of them (shown as "LT / RT"), or `null` to leave the entry out of the pad form. DovahHub draws each button's own name for the player's pad.
- `key`: the keyboard form's text (`'E'`, `'ESC'`, `'← / →'`), or `null` to leave it out there.
- `text`: what it does, in your page's language; shown as it is.
- `run`: a function. The prompt becomes clickable, and on your tab its pad button runs `run` instead of what DovahHub would do with it (A, X, Y, the triggers, View, Menu, a stick's click, and B: so B can close a dialog of your own before it closes DovahHub). LB and RB stay DovahHub's tab switch whatever you set.
- `keys`: the `KeyboardEvent.key` values that run it from the keyboard (`['Escape']`). A one-letter `key` needs none.

DovahHub adds B Close and LB / RB Switch tab to the pad form (ESC Close to the keyboard form) when your list has none. `mod.setPrompts(null)` gives the bar back to DovahHub. Set it again whenever what the buttons do changes (a dialog opens). Check for it first: `if (typeof mod.setPrompts === 'function')`.

## Reading a button or key (capture mode)

From DovahHub 0.99.44, `mod.capture({ onButton, onKey, onEnd, prompts })` lets your page read the next presses itself, for a page that binds buttons (DovahPad's Add binding). While it runs DovahHub acts on nothing: every pad button, B included, goes to `onButton({ control, phase })` (`phase` `'press'` or `'release'`, `control` as for `setPrompts`), and every key to `onKey({ code, key, dik, phase })` (`dik`: the game's scan code). It returns `{ end(), active }`. It ends:

- when you call `end()`: `onEnd('done')`;
- when B is held for two seconds: `onEnd('held')` (a tap of B is a button like any other);
- on Escape: `onEnd('escape')`;
- when the tab changes, DovahHub closes or another capture starts: `onEnd('closed')`.

Its prompt bar is `prompts` (as for `setPrompts`), by default "B Hold to stop". The highlight stays where it was.

## Names without a keyboard

DovahHub has no on-screen keyboard yet (DHUB-238), so a player on a pad can't type. Don't make a pad player type a name to finish something: make the name for them ("My Layout 2", "Gamepad++ import"), never one that's taken, and leave renaming to the keyboard.

## 3D previews and stills

DovahHub draws one live 3D view at a time, shared by its own People, Companions, Family, Wardrobe and Character pages and by every module. A module's view lives on its own tab: leaving the tab ends it.

- **A nearby actor, as it is now:** `mod.previewActor(frame, refId, {yawDegrees, onStatus})` (from 0.97.5).
- **Anything else (from 0.97.7, DovahHub_API.h `HasPreviews`):** ask for a preview, then show it by its handle. The spec is the JSON `RequestPreview` describes in DovahHub_API.h: `{"actor": key}`, or `{"base": key, "race", "sex", "skin", "armor": [...], "overrides": [{"match", "diffuse"}]}` to build a creature from its records (one that isn't loaded, or a coat it doesn't wear yet). Your DLL can ask with `RequestPreview` and send the handle to the page, or the page can ask itself:

```js
const { handle, result } = await mod.requestPreview({ base: horse.base, race: horse.race, sex: horse.sex, armor: [horse.saddle], overrides: horse.coat });
if (result === 'Ok') {
  const stop = mod.showPreview(frame, handle, { yawDegrees: 90, onStatus: s => frame.classList.toggle('is-ready', s === 'Ready') });
  // once Ready: a still at the card's size, saved in DovahHub's pictures folder (from 0.99.48, API 1.1)
  const shot = await mod.capturePreview(handle, { width: 256, height: 160 });
  if (shot.status === 'saved') mod.showPicture(card.querySelector('img'), shot.path);
  stop();
}
```

- The frame turns with a drag, the mouse wheel, the right stick and the triggers. Keep your own picture in the frame until `onStatus` says `Ready`, and keep it if it says `Failed`.
- Make one capture at a time, of the preview that is showing. A capture is the centre of the frame in the shape you ask for, scaled down, never up: ask for the frame's size or smaller. `{width: 0, height: 0}` keeps the frame's size.
- **Where captures go (from 0.99.48, DHUB-240).** A module that registers with `desc.apiMinor = DOVAHHUB_API::kApiMinor` (API 1.1, DovahHub 0.99.48's `DovahHub_API.h`; a page-only module puts `"apiMinor": 1` in its `module.json`) gets its captures in `SKSE/Plugins/DovahHub/pictures/modules/<id>/`, outside DovahHub's page folder, so under Mod Organizer nothing lands in `overwrite/PrismaUI`. The path (`modules/<id>/<ticket>.png`) isn't an `<img src>` any more: show it with `mod.showPicture(img, path[, onMissing])`, or get a URL with `await mod.loadPicture(path)`. Both take the older `modules/<id>/captures/<ticket>.png` too, so paths your mod kept still show once DovahHub has moved those files (it does once, at the start, for an API 1.1 module). A module built before, or one that leaves `apiMinor` at 0, keeps the page folder (API 1.0) until it's rebuilt to ask for 1.1. Your DLL reads the file at `DOVAHHUB_API::CaptureFolder(hub, desc.apiMinor)` + `GetCapturePath(ticket)`, from the game's Data folder: change any path you build yourself (`"PrismaUI/views/DovahHub/" + path`) before you set `apiMinor`, and look for files you saved under `modules/<id>/captures/` in the new folder too.
- Limits per module per session: 2 loaded actors copied live (a third request is `Refused`: ask with `base`), and 48 different looks built from records (the same look again reuses its copy). Handles are dropped on every load and when DovahHub closes, so ask again on `tabShown`.

## Item icons

From DovahHub 0.98.5, `mod.itemIcon(element, formKey, className)` puts an item's icon in `element`. It uses the same icons as DovahHub's own lists (Inventory, Loot), chosen by the item's Inventory category and kind (a sword, a ring, a potion...). `formKey` is the usual `"Plugin.esp|0x1234"`.

```js
const cell = row.querySelector('.icon');
mod.itemIcon(cell, 'Skyrim.esm|0x12EB7', 'my-icon').then(found => { /* false: the placeholder stays */ });
```

- A dimmed placeholder (the plain misc icon) shows at once, so rows don't jump. It stays when DovahHub has no icon for the key: the item isn't in the load order, the key isn't a form key, or the page isn't in the game.
- Each key is asked for once for the page's life, and keys asked for together are asked in one call, so a list of 200 items costs one or two.
- Calling it again on the same element for another item replaces the icon; a late answer for the old item is ignored.
- The icon is an SVG with the classes `wf-item-icon` (and `wf-item-icon--none` for the placeholder) plus your `className`. It takes `currentColor`, so it follows your text's colour and the theme.

## Controller

DovahHub drives the controller for your page; you don't need any input code.

- **What takes the highlight:** anything matching `button, input, select, textarea, a[href], [tabindex], [data-meridian-focusable]` that is visible and not disabled. Plain `<button>`s are the simple answer. Use `data-meridian-focusable` only for a non-button you really must make reachable.
- **Moving:** the D-pad and left stick move the highlight to the nearest control in that direction inside your panel. A presses it. On a text field or drop-down, A starts editing, and B stops editing.
- **The highlighted control** gets the attribute `data-meridian-focused`. DovahHub's classes already show it. For your own controls, style it with your focus style:

```css
.mymod .mymod__row:focus-visible,
.mymod .mymod__row[data-meridian-focused] { outline: none; box-shadow: 0 0 0 2px var(--accent); }
```

- **B** goes back (or closes DovahHub at the top level). You don't handle it yourself, except inside `mod.confirm`, where it answers "cancel" for you.

## A minimal page

```html
<!-- index.html -->
<div class="mymod">
  <div class="mymod__pages">
    <button type="button" class="hearth-filter-chip is-selected">Horses</button>
    <button type="button" class="hearth-filter-chip">Stables</button>
  </div>
  <div class="hearth-detail-kicker">Your horses</div>
  <div class="mymod__list"></div>
  <p class="hearth-detail-note" hidden>No horses yet.</p>
</div>
```

```css
/* mymod.css: everything under .mymod; only DovahHub's variables; square corners */
.mymod { display: flex; flex-direction: column; gap: .8rem; max-width: 60rem; }
.mymod .mymod__pages { display: flex; gap: .4rem; flex-wrap: wrap; }
.mymod .mymod__list { display: flex; flex-direction: column; }
.mymod .mymod__row { display: grid; grid-template-columns: minmax(0, 1fr) auto; gap: .8rem; padding: .45rem .6rem;
  border-bottom: 1px solid rgba(var(--accent-rgb), .15); }
.mymod .mymod__meta { color: var(--dim); font-size: .85rem; }
```

```js
// mymod.js
const mod = window.dovahhubModule('mymod');
const root = mod.root.querySelector('.mymod');
mod.call('list', {}).then(function (reply) { /* build rows with textContent, never innerHTML for game text */ });
mod.onEvent(function (name) { if (name === 'tabShown') { /* refresh */ } });
```

## Checking it

- Open your tab with the Skyrim theme and one of its colour variants (Settings). Nothing in your page should keep its colour when the theme changes, except the game's own art.
- Walk the page with a controller: every button should take the highlight and respond to A. LB and RB should leave your tab for DovahHub's next or previous tab.
- Try a destructive action: the confirm box should open on the safe button, and B should cancel it.
