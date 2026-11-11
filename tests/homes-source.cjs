// Homes: wiring and safety checks on the real sources.
const fs=require('node:fs'),assert=require('node:assert/strict');
const native=fs.readFileSync('src/Homes.cpp','utf8'),header=fs.readFileSync('src/Homes.h','utf8'),main=require('./lib/source.cjs').readSource('src/main.cpp'),page=fs.readFileSync('web/homes.js','utf8');
const html=fs.readFileSync('web/index.html','utf8'),pack=fs.readFileSync('scripts/package.ps1','utf8');
// A home is a player-house location with corroborating ownership or registration; the hold is the LocTypeHold parent.
assert(native.includes('HasKeywordString("LocTypePlayerHouse")')&&native.includes('HasKeywordString("LocTypeHold")'));
assert(native.includes('owner == base')&&native.includes('data->interiorCells'));
// Bought houses belong to PlayerFaction; Hearthfire plots come from their own script.
assert(native.includes('RE::DEFAULT_OBJECT::kPlayerFaction')&&native.includes('"BYOHHouseBuildingScript"')&&native.includes('"houseOwned"')&&native.includes('"HouseLocations"'));
assert(native.includes('Within(house, plots, 2)'),'Hearthfire registration is limited to the plot and its immediate house child');
// A non-player faction is not enough on its own; custom homes need a bed as corroboration.
assert(native.includes('Storage::OwnershipReason(evidence)') && native.includes('evidence.confirmed = confirmed.contains(key);') && !native.includes('HasSleepFurniture'));
assert(native.includes('entry.second == "confirmed"'),'possible homes are not used as story facts');
// Only people you know: Family's roles, followers, or talked to you; capped per home.
assert(native.includes('helpers.known(actor)')&&native.includes('IsPlayerTeammate()')&&native.includes('list.size() >= 24'));
// Resident identity and role are separate, including for unloaded actor forms.
assert(native.includes('"refId", actor->GetFormID()')&&native.includes('"name", Name(actor)')&&native.includes('"role"'));
// Visits come from the game thread under a save epoch; the form map is read under its lock.
assert(native.includes('boundary != epoch.load()')&&native.includes('DovahHub::GameThread::Defer(')&&native.includes('RE::BSReadLockGuard guard{ mapLock }'));
assert(native.includes('visits.size() < 64')&&native.includes('Storage::kMaxCoSaveBytes'));
assert(header.includes('kVersion = 3')&&native.includes('hidden')&&header.includes('std::string Change'));
assert(native.includes('Storage::Decode')&&native.includes('existing state was preserved')&&!/visits\.clear\(\).*hidden\.clear\(\)/s.test(native.slice(native.indexOf('void Load('),native.indexOf('void Revert('))));
const storage=fs.readFileSync('src/HomesState.cpp','utf8'),storageHeader=fs.readFileSync('src/HomesState.h','utf8');
assert(storage.includes('duplicateKey')&&storage.includes('output = std::move(parsed)')&&storage.includes('text.size() > kMaxCoSaveBytes'));
assert(storageHeader.includes('kMaxHiddenHomes')&&storageHeader.includes('kMaxHomeKeyLength'));
assert(native.includes('GetDisplayFullName')&&native.includes('Unknown NPC'));
// Read-only.
assert(!/->(?:SetActorValue|ModActorValue|AddObjectToContainer|RemoveItem|EvaluatePackage|SetOwner|MoveTo)\(/.test(native));
for(const call of ['DovahHub::Homes::Save(a_intfc)','DovahHub::Homes::Load(a_intfc, version, length)','DovahHub::Homes::Revert()','DovahHub::Homes::SetReady(true)','DovahHub::Homes::Configure(','DovahHub::Family::Snapshot()'])assert(main.includes(call),call);
assert(main.includes('"dovahhubGetHomes"')&&main.includes('"dovahhubHomesAction"')&&main.includes('window.dovahhubSetHomes')&&page.includes('dovahhubHomesAction')&&page.includes('s_f5797032e35f')&&page.includes('Ownership to check')&&!/innerHTML|insertAdjacentHTML/.test(page));
assert(page.includes("el('b', '', person.name)")&&page.includes('ROLES[person.role]'),'resident name is rendered separately from relationship role');
assert(html.includes('data-route="homes"')&&html.includes('data-route-panel="homes"')&&html.includes('<script src="homes.js"></script>')&&pack.includes('homes.js')&&pack.includes('homes.css'));
// DHUB-59: a purchase shows only once the room loads, so the key, the home's own finished quest (the journal's
// rule) and a room seen as the player's while loaded also count; one log line per home when its verdict changes.
assert(native.includes('a_object.Is(RE::FormType::KeyMaster)') && native.includes('quest->IsCompleted() && Biography::JournalVisible(quest)'));
assert(native.includes('if (rooms.official && rooms.yoursLoaded && !key.empty() && !confirmed.contains(key)'), 'only an official room, seen loaded, is remembered');
assert(native.includes('if (!key.empty() && verdicts[key] != verdict)') && native.includes('logger::info("DovahHub: homes: {} ({}, {}) {}"'));
assert(/visits\[helpers\.key\(house\)\] = [\s\S]{0,200}RememberHere\(RE::PlayerCharacter::GetSingleton\(\)\);/.test(native), 'checked again on entering a home');
console.log('PASS homes source: owned player houses, hold, people you know only, game-thread epoch, form map under its lock, bounded co-save, read-only, page wiring, packaged');
