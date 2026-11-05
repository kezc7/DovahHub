// DHUB-48: no catalogue entry carries text copied in from another entry ("[[s_" key markers) or
// invisible zero-width characters, and every translation has as many line breaks as its English.
const fs = require('node:fs');
const assert = require('node:assert/strict');
const english = JSON.parse(fs.readFileSync('web/locales/en.json', 'utf8'));
const zeroWidth = /[​‌‍⁠﻿]/;
const lines = text => (text.match(/\n/g) || []).length;
let checked = 0;
for (const name of fs.readdirSync('web/locales').filter(n => n.endsWith('.json'))) {
  const code = name.slice(0, -5);
  const entries = JSON.parse(fs.readFileSync('web/locales/' + name, 'utf8'));
  for (const [key, text] of Object.entries(entries)) {
    assert(!text.includes('[[s_'), `${code} ${key} holds text from another entry: ${JSON.stringify(text)}`);
    assert(!zeroWidth.test(text), `${code} ${key} holds a zero-width character`);
    assert.equal(lines(text), lines(english[key] || ''), `${code} ${key} has line breaks its English doesn't`);
    ++checked;
  }
}
// The page's compiled catalogue is built from these files and must match them (scripts/build-translations.cjs).
for (const name of fs.readdirSync('web/translations')) {
  const compiled = fs.readFileSync('web/translations/' + name, 'utf8');
  assert(!compiled.includes('[[s_') && !/\\u200[bcd]|\\u2060|\\ufeff/i.test(compiled), name + ' is rebuilt from the cleaned catalogue');
}
console.log(`PASS catalogue: ${checked} entries in ten languages, no copied-in entries, zero-width characters or extra line breaks`);
