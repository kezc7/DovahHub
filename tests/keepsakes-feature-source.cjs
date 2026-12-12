// DHUB-217 (merge cut 4): Keepsakes built into DovahHub. Off by default with no row on Settings > Features; its API
// answering nothing while it's off; its records in DovahHub's co-save, with an older save's DKSK chunk read once (never
// while the old DLL runs Keepsakes itself); its settings file copied once; one game-thread pump and one timer; the
// in-process links to DovahHub, Heraldry and the story events; DovahHubKeepsakes.esp under its own name; and its
// release gates. MERGE-DESIGN.md section 9 row 4 and its Keepsakes section.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const read = f => fs.readFileSync(f, 'utf8').replace(/\r\n/g, '\n');
const features = read('src/Features.h');
const host = read('src/FeatureHost.cpp');
const feature = read('src/features/keepsakes/Feature.cpp');
const saves = read('src/features/keepsakes/Saves.cpp');
const api = read('src/api/DovahHubKeepsakes_API.h');
const page = read('web/index.html');
const settings = read('src/hub/Settings.inc');
const pack = read('scripts/package.ps1');
const release = read('scripts/release.ps1');
const esp = read('scripts/esp.ps1');
const lua = read('xmake.lua');

// The switch: off by default, its own key, written only once turned on, no row on the page, and off while the old DLL runs.
assert.match(features, /bool keepsakes = false;/, 'Keepsakes is off by default');
assert(features.includes('kKeepsakesKey = "Keepsakes"'), 'its key in DovahHub.ini');
assert.match(features, /if \(a_switches\.keepsakes\) \{\n\s+out \+= "; Keepsakes:[^\n]*\n\s+out \+= std::string\(kKeepsakesKey\) \+ "=true\\n";/, 'the key is written only while on');
assert.match(features, /running\.keepsakes = a_switches\.keepsakes && !a_oldKeepsakesDll;/, 'the old DLL keeps it off');
assert(!/setFeature\('keepsakes'/.test(page), 'no Keepsakes row on Settings > Features');
assert(!settings.includes('"keepsakes"'), 'the page can\'t turn it on');
assert(host.includes('::GetModuleHandleW(L"DovahHubKeepsakes.dll")'), 'the old DLL is looked for by name');
assert.match(host, /if \(!g_oldKeepsakesDllTold && g_running\.oldKeepsakesDll && g_atStart\.keepsakes\)/,
  'the old DLL\'s box shows only when Keepsakes was turned on here (while off, the old mod runs Keepsakes as before)');
assert(host.includes('DovahHub Keepsakes is now part of DovahHub. Untick the old DovahHub Keepsakes mod in your mod manager, and keep DovahHubKeepsakes.esp ticked.'),
  'the box says what to do');

// The API: exported from DovahHub.dll, nothing while the feature is off, and the header finds it there.
assert.match(feature, /extern "C" __declspec\(dllexport\) const void\* DovahHubKeepsakes_RequestApi\(std::uint32_t a_version\)\n\{\n    if \(!keepsakes::feature::Decided\(\) \|\| !keepsakes::feature::On\(\)\) return nullptr;/,
  'DovahHubKeepsakes_RequestApi answers nothing while Keepsakes is off');
assert.match(api, /L"DovahHubKeepsakes\.dll", L"DovahHub\.dll"/, 'the header looks in the old DLL, then DovahHub.dll');
assert(!/dllexport\)[^;{]*\)\s*\{/.test(read('src/features/keepsakes/Hub.cpp')), 'Hub.cpp only declares DovahHub\'s export: Feature.cpp is Keepsakes\' only one');

// Registered at kPostLoad (its settings only while on), started at kDataLoaded only while on.
assert.match(host, /keepsakes::feature::Decide\(g_running\.keepsakes\);/, 'decided with the other features');
assert.match(feature, /void LoadSettings\(const std::filesystem::path& a_ini\)\n\s+\{\n(\s+\/\/[^\n]*\n)*\s+if \(On\(\)\) \{\n\s+hub::SetIniPath\(a_ini\);\n\s+hub::LoadSettings\(\);/,
  'its settings are read only while on');
assert.match(host, /if \(!Running\(\)\.keepsakes\) \{[\s\S]{0,200}return;\n\s+\}\n\s+keepsakes::feature::Start\(\);/, 'started only while on');

// The co-save: Keepsakes' records in WYFR, saved while it runs or when this load brought some; DKSK read before the load
// and checked against WYFR when both exist, and never while the old DLL is loaded (its own chunk is its to read).
assert(host.includes("kOldKeepsakesId = 'DKSK'"), 'DovahHub Keepsakes\' chunk id');
assert.match(host, /if \(!Running\(\)\.oldKeepsakesDll\) \{\n\s+const auto keepsakesChunk = CosaveFile::ReadFile\(path, kOldKeepsakesId\);/, 'DKSK is read only without the old DLL');
assert(host.includes('keepsakes::saves::ReadMixed(standalone, pending.hubKeepsakes)'));
assert(host.includes('g_pending.hubKeepsakes.records.push_back'));
assert(host.indexOf('keepsakes::feature::Register();') > 0 &&
  host.indexOf('keepsakes::feature::Register();') < host.indexOf('Features::PrepareIni('));
assert(host.includes('a_length > keepsakes::saves::kLargestRecord') &&
  host.indexOf('a_length > keepsakes::saves::kLargestRecord') < host.indexOf('bytes(a_length)'));
assert.match(saves, /if \(!feature::On\(\) && !g_readAny\) return;|feature::On\(\) \|\| g_readAny/, 'saved while on, or when this load read its records');
assert(!/SKSE::GetSerializationInterface|SetUniqueID/.test(saves), 'no co-save of its own');

// Its settings: DovahHub-Keepsakes.ini, copied once from DovahHubKeepsakes.ini, which is left as it was.
assert(host.includes('"DovahHub-Keepsakes.ini"') && host.includes('"DovahHubKeepsakes.ini"'), 'the two settings files');
assert.match(host, /if \(!std::filesystem::exists\(g_keepsakesIni, keepsakesError\) && std::filesystem::is_regular_file\(oldKeepsakesIni, keepsakesError\)\)/,
  'copied only while DovahHub-Keepsakes.ini doesn\'t exist');

// One pump and one timer: DovahHub's. Keepsakes installs no pump, and its polls are beats of DovahHub's timer.
assert.match(read('src/features/keepsakes/GameThread.cpp'), /void Install\(\) \{\}/, 'no second pump');
for (const file of ['Bounties', 'Letters', 'Notice', 'PosterWalls', 'Placement'])
  assert(!/std::thread\((Timer|Ticker)\)/.test(read('src/features/keepsakes/' + file + '.cpp')), file + ': no sleeping thread of its own');

// In-process links: DovahHub's API, Heraldry's and Damage's, the story events and Heraldry's finished textures.
assert(read('src/features/keepsakes/Hub.cpp').includes('DovahHub_RequestApi(DOVAHHUB_API::kApiVersion1)'), 'DovahHub\'s API in-process');
assert(feature.includes('DovahHeraldry_RequestApi(DOVAHHERALDRY_API::kApiVersion1)') || /DovahHeraldry_RequestApi\(/.test(feature), 'Heraldry\'s API in-process');
assert(read('src/ModuleHost.cpp').includes('if (a_type == DOVAHHUB_API::kMsgStoryEvent) keepsakes::feature::StoryEvent(json);'), 'story events in-process');
assert(host.includes('dovah::Herald::Feature::OnTextureReady(&keepsakes::feature::HeraldryTextureReady);'), 'Heraldry\'s finished textures in-process');
assert(read('src/features/heraldry/Textures.cpp').includes('dovah::Herald::Feature::TextureReady(json);'), 'Heraldry tells it');

// The build: Keepsakes' core and the shared texture code are libraries, MinHook from the lock.
assert(/target\('keepsakes-core'\)/.test(lua) && /target\('texture-shared'\)/.test(lua) && /target\('dhub-keepsakes-tests'\)/.test(lua), 'its libraries and tests');
assert(read('xmake-requires.lock').includes('"minhook v1.3.4#'), 'MinHook pinned in the lock');

// DovahHubKeepsakes.esp built and round-tripped with DovahHub.esp, packaged under its own name, with its script.
assert.match(esp, /\$Plugins\s*= @\('DovahHub', 'DovahHeraldry', 'DovahHubKeepsakes'\)/, 'esp.ps1 builds its plugin');
assert(pack.includes("'..\\build\\esp\\DovahHubKeepsakes.esp'") && pack.includes("(Join-Path $outputRoot 'DovahHubKeepsakes.esp')"), 'package.ps1 ships it under its own name');
assert(pack.includes("@('scripts', '*.pex')") && pack.includes("'..\\papyrus\\*.psc'"), 'its script and its source ship');
assert(pack.includes("'SKSE\\Plugins\\DovahHubKeepsakes'") && pack.includes("data\\PosterSpots.json"), 'its data folder at its own path');

// The release runs its gates and makes its assets.
for (const gate of ["'localization\\build_catalog.py', '--check'", "'localization\\coverage.py'", "tools\\keepsakes\\fonts\\subset_cjk.py') --check",
  "@('localization', 'esp', 'source')", "tests\\keepsakes\\page\\keepsakes.test.cjs", "'keepsakes-assets.ps1'"])
  assert(release.includes(gate), 'release.ps1 runs ' + gate);

console.log('PASS keepsakes feature: off with no row, gated API, co-save and DKSK import, settings copy, one pump and timer, in-process links, DovahHubKeepsakes.esp and its script, release gates');
