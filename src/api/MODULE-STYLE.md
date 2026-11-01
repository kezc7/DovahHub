# Module page style

How a module's tab page (DovahHub_API.h, `pageDir`) should look, so it sits in DovahHub like one of its own tabs and not like a page from somewhere else. DovahDamage's page is the worked example: `DovahDamage/Data/PrismaUI/views/DovahHub/modules/damage/` (`index.html`, `damage.css`, `damage.js`).

The page is put into DovahHub's own document, inside a tab panel; it is not a separate page. So DovahHub's fonts, colours, themes and controller support already apply. Your job is to use them, and not to override them.

## Rules

1. **Scope everything under one root class of your own.** Give the outermost element in your `index.html` a class named after your mod (DovahDamage: `<div class="ddmg">`), and start every rule in your CSS with it (`.ddmg .ddmg__tile { … }`). Your styles then can't leak into DovahHub's other tabs, and theirs can't break yours.
2. **No fonts, colours or backgrounds of your own.** Don't load fonts, don't set `font-family`, and don't use fixed colours (`#fff`, `rgb(…)`) or solid panel backgrounds. Use the variables below. They change with the player's theme (Skyrim and its red, pink, green and blue variants), and fixed values make the page look pasted in.
3. **Don't style `html`, `body`, `button`, `input`, `select` or `h1`–`h6` globally.** Those rules land on all of DovahHub. Style your own classes only.
4. **No `<iframe>`, no `@import`, no external URLs.** Everything comes from your `pageDir`. Scripts inside `index.html` don't run; put them in your `.js` files.
5. **Use plain `<button>`s for anything clickable.** The controller's D-pad highlight finds buttons, links and form fields on its own, and A presses them. Don't build clickable `<div>`s.
6. **Fill the panel; don't frame it.** Your page is already inside DovahHub's panel. No outer border, box shadow or background. Keep your own layout calm: `display: flex` or `grid` with `gap`, and a sensible `max-width` for text (DovahDamage: `64rem`).

## Variables (CSS custom properties)

| Use | Variable |
|---|---|
| Main text | `var(--ink)` |
| Secondary text | `var(--ink-soft)` |
| Quiet text (notes, labels) | `var(--muted)` |
| Quietest text (meta, hints) | `var(--dim)` |
| Highlight colour | `var(--accent)`, brighter `var(--accent-bright)` |
| Highlight with transparency | `rgba(var(--accent-rgb), .3)` (the theme swaps the RGB triplet) |
| Lines and borders | `var(--line)`; soft `var(--line-soft)`; strong `var(--line-strong)` |
| Selected row background | `var(--select)` |
| Headings font | `var(--font-display)` |
| Body font | `var(--font-body)`, already inherited; you rarely need to set it |

DovahDamage uses `--dim`, `--accent-rgb` and inherited text colour, and nothing else, and it fits every theme.

## DovahHub classes you can use

These are DovahHub's own and safe inside your page. They pick up the theme and the controller highlight.

| Class | What it is |
|---|---|
| `hearth-detail-kicker` | Small capitals section heading ("ARMOUR", "STATUS") |
| `hearth-detail-label` | The line under a big name |
| `hearth-detail-note` | A quiet note or empty-state sentence |
| `hearth-rule` | A thin divider line between sections |
| `hearth-facts` | A `<dl>` of label and value rows: `<dl class="hearth-facts"><div><dt>Killed</dt><dd>12</dd></div></dl>` |
| `hearth-proof-button` | A normal button; add `hearth-proof-button--danger` for destructive ones |
| `hearth-filter-chip` | A small chip button for page switches and filters; add `is-selected` to the current one (DovahDamage's Overview, Fights, Days chips) |
| `hearth-select` | A drop-down (`<select>`) styled like DovahHub's own |
| `wf-check` | A tick box: a `<button role="checkbox" aria-checked="true">` with this class |
| `hearth-stats`, `hearth-stat`, `hearth-stat-bar` | Stat rows with a bar, as on Character |

Keep your own classes for your own layout (DovahDamage's `ddmg__tiles`, `ddmg__item`), styled with the variables above.

## A minimal page

```html
<!-- index.html -->
<div class="mymod">
  <div class="hearth-detail-kicker">Your horses</div>
  <div class="mymod__list"></div>
  <p class="hearth-detail-note" hidden>No horses yet.</p>
</div>
```

```css
/* mymod.css: everything under .mymod */
.mymod { display: flex; flex-direction: column; gap: .8rem; max-width: 60rem; }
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

Open your tab with the Skyrim theme and one of its colour variants (Settings). Nothing in your page should keep its colour when the theme changes, except the game's own art. Then walk the page with a controller: every button should take the highlight and respond to A.
