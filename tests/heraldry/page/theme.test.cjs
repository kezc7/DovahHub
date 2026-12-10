// THEME (THEME-RULE.md): the Herald tab wears the Dovah suite's kit. theme/dovah-theme.css and its fonts are DovahHub's,
// copied unchanged and pinned here; the tab's controls are the kit's classes; and inside DovahHub the tab follows the
// open DovahHub theme because it sets none of the kit's --dv-* tokens and hard-codes no UI colour.
//   node --test tests/page/theme.test.cjs
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const crypto = require('node:crypto');

const ROOT = path.resolve(__dirname, '../..');
const PAGE = path.join(ROOT, 'Data/PrismaUI/views/DovahHub/modules/heraldry');
const read = (name) => fs.readFileSync(path.join(PAGE, name), 'utf8');
const sha = (file) => crypto.createHash('sha256').update(fs.readFileSync(path.join(PAGE, file))).digest('hex');

test('the kit is DovahHub 61ddbbd\'s, unchanged', () => {
  // the stylesheet hashed with LF line endings, as DovahHub pins it (.gitattributes keeps git off them)
  assert.equal(sha('theme/dovah-theme.css'), 'ad38a0c64e9c32eb7e128f921fc71a327e9db5a96ce2169daf47ba2f37717814');
  assert.equal(sha('theme/fonts/BarlowCondensed-Regular.ttf'), '583cec5da3b84bc4dc7c9c72e2a565c94d34e431518b19d7e250b7830ad5f996');
  assert.equal(sha('theme/fonts/BarlowCondensed-Medium.ttf'), '262bd143292ce479ee0cd09a42b47ab173fca8e9c6eb5ed0b5c8a845bc371d17');
  assert.equal(sha('theme/fonts/BarlowCondensed-SemiBold.ttf'), '7b619d14bc2327509a9ef32b0890f709626f7ecc9ff61191c2a4314c5499d2d9');
  assert.ok(fs.existsSync(path.join(PAGE, 'theme/fonts/OFL-BarlowCondensed.txt')), 'the font\'s licence ships with it');
  assert.match(fs.readFileSync(path.join(ROOT, '.gitattributes'), 'utf8'), /modules\/heraldry\/theme\/\*\* -text/);
});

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

test('the kit loads once: DovahHub\'s, or the tab\'s own copy under a DovahHub without it', () => {
  const js = read('herald.js');
  assert.match(js, /getPropertyValue\('--dv-accent'\)\.trim\(\)\) return;/);
  assert.match(js, /link\.href = 'modules\/heraldry\/theme\/dovah-theme\.css';/);
  assert.match(js, /insertBefore\(link, doc\.querySelector\('style\[data-module-files="heraldry"\]'\)\)/);
  const release = fs.readFileSync(path.join(ROOT, 'tools/build-release.ps1'), 'utf8');
  assert.match(release, /Copy-Item -LiteralPath \$kit -Destination \$target -Recurse/);
});
