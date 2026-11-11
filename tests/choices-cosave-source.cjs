// DHUB-40: a save whose choices can't be encoded writes the last good record again, and an encode
// failure, an OpenRecord failure and a write failure each log their own line.
const fs = require('node:fs');
const assert = require('node:assert/strict');
const main = require('./lib/source.cjs').readSource('src/main.cpp');
const save = main.slice(main.indexOf('    void OnCosaveSave('), main.indexOf('    void OnCosaveLoad('));
const load = main.slice(main.indexOf('    void OnCosaveLoad('), main.indexOf('    void OnCosaveRevert('));
const revert = (() => { const at = main.indexOf('    void OnCosaveRevert('); return main.slice(at, main.indexOf('    void ', at + 10)); })();
assert(save.includes('DovahHub::CharacterChoices::RecordToWrite({ g_saveWardrobe, g_saveRanks }, g_lastGoodChoices)'));
for (const line of ['could not be encoded and this save has no earlier choices; none written',
                    'could not be encoded; the last good choices were written again',
                    'character choices record could not be opened in the co-save',
                    'character choices could not be written to the co-save'])
  assert.equal(save.split(line).length, 2, 'one log line: ' + line);
assert(load.includes('g_lastGoodChoices = std::move(text);'), 'a loaded record is the last good one');
assert(revert.includes('g_lastGoodChoices.clear();'), 'another save never inherits it');
console.log('PASS DHUB-40: choices that fail to encode keep the last good record; failures log apart');
