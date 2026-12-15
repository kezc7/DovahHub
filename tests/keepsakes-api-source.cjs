// DHUB-68: the reads agreed with DovahHub Keepsakes (its API notes), appended to the table in
// the agreed order behind HasKeepsakes (0.97.0). Game thread only; keys in the API's form; a portrait is only
// ever a picture DovahHub already saved, never a render or a copy of live 3D (DHUB-49).
const fs = require('node:fs'), assert = require('node:assert/strict');
const api = fs.readFileSync('src/api/DovahHub_API.h', 'utf8'), host = fs.readFileSync('src/ModuleHost.cpp', 'utf8');
const main = require('./lib/source.cjs').readSource('src/main.cpp'), bio = fs.readFileSync('src/Biography.cpp', 'utf8');
const homes = fs.readFileSync('src/Homes.cpp', 'utf8'), page = require('./lib/source.cjs').readPage()  /* DHUB-195 */, modules = fs.readFileSync('web/modules.js', 'utf8');
// The table: appended after GetLanguage, in the agreed order, and gated.
const order = ['GetLanguage', 'GetBestiaryJson', 'GetPeopleJson', 'GetPersonJson', 'GetHomesJson', 'GetPortraitJson', 'AddLibraryEntry', 'RemoveLibraryEntry'];
let at = 0;
for (const name of order) {
  const i = api.indexOf('(*' + name + ')', at);
  assert(i > at, name + ' in order');
  at = i;
}
assert(/\(\*RemoveLibraryEntry\)\(ModuleId module, const char\* key\);\s*\/\/ ---- appended in 0\.97\.4/.test(api), 'RemoveLibraryEntry was the last 0.97.0 entry; 0.97.4 appends after it');
assert(api.includes('kHostWithKeepsakes = 9700;') && /inline bool HasKeepsakes\(const DovahHubApi1\* api\)\s*\{\s*return api && api->hostVersionNumber >= kHostWithKeepsakes;/.test(api));
for (const name of order.slice(1)) assert(host.includes('g_api.' + name + ' = &Guarded<&Api' + name + '>::Call;'), name + ' filled in');
// Game thread only for the reads; "" off it.
assert(host.includes('out = GameThreadOnly(a_call) ? a_read() : std::string();'));
for (const name of ['GetBestiaryJson', 'GetPeopleJson', 'GetPersonJson', 'GetHomesJson', 'GetPortraitJson']) assert(host.includes('Answer("' + name + '"'), name + ' answers through the game-thread check');
// Keys in the API's form.
assert(main.includes('{ { "key", ApiKey(a_row.id) }') && main.includes('home["key"] = ApiKey(') && main.includes('cells.push_back(ApiKey('));
assert(bio.includes('{"subjectId",e.subjectId.empty() ? std::string() : ApiKey(e.subjectId)}') && bio.includes('{"region",e.region}'), 'story events: API keys and the hold');
assert(/else if \(tab == "people" \|\| tab == "family"\) \{[\s\S]{0,200}ask\["actor"\] = key\.empty\(\) \? key : ApiKey\(key\);/.test(host), 'People sections get the API key');
// People: the same rows as the tab, without the excluded.
assert(main.includes('std::vector<PersonRow> rows = CollectPeople(closeCount);') && main.includes('rows = CollectPeople(close);'), 'one scan for the tab and the API');
assert(main.includes('if (!row.excluded) items.push_back(PersonItem(row));') && main.includes('row.gameRank = relationship ? 4 - static_cast<int>(relationship->level.get()) : 0;'));
// Homes: cells and a reason code.
assert(homes.includes('if (a_cells && helpers.key) (*a_cells)[house].push_back(helpers.key(cell));') && homes.includes('(*a_why)[house] = std::string(Storage::OwnershipCode(evidence));'));
// Portraits: files only.
const portrait = main.slice(main.indexOf('    std::string PortraitJson(const char* a_key)'), main.indexOf('    Result AddLibraryEntry('));
assert(portrait.includes('CardPictureName()') && portrait.includes('g_portraitMap.find(target.key)') && portrait.includes('AutoPortraitName(*face)'));
assert(!/Clone\(|LoadPerson|PortraitRequest/.test(portrait), 'never renders or copies');
// Library: kept per save, shown on the Keepsakes shelf, opened on the module's tab.
assert(main.includes("constexpr std::uint32_t kModuleLibraryRecord = 'MLIB';") && main.includes('SaveModuleLibrary(a_intfc);') && main.includes('LoadModuleLibrary(a_intfc, version);'));
assert(main.includes('script += ",\\"keepsakes\\":"'), 'sent with the Library');
assert(page.includes("category: 'Keepsakes'") && page.includes('if (!(window.dovahhubOpenModuleEntry && window.dovahhubOpenModuleEntry(book.module, book.key))) {'));
assert(modules.includes("entry.api.call('libraryOpen', { key: String(key), language: DovahHubI18n.getLanguage() });"));
assert(page.includes('data-module-sections="people"') && page.includes("window.dovahhubModuleSectionsFor('people', person && person.refId > 0 ? { refId: person.refId } : null);"));
console.log('PASS keepsakes API: reads appended in the agreed order behind HasKeepsakes, game thread, API keys, saved pictures only, Library shelf and People section');
// DHUB-273: off the game thread AddLibraryEntry and RemoveLibraryEntry answer what they would on it (NoSave,
// InvalidArgument, Refused, NotFound) from checks made on the caller's thread, under the library's mutex; only the
// change itself waits for the game thread. An over-long entry or key is refused, never cut.
{
  const host = require('./lib/source.cjs').readSource('src/ModuleHost.cpp').replace(/\r\n/g, '\n');
  const add = host.slice(host.indexOf('Result ApiAddLibraryEntry('), host.indexOf('Result ApiRemoveLibraryEntry('));
  const remove = host.slice(host.indexOf('Result ApiRemoveLibraryEntry('), host.indexOf('const char* ApiGetOutfitsJson('));
  assert(add.includes('strnlen(a_json, 8193) > 8192) return Result::InvalidArgument;') && add.indexOf('Core::CheckLibraryEntry(module->id, a_json)') < add.indexOf('Later(') &&
    add.includes('check != Result::Ok) return check;') && !add.includes('strnlen(a_json, 8192))'), 'an add off the game thread is checked first');
  assert(remove.includes('!*a_key || strnlen(a_key, 121) > 120) return Result::InvalidArgument;') && remove.indexOf('Core::CheckLibraryRemove(module->id, a_key)') < remove.indexOf('Later('),
    'a remove off the game thread is checked first');
  const core = require('./lib/source.cjs').readSource('src/hub/Core.inc').replace(/\r\n/g, '\n');
  const check = core.slice(core.indexOf('Result CheckLibraryEntry('), core.indexOf('Result AddLibraryEntry('));
  assert(check.includes('ReadLibraryEntry(a_module, a_json, entry)') && check.includes('const std::lock_guard lock{ g_moduleLibraryMutex };') &&
    check.includes('? Result::Ok : Result::Refused;') && check.includes('? Result::Ok : Result::NotFound;') && !/GetSingleton|RE::/.test(check), 'the checks read only the save flag and the library, under its mutex');
  console.log('PASS keepsakes API: library calls off the game thread answer truthfully');
}
