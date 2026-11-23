// DovahHub_API.h 0.95: Close, AddStoryEvent, AddSection and SetSettingStatus appended to the table and
// gated on the host version; the module host serves them; the page and native are wired; DovahWheel's
// own tab takes its wheels off the built-in Wheels tab.
const fs = require('node:fs');
const assert = require('node:assert/strict');
const api = fs.readFileSync('src/api/DovahHub_API.h', 'utf8');
const host = fs.readFileSync('src/ModuleHost.cpp', 'utf8');
const main = require('./lib/source.cjs').readSource('src/main.cpp');
const bio = fs.readFileSync('src/Biography.cpp', 'utf8');
const scrapbook = fs.readFileSync('src/Scrapbook.cpp', 'utf8');
const page = require('./lib/source.cjs').readPage();  // DHUB-195
const modules = fs.readFileSync('web/modules.js', 'utf8');
const story = fs.readFileSync('web/story.js', 'utf8');

// Appended after the last 0.92 call, in this order, so older modules keep their offsets.
const table = api.slice(api.indexOf('struct DovahHubApi1'), api.indexOf('inline bool Has095'));
const order = ['GetOutfitsJson)(', 'Close)(', 'AddStoryEvent)(', 'AddSection)(', 'SetSettingStatus)('].map((name) => table.indexOf(name));
assert(order.every((at, i) => at > 0 && (i === 0 || at > order[i - 1])), 'calls appended in order');
assert(api.includes('kHostWith095 = 9500') && api.includes('return api && api->hostVersionNumber >= kHostWith095;'));
for (const kind of ['"joined"', '"acquired"', '"lost"', '"built"', '"achieved"', '"found"', '"defeated"', '"note"']) assert(api.includes('//   ' + kind), kind);
for (const type of ['"type":"button"', '"type":"status"', '"type":"binding"']) assert(api.includes(type), type);
assert(api.includes('Has095(hub)'));

for (const name of ['Close', 'AddStoryEvent', 'AddSection', 'SetSettingStatus']) assert(host.includes('g_api.' + name + ' = &Guarded<&Api' + name + '>::Call;'), name);
const close = host.slice(host.indexOf('Result ApiClose()'), host.indexOf('Result ApiAddStoryEvent('));
assert(close.includes('GameThreadOnly("Close")') && close.includes('Core::CloseHub()') && close.includes('Result::NotReady'));
const story095 = host.slice(host.indexOf('Result ApiAddStoryEvent('), host.indexOf('Result ApiAddSection('));
assert(story095.includes('Biography::ReadModuleMoment(') && story095.includes('Biography::Accept(') && story095.includes('Later(') && story095.includes('Biography::Tell('));
assert(host.includes('row["sections"]') && host.includes('row["statuses"]'));
assert(host.includes('module.onRequest("section", payload.c_str(), module.user)') && host.includes('window.dovahhubModuleSectionsReply'));

assert(main.includes('{ "dovahhubModuleSections", DovahHub::ModuleHost::OnModuleSections }'));
// Only once DovahWheel's module has a tab of its own: a settings-only "wheel" module leaves the editor here.
assert.equal((main.match(/WheelerApi::g_dovahWheel && DovahHub::ModuleHost::HasModuleTab\("wheel"\)/g) || []).length, 2, 'Wheels: state and edits');
assert(!main.includes('HasModule("wheel")'));
assert(host.includes('return module && !module->tab.empty();'));
assert(main.includes('std::string FormatGameDateOfDays(const RE::Calendar& calendar, double a_days)'));
assert(main.includes('bool CloseHub()') && main.includes('std::string ActorKey(std::uint32_t a_refId)'));

assert(bio.includes('ModuleAnswer Accept(const ModuleMoment& moment)') && bio.includes('DovahHub::JsonRead::Value(row, "category",CategoryOf('));
assert(bio.includes('recorded(id,photo ? std::string("module-photo") : kind)') && scrapbook.includes('kind == "module-photo"'));

for (const tab of ['companions', 'character', 'bestiary']) {
  assert(page.includes('data-module-sections="' + tab + '"'), tab + ' block');
  assert(page.includes("window.dovahhubModuleSectionsFor('" + tab + "'"), tab + ' ask');
}
assert(modules.includes("setting.type === 'button'") && modules.includes("setting.type === 'status'") && modules.includes("setting.type === 'binding'"));
assert(modules.includes("entry.api.call('action', { key: key })") && modules.includes('window.dovahhubModuleStatus = function'));
assert(story.includes("row.kind === 'module'") && story.includes('window.dovahhubModuleTitle'));
// DovahMenu 0.2.3's FindKeyOwner, asked when a key is picked; nothing when DovahMenu is absent or older.
const menuApi = fs.readFileSync('src/api/DovahMenu_API.h', 'utf8');
assert(menuApi.includes('const char* (*FindKeyOwner)(const char* chord);') && menuApi.includes('const char* (*GetHotkey)();'));
assert(host.includes('menu->hostVersionNumber >= 203 && menu->FindKeyOwner') && main.includes('{ "dovahhubKeyOwner", DovahHub::ModuleHost::OnKeyOwner }'));
assert(page.includes('window.dovahhubAskKeyOwner(picked.label)') && modules.includes('window.dovahhubAskKeyOwner(chordText(value))'));
console.log('PASS module API 0.95: appended calls, host table, story moments, sections, setting types, Wheels hand-off, key owners');
