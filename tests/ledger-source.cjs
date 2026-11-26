// DHUB-104/105: the Ledger's native side. The sink only records the gold change, the game time and the open-menu flags
// into a lock-guarded ring; classifying and merging happen in the drain on the game thread (the wardrobe poll, never
// AddTask); the record is saved (rolled up first), loaded and reverted; a load starts a new session; Your Story hears the
// moments. tests/ledger-state.cpp covers the rules; tests/ledger-browser-check.js the page.
const assert = require('node:assert/strict');
const read = (f) => require('./lib/source.cjs').readSource(f).replace(/\r\n/g, '\n');
const main = read('src/main.cpp'), inc = read('src/LedgerImpl.cpp');  // DHUB-195

const sink = inc.slice(inc.indexOf('class Sink final'), inc.indexOf('void Register()'));
assert(/const std::lock_guard lock\{ ringMutex \};[\s\S]{0,200}ring\.push_back\(raw\);/.test(sink), 'the sink appends to the ring under its lock');
assert(!/Add\(state|Classify\(|GetInventory|RunScript|state\./.test(sink), 'and does nothing more: no classifying, no inventory, no page');
assert(/kRingSize[\s\S]{0,80}pop_front\(\)/.test(sink), 'the ring is bounded');
assert(!/AddTask|AddUITask/.test(inc), 'never AddTask');
assert(main.includes('LedgerImpl::Tick();') && /void Tick\(\)[\s\S]{0,500}Drain\(\);/.test(inc), 'drained on the wardrobe poll, on the game thread');
assert(main.includes('LedgerImpl::Register();'), 'the sink is registered');
assert(main.includes('LedgerImpl::Save(a_intfc);') && main.includes('LedgerImpl::Load(a_intfc, version, length);') && main.includes('LedgerImpl::Revert();'), 'saved, loaded and reverted');
assert(/void Save\([\s\S]{0,300}RollUp\(state, calendar->GetDaysPassed\(\)\);[\s\S]{0,100}Encode\(state\)/.test(inc), 'old entries roll up at save');
assert(/void AfterLoad\(\)[\s\S]{0,200}\+\+state\.session;/.test(inc) && main.includes('LedgerImpl::AfterLoad();'), 'each load is a new session');
assert(/ring\.clear\(\);\s*\/\/ loading moves gold about/.test(inc), 'gold moved by a load is not spending');
assert(/TellStory[\s\S]{0,600}ReadModuleMoment\("ledger"/.test(inc), 'Your Story hears the ledger\'s moments');
assert(main.includes('{ "dovahhubLedgerGet", OnWebLedgerGet }') && main.includes('{ "dovahhubLedgerChange", OnWebLedgerChange }'), 'the page asks and changes settings');
// DHUB-107: a run from going into a dungeon's interior to coming out to any exterior; Assets ask "ledger" sections.
assert(/void Tick\(\)[\s\S]{0,700}WatchRuns\(player\);/.test(inc) && /HasKeywordString\("LocTypeDungeon"\) \|\| a_location->HasKeywordString\("LocTypeClearable"\)/.test(inc), 'a run: into a dungeon interior');
assert(/if \(!cell->IsExteriorCell\(\) && IsDungeon\(location\) && !state\.inRun\)[\s\S]{0,400}\} else if \(cell->IsExteriorCell\(\) && state\.inRun\)/.test(inc), 'out to any exterior');
assert(/module\.sections\.find\("ledger"\)/.test(inc) && inc.includes('out["netWorth"] = worth;'), 'Assets: "ledger" rows from other mods count in the net worth');
// DHUB-111: a run under way survives a load; its location comes back from its saved key, so 'cleared' still counts.
assert(inc.includes('state.open.locationKey = location ? FormKey(location) : std::string();') && /if \(!runLocation && !state\.open\.locationKey\.empty\(\)\)[\s\S]{0,160}As<RE::BGSLocation>\(\)/.test(inc), 'a run under way survives a load, with its location');
console.log('PASS ledger: the sink only records, drained on the game thread, rolled up at save, a session per load, Your Story moments');
