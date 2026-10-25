// Together: wiring and safety checks on the real sources.
const fs=require('node:fs'),assert=require('node:assert/strict');
const native=fs.readFileSync('src/Together.cpp','utf8'),main=fs.readFileSync('src/main.cpp','utf8'),page=fs.readFileSync('web/together.js','utf8');
const html=fs.readFileSync('web/index.html','utf8'),pack=fs.readFileSync('scripts/package.ps1','utf8');
// Events hand plain IDs to the game thread under a save epoch.
assert(native.includes('epoch.load() != boundary')&&native.includes('SKSE::GetTaskInterface()->AddTask'));
for(const e of ['TESDeathEvent','TESQuestStartStopEvent','TESContainerChangedEvent','TESActorLocationChangeEvent','LocationDiscovery::Event'])assert(native.includes('ProcessEvent(const RE::'+e),e);
// Read-only: no game state is changed.
assert(!/->(?:AddObjectToContainer|RemoveItem|SetActorValue|ModActorValue|EvaluatePackage|MoveTo|Disable|Enable)\(/.test(native));
// Co-save: saved, loaded, reverted, ready with the save.
for(const call of ['DovahHub::Together::Save(a_intfc)','DovahHub::Together::Load(a_intfc, version, length)','DovahHub::Together::Revert()','DovahHub::Together::SetReady(true)','DovahHub::Together::SetReady(false)','DovahHub::Together::Configure('])assert(main.includes(call),call);
assert(main.includes('"dovahhubGetTogether"'));
// Page: text only, never markup; the switch and its view exist and ship.
assert(!/innerHTML|insertAdjacentHTML/.test(page));
assert(html.includes('data-companion-view="together"')&&html.includes('id="companion-together"')&&html.includes('<script src="together.js"></script>'));
assert(pack.includes('together.js')&&pack.includes('together.css'));
console.log('PASS together source: game-thread events under an epoch, read-only, co-save wiring, text-only page, packaged');
