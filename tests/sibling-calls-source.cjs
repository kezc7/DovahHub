// DHUB-97/103/106/108: the calls siblings use, DovahHub's side. AddMapLayer and AddLedgerEntry are appended to the API
// behind 0.99.0; the Map asks a provider only for a layer that's on, on the game thread, and cleans its answer; a
// "mapLayerChanged" push asks again; AddLedgerEntry copies and queues, matched on the game thread; "now" sections are
// asked only by the snapshot builder, which runs only while a browser is connected; the bestiary request carries the
// foe keys, kept in a co-save record of their own. Fake providers: tests/atlas-state.cpp (layer answers),
// tests/now-sections.cpp (rate and staleness), tests/module-registry.cpp (layers and "now"), tests/ledger-state.cpp
// (labels), tests/atlas-browser-check.js (a fake layer on the page).
const assert = require('node:assert/strict');
const read = (f) => require('./lib/source.cjs').readSource(f).replace(/\r\n/g, '\n');
const header = read('src/api/DovahHub_API.h'), host = read('src/ModuleHost.cpp'), main = read('src/main.cpp');
const atlas = read('src/hub/Atlas.inc'), now = read('src/hub/Now.inc'), ledger = read('src/hub/Ledger.inc'), modules = read('web/modules.js');

const table = header.slice(header.indexOf('struct DovahHubApi1'), header.indexOf('    };', header.indexOf('struct DovahHubApi1')));
let at = table.indexOf('Result (*SetRemote)(ModuleId module, const char* remoteJson);');
for (const call of ['Result (*AddMapLayer)(ModuleId module, const char* layerId, const char* title);', 'Result (*AddLedgerEntry)(ModuleId module, const char* entryJson);',
  'const char* (*GetMapPinsJson)(const char* worldspace);']) {
  const next = table.indexOf(call);
  assert(next > at, call + ' is appended in order');
  at = next;
}
assert(table.trimEnd().endsWith('const char* (*GetMapPinsJson)(const char* worldspace);'), 'and GetMapPinsJson (DHUB-98) is the last entry');
assert(/return api && api->hostVersionNumber >= kHostWithAtlas && api->AddMapLayer && api->AddLedgerEntry && api->GetMapPinsJson;/.test(header), 'HasAtlas asks for all three');
assert(header.includes('inline constexpr std::uint32_t kHostWithAtlas = 9900;') && header.includes('inline bool HasAtlas(const DovahHubApi1* api)'), 'behind 0.99.0');
assert(host.includes('g_api.AddMapLayer = &ApiAddMapLayer;') && host.includes('g_api.AddLedgerEntry = &ApiAddLedgerEntry;') && host.includes('g_api.GetMapPinsJson = &ApiGetMapPinsJson;'), 'in the table');
// DHUB-98: GetMapPinsJson answers from the same cached provider answers as the Map, on the game thread only.
assert(/ApiGetMapPinsJson[\s\S]{0,200}GameThreadOnly\("GetMapPinsJson"\)/.test(host), 'GetMapPinsJson: game thread only');
assert(/std::string PinsJson\([\s\S]{0,1200}Provider\(module, layer, a_world, false\)/.test(atlas), 'and shares the Map\'s provider cache');
assert(/if \(!Core::CoreRouteAvailable\("map"\)\) return Result::NotFound;/.test(host), 'AddMapLayer: NotFound without DovahHub\'s Map');

// DHUB-97: asked only while on, cleaned, asked again on a push.
const layers = atlas.slice(atlas.indexOf('// DHUB-97: other mods\' layers'), atlas.indexOf('if (g_moduleLayers)'));
const provider = atlas.slice(atlas.indexOf('Json Provider('), atlas.indexOf('std::string PinsJson('));
assert(/if \(!on \|\| a_world\.empty\(\)\) continue;\s*auto clean = Provider\(module, layer, a_world, true\);/.test(layers), 'a provider is asked only for a layer that is on (fresh when the Map asks)');
assert(/if \(a_module\.onRequest\)[\s\S]{0,400}a_module\.onRequest\("mapLayer", payload\.c_str\(\), a_module\.user\)/.test(provider), 'through its onRequest');
assert(provider.includes('clean = DovahHub::MapLayers::Clean(reply);'), 'its answer is cleaned');
assert(modules.includes("typeof json.mapLayerChanged === 'string' && window.dovahhubAtlasLayerChanged"), 'a "mapLayerChanged" push asks again');
// DHUB-106: any thread, copied and queued, matched on the game thread a moment later.
const accept = ledger.slice(ledger.indexOf('DOVAHHUB_API::Result Accept('), ledger.indexOf('// ---- the page'));
assert(/pending\.push_back\(\{ a_module, text \}\)/.test(accept) && /GameThread::After\(std::chrono::milliseconds\(150\)/.test(accept), 'AddLedgerEntry copies, queues and matches on the game thread');
// DHUB-103: only from the snapshot builder, only while a browser is connected, at most once a second per module.
assert(main.includes('NowImpl::g_moduleSections = NowImpl::ModuleSections;') && /if \(DovahHub::Web::Clients\(\) == 0\) \{[\s\S]{0,80}return;  \/\/ nobody is watching/.test(now), 'no "now" ask without the snapshot running');
assert(/if \(!sections\.ShouldAsk\(module\.id, now\)\) continue;/.test(now), 'each module at most once a second');
// DHUB-108: the foe keys, beside the names.
assert(/const auto keys = Core::BestiaryKeys\(name, race\);\s*if \(!keys\.first\.empty\(\)\) ask\["raceKey"\] = keys\.first;\s*if \(!keys\.second\.empty\(\)\) ask\["baseKey"\] = keys\.second;/.test(host), 'the bestiary request carries raceKey and, for a unique, baseKey');
assert(read('src/hub/Bestiary.inc').includes('if (keys.second.empty() && base && base->IsUnique())'), 'baseKey only for a unique foe');
assert(read('src/hub/CoSave.inc').includes("kBestiaryKeysRecord = 'BKEY';"), 'kept in a record of their own, so the bestiary record stays as it was');
console.log('PASS sibling calls: AddMapLayer and AddLedgerEntry appended, layers asked only while on, "now" only while watched, the foe keys');
