// DHUB-192: every step DovahHub takes when a save changes is in hub/Lifecycle.inc, and every part with save state has its
// revert there. A new co-save record, or a new part with a Revert(), fails this test until its step is added.
const assert = require('node:assert');
const fs = require('node:fs');
const read = file => fs.readFileSync(file, 'utf8').replace(/\r\n/g, '\n');

const life = read('src/hub/Lifecycle.inc');
const main = read('src/main.cpp');
const cosave = read('src/hub/CoSave.inc');

// The handlers hold no lists of their own.
const caseBody = name => (main.match(new RegExp('case SKSE::MessagingInterface::' + name + ':([\\s\\S]*?)break;')) || [])[1] || '';
assert(/^\s*RunSavePhase\(DovahHub::SaveLifecycle::Phase::PreLoad\);[^\n]*\s*$/.test(caseBody('kPreLoadGame')), 'before a load: only the phase');
assert(/^\s*\/\/[^\n]*\n\s*g_saveReady = message->data != nullptr && message->dataLen == sizeof\(bool\);\s*RunSavePhase\(DovahHub::SaveLifecycle::Phase::PostLoad\);[^\n]*\s*$/.test(caseBody('kPostLoadGame')), 'after a load: the result, then the phase');
assert(/^\s*RunSavePhase\(DovahHub::SaveLifecycle::Phase::NewGame\);[^\n]*\s*$/.test(caseBody('kNewGame')), 'a new game: only the phase');
const revert = cosave.match(/void OnCosaveRevert\(SKSE::SerializationInterface\*\)\s*\{([\s\S]*?)\n    \}/)[1];
assert(/RunSavePhase\(DovahHub::SaveLifecycle::Phase::Revert\);/.test(revert) && !/clear\(\)|Revert\(\)/.test(revert), 'the revert: only the phase');
assert(/RegisterSaveLifecycle\(\);[^\n]*\n\s*CarryOverFromWayframe\(\);/.test(main), 'the steps are added at plugin load, before any save message');

// Only the lifecycle moves the save epoch, and it is the registry's.
for (const file of fs.readdirSync('src', { recursive: true })) {
  if (!/\.(cpp|h|inc)$/.test(file) || /Lifecycle\.inc$/.test(file)) continue;
  assert(!/\+\+g_characterGeneration|g_characterGeneration\+\+/.test(read('src/' + file)), file + ' moves the save epoch outside the lifecycle');
}
assert(read('src/hub/Common.inc').includes('std::atomic<std::uint64_t>& g_characterGeneration = DovahHub::SaveLifecycle::Lifecycle().Epoch();'), 'the epoch is the registry\'s');
for (const phase of ['PreLoad', 'Revert', 'NewGame']) {
  assert(new RegExp('add\\("save", "save epoch moved on", Phase::' + phase + ',').test(life), phase + ' moves the epoch on');
}

// Every part with a Revert() reverts in the lifecycle.
for (const file of fs.readdirSync('src').filter(f => /\.h$/.test(f))) {
  const text = read('src/' + file);
  if (!/\bvoid Revert\(/.test(text)) continue;
  const ns = (text.match(/namespace DovahHub::(\w+)/) || [])[1];
  assert(ns, file + ' has a Revert() outside a DovahHub namespace');
  // DHUB-195: a part that moved out under its old name (AtlasImpl) is reached through main.cpp's alias.
  assert(new RegExp('Phase::Revert, \\d+, \\[\\]\\(\\) \\{ (?:DovahHub::)?' + ns + '::Revert\\(\\); \\}').test(life), ns + '::Revert() is not in the lifecycle');
}
for (const m of read('src/hub/Common.inc').matchAll(/namespace (\w+Impl)\s*\{([^}]*)\}/g)) {
  if (!/\bvoid Revert\(\)/.test(m[2])) continue;
  assert(new RegExp('Phase::Revert, \\d+, \\[\\]\\(\\) \\{ ' + m[1] + '::Revert\\(\\); \\}').test(life), m[1] + '::Revert() is not in the lifecycle');
}

