// Together: wiring and safety checks on the real sources.
const fs=require('node:fs'),assert=require('node:assert/strict');
const native=fs.readFileSync('src/Together.cpp','utf8'),main=require('./lib/source.cjs').readSource('src/main.cpp'),page=fs.readFileSync('web/together.js','utf8');
const html=fs.readFileSync('web/index.html','utf8'),pack=fs.readFileSync('scripts/package.ps1','utf8');
// Events hand plain IDs to the game thread under a save epoch.
assert(native.includes('epoch.load() != boundary')&&native.includes('DovahHub::GameThread::Defer('));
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
// One rule for a real quest (DHUB-55): Together asks Your Story's journal check, defined once, and keeps
// no list of its own; old scene-quest moments are cleared when the save is ready, with a log line.
const bio=fs.readFileSync('src/Biography.cpp','utf8'),bioH=fs.readFileSync('src/Biography.h','utf8');
assert(bioH.includes('bool JournalVisible(RE::TESQuest* quest);'));
assert.equal((bio.match(/bool JournalVisible\(RE::TESQuest\* quest\) \{/g)||[]).length,1);
assert(/IsCompleted\(\) \|\| !Biography::JournalVisible\(quest\)\) return;/.test(native));
assert(/DropBackgroundQuests\(\)[\s\S]*Biography::JournalVisible\(quest\)[\s\S]*store\.DropQuests\(background\)/.test(native));
assert(native.includes('if (ready.load()) { DropBackgroundQuests(); Tick(); }'));
assert(native.includes('Together checked {} finished quests'));
assert(!/Scripted Scene/i.test(native+bio));
console.log('PASS together source: one real-quest rule shared with Your Story, old scene quests cleared, game-thread events under an epoch, read-only, co-save wiring, text-only page, packaged');
// DHUB-258: the party is who Companions lists (InPlayerParty: DFC's verdict, or the follower faction and the teammate
// flag), not the teammate flag alone.
{
  const party=native.slice(native.indexOf('std::map<std::string, std::string> Party()'),native.indexOf('Now Tick()'));
  assert(party.includes('(helpers.party ? helpers.party(actor) : actor->IsPlayerTeammate())')&&!/&& actor->IsPlayerTeammate\(\) &&/.test(party),'Together counts the party Companions lists');
  assert(fs.readFileSync('src/Together.h','utf8').includes('std::function<bool(RE::Actor*)> party;'));
  const configure=main.slice(main.indexOf('DovahHub::Together::Configure('),main.indexOf('DovahHub::Scrapbook::Configure('));
  assert(configure.includes('[](RE::Actor* actor) { return InPlayerParty(actor); }'),'main gives Together InPlayerParty');
  console.log('PASS together source: the party is the one Companions lists');
}
