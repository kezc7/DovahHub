// The Herald page inside DovahHub (DHR-28): it lays out only its own panel, and DovahHub's pad keeps its highlight on
// the buttons the page rebuilds. Whether both views fit with no page scrollbar was checked in DovahHub's real shell at
// 2000x1125, 2560x1080 and 1600x1200 in every language; that needs a browser, so it is not repeated here.
//   node --test tests/page/layout.test.cjs
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');

const ROOT = path.resolve(__dirname, '../..');
const PAGE = path.join(ROOT, 'Data/PrismaUI/views/DovahHub/modules/heraldry');
const read = (name) => fs.readFileSync(path.join(PAGE, name), 'utf8');

test('the page restyles only its own panel of DovahHub', () => {
  const css = read('herald.css').replace(/\/\*[\s\S]*?\*\//g, '');
  const selectors = [];
  css.replace(/([^{}]+)\{/g, (_, s) => { selectors.push(...s.split(',').map((x) => x.trim()).filter((x) => x && !x.startsWith('@'))); return ''; });
  assert.ok(selectors.length > 40);
  for (const s of selectors) {
    // DovahHub's own containers: only inside the Herald tab's panel
    if (/\.(wf-module|hearth-route|hearth-workspace|hearth-panel)/.test(s)) assert.match(s, /^\[data-route-panel="module-heraldry"\] /, s);
    // everything else hangs off the page's own classes
    else assert.match(s, /(^|\s|>)\.(dher|hearth-detail-note|hearth-rule|hearth-detail-kicker)/, s);
  }
});

test('every button the page rebuilds keeps DovahHub\'s pad highlight (data-meridian-id)', () => {
  for (const file of ['herald.js', 'banner.js']) {
    const parts = read(file).split("document.createElement('button')").slice(1);
    assert.ok(parts.length >= 2, file);
    for (const part of parts) {
      const before = part.slice(0, part.indexOf('appendChild('));
      assert.ok(before.includes("'data-meridian-id'"), `${file}: a rebuilt button without data-meridian-id:\n${before.slice(0, 200)}`);
    }
  }
});

test('the picker hands the pad back where it was opened, and B closes only the picker', () => {
  const js = read('banner.js');
  assert.match(js, /openPicker\('art', 'pad'\)/);
  assert.match(js, /openPicker\('add', 'pad'\)/);
  assert.match(js, /onBack: \(\) => \{ act\('close'\); return true; \}/);
  assert.match(js, /function backFromPicker\(from\)/);
});