// Every co-save record the load reads is emptied by a revert step.
const emptiedBy = {
  'kChoicesRecord': 'g_saveRanks.clear();',
  'kBestiaryRecord': 'g_bestiary.clear();',
  'kBestiaryKeysRecord': 'g_bestiary.clear();',
  'kJourneyRecord': 'g_journey.clear();',
  'kModuleLibraryRecord': 'g_moduleLibrary.clear();',
  'kEncounterRecord': 'g_encounters.clear();',
  'kSeenRecord': 'g_seenPeople.clear();',
  'kTrackRecord': 'RevertTrack();',
  'DovahHub::Biography::kRecord': 'DovahHub::Biography::Revert();',
  'DovahHub::Family::kRecord': 'DovahHub::Family::Revert();',
  'DovahHub::Homes::kRecord': 'DovahHub::Homes::Revert();',
  'DovahHub::PlayerOutfits::kRecord': 'DovahHub::PlayerOutfits::Revert();',
  'DovahHub::Scrapbook::kRecord': 'DovahHub::Scrapbook::Revert();',
  'DovahHub::Talk::kRecord': 'DovahHub::Talk::Revert();',
  'DovahHub::Together::kRecord': 'DovahHub::Together::Revert();',
};
const load = cosave.match(/void OnCosaveLoad\(SKSE::SerializationInterface\* a_intfc\)([\s\S]*?)\n    \}\n/)[1];
const types = [...load.matchAll(/type == ([A-Za-z_:]+)/g)].map(m => m[1]);
assert(types.length >= 15, 'the load reads its records by type');
for (const type of types) {
  assert(emptiedBy[type], type + ' is loaded but no revert step is known for it: add one to hub/Lifecycle.inc and here');
  const revertSteps = life.split('// After a load')[0].split('// The co-save revert')[1];
  assert(revertSteps.includes(emptiedBy[type]), type + ' is not emptied in the revert');
}

// The page gets the same epoch.
assert(read('src/hub/PageCalls.inc').includes('EmitToPage("dovahhubSaveChanging", { g_characterGeneration.load() });'), 'the page is told the epoch');
const page = read('web/index.html');
assert(/window\.dovahhubSaveChanging = function \(epoch\) \{\s*window\.dovahhubSaveEpoch = typeof epoch === 'number' && isFinite\(epoch\) \? epoch : window\.dovahhubSaveEpoch \+ 1;/.test(page), 'the page keeps the epoch');
assert(/forSave: function \(fn\) \{\s*const epoch = window\.dovahhubSaveEpoch;\s*return function \(\) \{ if \(window\.dovahhubSaveEpoch === epoch\) return fn\.apply\(this, arguments\); \};/.test(page), 'forSave drops a callback from the last save');
assert(/changing\.apply\(this, args\)/.test(read('web/heraldry.js')), 'heraldry passes the epoch on');

console.log('PASS save lifecycle source: every phase from one table, every record and Revert() covered, one epoch in C++ and on the page');

// DHUB-262: a self-test that is on ends at a load or a new game (not at Revert, which can run off the game thread), and
// its ticker can't outlive its run: each timer cancels only its own id, a new run cancels the last one's, and a Tick
// posted before the end does nothing.
{
  assert(life.includes('add("self-test", "a run that is on aborted", Phase::PreLoad, 25, []() { DovahHub::SelfTestHost::Abort("a save is loading"); });'), 'aborted before a load');
  assert(life.includes('add("self-test", "a run that is on aborted", Phase::NewGame, 7, []() { DovahHub::SelfTestHost::Abort("a new game starts"); });'), 'aborted at a new game');
  assert(!/Phase::Revert, \d+, \[\]\(\) \{ DovahHub::SelfTestHost::Abort/.test(life), 'not at Revert');
  const host = read('src/SelfTestHost.cpp');
  assert(/void Abort\(std::string_view a_why\)\s*\{\s*if \(!g_ticking\.exchange\(false\)\) return;[\s\S]{0,200}Emit\(g_runner\.Abort\(a_why, Now\(\)\)\);\s*EndRun\(\);/.test(host), 'Abort ends the run once');
  assert(/void Tick\(\)\s*\{\s*if \(!g_ticking\.load\(\)\) return;/.test(host), 'a late Tick does nothing');
  const ticker = host.slice(host.indexOf('void StartTicker()'), host.indexOf('DovahHub::Timer::LogName("the self-test ticker")'));
  assert(ticker.includes('if (const auto last = ticker.exchange(0)) DovahHub::Timer::Shared().Cancel(last);') && ticker.includes('DovahHub::Timer::Shared().Cancel(own->load());') &&
    !ticker.includes('Cancel(ticker.load())'), 'each ticker cancels its own id');
  console.log('PASS save lifecycle: a self-test ends at a load or new game, and its ticker with it');
}
