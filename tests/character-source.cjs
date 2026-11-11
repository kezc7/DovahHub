const fs = require('node:fs');
const assert = require('node:assert/strict');
const native = require('./lib/source.cjs').readSource('src/main.cpp');
const html = fs.readFileSync('web/index.html', 'utf8');
assert(native.includes('AllMakerPowerOf'));
for (const name of ['Beast', 'Earth', 'Sun', 'Tree', 'Water', 'Wind']) assert(native.includes('"' + name + '"'));
assert(native.includes('allMakerPowers') && native.includes('allMakerActive') && native.includes('AppendStringArray(script, visitor.allMakerActive)'));
assert(html.includes('character-allmaker') && html.includes('All-Maker Powers') && html.includes('Active') && html.includes('Known'));
console.log('PASS character source: All-Maker powers are detected by record names and shown separately from ordinary standing stones');
