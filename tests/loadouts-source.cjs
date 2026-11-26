// DHUB-91/92/93: the loadouts' native side. The API appends SaveLoadout, EquipLoadout and GetLoadoutsJson behind
// 0.99.0 with the outfit calls' game-thread rule, and kMsgLoadoutChanged; equipping goes one step a frame through the
// pump (never AddTask) and is refused, not queued, when the game is busy; the record is saved, loaded and reverted; a
// key works in play only; a temporary loadout is put back on the sheathe; DovahWheel gets one "hub.loadout.<id>" slice
// per loadout, kept in step, with the right hand's DovahIcons id. tests/loadout-state.cpp covers the rules.
const fs = require('node:fs'), assert = require('node:assert/strict');
const read = (f) => require('./lib/source.cjs').readSource(f).replace(/\r\n/g, '\n');
const header = read('src/api/DovahHub_API.h'), host = read('src/ModuleHost.cpp'), main = read('src/main.cpp');
const inc = read('src/hub/Loadouts.inc');

const table = header.slice(header.indexOf('struct DovahHubApi1'), header.indexOf('    };', header.indexOf('struct DovahHubApi1')));
const calls = ['Result (*SaveLoadout)(const char* actorKey, const char* name, std::uint32_t* outLoadoutId);', 'Result (*EquipLoadout)(const char* actorKey, std::uint32_t loadoutId);',
  'const char* (*GetLoadoutsJson)(const char* actorKey);'];
let at = table.indexOf('const char* (*GetFamilyJson)();');
for (const call of calls) { const next = table.indexOf(call); assert(next > at, call + ' is appended in order'); at = next; }
assert(header.includes('inline constexpr std::uint32_t kHostWithLoadouts = 9900;') && header.includes('inline bool HasLoadouts(const DovahHubApi1* api)'), 'behind 0.99.0');
assert(header.includes('inline constexpr std::uint32_t kMsgLoadoutChanged = 0x44484207;'), 'kMsgLoadoutChanged is DHB 7');
for (const name of ['SaveLoadout', 'EquipLoadout', 'GetLoadoutsJson']) {
  assert(host.includes('g_api.' + name + ' = &Guarded<&Api' + name + '>::Call;') && host.includes('GameThreadOnly("' + name + '")'), name + ' is in the table, game thread only');
}

// Equipping: a step a frame on the pump; busy is refused with why; the outfit's message before the loadout's.
assert(!/AddTask|AddUITask/.test(inc), 'never AddTask');
assert(inc.includes('DovahHub::GameThread::After(DovahHub::GameThread::kFrame, [a_op]() { RunStep(a_op); });'), 'one step a frame');
assert(/if \(!plan\.busy\.empty\(\)\) \{[\s\S]{0,200}return DOVAHHUB_API::Result::Busy;/.test(inc), 'busy is refused, not queued');
assert(/void OutfitDone[\s\S]{0,300}PlayerOutfitEquipResultFrom\(a_ok, a_message, "loadout"\);[\s\S]{0,400}RunStep/.test(inc), 'the outfit goes on first and says so before the hands');
const finish = inc.slice(inc.indexOf('void Finish('), inc.indexOf('void OutfitDone('));
assert(finish.includes('Dispatch(*a_op);') && inc.includes('DOVAHHUB_API::kMsgLoadoutChanged'), 'kMsgLoadoutChanged when it finishes');

// An old equip or outfit callback cannot clear the new save's busy state or its queued restore.
assert(/void RunStep\(const std::shared_ptr<Operation>& a_op\)\s*\{\s*if \(a_op->epoch != epoch\.load\(\)\) return;/.test(inc), 'an old timer leaves the new loadout alone');
assert(/\[a_op\]\(bool a_ok, const std::string& a_message\) \{ OutfitDone\(a_op, a_ok, a_message\); \}/.test(inc) &&
  /void OutfitDone[^\n]*\n\s*\{\s*if \(a_op->epoch != epoch\.load\(\)\) return;/.test(inc), 'an outfit result resumes only the loadout that requested it');
assert(inc.includes('workingEpoch.load() == epoch.load()') &&
  /if \(operationEpoch != current\) \{\s*operationEpoch = current;\s*restore = \{\};/.test(inc), 'busy state and temporary restore belong to one save');

// The co-save record, its load (forms resolved) and revert.
assert(main.includes('LoadoutsImpl::Save(a_intfc);') && main.includes('LoadoutsImpl::Load(a_intfc, version, length);') && main.includes('LoadoutsImpl::Revert();'), 'saved, loaded and reverted');
assert(/ResolveFormID\(a_id, remapped\)[\s\S]{0,120}item\.unresolved = true;/.test(inc), 'a form from a missing plugin is kept, unresolved');

// Keys in play only; the temporary loadout on the sheathe.
assert(/else if \(!g_isOpen\) \{[\s\S]{0,400}GameIsPaused\(\)[\s\S]{0,200}DialogueMenu[\s\S]{0,200}LoadoutsImpl::OnKey\(scanCode\);/.test(main), 'a loadout key outside menus and dialogue');
assert(main.includes('LoadoutsImpl::Tick();'), 'the sheathe is watched on the wardrobe poll');
assert(/if \(drawn\) \{\s*restore\.sawDrawn = true;[\s\S]{0,120}if \(!restore\.sawDrawn\) return;/.test(inc), 'put back on the first sheathe after drawing');

// DovahWheel: one slice per loadout, kept in step.
assert(inc.includes('const auto id = "hub.loadout." + std::to_string(slice.id);') && inc.includes('wheel->UnregisterAction(it->second);') && inc.includes('wheel->SetActionText('), 'registered, renamed and removed in step');
assert(inc.includes('return "dovahicons:" + DovahHub::IconKey::VariantId(model->GetModel(), alts);'), 'the right hand\'s render');
assert((inc.match(/SyncWheel\(\);/g) || []).length >= 3, 'synced after changes, a load and a revert');
console.log('PASS loadouts: appended API behind 0.99.0, a step a frame on the pump, busy refused, outfit first, co-save, keys in play, the sheathe, DovahWheel slices');
