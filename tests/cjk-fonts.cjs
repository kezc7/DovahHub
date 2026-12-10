// DHUB-43: the Chinese, Japanese and Korean fonts are subsets built by tools/subset_cjk.py. Each must
// hold every character of its language's catalogue and every language's native name, so a catalogue
// change without rebuilt fonts fails here. The fonts' cmap tables are read directly (no fontTools).
const fs = require('node:fs');
const assert = require('node:assert/strict');

function cmapOf(file) {
  const font = fs.readFileSync(file);
  assert.equal(font.toString('ascii', 0, 4), 'OTTO', file + ' is an OpenType CFF font');
  let cmap = 0;
  for (let i = 0; i < font.readUInt16BE(4); ++i) {
    const at = 12 + 16 * i;
    if (font.toString('ascii', at, at + 4) === 'cmap') cmap = font.readUInt32BE(at + 8);
  }
  assert(cmap, file + ' has a cmap table');
  let bmp = 0, full = 0;
  for (let i = 0; i < font.readUInt16BE(cmap + 2); ++i) {
    const at = cmap + 4 + 8 * i, platform = font.readUInt16BE(at), encoding = font.readUInt16BE(at + 2);
    const sub = cmap + font.readUInt32BE(at + 4), format = font.readUInt16BE(sub);
    if (platform === 3 && encoding === 10 && format === 12) full = sub;
    if (platform === 3 && encoding === 1 && format === 4) bmp = sub;
  }
  if (full) {
    const groups = font.readUInt32BE(full + 12);
    return { size: font.length, has(code) {
      for (let i = 0; i < groups; ++i) {
        const at = full + 16 + i * 12;
        if (code >= font.readUInt32BE(at) && code <= font.readUInt32BE(at + 4)) return true;
      }
      return false;
    } };
  }
  assert(bmp, file + ' has a Unicode cmap');
  const segments = font.readUInt16BE(bmp + 6) / 2, ends = bmp + 14, starts = ends + segments * 2 + 2;
  const deltas = starts + segments * 2, ranges = deltas + segments * 2;
  return { size: font.length, has(code) {
    for (let i = 0; i < segments; ++i) {
      if (code > font.readUInt16BE(ends + i * 2)) continue;
      const start = font.readUInt16BE(starts + i * 2), delta = font.readInt16BE(deltas + i * 2), offset = font.readUInt16BE(ranges + i * 2);
      if (code < start) return false;
      if (!offset) return ((code + delta) & 0xFFFF) !== 0;
      const glyph = font.readUInt16BE(ranges + i * 2 + offset + (code - start) * 2);
      return glyph !== 0 && ((glyph + delta) & 0xFFFF) !== 0;
    }
    return false;
  } };
}

