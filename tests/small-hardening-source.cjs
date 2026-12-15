// DHUB-282: small defensive changes, none with a known failure in play. Item 13 (DFC API v1 for Dismiss) waits for an
// answer and isn't here. Never Skyrim proof.
const assert = require('node:assert/strict');
const read = (f) => require('./lib/source.cjs').readSource(f).replace(/\r\n/g, '\n');

// E19: no base, not a summon.
assert(/bool IsSummonActor\(const RE::Actor\* actor, const RE::TESNPC\* base\)\s*\{\s*if \(!actor \|\| !base\) return false;/.test(read('src/hub/PeopleNearby.inc')), 'E19');
// D7: a preset keeps protected pieces by the flag, not by matching English text.
const outfits = read('src/PlayerOutfits.cpp');
assert(outfits.includes('const auto plan=MakePlan(preset.pieces,inventory.pieces,true);') && !outfits.includes('starts_with("Cannot remove protected")'), 'D7');
// C6: a module page file that can't be opened is left out with a line.
assert(/std::ifstream in\(a_file, std::ios::binary\);\s*if \(!in\) \{[^\n]*\n\s*logger::warn\([^\n]*couldn't be opened; left out[^\n]*\n\s*return false;/.test(read('src/ModuleHost.cpp')), 'C6');
// A22 and A23.
const core = read('src/hub/Core.inc');
assert(/const auto length = be\(i \+ 2, 2\);\s*if \(length < 2\) break;/.test(core), 'A22');
assert(core.includes('json["days"].is_number() && std::isfinite(json["days"].get<double>())) a_entry.days'), 'A23');
// E22: the DOM-ready setup skips a view gone by the next frame.
assert(/void OnDOMReady\(Host::View::ViewHandle view\)[\s\S]{0,200}GameThread::Defer\(\[view\]\(\) \{[\s\S]{0,300}if \(!g_viewApi \|\| !g_viewApi->IsValid\(view\)\) \{[\s\S]{0,120}return;\s*\}\s*const bool again/.test(read('src/hub/Gifts.inc')), 'E22');
// E16: the journey's level, discovery, soul and skill handlers keep nothing while a save is changing.
const journey = read('src/JourneyLog.cpp');
for (const event of ['LevelIncrease', 'LocationDiscovery', 'DragonSoulsGained', 'SkillIncrease']) {
  const body = journey.slice(journey.indexOf('JourneySink::ProcessEvent(const RE::' + event + '::Event*'));
  assert(body.slice(0, body.indexOf('AddJourneyEntry(')).includes('g_saveReady.load()'), 'E16 ' + event);
}
// A15: destroying the main Magelight view forgets its focus and callbacks.
assert(/a_view == g_view\) \{\s*g_api->DestroyView\(a_view\);\s*g_focused = false;[\s\S]{0,300}g_domReady = nullptr;\s*g_console = nullptr;/.test(read('src/host/MagelightView.cpp')), 'A15');
// A5: the self-test file's path and name are read under its lock.
const self = read('src/SelfTestHost.cpp');
assert(!/g_path\.string\(\)/.test(self) && /const std::lock_guard lock\(g_fileLock\);\s*file = g_fileName;/.test(self), 'A5');
// D13 and D18.
assert(read('src/hub/WardrobeCalls.inc').includes('if (a_why) *a_why = "Only followers and your spouse can be given your own pieces.";'), 'D13');
const loadouts = read('web/loadouts.js');
assert(loadouts.includes('draft.parts.map(function (p, i) {') && !loadouts.includes('draft.parts.indexOf(p)'), 'D18');
console.log('PASS small hardening: eleven defensive changes in place (F3 is tests/homes-state.cpp)');
