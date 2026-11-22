// DHUB-135 (TEAM-RULES, 17 Nov): every setting survives a reload. Every key SaveSettings writes to DovahHub.ini is read
// back by LoadSettings, so nothing saved is lost the next time the game starts (the page half, read back and shown, is
// tests/settings-reload-browser-check.js).
const assert = require('node:assert/strict');
const fs = require('node:fs');

const source = fs.readFileSync('src/hub/Settings.inc', 'utf8').replace(/\r\n/g, '\n');
const body = name => {
  // The definition (a declaration ends in ';', not a brace on the next line); its parameters may be anything.
  const found = new RegExp('\\n    ' + name.replace(/[.*+?^${}()|[\]\\]/g, '\\$&') + '\\([^)]*\\)\\r?\\n    \\{').exec(source);
  const start = found ? found.index : -1;
  assert(start > 0, name + ' is in Settings.inc');
  let depth = 0, i = source.indexOf('{', start);
  for (; i < source.length; i++) {
    if (source[i] === '{') depth++;
    else if (source[i] === '}' && --depth === 0) break;
  }
  return source.slice(start, i + 1);
};
// DHUB-190: the keys are written by WriteSettingsFile, into DovahHub.ini.tmp, which SaveSettings moves over the old file.
const save = body('bool WriteSettingsFile');
const replace = body('bool SaveSettings');
assert(replace.includes('temp += L".tmp";') && replace.includes('WriteSettingsFile(temp)') && replace.includes('MOVEFILE_REPLACE_EXISTING'), 'settings are written aside, then moved over');
assert(/if \(!WriteSettingsFile\(temp\)\) \{\s*std::error_code ignored;\s*std::filesystem::remove\(temp, ignored\);\s*return false;/.test(replace), 'a failed write keeps the old file');
assert(save.includes('file.close();') && save.includes('if (file.fail())'), 'the file is closed and checked before the move');
assert(source.includes('end == value.data() + value.size() && port >= 1024'), 'WebPort is the whole value');
const load = body('void LoadSettings');
const written = [...save.matchAll(/<< "([A-Za-z]+)=/g)].map(m => m[1]);
assert(written.length >= 25, 'SaveSettings writes its keys (' + written.length + ')');
for (const key of written) assert(load.includes('"' + key + '"'), key + ' is written by SaveSettings and read by LoadSettings');
const sections = [...save.matchAll(/<< "\[([A-Za-z]+)\]/g)].map(m => m[1]);
// LoadSettings skips the [Section] lines and reads each key wherever it is, so no key may be written twice.
assert(load.includes("text.front() == '['"), 'section lines are skipped at load');
assert.equal(new Set(written).size, written.length, 'every key written once: ' + written.filter((k, i) => written.indexOf(k) !== i).join(', '));
console.log('PASS settings ini: ' + written.length + ' keys in ' + sections.length + ' sections, each written by SaveSettings and read back by LoadSettings');