const i18n = fs.readFileSync('web/i18n.js', 'utf8');
const natives = [...i18n.matchAll(/\['[A-Za-z-]+', '((?:[^'\\]|\\.)*)'\]/g)].map(m => JSON.parse('"' + m[1] + '"'));
assert.equal(natives.length, 10, 'ten native language names');
const css = fs.readFileSync('web/i18n.css', 'utf8');
const fonts = { 'zh-CN': ['Chinese', 'NotoSansCJKsc-Regular-subset.otf'], ja: ['Japanese', 'NotoSansCJKjp-Regular-subset.otf'], ko: ['Korean', 'NotoSansCJKkr-Regular-subset.otf'] };
// Characters that draw no glyph: spaces and invisible format characters (a zero-width space).
const drawn = c => c.trim() && !/\p{Cf}/u.test(c);
let total = 0;
for (const [code, [family, file]] of Object.entries(fonts)) {
  assert(css.includes(`font-family: "DovahHub ${family}"; src: url("fonts/${file}")`), `i18n.css uses ${file} for ${code}`);
  assert(css.includes(`:root:lang(${code}) { --font-body: "DovahHub ${family}"`), `${code} pages use DovahHub ${family}`);
  const font = cmapOf('web/fonts/' + file);
  assert(font.size < 2 * 1024 * 1024, `${file} is a subset, not the full 16 MB font`);
  const catalogue = JSON.parse(fs.readFileSync(`web/locales/${code}.json`, 'utf8'));
  const chars = new Set();
  for (const text of Object.values(catalogue).concat(natives)) for (const c of text) if (drawn(c)) chars.add(c);
  for (const c of chars) assert(font.has(c.codePointAt(0)), `${file} lacks ${c} U+${c.codePointAt(0).toString(16)}: run python tools/subset_cjk.py`);
  for (const c of '0123456789%:.,()-/') assert(font.has(c.codePointAt(0)), `${file} has digits and punctuation`);
  total += chars.size;
}
// The full fonts are the tool's sources only, outside git (48 MB); the licence ships beside the subsets.
for (const variant of ['sc', 'jp', 'kr']) assert(!fs.existsSync(`web/fonts/NotoSansCJK${variant}-Regular.otf`), 'the full font is not shipped');
const tracked = require('node:child_process').execFileSync('git', ['ls-files', '--', '*.otf'], { encoding: 'utf8' }).split(/\r?\n/).filter(Boolean);
// DHUB-213: the Damage feature brings DovahDamage's own subsets (tools/damage/subset_fonts.py): its page's three, and
// the three its overlay (Interface/DovahDamage.swf) is built with. Subsets too; nothing else.
const damageFonts = ['src/features/damage/scaleform/fonts/DovahDamageJP.otf', 'src/features/damage/scaleform/fonts/DovahDamageKR.otf',
  'src/features/damage/scaleform/fonts/DovahDamageSC.otf', 'web/modules/damage/fonts/DovahDamage-JP.otf', 'web/modules/damage/fonts/DovahDamage-KR.otf',
  'web/modules/damage/fonts/DovahDamage-SC.otf'];
// DHUB-214: the list of mod menus brings DovahMenu's own three subsets (tools/menu/subset_cjk.py; tools/menu/font_coverage.py
// checks them against its catalogues).
const menuFonts = ['web/menu/fonts/NotoSansCJKjp-Regular-subset.otf', 'web/menu/fonts/NotoSansCJKkr-Regular-subset.otf',
  'web/menu/fonts/NotoSansCJKsc-Regular-subset.otf'];
// DHUB-217: Keepsakes brings DovahHub Keepsakes' own three, which its posters are drawn with in the game
// (tools/keepsakes/fonts/subset_cjk.py --check holds them to its catalogue; release.ps1 runs it).
const keepsakesFonts = ['src/features/keepsakes/data/fonts/NotoSansCJKjp-Regular-subset.otf', 'src/features/keepsakes/data/fonts/NotoSansCJKkr-Regular-subset.otf',
  'src/features/keepsakes/data/fonts/NotoSansCJKsc-Regular-subset.otf'];
for (const file of keepsakesFonts) assert(cmapOf(file).size < 2 * 1024 * 1024, file + ' is a subset');
const own = tracked.filter(file => !damageFonts.includes(file) && !menuFonts.includes(file) && !keepsakesFonts.includes(file));
assert(own.length === 3 && own.every(file => /-subset\.otf$/.test(file)) && tracked.length === 15, 'only the subsets are in git: ' + tracked.join(', '));
assert(fs.readFileSync('.gitignore', 'utf8').split(/\r?\n/).includes('tools/fonts/'), 'tools/fonts is ignored');
assert(fs.readFileSync('web/fonts/OFL-NotoSansCJK.txt', 'utf8').includes('SIL OPEN FONT LICENSE'), 'the OFL text ships beside the fonts');
const tool = fs.readFileSync('tools/subset_cjk.py', 'utf8');
assert(tool.includes("'2c76254f6fc379fddfce0a7e84fb5385bb135d3e399294f6eeb6680d0365b74b'") && tool.includes('SHA-256'), 'the tool checks its sources');
console.log(`PASS CJK fonts: three subsets under 2 MB cover ${total} catalogue and language-name characters; full fonts kept as tool sources only`);
