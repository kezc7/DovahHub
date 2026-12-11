// DHUB-220: DovahHub.dll's DovahDamage_RequestApi answers from kPostLoad, as DovahMenu_RequestApi and
// DovahHeraldry_RequestApi do, so a mod asking at kPostPostLoad finds the table without retrying. It still answers
// nullptr while Damage is off (the switch, or the old DovahDamage.dll loaded). Until Damage starts at kDataLoaded its
// data calls answer NotReady ("[]" or "" for the JSON ones), and a fight listener added then is kept.
const assert = require('node:assert/strict');
const crypto = require('node:crypto');
const fs = require('node:fs');
const read = f => fs.readFileSync(f, 'utf8').replace(/\r\n/g, '\n');
const api = read('src/features/damage/Api.cpp');
const feature = read('src/features/damage/Feature.cpp');
const host = read('src/FeatureHost.cpp');

// Serving is decided with the other features' APIs, at kPostLoad, from what runs this session.
const postLoad = host.slice(host.indexOf('void OnPostLoad()'), host.indexOf('g_read = true;'));
assert(postLoad.includes('g_running = Features::Decide('), 'OnPostLoad decides what runs');
assert(postLoad.indexOf('dovah::api::SetServing(g_running.damage);') > postLoad.indexOf('g_running = Features::Decide('),
       'then DovahDamage_RequestApi answers for Damage, or nullptr while it is off');
assert(postLoad.includes('DovahMenu::Feature::Decide(g_running.menu);'), 'as the list of mod menus does');

// The feature's start no longer turns serving on; it says the calls may now do their work.
assert(!feature.includes('SetServing('), 'Feature.cpp no longer decides serving');
assert(feature.includes('dovah::api::SetStarted();'), 'Start marks the data calls ready');

// RequestApi: nullptr unless serving.
assert(/const void\* Request\(std::uint32_t version\) noexcept\n    \{\n(?:\s*\/\/.*\n)*\s*if \(!g_serving\.load\(std::memory_order_acquire\)\) return nullptr;/.test(api),
       'Request answers nullptr while Damage is off');

// Every data call waits for the start, and for the game thread.
assert(api.includes('return g_started.load(std::memory_order_acquire) && OnGameThread();'), 'Ready: started, and on the game thread');
for (const [fn, answer] of [['GetTotals', 'Result::NotReady'], ['GetActor', 'Result::NotReady'], ['GetActorsJson', '"[]"'],
                            ['ResetAll', 'Result::NotReady'], ['GetSaveTotals', 'Result::NotReady'], ['GetSaveJson', '""'],
                            ['GetRacesJson', '"[]"']]) {
  const at = api.indexOf(' ' + fn + '(');
  assert(at > 0, fn + ' is there');
  const body = api.slice(at, api.indexOf('\n        }\n', at));
  assert(body.includes('if (!Ready()) return ' + answer + ';'), fn + ' answers ' + answer + ' before Damage starts');
}
// Listeners: game thread only, as the header says, and kept from before the start.
for (const fn of ['AddFightListener', 'RemoveFightListener']) {
  const at = api.indexOf('Result ' + fn + '(');
  const body = api.slice(at, api.indexOf('\n        }\n', at));
  assert(body.includes('if (!OnGameThread()) return Result::NotReady;') && !body.includes('Ready()'), fn + ' works before the start');
}

// Other mods pin the header by hash: unchanged.
const header = fs.readFileSync('src/api/DovahDamage_API.h', 'utf8').replace(/\r\n/g, '\n');
assert.equal(crypto.createHash('sha256').update(header).digest('hex'), '3372f581f633c24bc18e6c4f9d8d4b009a8d2fe284bfcf2977b9c1f274697dce',
             'DovahDamage_API.h unchanged');
console.log('damage-api-early-source: PASS');
