// THEME: the suite's theme kit (web/theme/dovah-theme.css and its fonts) is pinned by hash, as DovahGameThread.h
// is: every Dovah mod copies it unchanged, and a change here is a new kit for all of them. DovahHub's own pages
// take their base tokens, fonts, corner art, select arrow, setting rows, toggle and controller ring from it.
const fs = require('node:fs'), crypto = require('node:crypto'), assert = require('node:assert/strict');
const read = (f) => fs.readFileSync(f, 'utf8');
const sha = (buffer) => crypto.createHash('sha256').update(buffer).digest('hex');
// The pins. A new kit changes these on purpose, and the PO passes the new files on.
const PINS = {
  'web/theme/dovah-theme.css': 'ad38a0c64e9c32eb7e128f921fc71a327e9db5a96ce2169daf47ba2f37717814',
  'web/theme/fonts/BarlowCondensed-Regular.ttf': '583cec5da3b84bc4dc7c9c72e2a565c94d34e431518b19d7e250b7830ad5f996',
  'web/theme/fonts/BarlowCondensed-Medium.ttf': '262bd143292ce479ee0cd09a42b47ab173fca8e9c6eb5ed0b5c8a845bc371d17',
  'web/theme/fonts/BarlowCondensed-SemiBold.ttf': '7b619d14bc2327509a9ef32b0890f709626f7ecc9ff61191c2a4314c5499d2d9',
  'web/theme/fonts/OFL-BarlowCondensed.txt': '186d750eb496a4c17a76385f82be6aea2ac1cf2de074a811d63786cf374ea73f',
};
for (const [file, pin] of Object.entries(PINS)) {
  const bytes = fs.readFileSync(file);
  // Text is hashed with LF line endings, so a checkout that converts them still matches.
  const hash = file.endsWith('.css') || file.endsWith('.txt') ? sha(bytes.toString('utf8').replace(/\r\n/g, '\n')) : sha(bytes);
  assert.equal(hash, pin, file + ' is the pinned kit');
}
const kit = read('web/theme/dovah-theme.css');
// Self-contained, for PrismaUI's and Magelight's engines: no imports, no other hosts, art inline, only fonts/ files.
assert(!/@import|https?:\/\//.test(kit.replace(/xmlns='http:\/\/www\.w3\.org\/2000\/svg'/g, '')), 'no imports or other hosts');
for (const url of kit.match(/url\("[^"]*"\)/g)) assert(/^url\("(data:image\/svg\+xml,|fonts\/)/.test(url), 'inline art or the kit\'s fonts: ' + url.slice(0, 40));
assert(!/:is\(|:has\(|:where\(|\binset:/.test(kit), 'nothing newer than the engines');
for (const [weight, file] of [[400, 'Regular'], [500, 'Medium'], [600, 'SemiBold']]) {
  assert(kit.includes(`@font-face { font-family: "Barlow Condensed"; src: url("fonts/BarlowCondensed-${file}.ttf") format("truetype"); font-weight: ${weight}; }`));
}
assert(read('web/theme/fonts/OFL-BarlowCondensed.txt').includes('SIL OPEN FONT LICENSE'), 'the licence ships');
// The tokens.
for (const token of ['ink', 'ink-soft', 'muted', 'dim', 'accent', 'accent-bright', 'accent-rgb', 'line-rgb', 'line', 'line-strong', 'line-soft', 'good', 'warn', 'bad', 'panel-fill', 'select', 'font', 'corner-tl', 'corner-tr', 'corner-bl', 'corner-br', 'select-arrow']) {
  assert(new RegExp('\\n  --dv-' + token + ': ').test(kit), '--dv-' + token);
}
assert(kit.includes('--dv-ink: #ece6da;') && kit.includes('--dv-muted: #a4a6a3;') && kit.includes('--dv-accent: #d8b46b;') && kit.includes('--dv-accent-bright: #f0d596;'), 'the approved colours');
// Every part of "Shared parts", and the ring.
const CLASSES = ['dv-page', 'dv-scale', 'dv-panel', 'dv-panel--plain', 'dv-rule', 'dv-heading', 'dv-heading--small', 'dv-kicker', 'dv-tabs', 'dv-tab',
  'dv-toggle', 'dv-toggle__track', 'dv-select', 'dv-slider', 'dv-button', 'dv-button--primary', 'dv-button--danger', 'dv-chip', 'dv-chip--muted',
  'dv-stat', 'dv-stat__label', 'dv-stat__value', 'dv-stat__bar', 'dv-list', 'dv-row', 'dv-setting-row', 'dv-setting-row__label',
  'dv-setting-row__control', 'dv-setting-row__value', 'dv-prompts', 'dv-prompt', 'dv-keycap', 'dv-focused'];
for (const name of CLASSES) assert(new RegExp('\\.' + name + '(?![\\w-])').test(kit), '.' + name + ' in the kit');
assert(kit.includes('html[data-meridian-input="gamepad"] [data-meridian-focused],'), 'the ring follows DovahHub\'s input helper');
assert(/\.dv-slider::-webkit-slider-thumb/.test(kit) && /var\(--dv-value, 0%\)/.test(kit), 'the slider and its fill');
// The preview shows every part.
const preview = read('web/theme/preview.html');
assert(preview.includes('<link rel="stylesheet" href="dovah-theme.css">'));
for (const name of CLASSES.filter((c) => c !== 'dv-focused')) assert(new RegExp('class="[^"]*\\b' + name + '(?![\\w-])').test(preview), name + ' in the preview');
for (const state of ['is-active', 'is-hover', 'is-selected', 'is-muted', 'disabled', 'data-meridian-focused', 'aria-checked="true"', 'aria-checked="false"']) assert(preview.includes(state), state + ' in the preview');

// DovahHub's pages are on the kit: one source, not a copy.
const index = read('web/index.html'), hearth = read('web/hearth-shell.css'), nordic = read('web/nordic.css'), themes = read('web/themes.css'), modules = read('web/modules.js');
assert(/<link rel="stylesheet" href="theme\/dovah-theme\.css">\s*<link rel="stylesheet" href="hearth-shell\.css">/.test(index), 'the kit loads first');
assert(!/@font-face/.test(nordic) && !fs.existsSync('web/fonts/BarlowCondensed-Regular.ttf'), 'Barlow only in the kit');
for (const f of ['web/hearth-shell.css', 'web/nordic.css', 'web/themes.css', 'web/index.html']) assert(!read(f).includes('BarlowCondensed-'), f + ' doesn\'t load Barlow itself');
assert(/--font-display: var\(--dv-font\);\s*--font-carve: var\(--dv-font\);\s*--font-body: var\(--dv-font\);/.test(nordic), 'the face from the kit');
for (const [token, kitToken] of [['ink', 'ink'], ['muted', 'muted'], ['accent', 'accent'], ['accent-bright', 'accent-bright'], ['accent-rgb', 'accent-rgb'], ['line-rgb', 'line-rgb'], ['panel-fill', 'panel-fill'], ['corner-tl', 'corner-tl'], ['corner-br', 'corner-br'], ['green', 'good']]) {
  assert(hearth.includes(`  --${token}: var(--dv-${kitToken});`), '--' + token + ' from the kit');
}
assert(!/%23d8b46b/.test(hearth), 'no gold art copied into hearth-shell.css');
assert(hearth.includes('background: rgba(0, 0, 0, .38) var(--dv-select-arrow) right .85rem center / .6rem no-repeat;'), 'the select arrow from the kit');
assert(!/^\.hearth-setting-row \{|^\.hearth-toggle \{|^\.hearth-toggle__track \{|^html\[data-meridian-input="gamepad"\] \[data-meridian-focused\] \{/m.test(hearth), 'no second copy of the kit\'s parts');
// The kit's parts wear DovahHub's theme: the kit's tokens take the theme's values below <html>.
assert(/body \{\s*--dv-ink: var\(--ink\);[\s\S]{0,600}--dv-accent: var\(--accent\);[\s\S]{0,400}--dv-font: var\(--font-body\);[^}]{0,200}\}/.test(themes), 'the bridge');
assert((index.match(/<div class="hearth-setting-row dv-setting-row/g) || []).length >= 14 && !/<div class="hearth-setting-row(?! dv-setting-row)/.test(index), 'setting rows are the kit\'s');
const page = require('./lib/source.cjs').readPage();  // DHUB-195: the Mods tab's option rows are in mods.js
assert(!/<div class="hearth-setting-label">/.test(index) && page.includes("label.className = 'hearth-setting-label dv-setting-row__label';"));
assert(page.includes("toggle.className = 'hearth-toggle dv-toggle';") && page.includes("track.className = 'hearth-toggle__track dv-toggle__track';"));
assert(modules.includes("row.className = 'hearth-setting-row dv-setting-row';") && modules.includes("label.className = 'hearth-setting-label dv-setting-row__label';"));
// DHUB-70: the kit's art and fixed colours wear the theme too. SVG data can't read a var(), so each of DovahHub's
// themes carries its own corners and select arrow. Since DHUB-85 (the answers to the 0.97.6 look questions) the whole
// corner is the theme's accent, in the kit's shapes, and the arrow is DovahHub's own off-white wedge in every theme.
// Nothing gold is left for a module's tab.
assert(/body \{[\s\S]*?--dv-ring: 0 0 \.9rem rgba\(var\(--dv-accent-rgb\), \.35\);[\s\S]*?\}/.test(themes), 'the pad ring is composed again from the theme\'s accent');
assert(themes.includes('body .dv-select { border-color: rgba(var(--dv-line-rgb), .42); }'), 'the select\'s edge takes the theme\'s line');
assert(/\n\.dv-select:hover, \.dv-select\.is-hover, \.dv-select:focus \{[^}]*border-color: var\(--dv-accent-bright\)/.test(kit), 'the kit\'s hover and focus edge (0,2,0) still outrank body .dv-select (0,1,1)');
const svgPaths = (token) => {
  const svg = decodeURIComponent(token.replace(/^url\("data:image\/svg\+xml,/, '').replace(/"\)$/, ''));
  return Array.from(svg.matchAll(/<path d='([^']+)'([^>]*)\/>/g)).map((m) => ({ d: m[1], attrs: m[2] }));
};
const tokenIn = (css, name) => { const m = css.match(new RegExp('--dv-' + name + ': (url\\("[^"]+"\\));')); return m && m[1]; };
const accentOf = (theme) => {
  const block = theme === 'skyrim' ? themes.match(/:root\[data-theme\^="skyrim"\] \{([\s\S]*?)\n\}/)[1] : themes.match(new RegExp(':root\\[data-theme="' + theme + '"\\] \\{ ([^}]*)\\}'))[1];
  return block.match(/--accent: #([0-9a-f]{6});/)[1];
};
const THEMES = JSON.parse(index.match(/const THEMES = (\[[^\]]*\]);/)[1].replace(/'/g, '"'));
assert.deepEqual(THEMES, ['skyrim', 'skyrim-red', 'skyrim-pink', 'skyrim-green', 'skyrim-blue'], 'DovahHub\'s themes');
assert.equal(accentOf('skyrim'), 'f4f1ea', 'Skyrim\'s accent is its off-white');
for (const theme of THEMES) {
  const match = theme === 'skyrim' ? '^="skyrim"' : '="' + theme + '"';
  const head = ':root[data-theme' + match + '] body {';
  const at = themes.search(new RegExp(head.replace(/[[\]^$.*+?(){}|\\]/g, '\\$&') + '\\r?\\n  --dv-corner-tl: '));
  assert(at >= 0, theme + ' has the kit\'s art');
  const block = themes.slice(at, themes.indexOf('\n}', at));
  const accent = accentOf(theme);
  for (const corner of ['tl', 'tr', 'bl', 'br']) {
    const ours = svgPaths(tokenIn(block, 'corner-' + corner)), kits = svgPaths(tokenIn(kit, 'corner-' + corner));
    assert.deepEqual(ours.map((p) => p.d), kits.map((p) => p.d), theme + ' corner-' + corner + ' is the kit\'s shape');
    assert.equal(ours[0].attrs, " fill='none' stroke='#" + accent + "' stroke-opacity='.42'", theme + ' corner-' + corner + ': the hairline is the accent');
    assert.equal(ours[1].attrs, " fill='#08080a' stroke='#" + accent + "' stroke-opacity='.55'", theme + ' corner-' + corner + ': the hollow diamond is the accent');
    assert.equal(ours[2].attrs, " fill='#" + accent + "'", theme + ' corner-' + corner + ': the solid diamond is the accent');
  }
  const arrow = svgPaths(tokenIn(block, 'select-arrow')), kitArrow = svgPaths(tokenIn(kit, 'select-arrow'));
  // DovahHub's own dropdown arrow: two .3rem halves, .6rem wide and .3rem tall, so a 10:5 wedge at the kit's .6rem.
  assert(kitArrow.length === 1 && tokenIn(block, 'select-arrow').includes("viewBox='0 0 10 5'"), theme + ' select arrow is 10:5, as DovahHub\'s own');
  assert.deepEqual(arrow.map((p) => p.d), ['M0 0h10L5 5Z'], theme + ' select arrow is DovahHub\'s wedge');
  assert.equal(arrow[0].attrs, " fill='#f4f1ea'", theme + ' select arrow is off-white, as DovahHub\'s own');
}
assert(!/%23d8b46b|#d8b46b/i.test(themes), 'no gold art in themes.css');
// The preview shows the kit in each of DovahHub's themes (?hub=), with DovahHub's stylesheets after the kit.
assert(/\['skyrim', 'skyrim-red', 'skyrim-pink', 'skyrim-green', 'skyrim-blue'\]\.indexOf\(hub\)/.test(preview) && preview.includes("['hearth-shell.css', 'nordic.css', 'themes.css']"), 'the preview\'s DovahHub themes');
for (const theme of THEMES) assert(preview.includes('<option value="' + theme + '">'), theme + ' in the preview\'s picker');

// Shipped, and kept byte for byte.
const pack = read('scripts/package.ps1');
assert(pack.includes("'..\\web\\theme\\dovah-theme.css'") && pack.includes("'..\\web\\theme\\fonts\\*'"), 'packaged');
const attributes = read('.gitattributes');
assert(attributes.includes('web/theme/dovah-theme.css -text') && attributes.includes('web/theme/fonts/** -text'), 'never converted on checkout');
console.log('PASS theme kit: dovah-theme.css and its fonts are the pinned kit; self-contained; every token, part and the ring; the preview shows them all; DovahHub takes its tokens, fonts, art and shared parts from it; each DovahHub theme recolours the kit\'s whole corners and gives it DovahHub\'s own select arrow, select edge and pad ring');
