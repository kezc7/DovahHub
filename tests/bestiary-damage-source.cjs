// DHUB-72: the Bestiary reads DovahDamage's per-race records. The header is DovahDamage's own, copied from its commit
// cf28cad (0.4.8-beta), unchanged; the records are read only through its v2 request (0.4.5 and later), only on the
// game thread, and matched to entries by the race's name as the game gives it (src/BestiaryRaces.h).
const fs = require('node:fs'), crypto = require('node:crypto'), assert = require('node:assert/strict');
const read = (f) => require('./lib/source.cjs').readSource(f).replace(/\r\n/g, '\n');
const main = read('src/main.cpp'), page = require('./lib/source.cjs').readPage().replace(/\r\n/g, '\n');  // DHUB-195
const header = read('src/api/DovahDamage_API.h');
assert.equal(crypto.createHash('sha256').update(header).digest('hex'), '21ce781d0875325b0078a0e83ff03a0ce44dca5994340609e91a5d00d1b52b08', 'DovahDamage_API.h is DovahDamage cf28cad\'s, unchanged');
assert(main.includes('if (!api) api = DOVAHDAMAGE_API::RequestApi2();'), 'the v2 table: DovahDamage 0.4.5 or later');
assert(main.includes('if (!api || !api->GetRacesJson || !DovahGameThread::IsGameThread()) return {};'), 'game thread only; nothing without DovahDamage');
assert(main.includes('auto* race = RE::TESForm::LookupByID<RE::TESRace>(a_formId);'), 'named as the game names the race');
assert(main.includes('if (const auto it = damage.find(entry.race); it != damage.end()) {'), 'an entry gets its race\'s record, or nothing');
assert(page.includes('<div id="bestiary-damage" hidden>') && page.includes('block.hidden = !damage;'), 'the block is hidden without a record');
console.log('PASS bestiary damage: DovahDamage cf28cad\'s header, its v2 races on the game thread, matched by race name, hidden without');
