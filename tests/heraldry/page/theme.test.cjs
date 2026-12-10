// THEME (THEME-RULE.md): the Herald tab wears the Dovah suite's kit, DovahHub's own (web/theme/dovah-theme.css); the
// tab's controls are the kit's classes; and inside DovahHub the tab follows the
// open DovahHub theme because it sets none of the kit's --dv-* tokens and hard-codes no UI colour.
//   node --test tests/heraldry/page/theme.test.cjs
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');

const ROOT = path.resolve(__dirname, '../../..');
const PAGE = path.join(ROOT, 'web/modules/heraldry');
const read = (name) => fs.readFileSync(path.join(PAGE, name), 'utf8');

// DHUB-215 (merge design section 8): the test that pinned the tab's own copy of the kit is gone: inside DovahHub the tab
// uses DovahHub's kit, and no copy ships (see the last test).

test('inside DovahHub the tab follows DovahHub\'s theme: no --dv-* token set, no UI colour hard-coded', () => {
  const css = read('herald.css').replace(/\/\*[\s\S]*?\*\//g, '');
  assert.ok(!/--dv-[a-z-]+\s*:/.test(css), 'herald.css sets a --dv-* token');
  // the only literal colours: the furs' sketches in the swatches (heraldry, which is content, not UI)
  for (const rule of css.split('}')) {
    if (!/#[0-9a-f]{3,8}\b|rgba?\(|hsla?\(/i.test(rule)) continue;
    assert.match(rule, /\.dher-ban__swatch\.is-(ermine|vair|potent)/, 'a literal colour outside the furs: ' + rule.trim().slice(0, 120));
  }
  // DovahHub's own UI tokens are not used either: everything goes through the kit's
  assert.ok(!/var\(--(ink|accent|line|font-display)\b/.test(css), 'herald.css uses DovahHub\'s own tokens');
});

test('the tab\'s controls are the kit\'s classes', () => {
  const html = read('index.html');
  for (const old of ['hearth-filter-chip', 'hearth-proof-button', 'wf-check', 'hearth-detail-kicker', 'hearth-rule'])
    assert.ok(!html.includes(old) && !read('herald.js').includes(old) && !read('banner.js').includes(old), `${old} is still used`);
  for (const cls of ['dv-tab', 'dv-chip', 'dv-button', 'dv-select', 'dv-toggle', 'dv-slider', 'dv-keycap', 'dv-kicker', 'dv-rule'])
    assert.ok(html.includes(cls), `${cls} is not used`);
  // every toggle has the kit's track, and every slider's gold follows its value
  assert.equal((html.match(/class="dv-toggle"/g) || []).length, (html.match(/dv-toggle__track/g) || []).length);
  assert.match(read('banner.js'), /setProperty\('--dv-value'/);
  assert.match(read('banner.js'), /'dv-row dher-ban__item'/);
  assert.match(read('herald.js'), /b\.className = 'dv-tab'/);
});

test('the kit loads once: DovahHub\'s, which its page links before any tab, so the tab\'s fallback never runs', () => {
  const js = read('herald.js');
  assert.match(js, /getPropertyValue\('--dv-accent'\)\.trim\(\)\) return;/);
  // DHUB-215: DovahHub's page links the kit in its head, and the kit sets --dv-accent
  const page = fs.readFileSync(path.join(ROOT, 'web/index.html'), 'utf8');
  assert.ok(page.indexOf('<link rel="stylesheet" href="theme/dovah-theme.css">') > 0 && page.indexOf('<link rel="stylesheet" href="theme/dovah-theme.css">') < page.indexOf('</head>'), 'DovahHub links the kit');
  assert.match(fs.readFileSync(path.join(ROOT, 'web/theme/dovah-theme.css'), 'utf8'), /--dv-accent\s*:/);
  // and no copy of the kit or its fonts sits with the tab, nor ships with it
  assert.ok(!fs.existsSync(path.join(PAGE, 'theme')), 'no theme folder under web/modules/heraldry');
  assert.doesNotMatch(fs.readFileSync(path.join(ROOT, 'tools/zip-allowlist.txt'), 'utf8'), /modules\/heraldry\/theme/i);
});
