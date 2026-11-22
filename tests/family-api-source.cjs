// DHUB-79: the Family API for modules. GetFamilyJson is appended to the table behind 0.98.3 with GetOutfitsJson's
// game-thread rules; kMsgFamilyChanged goes out when what it gives changes (an edit, a newly read spouse or child, a
// load), always after Family's lock is released, so a module that reads the family as soon as it hears can't deadlock.
// tests/family-state.cpp checks the JSON and the change signature.
const fs = require('node:fs'), assert = require('node:assert/strict');
const read = (f) => require('./lib/source.cjs').readSource(f).replace(/\r\n/g, '\n');
const header = read('src/api/DovahHub_API.h'), host = read('src/ModuleHost.cpp'), family = read('src/Family.cpp'), main = read('src/main.cpp');

// The header: appended after the last call, behind 0.98.3; the message after kMsgStoryEvent.
const table = header.slice(header.indexOf('struct DovahHubApi1'), header.indexOf('    };', header.indexOf('struct DovahHubApi1')));
assert(table.indexOf('const char* (*GetFamilyJson)();') > table.indexOf('(*FinishSelfTest)('), 'GetFamilyJson is appended after FinishSelfTest');
// Re-pinned for 0.99.0 (DHUB-91): later calls are appended after it, never before.
assert(table.indexOf('const char* (*GetFamilyJson)();') < table.indexOf('(*SaveLoadout)('), 'and the 0.99.0 calls come after it');
assert(header.includes('kHostWithFamily = 9803;') && /inline bool HasFamily\(const DovahHubApi1\* api\)\s*\{\s*return api && api->hostVersionNumber >= kHostWithFamily && api->GetFamilyJson;/.test(header));
assert(header.includes('inline constexpr std::uint32_t kMsgFamilyChanged = 0x44484206;'));
assert(header.indexOf('kMsgFamilyChanged = 0x44484206') > header.indexOf('kMsgStoryEvent = 0x44484205'));

// The table, with GetOutfitsJson's rules.
assert(host.includes('g_api.GetFamilyJson = &Guarded<&ApiGetFamilyJson>::Call;'));
assert(/const char\* ApiGetFamilyJson\(\)\s*\{\s*if \(!GameThreadOnly\("GetFamilyJson"\)\) \{\s*return R"\(\{"error":"called off the game thread"\}\)";/.test(host), 'off the game thread');
assert(family.includes('return R"({"error":"no save loaded"})";'), 'before a save');
assert(family.includes('out.key=DovahHub::ApiKey(DovahHub::Core::ActorKey(id));'), 'keys in the API\'s "Plugin.esp|0x1234" form');

// Messages: never under Family's lock.
assert(/found=FamilyChangedLocked\(\);[\s\S]*?\n        \}\n        if \(found\) TellModules\("found"\);/.test(family), 'a newly read member is told after the lock');
assert(/auto result=ChangeLocked\(payload\);[\s\S]{0,200}changed=FamilyChangedLocked\(\);\s*\}\s*if \(changed\) TellModules\("edit"\);/.test(family), 'an edit is told after the lock');
assert(/void OnLoaded\(\)\s*\{\s*\{\s*const std::lock_guard lock\{mutex\};\s*sentSignature=ApiSignature\(state\);\s*\}\s*TellModules\("load"\);/.test(family), 'a load is told after the lock');
assert(family.includes('DovahHub::ModuleHost::Dispatch(DOVAHHUB_API::kMsgFamilyChanged,'), 'through Dispatch, on the game thread');
assert((main.match(/DovahHub::Family::OnLoaded\(\);/g) || []).length === 2, 'after a load and a new game');
console.log('PASS family API: GetFamilyJson appended behind 0.98.3 with GetOutfitsJson\'s rules; kMsgFamilyChanged on edit, found and load, after the lock');
