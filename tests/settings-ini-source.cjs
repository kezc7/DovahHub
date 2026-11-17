// DHUB-135 (TEAM-RULES, 17 Nov): every setting survives a reload. Every key SaveSettings writes to DovahHub.ini is read
// back by LoadSettings, so nothing saved is lost the next time the game starts (the page half, read back and shown, is
// tests/settings-reload-browser-check.js).
const assert = require('node:assert/strict');
const fs = require('node:fs');

const source = fs.readFileSync('src/hub/Settings.inc', 'utf8').replace(/\r\n/g, '\n');
const body = name => {
  const start = source.indexOf('\n    ' + name + '()\n    {');
  assert(start > 0, name + ' is in Settings.inc');
  let depth = 0, i = source.indexOf('{', start);
  for (; i < source.length; i++) {
    if (source[i] === '{') depth++;
    else if (source[i] === '}' && --depth === 0) break;
  }
  return source.slice(start, i + 1);
};
const save = body('bool SaveSettings');
const load = body('void LoadSettings');
const written = [...save.matchAll(/<< "([A-Za-z]+)=/g)].map(m => m[1]);
assert(written.length >= 25, 'SaveSettings writes its keys (' + written.length + ')');
for (const key of written) assert(load.includes('"' + key + '"'), key + ' is written by SaveSettings and read by LoadSettings');
const sections = [...save.matchAll(/<< "\[([A-Za-z]+)\]/g)].map(m => m[1]);
// LoadSettings skips the [Section] lines and reads each key wherever it is, so no key may be written twice.
assert(load.includes("text.front() == '['"), 'section lines are skipped at load');
assert.equal(new Set(written).size, written.length, 'every key written once: ' + written.filter((k, i) => written.indexOf(k) !== i).join(', '));
console.log('PASS settings ini: ' + written.length + ' keys in ' + sections.length + ' sections, each written by SaveSettings and read back by LoadSettings');
