// DHUB-49 fix C: DovahHub.ini [Preview] LiveBodyPreviews (1 by default) turns off every copy of a live
// actor's 3D: a full body shows the head instead and the loaded-head fallback isn't made. The setting is
// logged at startup, so a split-test session shows which way it ran.
const fs = require('node:fs'), assert = require('node:assert/strict');
const main = require('./lib/source.cjs').readSource('src/main.cpp');
assert(main.includes('bool liveBodyPreviews = true;') && main.includes('std::atomic_bool g_liveBodyPreviews{ true };'), 'on by default');
assert(/key == "LiveBodyPreviews"\) \{\s*if \(value == "true" \|\| value == "1" \|\| value == "false" \|\| value == "0"\)/.test(main), 'read from the ini, 1/0 or true/false');
assert(main.includes('<< "LiveBodyPreviews=" << (g_settings.liveBodyPreviews ? "1" : "0")'), 'written back, so saving settings keeps it');
assert(main.includes('logger::info("DovahHub: live body previews {} (DovahHub.ini [Preview] LiveBodyPreviews={})"'), 'logged at startup');
assert(/if \(!\(fullBody && g_liveBodyPreviews\.load\(\) && LoadPersonBody\(formId\)\)\) \{\s*LoadPersonHead\(formId\);/.test(main), 'no body copy when off; the head instead');
// Every caller (People's body view, and from 0.97.7 a module's preview of an actor) checks the switch first.
assert.equal((main.match(/\bLoadPersonBody\(formId\)/g) || []).length, 2, 'two callers');
assert.equal((main.match(/g_liveBodyPreviews\.load\(\) && LoadPersonBody\(formId\)/g) || []).length, 2, 'every caller checks the switch');
assert(main.includes('live body previews are off (LiveBodyPreviews=0); showing the head'));
const head = main.slice(main.indexOf('    RE::NiPointer<RE::NiNode> LoadLivePersonHead('), main.indexOf('    bool PlayerOutfitInventoryBusy();'));
assert(head.indexOf('if (!g_liveBodyPreviews.load())') < head.indexOf('live->Clone()'), 'no loaded-head copy when off');
// Those are the only copies of live 3D; the others clone model files.
assert.equal((main.match(/live->Clone\(\)/g) || []).length, 2, 'every live copy is behind the switch');
console.log('PASS live body previews: LiveBodyPreviews=0 makes no live 3D copies; on by default and logged at startup');
