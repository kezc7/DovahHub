// DHUB-72: the Bestiary reads DovahDamage's per-race records. The header is DovahDamage's own, copied from its commit
// cf28cad (0.4.8-beta), unchanged; the records are read only through its v2 request (0.4.5 and later), only on the
// game thread, and matched to entries by the race's name as the game gives it (src/BestiaryRaces.h).
const fs = require('node:fs'), crypto = require('node:crypto'), assert = require('node:assert/strict');
const read = (f) => require('./lib/source.cjs').readSource(f).replace(/\r\n/g, '\n');
const main = read('src/main.cpp'), page = require('./lib/source.cjs').readPage().replace(/\r\n/g, '\n');  // DHUB-195
// DHUB-213 (merge cut 1): Damage is built into DovahHub. The header is now DovahHub's own copy, the one consumers pin:
// cf28cad's, plus RequestApi asking DovahHub.dll after DovahDamage.dll (MERGE-DESIGN.md cut 0a). The Bestiary asks the
// feature in-process while it runs, and the old DLL's export otherwise (FeatureHost::DamageApi2).
const header = read('src/api/DovahDamage_API.h');
assert.equal(crypto.createHash('sha256').update(header).digest('hex'), '3372f581f633c24bc18e6c4f9d8d4b009a8d2fe284bfcf2977b9c1f274697dce', 'DovahDamage_API.h is DHUB-213\'s, unchanged');
assert(header.includes('for (const wchar_t* name : { L"DovahDamage.dll", L"DovahHub.dll" }) {'), 'the old DLL first, then DovahHub.dll');
assert(main.includes('if (!api) api = DovahHub::FeatureHost::DamageApi2();'), 'the v2 table: the built-in feature, or DovahDamage 0.4.5 or later');
const host = read('src/FeatureHost.cpp');
assert(host.includes('if (DamageRunning()) return static_cast<const DOVAHDAMAGE_API::DovahDamageApi2*>(dovah::api::Request(DOVAHDAMAGE_API::kApiVersion2));') &&
  host.includes('return DOVAHDAMAGE_API::RequestApi2();'), 'in-process while Damage runs, the old DLL otherwise');
assert(main.includes('if (!api || !api->GetRacesJson || !DovahGameThread::IsGameThread()) return {};'), 'game thread only; nothing without DovahDamage');
assert(main.includes('auto* race = RE::TESForm::LookupByID<RE::TESRace>(a_formId);'), 'named as the game names the race');
assert(main.includes('if (const auto it = damage.find(entry.race); it != damage.end()) {'), 'an entry gets its race\'s record, or nothing');
assert(page.includes('<div id="bestiary-damage" hidden>') && page.includes('block.hidden = !damage;'), 'the block is hidden without a record');
console.log('PASS bestiary damage: DovahHub\'s DovahDamage header, the built-in feature\'s v2 races on the game thread, matched by race name, hidden without');
