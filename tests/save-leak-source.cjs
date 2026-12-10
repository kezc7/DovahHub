// SAVE-LEAK ("I don't want stuff leaking through saves", from the 9 Nov playtest): nothing about one playthrough shows in another
// save or a new game. Every co-save record is cleared on Revert; the page forgets the last save's views on a
// new game as on a load; the player's card picture is named per playthrough; the last logged home verdicts
// and the player's last outfit change are cleared with their save.
const fs = require('node:fs'), assert = require('node:assert/strict');
// LF throughout: body() ends a function at "\n    }\n", which a CRLF checkout never has (it read to the file's end)
const main = require('./lib/source.cjs').readSource('src/main.cpp').replace(/\r\n/g, '\n'), story = fs.readFileSync('web/story.js', 'utf8');
const homes = fs.readFileSync('src/Homes.cpp', 'utf8'), outfits = fs.readFileSync('src/PlayerOutfits.cpp', 'utf8');
const scrap = fs.readFileSync('src/Scrapbook.cpp', 'utf8'), page = fs.readFileSync('web/index.html', 'utf8');
const body = (src, head) => { const a = src.indexOf(head); assert(a >= 0, head); return src.slice(a, src.indexOf('\n    }\n', a)); };
// Every record the save writes has its Revert.
const save = body(main, 'void OnCosaveSave(SKSE::SerializationInterface* a_intfc)');
// DHUB-192: the steps of each phase are in hub/Lifecycle.inc, a section per phase.
const life = fs.readFileSync('src/hub/Lifecycle.inc', 'utf8').replace(/\r\n/g, '\n');
const section = (from, to) => { const a = life.indexOf(from), b = life.indexOf(to, a); assert(a >= 0 && b > a, from); return life.slice(a, b); };
const preLoad = section('// Before a load (kPreLoadGame).', '// The co-save revert');
const revert = section('// The co-save revert', '// After a load (kPostLoadGame).');
const postLoad = section('// After a load (kPostLoadGame).', '// A new game (kNewGame).');
const newGame = section('// A new game (kNewGame).', 'logger::info("DovahHub: save lifecycle:');
assert(body(main, 'void OnCosaveRevert(SKSE::SerializationInterface*)').includes('RunSavePhase(DovahHub::SaveLifecycle::Phase::Revert);'), 'the revert runs its phase');
const pairs = { 'SaveBestiary(': 'g_bestiary.clear();', 'SaveJourney(': 'g_journey.clear();', 'SaveModuleLibrary(': 'g_moduleLibrary.clear();',
  'SaveEncounters(': 'g_encounters.clear();', 'SaveSeenPeople(': 'g_seenPeople.clear();', 'Family::Save(': 'Family::Revert();',
  'PlayerOutfits::Save(': 'PlayerOutfits::Revert();', 'Biography::Save(': 'Biography::Revert();', 'Together::Save(': 'Together::Revert();',
  'Scrapbook::Save(': 'Scrapbook::Revert();', 'Talk::Save(': 'Talk::Revert();', 'Homes::Save(': 'Homes::Revert();', 'LoadoutsImpl::Save(': 'LoadoutsImpl::Revert();', 'LedgerImpl::Save(': 'LedgerImpl::Revert();', 'AtlasImpl::Save(': 'AtlasImpl::Revert();', 'SaveTrack(': 'RevertTrack();',
  'FeatureHost::Save(': 'FeatureHost::Revert();',  // DHUB-213: the Damage feature's HIST, saved and emptied whether Damage runs or not
  'kChoicesRecord': 'g_saveRanks.clear();' };
for (const [written, cleared] of Object.entries(pairs)) {
  assert(save.includes(written), 'saved: ' + written);
  assert(revert.includes(cleared), written + ' is cleared on Revert by ' + cleared);
}
assert.equal((save.match(/Save\w*\(a_intfc\)|::Save\(a_intfc\)/g) || []).length, Object.keys(pairs).length - 1, 'a new record needs its line here and in Revert');
// DHUB-153: the page caches ClearCharacterFileState empties are the game thread's; the revert (which SKSE may run on
// another thread) leaves them to kPreLoadGame, kPostLoadGame and kNewGame, which clear them on the game thread.
assert(!revert.includes('ClearCharacterFileState();'));
for (const [message, steps] of [['kPreLoadGame', preLoad], ['kPostLoadGame', postLoad], ['kNewGame', newGame]]) {
  assert(steps.includes('ClearCharacterFileState();'), message + ' clears the page caches');
}
// The page forgets the last save on a load and on a new game.
assert(preLoad.includes('TellPageSaveChanging();') && newGame.includes('TellPageSaveChanging();'), 'both clear the page');
assert(newGame.includes('ClearCharacterFileState();') && newGame.includes('++g_characterGeneration;'));
assert(/window\.dovahhubSaveChanging = function \(epoch\) \{[\s\S]{0,700}dovahhubTogetherReset[\s\S]{0,400}dovahhubStoryClosed/.test(page), 'the page drops its per-save views');
// The card picture is this playthrough's.
assert(!main.includes('"card-player.png"') && !story.includes('card-player.png'), 'no shared card picture');
assert(main.includes('return "card-" + DovahHub::Scrapbook::PlaythroughToken() + ".png";'));
assert(scrap.includes('std::string PlaythroughToken()') && /void Revert\(\)[\s\S]{0,200}token\.clear\(\);/.test(scrap), 'the token goes with its save');
assert(story.includes("/^portraits\\/card-[0-9a-f]{16}\\.png$/.test(state.cardPicture)"), 'the cover shows only the picture native names');
// State that belonged to the last save.
assert(/void Revert\(\)[\s\S]{0,400}verdicts\.clear\(\);/.test(homes), 'home verdicts');
assert(outfits.includes('state={};lastWorn={};'), 'the player\'s last outfit change');
console.log('PASS save leak: every co-save record reverted, the page reset on load and new game, card picture per playthrough, last verdicts and outfit change cleared');
